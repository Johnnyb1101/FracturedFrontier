#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Homestead/FFHomestead.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Persistence/FFWorkshopSaveGame.h"
#include "Player/FFPlayerState.h"

namespace
{
    using EHomeResult = EFFWorkshopSaveResult;

    struct FScopedHomeSaveFixture
    {
        const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString Slot = TEXT("FF_Test_Homestead_") + Suffix;
        const FString Workshop = TEXT("FF_Test_Workshop_") + Suffix;
        const FString Directory = FPaths::ProjectSavedDir() / TEXT("SaveGames");
        const FString A = Directory / (Slot + TEXT("_A.sav"));
        const FString B = Directory / (Slot + TEXT("_B.sav"));
        const FString Legacy = Directory / (Workshop + TEXT("_A.sav"));
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);

        ~FScopedHomeSaveFixture()
        {
            for (const FString& Root : { Slot, Slot + TEXT("_Recovery"), Workshop })
            {
                IFileManager::Get().Delete(*(Directory / (Root + TEXT("_A.sav"))));
                IFileManager::Get().Delete(*(Directory / (Root + TEXT("_B.sav"))));
            }
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        AFFPlayerState* Spawn() const
        {
            return World ? World->SpawnActor<AFFPlayerState>() : nullptr;
        }

        EHomeResult Save(const AFFPlayerState& Player, const FFFHomestead& Home, float Health,
            float Tonic = 0.0f, bool bCopy = false) const
        {
            return UFFWorkshopSaveGame::SaveHome(Player, Home, Health, 100.0f, Tonic, bCopy, Slot);
        }

        EHomeResult Load(AFFPlayerState& Player, FFFHomestead& Home, float& Health, float& Tonic, bool bCopy = false) const
        {
            return UFFWorkshopSaveGame::LoadHome(Player, Home, 100.0f, Health, Tonic, bCopy, Slot);
        }
    };

    bool HomeBytesEqual(const FString& Path, const TArray<uint8>& Expected)
    {
        TArray<uint8> Bytes;
        return FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes == Expected;
    }

