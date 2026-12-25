#include "Persistence/FFWorkshopSaveGame.h"

#include "HAL/FileManager.h"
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
    constexpr int32 MaxWorkshopBytes = 4096;
    constexpr float MaxTonicSeconds = 60.0f;

    FGuid WorkshopWorldId()
    {
        return FGuid(0x498A2A21, 0xB2074F51, 0x8B7B52CA, 0xEA6F8704);
    }

    bool IsWorkshopSlot(const FString& Slot)
    {
        const FString Root(TEXT("FF_Test_Workshop"));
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
};

struct FFFWorkshopPair
{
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
    if (Record.Generation == 0 || Record.WorldId != WorkshopWorldId() || !Record.Owner.IsValid()
        || Record.Sword != AFFPlayerState::StarterSwordId() || !Items.IsValid() || !Progress.IsValid()
        || (Items.IsClaimed(6) && Progress.GetClaimedVictoryId().IsNone())
        || (Items.GetQuality() == 2 && !Progress.IsSmithingUnlocked())
        || (Items.GetProficiency() > 0) != Progress.HasCraftAward())
    {
        return false;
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
    return !Ar.IsError() && Flags <= 7;
}

void UFFWorkshopSaveGame::Read(const FString& Path, float BaseMaxHealth, FFFWorkshopRecord& Record)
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
    if (!Reader.IsError() && (Magic != WorkshopMagic || Version != CurrentVersion))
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

void UFFWorkshopSaveGame::Inspect(FFFWorkshopPair& Pair, float BaseMaxHealth)
{
    using EState = FFFWorkshopRecord::EState;
    for (int32 Index = 0; Index < 2; ++Index)
    {
        FFFWorkshopRecord& Candidate = Pair.Records[Index];
        Read(Pair.Paths[Index], BaseMaxHealth, Candidate);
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
    if (Other.State == EState::Protected)
    {
        Pair.Result = EFFWorkshopSaveResult::Protected;
        return;
    }
    Pair.Result = Other.State == EState::Damaged ? EFFWorkshopSaveResult::Recovered : EFFWorkshopSaveResult::Success;
}

bool UFFWorkshopSaveGame::Exists(bool bRecoveryCopy, const FString& Slot)
{
    if (!IsWorkshopSlot(Slot))
    {
        return false;
    }
    const FFFWorkshopPair Pair(Slot, bRecoveryCopy);
    return IFileManager::Get().FileExists(*Pair.Paths[0]) || IFileManager::Get().FileExists(*Pair.Paths[1]);
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::Load(AFFPlayerState& Player, float BaseMaxHealth,
    float& OutHealth, float& OutTonicRemaining, bool bRecoveryCopy, const FString& Slot)
{
    if (!IsInGameThread() || !Player.HasAuthority() || !IsWorkshopSlot(Slot))
    {
        return EFFWorkshopSaveResult::Invalid;
    }
    FFFWorkshopPair Pair(Slot, bRecoveryCopy);
    Inspect(Pair, BaseMaxHealth);
    if (DidLoad(Pair.Result))
    {
        const FFFWorkshopRecord& Record = Pair.Records[Pair.Current];
        Player.PersistentPlayerId = Record.Owner;
        Player.EquippedSwordId = Record.Sword;
        Player.Inventory = Record.Inventory;
        Player.Progression = Record.Progression;
        OutHealth = Record.Health;
        OutTonicRemaining = Record.TonicRemaining;
    }
    return Pair.Result;
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::Save(const AFFPlayerState& Player, float Health, float BaseMaxHealth,
    float TonicRemaining, bool bRecoveryCopy, const FString& Slot)
{
    return SaveWithWriter(Player, Health, BaseMaxHealth, TonicRemaining, bRecoveryCopy, Slot,
        [](const FString& Path, const TArray<uint8>& Bytes)
        {
            return IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true)
                && FFileHelper::SaveArrayToFile(Bytes, *Path);
        });
}

EFFWorkshopSaveResult UFFWorkshopSaveGame::SaveWithWriter(const AFFPlayerState& Player, float Health,
    float BaseMaxHealth, float TonicRemaining, bool bRecoveryCopy, const FString& Slot,
    TFunctionRef<bool(const FString&, const TArray<uint8>&)> Write)
{
    if (!IsInGameThread() || !Player.HasAuthority() || !IsWorkshopSlot(Slot))
    {
        return EFFWorkshopSaveResult::Invalid;
    }
    FFFWorkshopPair Pair(Slot, bRecoveryCopy);
    Inspect(Pair, BaseMaxHealth);
    if (Pair.Result == EFFWorkshopSaveResult::Protected || Pair.Result == EFFWorkshopSaveResult::Invalid)
    {
        return Pair.Result;
    }

    FFFWorkshopRecord Record;
    Record.WorldId = WorkshopWorldId();
    Record.Owner = Player.PersistentPlayerId;
    Record.Sword = Player.EquippedSwordId; // Permanent fallback. Inventory owns the crafted sword.
    Record.Progression = Player.Progression;
    Record.Inventory = Player.Inventory;
    Record.Health = Health;
    Record.TonicRemaining = TonicRemaining;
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
    uint32 Magic = WorkshopMagic;
    uint32 Version = CurrentVersion;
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
    Read(Path, BaseMaxHealth, Readback);
    return Readback.State == FFFWorkshopRecord::EState::Valid && Readback.Bytes == Record.Bytes
        ? EFFWorkshopSaveResult::Success : EFFWorkshopSaveResult::WriteFailed;
}
