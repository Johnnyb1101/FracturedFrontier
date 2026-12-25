#include "Persistence/FFWorkshopSaveGame.h"

#include "HAL/FileManager.h"
#include "Homestead/FFHomestead.h"
#include "Inventory/FFInventory.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/FFPlayerState.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
    constexpr uint32 WorkshopMagic = 0x53574646; // FFWS
    constexpr uint32 HomesteadMagic = 0x53484646; // FFHS
    constexpr int32 MaxWorkshopBytes = 4096;
    constexpr float MaxTonicSeconds = 60.0f;

    FGuid WorkshopWorldId()
    {
        return FGuid(0x498A2A21, 0xB2074F51, 0x8B7B52CA, 0xEA6F8704);
    }

    FGuid HomesteadWorldId()
    {
        return FGuid(0xD5493D16, 0x47B04079, 0xA8286FC7, 0x81F24537);
    }

    bool IsSnapshotSlot(const FString& Slot, bool bHome)
    {
        const FString Root(bHome ? TEXT("FF_Test_Homestead") : TEXT("FF_Test_Workshop"));
        if (Slot.Equals(Root, ESearchCase::CaseSensitive))
        {
            return true;
        }
#if WITH_DEV_AUTOMATION_TESTS
        const FString Prefix = Root + TEXT("_");
        FGuid Fixture;
        return Slot.Len() == Prefix.Len() + 32 && Slot.StartsWith(Prefix, ESearchCase::CaseSensitive)
            && FGuid::ParseExact(Slot.Right(32), EGuidFormats::Digits, Fixture) && Fixture.IsValid()
            && Slot.Right(32).Equals(Fixture.ToString(EGuidFormats::Digits), ESearchCase::IgnoreCase);
#else
        return false;
#endif
    }

    bool WriteSnapshotFile(const FString& Path, const TArray<uint8>& Bytes)
    {
        return IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true)
            && FFileHelper::SaveArrayToFile(Bytes, *Path);
    }

    bool TransferHomeFlag(FArchive& Ar, bool& Value)
    {
        uint8 Flag = Value ? 1 : 0;
        Ar << Flag;
        Value = Flag != 0;
        return !Ar.IsError() && Flag <= 1;
    }

    bool TransferHomestead(FArchive& Ar, FFFHomestead& Home)
    {
        // Owner and authored world are inherited from the enclosing record.
        Ar << Home.Life << Home.ClockSeconds << Home.Position.X << Home.Position.Y << Home.Position.Z;
        if (!TransferHomeFlag(Ar, Home.bFieldActive))
        {
            return false;
        }
        static_assert(UE_ARRAY_COUNT(Home.PieceIds) == 5 && UE_ARRAY_COUNT(Home.Locations) == 5
            && UE_ARRAY_COUNT(Home.Stored) == 4, "Version the homestead layout before changing it");
        for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
        {
            FVector& Location = Home.Locations[Index];
            Ar << Home.PieceIds[Index] << Location.X << Location.Y << Location.Z;
        }
        for (int32& Amount : Home.Stored)
        {
            Ar << Amount;
        }

        int32 Count = Home.Caches.Num();
        Ar << Count;
        if (Ar.IsError() || Count < 0 || Count > FFFHomestead::MaxCaches)
        {
            return false;
        }
        if (Ar.IsLoading())
        {
            Home.Caches.SetNum(Count);
        }
        for (FFFCache& Cache : Home.Caches)
        {
            Ar << Cache.Id << Cache.Location.X << Cache.Location.Y << Cache.Location.Z;
            static_assert(UE_ARRAY_COUNT(Cache.Items) == 4, "Version the cache layout before changing it");
            for (int32& Amount : Cache.Items)
            {
                Ar << Amount;
            }
            if (!TransferHomeFlag(Ar, Cache.bHadFieldAnchor))
            {
                return false;
            }
        }
        return !Ar.IsError();
    }

    // Stable ASCII definition IDs, never a process-local FName index or an unbounded string.
    bool TransferWorkshopId(FArchive& Ar, FName& Id)
    {
        constexpr int32 MaxLength = 64;
        FString Value = Ar.IsSaving() ? Id.ToString() : FString();
        int32 Length = Value.Len();
        Ar << Length;
        if (Ar.IsError() || Length < 1 || Length > MaxLength)
        {
            return false;
        }
        for (int32 Index = 0; Index < Length; ++Index)
        {
            uint8 Character = Ar.IsSaving() ? static_cast<uint8>(Value[Index]) : 0;
            Ar << Character;
            if (Ar.IsError() || Character < 33 || Character > 126)
            {
                return false;
            }
            if (Ar.IsLoading())
            {
                Value.AppendChar(static_cast<TCHAR>(Character));
            }
        }
        if (Ar.IsLoading())
        {
            Id = FName(*Value);
        }
        return true;
    }
}

