#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Inventory/FFInventory.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Persistence/FFWorkshopSaveGame.h"
#include "Player/FFPlayerState.h"

namespace
{
    using EWorkshopResult = EFFWorkshopSaveResult;

    struct FScopedWorkshopFixture
    {
        const FString Slot = TEXT("FF_Test_Workshop_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString Root = FPaths::ProjectSavedDir() / TEXT("SaveGames") / Slot;
        const FString A = Root + TEXT("_A.sav");
        const FString B = Root + TEXT("_B.sav");
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);

        ~FScopedWorkshopFixture()
        {
            IFileManager::Get().Delete(*A);
            IFileManager::Get().Delete(*B);
            IFileManager::Get().Delete(*(Root + TEXT("_Recovery_A.sav")));
            IFileManager::Get().Delete(*(Root + TEXT("_Recovery_B.sav")));
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        AFFPlayerState* Spawn() const
        {
            return World ? World->SpawnActor<AFFPlayerState>() : nullptr;
        }

        EWorkshopResult Save(const AFFPlayerState& Player, float Health, float Tonic = 0.0f, bool bCopy = false) const
        {
            return UFFWorkshopSaveGame::Save(Player, Health, 100.0f, Tonic, bCopy, Slot);
        }

        EWorkshopResult Load(AFFPlayerState& Player, float& Health, float& Tonic, bool bCopy = false) const
        {
            return UFFWorkshopSaveGame::Load(Player, 100.0f, Health, Tonic, bCopy, Slot);
        }
    };

    bool WorkshopBytesEqual(const FString& Path, const TArray<uint8>& Expected)
    {
        TArray<uint8> Bytes;
        return FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes == Expected;
    }

