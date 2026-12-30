#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRollPlayTest, "FracturedFrontier.Region.PlayableRoll",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFRollPlayTest::RunTest(const FString& Parameters)
{
    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/Region/L_FFRegion"), true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        FVector Start = FVector::ZeroVector;
        FVector MeshRest = FVector::ZeroVector;
        FRotator View = FRotator::ZeroRotator;
        FVector RecoveryStart = FVector::ZeroVector;
        float StaminaBefore = 0.f;
        float WalkSpeed = 0.f;
        double EntryFrameSeconds = 0.;
        double SprintStart = 0.;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();
    using FCheck = TFunction<bool(AFFRegionSession&, UFFCombatComponent&)>;
    auto Wait = [this, Run](const FString& Description, FCheck Check, double Limit = 5.)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, Description, Check, Limit, Start = -1.]() mutable
        {
            if (Run->bFailed)
            {
                return true;
            }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Session = World ? Cast<AFFRegionSession>(
                UGameplayStatics::GetActorOfClass(World, AFFRegionSession::StaticClass())) : nullptr;
            if (Session && Session->bReady && Session->PC.IsValid() && Session->Player.IsValid() && Session->Mine)
            {
                auto* Combat = Session->Player->FindComponentByClass<UFFCombatComponent>();
                if (Combat && Check(*Session, *Combat))
                {
                    return true;
                }
            }
            if (Start < 0.)
            {
                Start = FPlatformTime::Seconds();
            }
            if (FPlatformTime::Seconds() - Start > Limit)
            {
                Run->bFailed = true;
                AddError(FString::Printf(TEXT("Valley roll timed out waiting for %s. Feedback: %s"),
                    *Description, Session ? *Session->Feedback : TEXT("session unavailable")));
            }
            return Run->bFailed;
        }));
    };
    auto SendKey = [](AFFRegionSession& Session, FKey Key, EInputEvent Event)
    {
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Pressed ? 1.f : 0.f));
    };
    auto Key = [this, Wait, SendKey](FKey Button, EInputEvent Event)
    {
        Wait(Button.ToString(), [Button, Event, SendKey](AFFRegionSession& Session, auto&)
        {
            SendKey(Session, Button, Event);
            return true;
        });
        AddCommand(new FWaitLatentCommand(.04f));
    };
    auto Tap = [Key](FKey Button)
    {
        Key(Button, IE_Pressed);
        Key(Button, IE_Released);
    };
    auto TapRoll = [Key, Tap, Wait, Run]()
    {
        Key(EKeys::RightMouseButton, IE_Pressed);
        // In exploration stamina may regenerate while holding the modifier.
        Wait(TEXT("sample stamina before the roll press"), [Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (!Session.Mine->IsFighting()) { Run->StaminaBefore = Combat.GetStamina(); }
            return true;
        });
        Tap(EKeys::SpaceBar);
        Key(EKeys::RightMouseButton, IE_Released);
    };
    auto TapDirectedRoll = [Wait, SendKey](FKey Direction)
    {
        Wait(TEXT("press direction and Space together"), [SendKey, Direction](AFFRegionSession& Session, auto&)
        {
            SendKey(Session, Direction, IE_Pressed);
            SendKey(Session, EKeys::SpaceBar, IE_Pressed);
            return true;
        });
        Wait(TEXT("release direction and Space once rolling"), [SendKey, Direction](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (!Combat.IsDodging()) { return false; }
            SendKey(Session, Direction, IE_Released);
            SendKey(Session, EKeys::SpaceBar, IE_Released);
            return true;
        });
    };
    auto Stand = [Wait, Run](FVector Point, FRotator View)
    {
        Wait(TEXT("settle on open ground with a known camera view"),
            [Run, Point, View, bPlaced = false](AFFRegionSession& Session, UFFCombatComponent& Combat) mutable
        {
            auto& Player = *Session.Player.Get();
            auto& Movement = *Player.GetCharacterMovement();
            if (!bPlaced)
            {
                Movement.StopMovementImmediately();
                Player.SetActorLocationAndRotation(Point, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
                Session.PC->SetControlRotation(View);
                bPlaced = true;
                return false;
            }
            if (!Combat.IsIdle() || !Movement.IsMovingOnGround()
                || !Player.GetFollowCamera()->GetComponentRotation().Equals(View, 1.))
            {
                return false;
            }
            Run->Start = Player.GetActorLocation();
            Run->MeshRest = Player.GetMesh()->GetRelativeLocation();
            Run->View = View;
            Run->StaminaBefore = Combat.GetStamina();
            Run->WalkSpeed = Movement.MaxWalkSpeed;
            return true;
        });
    };

    const FVector Meadow(1000., 0., 100.);
    const FRotator MeadowView(-10., 90., 0.);
    const FVector Diagonal = FVector(-1., 1., 0.).GetSafeNormal();
    Stand(Meadow, MeadowView);
    Tap(EKeys::C);
    Wait(TEXT("verify C alone has no effect"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestTrue(TEXT("C leaves exploration combat idle"), Combat.IsIdle());
        TestEqual(TEXT("C spends no stamina"), Combat.GetStamina(), Run->StaminaBefore);
        TestTrue(TEXT("C leaves the pawn in place"), Session.Player->GetActorLocation().Equals(Run->Start, 2.));
        return true;
    });
    Key(EKeys::SpaceBar, IE_Pressed);
    Wait(TEXT("jump with Space alone"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.Player->GetCharacterMovement()->IsFalling()) { return false; }
        TestEqual(TEXT("Reduced jump launch velocity"), Session.Player->GetCharacterMovement()->JumpZVelocity, 400.f);
        TestTrue(TEXT("Space alone raises the pawn"), Session.Player->GetActorLocation().Z > Run->Start.Z);
        TestTrue(TEXT("Jumping leaves exploration combat idle"), Combat.IsIdle());
        TestEqual(TEXT("A jump spends no stamina"), Combat.GetStamina(), Run->StaminaBefore);
        return true;
    });
    Key(EKeys::SpaceBar, IE_Released);
    Wait(TEXT("land after jumping"), [](AFFRegionSession& Session, auto&)
    {
        return Session.Player->GetCharacterMovement()->IsMovingOnGround();
    });
    Stand(Meadow, MeadowView);
    const auto HasRollAnimation = [](AFFRegionSession& Session, const FVector& Direction)
    {
        const auto* Animation = Session.Player->GetMesh()->GetAnimInstance();
        const auto* Montage = Animation ? Animation->GetCurrentActiveMontage() : nullptr;
        const auto* Clip = Montage ? Montage->GetFirstAnimReference() : nullptr;
        const bool bBackward = FVector::DotProduct(Session.Player->GetActorForwardVector(), Direction) < -.01;
        return Clip && Clip->GetFName() == (bBackward ? TEXT("AS_FFBackRoll") : TEXT("AS_FFRoll"));
    };
    Key(EKeys::RightMouseButton, IE_Pressed);
    Wait(TEXT("press W, D and Space in the same input frame"), [SendKey](AFFRegionSession& Session, auto&)
    {
        for (const FKey& Button : {EKeys::W, EKeys::D, EKeys::SpaceBar})
        {
            SendKey(Session, Button, IE_Pressed);
        }
        return true;
    });
    Wait(TEXT("start the diagonal exploration roll"), [this, Run, Diagonal, SendKey, HasRollAnimation](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        TestTrue(TEXT("The exploration roll plays the directional clip"), HasRollAnimation(Session, Diagonal));
        TestTrue(TEXT("Same-frame WASD is relative to camera yaw"), Combat.GetDodgeDirection().Equals(Diagonal, .02));
        TestEqual(TEXT("The exploration roll spends 28 stamina"), Combat.GetStamina(), Run->StaminaBefore - 28.f);
        TestFalse(TEXT("Exploration does not start the Warden fight"), Session.Mine->IsFighting());
        SendKey(Session, EKeys::LeftShift, IE_Pressed);
        return true;
    });
    Wait(TEXT("finish roll travel with movement, Space and sprint held"),
        [this, Run, Diagonal, bGrounded = true, bWalkSpeed = true, bCameraSteady = true,
            bStaminaSteady = true, bTravelLocked = true, bSawLaunch = false, bLiftMatches = true](
            AFFRegionSession& Session, UFFCombatComponent& Combat) mutable
    {
        auto& Player = *Session.Player.Get();
        const auto& Movement = *Player.GetCharacterMovement();
        bGrounded &= Player.GetCharacterMovement()->IsMovingOnGround();
        bCameraSteady &= Player.GetFollowCamera()->GetComponentRotation().Equals(Run->View, 1.);
        const FVector Delta = Player.GetActorLocation() - Run->Start;
        const FVector PlanarDelta(Delta.X, Delta.Y, 0.);
        if (Combat.IsDodging())
        {
            bWalkSpeed &= Movement.MaxWalkSpeed == Run->WalkSpeed;
            bStaminaSteady &= Combat.GetStamina() == Run->StaminaBefore - 28.f;
            const double T = Combat.GetPhaseProgress();
            const double ExpectedTravel = T * (420. - T * (120. - 40. * T));
            bTravelLocked &= PlanarDelta.Equals(Diagonal * ExpectedTravel, 5.);
            // The arc spans frames 1 through 7 at 30 Hz during the 0.4 s travel.
            const double Frame = .4 * T * 30.;
            const double ExpectedLift = FMath::Max(0., 30. * (1. - FMath::Square((Frame - 4.) / 3.)));
            bSawLaunch |= ExpectedLift > 1.;
            bLiftMatches &= FMath::IsNearlyEqual(Player.GetMesh()->GetRelativeLocation().Z - Run->MeshRest.Z, ExpectedLift, .1);
            return false;
        }
        TestTrue(TEXT("The roll keeps the pawn grounded"), bGrounded);
        TestTrue(TEXT("Sprint cannot raise walk speed during roll travel"), bWalkSpeed);
        TestTrue(TEXT("Sprint spends no stamina during roll travel"), bStaminaSteady);
        TestTrue(TEXT("Held movement follows the push-off curve in the locked direction"), bTravelLocked);
        TestTrue(TEXT("The body follows the 30 cm arc from push-off to shoulder contact"), bSawLaunch && bLiftMatches);
        TestTrue(TEXT("The body lands before recovery"), Player.GetMesh()->GetRelativeLocation().Equals(Run->MeshRest, .1));
        TestTrue(TEXT("The follow camera holds its view during the roll"), bCameraSteady);
        TestTrue(TEXT("Movement ends before roll recovery"), Combat.IsRollCommitted());
        Run->RecoveryStart = Player.GetActorLocation();
        const double Distance = FVector::DotProduct(PlanarDelta, Diagonal);
        // The first recovery sample can already include a frame of ordinary movement.
        const double OneFrameOfMovement = Movement.MaxWalkSpeed * Session.GetWorld()->GetDeltaSeconds();
        TestTrue(TEXT("The 340 cm roll hands off to recovery on the locked direction"),
            Distance >= 335. && Distance <= 345. + OneFrameOfMovement
            && (PlanarDelta - Diagonal * Distance).IsNearlyZero(5.));
        return true;
    });
    Wait(TEXT("hold movement into roll recovery"), [this, Run, Diagonal, SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        const auto& Movement = *Session.Player->GetCharacterMovement();
        const double Distance = FVector::DotProduct(Session.Player->GetActorLocation() - Run->RecoveryStart, Diagonal);
        const float SprintSpend = Run->StaminaBefore - 28.f - Combat.GetStamina();
        if (Combat.GetRecoveryRemaining() > 0.f && (Distance <= 5. || SprintSpend <= 0.f)) { return false; }
        TestTrue(TEXT("Held movement resumes before roll recovery ends"),
            Combat.GetRecoveryRemaining() > 0.f && Distance > 5.);
        TestTrue(TEXT("Held sprint resumes during recovery"), Movement.MaxWalkSpeed > Run->WalkSpeed);
        TestTrue(TEXT("Sprint drains at most one stamina in 200 ms of recovery"), SprintSpend > 0.f && SprintSpend <= 1.f);
        TestTrue(TEXT("Held Space leaves the pawn grounded in recovery"), Movement.IsMovingOnGround());
        TestFalse(TEXT("Held Space does not start another roll"), Combat.IsDodging());
        for (const FKey& Button : {EKeys::W, EKeys::D, EKeys::SpaceBar, EKeys::LeftShift, EKeys::RightMouseButton})
        {
            SendKey(Session, Button, IE_Released);
        }
        return true;
    });
    Wait(TEXT("regain movement and stamina after recovery"), [](auto&, UFFCombatComponent& Combat)
    {
        return !Combat.IsRollCommitted() && Combat.GetStamina() == Combat.GetMaxStamina();
    });
    Wait(TEXT("walk after recovery"), [Run, SendKey](AFFRegionSession& Session, auto&)
    {
        Run->Start = Session.Player->GetActorLocation();
        SendKey(Session, EKeys::W, IE_Pressed);
        return true;
    });
    Wait(TEXT("see normal movement resume"), [Run, SendKey](AFFRegionSession& Session, auto&)
    {
        if (Session.Player->GetActorLocation().Y - Run->Start.Y < 30.) { return false; }
        SendKey(Session, EKeys::W, IE_Released);
        return true;
    });

    Stand(Meadow, MeadowView);
    Tap(EKeys::H);
    Wait(TEXT("open the build menu"), [](AFFRegionSession& Session, auto&) { return Session.bBuilding; });
    TapRoll();
    Wait(TEXT("verify the build menu suppresses the roll input"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestFalse(TEXT("RMB and Space cannot start a roll from the build menu"), Combat.IsRollCommitted());
        TestEqual(TEXT("A suppressed roll spends no stamina"), Combat.GetStamina(), Run->StaminaBefore);
        TestTrue(TEXT("A suppressed roll leaves the pawn in place"), Session.Player->GetActorLocation().Equals(Run->Start, 2.));
        return true;
    });
    Tap(EKeys::I);
    Wait(TEXT("close the build menu"), [](AFFRegionSession& Session, auto&) { return !Session.bBuilding; });
    TapRoll();
    Wait(TEXT("start the neutral roll"), [this](auto&, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        TestTrue(TEXT("A roll without movement goes backward from the character's facing"),
            Combat.GetDodgeDirection().Equals(-FVector::ForwardVector, .02));
        return true;
    });
    Wait(TEXT("complete the neutral roll"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Combat.IsRollCommitted()) { return false; }
        const FVector Delta = Session.Player->GetActorLocation() - Run->Start;
        TestTrue(TEXT("The neutral roll travels 340 cm backward"),
            FVector(Delta.X, Delta.Y, 0.).Equals(-FVector::ForwardVector * 340., 5.));
        return true;
    });

    // Two back rolls leave enough room west of the challenge mark; the repeat roll goes sideways.
    Stand(FVector(5300., 0., 96.), FRotator::ZeroRotator);
    TapRoll();
    Wait(TEXT("roll on the Warden challenge mark"), [](auto&, UFFCombatComponent& Combat) { return Combat.IsDodging(); });
    Tap(EKeys::F);
    Wait(TEXT("verify the roll prevents challenging the Warden"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestFalse(TEXT("F cannot enter the fight during a roll"), Session.Mine->IsFighting());
        TestEqual(TEXT("The blocked challenge leaves roll stamina spent"), Combat.GetStamina(), Run->StaminaBefore - 28.f);
        return true;
    });
    Wait(TEXT("recover on the Warden challenge mark"), [](auto&, UFFCombatComponent& Combat) { return !Combat.IsRollCommitted(); });
    Tap(EKeys::F);
    Wait(TEXT("challenge the Warden after recovery"), [](AFFRegionSession& Session, auto&)
    {
        return Session.Mine->IsFighting() && Session.Mine->EnemyHealth() > 0.f;
    });
    Key(EKeys::RightMouseButton, IE_Pressed);
    Wait(TEXT("guard in the active Warden fight"), [this, Run](auto&, UFFCombatComponent& Combat)
    {
        if (!Combat.IsGuarding()) { return false; }
        Run->StaminaBefore = Combat.GetMaxStamina();
        TestEqual(TEXT("Guard spends five stamina"), Combat.GetStamina(), Run->StaminaBefore - 5.f);
        return true;
    });
    Tap(EKeys::SpaceBar);
    Wait(TEXT("roll in the active Warden fight"), [this, Run, HasRollAnimation](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        TestTrue(TEXT("The armed back roll plays its own push-off"), HasRollAnimation(Session, Combat.GetDodgeDirection()));
        TestTrue(TEXT("RMB and Space roll while the encounter is active"), Session.Mine->IsFighting());
        TestEqual(TEXT("The combat roll credits guard toward the 28 stamina cost"),
            Combat.GetStamina(), Run->StaminaBefore - 28.f);
        return true;
    });
    Wait(TEXT("finish the combat roll with RMB still held"), [this, Run](auto&, UFFCombatComponent& Combat)
    {
        if (Combat.IsRollCommitted()) { return false; }
        TestTrue(TEXT("Held RMB restores guard after the roll"), Combat.IsGuarding());
        TestFalse(TEXT("Restored guard cannot parry"), Combat.IsParrying());
        TestTrue(TEXT("Restoring guard spends no additional stamina"),
            Combat.GetStamina() >= Run->StaminaBefore - 28.f);
        return true;
    });
    Wait(TEXT("refill stamina with restored guard held"), [](auto&, UFFCombatComponent& Combat)
    {
        return Combat.IsGuarding() && Combat.GetStamina() == Combat.GetMaxStamina();
    });
    TapDirectedRoll(EKeys::D);
    Wait(TEXT("roll again without releasing RMB"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        TestTrue(TEXT("The second roll starts in the same fight"), Session.Mine->IsFighting());
        TestTrue(TEXT("The repeat roll goes across the gallery"), Combat.GetDodgeDirection().Equals(FVector::RightVector, .01));
        TestEqual(TEXT("Rolling from restored guard spends the full 28 stamina"),
            Combat.GetStamina(), Combat.GetMaxStamina() - 28.f);
        return true;
    });
    Key(EKeys::RightMouseButton, IE_Released);
    Wait(TEXT("finish the second combat roll after releasing RMB"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Combat.IsRollCommitted()) { return false; }
        TestTrue(TEXT("The second roll ends inside the fight"), Session.Mine->IsFighting());
        TestTrue(TEXT("Releasing RMB during the roll leaves combat idle"), Combat.IsIdle());
        return true;
    });

    // Retreat must not cancel a roll in progress or pay back its stamina.
    Wait(TEXT("recover inside the mine"), [](auto&, UFFCombatComponent& Combat) { return Combat.IsIdle(); });
    Stand(FVector(4630., 0., 96.), FRotator::ZeroRotator);
    Key(EKeys::RightMouseButton, IE_Pressed);
    TapDirectedRoll(EKeys::S);
    Key(EKeys::RightMouseButton, IE_Released);
    Wait(TEXT("roll out of the mine fight"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Session.Mine->IsFighting()) { return false; }
        TestTrue(TEXT("Retreat keeps the recovery commitment"), Combat.IsRollCommitted());
        TestTrue(TEXT("Retreat does not refill stamina"), Combat.GetStamina() < Combat.GetMaxStamina());
        return true;
    });
    Wait(TEXT("finish the retreat roll"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsIdle()) { return false; }
        TestTrue(TEXT("Exit roll finishes its full travel"), FMath::IsNearlyEqual(Session.Player->GetActorLocation().X, 4290., 4.));
        return true;
    });
    // Change the key after takeoff. Travel stays locked, then held input takes over in recovery.
    struct FDirection { FKey First; FKey Second; double Forward; double Right; };
    const FDirection Directions[] = {
        {EKeys::W, {}, 1., 0.}, {EKeys::S, {}, -1., 0.}, {EKeys::A, {}, 0., -1.}, {EKeys::D, {}, 0., 1.},
        {EKeys::W, EKeys::A, 1., -1.}, {EKeys::W, EKeys::D, 1., 1.},
        {EKeys::S, EKeys::A, -1., -1.}, {EKeys::S, EKeys::D, -1., 1.}
    };
    for (const FDirection& Direction : Directions)
    {
        Stand(Meadow, MeadowView);
        const FVector Expected = FVector(-Direction.Right, Direction.Forward, 0.).GetSafeNormal();
        Wait(TEXT("hold roll modifier"), [SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            Combat.ResetCombat();
            SendKey(Session, EKeys::RightMouseButton, IE_Pressed);
            return true;
        });
        Wait(TEXT("press direction and Space"), [SendKey, Direction](AFFRegionSession& Session, auto&)
        {
            SendKey(Session, Direction.First, IE_Pressed);
            if (Direction.Second.IsValid()) { SendKey(Session, Direction.Second, IE_Pressed); }
            SendKey(Session, EKeys::SpaceBar, IE_Pressed);
            return true;
        });
        Wait(TEXT("check camera-relative heading"), [this, SendKey, Direction, Expected, HasRollAnimation](
            AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (!Combat.IsDodging()) { return false; }
            TestTrue(TEXT("Uses the requested WASD heading"), Combat.GetDodgeDirection().Equals(Expected, .01));
            TestTrue(TEXT("The roll plays the matching directional clip"), HasRollAnimation(Session, Expected));
            SendKey(Session, EKeys::SpaceBar, IE_Released);
            SendKey(Session, EKeys::RightMouseButton, IE_Released);
            SendKey(Session, Direction.First, IE_Released);
            if (Direction.Second.IsValid()) { SendKey(Session, Direction.Second, IE_Released); }
            if (Direction.First == EKeys::W && !Direction.Second.IsValid())
            {
                SendKey(Session, EKeys::A, IE_Pressed);
            }
            return true;
        });
        Wait(TEXT("finish directional travel"), [this, Run, Expected, SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (Combat.IsDodging()) { return false; }
            const FVector Delta = Session.Player->GetActorLocation() - Run->Start;
            if (Expected.Equals(FVector::RightVector))
            {
                if (Combat.IsRollCommitted() && Delta.X < 5.) { return false; }
                TestTrue(TEXT("W to A steers immediately after travel, not mid-roll"),
                    Combat.IsRollCommitted() && Delta.X >= 5. && FMath::IsNearlyEqual(Delta.Y, 340., 4.));
                SendKey(Session, EKeys::A, IE_Released);
            }
            else
            {
                TestTrue(TEXT("Released direction still rolls 340 cm"), FVector(Delta.X, Delta.Y, 0.).Equals(Expected * 340., 4.));
                TestTrue(TEXT("Released direction does not carry exit velocity"),
                    Session.Player->GetCharacterMovement()->Velocity.IsNearlyZero());
            }
            return true;
        });
    }

    struct FMovingRoll { const TCHAR* Label; bool bStartSprinting; bool bReleaseSprint; };
    const FMovingRoll MovingRolls[] = {
        {TEXT("Walking entry"), false, false},
        {TEXT("Sprinting entry"), true, false},
        {TEXT("Sprinting entry with Shift released during travel"), true, true}
    };
    for (const FMovingRoll& Case : MovingRolls)
    {
        Stand(Meadow, MeadowView);
        Wait(TEXT("start each moving entry at full stamina"), [](auto&, UFFCombatComponent& Combat)
        {
            Combat.ResetCombat();
            return true;
        });
        if (Case.bStartSprinting)
        {
            Key(EKeys::LeftShift, IE_Pressed);
        }
        Key(EKeys::W, IE_Pressed);
        Key(EKeys::RightMouseButton, IE_Pressed);
        Wait(TEXT("reach walking or sprinting speed before requesting the roll"),
            [this, Run, SendKey, Case](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            const auto& Movement = *Session.Player->GetCharacterMovement();
            const float EntrySpeed = Case.bStartSprinting ? 750.f : Run->WalkSpeed;
            if (Movement.Velocity.Y < EntrySpeed - 1.) { return false; }
            TestTrue(FString(Case.Label) + TEXT(" reaches entry speed before rolling"), Combat.IsIdle()
                && FMath::IsNearlyEqual(Movement.Velocity.Y, static_cast<double>(EntrySpeed), 1.));
            Run->Start = Session.Player->GetActorLocation();
            Run->EntryFrameSeconds = Session.GetWorld()->GetDeltaSeconds();
            Run->StaminaBefore = Combat.GetStamina();
            SendKey(Session, EKeys::SpaceBar, IE_Pressed);
            return true;
        });
        Wait(FString(Case.Label) + TEXT(" to start the roll"),
            [this, Run, SendKey, Case](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (!Combat.IsDodging()) { return false; }
            TestTrue(FString(Case.Label) + TEXT(" locks the same direction"),
                Combat.GetDodgeDirection().Equals(FVector::RightVector, .01));
            const float Cost = Run->StaminaBefore - Combat.GetStamina();
            const double SprintCost = Case.bStartSprinting ? 5. * Session.GetWorld()->GetDeltaSeconds() : 0.;
            TestTrue(FString(Case.Label) + TEXT(" charges 28 stamina plus at most one last sprint frame"),
                Cost >= 27.999f && Cost <= 28.001 + SprintCost);
            Run->StaminaBefore = Combat.GetStamina();
            SendKey(Session, EKeys::SpaceBar, IE_Released);
            SendKey(Session, EKeys::RightMouseButton, IE_Released);
            if (Case.bReleaseSprint)
            {
                SendKey(Session, EKeys::LeftShift, IE_Released);
            }
            return true;
        });
        Wait(TEXT("check moving roll travel and the first recovery step"),
            [this, Run, SendKey, Case, bSawTravel = false, bMatchedTravel = true, bStaminaSteady = true](
                AFFRegionSession& Session, UFFCombatComponent& Combat) mutable
        {
            const auto& Movement = *Session.Player->GetCharacterMovement();
            const double Distance = Session.Player->GetActorLocation().Y - Run->Start.Y;
            const double EntrySpeed = Case.bStartSprinting ? 750. : Run->WalkSpeed;
            const double SampleSeconds = Session.GetWorld()->GetDeltaSeconds();
            const double EntryAllowance = EntrySpeed * FMath::Max(Run->EntryFrameSeconds, SampleSeconds);
            if (Combat.IsDodging())
            {
                const double T = Combat.GetPhaseProgress();
                const double ExpectedTravel = T * (420. - T * (120. - 40. * T));
                bSawTravel = true;
                bMatchedTravel &= Distance >= ExpectedTravel - 4. && Distance <= ExpectedTravel + EntryAllowance + 4.;
                bStaminaSteady &= FMath::IsNearlyEqual(Combat.GetStamina(), Run->StaminaBefore, .001f);
                return false;
            }
            const double RecoverySpeed = Case.bStartSprinting && !Case.bReleaseSprint ? 750. : Run->WalkSpeed;
            if (Combat.IsRollCommitted() && Movement.Velocity.IsNearlyZero()) { return false; }
            TestTrue(FString(Case.Label) + TEXT(" follows the same push-off curve"), bSawTravel && bMatchedTravel);
            TestTrue(FString(Case.Label) + TEXT(" adds no sprint drain during travel"), bStaminaSteady);
            TestTrue(FString(Case.Label) + TEXT(" finishes 340 cm of travel before ordinary movement"),
                Distance >= 336. && Distance <= 344. + EntryAllowance + 2. * SampleSeconds * RecoverySpeed);
            TestTrue(FString(Case.Label) + TEXT(" hands off to the speed allowed by held input"),
                Combat.IsRollCommitted() && FMath::IsNearlyEqual(Movement.Velocity.Y, RecoverySpeed, 1.)
                && FMath::Abs(Movement.Velocity.X) < 1.);
            SendKey(Session, EKeys::W, IE_Released);
            SendKey(Session, EKeys::LeftShift, IE_Released);
            return true;
        });
    }

    Stand(Meadow, MeadowView);
    Wait(TEXT("prepare sprint"), [SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        Combat.ResetCombat();
        SendKey(Session, EKeys::LeftShift, IE_Pressed);
        return true;
    });
    AddCommand(new FWaitLatentCommand(.25f));
    Wait(TEXT("stationary sprint input"), [this, Run, SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestEqual(TEXT("Holding Shift while stationary costs nothing"), Combat.GetStamina(), Combat.GetMaxStamina());
        Run->SprintStart = Session.GetWorld()->GetTimeSeconds();
        SendKey(Session, EKeys::W, IE_Pressed);
        return true;
    });
    Wait(TEXT("sprint then jump"), [Run, SendKey](AFFRegionSession& Session, auto&)
    {
        if (Session.GetWorld()->GetTimeSeconds() - Run->SprintStart < .3) { return false; }
        SendKey(Session, EKeys::SpaceBar, IE_Pressed);
        return true;
    });
    Wait(TEXT("check sprint cost during a running jump"), [this, Run, SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        const double Elapsed = Session.GetWorld()->GetTimeSeconds() - Run->SprintStart;
        if (Elapsed < 1.) { return false; }
        TestTrue(TEXT("Running jump stays airborne"), Session.Player->GetCharacterMovement()->IsFalling());
        const float Cost = Combat.GetMaxStamina() - Combat.GetStamina();
        TestTrue(TEXT("Five per second while moving, even in the air"), FMath::Abs(Cost - 5. * Elapsed) < .1);
        AddInfo(FString::Printf(TEXT("Sprint duration %.3f s, cost %.3f stamina"), Elapsed, Cost));
        SendKey(Session, EKeys::SpaceBar, IE_Released);
        return true;
    });
    Wait(TEXT("approach exhaustion"), [](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
        Combat.DrainSprintStamina((Combat.GetStamina() - .2f) / 5.f);
        return true;
    });
    Wait(TEXT("exhaustion restores normal speed"), [this, Run, SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Combat.GetStamina() > 0.f) { return false; }
        TestEqual(TEXT("No sprint at zero stamina"), Session.Player->GetCharacterMovement()->MaxWalkSpeed, Run->WalkSpeed);
        SendKey(Session, EKeys::W, IE_Released);
        SendKey(Session, EKeys::LeftShift, IE_Released);
        return true;
    });
    return true;
}

#endif
