#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelPresentation.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Player/FFPlayerState.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFExplorationCombatPlayTest, "FracturedFrontier.Region.PlayableExplorationCombat",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFExplorationCombatPlayTest::RunTest(const FString& Parameters)
{
    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/Region/L_FFRegion"), true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }
    struct FRun
    {
        TWeakObjectPtr<ACharacter> Target;
        TWeakObjectPtr<UFFCombatComponent> TargetCombat;
        int32 InitialWear = 0;
        float InitialStamina = 0.f;
        float DamageBonus = 0.f;
        float HealthBeforeGuard = 0.f;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();
    using FCheck = TFunction<bool(AFFRegionSession&, UFFCombatComponent&)>;
    auto Wait = [this, Run](const FString& Description, FCheck Check)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, Description, Check, Start = -1.]() mutable
        {
            if (Run->bFailed) { return true; }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Session = World ? Cast<AFFRegionSession>(
                UGameplayStatics::GetActorOfClass(World, AFFRegionSession::StaticClass())) : nullptr;
            if (Session && Session->bReady && Session->PC.IsValid() && Session->Player.IsValid()
                && Session->State.IsValid() && Session->Mine)
            {
                auto* Combat = Session->Player->FindComponentByClass<UFFCombatComponent>();
                if (Combat && Check(*Session, *Combat)) { return true; }
            }
            if (Start < 0.) { Start = FPlatformTime::Seconds(); }
            if (FPlatformTime::Seconds() - Start > 6.)
            {
                Run->bFailed = true;
                AddError(FString::Printf(TEXT("Exploration combat timed out: %s"), *Description));
            }
            return Run->bFailed;
        }));
    };
    auto Send = [](AFFRegionSession& Session, FKey Key, EInputEvent Event)
    {
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Pressed ? 1.f : 0.f));
    };
    auto Press = [this, Wait, Send](FKey Key)
    {
        for (const EInputEvent Event : {IE_Pressed, IE_Released})
        {
            Wait(Key.ToString(), [Send, Key, Event](AFFRegionSession& Session, auto&)
            {
                Send(Session, Key, Event);
                return true;
            });
            AddCommand(new FWaitLatentCommand(.035f));
        }
    };
    auto SpawnTarget = [this, Run](AFFRegionSession& Session, float Health)
    {
        // This pawn exists only for the automated test, not in the authored map.
        const FVector Position = Session.Player->GetActorLocation() + FVector(0., 135., 0.);
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ACharacter* Target = Session.GetWorld()->SpawnActor<ACharacter>(Position, FRotator(0., -90., 0.), Params);
        if (!TestNotNull(TEXT("Spawn temporary hostile"), Target))
        {
            Run->bFailed = true;
            return;
        }
        // This test opponent has no AI controller. Give its movement component
        // the same grounded simulation needed by the native attack clock.
        Target->GetCharacterMovement()->bRunPhysicsWithNoController = true;
        Target->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
        auto* Combat = NewObject<UFFCombatComponent>(Target);
        Combat->ConfigureEnemy();
        Combat->RegisterComponent();
        Combat->ResetCombat(Health);
        Run->Target = Target;
        Run->TargetCombat = Combat;
    };
    auto RemoveTarget = [Run]()
    {
        if (Run->Target.IsValid()) { Run->Target->Destroy(); }
        Run->Target.Reset();
        Run->TargetCombat.Reset();
    };

    Wait(TEXT("stand in the meadow outside encounters"), [](AFFRegionSession& Session, auto&)
    {
        Session.Player->SetActorLocationAndRotation(FVector(1000., 0., 100.), FRotator::ZeroRotator,
            false, nullptr, ETeleportType::TeleportPhysics);
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.PC->SetControlRotation(FRotator(0., 90., 0.));
        return true;
    });
    Wait(TEXT("settle"), [Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
        Run->InitialStamina = Combat.GetStamina();
        return true;
    });
    Press(EKeys::LeftMouseButton);
    Press(EKeys::MiddleMouseButton);
    Press(EKeys::RightMouseButton);
    Wait(TEXT("unarmed controls preserve existing neutral movement"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestTrue(TEXT("No attack or guard without an equipped sword"), Combat.IsIdle());
        TestEqual(TEXT("Refused inputs consume no stamina"), Combat.GetStamina(), Run->InitialStamina);
        auto& Items = Session.State->EditInventory();
        for (const int32 Site : {0, 1, 2})
        {
            if (!TestTrue(TEXT("Gather test materials"), Items.TryGather(Site, Items.GetRevision()).IsEmpty()))
            {
                Run->bFailed = true;
                return true;
            }
        }
        Run->bFailed = !TestTrue(TEXT("Craft and equip the sword"),
            Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
            && Items.TryEquip(Items.GetRevision()).IsEmpty());
        Run->InitialWear = Items.GetDurability();
        Run->DamageBonus = Items.GetDamageBonus();
        return true;
    });
    Press(EKeys::LeftMouseButton);
    Press(EKeys::MiddleMouseButton);
    Wait(TEXT("sheathed sword remains out of combat"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestTrue(TEXT("Sheathed sword cannot attack"), Combat.IsIdle() && !Session.bSwordDrawn);
        TestEqual(TEXT("Sheathed inputs spend no stamina"), Combat.GetStamina(), Run->InitialStamina);
        return true;
    });
    struct FBackProbe
    {
        FTransform Start;
        FTransform Mount;
        FTransform RootSpace;
        double SampleStart = -1.;
        double MaxRootDisplacement = 0.;
        double MaxRootAngle = 0.;
        double MaxMountDrift = 0.;
        double MaxMountAngle = 0.;
    };
    const auto Back = MakeShared<FBackProbe>();
    Wait(TEXT("start sheathed sword travel"), [this, Back, Send](AFFRegionSession& Session, auto&)
    {
        auto* Mesh = Session.Player->GetMesh();
        if (!Session.Sword->IsVisible() || !Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
        TestTrue(TEXT("Sheathed sword mounts on the animated skeletal mesh"), Session.Sword->GetAttachParent() == Mesh);
        TestEqual(TEXT("Sheathed sword follows the upper spine"), Session.Sword->GetAttachSocketName(), FName(TEXT("spine_04")));
        Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        Mesh->bEnableUpdateRateOptimizations = false;
        Back->Start = Session.Player->GetActorTransform();
        Back->Mount = Session.Sword->GetComponentTransform().GetRelativeTransform(Mesh->GetSocketTransform(TEXT("spine_04")));
        Back->RootSpace = Session.Sword->GetComponentTransform().GetRelativeTransform(Back->Start);
        Send(Session, EKeys::W, IE_Pressed);
        return true;
    });
    Wait(TEXT("measure actual sheathed sword travel"), [this, Back, Send](AFFRegionSession& Session, auto&)
    {
        if (Session.Player->GetVelocity().Size2D() < 400.) { return false; }
        const FTransform Sword = Session.Sword->GetComponentTransform();
        const FTransform Mount = Sword.GetRelativeTransform(Session.Player->GetMesh()->GetSocketTransform(TEXT("spine_04")));
        const FTransform RootSpace = Sword.GetRelativeTransform(Session.Player->GetActorTransform());
        Back->MaxRootDisplacement = FMath::Max(Back->MaxRootDisplacement, FVector::Distance(RootSpace.GetLocation(), Back->RootSpace.GetLocation()));
        Back->MaxRootAngle = FMath::Max(Back->MaxRootAngle, FMath::RadiansToDegrees(RootSpace.GetRotation().AngularDistance(Back->RootSpace.GetRotation())));
        Back->MaxMountDrift = FMath::Max(Back->MaxMountDrift, FVector::Distance(Mount.GetLocation(), Back->Mount.GetLocation()));
        Back->MaxMountAngle = FMath::Max(Back->MaxMountAngle, FMath::RadiansToDegrees(Mount.GetRotation().AngularDistance(Back->Mount.GetRotation())));
        const double Now = Session.GetWorld()->GetTimeSeconds();
        if (Back->SampleStart < 0.) { Back->SampleStart = Now; }
        if (Now - Back->SampleStart < .45) { return false; }
        Send(Session, EKeys::W, IE_Released);
        AddInfo(FString::Printf(TEXT("Sheathed travel: capsule-relative movement %.2f cm/%.2f deg; spine-relative drift %.2f cm/%.2f deg"),
            Back->MaxRootDisplacement, Back->MaxRootAngle, Back->MaxMountDrift, Back->MaxMountAngle));
        TestTrue(TEXT("Back sword changes pose with the animated torso"), Back->MaxRootDisplacement > 1. || Back->MaxRootAngle > 3.);
        TestTrue(TEXT("Back sword stays rigidly mounted to the spine"), Back->MaxMountDrift < 1. && Back->MaxMountAngle < 1.);
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.Player->SetActorTransform(Back->Start, false, nullptr, ETeleportType::TeleportPhysics);
        return true;
    });
    Press(EKeys::R);
    Wait(TEXT("draw sword and prepare a hostile"), [this, Run, SpawnTarget](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.bSwordDrawn || !Session.Player->FindComponentByClass<UFFDuelPresentation>()) { return false; }
        Session.Player->SetActorRotation(FRotator::ZeroRotator);
        Session.PC->SetControlRotation(FRotator(0., 90., 0.));
        SpawnTarget(Session, 100.f);
        Run->InitialStamina = Combat.GetStamina();
        TestFalse(TEXT("No active encounter"), Session.Mine->IsFighting());
        return true;
    });
    Press(EKeys::LeftMouseButton);
    Wait(TEXT("first aimed light attack"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsAttacking() || Combat.GetLightCut() != EFFLightCut::Opening) { return false; }
        TestTrue(TEXT("Exploration attacks face the camera heading"),
            FMath::Abs(FRotator::NormalizeAxis(Session.Player->GetActorRotation().Yaw - 90.)) < 1.);
        TestEqual(TEXT("The first light spends its existing cost"), Combat.GetStamina(), Run->InitialStamina - Combat.GetAttackCost(false));
        TestTrue(TEXT("Attack is busy without starting an encounter"), Session.Mine->IsBusy() && !Session.Mine->IsFighting());
        return true;
    });
    Wait(TEXT("actual hostile hit and wear"), [this, Run, RemoveTarget](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Run->TargetCombat.IsValid() || Run->TargetCombat->GetHealth() >= 100.f) { return false; }
        TestEqual(TEXT("Light applies the existing damage and equipment bonus"), Run->TargetCombat->GetHealth(), 100.f - 24.f - Run->DamageBonus);
        TestEqual(TEXT("Successful hit wears the equipped sword once"), Session.State->GetInventory().GetDurability(), Run->InitialWear - 1);
        RemoveTarget();
        return true;
    });
    for (const EFFLightCut Cut : {EFFLightCut::Reverse, EFFLightCut::Descending})
    {
        Wait(TEXT("queue the next exploration light"), [Send](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (Combat.GetPhase() != EFFCombatPhase::Recovery || Combat.GetFollowUpDelay(false) > .09f) { return false; }
            Send(Session, EKeys::LeftMouseButton, IE_Pressed);
            return true;
        });
        Wait(TEXT("linked exploration cut"), [Send, Cut](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (!Combat.IsAttacking() || Combat.GetLightCut() != Cut) { return false; }
            Send(Session, EKeys::LeftMouseButton, IE_Released);
            return true;
        });
    }
    Wait(TEXT("empty-air combination recovers without extra wear"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsIdle()) { return false; }
        TestEqual(TEXT("Misses do not wear the sword"), Session.State->GetInventory().GetDurability(), Run->InitialWear - 1);
        return Combat.GetStamina() >= 50.f;
    });
    Wait(TEXT("prepare another hostile for heavy attack"), [SpawnTarget](AFFRegionSession& Session, auto&)
    {
        SpawnTarget(Session, 5.f);
        return true;
    });
    Press(EKeys::MiddleMouseButton);
    Wait(TEXT("existing heavy thrust starts outside encounter"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsHeavyAttack()) { return false; }
        TestTrue(TEXT("The approved thrust is used"), Combat.IsThrustAttack());
        return true;
    });
    Wait(TEXT("unrelated hostile dies without awarding encounter progress"), [this, Run, RemoveTarget](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Run->TargetCombat.IsValid() || Run->TargetCombat->IsAlive() || !Combat.IsIdle()) { return false; }
        TestEqual(TEXT("Kill adds exactly one wear"), Session.State->GetInventory().GetDurability(), Run->InitialWear - 2);
        TestFalse(TEXT("No mine victory from the exploration target"), Session.Camp->Home.bMineCleared);
        TestFalse(TEXT("No story boss victory from the exploration target"), Session.Progress.bBellSeal);
        RemoveTarget();
        return true;
    });
    Wait(TEXT("prepare a hostile to attack the exploring player"), [Run, SpawnTarget](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Combat.GetStamina() < 35.f) { return false; }
        Run->HealthBeforeGuard = Combat.GetHealth();
        SpawnTarget(Session, 100.f);
        return true;
    });
    Wait(TEXT("hostile starts attacking"), [Run](AFFRegionSession&, auto&)
    {
        return Run->Target.IsValid() && Run->TargetCombat.IsValid()
            && Run->Target->GetCharacterMovement()->IsMovingOnGround() && Run->TargetCombat->TryAttack(false);
    });
    Wait(TEXT("raise guard just before hostile contact"), [Run, Send](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Run->TargetCombat.IsValid() || Run->TargetCombat->GetPhase() != EFFCombatPhase::Windup
            || Run->TargetCombat->GetPhaseProgress() < .85f) { return false; }
        Send(Session, EKeys::RightMouseButton, IE_Pressed);
        return true;
    });
    Wait(TEXT("timed parry outside encounters"), [this, Run, RemoveTarget, Send](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Run->TargetCombat.IsValid() || Run->TargetCombat->GetPhase() != EFFCombatPhase::Stagger) { return false; }
        TestTrue(TEXT("Exploration guard is active"), Combat.IsGuarding());
        TestEqual(TEXT("A correctly timed parry takes no damage"), Combat.GetHealth(), Run->HealthBeforeGuard);
        RemoveTarget();
        Send(Session, EKeys::RightMouseButton, IE_Released);
        return true;
    });
    Wait(TEXT("settle before menu test"), [](AFFRegionSession&, UFFCombatComponent& Combat) { return Combat.IsIdle(); });
    Press(EKeys::H);
    Wait(TEXT("enter build menu"), [](AFFRegionSession& Session, auto&) { return Session.bBuilding; });
    Press(EKeys::LeftMouseButton);
    Press(EKeys::MiddleMouseButton);
    Press(EKeys::RightMouseButton);
    Wait(TEXT("menu suppresses exploration combat"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestTrue(TEXT("No attack or guard while building"), Combat.IsIdle() && Session.bBuilding);
        return true;
    });
    Press(EKeys::H);
    Wait(TEXT("prepare drawn dodge"), [](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        return !Session.bBuilding && Combat.IsIdle() && Combat.GetStamina() >= 35.f;
    });
    Wait(TEXT("hold guard before roll"), [Send](AFFRegionSession& Session, auto&)
    {
        Send(Session, EKeys::RightMouseButton, IE_Pressed);
        return true;
    });
    Wait(TEXT("guard then dodge"), [Send](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsGuarding()) { return false; }
        Send(Session, EKeys::SpaceBar, IE_Pressed);
        return true;
    });
    Wait(TEXT("drawn roll starts"), [Send](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsDodging()) { return false; }
        Send(Session, EKeys::SpaceBar, IE_Released);
        Send(Session, EKeys::RightMouseButton, IE_Released);
        return true;
    });
    Wait(TEXT("roll settles"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsIdle()) { return false; }
        TestTrue(TEXT("The sword remains drawn after dodge"), Session.bSwordDrawn && !Session.Sword->IsVisible());
        TestFalse(TEXT("Exploration never started a designated encounter"), Session.Mine->IsFighting());
        return true;
    });
    // Compare running into a light cut and a planted heavy thrust on clear ground.
    // Hold actual travel input through windup, contact and recovery; don't move the
    // capsule or sample an animation manually during either attack.
    struct FAttackTravelProbe
    {
        FVector Start = FVector::ZeroVector;
        FVector ActiveStart = FVector::ZeroVector;
        double IncomingSpeed = 0.;
        double FirstWindupSpeed = 0.;
        double MinActiveSpeed = TNumericLimits<double>::Max();
        double MaxActiveSpeed = 0.;
        double MaxRecoverySpeed = 0.;
        double ActiveDistance = 0.;
        bool bStarted = false;
        bool bActive = false;
        bool bRecovery = false;
    };
    for (const bool bHeavy : {false, true})
    {
        const auto Travel = MakeShared<FAttackTravelProbe>();
        const FKey Attack = bHeavy ? EKeys::MiddleMouseButton : EKeys::LeftMouseButton;
        Wait(TEXT("reset movement test in empty meadow"), [Send](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (!Combat.IsIdle()) { return false; }
            Combat.ResetCombat();
            Session.Player->GetCharacterMovement()->StopMovementImmediately();
            Session.Player->SetActorLocationAndRotation(FVector(1000., 0., 100.), FRotator(0., 90., 0.),
                false, nullptr, ETeleportType::TeleportPhysics);
            Session.PC->SetControlRotation(FRotator(0., 90., 0.));
            Send(Session, EKeys::W, IE_Pressed);
            return true;
        });
        Wait(TEXT("run into the attack"), [Travel, Send, Attack](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            const double Speed = Session.Player->GetVelocity().Size2D();
            if (!Combat.IsIdle() || !Session.Player->GetCharacterMovement()->IsMovingOnGround() || Speed < 450.) { return false; }
            Travel->Start = Session.Player->GetActorLocation();
            Travel->IncomingSpeed = Speed;
            Send(Session, Attack, IE_Pressed);
            return true;
        });
        Wait(TEXT("measure attack travel and recovery"), [this, Travel, Send, Attack, bHeavy](AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            const double Speed = Session.Player->GetVelocity().Size2D();
            const FVector Location = Session.Player->GetActorLocation();
            if (Combat.IsAttacking() && !Travel->bStarted)
            {
                Travel->bStarted = true;
                Travel->FirstWindupSpeed = Speed;
                TestEqual(TEXT("Requested attack selected"), Combat.IsHeavyAttack(), bHeavy);
                Send(Session, Attack, IE_Released);
            }
            if (Combat.GetPhase() == EFFCombatPhase::Active)
            {
                if (!Travel->bActive) { Travel->ActiveStart = Location; }
                Travel->bActive = true;
                Travel->MinActiveSpeed = FMath::Min(Travel->MinActiveSpeed, Speed);
                Travel->MaxActiveSpeed = FMath::Max(Travel->MaxActiveSpeed, Speed);
                Travel->ActiveDistance = FVector::Dist2D(Travel->ActiveStart, Location);
            }
            if (Combat.GetPhase() == EFFCombatPhase::Recovery)
            {
                Travel->bRecovery = true;
                Travel->MaxRecoverySpeed = FMath::Max(Travel->MaxRecoverySpeed, Speed);
            }
            if (!Travel->bStarted || !Combat.IsIdle() || Speed < 400.) { return false; }
            Send(Session, EKeys::W, IE_Released);
            AddInfo(FString::Printf(TEXT("%s attack travel: approach %.1f, entry %.1f, active %.1f–%.1f, recovery %.1f cm/s; contact travel %.1f cm; overall %.1f cm"),
                bHeavy ? TEXT("Heavy") : TEXT("Light"), Travel->IncomingSpeed, Travel->FirstWindupSpeed, Travel->MinActiveSpeed,
                Travel->MaxActiveSpeed, Travel->MaxRecoverySpeed, Travel->ActiveDistance, FVector::Dist2D(Travel->Start, Location)));
            TestTrue(TEXT("The attack retains approach momentum during entry"), Travel->FirstWindupSpeed > .5 * Travel->IncomingSpeed);
            TestTrue(TEXT("The full attack and recovery were observed"), Travel->bActive && Travel->bRecovery);
            if (bHeavy)
            {
                TestTrue(TEXT("Heavy attack brakes into a planted strike before the end of contact"),
                    Travel->MaxActiveSpeed < 150. && Travel->ActiveDistance < 15. && Travel->MinActiveSpeed < 30.);
            }
            else
            {
                TestTrue(TEXT("Light contact keeps moving with held input"), Travel->MinActiveSpeed > 80. && Travel->ActiveDistance > 5.);
            }
            TestTrue(TEXT("Held travel resumes during attack recovery"), Travel->MaxRecoverySpeed > 220.);
            Session.Player->GetCharacterMovement()->StopMovementImmediately();
            return true;
        });
    }
    AddCommand(new FFunctionLatentCommand([RemoveTarget]() { RemoveTarget(); return true; }));
    return true;
}

#endif