    // Mutate a field and deliberately recompute the CRC to test semantic validation independently.
    bool WriteWorkshopMutation(const FString& Path, TArray<uint8> Bytes, int32 Offset, uint32 Value)
    {
        const int32 PayloadSize = Bytes.Num() - static_cast<int32>(sizeof(uint32));
        if (Offset < 0 || Offset + 4 > PayloadSize)
        {
            return false;
        }
        FMemory::Memcpy(Bytes.GetData() + Offset, &Value, sizeof(Value));
        const uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), PayloadSize);
        FMemory::Memcpy(Bytes.GetData() + PayloadSize, &Checksum, sizeof(Checksum));
        return FFileHelper::SaveArrayToFile(Bytes, *Path);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWorkshopRoundTripTest,
    "FracturedFrontier.Workshop.Save.RoundTrip",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFWorkshopRoundTripTest::RunTest(const FString& Parameters)
{
    const FScopedWorkshopFixture Fixture;
    AFFPlayerState* Original = Fixture.Spawn();
    AFFPlayerState* Fresh = Fixture.Spawn();
    if (!TestNotNull(TEXT("Workshop player"), Original) || !TestNotNull(TEXT("New player"), Fresh))
    {
        return false;
    }
    float Health = -1.0f;
    float Tonic = -1.0f;
    TestTrue(TEXT("Missing pair"), Fixture.Load(*Original, Health, Tonic) == EWorkshopResult::Missing);
    TestTrue(TEXT("Only workshop slots are accepted"),
        UFFWorkshopSaveGame::Load(*Original, 100.0f, Health, Tonic, false, TEXT("FF_Test_Duel")) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Death is unsafe"), Fixture.Save(*Original, 0.0f) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Cannot save health above maximum"), Fixture.Save(*Original, 101.0f) == EWorkshopResult::Invalid);
    TestTrue(TEXT("No free tonic"), Fixture.Save(*Original, 90.0f, 1.0f) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Initial state saved"), Fixture.Save(*Original, 90.0f) == EWorkshopResult::Success);
    TestTrue(TEXT("Pair exists"), UFFWorkshopSaveGame::Exists(false, Fixture.Slot));
    TestTrue(TEXT("Another player cannot overwrite"), Fixture.Save(*Fresh, 90.0f) == EWorkshopResult::Invalid);

    FFFInventory& Items = Original->EditInventory();
    TestTrue(TEXT("Ore"), Items.TryGather(0, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Timber"), Items.TryGather(2, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Forge"), Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("A craft and its award must agree"), Fixture.Save(*Original, 90.0f) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Craft award"), Original->TryClaimCraftAward());
    TestTrue(TEXT("Smithing"), Original->TryUnlockSmithing() == EFFSpecialtyUnlockResult::Unlocked);
    TestTrue(TEXT("Equip"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Deposit"), Items.TryTransfer(EFFItem::Timber, 1, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Ember"), Items.TryGather(6, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Ember requires victory"), Fixture.Save(*Original, 90.0f) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Warden claim"), Original->TryClaimCombatVictory(FFFProgression::DuelVictoryId()));
    TestTrue(TEXT("Specialty"), Original->TryUnlockSpecialty(FName(TEXT("Specialty.Conditioning.Reserve")))
        == EFFSpecialtyUnlockResult::Unlocked);
    TestTrue(TEXT("Temper"), Items.TryCraft(EFFRecipe::Temper, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Wear"), Items.WearSword());
    TestTrue(TEXT("Herbs"), Items.TryGather(4, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Brew"), Items.TryCraft(EFFRecipe::Brew, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Drink"), Items.TryDrink(Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("No extended tonic"), Fixture.Save(*Original, 80.0f, 61.0f) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Second generation saved"), Fixture.Save(*Original, 80.0f, 15.5f) == EWorkshopResult::Success);
    TestTrue(TEXT("Newest generation loaded"), Fixture.Load(*Fresh, Health, Tonic) == EWorkshopResult::Success);
    TestTrue(TEXT("Restore persistent identity"), Fresh->GetPersistentPlayerId() == Original->GetPersistentPlayerId());
    TestEqual(TEXT("Health"), Health, 80.0f);
    TestEqual(TEXT("Tonic seconds"), Tonic, 15.5f);
    TestTrue(TEXT("Restore both containers, depletion, revision, quality, equipment and wear"), Fresh->GetInventory() == Items);
    TestTrue(TEXT("Restored iron sword overrides starter"), Fresh->GetEquippedSwordId() == Original->GetEquippedSwordId()
        && Fresh->GetEquippedSwordId() != AFFPlayerState::StarterSwordId());
    TestTrue(TEXT("Spent materials still unlock recipes"), Fresh->GetInventory().IsKnown(EFFRecipe::Temper)
        && Fresh->GetInventory().IsKnown(EFFRecipe::Brew));
    TestTrue(TEXT("Specialties and Smithing restored"), Fresh->GetProgression().IsSmithingUnlocked()
        && Fresh->GetProgression().IsSpecialtyUnlocked(FName(TEXT("Specialty.Conditioning.Reserve"))));
    TestFalse(TEXT("No repeated craft award"), Fresh->TryClaimCraftAward());
    TestFalse(TEXT("No repeated victory"), Fresh->TryClaimCombatVictory(FFFProgression::DuelVictoryId()));
    TestFalse(TEXT("No duplicate loot"), Fresh->EditInventory().TryGather(6, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Third generation replaces A"), Fixture.Save(*Fresh, 70.0f) == EWorkshopResult::Success);
    TestTrue(TEXT("A wins over older B"), Fixture.Load(*Original, Health, Tonic) == EWorkshopResult::Success);
    TestEqual(TEXT("Third health"), Health, 70.0f);
    TestEqual(TEXT("Tonic expired"), Tonic, 0.0f);
    TestTrue(TEXT("Unequip restored iron sword"), Fresh->EditInventory().TryEquip(Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Permanent fallback retained"), Fresh->GetEquippedSwordId(), AFFPlayerState::StarterSwordId());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWorkshopWriteFailureTest,
    "FracturedFrontier.Workshop.Save.Interruption",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFWorkshopWriteFailureTest::RunTest(const FString& Parameters)
{
    const FScopedWorkshopFixture Fixture;
    AFFPlayerState* Player = Fixture.Spawn();
    TArray<uint8> First;
    if (!TestNotNull(TEXT("Player"), Player)
        || !TestTrue(TEXT("First generation"), Fixture.Save(*Player, 80.0f) == EWorkshopResult::Success)
        || !TestTrue(TEXT("Original bytes"), FFileHelper::LoadFileToArray(First, *Fixture.A)))
    {
        return false;
    }
    TestTrue(TEXT("Simulated write error"), UFFWorkshopSaveGame::SaveWithWriter(*Player, 60.0f, 100.0f, 0.0f,
        false, Fixture.Slot, [](const FString&, const TArray<uint8>&) { return false; }) == EWorkshopResult::WriteFailed);
    TestTrue(TEXT("Gather before interrupted write"), Player->EditInventory().TryGather(0, 0).IsEmpty());
    TestTrue(TEXT("Readback detects a short write"), UFFWorkshopSaveGame::SaveWithWriter(*Player, 60.0f, 100.0f, 0.0f,
        false, Fixture.Slot, [](const FString& Path, const TArray<uint8>& Bytes)
        {
            TArray<uint8> Partial = Bytes;
            Partial.Pop();
            return FFileHelper::SaveArrayToFile(Partial, *Path);
        }) == EWorkshopResult::WriteFailed);
    TestTrue(TEXT("Prior bytes unchanged"), WorkshopBytesEqual(Fixture.A, First));
    float Health = -1.0f;
    float Tonic = -1.0f;
    TestTrue(TEXT("Fallback after interrupted write"), Fixture.Load(*Player, Health, Tonic) == EWorkshopResult::Recovered);
    TestEqual(TEXT("Prior health"), Health, 80.0f);
    TestFalse(TEXT("No partial resource change"), Player->GetInventory().IsClaimed(0));
    TestTrue(TEXT("Replace damaged generation"), Fixture.Save(*Player, 50.0f) == EWorkshopResult::Success);
    TArray<uint8> Second;
    if (!TestTrue(TEXT("Second generation bytes"), FFileHelper::LoadFileToArray(Second, *Fixture.B) && Second.Num() > 8))
    {
        return false;
    }
    Second.Last() ^= 1;
    TestTrue(TEXT("Corrupt checksum"), FFileHelper::SaveArrayToFile(Second, *Fixture.B));
    TestTrue(TEXT("Fallback after corruption"), Fixture.Load(*Player, Health, Tonic) == EWorkshopResult::Recovered);
    TestEqual(TEXT("Corrupt generation ignored"), Health, 80.0f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWorkshopProtectionTest,
    "FracturedFrontier.Workshop.Save.Protection",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFWorkshopProtectionTest::RunTest(const FString& Parameters)
{
    const FScopedWorkshopFixture Fixture;
    AFFPlayerState* Player = Fixture.Spawn();
    TArray<uint8> First;
    TArray<uint8> Second;
    if (!TestNotNull(TEXT("Player"), Player)
        || !TestTrue(TEXT("Generation A"), Fixture.Save(*Player, 90.0f) == EWorkshopResult::Success)
        || !TestTrue(TEXT("Generation B"), Fixture.Save(*Player, 70.0f) == EWorkshopResult::Success)
        || !TestTrue(TEXT("Read A"), FFileHelper::LoadFileToArray(First, *Fixture.A))
        || !TestTrue(TEXT("Read B"), FFileHelper::LoadFileToArray(Second, *Fixture.B)))
    {
        return false;
    }

    // V1 starts with magic, version, generation, world GUID and player GUID.
    float Health = -1.0f;
    float Tonic = -1.0f;
    TestTrue(TEXT("Foreign owner"), WriteWorkshopMutation(Fixture.B, Second, 32, ~Player->GetPersistentPlayerId().A));
    TestTrue(TEXT("Mixed owners are ambiguous"), Fixture.Load(*Player, Health, Tonic) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Mixed owners cannot be overwritten"), Fixture.Save(*Player, 80.0f) == EWorkshopResult::Invalid);
    TestTrue(TEXT("Foreign world"), WriteWorkshopMutation(Fixture.B, Second, 16, 0));
    TestTrue(TEXT("Foreign world protected"), Fixture.Save(*Player, 80.0f) == EWorkshopResult::Protected);
    TestTrue(TEXT("Unsupported generation"), WriteWorkshopMutation(Fixture.B, Second, 4, UFFWorkshopSaveGame::CurrentVersion + 1));
    TArray<uint8> Future;
    TestTrue(TEXT("Read future bytes"), FFileHelper::LoadFileToArray(Future, *Fixture.B));
    TestTrue(TEXT("Load older generation read-only"), Fixture.Load(*Player, Health, Tonic) == EWorkshopResult::Protected);
    TestEqual(TEXT("Supported health"), Health, 90.0f);
    TestTrue(TEXT("Autosave refused"), Fixture.Save(*Player, 60.0f) == EWorkshopResult::Protected);
    TestTrue(TEXT("Separate copy"), Fixture.Save(*Player, 60.0f, 0.0f, true) == EWorkshopResult::Success);
    TestTrue(TEXT("Load copy"), Fixture.Load(*Player, Health, Tonic, true) == EWorkshopResult::Success);
    TestEqual(TEXT("Recovery copy health"), Health, 60.0f);
    TestTrue(TEXT("Both originals preserved"), WorkshopBytesEqual(Fixture.A, First) && WorkshopBytesEqual(Fixture.B, Future));

    // The fixed inventory tail ends with twelve amounts, five integers, flags and CRC.
    const int32 PackOffset = First.Num() - (12 + 5) * 4 - 1 - 4;
    TestTrue(TEXT("Out-of-range stack with valid CRC"), WriteWorkshopMutation(Fixture.A, First, PackOffset, MAX_int32));
    TestTrue(TEXT("Neither generation usable"), Fixture.Load(*Player, Health, Tonic) == EWorkshopResult::Invalid);
    TestTrue(TEXT("No silent reset"), Fixture.Save(*Player, 50.0f) == EWorkshopResult::Invalid);
    TestEqual(TEXT("No partial load"), Health, 60.0f);
    TestTrue(TEXT("Oversized definition ID"), WriteWorkshopMutation(Fixture.A, First, 76, MAX_int32));
    TestTrue(TEXT("Reject unbounded length"), Fixture.Load(*Player, Health, Tonic) == EWorkshopResult::Invalid);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWorkshopCatalogTest,
    "FracturedFrontier.Workshop.Save.IncompatibleIds",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFWorkshopCatalogTest::RunTest(const FString& Parameters)
{
    const FScopedWorkshopFixture Fixture;
    AFFPlayerState* Player = Fixture.Spawn();
    TArray<uint8> First;
    TArray<uint8> Second;
    if (!TestNotNull(TEXT("Player"), Player)
        || !TestTrue(TEXT("Supported generation"), Fixture.Save(*Player, 90.0f) == EWorkshopResult::Success)
        || !TestTrue(TEXT("Claim victory"), Player->TryClaimCombatVictory(FFFProgression::DuelVictoryId()))
        || !TestTrue(TEXT("Buy specialty"), Player->TryUnlockSpecialty(FName(TEXT("Specialty.Conditioning.Reserve")))
            == EFFSpecialtyUnlockResult::Unlocked)
        || !TestTrue(TEXT("New generation"), Fixture.Save(*Player, 70.0f) == EWorkshopResult::Success)
        || !TestTrue(TEXT("Read A"), FFileHelper::LoadFileToArray(First, *Fixture.A))
        || !TestTrue(TEXT("Read B"), FFileHelper::LoadFileToArray(Second, *Fixture.B)))
    {
        return false;
    }

    // V1 puts length-prefixed IDs after its 76-byte fixed prefix and a count before the specialty list.
    const int32 Sword = 76 + 4;
    const int32 Victory = Sword + AFFPlayerState::StarterSwordId().ToString().Len() + 4;
    const int32 Specialty = Victory + FFFProgression::DuelVictoryId().ToString().Len() + 8;
    for (const int32 Offset : { Sword, Victory, Specialty })
    {
        TArray<uint8> Unknown;
        TestTrue(TEXT("Replace first four ID characters with XXXX and repair CRC"),
            WriteWorkshopMutation(Fixture.B, Second, Offset, 0x58585858u));
        TestTrue(TEXT("Read incompatible generation"), FFileHelper::LoadFileToArray(Unknown, *Fixture.B));
        float Health = -1.0f;
        float Tonic = -1.0f;
        TestTrue(TEXT("Fallback is read-only"), Fixture.Load(*Player, Health, Tonic) == EWorkshopResult::Protected);
        TestEqual(TEXT("Restore supported health"), Health, 90.0f);
        TestTrue(TEXT("No unsupported claim applied"), Player->GetProgression().GetClaimedVictoryId().IsNone());
        TestTrue(TEXT("Refuse overwrite"), Fixture.Save(*Player, 60.0f) == EWorkshopResult::Protected);
        TestTrue(TEXT("Preserve both originals"), WorkshopBytesEqual(Fixture.A, First) && WorkshopBytesEqual(Fixture.B, Unknown));
    }
    return true;
}

#endif
