#include "Persistence/FFRegionSave.h"

#include "HAL/FileManager.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/FFPlayerState.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace FFRegionSave
{
    namespace
    {
        constexpr uint32 RegionMagic = 0x47524646; // FFRG
        constexpr uint32 SchemaVersion = 2;
        constexpr uint32 ValleyLayout = 2;
        constexpr uint32 ValleyIronId = 0x314E5249; // IRN1, mapped to inventory node 0 in layout 1
        constexpr uint32 HomeNodes = 0x324D4954; // TIM2, ore 0/1 and timber 2/3 in layout 2
        constexpr int32 HeaderBytes = 48; // Four uint32 identifiers and two GUIDs.
        constexpr int32 CommonBytes = HeaderBytes + 8 + 28; // Generation and pose.
        constexpr int32 LegacyBytes = CommonBytes + 6 + 4; // Ore and CRC.
        // Claims/revision, two materials in four ledgers, sword, warmth, five GUID/position pairs, CRC.
        constexpr int32 SnapshotBytes = CommonBytes + 8 + 32 + 17 + 4 + 5 * 40 + 4;
        static_assert(FFFHomestead::PieceCount == 5);

        bool IsLegacySlot(const FString& Slot)
        {
            return Slot.StartsWith(TEXT("FF_Region_Valley"), ESearchCase::CaseSensitive);
        }

        bool IsRegionSlot(const FString& Slot, bool bTemporaryOnly = false)
        {
            for (const FString& Root : { FString(TEXT("FF_Region_Valley")), FString(TEXT("FF_Region_Valley_Recovery")),
                FString(TEXT("FF_Region_Home")), FString(TEXT("FF_Region_Home_Recovery")) })
            {
                if (!bTemporaryOnly && Slot.Equals(Root, ESearchCase::CaseSensitive))
                {
                    return true;
                }
#if WITH_DEV_AUTOMATION_TESTS
                FGuid Fixture;
                if (Slot.Len() == Root.Len() + 33 && Slot.StartsWith(Root + TEXT("_"), ESearchCase::CaseSensitive)
                    && FGuid::ParseExact(Slot.Right(32), EGuidFormats::Digits, Fixture) && Fixture.IsValid()
                    && Slot.Right(32).Equals(Fixture.ToString(EGuidFormats::Digits), ESearchCase::IgnoreCase))
                {
                    return true;
                }
#endif
            }
            return false;
        }

        FString RegionPath(const FString& Slot, int32 Index)
        {
            return FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + (Index == 0 ? TEXT("_A.sav") : TEXT("_B.sav")));
        }

        bool SameOwner(const FRecord& A, const FRecord& B)
        {
            return A.WorldId == B.WorldId && A.PlayerId == B.PlayerId;
        }
    }
}

struct FFFRegionSnapshot
{
    enum class EState { Missing, Protected, Damaged, Valid };
    EState State = EState::Missing;
    TArray<uint8> Bytes;
    uint64 Generation = 0;
    FFRegionSave::FRecord Record;

    // Replay only the authored deposit. The revision also counts past withdrawals and redeposits.
    static bool RestoreOre(FFFInventory& Out, uint8 Claimed, int32 Stored, int32 Revision)
    {
        FFFInventory Items;
        if (Claimed > 1 || Stored > 2 || FFFInventory::GetYieldItem(0) != EFFItem::Ore
            || FFFInventory::GetYieldCount(0) != 2
            || (Claimed && !Items.TryGather(0, 0).IsEmpty())
            || (Stored && !Items.TryTransfer(EFFItem::Ore, Stored, true, Items.GetRevision()).IsEmpty())
            || Revision < Items.GetRevision() || (Revision == 2 && Stored == 0))
        {
            return false;
        }
        Items.Revision = Revision;
        if (!Items.IsValid())
        {
            return false;
        }
        Out = Items;
        return true;
    }

