#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

namespace
{
    struct FNightCombatWorld
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);

        ~FNightCombatWorld()
        {
            if (World)
            {
                World->DestroyWorld(false);
            }
        }
    };

    void RestAfterTwoGuards(UFFCombatComponent& Combat, FAutomationTestBase& Test)
    {
        Test.TestTrue(TEXT("First guard spends stamina"), Combat.StartGuard());
        Combat.StopGuard();
        Test.TestTrue(TEXT("Second guard spends stamina"), Combat.StartGuard());
        Combat.StopGuard();
        Combat.TickComponent(.65f, LEVELTICK_All, &Combat.PrimaryComponentTick);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFNightCombatPreparationTest, "FracturedFrontier.Combat.NightPreparation",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFNightCombatPreparationTest::RunTest(const FString& Parameters)
{
    const FNightCombatWorld Fixture;
    if (!TestNotNull(TEXT("Isolated world"), Fixture.World))
    {
        return false;
    }
    ACharacter* Player = Fixture.World->SpawnActor<ACharacter>();
    if (!TestNotNull(TEXT("Player"), Player))
    {
        return false;
    }
    auto* Combat = NewObject<UFFCombatComponent>(Player);
    Combat->RegisterComponent();
    Combat->SetBonuses(5.f, 40.f, 15.f, 1.1f);
    TestEqual(TEXT("Applying preparation does not refill stamina"), Combat->GetStamina(), 100.f);
    TestEqual(TEXT("Applying preparation does not heal on its own"), Combat->GetHealth(), 100.f);
    Combat->ResetCombat(112.f);
    TestEqual(TEXT("Entering the fight fills the prepared stamina pool"), Combat->GetStamina(), 140.f);
    TestEqual(TEXT("Reset retains restored health within the prepared cap"), Combat->GetHealth(), 112.f);

    RestAfterTwoGuards(*Combat, *this);
    Combat->SetBonuses(5.f, 40.f, 15.f, 1.1f);
    Combat->SetDamageBonus(0.f);
    TestEqual(TEXT("Reapplying bonuses and changing sword damage preserve spent stamina"), Combat->GetStamina(), 130.f);
    Combat->TickComponent(.25f, LEVELTICK_All, &Combat->PrimaryComponentTick);
    TestTrue(TEXT("Vigor increases stamina regeneration by ten percent"),
        FMath::IsNearlyEqual(Combat->GetStamina(), 137.15f));

    Combat->SetBonuses(0.f, 10.f, 15.f, 1.1f);
    TestEqual(TEXT("Tonic expiry clamps stamina to the remaining maximum"), Combat->GetStamina(), 110.f);
    TestEqual(TEXT("Tonic expiry preserves the health perk"), Combat->GetMaxHealth(), 115.f);
    Combat->SetBonuses(0.f, 10.f, 15.f);
    RestAfterTwoGuards(*Combat, *this);
    Combat->TickComponent(.25f, LEVELTICK_All, &Combat->PrimaryComponentTick);
    TestEqual(TEXT("Default stamina regeneration is unchanged"), Combat->GetStamina(), 106.5f);
    return true;
}

#endif
