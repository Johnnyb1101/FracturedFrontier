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
        FRotator View = FRotator::ZeroRotator;
        float StaminaBefore = 0.f;
        float WalkSpeed = 0.f;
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
    auto Tap = [this, Wait, SendKey](FKey Key)
    {
        for (const EInputEvent Event : {IE_Pressed, IE_Released})
        {
            Wait(Key.ToString(), [Key, Event, SendKey](AFFRegionSession& Session, auto&)
            {
                SendKey(Session, Key, Event);
                return true;
            });
            AddCommand(new FWaitLatentCommand(.04f));
        }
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
    const auto HasRollAnimation = [](AFFRegionSession& Session)
    {
        const auto* Animation = Session.Player->GetMesh()->GetAnimInstance();
        const auto* Montage = Animation ? Animation->GetCurrentActiveMontage() : nullptr;
        const auto* Clip = Montage ? Montage->GetFirstAnimReference() : nullptr;
        return Clip && Clip->GetFName() == TEXT("AS_FFRoll");
    };
    Wait(TEXT("press W, D and C in the same input frame"), [SendKey](AFFRegionSession& Session, auto&)
    {
        for (const FKey& Key : {EKeys::W, EKeys::D, EKeys::C})
        {
            SendKey(Session, Key, IE_Pressed);
        }
        return true;
    });
    Wait(TEXT("start the diagonal exploration roll"), [this, Run, Diagonal, SendKey, HasRollAnimation](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        TestTrue(TEXT("The exploration roll plays the shoulder roll clip"), HasRollAnimation(Session));
        TestTrue(TEXT("Same-frame WASD is relative to camera yaw"), Combat.GetDodgeDirection().Equals(Diagonal, .02));
        TestEqual(TEXT("The exploration roll spends 28 stamina"), Combat.GetStamina(), Run->StaminaBefore - 28.f);
        TestFalse(TEXT("Exploration does not start the Warden fight"), Session.Mine->IsFighting());
        SendKey(Session, EKeys::C, IE_Released);
        SendKey(Session, EKeys::SpaceBar, IE_Pressed);
        SendKey(Session, EKeys::LeftShift, IE_Pressed);
        return true;
    });
    Wait(TEXT("finish the movement phase with movement, jump and sprint held"),
        [this, Run, Diagonal, bGrounded = true, bWalkSpeed = true, bCameraSteady = true](
            AFFRegionSession& Session, UFFCombatComponent& Combat) mutable
    {
        auto& Player = *Session.Player.Get();
        bGrounded &= Player.GetCharacterMovement()->IsMovingOnGround();
        bWalkSpeed &= Player.GetCharacterMovement()->MaxWalkSpeed == Run->WalkSpeed;
        bCameraSteady &= Player.GetFollowCamera()->GetComponentRotation().Equals(Run->View, 1.);
        if (Combat.IsDodging()) { return false; }
        TestTrue(TEXT("The roll keeps the pawn grounded"), bGrounded);
        TestTrue(TEXT("Sprint cannot raise walk speed during the roll"), bWalkSpeed);
        TestTrue(TEXT("The follow camera holds its view during the roll"), bCameraSteady);
        TestTrue(TEXT("Movement ends before roll recovery"), Combat.IsRollCommitted());
        const FVector Delta = Player.GetActorLocation() - Run->Start;
        TestTrue(TEXT("Holding movement, jump and sprint still yields one 180 cm roll"),
            FVector(Delta.X, Delta.Y, 0.).Equals(Diagonal * 180., 5.));
        return true;
    });
    Wait(TEXT("hold movement into roll recovery"), [this, Run, Diagonal, SendKey](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Combat.IsRollCommitted() && Combat.GetPhaseProgress() < .55f) { return false; }
        const FVector Delta = Session.Player->GetActorLocation() - Run->Start;
        TestTrue(TEXT("Recovery also suppresses held movement"),
            FVector(Delta.X, Delta.Y, 0.).Equals(Diagonal * 180., 5.));
        for (const FKey& Key : {EKeys::W, EKeys::D, EKeys::SpaceBar, EKeys::LeftShift})
        {
            SendKey(Session, Key, IE_Released);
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
    Tap(EKeys::C);
    Wait(TEXT("verify the build menu suppresses C"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestFalse(TEXT("C cannot start a roll from the build menu"), Combat.IsRollCommitted());
        TestEqual(TEXT("A suppressed roll spends no stamina"), Combat.GetStamina(), Run->StaminaBefore);
        TestTrue(TEXT("A suppressed roll leaves the pawn in place"), Session.Player->GetActorLocation().Equals(Run->Start, 2.));
        return true;
    });
    Tap(EKeys::I);
    Wait(TEXT("close the build menu"), [](AFFRegionSession& Session, auto&) { return !Session.bBuilding; });
    Tap(EKeys::C);
    Wait(TEXT("start the neutral roll"), [this](auto&, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        TestTrue(TEXT("C without movement rolls backward from the character's facing"),
            Combat.GetDodgeDirection().Equals(-FVector::ForwardVector, .02));
        return true;
    });
    Wait(TEXT("complete the neutral roll"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Combat.IsRollCommitted()) { return false; }
        const FVector Delta = Session.Player->GetActorLocation() - Run->Start;
        TestTrue(TEXT("The neutral roll travels 180 cm backward"),
            FVector(Delta.X, Delta.Y, 0.).Equals(-FVector::ForwardVector * 180., 5.));
        return true;
    });

    Stand(FVector(5220., 0., 96.), FRotator::ZeroRotator);
    Tap(EKeys::C);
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
    Tap(EKeys::C);
    Wait(TEXT("roll in the active Warden fight"), [this, HasRollAnimation](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        TestTrue(TEXT("The armed roll uses the same clip"), HasRollAnimation(Session));
        TestTrue(TEXT("C also rolls while the encounter is active"), Session.Mine->IsFighting());
        TestEqual(TEXT("The combat roll spends 28 stamina"), Combat.GetStamina(), Combat.GetMaxStamina() - 28.f);
        return true;
    });

    // Retreat must not cancel a roll in progress or pay back its stamina.
    Wait(TEXT("recover inside the mine"), [](auto&, UFFCombatComponent& Combat) { return Combat.IsIdle(); });
    Stand(FVector(4630., 0., 96.), FRotator::ZeroRotator);
    Tap(EKeys::C);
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
        TestTrue(TEXT("Exit roll finishes its full travel"), FMath::IsNearlyEqual(Session.Player->GetActorLocation().X, 4450., 4.));
        return true;
    });
    return true;
}

#endif