struct FFFWorkshopRecord
{
    enum class EState { Missing, Damaged, Protected, Valid };
    EState State = EState::Missing;
    TArray<uint8> Bytes;
    uint64 Generation = 0;
    FGuid WorldId;
    FGuid Owner;
    FName Sword;
    float Health = 0.0f;
    float TonicRemaining = 0.0f;
    FFFProgression Progression;
    FFFInventory Inventory;
    TOptional<FFFHomestead> Home;
};

struct FFFWorkshopPair
{
    static bool Exists(const FString& Slot, bool bRecoveryCopy, bool bHome)
    {
        if (!IsSnapshotSlot(Slot, bHome))
        {
            return false;
        }
        const FFFWorkshopPair Pair(Slot, bRecoveryCopy);
        return IFileManager::Get().FileExists(*Pair.Paths[0]) || IFileManager::Get().FileExists(*Pair.Paths[1]);
    }

    FFFWorkshopPair(const FString& Slot, bool bRecoveryCopy)
    {
        const FString Root = FPaths::ProjectSavedDir() / TEXT("SaveGames") / Slot
            + (bRecoveryCopy ? TEXT("_Recovery") : TEXT(""));
        Paths[0] = Root + TEXT("_A.sav");
        Paths[1] = Root + TEXT("_B.sav");
    }

    FString Paths[2];
    FFFWorkshopRecord Records[2];
    int32 Current = INDEX_NONE;
    EFFWorkshopSaveResult Result = EFFWorkshopSaveResult::Missing;
};

bool UFFWorkshopSaveGame::Validate(const FFFWorkshopRecord& Record, float BaseMaxHealth)
{
    const FFFInventory& Items = Record.Inventory;
    const FFFProgression& Progress = Record.Progression;
    if (Record.Generation == 0 || Record.WorldId != (Record.Home.IsSet() ? HomesteadWorldId() : WorkshopWorldId())
        || !Record.Owner.IsValid()
        || Record.Sword != AFFPlayerState::StarterSwordId() || !Items.IsValid() || !Progress.IsValid()
        || (Items.IsClaimed(6) && Progress.GetClaimedVictoryId().IsNone())
        || (Items.GetQuality() == 2 && !Progress.IsSmithingUnlocked())
        || (Items.GetProficiency() > 0) != Progress.HasCraftAward())
    {
        return false;
    }
    if (Record.Home.IsSet())
    {
        if (Record.Home->Owner != Record.Owner || !Record.Home->IsValid(Items))
        {
            return false;
        }
    }
    else
    {
        // Workshop v1 has no structures, storage or death caches to account for these resources.
        for (const int32 Amount : Items.External)
        {
            if (Amount != 0)
            {
                return false;
            }
        }
    }
    const float MaxHealth = BaseMaxHealth + Progress.GetCombatBonuses().MaxHealthBonus;
    return FMath::IsFinite(BaseMaxHealth) && BaseMaxHealth > 0.0f && FMath::IsFinite(MaxHealth)
        && FMath::IsFinite(Record.Health) && Record.Health > 0.0f && Record.Health <= MaxHealth
        && FMath::IsFinite(Record.TonicRemaining) && Record.TonicRemaining >= 0.0f
        && Record.TonicRemaining <= MaxTonicSeconds && (Record.TonicRemaining == 0.0f || Items.GetTonicsUsed() > 0);
}