    bool MutateHomeFile(const FString& Path, TArray<uint8> Bytes, int32 Offset, uint32 Value)
    {
        const int32 Payload = Bytes.Num() - 4;
        if (Offset < 0 || Offset + 4 > Payload)
        {
            return false;
        }
        FMemory::Memcpy(Bytes.GetData() + Offset, &Value, sizeof(Value));
        const uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Payload);
        FMemory::Memcpy(Bytes.GetData() + Payload, &Checksum, sizeof(Checksum));
        return FFileHelper::SaveArrayToFile(Bytes, *Path);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomesteadRoundTripSaveTest,
    "FracturedFrontier.Homestead.Save.RecoveryAfterReload",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomesteadRoundTripSaveTest::RunTest(const FString& Parameters)
{
    const FScopedHomeSaveFixture Fixture;
    AFFPlayerState* Original = Fixture.Spawn();
    AFFPlayerState* Fresh = Fixture.Spawn();
    if (!TestNotNull(TEXT("Player"), Original) || !TestNotNull(TEXT("New player"), Fresh))
    {
        return false;
    }
    FFFHomestead Home;
    Home.Owner = Original->GetPersistentPlayerId();
    FFFInventory& Items = Original->EditInventory();
    TestTrue(TEXT("Ore"), Items.TryGather(0, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Timber"), Items.TryGather(2, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Forge"), Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Craft award"), Original->TryClaimCraftAward());
    TestTrue(TEXT("Smithing"), Original->TryUnlockSmithing() == EFFSpecialtyUnlockResult::Unlocked);
    TestTrue(TEXT("Equip"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("More ore"), Items.TryGather(1, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("More timber"), Items.TryGather(3, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Foundation"), Home.TryBuild(Items, EFFPiece::Foundation, FVector(-4000, 0, 0), Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Chest"), Home.TryBuild(Items, EFFPiece::Chest, FVector(-4000, 500, 0), Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Anchor"), Home.TryBuild(Items, EFFPiece::Anchor, FVector(-4000, -500, 0), Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Store timber"), Home.TryStore(Items, EFFItem::Timber, true, Items.GetRevision()).IsEmpty());
    Home.bFieldActive = true;
    Home.ClockSeconds = 173.25;
    const int32 Life = Home.Life;
    const FVector Death(-1300, 250, 0);
    if (!TestTrue(TEXT("Drop remaining ore"), Home.TryDeath(Items, Life, Death).IsEmpty())
        || !TestEqual(TEXT("One active cache"), Home.Caches.Num(), 1))
    {
        return false;
    }
    TestTrue(TEXT("Herbs"), Items.TryGather(4, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Brew"), Items.TryCraft(EFFRecipe::Brew, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Drink"), Items.TryDrink(Items.GetRevision()).IsEmpty());
    Home.Position = FVector(-3300, 200, 100);
    TestTrue(TEXT("Cannot strip world materials to Workshop"),
        UFFWorkshopSaveGame::Save(*Original, 75.0f, 100.0f, 9.5f, false, Fixture.Workshop) == EHomeResult::Invalid);
    TestTrue(TEXT("Save combined record"), Fixture.Save(*Original, Home, 75.0f, 9.5f) == EHomeResult::Success);
    FFFHomestead Restored;
    float Health = -1.0f;
    float Tonic = -1.0f;
    if (!TestTrue(TEXT("Load combined record"), Fixture.Load(*Fresh, Restored, Health, Tonic) == EHomeResult::Success)
        || !TestEqual(TEXT("Restored cache"), Restored.Caches.Num(), 1))
    {
        return false;
    }
    TestTrue(TEXT("One restored owner"), Restored.Owner == Home.Owner && Fresh->GetPersistentPlayerId() == Home.Owner);
    TestTrue(TEXT("Vitals and effects"), Health == 75.0f && Tonic == 9.5f);
    TestTrue(TEXT("Time, location and discovery"), Restored.ClockSeconds == Home.ClockSeconds
        && Restored.Position == Home.Position && Restored.bFieldActive);
    TestTrue(TEXT("Equipment, wear, claims, resources and skill"), Fresh->GetInventory() == Items
        && Fresh->GetProgression().IsSmithingUnlocked());
    TestTrue(TEXT("Home and contents"), Restored.Has(EFFPiece::Anchor)
        && Restored.GetStored(EFFItem::Timber) == 1 && Restored.IsValid(Items));
    for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
    {
        TestTrue(TEXT("Placed identity and location"), Home.PieceIds[Index] == Restored.PieceIds[Index]
            && Home.Locations[Index] == Restored.Locations[Index]);
    }
    const FGuid Id = Home.Caches[0].Id;
    TestTrue(TEXT("Cache identity and eligibility"), Restored.Caches[0].Id == Id && Restored.Caches[0].Location == Death
        && Restored.Caches[0].bHadFieldAnchor);
    FFFInventory& Loaded = Fresh->EditInventory();
    TestFalse(TEXT("Stale death rejected"), Restored.TryDeath(Loaded, Life, Death).IsEmpty());
    TestTrue(TEXT("No repeated wear or drop"), Loaded == Items && Restored.Caches.Num() == 1);
    TestTrue(TEXT("Recover once"), Restored.TryRecover(Loaded, Id, Loaded.GetRevision()).IsEmpty());
    TestTrue(TEXT("Save recovered state"), Fixture.Save(*Fresh, Restored, 60.0f) == EHomeResult::Success);
    TestTrue(TEXT("Load newest generation"), Fixture.Load(*Original, Home, Health, Tonic) == EHomeResult::Success);
    TestFalse(TEXT("Claim cannot repeat"), Home.TryRecover(Items, Id, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Only one ore, no active cache"), Items == Loaded && Items.GetCount(EFFItem::Ore) == 1
        && Home.Caches.IsEmpty() && Health == 60.0f && Tonic == 0.0f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomesteadWriteFailureTest,
    "FracturedFrontier.Homestead.Save.InterruptedAndCorrupt",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomesteadWriteFailureTest::RunTest(const FString& Parameters)
{
    const FScopedHomeSaveFixture Fixture;
    AFFPlayerState* Player = Fixture.Spawn();
    if (!TestNotNull(TEXT("Player"), Player))
    {
        return false;
    }
    FFFHomestead Home;
    Home.Owner = Player->GetPersistentPlayerId();
    float Health = 0;
    float Tonic = 0;
    TestTrue(TEXT("No silent import"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Missing);
    TArray<uint8> First;
    if (!TestTrue(TEXT("Initial snapshot"), Fixture.Save(*Player, Home, 90) == EHomeResult::Success)
        || !TestTrue(TEXT("Initial bytes"), FFileHelper::LoadFileToArray(First, *Fixture.A)))
    {
        return false;
    }
    FFFInventory& Items = Player->EditInventory();
    TestTrue(TEXT("Gather"), Items.TryGather(0, 0).IsEmpty());
    TestTrue(TEXT("Die"), Home.TryDeath(Items, 1, FVector(-200, 0, 0)).IsEmpty());
    TestTrue(TEXT("Failed write"), UFFWorkshopSaveGame::SaveWithWriter(*Player, 70, 100, 0, false, Fixture.Slot,
        [](const FString&, const TArray<uint8>&) { return false; }, &Home) == EHomeResult::WriteFailed);
    TestTrue(TEXT("Readback rejects short write"), UFFWorkshopSaveGame::SaveWithWriter(*Player, 70, 100, 0,
        false, Fixture.Slot, [](const FString& Path, const TArray<uint8>& Bytes)
        {
            TArray<uint8> Partial = Bytes;
            Partial.Pop();
            return FFileHelper::SaveArrayToFile(Partial, *Path);
        }, &Home) == EHomeResult::WriteFailed);
    TestTrue(TEXT("Last valid bytes untouched"), HomeBytesEqual(Fixture.A, First));
    TestTrue(TEXT("Load previous"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Recovered);
    TestTrue(TEXT("No partial death or depletion"), Home.Life == 1 && Home.Caches.IsEmpty()
        && !Items.IsClaimed(0) && Health == 90);
    TestTrue(TEXT("Repair known partial generation"), Fixture.Save(*Player, Home, 65) == EHomeResult::Success);
    TArray<uint8> Second;
    if (!TestTrue(TEXT("Second snapshot"), FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() > 48))
    {
        return false;
    }
    Second.Last() ^= 1;
    TestTrue(TEXT("Break checksum"), FFileHelper::SaveArrayToFile(Second, *Fixture.B));
    TestTrue(TEXT("Corruption recovery"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Recovered
        && Health == 90);
    // An empty cache array ends in its count followed by the CRC. Recompute CRC for semantic failures.
    TestTrue(TEXT("Implausible cache count"), MutateHomeFile(Fixture.B, Second, Second.Num() - 8, MAX_int32));
    TestTrue(TEXT("Rejected before allocation"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Protected
        && Health == 90);
    TestTrue(TEXT("Conflicting identity"), MutateHomeFile(Fixture.B, Second, 32, ~Home.Owner.A));
    Health = 31;
    Home.ClockSeconds = 5;
    TestTrue(TEXT("No ambiguous load or partial mutation"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Invalid
        && Health == 31 && Home.ClockSeconds == 5);
    TestTrue(TEXT("No overwrite"), Fixture.Save(*Player, Home, 75) == EHomeResult::Invalid);
    TestTrue(TEXT("Future version"), MutateHomeFile(Fixture.B, Second, 4, UFFWorkshopSaveGame::HomesteadVersion + 1));
    TArray<uint8> Future;
    TestTrue(TEXT("Future bytes"), FFileHelper::LoadFileToArray(Future, *Fixture.B));
    TestTrue(TEXT("Read-only fallback"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Protected
        && Health == 90);
    TestTrue(TEXT("Refuse primary write"), Fixture.Save(*Player, Home, 75) == EHomeResult::Protected);
    TestTrue(TEXT("Create recovery pair"), Fixture.Save(*Player, Home, 75, 0, true) == EHomeResult::Success);
    TestTrue(TEXT("Read separate pair"), Fixture.Load(*Player, Home, Health, Tonic, true) == EHomeResult::Success
        && Health == 75);
    TestTrue(TEXT("Both originals unchanged"), HomeBytesEqual(Fixture.A, First) && HomeBytesEqual(Fixture.B, Future));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomesteadMigrationTest,
    "FracturedFrontier.Homestead.Save.WorkshopV1Migration",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomesteadMigrationTest::RunTest(const FString& Parameters)
{
    const FScopedHomeSaveFixture Fixture;
    AFFPlayerState* Player = Fixture.Spawn();
    // Frozen Workshop v1 payload, independent of the current writer. Generation 10, owner (1,2,3,4),
    // 83 HP, two sword hits, ore node 0 split between the pack and the bench.
    TArray<uint8> Bytes = {
        0x46, 0x46, 0x57, 0x53, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x21, 0x2A, 0x8A, 0x49, 0x51, 0x4F, 0x07, 0xB2, 0xCA, 0x52, 0x7B, 0x8B, 0x04, 0x87, 0x6F, 0xEA,
        0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xA6, 0x42, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x00, 0x00, 0x00,
        0x49, 0x74, 0x65, 0x6D, 0x2E, 0x53, 0x77, 0x6F, 0x72, 0x64, 0x2E, 0x54, 0x72, 0x61, 0x69, 0x6E,
        0x69, 0x6E, 0x67, 0x04, 0x00, 0x00, 0x00, 0x4E, 0x6F, 0x6E, 0x65, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
    };
    const uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
    Bytes.Append(reinterpret_cast<const uint8*>(&Checksum), sizeof(Checksum));
    if (!TestNotNull(TEXT("Player"), Player)
        || !TestTrue(TEXT("Fixture created"), IFileManager::Get().MakeDirectory(*Fixture.Directory, true)
            && FFileHelper::SaveArrayToFile(Bytes, *Fixture.Legacy)))
    {
        return false;
    }
    TestTrue(TEXT("Slot isolation"), !UFFWorkshopSaveGame::ExistsHome(false, Fixture.Workshop)
        && !UFFWorkshopSaveGame::ExistsHome(false, Fixture.Slot));
    TestTrue(TEXT("Explicit copy"), UFFWorkshopSaveGame::MigrateWorkshop(100, Fixture.Workshop, Fixture.Slot)
        == EHomeResult::Success);
    FFFHomestead Home;
    float Health = 0;
    float Tonic = -1;
    TestTrue(TEXT("Migrated generation loads"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Success);
    const FFFInventory& Items = Player->GetInventory();
    TestTrue(TEXT("Preserved player"), Player->GetPersistentPlayerId() == FGuid(1, 2, 3, 4)
        && Health == 83 && Tonic == 0 && Player->GetProgression().GetSwordProficiency() == 2);
    TestTrue(TEXT("Preserved depletion and containers"), Items.IsClaimed(0) && Items.GetCount(EFFItem::Ore) == 1
        && Items.GetCount(EFFItem::Ore, true) == 1 && Items.GetRevision() == 2);
    TestTrue(TEXT("Clean authored world"), Home.Owner == Player->GetPersistentPlayerId() && Home.IsValid(Items)
        && Home.Life == 1 && Home.Caches.IsEmpty() && !Home.bFieldActive && Home.Position == FFFHomestead().Position);
    TestTrue(TEXT("Advance the new world"), Fixture.Save(*Player, Home, 55) == EHomeResult::Success);
    TestTrue(TEXT("Cannot import over existing world"), UFFWorkshopSaveGame::MigrateWorkshop(100, Fixture.Workshop,
        Fixture.Slot) == EHomeResult::Invalid);
    TestTrue(TEXT("New world retained"), Fixture.Load(*Player, Home, Health, Tonic) == EHomeResult::Success && Health == 55);
    TestTrue(TEXT("Original unchanged"), HomeBytesEqual(Fixture.Legacy, Bytes));
    return true;
}

#endif
