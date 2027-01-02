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
        const FString Slot = TEXT("FF_Region_Pack_") + Suffix;
        const FString Recovery = TEXT("FF_Region_Pack_Recovery_") + Suffix;
        const FString Equipment = TEXT("FF_Region_Equipment_") + Suffix;
        const FString EquipmentA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Equipment + TEXT("_A.sav"));
        const FString EquipmentB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Equipment + TEXT("_B.sav"));
        const FString Boss = TEXT("FF_Region_Boss_") + Suffix;
        const FString BossA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Boss + TEXT("_A.sav"));
        const FString BossB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Boss + TEXT("_B.sav"));
        const FString Night = TEXT("FF_Region_Night_") + Suffix;
        const FString NightA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Night + TEXT("_A.sav"));
        const FString NightB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Night + TEXT("_B.sav"));
        const FString Mine = TEXT("FF_Region_Mine_") + Suffix;
        const FString MineA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Mine + TEXT("_A.sav"));
        const FString MineB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Mine + TEXT("_B.sav"));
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
            FFRegionSave::RemoveTemporary(Equipment);
            FFRegionSave::RemoveTemporary(Boss);
            FFRegionSave::RemoveTemporary(Night);
            FFRegionSave::RemoveTemporary(Mine);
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

    // A claimed outpost with its original ember in the locker and one ore cache.
    TArray<uint8> MineRegionBytes(FFRegionSave::FRecord Record, float Warmth = 90.f, float Health = 56.f,
        FVector Point = FVector(5000., 100., 0.))
    {
        TArray<uint8> Bytes;
        FMemoryWriter Writer(Bytes);
        uint32 Magic = 0x47524646, Version = 3, Layout = 3, Nodes = 0x334E494D;
        uint64 Generation = 3;
        Writer << Magic << Version << Layout << Nodes << Record.WorldId << Record.PlayerId << Generation;
        Writer << Record.Position.X << Record.Position.Y << Record.Position.Z << Record.Yaw;
        int32 Fields[] = {65, 3, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        for (int32& Field : Fields) { Writer << Field; }
        uint8 Equipped = 0;
        Writer << Equipped << Warmth;
        uint8 NoBuildings[5 * 40] = {};
        Writer.Serialize(NoBuildings, sizeof(NoBuildings));
        int32 Life = 2;
        uint8 Cleared = 1, Claimed = 1, Count = 1;
        Writer << Health << Life << Cleared << Claimed;
        int32 Materials[] = {0, 0, 1, 0, 0, 0, 1};
        for (int32& Amount : Materials) { Writer << Amount; }
        FGuid CacheId = FGuid::NewGuid();
        Writer << Count << CacheId << Point.X << Point.Y << Point.Z;
        int32 Ore = 2, Empty = 0;
        Writer << Ore << Empty << Empty << Empty << Claimed;
        uint8 Unused[12 * 57] = {};
        Writer.Serialize(Unused, sizeof(Unused));
        uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
        Writer << Checksum;
        return Bytes;
    }

    // Freeze both a new journey and its first two harvests in the original v4 layout.
    TArray<uint8> NightRegionBytes(FFRegionSave::FRecord Record, bool bHarvested)
    {
        TArray<uint8> Bytes;
        FMemoryWriter Writer(Bytes);
        uint32 Magic = 0x47524646, Version = 4, Layout = 4, Nodes = 0x3454474E;
        uint64 Generation = bHarvested ? 2 : 1;
        Writer << Magic << Version << Layout << Nodes << Record.WorldId << Record.PlayerId << Generation;
        Writer << Record.Position.X << Record.Position.Y << Record.Position.Z << Record.Yaw;
        int32 Count = bHarvested ? 2 : 0;
        int32 Claims = bHarvested ? 0x21 : 0; // Ore 0 and herb 5, two units each.
        Writer << Claims << Count << Count; // Claims, revision, packed ore.
        uint8 EmptyHome[11 * 4 + 1] = {}; // Remaining ledgers, sword and equipped flag.
        float Vigor = bHarvested ? 450.f : 0.f;
        Writer.Serialize(EmptyHome, sizeof(EmptyHome));
        Writer << Vigor;
        uint8 NoBuildings[5 * 40] = {};
        Writer.Serialize(NoBuildings, sizeof(NoBuildings));
        float Health = 100.f;
        int32 Life = 1;
        Writer << Health << Life;
        uint8 EmptyMine[2 + 7 * 4 + 1 + 13 * 57] = {};
        Writer.Serialize(EmptyMine, sizeof(EmptyMine));
        double Clock = bHarvested ? 182.5 : 60.;
        int32 Empty = 0;
        float Tonic = 0.f;
        uint16 Rested = bHarvested ? 0x20 : 0;
        uint8 Choices = 0, Read = bHarvested;
        Writer << Clock << Count << Empty << Empty << Empty << Empty << Tonic << Rested << Choices << Read;
        uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
        Writer << Checksum;
        return Bytes;
    }

    // Frozen v5 layout with an iron sword forged from ore 0 and timber 2.
    TArray<uint8> BossRegionBytes(FFRegionSave::FRecord Record, bool bEquipped)
    {
        TArray<uint8> Bytes;
        FMemoryWriter Writer(Bytes);
        uint32 Magic = 0x47524646, Version = 5, Layout = 5, Nodes = 0x3454474E;
        uint64 Generation = bEquipped ? 1 : 2;
        Writer << Magic << Version << Layout << Nodes << Record.WorldId << Record.PlayerId << Generation;
        Writer << Record.Position.X << Record.Position.Y << Record.Position.Z << Record.Yaw;
        int32 Fields[] = {
            0x05, bEquipped ? 4 : 3,      // Claims and revision.
            0, 0, 0, 0, 1, 0, 0, 0,    // Ore and timber ledgers.
            bEquipped ? 0 : 1, 1, 20, 1 // Packed sword, quality, durability and proficiency.
        };
        for (int32& Field : Fields) { Writer << Field; }
        uint8 Equipped = bEquipped ? 1 : 0;
        float Vigor = 0.f;
        Writer << Equipped << Vigor;
        uint8 NoBuildings[5 * 40] = {};
        Writer.Serialize(NoBuildings, sizeof(NoBuildings));
        float Health = 100.f;
        int32 Life = 1;
        Writer << Health << Life;
        uint8 EmptyMine[2 + 7 * 4 + 1 + 13 * 57] = {};
        Writer.Serialize(EmptyMine, sizeof(EmptyMine));
        double Clock = 60.;
        uint8 EmptyNight[4 * 4 + 4 + 4 + 2 + 1 + 1] = {};
        Writer << Clock;
        Writer.Serialize(EmptyNight, sizeof(EmptyNight));
        uint8 Seal = 1, Scenes = 7;
        Writer << Seal << Scenes;
        uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
        Writer << Checksum;
        return Bytes;
    }

    constexpr int32 PackBytes = 1168;
    constexpr int32 SwordSlotOffset = 1163;
    constexpr int32 IncompatibleFields[] = { 4, 8, 12, 84, 104, 140, 145, 353, 354, 355, 371, 383, 384,
        1132, 1133, 1137, 1141, 1145, 1149, 1156, 1158, 1159, 1160 };

    bool RegionBytesEqual(const FString& Path, const TArray<uint8>& Expected)
    {
        TArray<uint8> Bytes;
        return FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes == Expected;
    }

    // Simulate an intact but incompatible snapshot, including a correct CRC.
    TArray<uint8> SetRegionField(TArray<uint8> Bytes, int32 Offset, uint8 Value)
    {
        Bytes[Offset] = Value;
        const int32 Payload = Bytes.Num() - 4;
        const uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Payload);
        FMemory::Memcpy(Bytes.GetData() + Payload, &Checksum, sizeof(Checksum));
        return Bytes;
    }

    TArray<uint8> AsEquipmentVersion(TArray<uint8> Bytes)
    {
        Bytes[4] = 6; // Schema version. SetRegionField also updates the CRC.
        return SetRegionField(MoveTemp(Bytes), 8, 6); // Layout version.
    }

    // V6 appended a single quick-slot byte to the frozen v5 payload.
    TArray<uint8> EquipmentRegionBytes(const FFRegionSave::FRecord& Record, bool bEquipped)
    {
        TArray<uint8> Bytes = BossRegionBytes(Record, bEquipped);
        Bytes.Insert(static_cast<uint8>(3), SwordSlotOffset);
        return AsEquipmentVersion(MoveTemp(Bytes));
    }

    TArray<uint8> MutateRegionField(const TArray<uint8>& Bytes, int32 Offset)
    {
        return SetRegionField(Bytes, Offset, static_cast<uint8>(Bytes[Offset] ^ 4));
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
    Other.Position.Y = 5101.0;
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
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == PackBytes))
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
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == PackBytes))
    {
        return false;
    }

    // Incompatible schema, layout, node mapping, claims, chest, equipment and unsupported foundation.
    // Also reject malformed mine flags, invented ember, locker stock, cache count and unused cache slots.
    // V4 also rejects invalid time, herb ledgers, tonic, awards, choices and text flags.
    for (const int32 Offset : IncompatibleFields)
    {
        const TArray<uint8> Changed = MutateRegionField(Second, Offset);
        TestTrue(TEXT("Install incompatible generation"), FFileHelper::SaveArrayToFile(Changed, *Fixture.B));
        TestTrue(TEXT("Read-only fallback"), Load(Fixture.Slot, Out) == EResult::Protected
            && Out.Inventory == FFFInventory() && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId);
        TestTrue(TEXT("Both originals preserved"), Save(Fixture.Slot, Record) == EResult::Protected
            && RegionBytesEqual(Fixture.A, First) && RegionBytesEqual(Fixture.B, Changed));
    }
    for (const int32 Offset : { 1161, 1162 }) // Invalid seal or defeat scene without a seal.
    {
        const TArray<uint8> Changed = MutateRegionField(Second, Offset);
        TestTrue(TEXT("Protect malformed Boss generation"), FFileHelper::SaveArrayToFile(Changed, *Fixture.B)
            && Load(Fixture.Slot, Out) == EResult::Protected && Out.Inventory == FFFInventory()
            && Save(Fixture.Slot, Record) == EResult::Protected
            && RegionBytesEqual(Fixture.A, First) && RegionBytesEqual(Fixture.B, Changed));
    }
    const TArray<uint8> Unowned = SetRegionField(Second, SwordSlotOffset, 3);
    TestTrue(TEXT("Protect a main-hand binding without an owned sword"), FFileHelper::SaveArrayToFile(Unowned, *Fixture.B)
        && Load(Fixture.Slot, Out) == EResult::Protected && Out.Inventory == FFFInventory()
        && Out.SwordSlot == EFFQuickSlot::None && Save(Fixture.Slot, Record) == EResult::Protected
        && RegionBytesEqual(Fixture.A, First) && RegionBytesEqual(Fixture.B, Unowned));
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
    TestTrue(TEXT("Pack slot starts empty"), Load(Fixture.Slot, Out) == EResult::Missing);
    TestTrue(TEXT("Import identity, pose, split ore and empty home"), Load(Fixture.Legacy, Out) == EResult::Success
        && Out.Inventory.GetPackCapacity() == 30
        && Out.WorldId == Original.WorldId && Out.PlayerId == Original.PlayerId
        && Out.Position == Original.Position && Out.Yaw == Original.Yaw
        && Out.Inventory.IsClaimed(0) && Out.Inventory.GetRevision() == 3
        && Out.Inventory.GetCount(EFFItem::Ore) == 1 && Out.Inventory.GetCount(EFFItem::Ore, true) == 1
        && Out.Home.bValley && Out.Home.Owner == Out.PlayerId && Out.Home.Position == Out.Position
        && !Out.Home.Has(EFFPiece::Foundation) && Out.VigorSeconds == 0.f);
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
        && Out.Inventory.GetPackCapacity() == 30
        && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Out.Position == Record.Position
        && Out.Inventory.GetCount(EFFItem::Timber) == 1 && Out.Home.Has(EFFPiece::Foundation)
        && Out.VigorSeconds == 42.f && Out.Health == 100.f && !Out.Home.bMineCleared && !Out.Home.bFieldActive);
    TestTrue(TEXT("Upgrade separately"), Save(Fixture.Home, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && RegionBytesEqual(Fixture.HomeA, Original)
        && !IFileManager::Get().FileExists(*Fixture.HomeB));
    Record.Position.X = 6000.;
    const TArray<uint8> Outside = HomeRegionBytes(Record);
    TestTrue(TEXT("New bounds cannot validate old data"), FFileHelper::SaveArrayToFile(Outside, *Fixture.HomeB)
        && Load(Fixture.Home, Out) == EResult::Protected && RegionBytesEqual(Fixture.HomeB, Outside));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionMineImportTest, "FracturedFrontier.Region.Save.MineImport",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionMineImportTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    Record.Position.X = 6050.;
    const TArray<uint8> Original = MineRegionBytes(Record);
    if (!TestTrue(TEXT("Install frozen v3 mine"), Original.Num() == 1129
        && IFileManager::Get().MakeDirectory(*FPaths::GetPath(Fixture.MineA), true)
        && FFileHelper::SaveArrayToFile(Original, *Fixture.MineA)))
    {
        return false;
    }
    FRecord Out;
    TestTrue(TEXT("Preserve mine, time remaining, health, claim and cache"), Load(Fixture.Mine, Out) == EResult::Success
        && Out.Inventory.GetPackCapacity() == 30
        && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Out.Position == Record.Position
        && Out.Health == 56.f && Out.VigorSeconds == 90.f && Out.Home.ClockSeconds == 60.
        && Out.Home.bMineCleared && Out.Home.bFieldActive && Out.Home.MineStored[3] == 1
        && Out.Home.Caches.Num() == 1 && Out.Home.Caches[0].Items[0] == 2
        && Out.Progress.RestedAwards == 0 && Out.Progress.Choices == 0 && !Out.Progress.bReadText && Out.TonicSeconds == 0.f);
    TestTrue(TEXT("Upgrade without rewriting v3"), Save(Fixture.Mine, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && RegionBytesEqual(Fixture.MineA, Original)
        && !IFileManager::Get().FileExists(*Fixture.MineB));
    for (const TArray<uint8>& Bad : { MineRegionBytes(Record, 91.f), MineRegionBytes(Record, 42.f, 101.f),
        MineRegionBytes(Record, 90.f, 56.f, FVector(3200., 3200., 0.)),
        MutateRegionField(Original, 353), MutateRegionField(Original, 379) })
    {
        TestTrue(TEXT("Legacy limits and flags still enforced"), FFileHelper::SaveArrayToFile(Bad, *Fixture.MineB)
            && Load(Fixture.Mine, Out) == EResult::Protected && Out.VigorSeconds == 90.f
            && RegionBytesEqual(Fixture.MineA, Original) && RegionBytesEqual(Fixture.MineB, Bad));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionNightImportTest, "FracturedFrontier.Region.Save.NightImport",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionNightImportTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    const TArray<uint8> First = NightRegionBytes(Record, false);
    const TArray<uint8> Second = NightRegionBytes(Record, true);
    if (!TestTrue(TEXT("Install frozen v4 pair"), First.Num() == 1165 && Second.Num() == 1165
        && IFileManager::Get().MakeDirectory(*FPaths::GetPath(Fixture.NightA), true)
        && FFileHelper::SaveArrayToFile(First, *Fixture.NightA)
        && FFileHelper::SaveArrayToFile(Second, *Fixture.NightB)))
    {
        return false;
    }
    FRecord Out;
    TestTrue(TEXT("Import the newest Night journey without granting a seal"), Load(Fixture.Night, Out) == EResult::Success
        && Out.Inventory.GetPackCapacity() == 30
        && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Out.Position == Record.Position
        && Out.Inventory.GetCount(EFFItem::Ore) == 2 && Out.Inventory.GetCount(EFFItem::Herb) == 2
        && Out.Home.ClockSeconds == 182.5 && Out.VigorSeconds == 450.f && Out.Progress.bReadText
        && Out.Progress.RestedAwards == 0x20 && !Out.Progress.bBellSeal && Out.Progress.SeenScenes == 0);
    TestTrue(TEXT("Write only the Pack copy"), Save(Fixture.Night, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Progress.XPTenths(Out.Progress.Awards(Out.Inventory, Out.Home)) == 210
        && RegionBytesEqual(Fixture.NightA, First) && RegionBytesEqual(Fixture.NightB, Second));
    for (const FString& Legacy : { Fixture.Equipment, Fixture.Boss, Fixture.Night, Fixture.Mine, Fixture.Home, Fixture.Legacy })
    {
        const FString Copy = Legacy.LeftChop(Fixture.Suffix.Len()) + TEXT("Recovery_") + Fixture.Suffix;
        TestTrue(TEXT("Legacy recovery slots are read-only too"), Save(Copy, Out) == EResult::Protected
            && Load(Copy, Out) == EResult::Missing);
        RemoveTemporary(Copy);
    }
    for (const int32 Offset : IncompatibleFields)
    {
        const TArray<uint8> Changed = MutateRegionField(Second, Offset);
        TestTrue(TEXT("Night corruption keeps both originals read-only"), FFileHelper::SaveArrayToFile(Changed, *Fixture.NightB)
            && Load(Fixture.Night, Out) == EResult::Protected && Out.Inventory == FFFInventory()
            && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Save(Fixture.Night, Out) == EResult::Protected
            && RegionBytesEqual(Fixture.NightA, First) && RegionBytesEqual(Fixture.NightB, Changed));
    }
    for (const int32 Offset : { 16, 32 })
    {
        const TArray<uint8> Changed = MutateRegionField(Second, Offset);
        TestTrue(TEXT("Conflicting Night identities cannot be merged"), FFileHelper::SaveArrayToFile(Changed, *Fixture.NightB)
            && Load(Fixture.Night, Out) == EResult::Invalid && RegionBytesEqual(Fixture.NightB, Changed));
    }
    Record.Position.Y = 2201.;
    const TArray<uint8> Outside = NightRegionBytes(Record, true);
    TestTrue(TEXT("New court cannot validate a Night pose"), FFileHelper::SaveArrayToFile(Outside, *Fixture.NightB)
        && Load(Fixture.Night, Out) == EResult::Protected && RegionBytesEqual(Fixture.NightB, Outside));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionBossImportTest, "FracturedFrontier.Region.Save.BossImport",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionBossImportTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    const FRecord Record = NewValleyRecord();
    const TArray<uint8> Equipped = BossRegionBytes(Record, true);
    const TArray<uint8> Packed = BossRegionBytes(Record, false);
    if (!TestTrue(TEXT("Install frozen v5 equipped snapshot"), Equipped.Num() == 1167 && Packed.Num() == 1167
        && IFileManager::Get().MakeDirectory(*FPaths::GetPath(Fixture.BossA), true)
        && FFileHelper::SaveArrayToFile(Equipped, *Fixture.BossA)))
    {
        return false;
    }

    FRecord Out;
    TestTrue(TEXT("Import equipped sword into main-hand slot 1"), Load(Fixture.Boss, Out) == EResult::Success
        && Out.Inventory.GetPackCapacity() == 30
        && Out.Inventory.IsEquipped() && Out.SwordSlot == EFFQuickSlot::Main1
        && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Out.Position == Record.Position
        && Out.Progress.bBellSeal && Out.Progress.SeenScenes == 7);
    TestTrue(TEXT("Upgrade the equipped sword into a separate v7 copy"), Save(Fixture.Boss, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory.IsEquipped() && Out.SwordSlot == EFFQuickSlot::Main1
        && RegionBytesEqual(Fixture.BossA, Equipped) && !IFileManager::Get().FileExists(*Fixture.BossB));

    TestTrue(TEXT("Import a newer packed sword without assigning a slot"),
        FFileHelper::SaveArrayToFile(Packed, *Fixture.BossB) && Load(Fixture.Boss, Out) == EResult::Success
        && !Out.Inventory.IsEquipped() && Out.Inventory.GetCount(EFFItem::Sword) == 1
        && Out.SwordSlot == EFFQuickSlot::None && Out.Progress.bBellSeal && Out.Progress.SeenScenes == 7);
    TestTrue(TEXT("Upgrade the packed sword and preserve both v5 originals"), Save(Fixture.Boss, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && !Out.Inventory.IsEquipped() && Out.Inventory.GetCount(EFFItem::Sword) == 1 && Out.SwordSlot == EFFQuickSlot::None
        && RegionBytesEqual(Fixture.BossA, Equipped) && RegionBytesEqual(Fixture.BossB, Packed));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionEquipmentImportTest, "FracturedFrontier.Region.Save.EquipmentImport",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionEquipmentImportTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    const FRecord Record = NewValleyRecord();
    const TArray<uint8> Equipped = EquipmentRegionBytes(Record, true);
    const TArray<uint8> Packed = EquipmentRegionBytes(Record, false);
    if (!TestTrue(TEXT("Install frozen v6 equipped snapshot"), Equipped.Num() == 1168 && Packed.Num() == 1168
        && IFileManager::Get().MakeDirectory(*FPaths::GetPath(Fixture.EquipmentA), true)
        && FFileHelper::SaveArrayToFile(Equipped, *Fixture.EquipmentA)))
    {
        return false;
    }

    FRecord Out;
    TestTrue(TEXT("Import active main-hand slot 3 with Journey capacity"), Load(Fixture.Equipment, Out) == EResult::Success
        && Out.Inventory.IsEquipped() && Out.SwordSlot == EFFQuickSlot::Main3 && Out.Inventory.GetPackCapacity() == 30
        && Out.WorldId == Record.WorldId && Out.PlayerId == Record.PlayerId && Out.Position == Record.Position
        && Out.Progress.bBellSeal && Out.Progress.SeenScenes == 7);
    TestTrue(TEXT("Write the active binding to a separate v7 slot"), Save(Fixture.Equipment, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory.IsEquipped() && Out.SwordSlot == EFFQuickSlot::Main3
        && RegionBytesEqual(Fixture.EquipmentA, Equipped) && !IFileManager::Get().FileExists(*Fixture.EquipmentB));

    TestTrue(TEXT("Import the newer packed sword with main-hand slot 3 still assigned"),
        FFileHelper::SaveArrayToFile(Packed, *Fixture.EquipmentB) && Load(Fixture.Equipment, Out) == EResult::Success
        && !Out.Inventory.IsEquipped() && Out.Inventory.GetCount(EFFItem::Sword) == 1
        && Out.SwordSlot == EFFQuickSlot::Main3 && Out.Inventory.GetPackCapacity() == 30);
    TestTrue(TEXT("Write the inactive binding to v7 and preserve both v6 originals"),
        Save(Fixture.Equipment, Out) == EResult::Protected
        && Save(Fixture.Slot, Out) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && !Out.Inventory.IsEquipped() && Out.Inventory.GetCount(EFFItem::Sword) == 1 && Out.SwordSlot == EFFQuickSlot::Main3
        && RegionBytesEqual(Fixture.EquipmentA, Equipped) && RegionBytesEqual(Fixture.EquipmentB, Packed));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionPackCapacityTest, "FracturedFrontier.Region.Save.PackCapacity",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionPackCapacityTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FFFInventory& Items = Record.Inventory;
    Items.EnableJourneyPack();
    for (const int32 Node : { 0, 1, 2, 5 })
    {
        if (!TestTrue(TEXT("Gather authored resources"), Items.TryGather(Node, Items.GetRevision()).IsEmpty()))
        {
            return false;
        }
    }
    Record.SwordSlot = EFFQuickSlot::Main3;
    Record.Home.bMineCleared = true;
    TArray<uint8> FiveStacks;
    if (!TestTrue(TEXT("Save four stacks before claiming the ember from the locker"),
            Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
            && Record.Home.TryClaimMine(Items, Items.GetRevision()).IsEmpty()
            && Items.GetSlots() == 4 && Save(Fixture.Slot, Record) == EResult::Success)
        || !TestTrue(TEXT("Save a fifth stack in the Journey pack"),
            Record.Home.TryMineStore(Items, EFFItem::Ember, false, Items.GetRevision()).IsEmpty()
            && Items.GetSlots() == 5 && Save(Fixture.Slot, Record) == EResult::Success
            && FFileHelper::LoadFileToArray(FiveStacks, *Fixture.B) && FiveStacks.Num() == PackBytes
            && FiveStacks[4] == 7 && FiveStacks[8] == 7))
    {
        return false;
    }
    FRecord Out;
    TestTrue(TEXT("Reload all five stacks and retain the 30-slot capacity"),
        Load(Fixture.Slot, Out) == EResult::Success && Out.Inventory.GetPackCapacity() == 30
        && Out.Inventory.GetSlots() == 5 && Out.Inventory == Items && Out.SwordSlot == EFFQuickSlot::Main3
        && Out.Home.bFieldActive && Out.Home.MineStored[static_cast<int32>(EFFItem::Ember)] == 0);

    TestEqual(TEXT("The default Workshop pack stays at four slots"), FFFInventory().GetPackCapacity(), 4);
    TestEqual(TEXT("The stash still has three slots"), FFFInventory::StashSlots, 3);
    TestEqual(TEXT("Journey carry weight stays capped at sixteen"), FFFInventory::MaxWeight, 16);
    TestEqual(TEXT("The five stacks weigh fourteen"), Out.Inventory.GetWeight(), 14);

    // Probe the inventory in isolation. The extra Workshop herb node is never part of a Journey save.
    FFFInventory AtLimit = Out.Inventory;
    TestTrue(TEXT("The remaining timber fits exactly at the weight limit"),
        AtLimit.TryGather(3, AtLimit.GetRevision()).IsEmpty() && AtLimit.GetWeight() == 16);
    const FFFInventory BeforePickup = AtLimit;
    TestTrue(TEXT("Unused slots cannot bypass weight or consume rejected loot"),
        !AtLimit.TryGather(4, AtLimit.GetRevision()).IsEmpty() && AtLimit == BeforePickup
        && AtLimit.GetPackCapacity() == 30 && !AtLimit.IsClaimed(4));
    TestTrue(TEXT("Three different stacks fit in the Journey stash"),
        AtLimit.TryTransfer(EFFItem::Ore, 1, true, AtLimit.GetRevision()).IsEmpty()
        && AtLimit.TryTransfer(EFFItem::Timber, 1, true, AtLimit.GetRevision()).IsEmpty()
        && AtLimit.TryTransfer(EFFItem::Herb, 1, true, AtLimit.GetRevision()).IsEmpty());
    const FFFInventory BeforeDeposit = AtLimit;
    TestTrue(TEXT("The larger pack does not expand the stash"),
        !AtLimit.TryTransfer(EFFItem::Ember, 1, true, AtLimit.GetRevision()).IsEmpty() && AtLimit == BeforeDeposit);


    if (!TestTrue(TEXT("A death caches materials and leaves the packed sword"),
        Out.Home.TryDeath(Out.Inventory, Out.Home.Life, FVector(7000., 0., 0.)).IsEmpty()
        && Out.Home.Caches.Num() == 1 && Out.Inventory.GetSlots() == 1
        && Out.Inventory.GetCount(EFFItem::Sword) == 1))
    {
        return false;
    }
    const FGuid CacheId = Out.Home.Caches[0].Id;
    TestTrue(TEXT("Recovery returns all five stacks without leaving an ember behind"),
        Out.Home.TryRecover(Out.Inventory, CacheId, Out.Inventory.GetRevision()).IsEmpty()
        && Out.Home.Caches.IsEmpty() && Out.Inventory.GetSlots() == 5 && Out.Inventory.GetWeight() == 14
        && Out.Inventory.GetCount(EFFItem::Ember) == 1 && Out.Home.IsValid(Out.Inventory));

    // The payloads match between versions. The newer copy has valid data and CRC, but exceeds the v6 pack limit.
    const TArray<uint8> Equipped = EquipmentRegionBytes(Record, true);
    const TArray<uint8> Overflow = AsEquipmentVersion(MoveTemp(FiveStacks));
    TestTrue(TEXT("Protect the v6 pair and restore its older, valid copy"),
        FFileHelper::SaveArrayToFile(Equipped, *Fixture.EquipmentA)
        && FFileHelper::SaveArrayToFile(Overflow, *Fixture.EquipmentB)
        && Load(Fixture.Equipment, Out) == EResult::Protected && Out.Inventory.IsEquipped()
        && Out.Inventory.GetPackCapacity() == 30 && Out.SwordSlot == EFFQuickSlot::Main3
        && Save(Fixture.Equipment, Record) == EResult::Protected
        && RegionBytesEqual(Fixture.EquipmentA, Equipped) && RegionBytesEqual(Fixture.EquipmentB, Overflow));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionEquipmentSaveTest, "FracturedFrontier.Region.Save.EquipmentBinding",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionEquipmentSaveTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FRecord Out;
    FFFInventory& Items = Record.Inventory;
    Record.SwordSlot = EFFQuickSlot::Main3;
    TestTrue(TEXT("Reject a binding to an unowned sword"), Save(Fixture.Slot, Record) == EResult::Invalid);
    if (!TestTrue(TEXT("Forge a sword"), Items.TryGather(0, 0).IsEmpty()
        && Items.TryGather(2, Items.GetRevision()).IsEmpty()
        && Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()))
    {
        return false;
    }

    Record.SwordSlot = EFFQuickSlot::Off2;
    TestTrue(TEXT("Reject binding a sword to the off hand"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.SwordSlot = EFFQuickSlot::Main3;
    TArray<uint8> Packed;
    TArray<uint8> Equipped;
    if (!TestTrue(TEXT("Round trip an inactive binding at main-hand slot 3"),
            Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
            && Out.Inventory == Items && !Out.Inventory.IsEquipped() && Out.SwordSlot == EFFQuickSlot::Main3
            && FFileHelper::LoadFileToArray(Packed, *Fixture.A) && Packed.Num() == PackBytes
            && Packed[SwordSlotOffset] == 3)
        || !TestTrue(TEXT("Round trip an active binding at main-hand slot 3"),
            Items.TryEquip(Items.GetRevision()).IsEmpty()
            && Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
            && Out.Inventory == Items && Out.Inventory.IsEquipped() && Out.SwordSlot == EFFQuickSlot::Main3
            && FFileHelper::LoadFileToArray(Equipped, *Fixture.B) && Equipped.Num() == PackBytes
            && Equipped[SwordSlotOffset] == 3))
    {
        return false;
    }

    constexpr uint8 InvalidBindings[] = { 0, 2, 4, 255 }; // Missing, incompatible or unknown slot.
    for (const uint8 Binding : InvalidBindings)
    {
        const TArray<uint8> Changed = SetRegionField(Equipped, SwordSlotOffset, Binding);
        TestTrue(FString::Printf(TEXT("Protect invalid v7 binding %u"), static_cast<uint32>(Binding)),
            FFileHelper::SaveArrayToFile(Changed, *Fixture.B) && Load(Fixture.Slot, Out) == EResult::Protected
            && !Out.Inventory.IsEquipped() && Out.Inventory.GetCount(EFFItem::Sword) == 1
            && Out.SwordSlot == EFFQuickSlot::Main3 && Save(Fixture.Slot, Record) == EResult::Protected
            && RegionBytesEqual(Fixture.A, Packed) && RegionBytesEqual(Fixture.B, Changed));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionBossSaveTest, "FracturedFrontier.Region.Save.Boss",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionBossSaveTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    using F = FFFRegionProgress;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FRecord Out;
    Record.Position = FVector(3200., 3200., 96.);
    Record.Home.Position = Record.Position;
    F& Progress = Record.Progress;
    Progress.RestedAwards = F::Bell;
    TestTrue(TEXT("No rested reward before victory"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Progress.RestedAwards = 0;
    constexpr uint8 InvalidScenes[] = { 2, 4, 8 };
    for (const uint8 Invalid : InvalidScenes)
    {
        Progress.SeenScenes = Invalid;
        TestTrue(TEXT("Reject inconsistent or unknown scene history"), Save(Fixture.Slot, Record) == EResult::Invalid);
    }
    Progress.SeenScenes = F::SeenIntro | F::SeenTransition;
    TestTrue(TEXT("A failed attempt remembers only its scenes"), Save(Fixture.Recovery, Record) == EResult::Success
        && Load(Fixture.Recovery, Out) == EResult::Success && Out.Progress.SeenScenes == 3 && !Out.Progress.bBellSeal
        && Out.Position == Record.Position && Out.Progress.Awards(Out.Inventory, Out.Home) == 0);
    Progress.bBellSeal = true;
    const uint16 Earned = Progress.Awards(Record.Inventory, Record.Home);
    TestTrue(TEXT("Unrested victory earns 100 XP independently of mine and night"),
        Earned == F::Bell && Progress.XPTenths(Earned) == 1000 && Progress.AvailablePoints(Earned) == 2);
    Progress.RestedAwards = F::Bell;
    TestTrue(TEXT("Save victory before the defeat shot"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Progress.bBellSeal && Out.Progress.SeenScenes == 3
        && Out.Inventory == FFFInventory() && Out.Progress.XPTenths(Out.Progress.Awards(Out.Inventory, Out.Home)) == 1100);
    Progress.SeenScenes |= F::SeenDefeat;
    TestTrue(TEXT("Spend two points and retain the exact rested reward on reload"),
        Progress.Unlock(F::Reserve, Earned).IsEmpty() && Progress.Unlock(F::Resolve, Earned).IsEmpty()
        && Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Progress.SeenScenes == 7 && Out.Progress.XPTenths(Out.Progress.Awards(Out.Inventory, Out.Home)) == 1100
        && Out.Progress.AvailablePoints(Earned) == 0 && !Out.Progress.Unlock(F::Smithing, Earned).IsEmpty());
    TestTrue(TEXT("Victory leaves the recovery journey unchanged"), Load(Fixture.Recovery, Out) == EResult::Success
        && !Out.Progress.bBellSeal && Out.Progress.SeenScenes == 3 && Out.Progress.Choices == 0);
    const FVector Floor(3200., 4100., 0.);
    if (!TestTrue(TEXT("Court cache persists"), Record.Inventory.TryGather(0, 0).IsEmpty()
        && Record.Home.TryDeath(Record.Inventory, 1, Floor).IsEmpty() && Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Home.Caches.Num() == 1 && Out.Home.Caches[0].Location == Floor))
    {
        return false;
    }
    TestTrue(TEXT("Recover materials in court without losing seal"), Out.Progress.bBellSeal
        && Out.Home.TryRecover(Out.Inventory, Out.Home.Caches[0].Id, Out.Inventory.GetRevision()).IsEmpty()
        && Out.Inventory.GetCount(EFFItem::Ore) == 2);
    for (const FVector Outside : { FVector(1799., 2201., 0.), FVector(4601., 2201., 0.), FVector(3200., 5101., 0.) })
    {
        Record.Home.Caches[0].Location = Outside;
        TestTrue(TEXT("Reject cache outside court"), Save(Fixture.Slot, Record) == EResult::Invalid);
        Record.Home.Caches[0].Location = Floor;
        Record.Position = Outside + FVector(0., 0., 96.);
        Record.Home.Position = Record.Position;
        TestTrue(TEXT("Reject player outside court"), Save(Fixture.Slot, Record) == EResult::Invalid);
        Record.Position = FVector(3200., 3200., 96.);
        Record.Home.Position = Record.Position;
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionNightSaveTest, "FracturedFrontier.Region.Save.Night",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionNightSaveTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FRecord Out;
    FFFInventory& Items = Record.Inventory;
    Record.Home.ClockSeconds = 239.75;
    Record.VigorSeconds = 600.f;
    Record.Progress.RestedAwards = 1 << 5;
    TestTrue(TEXT("No rested bonus before gathering"), Save(Fixture.Slot, Record) == EResult::Invalid);
    if (!TestTrue(TEXT("Night gathering and split storage"), Items.TryGather(5, 0).IsEmpty()
        && Items.TryTransfer(EFFItem::Herb, 1, true, Items.GetRevision()).IsEmpty()
        && Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory == Items && Out.Home.ClockSeconds == 239.75 && Out.VigorSeconds == 600.f
        && Out.Progress.RestedAwards == (1 << 5)))
    {
        return false;
    }
    Record.Home.ClockSeconds = 240.;
    TestTrue(TEXT("Reject unwrapped time"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Home.ClockSeconds = 0.;
    FRecord Death = Record;
    TestTrue(TEXT("Death preserves split herbs in stash and cache"),
        Death.Home.TryDeath(Death.Inventory, 1, FVector(5000., 100., 0.)).IsEmpty()
        && Save(Fixture.Recovery, Death) == EResult::Success && Load(Fixture.Recovery, Out) == EResult::Success
        && Out.Inventory == Death.Inventory && Out.Home.Caches.Num() == 1 && Out.Home.Caches[0].Items[2] == 1);
    TestTrue(TEXT("Brew one tonic"), Items.TryTransfer(EFFItem::Herb, 1, false, Items.GetRevision()).IsEmpty()
        && Items.TryCraft(EFFRecipe::Brew, false, Items.GetRevision()).IsEmpty()
        && Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory == Items && Out.Inventory.GetCount(EFFItem::Tonic) == 1);
    FRecord Stashed = Record;
    TestTrue(TEXT("No tonic in forge storage"), Stashed.Inventory.TryTransfer(EFFItem::Tonic, 1, true,
        Stashed.Inventory.GetRevision()).IsEmpty() && Save(Fixture.Slot, Stashed) == EResult::Invalid);
    Record.TonicSeconds = 60.f;
    TestTrue(TEXT("No effect before drinking"), Save(Fixture.Slot, Record) == EResult::Invalid);
    TestTrue(TEXT("Spent tonic and remaining seconds"), Items.TryDrink(Items.GetRevision()).IsEmpty()
        && Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory == Items && Out.TonicSeconds == 60.f);
    Record.TonicSeconds = 90.f;
    TestTrue(TEXT("Longer tonic requires text"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Progress.bReadText = true;
    TestTrue(TEXT("Text and extended tonic persist"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Progress.bReadText && Out.TonicSeconds == 90.f);
    Record.TonicSeconds = 91.f;
    TestTrue(TEXT("Even extended effects expire"), Save(Fixture.Slot, Record) == EResult::Invalid);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionSpecialtySaveTest, "FracturedFrontier.Region.Save.Specialties",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionSpecialtySaveTest::RunTest(const FString& Parameters)
{
    using namespace FFRegionSave;
    const FScopedRegionSave Fixture;
    FRecord Record = NewValleyRecord();
    FRecord Out;
    FFFInventory& Items = Record.Inventory;
    Record.Progress.Choices = 4; // Smithing
    TestTrue(TEXT("Cannot spend unearned points"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Home.bMineCleared = true;
    if (!TestTrue(TEXT("Forge sword and withdraw the claimed ember"),
        Items.TryGather(0, 0).IsEmpty() && Items.TryGather(2, Items.GetRevision()).IsEmpty()
        && Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
        && Items.TryEquip(Items.GetRevision()).IsEmpty()
        && Record.Home.TryClaimMine(Items, Items.GetRevision()).IsEmpty()
        && Record.Home.TryMineStore(Items, EFFItem::Ember, false, Items.GetRevision()).IsEmpty()))
    {
        return false;
    }
    Record.Progress.RestedAwards = (1 << 7) | (1 << 8);
    Record.Progress.Choices = 2;
    TestTrue(TEXT("Resolve requires Reserve"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Progress.Choices = 7;
    TestTrue(TEXT("Cannot unlock all three"), Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Progress.Choices = 3;
    Record.Health = Record.Progress.MaxHealth();
    TestTrue(TEXT("Resolve permits higher health"), Record.Health > 100.f
        && Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Health == Record.Health && Out.Progress.Choices == 3);
    Record.Health = 100.f;
    TestTrue(TEXT("Tempered sword requires saved Smithing"), Items.TryCraft(EFFRecipe::Temper, true, Items.GetRevision()).IsEmpty()
        && Save(Fixture.Slot, Record) == EResult::Invalid);
    Record.Progress.Choices = 5;
    TestTrue(TEXT("Smithing, spent ember and rested rewards persist"),
        Save(Fixture.Slot, Record) == EResult::Success && Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory == Items && Out.Progress.Choices == 5 && Out.Progress.RestedAwards == Record.Progress.RestedAwards
        && Out.Inventory.GetQuality() == 2 && Out.Inventory.GetCount(EFFItem::Ember) == 0);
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
    Record.VigorSeconds = 72.5f;
    TestTrue(TEXT("Equipment and vigor round trip"), Save(Fixture.Slot, Record) == EResult::Success
        && Load(Fixture.Slot, Out) == EResult::Success && Out.Inventory == Items
        && Out.VigorSeconds == Record.VigorSeconds && Out.Home.Owner == Record.PlayerId);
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
    Bad.VigorSeconds = 601.f;
    TestTrue(TEXT("Reject excess vigor"), Save(Fixture.Slot, Bad) == EResult::Invalid);
    TestTrue(TEXT("Preserve valid home"), Load(Fixture.Slot, Out) == EResult::Success
        && Out.Inventory == Items && Out.Home.Has(EFFPiece::Anchor) && Out.VigorSeconds == Record.VigorSeconds);
    return true;
}

#endif
