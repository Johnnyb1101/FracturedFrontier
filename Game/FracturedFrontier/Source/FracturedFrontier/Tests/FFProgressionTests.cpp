#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Persistence/FFCombatSaveGame.h"
#include "Persistence/FFPrototypeSaveGame.h"
#include "Player/FFPlayerState.h"
#include "Progression/FFProgression.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    constexpr int32 ProgressionFixtureUserIndex = 0;
    constexpr float FixtureBaseMaxHealth = 100.0f;
    constexpr TCHAR SwordDisciplineId[] = TEXT("Specialty.Sword.Discipline");
    constexpr TCHAR FollowThroughId[] = TEXT("Specialty.Sword.FollowThrough");
    constexpr TCHAR ReserveId[] = TEXT("Specialty.Conditioning.Reserve");
    constexpr TCHAR ResolveId[] = TEXT("Specialty.Conditioning.Resolve");

    struct FScopedProgressionFixture
    {
        const FString Slot = TEXT("FF_Test_Duel_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);

        ~FScopedProgressionFixture()
        {
            if (UGameplayStatics::DoesSaveGameExist(Slot, ProgressionFixtureUserIndex))
            {
                UGameplayStatics::DeleteGameInSlot(Slot, ProgressionFixtureUserIndex);
            }
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        AFFPlayerState* SpawnPlayerState() const
        {
            return World ? World->SpawnActor<AFFPlayerState>() : nullptr;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFProgressionAwardsTest,
    "FracturedFrontier.Progression.Awards",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFProgressionAwardsTest::RunTest(const FString& Parameters)
{
    const FScopedProgressionFixture Fixture;
    AFFPlayerState* Player = Fixture.SpawnPlayerState();
    if (!TestNotNull(TEXT("Player state"), Player))
    {
        return false;
    }

    const FFFProgression& Progression = Player->GetProgression();
    TestTrue(TEXT("A sword hit advances proficiency"), Player->RecordSwordHit());
    TestEqual(TEXT("Early sword practice advances by two"), Progression.GetSwordProficiency(), 2);
    TestEqual(TEXT("Sword practice does not advance defense"), Progression.GetDefenseProficiency(), 0);
    for (int32 Action = 0; Action < 4; ++Action)
    {
        TestTrue(TEXT("Eligible sword hit"), Player->RecordSwordHit());
        TestTrue(TEXT("Eligible defense"), Player->RecordEffectiveDefense());
    }
    TestEqual(TEXT("Sword practice slows after the early tier"), Progression.GetSwordProficiency(), 9);
    TestEqual(TEXT("Defense has independent early practice"), Progression.GetDefenseProficiency(), 8);
    TestEqual(TEXT("Proficiency yields sword damage"), Progression.GetCombatBonuses().DamageBonus, 2.0f);
    TestEqual(TEXT("Proficiency yields stamina"), Progression.GetCombatBonuses().MaxStaminaBonus, 4.0f);

    for (int32 Action = 0; Action < FFFProgression::MaxProficiency; ++Action)
    {
        Player->RecordSwordHit();
        Player->RecordEffectiveDefense();
    }
    TestFalse(TEXT("Sword practice cannot exceed the cap"), Player->RecordSwordHit());
    TestFalse(TEXT("Defense practice cannot exceed the cap"), Player->RecordEffectiveDefense());
    TestEqual(TEXT("Sword reaches the cap"), Progression.GetSwordProficiency(), FFFProgression::MaxProficiency);
    TestEqual(TEXT("Defense reaches the cap"), Progression.GetDefenseProficiency(), FFFProgression::MaxProficiency);
    TestEqual(TEXT("Practice grants no experience"), Progression.GetExperience(), 0);
    TestEqual(TEXT("Practice grants no skill points"), Progression.GetAvailablePoints(), 0);

    TestFalse(TEXT("Reject an empty claim ID"), Player->TryClaimCombatVictory(NAME_None));
    TestFalse(TEXT("Reject an ineligible victory"), Player->TryClaimCombatVictory(FName(TEXT("Encounter.Other"))));
    TestTrue(TEXT("The first eligible victory is accepted"), Player->TryClaimCombatVictory(FFFProgression::DuelVictoryId()));
    TestFalse(TEXT("Repeating the eligible victory gives no reward"), Player->TryClaimCombatVictory(FFFProgression::DuelVictoryId()));
    TestEqual(TEXT("Exactly one victory grants experience"), Progression.GetExperience(), 100);
    TestEqual(TEXT("Experience converts to a capped pool"), Progression.GetEarnedPoints(), FFFProgression::PointBudget);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFProgressionSpecialtiesTest,
    "FracturedFrontier.Progression.Specialties",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFProgressionSpecialtiesTest::RunTest(const FString& Parameters)
{
    const FScopedProgressionFixture Fixture;
    AFFPlayerState* Player = Fixture.SpawnPlayerState();
    if (!TestNotNull(TEXT("Player state"), Player))
    {
        return false;
    }

    const FName SwordDiscipline(SwordDisciplineId);
    const FName FollowThrough(FollowThroughId);
    const FName Reserve(ReserveId);
    const FName Resolve(ResolveId);
    const FFFProgression& Progression = Player->GetProgression();
    TSet<FName> SeenNodes;
    int32 TotalCost = 0;
    for (const FFFSpecialtyNode& Node : FFFProgression::GetSpecialtyNodes())
    {
        TestTrue(TEXT("Definitions have distinct stable IDs"), !Node.Id.IsNone() && !SeenNodes.Contains(Node.Id));
        TestTrue(TEXT("Definitions present their name and effect"), !Node.Name.IsEmpty() && !Node.Description.IsEmpty());
        TestTrue(TEXT("Prerequisites refer to an earlier node"), Node.PrerequisiteId.IsNone() || SeenNodes.Contains(Node.PrerequisiteId));
        TestTrue(TEXT("A specialty costs at least one point"), Node.Cost > 0);
        SeenNodes.Add(Node.Id);
        TotalCost += Node.Cost;
    }
    TestEqual(TEXT("Two paths have two nodes each"), SeenNodes.Num(), 4);
    TestTrue(TEXT("The point budget cannot buy the entire graph"), TotalCost > FFFProgression::PointBudget);
    TestTrue(TEXT("An unknown node is rejected"), Player->TryUnlockSpecialty(NAME_None) == EFFSpecialtyUnlockResult::UnknownNode);
    TestTrue(TEXT("A root requires points"), Player->TryUnlockSpecialty(SwordDiscipline) == EFFSpecialtyUnlockResult::InsufficientPoints);
    TestTrue(TEXT("Claim points"), Player->TryClaimCombatVictory(FFFProgression::DuelVictoryId()));
    TestTrue(TEXT("Sword upgrade requires its root"),
        Player->TryUnlockSpecialty(FollowThrough) == EFFSpecialtyUnlockResult::MissingPrerequisite);
    TestTrue(TEXT("Conditioning upgrade requires its root"),
        Player->TryUnlockSpecialty(Resolve) == EFFSpecialtyUnlockResult::MissingPrerequisite);
    TestEqual(TEXT("Rejected specialties consume no points"), Progression.GetSpentPoints(), 0);
    TestTrue(TEXT("Preview finds the sword root affordable"),
        Progression.GetSpecialtyUnlockResult(SwordDiscipline) == EFFSpecialtyUnlockResult::Unlocked);
    TestTrue(TEXT("Both roots are affordable as a first choice"),
        Progression.GetSpecialtyUnlockResult(Reserve) == EFFSpecialtyUnlockResult::Unlocked);
    TestFalse(TEXT("Preview leaves the sword root locked"), Progression.IsSpecialtyUnlocked(SwordDiscipline));
    TestTrue(TEXT("Buy the sword root"), Player->TryUnlockSpecialty(SwordDiscipline) == EFFSpecialtyUnlockResult::Unlocked);
    TestTrue(TEXT("Buying the same node again is refused"),
        Player->TryUnlockSpecialty(SwordDiscipline) == EFFSpecialtyUnlockResult::AlreadyUnlocked);
    TestTrue(TEXT("Buy the sword upgrade"), Player->TryUnlockSpecialty(FollowThrough) == EFFSpecialtyUnlockResult::Unlocked);
    TestTrue(TEXT("The other root draws from the same pool"),
        Player->TryUnlockSpecialty(Reserve) == EFFSpecialtyUnlockResult::InsufficientPoints);
    TestTrue(TEXT("Both sword investments are unlocked"),
        Progression.IsSpecialtyUnlocked(SwordDiscipline) && Progression.IsSpecialtyUnlocked(FollowThrough));
    TestEqual(TEXT("The two sword effects combine"), Progression.GetCombatBonuses().DamageBonus, 10.0f);
    TestEqual(TEXT("Only successful purchases charge points"), Progression.GetSpentPoints(), FFFProgression::PointBudget);
    TestEqual(TEXT("The shared pool is exhausted"), Progression.GetAvailablePoints(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFCombatSaveRoundTripTest,
    "FracturedFrontier.Progression.SaveRoundTrip",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFCombatSaveRoundTripTest::RunTest(const FString& Parameters)
{
    const FScopedProgressionFixture Fixture;
    AFFPlayerState* Original = Fixture.SpawnPlayerState();
    AFFPlayerState* Fresh = Fixture.SpawnPlayerState();
    if (!TestNotNull(TEXT("Original player state"), Original) || !TestNotNull(TEXT("Fresh player state"), Fresh))
    {
        return false;
    }

    const FGuid OriginalId = Original->GetPersistentPlayerId();
    const FName Reserve(ReserveId);
    const FName Resolve(ResolveId);
    Original->RecordSwordHit();
    Original->RecordEffectiveDefense();
    Original->RecordEffectiveDefense();
    TestTrue(TEXT("Claim victory before saving"), Original->TryClaimCombatVictory(FFFProgression::DuelVictoryId()));
    TestTrue(TEXT("Buy Reserve before saving"), Original->TryUnlockSpecialty(Reserve) == EFFSpecialtyUnlockResult::Unlocked);
    TestTrue(TEXT("Buy Resolve before saving"), Original->TryUnlockSpecialty(Resolve) == EFFSpecialtyUnlockResult::Unlocked);
    TestFalse(TEXT("A defeated player cannot be saved"), UFFCombatSaveGame::SaveDuel(*Original, 0.0f, FixtureBaseMaxHealth, Fixture.Slot));
    TestFalse(TEXT("Health above the upgraded maximum cannot be saved"),
        UFFCombatSaveGame::SaveDuel(*Original, 116.0f, FixtureBaseMaxHealth, Fixture.Slot));
    if (!TestTrue(TEXT("Health above base maximum is valid with the health specialty"),
        UFFCombatSaveGame::SaveDuel(*Original, 113.0f, FixtureBaseMaxHealth, Fixture.Slot)))
    {
        return false;
    }

    TestFalse(TEXT("A fresh player cannot overwrite another identity"),
        UFFCombatSaveGame::SaveDuel(*Fresh, FixtureBaseMaxHealth, FixtureBaseMaxHealth, Fixture.Slot));
    float LoadedHealth = 0.0f;
    if (!TestTrue(TEXT("Load saved progression into a fresh player"),
        UFFCombatSaveGame::LoadDuel(*Fresh, FixtureBaseMaxHealth, LoadedHealth, Fixture.Slot)))
    {
        return false;
    }

    const FFFProgression& Progression = Fresh->GetProgression();
    TestTrue(TEXT("The identity is restored"), Fresh->GetPersistentPlayerId() == OriginalId);
    TestEqual(TEXT("The training sword is restored"), Fresh->GetEquippedSwordId(), AFFPlayerState::StarterSwordId());
    TestEqual(TEXT("Safe-spawn health is restored"), LoadedHealth, 113.0f);
    TestEqual(TEXT("Sword proficiency survived reload"), Progression.GetSwordProficiency(), 2);
    TestEqual(TEXT("Defense proficiency survived reload"), Progression.GetDefenseProficiency(), 4);
    TestEqual(TEXT("Experience survived reload"), Progression.GetExperience(), 100);
    TestEqual(TEXT("Earned points survived reload"), Progression.GetEarnedPoints(), FFFProgression::PointBudget);
    TestEqual(TEXT("Spent points survived reload"), Progression.GetSpentPoints(), FFFProgression::PointBudget);
    TestTrue(TEXT("Both node IDs survived reload"), Progression.IsSpecialtyUnlocked(Reserve) && Progression.IsSpecialtyUnlocked(Resolve));
    TestTrue(TEXT("The victory ID survived reload"), Progression.GetClaimedVictoryId() == FFFProgression::DuelVictoryId());
    TestFalse(TEXT("Reloading cannot re-award victory"), Fresh->TryClaimCombatVictory(FFFProgression::DuelVictoryId()));
    TestEqual(TEXT("Derived stamina includes proficiency and Reserve"), Progression.GetCombatBonuses().MaxStaminaBonus, 12.0f);
    TestEqual(TEXT("Derived health includes Resolve once"), Progression.GetCombatBonuses().MaxHealthBonus, 15.0f);

    TestTrue(TEXT("A restored identity can resave"), UFFCombatSaveGame::SaveDuel(*Fresh, 90.0f, FixtureBaseMaxHealth, Fixture.Slot));
    TestTrue(TEXT("A replacement snapshot can be loaded"), UFFCombatSaveGame::LoadDuel(*Fresh, FixtureBaseMaxHealth, LoadedHealth, Fixture.Slot));
    TestEqual(TEXT("The replacement health is restored"), LoadedHealth, 90.0f);
    TestEqual(TEXT("Reload does not stack effects"), Progression.GetCombatBonuses().MaxHealthBonus, 15.0f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFCombatSaveRejectionTest,
    "FracturedFrontier.Progression.SaveRejection",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFCombatSaveRejectionTest::RunTest(const FString& Parameters)
{
    const FScopedProgressionFixture Fixture;
    AFFPlayerState* Player = Fixture.SpawnPlayerState();
    if (!TestNotNull(TEXT("Player state"), Player))
    {
        return false;
    }

    const FGuid OriginalId = Player->GetPersistentPlayerId();
    float LoadedHealth = 23.0f;
    TestFalse(TEXT("Missing saves are rejected"), UFFCombatSaveGame::LoadDuel(*Player, FixtureBaseMaxHealth, LoadedHealth, Fixture.Slot));
    if (!TestTrue(TEXT("Prepare an isolated save"), UFFCombatSaveGame::SaveDuel(*Player, 95.0f, FixtureBaseMaxHealth, Fixture.Slot)))
    {
        return false;
    }
    TestFalse(TEXT("A slot with the wrong case is rejected"),
        UFFCombatSaveGame::LoadDuel(*Player, FixtureBaseMaxHealth, LoadedHealth, Fixture.Slot.ToLower()));

    TArray<uint8> ValidBytes;
    if (!TestTrue(TEXT("Read the valid snapshot bytes"),
        UGameplayStatics::LoadDataFromSlot(ValidBytes, Fixture.Slot, ProgressionFixtureUserIndex) && ValidBytes.Num() > 1))
    {
        return false;
    }

    Player->RecordSwordHit();
    const auto TestRejectedSnapshot = [this, &Fixture, Player, &LoadedHealth, OriginalId](const FString& Label)
    {
        TArray<uint8> OriginalBytes;
        if (!TestTrue(Label + TEXT(" bytes can be read"),
            UGameplayStatics::LoadDataFromSlot(OriginalBytes, Fixture.Slot, ProgressionFixtureUserIndex)))
        {
            return;
        }

        TestFalse(Label + TEXT(" cannot be loaded"), UFFCombatSaveGame::LoadDuel(*Player, FixtureBaseMaxHealth, LoadedHealth, Fixture.Slot));
        TestTrue(Label + TEXT(" preserves the live identity"), Player->GetPersistentPlayerId() == OriginalId);
        TestEqual(Label + TEXT(" preserves live proficiency"), Player->GetProgression().GetSwordProficiency(), 2);
        TestEqual(Label + TEXT(" preserves the health output"), LoadedHealth, 23.0f);
        TestFalse(Label + TEXT(" cannot be overwritten"), UFFCombatSaveGame::SaveDuel(*Player, 90.0f, FixtureBaseMaxHealth, Fixture.Slot));

        TArray<uint8> FinalBytes;
        TestTrue(Label + TEXT(" bytes were preserved"),
            UGameplayStatics::LoadDataFromSlot(FinalBytes, Fixture.Slot, ProgressionFixtureUserIndex) && OriginalBytes == FinalBytes);
    };

    UFFPrototypeSaveGame* ForeignSave = NewObject<UFFPrototypeSaveGame>();
    ForeignSave->Version = UFFPrototypeSaveGame::CurrentVersion;
    ForeignSave->WorldId = AFFPlayerState::TestWorldId();
    ForeignSave->PersistentPlayerId = OriginalId;
    TestTrue(TEXT("Write a Stage 2A snapshot to the isolated slot"),
        UGameplayStatics::SaveGameToSlot(ForeignSave, Fixture.Slot, ProgressionFixtureUserIndex));
    TestRejectedSnapshot(TEXT("Stage 2A snapshot"));

    UFFCombatSaveGame* InvalidSave = Cast<UFFCombatSaveGame>(UGameplayStatics::LoadGameFromMemory(ValidBytes));
    if (!TestNotNull(TEXT("Load a snapshot copy for mutation"), InvalidSave))
    {
        return false;
    }
    InvalidSave->Version = UFFCombatSaveGame::CurrentVersion + 1;
    TestTrue(TEXT("Write an unsupported version"), UGameplayStatics::SaveGameToSlot(InvalidSave, Fixture.Slot, ProgressionFixtureUserIndex));
    TestRejectedSnapshot(TEXT("Unsupported version"));

    InvalidSave->Version = UFFCombatSaveGame::CurrentVersion;
    InvalidSave->EquippedSwordId = FName(TEXT("Item.Unknown"));
    TestTrue(TEXT("Write an unsupported sword ID"), UGameplayStatics::SaveGameToSlot(InvalidSave, Fixture.Slot, ProgressionFixtureUserIndex));
    TestRejectedSnapshot(TEXT("Unsupported sword"));

    InvalidSave->EquippedSwordId = AFFPlayerState::StarterSwordId();
    InvalidSave->SafeSpawnHealth = FixtureBaseMaxHealth + 1.0f;
    TestTrue(TEXT("Write an invalid health value"), UGameplayStatics::SaveGameToSlot(InvalidSave, Fixture.Slot, ProgressionFixtureUserIndex));
    TestRejectedSnapshot(TEXT("Invalid health"));

    InvalidSave->SafeSpawnHealth = FixtureBaseMaxHealth;
    const FIntProperty* ExperienceProperty = FindFProperty<FIntProperty>(FFFProgression::StaticStruct(), FName(TEXT("Experience")));
    if (!TestNotNull(TEXT("Reflected experience property"), ExperienceProperty))
    {
        return false;
    }
    ExperienceProperty->SetPropertyValue_InContainer(&InvalidSave->Progression, 100);
    TestTrue(TEXT("Write experience without a matching claim"), UGameplayStatics::SaveGameToSlot(InvalidSave, Fixture.Slot, ProgressionFixtureUserIndex));
    TestRejectedSnapshot(TEXT("Experience without a claim"));

    ValidBytes.Pop();
    TestTrue(TEXT("Write a truncated snapshot"), UGameplayStatics::SaveDataToSlot(ValidBytes, Fixture.Slot, ProgressionFixtureUserIndex));
    TestRejectedSnapshot(TEXT("Truncated snapshot"));
    return true;
}

#endif