bool UFFWorkshopSaveGame::Transfer(FArchive& Ar, FFFWorkshopRecord& Record)
{
    FFFProgression& Progress = Record.Progression;
    FFFInventory& Items = Record.Inventory;
    Ar << Record.Generation << Record.WorldId << Record.Owner << Record.Health << Record.TonicRemaining;
    Ar << Progress.SwordProficiency << Progress.DefenseProficiency << Progress.Experience
        << Progress.EarnedPoints << Progress.SpentPoints;
    if (!TransferWorkshopId(Ar, Record.Sword) || !TransferWorkshopId(Ar, Progress.ClaimedVictoryId))
    {
        return false;
    }

    int32 Count = Progress.UnlockedNodes.Num();
    Ar << Count;
    if (Ar.IsError() || Count < 0 || Count > FFFProgression::GetSpecialtyNodes().Num())
    {
        return false;
    }
    if (Ar.IsLoading())
    {
        Progress.UnlockedNodes.SetNum(Count);
    }
    for (FName& Node : Progress.UnlockedNodes)
    {
        if (!TransferWorkshopId(Ar, Node))
        {
            return false;
        }
    }

    static_assert(static_cast<int32>(EFFItem::Count) == 6, "Version the workshop item layout before changing it");
    for (int32& Amount : Items.Pack)
    {
        Ar << Amount;
    }
    for (int32& Amount : Items.Stash)
    {
        Ar << Amount;
    }
    Ar << Items.ClaimedNodes << Items.Revision << Items.Proficiency << Items.Quality << Items.Durability;
    uint8 Flags = (Progress.bCraftAward ? 1 : 0) | (Progress.bSmithingUnlocked ? 2 : 0) | (Items.bEquipped ? 4 : 0);
    Ar << Flags;
    if (Ar.IsLoading())
    {
        Progress.bCraftAward = (Flags & 1) != 0;
        Progress.bSmithingUnlocked = (Flags & 2) != 0;
        Items.bEquipped = (Flags & 4) != 0;
    }
    if (Ar.IsError() || Flags > 7)
    {
        return false;
    }
    if (Record.Home.IsSet())
    {
        static_assert(UE_ARRAY_COUNT(Items.External) == 4, "Version the external material layout before changing it");
        for (int32& Amount : Items.External)
        {
            Ar << Amount;
        }
        if (Ar.IsLoading())
        {
            Record.Home->Owner = Record.Owner;
        }
        return TransferHomestead(Ar, Record.Home.GetValue());
    }
    return true;
}

void UFFWorkshopSaveGame::Read(const FString& Path, float BaseMaxHealth, bool bHome, FFFWorkshopRecord& Record)
{
    if (!IFileManager::Get().FileExists(*Path))
    {
        return;
    }

    // Preserve unreadable or unrelated files. Even a future schema has the fixed magic/version prefix.
    Record.State = FFFWorkshopRecord::EState::Protected;
    TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path));
    if (!File || File->TotalSize() < 0 || File->TotalSize() > MaxWorkshopBytes)
    {
        return;
    }
    Record.Bytes.SetNumUninitialized(static_cast<int32>(File->TotalSize()));
    if (!Record.Bytes.IsEmpty())
    {
        File->Serialize(Record.Bytes.GetData(), Record.Bytes.Num());
    }
    if (!File->Close() || File->IsError())
    {
        return;
    }

    FMemoryReader Reader(Record.Bytes);
    uint32 Magic = 0;
    uint32 Version = 0;
    Reader << Magic << Version;
    if (bHome)
    {
        if (Reader.IsError() || Magic != HomesteadMagic || Version != HomesteadVersion)
        {
            return;
        }
        // An interrupted file is replaceable only when its prefix identifies this world and owner.
        const int64 Start = Reader.Tell();
        Reader << Record.Generation << Record.WorldId << Record.Owner;
        if (Reader.IsError() || Record.WorldId != HomesteadWorldId() || !Record.Owner.IsValid())
        {
            return;
        }
        Reader.Seek(Start);
        Record.Home.Emplace();
    }
    else if (!Reader.IsError() && (Magic != WorkshopMagic || Version != CurrentVersion))
    {
        return;
    }

    Record.State = FFFWorkshopRecord::EState::Damaged;
    if (Reader.IsError() || Record.Bytes.Num() < 12)
    {
        return;
    }
    const int32 PayloadSize = Record.Bytes.Num() - static_cast<int32>(sizeof(uint32));
    uint32 Checksum = 0;
    FMemory::Memcpy(&Checksum, Record.Bytes.GetData() + PayloadSize, sizeof(Checksum));
    Reader.SetLimitSize(PayloadSize);
    if (Checksum != FCrc::MemCrc32(Record.Bytes.GetData(), PayloadSize))
    {
        return;
    }

    // An intact record may use a newer catalog (sword, victory or specialty IDs)
    // even when the binary schema is unchanged. Only replace proven damage.
    Record.State = FFFWorkshopRecord::EState::Protected;
    if (Transfer(Reader, Record) && Reader.AtEnd() && Validate(Record, BaseMaxHealth))
    {
        Record.State = FFFWorkshopRecord::EState::Valid;
    }
}

