#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Persistence/FFRegionSave.h"

namespace
{
    struct FScopedRegionSave
    {
        const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString Slot = TEXT("FF_Region_Valley_") + Suffix;
        const FString Recovery = TEXT("FF_Region_Valley_Recovery_") + Suffix;
        const FString A = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT("_A.sav"));
        const FString B = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT("_B.sav"));

        ~FScopedRegionSave()
        {
            FFRegionSave::RemoveTemporary(Slot);
            FFRegionSave::RemoveTemporary(Recovery);
        }
    };

    FFRegionSave::FRecord NewValleyRecord()
    {
        return { FGuid::NewGuid(), FGuid::NewGuid(), FVector(3200.5, 145.25, 96), -75.5f, {} };
    }

    bool RegionBytesEqual(const FString& Path, const TArray<uint8>& Expected)
    {
        TArray<uint8> Bytes;
        return FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes == Expected;
    }

    // Simulate an intact but incompatible snapshot, including a correct CRC.
    TArray<uint8> MutateRegionField(TArray<uint8> Bytes, int32 Offset)
    {
        Bytes[Offset] ^= 2;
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
    TestTrue(TEXT("Cannot replace player"), Save(Fixture.Slot, Other) == EResult::Invalid);
    Other = Record;
    Other.Position.Y = 2201.0;
    TestTrue(TEXT("Cannot save outside valley"), Save(Fixture.Slot, Other) == EResult::Invalid);
    Other = Record;
    TestTrue(TEXT("Workshop-only node"), Other.Inventory.TryGather(1, Items.GetRevision()).IsEmpty());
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
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == 94))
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
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() == 94))
    {
        return false;
    }

    // Future schema, newer authored layout, unknown deposit key and invalid claim flag.
    for (const int32 Offset : { 4, 8, 12, 84 })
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

#endif
