#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

namespace
{
    struct FGuardRecoveryScene
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);

        ~FGuardRecoveryScene()
        {
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        UFFCombatComponent* Spawn(FVector Location, bool bEnemy)
        {
            auto* Pawn = World->SpawnActor<ACharacter>(Location, FRotator(0, bEnemy ? 180 : 0, 0));
            if (!Pawn)
            {
                return nullptr;
            }
            auto* Combat = NewObject<UFFCombatComponent>(Pawn);
            if (bEnemy)
            {
                Combat->ConfigureEnemy();
            }
            Combat->RegisterComponent();
            return Combat;
        }

        void Advance(UFFCombatComponent& Combat, float Seconds)
        {
            World->TimeSeconds += Seconds;
            Combat.TickComponent(Seconds, LEVELTICK_All, &Combat.PrimaryComponentTick);
        }

        void AdvanceBoth(UFFCombatComponent& First, UFFCombatComponent& Second, float Seconds)
        {
            Advance(First, Seconds);
            Second.TickComponent(Seconds, LEVELTICK_All, &Second.PrimaryComponentTick);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFGuardRecoveryTest, "FracturedFrontier.Combat.GuardRecovery",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFGuardRecoveryTest::RunTest(const FString& Parameters)
{
    FGuardRecoveryScene Scene;
    if (!TestNotNull(TEXT("Isolated world"), Scene.World))
    {
        return false;
    }
    auto* Player = Scene.Spawn(FVector::ZeroVector, false);
    // The first active sword pose touches the player exactly as the 700 ms windup ends.
    auto* Enemy = Scene.Spawn(FVector::ForwardVector.RotateAngleAxis(60., FVector::UpVector) * 110., true);
    if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("Enemy"), Enemy))
    {
        return false;
    }

    Player->ResetCombat(60.f);
    TestTrue(TEXT("Sprint leaves room to measure recovery"), Player->DrainSprintStamina(4.f));
    TestTrue(TEXT("Guard starts"), Player->StartGuard());
    TestTrue(TEXT("Fresh guard can parry"), Player->IsParrying());
    TestEqual(TEXT("Raising guard costs five stamina"), Player->GetStamina(), 75.f);

    Scene.Advance(*Player, .60f);
    TestEqual(TEXT("Guard cannot recover before the delay"), Player->GetStamina(), 75.f);
    Scene.Advance(*Player, .30f);
    TestEqual(TEXT("Only the quarter second after the delay recovers stamina"), Player->GetStamina(), 78.25f);
    Scene.Advance(*Player, 1.f);
    TestEqual(TEXT("Held guard recovers thirteen stamina per second"), Player->GetStamina(), 91.25f);
    Scene.Advance(*Player, 7.f);
    TestEqual(TEXT("Held guard respects the stamina cap"), Player->GetStamina(), 100.f);
    TestEqual(TEXT("Held guard does not recover health after the health delay"), Player->GetHealth(), 60.f);
    TestFalse(TEXT("Held guard does not refresh parry after the cooldown"), Player->IsParrying());

    TArray<EFFCombatResult> Results;
    Player->OnCombatResult.AddLambda([&Results](auto*, auto*, EFFCombatResult Result) { Results.Add(Result); });
    TestTrue(TEXT("Enemy light attack starts"), Enemy->TryAttack());
    Scene.AdvanceBoth(*Player, *Enemy, .75f);
    TestTrue(TEXT("The held guard blocks the incoming sword"), Results.Num() == 1 && Results[0] == EFFCombatResult::Blocked);
    TestTrue(TEXT("The block leaves guard up"), Player->IsGuarding());
    TestEqual(TEXT("A light block spends twenty-two stamina"), Player->GetStamina(), 78.f);
    TestEqual(TEXT("The block protects health"), Player->GetHealth(), 60.f);
    Scene.Advance(*Player, .55f); // Another 50 ms already passed since contact.
    TestEqual(TEXT("The block restarts the recovery delay"), Player->GetStamina(), 78.f);
    Scene.Advance(*Player, .30f);
    TestEqual(TEXT("Held guard resumes recovery after the block delay"), Player->GetStamina(), 81.25f);
    Player->StopGuard();
    Scene.Advance(*Player, .25f);
    TestEqual(TEXT("Idle recovers stamina at twice the held guard rate"), Player->GetStamina(), 87.75f);

    // Impact is 100 ms into a 500 ms frame. Only 1.3 stamina is available by then.
    for (bool bPlayerFirst : {true, false})
    {
        for (bool bEnough : {false, true})
        {
            Results.Reset();
            Player->ResetCombat();
            Enemy->ResetCombat();
            TestTrue(TEXT("Prime the sword"), Enemy->TryAttack());
            Scene.Advance(*Enemy, .60f);
            TestTrue(TEXT("Leave 20 or 21 stamina after raising guard"),
                Player->DrainSprintStamina(bEnough ? 14.8f : 15.f) && Player->StartGuard());
            Scene.Advance(*Player, .65f);
            Scene.AdvanceBoth(*(bPlayerFirst ? Player : Enemy), *(bPlayerFirst ? Enemy : Player), .5f);
            const auto Expected = bEnough ? EFFCombatResult::Blocked : EFFCombatResult::GuardBroken;
            TestTrue(TEXT("Only stamina earned before the hit can prevent guard break"),
                Results.Num() == 1 && Results[0] == Expected);
            TestEqual(TEXT("No stamina earned during the delay after impact"), Player->GetStamina(), bEnough ? .3f : 0.f, .001f);
            if (bEnough)
            {
                Scene.Advance(*Player, .5f);
                TestEqual(TEXT("The delay runs from contact in either tick order"), Player->GetStamina(), 3.55f, .001f);
            }
        }
    }
    Player->OnCombatResult.Clear();

    Player->SetBonuses(0.f, 10.f, 0.f, 1.1f);
    Player->ResetCombat();
    TestTrue(TEXT("Sprint with Hearth's Vigor"), Player->DrainSprintStamina(4.f));
    TestTrue(TEXT("Guard with Hearth's Vigor"), Player->StartGuard());
    Scene.Advance(*Player, 1.65f);
    TestEqual(TEXT("Hearth's Vigor multiplies held guard recovery"), Player->GetStamina(), 99.3f);
    Scene.Advance(*Player, 2.f);
    TestEqual(TEXT("Held guard respects the increased stamina cap"), Player->GetStamina(), 110.f);
    return true;
}

#endif