    static bool Validate(const FFRegionSave::FRecord& Value)
    {
        const FFFInventory& Items = Value.Inventory;
        const FFFHomestead& Home = Value.Home;
        return Value.WorldId.IsValid() && Value.PlayerId.IsValid() && FMath::IsFinite(Value.Yaw)
            && FMath::IsWithinInclusive(Value.Position.X, -1300.0, 5100.0)
            && FMath::IsWithinInclusive(Value.Position.Y, -2200.0, 2200.0)
            && FMath::IsWithinInclusive(Value.Position.Z, 0.0, 500.0)
            && FMath::IsFinite(Value.WarmthSeconds) && FMath::IsWithinInclusive(Value.WarmthSeconds, 0.f, 90.f)
            && Home.bValley && Home.Owner == Value.PlayerId && Home.Position == Value.Position
            && Home.Life == 1 && Home.ClockSeconds == 60.0 && !Home.bFieldActive && Home.Caches.IsEmpty()
            && Home.IsValid(Items) && (Items.ClaimedNodes & ~0xf) == 0
            && Items.Quality <= 1 && Items.Proficiency == Items.Quality && Items.Durability == Items.GetMaxDurability()
            && !Items.GetCount(EFFItem::Sword, true)
            // Each structure or unit in a chest took at least one additional transaction.
            && Items.Revision >= static_cast<int32>(FMath::CountBits(static_cast<uint32>(Items.ClaimedNodes)))
                + Items.GetSlots(true) + Items.Proficiency + Items.bEquipped + Items.External[0] + Items.External[1];
    }

    static bool Apply(AFFPlayerState& Player, const FFRegionSave::FRecord& Value)
    {
        if (!IsInGameThread() || !Player.HasAuthority() || !Validate(Value))
        {
            return false;
        }
        Player.PersistentPlayerId = Value.PlayerId;
        Player.Inventory = Value.Inventory;
        return true;
    }

    bool TransferHome(FArchive& Ar)
    {
        FFFInventory& Items = Record.Inventory;
        FFFHomestead& Home = Record.Home;
        Ar << Items.ClaimedNodes << Items.Revision;
        for (int32 Index = 0; Index < 2; ++Index) // Ore, timber
        {
            Ar << Items.Pack[Index] << Items.Stash[Index] << Items.External[Index] << Home.Stored[Index];
        }
        uint8 Equipped = Items.bEquipped;
        Ar << Items.Pack[static_cast<int32>(EFFItem::Sword)] << Items.Quality << Items.Durability << Items.Proficiency;
        Ar << Equipped << Record.WarmthSeconds;
        if (Equipped > 1)
        {
            return false;
        }
        Items.bEquipped = Equipped != 0;
        for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
        {
            FVector& Location = Home.Locations[Index];
            Ar << Home.PieceIds[Index] << Location.X << Location.Y << Location.Z;
        }
        return !Ar.IsError();
    }

    bool Transfer(FArchive& Ar, bool bLegacy)
    {
        using namespace FFRegionSave;
        const int32 PayloadBytes = (bLegacy ? LegacyBytes : SnapshotBytes) - 4;
        uint32 Magic = RegionMagic;
        uint32 Version = SchemaVersion;
        uint32 Layout = ValleyLayout;
        uint32 Deposit = HomeNodes;
        Ar << Magic << Version << Layout << Deposit << Record.WorldId << Record.PlayerId;
        if (Ar.IsError() || Magic != RegionMagic || Version != (bLegacy ? 1u : SchemaVersion)
            || Layout != (bLegacy ? 1u : ValleyLayout) || Deposit != (bLegacy ? ValleyIronId : HomeNodes)
            || !Record.WorldId.IsValid() || !Record.PlayerId.IsValid())
        {
            return false;
        }

        // Only a known format and owner can qualify as repairable after an interrupted write.
        if (Ar.IsLoading())
        {
            State = EState::Damaged;
            if (Bytes.Num() != PayloadBytes + 4)
            {
                return false;
            }
            uint32 Expected = 0;
            FMemory::Memcpy(&Expected, Bytes.GetData() + PayloadBytes, sizeof(Expected));
            if (Expected != FCrc::MemCrc32(Bytes.GetData(), PayloadBytes))
            {
                return false;
            }
            State = EState::Protected;
        }

        Ar << Generation << Record.Position.X << Record.Position.Y << Record.Position.Z << Record.Yaw;
        if (Ar.IsLoading())
        {
            Record.Home.bValley = true;
            Record.Home.Owner = Record.PlayerId;
            Record.Home.Position = Record.Position;
        }
        if (bLegacy)
        {
            uint8 Claimed = 0, Stored = 0;
            int32 Revision = 0;
            Ar << Claimed << Stored << Revision;
            if (!RestoreOre(Record.Inventory, Claimed, Stored, Revision))
            {
                return false;
            }
        }
        else if (!TransferHome(Ar))
        {
            return false;
        }
        return !Ar.IsError() && Generation > 0 && Ar.Tell() == PayloadBytes && Validate(Record);
    }

