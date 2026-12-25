#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Persistence/FFRegionSave.h"
#include "Serialization/MemoryWriter.h"

namespace
{
    struct FScopedRegionSave
    {
        const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString Slot = TEXT("FF_Region_Mine_") + Suffix;
        const FString Recovery = TEXT("FF_Region_Mine_Recovery_") + Suffix;
        const FString Home = TEXT("FF_Region_Home_") + Suffix;
        const FString HomeA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Home + TEXT("_A.sav"));
        const FString HomeB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Home + TEXT("_B.sav"));
        const FString Legacy = TEXT("FF_Region_Valley_") + Suffix;
        const FString LegacyA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Legacy + TEXT("_A.sav"));
        const FString LegacyB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Legacy + TEXT("_B.sav"));
        const FString A = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT("_A.sav"));
        const FString B = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT("_B.sav"));

        ~FScopedRegionSave()
        {
            FFRegionSave::RemoveTemporary(Slot);
            FFRegionSave::RemoveTemporary(Recovery);
            FFRegionSave::RemoveTemporary(Home);
            FFRegionSave::RemoveTemporary(Legacy);
        }
    };

    FFRegionSave::FRecord NewValleyRecord()
    {
        FFRegionSave::FRecord Record;
        Record.WorldId = FGuid::NewGuid();
        Record.PlayerId = FGuid::NewGuid();
        Record.Position = FVector(3200.5, 145.25, 96);
        Record.Yaw = -75.5f;
        Record.Home.bValley = true;
        Record.Home.Owner = Record.PlayerId;
        Record.Home.Position = Record.Position;
        return Record;
    }

    // Freeze the original wire format independently of the current writer.
    TArray<uint8> LegacyRegionBytes(FFRegionSave::FRecord Record)
    {
        TArray<uint8> Bytes;
        FMemoryWriter Writer(Bytes);
        uint32 Magic = 0x47524646, Version = 1, Layout = 1, Iron = 0x314E5249;
        uint64 Generation = 1;
        uint8 Claimed = 1, Stored = 1;
        int32 Revision = 3;
        Writer << Magic << Version << Layout << Iron << Record.WorldId << Record.PlayerId << Generation;
        Writer << Record.Position.X << Record.Position.Y << Record.Position.Z << Record.Yaw;
        Writer << Claimed << Stored << Revision;
        uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
        Writer << Checksum;
        return Bytes;
    }

    TArray<uint8> HomeRegionBytes(FFRegionSave::FRecord Record)
    {
        TArray<uint8> Bytes;
        FMemoryWriter Writer(Bytes);
        uint32 Magic = 0x47524646, Version = 2, Layout = 2, Nodes = 0x324D4954;
        uint64 Generation = 2;
        Writer << Magic << Version << Layout << Nodes << Record.WorldId << Record.PlayerId << Generation;
        Writer << Record.Position.X << Record.Position.Y << Record.Position.Z << Record.Yaw;
        // Node 2 yielded two timber. One was used to build the foundation.
        int32 Fields[] = {4, 2, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0};
        for (int32& Field : Fields) { Writer << Field; }
        uint8 Equipped = 0;
        float Warmth = 42.f;
        Writer << Equipped << Warmth;
        for (int32 Index = 0; Index < 5; ++Index)
        {
            FGuid Id = Index == 0 ? FGuid::NewGuid() : FGuid();
            FVector Point = Index == 0 ? FVector(0, 1000, 0) : FVector::ZeroVector;
            Writer << Id << Point.X << Point.Y << Point.Z;
        }
        uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
        Writer << Checksum;
        return Bytes;
    }

    bool RegionBytesEqual(const FString& Path, const TArray<uint8>& Expected)
    {
        TArray<uint8> Bytes;
        return FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes == Expected;
    }

    // Simulate an intact but incompatible snapshot, including a correct CRC.
    TArray<uint8> MutateRegionField(TArray<uint8> Bytes, int32 Offset)
    {
        Bytes[Offset] ^= 4;
        const int32 Payload = Bytes.Num() - 4;
        const uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Payload);
        FMemory::Memcpy(Bytes.GetData() + Payload, &Checksum, sizeof(Checksum));
        return Bytes;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionRoundTripTest, "FracturedFrontier.Region.Save.RoundTrip",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionRoundTripTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FRecord Out;
    TestTrue(TEXT("Starts empty"), Load(Fixture.Slot, Out) == EResult::Missing);
    TestTrue(TEXT("Disallow other slot names"), Save(Fixture.Slot + TEXT("_more"), Record) == EResult::Invalid);
    TestTrue(TEXT("Save unclaimed"), Save(Fixture.Slot, Record) == EResult::Success);
    FFFInventory& Items = Record.Inventory;
    TestTrue(TEXT("Mine once"), Items.TryGather(0, 0).IsEmpty());
    TestTrue(TEXT("Deposit both"), Items.TryTransfer(EFFItem::Ore, 2, true, 1).IsEmpty());
    TestTrue(TEXT("Withdraw one"), Items.TryTransfer(EFFItem::Ore, 1, false, 2).IsEmpty());
    Record.Position.X += 250.0;
    Record.Home.Position = Record.Position;
    TestTrue(TEXT("Save split"), Save(Fixture.Slot, Record) == EResult::Success);
    TestTrue(TEXT("Newest snapshot"), Load(Fixture.Slot, Out) == EResult::Success
        && Out.PlayerId == Record.PlayerId && Out.WorldId == Record.WorldId
        && Out.Position == Record.Position && Out.Yaw == Record.Yaw && Out.Inventory == Items);
    TestFalse(TEXT("Cannot mine twice"), Out.Inventory.TryGather(0, Out.Inventory.GetRevision()).IsEmpty());
    TestTrue(TEXT("Withdraw last"), Items.TryTransfer(EFFItem::Ore, 1, false, 3).IsEmpty());
    TestTrue(TEXT("Rotate to A"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Inventory == Items);

    FRecord Other = Record;
    Other.WorldId = FGuid::NewGuid();
    TestTrue(TEXT("Cannot replace world"), Save(Fixture.Slot, Other) == EResult::Invalid);
    Other = Record;
    Other.PlayerId = FGuid::NewGuid();
    Other.Home.Owner = Other.PlayerId;
    TestTrue(TEXT("Cannot replace player"), Save(Fixture.Slot, Other) == EResult::Invalid);
    Other = Record;
    Other.Position.Y = 2201.0;
    Other.Home.Position = Other.Position;
    TestTrue(TEXT("Cannot save outside valley"), Save(Fixture.Slot, Other) == EResult::Invalid);
    Other = Record;
    TestTrue(TEXT("Workshop-only node"), Other.Inventory.TryGather(4, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Cannot silently drop other claims"), Save(Fixture.Slot, Other) == EResult::Invalid);
    TestTrue(TEXT("Preserved previous state"), Load(Fixture.Slot, Out) == EResult::Success && Out.Inventory == Items);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionInterruptedTest, "FracturedFrontier.Region.Save.InterruptedAndCorrupt",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionInterruptedTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FRecord Out;
    TArray<uint8> First;
    TArray<uint8> Second;
    if (!TestTrue(TEXT("Write first"), Save(Fixture.Slot, Record) == EResult::Success
            && FFileHelper::LoadFileToArray(First, *Fixture.A))
        || !TestTrue(TEXT("Write second"), Record.Inventory.TryGather(0, 0).IsEmpty()
            && Save(Fixture.Slot, Record) == EResult::Success
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == 1129))
    {
        return false;
    }
    TArray<uint8> Partial = Second;
    Partial.SetNum(64);
    TestTrue(TEXT("Interrupted body"), FFileHelper::SaveArrayToFile(Partial, *Fixture.B));
    TestTrue(TEXT("No partial ore or depletion"), Load(Fixture.Slot, Out) == EResult::Recovered
        && Out.Inventory == FFFInventory());
    TestTrue(TEXT("Repair interrupted body"), Save(Fixture.Slot, Record) == EResult::Success);
    Second.Last() ^= 1;
    TestTrue(TEXT("Damage checksum"), FFileHelper::SaveArrayToFile(Second, *Fixture.B));
    TestTrue(TEXT("Use last intact snapshot"), Load(Fixture.Slot, Out) == EResult::Recovered
        && Out.Inventory == FFFInventory() && RegionBytesEqual(Fixture.A, First));
    Partial.SetNum(12);
    TestTrue(TEXT("Interrupted before owner"), FFileHelper::SaveArrayToFile(Partial, *Fixture.B));
    TestTrue(TEXT("Unknown owner is read-only"), Load(Fixture.Slot, Out) == EResult::Protected
        && Save(Fixture.Slot, Record) == EResult::Protected && RegionBytesEqual(Fixture.B, Partial));
    TestTrue(TEXT("Both unreadable"), FFileHelper::SaveArrayToFile(Partial, *Fixture.A));
    Out = Record;
    TestTrue(TEXT("No partial restore or replacement"), Load(Fixture.Slot, Out) == EResult::Invalid
        && Out.Inventory == Record.Inventory && Save(Fixture.Slot, Record) == EResult::Invalid
        && RegionBytesEqual(Fixture.A, Partial) && RegionBytesEqual(Fixture.B, Partial));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionProtectionTest, "FracturedFrontier.Region.Save.IncompatibleSnapshots",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionProtectionTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FRecord Out;
    TArray<uint8> First;
    TArray<uint8> Second;
    if (!TestTrue(TEXT("Write first"), Save(Fixture.Slot, Record) == EResult::Success
            && FFileHelper::LoadFileToArray(First, *Fixture.A))
        || !TestTrue(TEXT("Write second"), Record.Inventory.TryGather(0, 0).IsEmpty()
            && Save(Fixture.Slot, Record) == EResult::Success
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == 1129))
    {
        return false;
    }

    // Future schema, layout, node mapping, claims, chest, equipment and unsupported foundation.
    // Also reject malformed mine flags, invented ember, locker stock, cache count and unused cache slots.
    for (const int32 Offset : { 4, 8, 12, 84, 104, 140, 145, 353, 354, 355, 371, 383, 384 })
    {
        const TArray<uint8> Changed = MutateRegionField(Second, Offset);
        TestTrue(TEXT("Install incompatible generation"), FFileHelper::SaveArrayToFile(Changed, *Fixture.B));
        TestTrue(TEXT("Read-only fallback"), Load(Fixture.Slot, Out) == EResult::Protected
            && Out.Inventory == FFFInventory() && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId);
        TestTrue(TEXT("Both originals preserved"), Save(Fixture.Slot, Record) == EResult::Protected
            && RegionBytesEqual(Fixture.A, First) && RegionBytesEqual(Fixture.B, Changed));
    }
    TestTrue(TEXT("Save separate recovery copy"), Save(Fixture.Recovery, Record) == EResult::Success
        && Load(Fixture.Recovery, Out) == EResult::Success && Out.Inventory == Record.Inventory
        && Load(Fixture.Slot, Out) == EResult::Protected && Out.Inventory == FFFInventory());

    for (const int32 Offset : { 16, 32 }) // World and player IDs
    {
        const TArray<uint8> Changed = MutateRegionField(Second, Offset);
        TestTrue(TEXT("Install conflicting identity"), FFileHelper::SaveArrayToFile(Changed, *Fixture.B));
        Out = Record;
        TestTrue(TEXT("Conflicting identities cannot be merged"), Load(Fixture.Slot, Out) == EResult::Invalid
            && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Out.Inventory == Record.Inventory
            && Save(Fixture.Slot, Record) == EResult::Invalid && RegionBytesEqual(Fixture.B, Changed));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionMigrationTest, "FracturedFrontier.Region.Save.LegacyImport",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionMigrationTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    const FRecord Original = NewValleyRecord();
    const TArray<uint8> Bytes = LegacyRegionBytes(Original);
    if (!TestTrue(TEXT("Install original valley snapshot"), Bytes.Num() == 94
        && IFileManager::Get().MakeDirectory(*FPaths::GetPath(Fixture.LegacyA), true)
        && FFileHelper::SaveArrayToFile(Bytes, *Fixture.LegacyA)))
    {
        return false;
    }
    FRecord Out;
    TestTrue(TEXT("Mine slot starts empty"), Load(Fixture.Slot, Out) == EResult::Missing);
    TestTrue(TEXT("Import identity, pose, split ore and empty home"), Load(Fixture.Legacy, Out) == EResult::Success
        && Out.WorldId == Original.WorldId && Out.PlayerId == Original.PlayerId
        && Out.Position == Original.Position && Out.Yaw == Original.Yaw
        && Out.Inventory.IsClaimed(0) && Out.Inventory.GetRevision() == 3
        && Out.Inventory.GetCount(EFFItem::Ore) == 1 && Out.Inventory.GetCount(EFFItem::Ore, true) == 1
        && Out.Home.bValley && Out.Home.Owner == Out.PlayerId && Out.Home.Position == Out.Position
        && !Out.Home.Has(EFFPiece::Foundation) && Out.WarmthSeconds == 0.f);
    TestTrue(TEXT("Save imported progress separately"), Save(Fixture.Legacy, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && RegionBytesEqual(Fixture.LegacyA, Bytes)
        && !IFileManager::Get().FileExists(*Fixture.LegacyB));
    for (const int32 Offset : { 4, 8, 12, 84 })
    {
        const TArray<uint8> Changed = MutateRegionField(Bytes, Offset);
        TestTrue(TEXT("Read-only fallback for incompatible legacy copy"),
            FFileHelper::SaveArrayToFile(Changed, *Fixture.LegacyB)
            && Load(Fixture.Legacy, Out) == EResult::Protected && Out.Inventory.GetRevision() == 3
            && Save(Fixture.Legacy, Out) == EResult::Protected
            && RegionBytesEqual(Fixture.LegacyA, Bytes) && RegionBytesEqual(Fixture.LegacyB, Changed));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionHomeImportTest, "FracturedFrontier.Region.Save.HomeImport",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionHomeImportTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    const TArray<uint8> Original = HomeRegionBytes(Record);
    if (!TestTrue(TEXT("Install frozen v2 home"), Original.Num() == 349
        && IFileManager::Get().MakeDirectory(*FPaths::GetPath(Fixture.HomeA), true)
        && FFileHelper::SaveArrayToFile(Original, *Fixture.HomeA)))
    {
        return false;
    }
    FRecord Out;
    TestTrue(TEXT("Preserve v2 home, identity and warmth"), Load(Fixture.Home, Out) == EResult::Success
        && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Out.Position == Record.Position
        && Out.Inventory.GetCount(EFFItem::Timber) == 1 && Out.Home.Has(EFFPiece::Foundation)
        && Out.WarmthSeconds == 42.f && Out.Health == 100.f && !Out.Home.bMineCleared && !Out.Home.bFieldActive);
    TestTrue(TEXT("Upgrade separately"), Save(Fixture.Home, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && RegionBytesEqual(Fixture.HomeA, Original)
        && !IFileManager::Get().FileExists(*Fixture.HomeB));
    Record.Position.X = 6000.;
    const TArray<uint8> Outside = HomeRegionBytes(Record);
    TestTrue(TEXT("New bounds cannot validate old data"), FFileHelper::SaveArrayToFile(Outside, *Fixture.HomeB)
        && Load(Fixture.Home, Out) == EResult::Protected && RegionBytesEqual(Fixture.HomeB, Outside));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionMineSaveTest, "FracturedFrontier.Region.Save.MineRecovery",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionMineSaveTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FFFInventory& Items = Record.Inventory;
    FFFHomestead& Home = Record.Home;
    Record.Position.X = 7500.;
    Home.Position = Record.Position;
    Record.Health = 31.5f;
    const FVector Floor(6900., 100., 0.);
    FRecord Out;
    TestTrue(TEXT("Death before claiming drops both ore in one transaction"), Items.TryGather(0, 0).IsEmpty()
        && Home.TryDeath(Items, 1, Floor).IsEmpty() && Save(Fixture.Slot, Record) == EResult::Success);
    Home.bMineCleared = true;
    TestTrue(TEXT("Victory persists before claim"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Home.bMineCleared && !Out.Home.bFieldActive);
    if (!TestTrue(TEXT("Second death with reward, worn sword and separate locker"),
        Home.TryClaimMine(Items, Items.GetRevision()).IsEmpty()
        && Home.TryMineStore(Items, EFFItem::Ember, false, Items.GetRevision()).IsEmpty()
        && Items.TryGather(1, Items.GetRevision()).IsEmpty() && Items.TryGather(2, Items.GetRevision()).IsEmpty()
        && Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
        && Items.TryEquip(Items.GetRevision()).IsEmpty()
        && Home.TryMineStore(Items, EFFItem::Timber, true, Items.GetRevision()).IsEmpty()
        && Home.TryDeath(Items, 2, Floor).IsEmpty() && Home.Caches.Num() == 2))
    {
        return false;
    }
    TestTrue(TEXT("Restored live state and both cache histories"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Inventory == Items && Out.Health == Record.Health
        && Out.Home.bFieldActive && Out.Home.Life == 3 && Out.Home.MineStored[1] == 1
        && Out.Home.Caches.Num() == 2 && Out.Home.Caches[0].Id == Home.Caches[0].Id
        && !Out.Home.Caches[0].bHadFieldAnchor && Out.Home.Caches[1].bHadFieldAnchor
        && Out.Home.Caches[1].Id == Home.Caches[1].Id && Out.Home.Caches[1].Items[3] == 1);
    Record.Health = 0.f;
    TestTrue(TEXT("Reject unfinished respawn"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Health = 101.f;
    TestTrue(TEXT("Reject excess health"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Health = 100.f;
    Home.bMineCleared = false;
    TestTrue(TEXT("Claim requires victory"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Home.bMineCleared = true;
    Home.MineStored[3] = 1;
    TestTrue(TEXT("Reject duplicated reward"), Save(Fixture.Slot, Record) == EResult::Invalid);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionHomeSaveTest, "FracturedFrontier.Region.Save.BuiltHome",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionHomeSaveTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FFFInventory& Items = Record.Inventory;
    FFFHomestead& Home = Record.Home;
    for (int32 Node = 0; Node < 4; ++Node)
    {
        TestTrue(TEXT("Gather each authored node"), Items.TryGather(Node, Items.GetRevision()).IsEmpty());
    }
    const FVector Base(0, 1000, 0);
    TestTrue(TEXT("Place foundation and chest"),
        Home.TryBuild(Items, EFFPiece::Foundation, Base, Items.GetRevision()).IsEmpty()
        && Home.TryBuild(Items, EFFPiece::Chest, FVector(500, 1000, 0), Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Separate storage"), Items.TryTransfer(EFFItem::Ore, 2, true, Items.GetRevision()).IsEmpty()
        && Home.TryStore(Items, EFFItem::Ore, true, Items.GetRevision()).IsEmpty());
    FRecord Out;
    TestTrue(TEXT("Pack, stash and chest round trip"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Inventory == Items
        && Out.Inventory.GetCount(EFFItem::Ore) == 1 && Out.Inventory.GetCount(EFFItem::Ore, true) == 2
        && Out.Home.GetStored(EFFItem::Ore) == 1);
    TestTrue(TEXT("Retrieve ingredients"), Items.TryTransfer(EFFItem::Ore, 2, false, Items.GetRevision()).IsEmpty()
        && Home.TryStore(Items, EFFItem::Ore, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Finish home"),
        Home.TryBuild(Items, EFFPiece::Shelter, Base, Items.GetRevision()).IsEmpty()
        && Home.TryBuild(Items, EFFPiece::Fire, FVector(-500, 1000, 0), Items.GetRevision()).IsEmpty()
        && Home.TryBuild(Items, EFFPiece::Anchor, FVector(0, 1500, 0), Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Forge and equip"), Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
        && Items.TryEquip(Items.GetRevision()).IsEmpty());
    Record.WarmthSeconds = 72.5f;
    TestTrue(TEXT("Equipment and warmth round trip"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Inventory == Items
        && Out.WarmthSeconds == Record.WarmthSeconds && Out.Home.Owner == Record.PlayerId);
    for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
    {
        TestTrue(TEXT("Restored piece identity and location"), Out.Home.PieceIds[Index].IsValid()
            && Out.Home.PieceIds[Index] == Home.PieceIds[Index] && Out.Home.Locations[Index] == Home.Locations[Index]);
    }
    FRecord Bad = Record;
    Bad.Home.Owner = FGuid::NewGuid();
    TestTrue(TEXT("Reject wrong owner"), Save(Fixture.Slot, Bad) == EResult::Invalid);
    Bad = Record;
    Bad.Home.Stored[0] = 1;
    TestTrue(TEXT("Reject duplicated material"), Save(Fixture.Slot, Bad) == EResult::Invalid);
    Bad = Record;
    Bad.Home.Locations[static_cast<int32>(EFFPiece::Anchor)] = Base;
    TestTrue(TEXT("Reject overlapping pieces"), Save(Fixture.Slot, Bad) == EResult::Invalid);
    Bad = Record;
    Bad.WarmthSeconds = 91.f;
    TestTrue(TEXT("Reject excess warmth"), Save(Fixture.Slot, Bad) == EResult::Invalid);
    TestTrue(TEXT("Preserve valid home"), Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory == Items && Out.Home.Has(EFFPiece::Anchor) && Out.WarmthSeconds == Record.WarmthSeconds);
    return true;
}

#endif
