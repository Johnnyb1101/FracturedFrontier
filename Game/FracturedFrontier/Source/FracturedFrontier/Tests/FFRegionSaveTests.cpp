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
        const FString Slot = TEXT("FF_Region_Home_") + Suffix;
        const FString Recovery = TEXT("FF_Region_Home_Recovery_") + Suffix;
        const FString Legacy = TEXT("FF_Region_Valley_") + Suffix;
        const FString LegacyA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Legacy + TEXT("_A.sav"));
        const FString LegacyB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Legacy + TEXT("_B.sav"));
        const FString A = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT("_A.sav"));
        const FString B = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT("_B.sav"));

        ~FScopedRegionSave()
        {
            FFRegionSave::RemoveTemporary(Slot);
            FFRegionSave::RemoveTemporary(Recovery);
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
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == 349))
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
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == 349))
    {
        return false;
    }

    // Future schema, layout, node mapping, claims, chest, equipment and unsupported foundation.
    for (const int32 Offset : { 4, 8, 12, 84, 104, 140, 145 })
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
    TestTrue(TEXT("Home slot starts empty"), Load(Fixture.Slot, Out) == EResult::Missing);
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