void UFFWorkshopSaveGame::Inspect(FFFWorkshopPair& Pair, float BaseMaxHealth, bool bHome)
{
    using EState = FFFWorkshopRecord::EState;
    for (int32 Index = 0; Index < 2; ++Index)
    {
        FFFWorkshopRecord& Candidate = Pair.Records[Index];
        Read(Pair.Paths[Index], BaseMaxHealth, bHome, Candidate);
        if (Candidate.State != EState::Valid)
        {
            continue;
        }
        if (Pair.Current != INDEX_NONE)
        {
            const FFFWorkshopRecord& Other = Pair.Records[Pair.Current];
            if (Other.Owner != Candidate.Owner || Other.Generation == Candidate.Generation)
            {
                Pair.Result = EFFWorkshopSaveResult::Invalid;
                return;
            }
            if (Other.Generation > Candidate.Generation)
            {
                continue;
            }
        }
        Pair.Current = Index;
    }

    if (Pair.Current == INDEX_NONE)
    {
        Pair.Result = Pair.Records[0].State == EState::Missing && Pair.Records[1].State == EState::Missing
            ? EFFWorkshopSaveResult::Missing : EFFWorkshopSaveResult::Invalid;
        return;
    }

    const FFFWorkshopRecord& Other = Pair.Records[1 - Pair.Current];
    if (Other.State == EState::Protected
        || (bHome && Other.State == EState::Damaged && Pair.Records[Pair.Current].Owner != Other.Owner))
    {
        Pair.Result = EFFWorkshopSaveResult::Protected;
        return;
    }
    Pair.Result = Other.State == EState::Damaged ? EFFWorkshopSaveResult::Recovered : EFFWorkshopSaveResult::Success;
}

bool UFFWorkshopSaveGame::Exists(bool bRecoveryCopy, const FString& Slot)
{
    return FFFWorkshopPair::Exists(Slot, bRecoveryCopy, false);
}

