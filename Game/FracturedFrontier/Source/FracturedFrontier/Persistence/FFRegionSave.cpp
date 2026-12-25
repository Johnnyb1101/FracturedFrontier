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
        constexpr uint32 SchemaVersion = 1;
        constexpr uint32 ValleyLayout = 1;
        constexpr uint32 ValleyIronId = 0x314E5249; // IRN1, mapped to inventory node 0 in layout 1
        constexpr int32 HeaderBytes = 48; // Four uint32 identifiers and two GUIDs.
        constexpr int32 PayloadBytes = HeaderBytes + 8 + 28 + 6; // Generation, pose and ore.
        constexpr int32 SnapshotBytes = PayloadBytes + 4; // Trailing CRC.

        bool IsRegionSlot(const FString& Slot, bool bTemporaryOnly = false)
        {
            for (const FString& Root : { FString(TEXT("FF_Region_Valley")), FString(TEXT("FF_Region_Valley_Recovery")) })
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
        FFFInventory Replayed;
        return Value.WorldId.IsValid() && Value.PlayerId.IsValid() && FMath::IsFinite(Value.Yaw)
            && FMath::IsWithinInclusive(Value.Position.X, -1300.0, 5100.0)
            && FMath::IsWithinInclusive(Value.Position.Y, -2200.0, 2200.0)
            && FMath::IsWithinInclusive(Value.Position.Z, 0.0, 500.0)
            && Items.IsValid() && RestoreOre(Replayed, Items.IsClaimed(0), Items.GetCount(EFFItem::Ore, true),
                Items.GetRevision()) && Replayed == Items;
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

    bool Transfer(FArchive& Ar)
    {
        using namespace FFRegionSave;
        uint32 Magic = RegionMagic;
        uint32 Version = SchemaVersion;
        uint32 Layout = ValleyLayout;
        uint32 Deposit = ValleyIronId;
        Ar << Magic << Version << Layout << Deposit << Record.WorldId << Record.PlayerId;
        if (Ar.IsError() || Magic != RegionMagic || Version != SchemaVersion || Layout != ValleyLayout
            || Deposit != ValleyIronId || !Record.WorldId.IsValid() || !Record.PlayerId.IsValid())
        {
            return false;
        }

        // Only a known format and owner can qualify as repairable after an interrupted write.
        if (Ar.IsLoading())
        {
            State = EState::Damaged;
            if (Bytes.Num() != SnapshotBytes)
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

        uint8 Claimed = Record.Inventory.IsClaimed(0);
        uint8 Stored = static_cast<uint8>(Record.Inventory.GetCount(EFFItem::Ore, true));
        int32 Revision = Record.Inventory.GetRevision();
        Ar << Generation << Record.Position.X << Record.Position.Y << Record.Position.Z << Record.Yaw;
        Ar << Claimed << Stored << Revision;
        return !Ar.IsError() && Generation > 0
            && (Ar.IsSaving() || (Ar.Tell() == PayloadBytes && RestoreOre(Record.Inventory, Claimed, Stored, Revision)))
            && Validate(Record);
    }

    void Read(const FString& Path)
    {
        if (!IFileManager::Get().FileExists(*Path))
        {
            return;
        }
        State = EState::Protected;
        TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path));
        if (!File || File->TotalSize() < FFRegionSave::HeaderBytes || File->TotalSize() > FFRegionSave::SnapshotBytes)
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
        if (Transfer(Reader))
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
                Copies[0].Read(RegionPath(Slot, 0));
                Copies[1].Read(RegionPath(Slot, 1));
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
        if (!Next.Transfer(Writer))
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
        Readback.Read(Path);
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
