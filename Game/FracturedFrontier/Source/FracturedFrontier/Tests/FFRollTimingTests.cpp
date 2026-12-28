#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"

namespace
{
    struct FRollScene
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);

        ~FRollScene()
        {
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        void Box(FVector Center, FVector Extent, float Pitch = 0.f)
        {
            auto* Actor = World->SpawnActor<AActor>();
            auto* Shape = NewObject<UBoxComponent>(Actor);
            Actor->SetRootComponent(Shape);
            Shape->SetBoxExtent(Extent);
            Shape->SetCollisionProfileName(TEXT("BlockAll"));
            Shape->SetWorldLocationAndRotation(Center, FRotator(Pitch, 0, 0));
            Shape->RegisterComponent();
        }

        UFFCombatComponent* Spawn(bool bEnemy = false)
        {
            const double Height = GetDefault<ACharacter>()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
            auto* Pawn = World->SpawnActor<ACharacter>(FVector(bEnemy ? 145. : 0., 0., Height + 10.),
                FRotator(0, bEnemy ? 180 : 0, 0));
            if (!Pawn)
            {
                return nullptr;
            }
            Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
            auto* Combat = NewObject<UFFCombatComponent>(Pawn);
            if (bEnemy)
            {
                Combat->ConfigureEnemy();
            }
            Combat->RegisterComponent();
            return Combat;
        }

        static void Advance(UFFCombatComponent* Combat, float Seconds)
        {
            Combat->TickComponent(Seconds, LEVELTICK_All, &Combat->PrimaryComponentTick);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRollTimingTest, "FracturedFrontier.Combat.Roll.SwordContact",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRollTimingTest::RunTest(const FString& Parameters)
{
    FRollScene Scene;
    if (!TestNotNull(TEXT("World"), Scene.World))
    {
        return false;
    }
    Scene.Box(FVector(0, 0, -10), FVector(500, 500, 10));
    auto* Player = Scene.Spawn();
    auto* Enemy = Scene.Spawn(true);
    if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("Enemy"), Enemy))
    {
        return false;
    }

    // Keep the back roll within reach. Every case must produce real sword contact, including dodges.
    const FVector Start = Player->GetOwner()->GetActorLocation();
    const double Radius = CastChecked<ACharacter>(Player->GetOwner())->GetCapsuleComponent()->GetScaledCapsuleRadius();
    Scene.Box(FVector(-Radius - 6., 0., 100.), FVector(5, 150, 100));
    TArray<EFFCombatResult> Results;
    Player->OnCombatResult.AddLambda([&Results](auto*, auto*, EFFCombatResult Result) { Results.Add(Result); });

    for (bool bHeavy : {false, true})
    {
        // At 145 cm the blade first touches the capsule roughly 35% into the active arc.
        const float Contact = bHeavy ? 1.05f + .35f * .26f : .70f + .35f * .20f;
        for (float Lead : {.34f, .15f, .02f}) // Early, on time, too late.
        {
            for (int32 FPS : {30, 60, 120, 2}) // Include a hitch spanning the entire protected window.
            {
                for (bool bPlayerFirst : {true, false})
                {
                    const FString Case = FString::Printf(TEXT("%s, %.0f ms lead, %d Hz, %s first"),
                        bHeavy ? TEXT("Heavy") : TEXT("Light"), Lead * 1000.f, FPS,
                        bPlayerFirst ? TEXT("player") : TEXT("enemy"));
                    Player->ResetCombat();
                    Enemy->ResetCombat();
                    Player->GetOwner()->SetActorLocation(Start);
                    Results.Reset();
                    TestTrue(Case + TEXT(" swing"), Enemy->TryAttack(bHeavy));
                    Scene.Advance(Enemy, Contact - Lead);
                    TestTrue(Case + TEXT(" roll before impact"), Results.IsEmpty() && Player->TryDodge(FVector::ZeroVector));
                    const float Step = 1.f / FPS;
                    for (float Time = 0.f; Time < .62f; Time += Step)
                    {
                        Scene.World->TimeSeconds += Step;
                        Scene.Advance(bPlayerFirst ? Player : Enemy, Step);
                        Scene.Advance(bPlayerFirst ? Enemy : Player, Step);
                    }
                    const bool bProtected = Lead == .15f;
                    const auto Expected = bProtected ? EFFCombatResult::Dodged : EFFCombatResult::Hit;
                    TestTrue(Case + TEXT(" one contact"), Results.Num() == 1 && Results[0] == Expected);
                    TestEqual(Case + TEXT(" health"), Player->GetHealth(), bProtected ? 100.f : bHeavy ? 69.f : 82.f);
                }
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRollMotionTest, "FracturedFrontier.Combat.Roll.MovementAndRecovery",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRollMotionTest::RunTest(const FString& Parameters)
{
    FRollScene Scene;
    if (!TestNotNull(TEXT("World"), Scene.World))
    {
        return false;
    }
    Scene.Box(FVector(0, 0, -10), FVector(500, 500, 10), 12.f);
    auto* Player = Scene.Spawn();
    if (!TestNotNull(TEXT("Player"), Player))
    {
        return false;
    }
    auto* Pawn = CastChecked<ACharacter>(Player->GetOwner());
    auto* Movement = Pawn->GetCharacterMovement();
    const FVector Start = Pawn->GetActorLocation();
    TestTrue(TEXT("Starts on a ramp"), Movement->CurrentFloor.IsWalkableFloor());
    Pawn->AddMovementInput(FVector::RightVector, 1.f, true);
    Movement->Velocity = FVector(0, 700, 0);
    TestTrue(TEXT("Uphill roll"), Player->TryDodge(FVector(3, 0, 4)));
    TestEqual(TEXT("Locked world direction"), Player->GetDodgeDirection(), FVector::ForwardVector);
    TestTrue(TEXT("Discard pending walk and sprint momentum"),
        Pawn->GetPendingMovementInputVector().IsZero() && Movement->Velocity.IsZero());
    TestFalse(TEXT("Cannot restart roll"), Player->TryDodge(FVector::RightVector));
    TestEqual(TEXT("One stamina payment"), Player->GetStamina(), 72.f);
    Scene.Advance(Player, .039f);
    TestFalse(TEXT("Startup exposed"), Player->IsInvulnerable());
    Scene.Advance(Player, .001f);
    TestTrue(TEXT("Protected at 40 ms"), Player->IsInvulnerable());
    Scene.Advance(Player, .239f);
    TestTrue(TEXT("Protected at 279 ms"), Player->IsInvulnerable());
    Scene.Advance(Player, .001f);
    TestFalse(TEXT("Exposed at 280 ms"), Player->IsInvulnerable());
    Scene.Advance(Player, .121f);
    const FVector Travel = Pawn->GetActorLocation() - Start;
    TestTrue(TEXT("340 cm uphill without drift"), FMath::IsNearlyEqual(Travel.X, 340., .1)
        && FMath::Abs(Travel.Y) < .1 && Travel.Z > 35. && Movement->CurrentFloor.IsWalkableFloor());
    TestTrue(TEXT("Recovery holds commitment"), !Player->IsDodging() && Player->IsRollCommitted());
    Scene.Advance(Player, .198f);
    TestFalse(TEXT("No recovery cancels"), Player->TryAttack() || Player->StartGuard() || Player->TryDodge(FVector::ZeroVector));
    Scene.Advance(Player, .002f);
    TestTrue(TEXT("Control restored after recovery"), Player->IsIdle() && !Player->IsRollCommitted());
    TestTrue(TEXT("Neutral rolls backward"), Player->TryDodge(FVector::ZeroVector)
        && Player->GetDodgeDirection().Equals(-FVector::ForwardVector));
    Scene.Advance(Player, .61f);
    TestTrue(TEXT("Downhill return"), Pawn->GetActorLocation().Equals(Start, .5));
    Scene.Box(FVector(0, 100, 100), FVector(160, 5, 150));
    TestTrue(TEXT("Third roll"), Player->TryDodge(FVector::RightVector));
    Scene.Advance(Player, .61f);
    const double WallTravel = Pawn->GetActorLocation().Y - Start.Y;
    TestTrue(TEXT("Capsule stops at wall"), WallTravel > 40.
        && WallTravel + Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius() <= 95.1);
    TestTrue(TEXT("Obstruction does not extend the roll"), Player->IsIdle());
    TestFalse(TEXT("Insufficient stamina"), Player->TryDodge(FVector::ForwardVector));
    Player->ResetCombat();
    Movement->SetMovementMode(MOVE_Falling);
    TestFalse(TEXT("No airborne roll"), Player->TryDodge(FVector::ForwardVector));
    TestEqual(TEXT("Rejected roll is free"), Player->GetStamina(), 100.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRollTravelTest, "FracturedFrontier.Combat.Roll.TravelAcrossFrameRates",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRollTravelTest::RunTest(const FString& Parameters)
{
    FRollScene Scene;
    if (!TestNotNull(TEXT("World"), Scene.World))
    {
        return false;
    }
    Scene.Box(FVector(0, 0, -10), FVector(500, 500, 10));
    auto* Player = Scene.Spawn();
    if (!TestNotNull(TEXT("Player"), Player))
    {
        return false;
    }

    auto* Pawn = CastChecked<ACharacter>(Player->GetOwner());
    auto* Movement = Pawn->GetCharacterMovement();
    const FVector Start = Pawn->GetActorLocation();
    const double Distances[] = {98.125, 185., 264.375, 340.};
    for (const double EntrySpeed : {0., 500., 750.})
    {
        for (const int32 FPS : {10, 30, 60, 120})
        {
            Player->ResetCombat();
            Pawn->SetActorLocation(Start);
            Movement->Velocity = FVector(EntrySpeed, 0., 0.);
            const FString Case = FString::Printf(TEXT("%.0f cm/s entry at %d Hz"), EntrySpeed, FPS);
            TestTrue(Case + TEXT(" starts the roll"), Player->TryDodge(FVector::ForwardVector));
            TestTrue(Case + TEXT(" clears entry velocity"), Movement->Velocity.IsZero());
            for (int32 Sample = 0; Sample < UE_ARRAY_COUNT(Distances); ++Sample)
            {
                for (int32 Frame = 0; Frame < FPS / 10; ++Frame)
                {
                    Scene.Advance(Player, 1.f / FPS);
                }
                const FString Label = FString::Printf(TEXT("%s at %d ms"), *Case, 100 * (Sample + 1));
                const FVector Travel = Pawn->GetActorLocation() - Start;
                TestTrue(Label + TEXT(" travels the expected horizontal distance"),
                    FMath::IsNearlyEqual(Travel.X, Distances[Sample], .1) && FMath::Abs(Travel.Y) < .1);
            }
            TestTrue(Case + TEXT(" hands off to recovery at 400 ms"), !Player->IsDodging() && Player->IsRollCommitted());
            TestEqual(Case + TEXT(" hands off at 750 cm/s"), Player->GetRollExitSpeed(), 750.f);
            TestTrue(Case + TEXT(" has a full 200 ms of recovery"),
                FMath::IsNearlyEqual(Player->GetRecoveryRemaining(), .20f, .0001f));
            Scene.Advance(Player, .20f);
            TestTrue(Case + TEXT(" restores control without extra travel"), Player->IsIdle()
                && FMath::IsNearlyEqual(Pawn->GetActorLocation().X - Start.X, 340., .1));
        }
    }
    return true;
}

#endif
