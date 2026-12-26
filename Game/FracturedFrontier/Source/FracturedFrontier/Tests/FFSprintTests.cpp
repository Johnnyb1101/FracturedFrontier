#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSprintTest, "FracturedFrontier.Combat.SprintAndGuardRoll",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSprintTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Isolated world"), World)) { return false; }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Player = World->SpawnActor<ACharacter>();
    if (!TestNotNull(TEXT("Player"), Player)) { return false; }
    auto* Combat = NewObject<UFFCombatComponent>(Player);
    Combat->RegisterComponent();
    auto Tick = [Combat](float Time)
    {
        Combat->TickComponent(Time, LEVELTICK_All, &Combat->PrimaryComponentTick);
    };

    for (int32 Rate : {30, 60, 120, 1000})
    {
        Combat->ResetCombat();
        const float Delta = 1.f / Rate;
        for (int32 Frame = 0; Frame < 10 * Rate; ++Frame)
        {
            Combat->DrainSprintStamina(Delta);
            Tick(Delta);
        }
        TestEqual(FString::Printf(TEXT("Ten seconds cost 50 stamina at %d FPS"), Rate), Combat->GetStamina(), 50.f);
        Tick(.5f);
        TestEqual(TEXT("Recovery delay applies after sprinting"), Combat->GetStamina(), 50.f);
        Tick(.5f);
        TestTrue(TEXT("Normal regeneration resumes"), Combat->GetStamina() > 50.f);
    }

    Combat->SetBonuses(0.f, 10.f, 0.f, 1.1f);
    Combat->ResetCombat();
    Combat->DrainSprintStamina(10.f);
    TestEqual(TEXT("Vigor increases the pool without changing sprint cost"), Combat->GetStamina(), 60.f);
    Tick(.9f);
    TestEqual(TEXT("Vigor still improves regeneration"), Combat->GetStamina(), 67.15f);
    Combat->SetBonuses(0.f, 0.f);
    Combat->ResetCombat();
    TestTrue(TEXT("One second remains after 19 seconds"), Combat->DrainSprintStamina(19.f));
    TestEqual(TEXT("Five stamina left"), Combat->GetStamina(), 5.f);
    TestFalse(TEXT("20 seconds exhaust the normal pool"), Combat->DrainSprintStamina(1.f));
    TestEqual(TEXT("No overspend"), Combat->GetStamina(), 0.f);

    // Use whole seconds so rounding cannot move either case across the 28-point threshold.
    Combat->SetBonuses(0.f, 2.f);
    Combat->ResetCombat();
    Combat->DrainSprintStamina(15.f);
    TestTrue(TEXT("Guard with 27 stamina"), Combat->StartGuard());
    Tick(.21f);
    TestTrue(TEXT("Original parry is still open at 210 ms"), Combat->IsParrying());
    TestFalse(TEXT("Unaffordable roll fails"), Combat->TryDodge(FVector::ForwardVector));
    TestTrue(TEXT("Guard and original parry remain active"), Combat->IsGuarding() && Combat->IsParrying());
    TestEqual(TEXT("Only the guard was charged"), Combat->GetStamina(), 22.f);
    Tick(.031f);
    TestTrue(TEXT("At 241 ms guard remains and the failed roll did not refresh parry"),
        Combat->IsGuarding() && !Combat->IsParrying());

    Combat->SetBonuses(0.f, 3.f);
    Combat->ResetCombat();
    Combat->DrainSprintStamina(15.f);
    TestTrue(TEXT("Exactly 28 covers guard and roll"), Combat->StartGuard() && Combat->TryDodge(FVector::ForwardVector));
    TestEqual(TEXT("Guard credit counted once"), Combat->GetStamina(), 0.f);
    TestFalse(TEXT("No overlapping guard or roll protection at startup"), Combat->IsGuarding() || Combat->IsInvulnerable());
    TestFalse(TEXT("Roll locks movement during travel"), Combat->AllowsMovement());
    Tick(.4f);
    TestTrue(TEXT("Recovery permits movement but keeps combat locked"),
        Combat->AllowsMovement() && Combat->IsRollCommitted() && !Combat->IsInvulnerable());
    TestTrue(TEXT("Roll has an exit speed for held movement"), Combat->GetRollExitSpeed() > 0.f);
    Tick(.02f);
    TestEqual(TEXT("Exit speed is only handed off once"), Combat->GetRollExitSpeed(), 0.f);
    Tick(.19f);
    TestTrue(TEXT("Full recovery completes"), Combat->IsIdle());
    return true;
}

#endif
