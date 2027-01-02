#include "Persistence/FFRegionSave.h"

#include "Async/Async.h"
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
        constexpr uint32 SchemaVersion = 7;
        constexpr uint32 NightNodes = 0x3454474E; // NGT4, unchanged since Night
        constexpr uint32 MineNodes = 0x334E494D; // MIN3, home nodes plus Warden reward 6
        constexpr uint32 ValleyIronId = 0x314E5249; // IRN1, mapped to inventory node 0 in layout 1
        constexpr uint32 HomeNodes = 0x324D4954; // TIM2, ore 0/1 and timber 2/3 in layout 2
        constexpr int32 HeaderBytes = 48; // Four uint32 identifiers and two GUIDs.
        constexpr int32 CommonBytes = HeaderBytes + 8 + 28; // Generation and pose.
        constexpr int32 LegacyBytes = CommonBytes + 6 + 4; // Ore and CRC.
        // Claims/revision, two materials in four ledgers, sword, warmth, five GUID/position pairs, CRC.
        constexpr int32 HomeBytes = CommonBytes + 8 + 32 + 17 + 4 + 5 * 40 + 4;
        // Health, life, two flags, ember ledgers, three locker counts, cache count and fixed slots.
        constexpr int32 MineBytes = HomeBytes + 8 + 2 + 16 + 12 + 1 + FFFHomestead::MaxCaches * (40 + 16 + 1);
        static_assert(MineBytes == 1129);
        // Clock, herb ledgers, packed tonic and effect, rested awards, choices and text.
        constexpr int32 NightBytes = MineBytes + 8 + 16 + 4 + 4 + 2 + 1 + 1;
        static_assert(NightBytes == 1165);
        constexpr int32 BossBytes = NightBytes + 2; // Bell Seal and completed scenes.
        constexpr int32 SnapshotBytes = BossBytes + 1; // v6 and v7 share the same bytes but different stack limits.
        static_assert(SnapshotBytes == 1168);
        static_assert(FFFHomestead::PieceCount == 5);

        uint32 SlotVersion(const FString& Slot)
        {
            if (Slot.StartsWith(TEXT("FF_Region_Valley"), ESearchCase::CaseSensitive)) { return 1; }
            if (Slot.StartsWith(TEXT("FF_Region_Home"), ESearchCase::CaseSensitive)) { return 2; }
            if (Slot.StartsWith(TEXT("FF_Region_Mine"), ESearchCase::CaseSensitive)) { return 3; }
            if (Slot.StartsWith(TEXT("FF_Region_Night"), ESearchCase::CaseSensitive)) { return 4; }
            if (Slot.StartsWith(TEXT("FF_Region_Boss"), ESearchCase::CaseSensitive)) { return 5; }
            if (Slot.StartsWith(TEXT("FF_Region_Equipment"), ESearchCase::CaseSensitive)) { return 6; }
            return SchemaVersion;
        }

        int32 FormatBytes(uint32 Version)
        {
            return Version == 1 ? LegacyBytes : Version == 2 ? HomeBytes : Version == 3 ? MineBytes
                : Version == 4 ? NightBytes : Version == 5 ? BossBytes : SnapshotBytes;
        }

        bool IsRegionSlot(const FString& Slot, bool bTemporaryOnly = false)
        {
            for (const FString& Root : { FString(TEXT("FF_Region_Valley")), FString(TEXT("FF_Region_Valley_Recovery")),
                FString(TEXT("FF_Region_Home")), FString(TEXT("FF_Region_Home_Recovery")),
                FString(TEXT("FF_Region_Mine")), FString(TEXT("FF_Region_Mine_Recovery")),
                FString(TEXT("FF_Region_Night")), FString(TEXT("FF_Region_Night_Recovery")),
                FString(TEXT("FF_Region_Boss")), FString(TEXT("FF_Region_Boss_Recovery")),
                FString(TEXT("FF_Region_Equipment")), FString(TEXT("FF_Region_Equipment_Recovery")),
                FString(TEXT("FF_Region_Pack")), FString(TEXT("FF_Region_Pack_Recovery")) })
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

    static bool Validate(const FFRegionSave::FRecord& Value, uint32 Version = FFRegionSave::SchemaVersion)
    {
        const FFFInventory& Items = Value.Inventory;
        const FFFHomestead& Home = Value.Home;
        const bool bMine = Version >= 3;
        const bool bNight = Version >= 4;
        if (!Home.IsValid(Items) || (!bMine && (Home.Life != 1 || Home.bFieldActive || Home.bMineCleared
            || !Home.Caches.IsEmpty() || Items.Durability != Items.GetMaxDurability())))
        {
            return false;
        }
        // The sole sword may be bound while packed. Equipped means its binding is active.
        const bool bBound = Value.SwordSlot != EFFQuickSlot::None;
        if ((!bBound && Items.IsEquipped())
            || (bBound && (!FFEquipment::IsMainSlot(Value.SwordSlot) || !FFEquipment::OwnsSword(Items))))
        {
            return false;
        }
        // Home validates the current valley and court. Older layouts end at the valley wall.
        if (Version < 5 && (Value.Position.Y > 2200. || (!bMine && Value.Position.X > 5100.)
            || Home.Caches.ContainsByPredicate([](const FFFCache& Cache) { return Cache.Location.Y > 2200.; })))
        {
            return false;
        }
        if (bNight)
        {
            if (!Value.Progress.IsValid(Items, Home)
                || Items.GetCount(EFFItem::Tonic, true) || Items.GetCount(EFFItem::Tonic) > 1
                || !FMath::IsFinite(Value.TonicSeconds)
                || !FMath::IsWithinInclusive(Value.TonicSeconds, 0.f, Value.Progress.bReadText ? 90.f : 60.f)
                || (Value.TonicSeconds > 0.f && Items.GetTonicsUsed() != 1))
            {
                return false;
            }
        }
        else if (Home.ClockSeconds != 60.0 || Items.Quality > 1 || Items.Proficiency != Items.Quality)
        {
            return false;
        }
        const int32 AllowedNodes = bNight ? 0x6f : bMine ? 0x4f : 0xf;
        // A single death can deposit several units. Count each remaining cache once.
        int32 MinimumRevision = static_cast<int32>(FMath::CountBits(static_cast<uint32>(Items.ClaimedNodes)))
            + Items.GetSlots(true) + Items.Proficiency + Items.bEquipped + Home.Caches.Num()
            + Home.MineStored[0] + Home.MineStored[1] + Items.GetTonicsUsed();
        for (const FGuid& Piece : Home.PieceIds) { MinimumRevision += Piece.IsValid(); }
        for (int32 Amount : Home.Stored) { MinimumRevision += Amount; }
        return Value.WorldId.IsValid() && Value.PlayerId.IsValid() && FMath::IsFinite(Value.Yaw)
            && FMath::IsFinite(Value.VigorSeconds) && FMath::IsWithinInclusive(Value.VigorSeconds, 0.f, bNight ? 600.f : 90.f)
            && Home.bValley && Home.Owner == Value.PlayerId && Home.Position == Value.Position
            && FMath::IsFinite(Value.Health) && Value.Health > 0.f && Value.Health <= (bNight ? Value.Progress.MaxHealth() : 100.f)
            && (Items.ClaimedNodes & ~AllowedNodes) == 0
            && !Items.GetCount(EFFItem::Sword, true) && Items.Revision >= MinimumRevision;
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
        // V2 and V3 warmth carries over as the exact remaining seconds of vigor.
        Ar << Equipped << Record.VigorSeconds;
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

    bool TransferMine(FArchive& Ar)
    {
        FFFInventory& Items = Record.Inventory;
        FFFHomestead& Home = Record.Home;
        uint8 Cleared = Home.bMineCleared, Claimed = Home.bFieldActive;
        Ar << Record.Health << Home.Life << Cleared << Claimed;
        if (Cleared > 1 || Claimed > 1) { return false; }
        Home.bMineCleared = Cleared != 0;
        Home.bFieldActive = Claimed != 0;
        constexpr int32 Ember = static_cast<int32>(EFFItem::Ember);
        Ar << Items.Pack[Ember] << Items.Stash[Ember] << Items.External[Ember] << Home.Stored[Ember];
        Ar << Home.MineStored[0] << Home.MineStored[1] << Home.MineStored[Ember];
        uint8 Count = static_cast<uint8>(Home.Caches.Num());
        Ar << Count;
        if (Count > FFFHomestead::MaxCaches) { return false; }
        if (Ar.IsLoading()) { Home.Caches.SetNum(Count); }
        for (int32 Index = 0; Index < FFFHomestead::MaxCaches; ++Index)
        {
            FFFCache Empty;
            FFFCache& Cache = Index < Count ? Home.Caches[Index] : Empty;
            uint8 HadAnchor = Cache.bHadFieldAnchor;
            Ar << Cache.Id << Cache.Location.X << Cache.Location.Y << Cache.Location.Z;
            for (int32& Amount : Cache.Items) { Ar << Amount; }
            Ar << HadAnchor;
            if (HadAnchor > 1 || (Index >= Count && (Cache.Id.IsValid() || Cache.Location != FVector::ZeroVector
                || Cache.Items[0] || Cache.Items[1] || Cache.Items[2] || Cache.Items[3] || HadAnchor)))
            {
                return false;
            }
            Cache.bHadFieldAnchor = HadAnchor != 0;
        }
        return !Ar.IsError();
    }

    bool TransferNight(FArchive& Ar)
    {
        constexpr int32 Herb = static_cast<int32>(EFFItem::Herb);
        FFFInventory& Items = Record.Inventory;
        Ar << Record.Home.ClockSeconds;
        Ar << Items.Pack[Herb] << Items.Stash[Herb] << Items.External[Herb] << Record.Home.Stored[Herb];
        Ar << Items.Pack[static_cast<int32>(EFFItem::Tonic)] << Record.TonicSeconds;
        uint8 ReadText = Record.Progress.bReadText;
        Ar << Record.Progress.RestedAwards << Record.Progress.Choices << ReadText;
        if (Ar.IsError() || ReadText > 1) { return false; }
        Record.Progress.bReadText = ReadText != 0;
        return true;
    }

    bool TransferBoss(FArchive& Ar)
    {
        uint8 Seal = Record.Progress.bBellSeal;
        Ar << Seal << Record.Progress.SeenScenes;
        if (Ar.IsError() || Seal > 1) { return false; }
        Record.Progress.bBellSeal = Seal != 0;
        return true;
    }

    bool Transfer(FArchive& Ar, uint32 ExpectedVersion)
    {
        using namespace FFRegionSave;
        const int32 PayloadBytes = FormatBytes(ExpectedVersion) - 4;
        uint32 Magic = RegionMagic;
        uint32 Version = SchemaVersion;
        uint32 Layout = SchemaVersion;
        uint32 Deposit = NightNodes;
        Ar << Magic << Version << Layout << Deposit << Record.WorldId << Record.PlayerId;
        if (Ar.IsError() || Magic != RegionMagic || Version != ExpectedVersion
            || Layout != ExpectedVersion
            || Deposit != (Version == 1 ? ValleyIronId : Version == 2 ? HomeNodes : Version == 3 ? MineNodes : NightNodes)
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
            // Only v7+ can contain a fifth stack on disk. Validate older saves with their original limit.
            if (Version >= 7) { Record.Inventory.EnableJourneyPack(); }
            Record.Home.bValley = true;
            Record.Home.Owner = Record.PlayerId;
            Record.Home.Position = Record.Position;
        }
        if (Version == 1)
        {
            uint8 Claimed = 0, Stored = 0;
            int32 Revision = 0;
            Ar << Claimed << Stored << Revision;
            if (!RestoreOre(Record.Inventory, Claimed, Stored, Revision))
            {
                return false;
            }
        }
        else if (!TransferHome(Ar) || (Version >= 3 && !TransferMine(Ar))
            || (Version >= 4 && !TransferNight(Ar)) || (Version >= 5 && !TransferBoss(Ar)))
        {
            return false;
        }
        // Legacy saves and callers had only the equipped flag. Never infer a missing binding on a v6 or later read.
        if ((Version < 6 || Ar.IsSaving()) && Record.Inventory.IsEquipped() && Record.SwordSlot == EFFQuickSlot::None)
        {
            Record.SwordSlot = EFFQuickSlot::Main1;
        }
        if (Version >= 6)
        {
            uint8 Slot = static_cast<uint8>(Record.SwordSlot);
            Ar << Slot;
            Record.SwordSlot = static_cast<EFFQuickSlot>(Slot);
        }
        return !Ar.IsError() && Generation > 0 && Ar.Tell() == PayloadBytes && Validate(Record, Version);
    }

    void Read(const FString& Path, uint32 ExpectedVersion)
    {
        if (!IFileManager::Get().FileExists(*Path))
        {
            return;
        }
        State = EState::Protected;
        TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path));
        const int32 MaxBytes = FFRegionSave::FormatBytes(ExpectedVersion);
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
        if (Transfer(Reader, ExpectedVersion))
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
                Copies[0].Read(RegionPath(Slot, 0), SlotVersion(Slot));
                Copies[1].Read(RegionPath(Slot, 1), SlotVersion(Slot));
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
            // Grant the Journey capacity only after the source generation passed validation.
            Out.Inventory.EnableJourneyPack();
        }
        return Result;
    }

    static bool WriteFileBytes(const FString& Path, const TArray<uint8>& Bytes)
    {
        return IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true)
            && FFileHelper::SaveArrayToFile(Bytes, *Path);
    }

    static EResult VerifyWrite(const FString& Path, const TArray<uint8>& Expected)
    {
        FFFRegionSnapshot Readback;
        Readback.Read(Path, SchemaVersion);
        return Readback.State == FFFRegionSnapshot::EState::Valid && Readback.Bytes == Expected
            ? EResult::Success : EResult::WriteFailed;
    }

    EResult FManualSave::Finish()
    {
        if (!IsInGameThread() || !IsPending()) { return EResult::Invalid; }
        // Only conflicting operations wait. Normal ticks call Finish once the worker is ready.
        const TArray<uint8>& Expected = Write.Get();
        const EResult Result = Expected.IsEmpty() ? EResult::WriteFailed : VerifyWrite(Path, Expected);
        Write.Reset();
        Path.Reset();
        return Result;
    }

    EResult Save(const FString& Slot, const FRecord& Record, FManualSave* Manual)
    {
        if (Manual && Manual->IsPending()) { return EResult::Invalid; }
        if (IsRegionSlot(Slot) && SlotVersion(Slot) != SchemaVersion)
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
        if (!Next.Transfer(Writer, SchemaVersion))
        {
            return EResult::Invalid;
        }
        uint32 Checksum = FCrc::MemCrc32(Next.Bytes.GetData(), Next.Bytes.Num());
        Writer << Checksum;
        const FString Path = RegionPath(Slot, Pair.Current == 0 ? 1 : 0);
        if (Writer.IsError() || Next.Bytes.Num() != SnapshotBytes) { return EResult::WriteFailed; }
        if (!Manual)
        {
            return WriteFileBytes(Path, Next.Bytes) ? VerifyWrite(Path, Next.Bytes) : EResult::WriteFailed;
        }

        // No actors, slot decisions or game-thread callbacks on the worker. Return the original
        // bytes for verification without making a second copy. A valid snapshot is never empty.
        Manual->Path = Path;
        Manual->Write = Async(EAsyncExecution::ThreadPool, [Path, Bytes = MoveTemp(Next.Bytes)]() mutable
        {
            if (!WriteFileBytes(Path, Bytes)) { Bytes.Reset(); }
            return MoveTemp(Bytes);
        });
        return EResult::Pending;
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