bool UFFWorkshopSaveGame::ExistsHome(bool bRecoveryCopy, const FString& Slot)
{
    return FFFWorkshopPair::Exists(Slot, bRecoveryCopy, true);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::Load(AFFPlayerState& Player, float BaseMaxHealth,
    float& OutHealth, float& OutTonicRemaining, bool bRecoveryCopy, const FString& Slot)
{
    return LoadSnapshot(Player, nullptr, BaseMaxHealth, OutHealth, OutTonicRemaining, bRecoveryCopy, Slot);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::LoadHome(AFFPlayerState& Player, FFFHomestead& Home,
    float BaseMaxHealth, float& OutHealth, float& OutTonicRemaining, bool bRecoveryCopy, const FString& Slot)
{
    return LoadSnapshot(Player, &Home, BaseMaxHealth, OutHealth, OutTonicRemaining, bRecoveryCopy, Slot);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::LoadSnapshot(AFFPlayerState& Player, FFFHomestead* Home,
    float BaseMaxHealth, float& OutHealth, float& OutTonicRemaining, bool bRecoveryCopy, const FString& Slot)
{
    if (!IsInGameThread() || !Player.HasAuthority() || !IsSnapshotSlot(Slot, Home != nullptr))
    {
        return EFFWorkshopSaveResult::Invalid;
    }
    FFFWorkshopPair Pair(Slot, bRecoveryCopy);
    Inspect(Pair, BaseMaxHealth, Home != nullptr);
    if (DidLoad(Pair.Result))
    {
        const FFFWorkshopRecord& Record = Pair.Records[Pair.Current];
        Player.PersistentPlayerId = Record.Owner;
        Player.EquippedSwordId = Record.Sword;
        Player.Inventory = Record.Inventory;
        Player.Progression = Record.Progression;
        if (Home)
        {
            *Home = Record.Home.GetValue();
        }
        OutHealth = Record.Health;
        OutTonicRemaining = Record.TonicRemaining;
    }
    return Pair.Result;
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::Save(const AFFPlayerState& Player, float Health, float BaseMaxHealth,
    float TonicRemaining, bool bRecoveryCopy, const FString& Slot)
{
    return SaveWithWriter(Player, Health, BaseMaxHealth, TonicRemaining, bRecoveryCopy, Slot, &WriteSnapshotFile);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::SaveHome(const AFFPlayerState& Player, const FFFHomestead& Home,
    float Health, float BaseMaxHealth, float TonicRemaining, bool bRecoveryCopy, const FString& Slot)
{
    return SaveWithWriter(Player, Health, BaseMaxHealth, TonicRemaining, bRecoveryCopy, Slot, &WriteSnapshotFile, &Home);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::SaveWithWriter(const AFFPlayerState& Player, float Health,
    float BaseMaxHealth, float TonicRemaining, bool bRecoveryCopy, const FString& Slot,
    TFunctionRef<bool(const FString&, const TArray<uint8>&)> Write, const FFFHomestead* Home)
{
    if (!IsInGameThread() || !Player.HasAuthority() || !IsSnapshotSlot(Slot, Home != nullptr))
    {
        return EFFWorkshopSaveResult::Invalid;
    }
    FFFWorkshopPair Pair(Slot, bRecoveryCopy);
    Inspect(Pair, BaseMaxHealth, Home != nullptr);
    if (Pair.Result == EFFWorkshopSaveResult::Protected || Pair.Result == EFFWorkshopSaveResult::Invalid)
    {
        return Pair.Result;
    }

    FFFWorkshopRecord Record;
    Record.WorldId = Home ? HomesteadWorldId() : WorkshopWorldId();
    if (Home)
    {
        Record.Home = *Home;
    }
    Record.Owner = Player.PersistentPlayerId;
    Record.Sword = Player.EquippedSwordId; // Permanent fallback. Inventory owns the crafted sword.
    Record.Progression = Player.Progression;
    Record.Inventory = Player.Inventory;
    Record.Health = Health;
    Record.TonicRemaining = TonicRemaining;
    return WriteRecord(Record, Pair, BaseMaxHealth, Write);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::MigrateWorkshop(float BaseMaxHealth,
    const FString& Source, const FString& Destination)
{
    if (!IsInGameThread() || !IsSnapshotSlot(Source, false) || !IsSnapshotSlot(Destination, true)
        || ExistsHome(false, Destination))
    {
        return EFFWorkshopSaveResult::Invalid;
    }
    FFFWorkshopPair Workshop(Source, false);
    Inspect(Workshop, BaseMaxHealth, false);
    if (!DidLoad(Workshop.Result))
    {
        return Workshop.Result;
    }

    // Keep the original player state and use the authored starting defaults for every new world field.
    FFFWorkshopRecord& Record = Workshop.Records[Workshop.Current];
    Record.Bytes.Reset();
    Record.WorldId = HomesteadWorldId();
    Record.Home.Emplace();
    Record.Home->Owner = Record.Owner;
    return WriteRecord(Record, FFFWorkshopPair(Destination, false), BaseMaxHealth, &WriteSnapshotFile);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::WriteRecord(FFFWorkshopRecord& Record, const FFFWorkshopPair& Pair,
    float BaseMaxHealth, TFunctionRef<bool(const FString&, const TArray<uint8>&)> Write)
{
    Record.Generation = 1;
    if (Pair.Current != INDEX_NONE)
    {
        const FFFWorkshopRecord& Previous = Pair.Records[Pair.Current];
        if (Previous.Owner != Record.Owner || Previous.Generation == MAX_uint64)
        {
            return EFFWorkshopSaveResult::Invalid;
        }
        Record.Generation = Previous.Generation + 1;
    }
    if (!Validate(Record, BaseMaxHealth))
    {
        return EFFWorkshopSaveResult::Invalid;
    }

    FMemoryWriter Writer(Record.Bytes);
    const bool bHome = Record.Home.IsSet();
    uint32 Magic = bHome ? HomesteadMagic : WorkshopMagic;
    uint32 Version = bHome ? HomesteadVersion : CurrentVersion;
    Writer << Magic << Version;
    if (!Transfer(Writer, Record))
    {
        return EFFWorkshopSaveResult::Invalid;
    }
    uint32 Checksum = FCrc::MemCrc32(Record.Bytes.GetData(), Record.Bytes.Num());
    Writer << Checksum;
    const FString& Path = Pair.Paths[Pair.Current == 0 ? 1 : 0];
    if (Writer.IsError() || Record.Bytes.Num() > MaxWorkshopBytes || !Write(Path, Record.Bytes))
    {
        return EFFWorkshopSaveResult::WriteFailed;
    }
    FFFWorkshopRecord Readback;
    Read(Path, BaseMaxHealth, bHome, Readback);
    return Readback.State == FFFWorkshopRecord::EState::Valid && Readback.Bytes == Record.Bytes
        ? EFFWorkshopSaveResult::Success : EFFWorkshopSaveResult::WriteFailed;
}
