#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Player/FFPlayerState.h"
#include "Region/FFMineEncounter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFCombatFollowUpTest, "FracturedFrontier.Combat.FollowUp",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFCombatFollowUpTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Isolated world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };

    auto* Floor = World->SpawnActor<AActor>();
    auto* Box = NewObject<UBoxComponent>(Floor);
    Floor->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(2500., 3000., 10.));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetWorldLocation(FVector(4500., 2000., -10.));
    Box->RegisterComponent();

    UClass* HeroClass = LoadClass<AFracturedFrontierCharacter>(nullptr,
        TEXT("/Game/FracturedFrontier/Player/BP_FFCharacter.BP_FFCharacter_C"));
    if (!TestNotNull(TEXT("Regional character class"), HeroClass)) { return false; }
    const FVector Start(5220., 0., 96.);
    auto* Hero = World->SpawnActor<AFracturedFrontierCharacter>(HeroClass, Start, FRotator::ZeroRotator);
    auto* PC = World->SpawnActor<APlayerController>();
    auto* State = World->SpawnActor<AFFPlayerState>();
    if (!TestNotNull(TEXT("Player"), Hero) || !TestNotNull(TEXT("Controller"), PC)
        || !TestNotNull(TEXT("State"), State)) { return false; }
    PC->SetPlayerState(State);
    PC->Possess(Hero);
    if (!TestTrue(TEXT("Human player controls the pawn"), Hero->IsPlayerControlled())) { return false; }
    auto* Movement = Hero->GetCharacterMovement();
    Movement->SetMovementMode(MOVE_Walking);
    auto* Fight = NewObject<UFFMineEncounter>(World->SpawnActor<AActor>());
    Fight->RegisterComponent();
    Fight->Initialize(*Hero, *State);
    if (!TestTrue(TEXT("Begin gallery encounter"), Fight->Start())) { return false; }
    auto* Player = Fight->PlayerCombat.Get();
    auto Advance = [Player](float Time)
    {
        Player->TickComponent(Time, LEVELTICK_All, &Player->PrimaryComponentTick);
    };

    // Run the same native clocks as the game, with a partial last step to sample the exact cutoff.
    struct FOpening { const TCHAR* Name; float Duration; bool bHeavy; bool bRoll; };
    const FOpening Openings[] = {
        {TEXT("Light"), .64f, false, false}, {TEXT("Heavy"), 1.14f, true, false}, {TEXT("Roll"), .60f, false, true}
    };
    for (const auto& Opening : Openings)
    {
        for (int32 Rate : {30, 60, 120, 0})
        {
            int32 Frame = 0;
            auto NextStep = [&Frame, Rate]()
            {
                const float Variable[] = {.013f, .029f, .008f, .021f};
                return Rate ? 1.f / Rate : Variable[Frame++ % 4];
            };
            for (int32 Milliseconds : {101, 100, 99})
            {
                const FString Timing = Rate ? FString::Printf(TEXT("%d fps"), Rate) : TEXT("variable frames");
                const FString Case = FString::Printf(TEXT("%s %s (%d ms left)"), Opening.Name, *Timing, Milliseconds);
                Hero->SetActorLocation(Start);
                Movement->SetMovementMode(MOVE_Walking);
                Player->ResetCombat();
                if (!TestTrue(Case + TEXT(" opening"), Opening.bRoll ? Fight->Dodge() : Player->TryAttack(Opening.bHeavy)))
                {
                    return false;
                }
                double Time = double(Opening.Duration) - Milliseconds * .001;
                while (Time > 0.)
                {
                    const double Step = FMath::Min(Time, double(NextStep()));
                    Advance(float(Step));
                    Time -= Step;
                }
                TestTrue(Case + TEXT(" sample"), FMath::IsNearlyEqual(Player->GetRecoveryRemaining(), Milliseconds * .001f, .000001f));
                const float Stamina = Player->GetStamina();
                Fight->Strike(true);
                for (int32 Index = 0; Index < 20 && !Player->IsIdle(); ++Index)
                {
                    const float Step = NextStep();
                    Fight->UpdateFollowUp(Step);
                    TestTrue(Case + TEXT(" full recovery"), Player->GetPhase() == EFFCombatPhase::Recovery);
                    TestEqual(Case + TEXT(" no early spend"), Player->GetStamina(), Stamina);
                    Advance(Step);
                }
                if (!TestTrue(Case + TEXT(" reached idle"), Player->IsIdle())) { return false; }
                const float Available = Player->GetStamina();
                Fight->UpdateFollowUp(NextStep());
                const bool bExpected = Milliseconds <= 100;
                TestEqual(Case + TEXT(" first legal update"), Player->IsHeavyAttack(), bExpected);
                TestEqual(Case + TEXT(" one charge"), Player->GetStamina(), Available - (bExpected ? 38.f : 0.f));
                Advance(1.15f);
                Fight->UpdateFollowUp(NextStep());
                TestTrue(Case + TEXT(" no repeat"), Player->IsIdle());
            }
        }
    }

    auto QueueHeavy = [Fight, Player, Advance]()
    {
        Player->ResetCombat();
        Fight->Strike(false);
        Advance(.58f);
        Fight->Strike(true);
        return Fight->FollowUp == UFFMineEncounter::EFollowUp::Heavy;
    };
    if (!TestTrue(TEXT("Heavy pending"), QueueHeavy())) { return false; }
    Fight->UpdateFollowUp(.5f);
    Advance(.5f);
    Fight->Update(.016f);
    TestTrue(TEXT("500 ms hitch during recovery discards stale input"), Player->IsIdle());

    TestTrue(TEXT("Queue before a stalled first idle update"), QueueHeavy());
    Advance(.061f);
    Fight->Update(.5f);
    TestTrue(TEXT("No stale input after an idle hitch"), Player->IsIdle());

    TestTrue(TEXT("Queue before short stagger"), QueueHeavy());
    Player->Interrupt(.01f);
    Advance(.016f);
    Fight->Update(.016f);
    TestTrue(TEXT("Even an entire stagger between input samples cancels"), Player->IsIdle());

    TestTrue(TEXT("Queue before losing control"), QueueHeavy());
    Advance(.061f);
    PC->SetIgnoreMoveInput(true);
    Fight->Update(.016f);
    PC->SetIgnoreMoveInput(false);
    Fight->Update(.016f);
    TestTrue(TEXT("Returning control does not launch a swing"), Player->IsIdle());

    TestTrue(TEXT("Queue before leaving ground"), QueueHeavy());
    Advance(.061f);
    Movement->SetMovementMode(MOVE_Falling);
    Fight->Update(.016f);
    Movement->SetMovementMode(MOVE_Walking);
    Fight->Update(.016f);
    TestTrue(TEXT("Landing does not launch a swing"), Player->IsIdle());

    TestTrue(TEXT("Queue before fresh input"), QueueHeavy());
    Advance(.061f);
    Fight->Strike(false);
    Fight->Update(.016f);
    TestTrue(TEXT("Fresh light supersedes heavy"), Player->IsAttacking() && !Player->IsHeavyAttack());
    Advance(.65f);
    Fight->Update(.016f);
    TestTrue(TEXT("Replaced heavy does not return"), Player->IsIdle());

    Player->ResetCombat();
    Fight->Strike(true);
    Advance(1.141f);
    Fight->Strike(true);
    Advance(1.08f);
    Fight->Strike(true);
    Advance(.061f);
    TestTrue(TEXT("Cannot afford a third heavy"), Player->GetStamina() < Player->GetAttackCost(true));
    Fight->Update(.016f);
    Advance(1.f);
    Fight->Update(.016f);
    TestTrue(TEXT("No retry after regeneration"), Player->IsIdle() && Player->GetStamina() > Player->GetAttackCost(true));

    TestTrue(TEXT("Queue before reset"), QueueHeavy());
    Fight->Reset();
    TestTrue(TEXT("Reset forgets pending attacks"), Fight->FollowUp == UFFMineEncounter::EFollowUp::None);

    const FVector Lane(FFBellCourt::CenterX + 50., FFBellCourt::CenterY - 500., 96.);
    Hero->SetActorLocation(Lane);
    if (!TestTrue(TEXT("Enter court"), Fight->StartBoss())) { return false; }
    auto* Boss = Fight->EnemyCombat.Get();
    Boss->ResetCombat(100.f);
    Hero->SetActorLocation(Fight->EnemyLocation() - FVector(0., 140., 0.));
    Fight->Strike(false);
    Advance(.6f);
    if (!TestTrue(TEXT("First hit fractures bell"), Fight->AwaitingTransition())) { return false; }
    Fight->Strike(true);
    Fight->Update(.016f);
    Fight->ResumeBoss();
    Hero->SetActorLocation(Lane);
    Fight->Update(.016f);
    TestTrue(TEXT("No swing through phase change"), Player->IsIdle() && Fight->IsSecondPhase());

    TestTrue(TEXT("Queue before shock"), QueueHeavy());
    Advance(.061f);
    // The update after resuming used 16 ms. Leave another 5 ms until the marked lane hits.
    Fight->Shock.Advance(FFBellCourt::FShock::Warning - .021f, Lane);
    Fight->Update(.016f);
    TestTrue(TEXT("Floor interrupts before a pending swing can spend"),
        Player->GetHealth() == 82.f && Player->GetStamina() == 78.f && !Player->IsAttacking());
    Advance(.36f);
    Fight->Update(.016f);
    TestTrue(TEXT("No swing after shock"), Player->IsIdle());

    Player->ResetCombat(1.f);
    Fight->Strike(false);
    Advance(.58f);
    Fight->Strike(true);
    Boss->ShockFloor(*Player, 0.f);
    TestTrue(TEXT("Death ends the encounter"), Fight->Update(.016f) == EFFMineOutcome::Death);
    TestTrue(TEXT("Death drops the swing"), Fight->FollowUp == UFFMineEncounter::EFollowUp::None);

    Fight->Reset();
    Hero->SetActorLocation(Start);
    if (!TestTrue(TEXT("Return to gallery"), Fight->Start())) { return false; }
    TestTrue(TEXT("Queue before simultaneous inputs"), QueueHeavy());
    Fight->Guard(true);
    Fight->Strike(false);
    Advance(.061f);
    Fight->Update(.016f);
    TestTrue(TEXT("Defense clears both earlier and later taps that frame without deferring guard"), Player->IsIdle());

    // All calls in this synchronous test share a frame. C must only suppress queued attacks.
    Player->ResetCombat();
    Fight->Strike(true);
    Advance(1.141f);
    Fight->Strike(true);
    Advance(1.141f);
    TestTrue(TEXT("Enough stamina for a light but not a roll"), Player->GetStamina() >= 22.f && Player->GetStamina() < 28.f);
    Fight->CancelFollowUpForDefense();
    Fight->Strike(false);
    TestTrue(TEXT("A fresh idle light still starts after C"), Player->IsAttacking() && !Fight->Dodge());
    Fight->Reset();
    return true;
}

#endif
