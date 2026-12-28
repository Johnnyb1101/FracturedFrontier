#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

namespace
{
    // Use real pawn capsules and scene queries, with a deterministic clock and no AI or animation.
    struct FFFDuel
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UFFCombatComponent* Player = nullptr;
        UFFCombatComponent* Enemy = nullptr;
        TArray<EFFCombatResult> Results;
        int32 Deaths = 0;

        UFFCombatComponent* Spawn(const FVector& Location, bool bEnemy)
        {
            ACharacter* Pawn = World->SpawnActor<ACharacter>(Location, FRotator(0, bEnemy ? 180 : 0, 0));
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

        bool Initialize(FAutomationTestBase& Test)
        {
            if (!Test.TestNotNull(TEXT("Isolated world"), World))
            {
                return false;
            }
            Player = Spawn(FVector::ZeroVector, false);
            Enemy = Spawn(FVector(145, 0, 0), true);
            if (!Test.TestNotNull(TEXT("Player"), Player) || !Test.TestNotNull(TEXT("Enemy"), Enemy))
            {
                return false;
            }
            Player->OnCombatResult.AddLambda([this](auto* Attacker, auto* Defender, EFFCombatResult Result)
            {
                Results.Add(Result);
            });
            Enemy->OnDeath.AddLambda([this](UFFCombatComponent* Killer) { Deaths += Killer == Player; });
            return true;
        }

        ~FFFDuel()
        {
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        void Reset()
        {
            Player->ResetCombat();
            Enemy->ResetCombat();
            Results.Reset();
        }

        static void Advance(UFFCombatComponent* Combat, float Seconds)
        {
            Combat->TickComponent(Seconds, LEVELTICK_All, &Combat->PrimaryComponentTick);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFCombatLifecycleTest, "FracturedFrontier.Combat.ActionLifecycle",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFCombatLifecycleTest::RunTest(const FString& Parameters)
{
    FFFDuel Duel;
    if (!Duel.Initialize(*this))
    {
        return false;
    }
    auto* Player = Duel.Player;
    auto* Enemy = Duel.Enemy;
    TestTrue(TEXT("Attack starts"), Player->TryAttack());
    TestFalse(TEXT("Repeated press cannot restart windup"), Player->TryAttack(true));
    TestFalse(TEXT("Dodge cannot cancel a paid attack"), Player->TryDodge(FVector::RightVector));
    TestEqual(TEXT("One cost"), Player->GetStamina(), 100.f - Player->GetAttackCost(false));
    Duel.Advance(Player, .17f);
    TestEqual(TEXT("Windup has no damage"), Enemy->GetHealth(), 100.f);
    Player->GetOwner()->SetActorRotation(FRotator(0, 180, 0));
    for (const float Step : {.05f, .02f, .015f, .023f, .05f})
    {
        Duel.Advance(Player, Step);
    }
    TestEqual(TEXT("Locked facing and one hit across variable frames"), Enemy->GetHealth(), 76.f);
    TestEqual(TEXT("One feedback event"), Duel.Results.Num(), 1);
    TestFalse(TEXT("Cannot guard during recovery"), Player->StartGuard());
    Duel.Advance(Player, .32f);
    TestTrue(TEXT("Recovery completes"), Player->IsIdle());
    Player->GetOwner()->SetActorRotation(FRotator::ZeroRotator);
    Duel.Reset();
    Player->TryAttack();
    Duel.Advance(Player, .67f);
    TestEqual(TEXT("Single frame spanning attack still hits once"), Enemy->GetHealth(), 76.f);

    Duel.Reset();
    Enemy->TryAttack(true);
    Duel.Advance(Enemy, .65f);
    TestTrue(TEXT("Enemy heavy has a readable tell"), Enemy->GetPhase() == EFFCombatPhase::Windup);
    Player->TryAttack();
    Duel.Advance(Player, .40f);
    TestTrue(TEXT("Hit interrupts enemy windup"), Enemy->GetPhase() == EFFCombatPhase::Stagger);
    Duel.Advance(Enemy, 1.f);
    TestEqual(TEXT("Interrupted swing cannot hit late"), Player->GetHealth(), 100.f);
    Duel.Reset();
    for (int32 Attempt = 0; Attempt < 2; ++Attempt)
    {
        TestTrue(TEXT("Heavy available"), Player->TryAttack(true));
        Duel.Advance(Player, .48f);
        Player->Interrupt(.10f);
        Duel.Advance(Player, .11f);
    }
    TestEqual(TEXT("Active interruption clears pending hit"), Enemy->GetHealth(), 100.f);
    TestFalse(TEXT("Insufficient stamina"), Player->TryAttack(true));
    Duel.Advance(Player, 5.f);
    TestEqual(TEXT("Stamina returns up to cap"), Player->GetStamina(), 100.f);

    Player->SetBonuses(2.f, 10.f, 5.f);
    Player->TryAttack();
    Player->ResetCombat(55.f);
    Duel.Advance(Player, 1.f);
    TestEqual(TEXT("Load clears transient attack"), Enemy->GetHealth(), 100.f);
    TestEqual(TEXT("Restored health"), Player->GetHealth(), 55.f);
    TestEqual(TEXT("Bonus stamina after reset"), Player->GetStamina(), 110.f);
    Duel.Advance(Player, 30.f);
    TestEqual(TEXT("Rest heals to modified maximum"), Player->GetHealth(), 105.f);
    Enemy->ResetCombat(26.f);
    Player->TryAttack();
    Duel.Advance(Player, .7f);
    TestFalse(TEXT("Damage bonus makes this strike lethal"), Enemy->IsAlive());
    TestFalse(TEXT("Dead actor cannot guard"), Enemy->StartGuard());
    Player->TryAttack();
    Duel.Advance(Player, .7f);
    Duel.Advance(Enemy, 30.f);
    TestEqual(TEXT("No regeneration after death"), Enemy->GetHealth(), 0.f);
    TestEqual(TEXT("One death notification naming the killer"), Duel.Deaths, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFCombatDefenseTest, "FracturedFrontier.Combat.Defense",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFCombatDefenseTest::RunTest(const FString& Parameters)
{
    FFFDuel Duel;
    if (!Duel.Initialize(*this))
    {
        return false;
    }
    auto* Player = Duel.Player;
    auto* Enemy = Duel.Enemy;
    Enemy->TryAttack();
    Duel.Advance(Enemy, .69f);
    TestTrue(TEXT("Guard available just before impact"), Player->StartGuard());
    Duel.Advance(Player, .12f);
    Duel.Advance(Enemy, .12f);
    TestTrue(TEXT("Parry interrupts attacker"), Enemy->GetPhase() == EFFCombatPhase::Stagger);
    TestTrue(TEXT("One parry"), Duel.Results.Num() == 1 && Duel.Results[0] == EFFCombatResult::Parried);
    Player->StopGuard();
    Player->StartGuard();
    TestFalse(TEXT("Guard tapping cannot refresh parry"), Player->IsParrying());
    Duel.Advance(Player, 1.f);
    TestFalse(TEXT("Held guard never refreshes parry"), Player->IsParrying());
    for (int32 Swing = 0; Swing < 3; ++Swing)
    {
        Enemy->ResetCombat();
        Enemy->TryAttack(true);
        Duel.Advance(Enemy, 1.4f);
    }
    TestTrue(TEXT("Two blocks then break"), Duel.Results.Num() == 4
        && Duel.Results[1] == EFFCombatResult::Blocked && Duel.Results[2] == EFFCombatResult::Blocked
        && Duel.Results[3] == EFFCombatResult::GuardBroken);
    TestEqual(TEXT("Guard spent stamina"), Player->GetStamina(), 0.f);
    TestEqual(TEXT("Guard protected health"), Player->GetHealth(), 100.f);
    TestTrue(TEXT("Broken guard leaves player exposed"), Player->GetPhase() == EFFCombatPhase::Stagger);
    Duel.Reset();
    Player->GetOwner()->SetActorRotation(FRotator(0, 180, 0));
    Player->StartGuard();
    Enemy->TryAttack();
    Duel.Advance(Enemy, 1.f);
    TestEqual(TEXT("No protection from behind"), Player->GetHealth(), 82.f);

    Duel.Reset();
    Enemy->TryAttack();
    Duel.Advance(Enemy, .72f);
    TestTrue(TEXT("Dodge available"), Player->TryDodge(FVector::RightVector));
    TestFalse(TEXT("Startup exposed"), Player->IsInvulnerable());
    Duel.Advance(Player, .1f);
    // Continue the swing far enough across the 100 cm lateral push-off to reach the capsule.
    Duel.Advance(Enemy, .14f);
    TestTrue(TEXT("Dodge avoids actual contact"), Duel.Results.Num() == 1 && Duel.Results[0] == EFFCombatResult::Dodged);
    TestEqual(TEXT("Dodge costs stamina"), Player->GetStamina(), 72.f);
    Duel.Advance(Player, .21f);
    TestFalse(TEXT("Dodge ends invulnerability before movement stops"), Player->IsInvulnerable());
    Duel.Advance(Player, .11f);
    TestTrue(TEXT("Directional roll travels 340 cm"), Player->GetOwner()->GetActorLocation().Equals(FVector(0, 340, 0), .1));
    TestFalse(TEXT("No chaining through recovery"), Player->TryDodge(FVector::RightVector));
    Duel.Advance(Player, .2f);
    TestTrue(TEXT("Dodge recovery ends"), Player->IsIdle());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFCombatSweepTest, "FracturedFrontier.Combat.ReachAndObstruction",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFCombatSweepTest::RunTest(const FString& Parameters)
{
    FFFDuel Duel;
    if (!Duel.Initialize(*this))
    {
        return false;
    }
    AActor* Target = Duel.Enemy->GetOwner();
    auto Swing = [&Duel]()
    {
        Duel.Reset();
        Duel.Player->TryAttack();
        Duel.Advance(Duel.Player, .7f);
        return Duel.Enemy->GetHealth() < 100.f;
    };
    Target->SetActorLocation(FVector(240, 0, 0));
    TestFalse(TEXT("Beyond blade reach"), Swing());
    Target->SetActorLocation(FVector(-140, 0, 0));
    TestFalse(TEXT("Rear target excluded"), Swing());
    Target->SetActorLocation(FVector(115, 100, 0));
    TestTrue(TEXT("Off-axis target inside arc"), Swing());
    Target->SetActorLocation(FVector(145, 0, 0));
    auto* Capsule = CastChecked<ACharacter>(Target)->GetCapsuleComponent();
    Capsule->SetCollisionObjectType(ECC_WorldDynamic);
    TestFalse(TEXT("Non-pawn collision layer excluded"), Swing());
    Capsule->SetCollisionObjectType(ECC_Pawn);
    TestTrue(TEXT("Restored pawn collision"), Swing());
    auto* Ally = Duel.Spawn(FVector(90, -100, 0), false);
    if (!TestNotNull(TEXT("Friendly target"), Ally))
    {
        return false;
    }
    Swing();
    TestEqual(TEXT("No friendly fire"), Ally->GetHealth(), 100.f);
    AActor* Wall = Duel.World->SpawnActor<AActor>();
    auto* Box = NewObject<UBoxComponent>(Wall);
    Wall->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(5, 90, 100));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetWorldLocation(FVector(75, 0, 0));
    Box->RegisterComponent();
    TestFalse(TEXT("Wall blocks the sword"), Swing());
    Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
    TestFalse(TEXT("Physical barrier still blocks even if invisible to aiming"), Swing());
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TestTrue(TEXT("Removing barrier restores hit"), Swing());
    return true;
}

#endif
