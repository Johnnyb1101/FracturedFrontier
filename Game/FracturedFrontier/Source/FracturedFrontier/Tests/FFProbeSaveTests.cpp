#include "Feasibility/FFProbeSave.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
    const FString ProbeTestResource(TEXT("Probe.Resource.Ore"));
    const FString ProbeTestOutpost(TEXT("Probe.Site.Camp"));

    struct FScopedProbeSaveFixture
    {
        ~FScopedProbeSaveFixture()
        {
            FFProbeSave::RemoveTemporary(Slot);
        }

        bool Save(const FFProbeSave::FState& State) const
        {
            return FFProbeSave::Save(Slot, ProbeTestResource, ProbeTestOutpost, State);
        }

        FFProbeSave::ELoad Load(FFProbeSave::FState& Out) const
        {
            return FFProbeSave::Load(Slot, ProbeTestResource, ProbeTestOutpost, Out);
        }

        const FString Slot = TEXT("Temp_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString Directory = FPaths::ProjectSavedDir() / TEXT("SaveGames") / TEXT("Stage3A");
        const FString A = Directory / (Slot + TEXT("_A.sav"));
        const FString B = Directory / (Slot + TEXT("_B.sav"));
    };

    bool ProbeBytesEqual(const FString& Path, const TArray<uint8>& Expected)
    {
        TArray<uint8> Bytes;
        return FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes == Expected;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFProbeSaveMigrationTest, "FracturedFrontier.Feasibility.Save.Migration",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFProbeSaveMigrationTest::RunTest(const FString& Parameters)
{
    using FFProbeSave::ELoad;
    const FScopedProbeSaveFixture Fixture;
    // Frozen v1 snapshot with generation 7, depleted ore, an unclaimed outpost and a CRC.
    const TArray<uint8> Legacy = {
        0x46, 0x46, 0x50, 0x52, 0x01, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x12, 0x50, 0x72, 0x6F, 0x62, 0x65, 0x2E, 0x52, 0x65, 0x73, 0x6F, 0x75, 0x72, 0x63, 0x65, 0x2E,
        0x4F, 0x72, 0x65, 0x0F, 0x50, 0x72, 0x6F, 0x62, 0x65, 0x2E, 0x53, 0x69, 0x74, 0x65, 0x2E, 0x43,
        0x61, 0x6D, 0x70, 0x01, 0x00, 0xAA, 0x8C, 0x8D, 0x52,
    };
    FFProbeSave::FState State{ false, true };
    TestTrue(TEXT("Empty slot reports missing without changing state"), Fixture.Load(State) == ELoad::Missing
        && !State.bDepleted && State.bClaimed);
    if (!TestTrue(TEXT("Install v1 fixture"), IFileManager::Get().MakeDirectory(*Fixture.Directory, true)
        && FFileHelper::SaveArrayToFile(Legacy, *Fixture.A)))
    {
        return false;
    }
    TestTrue(TEXT("Read v1 flags"), Fixture.Load(State) == ELoad::Loaded && State.bDepleted && !State.bClaimed);
    TestTrue(TEXT("Load preserves legacy bytes"), ProbeBytesEqual(Fixture.A, Legacy));

    State.bClaimed = true;
    TestTrue(TEXT("Write migrated state to alternate snapshot"), Fixture.Save(State));
    TestTrue(TEXT("Migration preserves legacy generation"), ProbeBytesEqual(Fixture.A, Legacy));
    TArray<uint8> Current;
    TestTrue(TEXT("Alternate snapshot is v2 and advances the generation"),
        FFileHelper::LoadFileToArray(Current, *Fixture.B) && Current.Num() > 8 && Current[4] == 2 && Current[8] == 8);
    State = {};
    TestTrue(TEXT("Read both migrated flags from newest generation"), Fixture.Load(State) == ELoad::Loaded
        && State.bDepleted && State.bClaimed);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFProbeSaveDamageTest, "FracturedFrontier.Feasibility.Save.InterruptedAndCorrupt",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFProbeSaveDamageTest::RunTest(const FString& Parameters)
{
    using FFProbeSave::ELoad;
    const FScopedProbeSaveFixture Fixture;
    TArray<uint8> First;
    TArray<uint8> Second;
    if (!TestTrue(TEXT("Write both snapshots"), Fixture.Save({ true, false }) && Fixture.Save({ true, true }))
        || !TestTrue(TEXT("Read both fixtures"), FFileHelper::LoadFileToArray(First, *Fixture.A)
            && FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() > 12))
    {
        return false;
    }

    TArray<uint8> Partial = Second;
    Partial.SetNum(6);
    TestTrue(TEXT("Simulate interruption during the next header write"), FFileHelper::SaveArrayToFile(Partial, *Fixture.B));
    FFProbeSave::FState State;
    TestTrue(TEXT("Load last complete state"), Fixture.Load(State) == ELoad::Loaded && State.bDepleted && !State.bClaimed);
    TestTrue(TEXT("Replace interrupted snapshot"), Fixture.Save({ true, true }) && ProbeBytesEqual(Fixture.B, Second));
    TestTrue(TEXT("Repair preserved prior bytes"), ProbeBytesEqual(Fixture.A, First));

    Second.Last() ^= 1;
    TestTrue(TEXT("Damage newest snapshot checksum"), FFileHelper::SaveArrayToFile(Second, *Fixture.B));
    State = { false, true };
    TestTrue(TEXT("Ignore corrupt newest snapshot"), Fixture.Load(State) == ELoad::Loaded && State.bDepleted && !State.bClaimed);

    TestTrue(TEXT("Damage remaining snapshot"), FFileHelper::SaveArrayToFile(Partial, *Fixture.A));
    State = { false, true };
    TestTrue(TEXT("Report an error and keep caller state when both copies are damaged"),
        Fixture.Load(State) == ELoad::Error && !State.bDepleted && State.bClaimed);
    TestFalse(TEXT("Damaged pair cannot silently restart"), Fixture.Save(State));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFProbeSaveProtectionTest, "FracturedFrontier.Feasibility.Save.Protection",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFProbeSaveProtectionTest::RunTest(const FString& Parameters)
{
    using FFProbeSave::ELoad;
    const FScopedProbeSaveFixture Fixture;
    const FScopedProbeSaveFixture Recovery;
    TArray<uint8> First;
    TArray<uint8> Future;
    if (!TestTrue(TEXT("Write both snapshots"), Fixture.Save({ false, true }) && Fixture.Save({ true, true }))
        || !TestTrue(TEXT("Read both fixtures"), FFileHelper::LoadFileToArray(First, *Fixture.A)
            && FFileHelper::LoadFileToArray(Future, *Fixture.B) && Future.Num() > 12))
    {
        return false;
    }

    FFProbeSave::FState State{ false, true };
    const FString WrongId(TEXT("Probe.Resource.Log"));
    TestTrue(TEXT("Authored resource mismatch leaves caller state untouched"),
        FFProbeSave::Load(Fixture.Slot, WrongId, ProbeTestOutpost, State) == ELoad::Error
        && !State.bDepleted && State.bClaimed);
    TestFalse(TEXT("Wrong authored resource cannot overwrite"),
        FFProbeSave::Save(Fixture.Slot, WrongId, ProbeTestOutpost, State));
    TestTrue(TEXT("Authored outpost mismatch is rejected"),
        FFProbeSave::Load(Fixture.Slot, ProbeTestResource, TEXT("Probe.Site.Other"), State) == ELoad::Error);

    Future[4] = 3;
    const int32 PayloadSize = Future.Num() - static_cast<int32>(sizeof(uint32));
    const uint32 Checksum = FCrc::MemCrc32(Future.GetData(), PayloadSize);
    FMemory::Memcpy(Future.GetData() + PayloadSize, &Checksum, sizeof(Checksum));
    TestTrue(TEXT("Install future snapshot"), FFileHelper::SaveArrayToFile(Future, *Fixture.B));
    State = { true, false };
    TestTrue(TEXT("Load compatible sibling"), Fixture.Load(State) == ELoad::Loaded && !State.bDepleted && State.bClaimed);
    TestFalse(TEXT("Future sibling blocks writes to original pair"), Fixture.Save({ true, true }));
    TestTrue(TEXT("Save recovered state to separate slot"), Recovery.Save(State));
    State = {};
    TestTrue(TEXT("Recovery slot round trips"), Recovery.Load(State) == ELoad::Loaded && !State.bDepleted && State.bClaimed);
    TestTrue(TEXT("Both original snapshots are byte-for-byte unchanged"),
        ProbeBytesEqual(Fixture.A, First) && ProbeBytesEqual(Fixture.B, Future));
    FFProbeSave::RemoveTemporary(Recovery.Slot);
    TestTrue(TEXT("Disposable slot cleanup"), Recovery.Load(State) == ELoad::Missing);
    return true;
}

#endif