    void Read(const FString& Path, bool bLegacy)
    {
        if (!IFileManager::Get().FileExists(*Path))
        {
            return;
        }
        State = EState::Protected;
        TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path));
        const int32 MaxBytes = bLegacy ? FFRegionSave::LegacyBytes : FFRegionSave::SnapshotBytes;
        if (!File || File->TotalSize() < FFRegionSave::HeaderBytes || File->TotalSize() > MaxBytes)
        {
            return;
        }
        Bytes.SetNumUninitialized(static_cast<int32>(File->TotalSize()));
        File->Serialize(Bytes.GetData(), Bytes.Num());
        if (!File->Close() || File->IsError())
        {
            return;
        }
        FMemoryReader Reader(Bytes);
        if (Transfer(Reader, bLegacy))
        {
            State = EState::Valid;
        }
    }
};

namespace FFRegionSave
{
    namespace
    {
        struct FRegionPair
        {
            FFFRegionSnapshot Copies[2];
            int32 Current = INDEX_NONE;

            EResult Inspect(const FString& Slot)
            {
                using EState = FFFRegionSnapshot::EState;
                if (!IsInGameThread() || !IsRegionSlot(Slot))
                {
                    return EResult::Invalid;
                }
                Copies[0].Read(RegionPath(Slot, 0), IsLegacySlot(Slot));
                Copies[1].Read(RegionPath(Slot, 1), IsLegacySlot(Slot));
                const FFFRegionSnapshot& A = Copies[0];
                const FFFRegionSnapshot& B = Copies[1];
                if (A.State == EState::Valid && B.State == EState::Valid)
                {
                    if (!SameOwner(A.Record, B.Record) || A.Generation == B.Generation)
                    {
                        return EResult::Invalid;
                    }
                    Current = A.Generation > B.Generation ? 0 : 1;
                    return EResult::Success;
                }
                if (A.State != EState::Valid && B.State != EState::Valid)
                {
                    return A.State == EState::Missing && B.State == EState::Missing ? EResult::Missing : EResult::Invalid;
                }
                Current = A.State == EState::Valid ? 0 : 1;
                const FFFRegionSnapshot& Other = Copies[1 - Current];
                if (Other.State == EState::Missing)
                {
                    return EResult::Success;
                }
                return Other.State == EState::Damaged && SameOwner(Copies[Current].Record, Other.Record)
                    ? EResult::Recovered : EResult::Protected;
            }
        };
    }

    EResult Load(const FString& Slot, FRecord& Out)
    {
        FRegionPair Pair;
        const EResult Result = Pair.Inspect(Slot);
        if (Pair.Current != INDEX_NONE)
        {
            Out = Pair.Copies[Pair.Current].Record;
        }
        return Result;
    }

    EResult Save(const FString& Slot, const FRecord& Record)
    {
        if (IsRegionSlot(Slot) && IsLegacySlot(Slot))
        {
            return EResult::Protected;
        }
        FRegionPair Pair;
        const EResult Result = Pair.Inspect(Slot);
        if (Result == EResult::Protected || Result == EResult::Invalid)
        {
            return Result;
        }
        FFFRegionSnapshot Next;
        Next.Record = Record;
        Next.Generation = 1;
        if (Pair.Current != INDEX_NONE)
        {
            const FFFRegionSnapshot& Previous = Pair.Copies[Pair.Current];
            if (!SameOwner(Record, Previous.Record) || Previous.Generation == MAX_uint64)
            {
                return EResult::Invalid;
            }
            Next.Generation = Previous.Generation + 1;
        }
        FMemoryWriter Writer(Next.Bytes);
        if (!Next.Transfer(Writer, false))
        {
            return EResult::Invalid;
        }
        uint32 Checksum = FCrc::MemCrc32(Next.Bytes.GetData(), Next.Bytes.Num());
        Writer << Checksum;
        const FString Path = RegionPath(Slot, Pair.Current == 0 ? 1 : 0);
        if (Writer.IsError() || Next.Bytes.Num() != SnapshotBytes
            || !IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true)
            || !FFileHelper::SaveArrayToFile(Next.Bytes, *Path))
        {
            return EResult::WriteFailed;
        }
        FFFRegionSnapshot Readback;
        Readback.Read(Path, false);
        return Readback.State == FFFRegionSnapshot::EState::Valid && Readback.Bytes == Next.Bytes
            ? EResult::Success : EResult::WriteFailed;
    }

    bool Apply(AFFPlayerState& Player, const FRecord& Record)
    {
        return FFFRegionSnapshot::Apply(Player, Record);
    }

#if WITH_DEV_AUTOMATION_TESTS
    void RemoveTemporary(const FString& Slot)
    {
        if (IsRegionSlot(Slot, true))
        {
            IFileManager::Get().Delete(*RegionPath(Slot, 0));
            IFileManager::Get().Delete(*RegionPath(Slot, 1));
        }
    }
#endif
}
