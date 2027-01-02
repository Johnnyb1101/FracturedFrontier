#if WITH_DEV_AUTOMATION_TESTS && UE_BUILD_DEVELOPMENT

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelPresentation.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFPracticePlayTest, "FracturedFrontier.Region.PlayablePractice",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFPracticePlayTest::RunTest(const FString& Parameters)
{
    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/Region/L_FFRegion"), true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    using FFRegionSave::EResult;
    using FProgress = FFFRegionProgress;
    using FCheck = TFunction<bool(AFFRegionSession&, UFFCombatComponent&)>;
    struct FRun
    {
        const FString Slot = TEXT("FF_Region_Pack_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FFRegionSave::FRecord Checkpoint;
        FFFInventory JourneyItems;
        FVector JourneyPosition = FVector::ZeroVector;
        FVector PausedEnemyPosition = FVector::ZeroVector;
        TWeakObjectPtr<ACharacter> FirstBoss;
        double JourneyClock = 0.;
        float JourneyStamina = 0.f;
        float BossHealth = 0.f;
        float PausedStamina = 0.f;
        double ShieldSampleTime = 0.;
        FVector CarryWrist, CarryElbow, GuardWrist, GuardElbow;
        FVector GuardSwordHand;
        FVector CarryLeftFoot, CarryRightFoot, CarryActor;
        FQuat CarrySpine;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();
    auto Wait = [this, Run](const FString& Description, FCheck Check)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, Description, Check, Start = -1.]() mutable
        {
            if (Run->bFailed) { return true; }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Session = World ? Cast<AFFRegionSession>(
                UGameplayStatics::GetActorOfClass(World, AFFRegionSession::StaticClass())) : nullptr;
            if (Session && Session->bReady && Session->PC.IsValid() && Session->Player.IsValid()
                && Session->State.IsValid() && Session->Camp && Session->Mine)
            {
                auto* Combat = Session->Player->FindComponentByClass<UFFCombatComponent>();
                if (Combat && Check(*Session, *Combat)) { return true; }
            }
            if (Start < 0.) { Start = FPlatformTime::Seconds(); }
            if (FPlatformTime::Seconds() - Start > 5.)
            {
                Run->bFailed = true;
                AddError(FString::Printf(TEXT("Practice timed out waiting for %s. Feedback: %s"),
                    *Description, Session ? *Session->Feedback : TEXT("session unavailable")));
            }
            return Run->bFailed;
        }));
    };
    auto Press = [this, Wait](FKey Key)
    {
        for (const EInputEvent Event : {IE_Pressed, IE_Released})
        {
            Wait(Key.ToString(), [Key, Event](AFFRegionSession& Session, auto&)
            {
                Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Pressed ? 1.f : 0.f));
                // A real release plus a key flush in the same frame must still act only once.
                if (Event == IE_Released && (Key == EKeys::M || Key == EKeys::Three))
                {
                    Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, 0.f));
                }
                return true;
            });
            AddCommand(new FWaitLatentCommand(.04f));
        }
    };
    auto PositionPlayer = [](AFFRegionSession& Session, const FVector& Position)
    {
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.Player->SetActorLocationAndRotation(
            Position, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
    };
    auto SameProgress = [](const FProgress& A, const FProgress& B)
    {
        return A.bBellSeal == B.bBellSeal && A.SeenScenes == B.SeenScenes
            && A.Choices == B.Choices && A.RestedAwards == B.RestedAwards && A.bReadText == B.bReadText;
    };

    Wait(TEXT("settle at the valley entrance"), [Run](AFFRegionSession& Session, auto&)
    {
        Session.Slot = Run->Slot;
        if (!Session.Player->GetCharacterMovement()->IsMovingOnGround()
            || !Session.IsSafePosition(Session.Player->GetActorLocation())) { return false; }
        Session.PC->SetControlRotation(FRotator(0., 72., 0.));
        return true;
    });
    Press(EKeys::R);
    Wait(TEXT("refuse drawing without equipment"), [this](AFFRegionSession& Session, auto&)
    {
        TestFalse(TEXT("An unequipped sword cannot be drawn"), Session.bSwordDrawn);
        TestNull(TEXT("No hand presentation without equipment"), Session.Player->FindComponentByClass<UFFDuelPresentation>());
        return true;
    });
    Wait(TEXT("record a checkpoint for a journey which has cleared the court"),
        [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
        auto& Items = Session.State->EditInventory();
        for (const int32 Site : {0, 1, 2})
        {
            if (!TestTrue(TEXT("Gather starter materials"), Items.TryGather(Site, Items.GetRevision()).IsEmpty()))
            {
                Run->bFailed = true;
                return true;
            }
        }
        if (!TestTrue(TEXT("Forge and equip the journey sword"),
            Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
            && Items.TryEquip(Items.GetRevision()).IsEmpty()))
        {
            Run->bFailed = true;
            return true;
        }
        Session.Progress.bBellSeal = true;
        Session.Progress.SeenScenes = FProgress::SeenIntro | FProgress::SeenTransition;
        Session.Progress.Choices = FProgress::Reserve | FProgress::Resolve;
        Session.Progress.RestedAwards = FProgress::Bell;
        Session.UpdatePreparation();
        Combat.ResetCombat(78.f);
        const bool bSaved = Session.Save(false);
        Run->bFailed = !TestTrue(FString::Printf(TEXT("Write the isolated checkpoint (%s)"), *Session.Feedback), bSaved)
            || !TestTrue(TEXT("Read the isolated checkpoint"),
                FFRegionSave::Load(Run->Slot, Run->Checkpoint) == EResult::Success);
        if (!Run->bFailed)
        {
            // The live journey differs from the saved one, so an unintended save or load is observable.
            Items.WearSword();
            Run->JourneyItems = Items;
            Combat.ResetCombat(57.f);
            Combat.DrainSprintStamina(2.f);
            Run->JourneyStamina = Combat.GetStamina();
        }
        return true;
    });

    const FName IronSwordId(TEXT("Item.Sword.Iron"));
    Press(EKeys::R);
    Wait(TEXT("draw equipped journey sword"), [this, Run, IronSwordId](AFFRegionSession& Session, auto&)
    {
        auto* Visual = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        if (!Session.bSwordDrawn || !Visual || Session.Sword->IsVisible()) { return false; }
        TestTrue(TEXT("Drawing does not change the inventory"), Session.State->GetInventory() == Run->JourneyItems);
        const FFFEquipmentView Drawn = Session.GetEquipmentView();
        TestTrue(TEXT("Drawing leaves main-hand slot 1 active"), Drawn.bDrawn && Drawn.ActiveMain == EFFQuickSlot::Main1);
        TestEqual(TEXT("Drawing preserves the slot 1 assignment"), Drawn.Bindings[0], IronSwordId);
        TestFalse(TEXT("Exploration carries no practice buckler"), Visual->HasPlayerBuckler());
        TArray<UFFDuelPresentation*> Presentations;
        Session.Player->GetComponents(Presentations);
        TestEqual(TEXT("Exactly one hand presentation"), Presentations.Num(), 1);
        return true;
    });
    Press(EKeys::R);
    Wait(TEXT("sheathe equipped journey sword"), [this, Run, IronSwordId](AFFRegionSession& Session, auto&)
    {
        if (Session.bSwordDrawn || !Session.Sword->IsVisible()) { return false; }
        TestNull(TEXT("Sheathing removes hand presentation"), Session.Player->FindComponentByClass<UFFDuelPresentation>());
        TestTrue(TEXT("Sheathing does not unequip the sword"), Session.State->GetInventory() == Run->JourneyItems);
        const FFFEquipmentView Sheathed = Session.GetEquipmentView();
        TestTrue(TEXT("Sheathing leaves main-hand slot 1 active"),
            !Sheathed.bDrawn && Sheathed.ActiveMain == EFFQuickSlot::Main1);
        TestEqual(TEXT("Sheathing preserves the slot 1 assignment"), Sheathed.Bindings[0], IronSwordId);
        return true;
    });
    Press(EKeys::R);
    Wait(TEXT("redraw before practice"), [](AFFRegionSession& Session, auto&)
    {
        return Session.bSwordDrawn && Session.Player->FindComponentByClass<UFFDuelPresentation>() && !Session.Sword->IsVisible();
    });
    // Exercise the evaluated character, not just the source pose. Walk/run
    // with the journey sword in a safe area before entering practice.
    struct FTravelProbe
    {
        FTransform Start;
        double SampleStart = -1.;
        double LeanSum = 0.;
        int32 Samples = 0;
        double RunLean = 0.;
        double SprintLean = 0.;
    };
    const auto Travel = MakeShared<FTravelProbe>();
    Wait(TEXT("begin drawn sword travel"), [Travel](AFFRegionSession& Session, auto&)
    {
        if (!Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
        Travel->Start = Session.Player->GetActorTransform();
        auto* Mesh = Session.Player->GetMesh();
        Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        Mesh->bEnableUpdateRateOptimizations = false;
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Pressed, 1.f));
        return true;
    });
    for (const bool bSprint : {false, true})
    {
        Wait(bSprint ? TEXT("sample actual drawn sprint") : TEXT("sample actual drawn run"),
            [this, Travel, bSprint](AFFRegionSession& Session, auto&)
        {
            const FVector Velocity = Session.Player->GetVelocity();
            if (Velocity.Size2D() < (bSprint ? 700. : 450.)
                || FVector::DotProduct(Velocity.GetSafeNormal2D(), Session.Player->GetActorForwardVector()) < .96)
            {
                return false;
            }
            const auto* Mesh = Session.Player->GetMesh();
            const FVector Spine = Mesh->GetSocketTransform(TEXT("spine_04"), RTS_Component).GetLocation()
                - Mesh->GetSocketTransform(TEXT("pelvis"), RTS_Component).GetLocation();
            const double Lean = FMath::RadiansToDegrees(FMath::Atan2(Spine.Y, Spine.Z));
            const double Now = Session.GetWorld()->GetTimeSeconds();
            if (Travel->SampleStart < 0.) { Travel->SampleStart = Now; }
            Travel->LeanSum += Lean;
            ++Travel->Samples;
            if (Now - Travel->SampleStart < .45) { return false; }
            const double Average = Travel->LeanSum / Travel->Samples;
            if (bSprint) { Travel->SprintLean = Average; }
            else
            {
                Travel->RunLean = Average;
                Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftShift, IE_Pressed, 1.f));
            }
            Travel->SampleStart = -1.;
            Travel->LeanSum = 0.;
            Travel->Samples = 0;
            return true;
        });
    }
    Wait(TEXT("check actual forward lean and settle"), [this, Travel](AFFRegionSession& Session, auto&)
    {
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Released, 0.f));
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftShift, IE_Released, 0.f));
        AddInfo(FString::Printf(TEXT("Drawn travel live pelvis to chest lean: run %.2f deg, sprint %.2f deg"),
            Travel->RunLean, Travel->SprintLean));
        TestTrue(TEXT("Actual running torso leans forward"), Travel->RunLean > 2.);
        TestTrue(TEXT("Actual sprint leans farther forward than running"), Travel->SprintLean > Travel->RunLean + 1.);
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.Player->SetActorTransform(Travel->Start, false, nullptr, ETeleportType::TeleportPhysics);
        return true;
    });
    Press(EKeys::M);
    Wait(TEXT("open practice from the trail"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.bPracticeMenu) { return false; }
        TestFalse(TEXT("Opening the menu starts no fight"), Session.Mine->IsFighting());
        TestEqual(TEXT("The practice menu defaults to iron"), Session.PracticeQuality, 1);
        TestTrue(TEXT("The practice menu defaults to the buckler"), Session.bPracticeBuckler);
        Run->JourneyPosition = Session.Player->GetActorLocation();
        Run->JourneyClock = Session.Camp->Home.ClockSeconds;
        Run->JourneyStamina = Combat.GetStamina();
        return true;
    });
    for (const int32 Quality : {2, 0, 1})
    {
        Press(EKeys::Three);
        Wait(TEXT("cycle the practice sword"), [Quality](AFFRegionSession& Session, auto&)
        {
            return Session.bPracticeMenu && Session.PracticeQuality == Quality;
        });
    }

    Press(EKeys::Two);
    Wait(TEXT("fight the already-cleared Bellbreaker directly"), [this, Run](AFFRegionSession& Session, auto&)
    {
        if (Session.bPracticeMenu || !Session.bPracticing || !Session.Mine->IsBoss()) { return false; }
        TestEqual(TEXT("The practice boss skips the intro"), Session.BossScene, uint8(0));
        TestEqual(TEXT("The practice fighter has an iron sword"), Session.Mine->GetCombatInventory().GetQuality(), 1);
        const auto* Presentation = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        TestTrue(TEXT("The practice fighter spawns with a buckler"), Presentation && Presentation->HasPlayerBuckler());
        const auto Parts = Session.Player->GetComponentsByTag(USceneComponent::StaticClass(), TEXT("FFPracticeBuckler"));
        if (TestEqual(TEXT("Only one buckler is created"), Parts.Num(), 1))
        {
            const auto* Shield = CastChecked<USceneComponent>(Parts[0]);
            TestTrue(TEXT("Buckler follows the left hand"), Shield->GetAttachParent() == Session.Player->GetMesh()
                && Shield->GetAttachSocketName() == FName(TEXT("hand_l")));
        }
        Run->FirstBoss = Session.Mine->BossActor();
        Run->BossHealth = Session.Mine->EnemyHealth();
        auto* Mesh = Session.Player->GetMesh();
        Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        Mesh->bEnableUpdateRateOptimizations = false;
        Run->ShieldSampleTime = Session.GetWorld()->GetTimeSeconds();
        return true;
    });
    const auto Bone = [](AFFRegionSession& Session, const TCHAR* Name)
    {
        return Session.Player->GetMesh()->GetSocketTransform(FName(Name), RTS_Component).GetLocation();
    };
    Wait(TEXT("sample the live carry"), [Run, Bone](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsIdle() || Session.GetWorld()->GetTimeSeconds() - Run->ShieldSampleTime < .20) { return false; }
        Run->CarryWrist = Bone(Session, TEXT("hand_l"));
        Run->CarryElbow = Bone(Session, TEXT("lowerarm_l"));
        Run->CarryLeftFoot = Bone(Session, TEXT("foot_l"));
        Run->CarryRightFoot = Bone(Session, TEXT("foot_r"));
        Run->CarryActor = Session.Player->GetActorLocation();
        Run->CarrySpine = Session.Player->GetMesh()->GetSocketTransform(TEXT("spine_03"), RTS_Component).GetRotation();
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::RightMouseButton, IE_Pressed, 1.f));
        Run->ShieldSampleTime = Session.GetWorld()->GetTimeSeconds();
        return true;
    });
    Wait(TEXT("sample the live raised buckler"), [this, Run, Bone](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Combat.IsGuarding() || Session.GetWorld()->GetTimeSeconds() - Run->ShieldSampleTime < .20) { return false; }
        Run->GuardWrist = Bone(Session, TEXT("hand_l"));
        Run->GuardElbow = Bone(Session, TEXT("lowerarm_l"));
        Run->GuardSwordHand = Bone(Session, TEXT("hand_r"));
        const FVector LeftFoot = Bone(Session, TEXT("foot_l")), RightFoot = Bone(Session, TEXT("foot_r"));
        const FQuat Spine = Session.Player->GetMesh()->GetSocketTransform(TEXT("spine_03"), RTS_Component).GetRotation();
        const FVector Lean = (Spine * Run->CarrySpine.Inverse()).RotateVector(FVector::UpVector);
        AddInfo(FString::Printf(TEXT("Live brace left shoe drift %.2f cm, right shoe offset %s, forward lean %.2f deg, capsule drift %.2f cm"),
            FVector::Distance(LeftFoot, Run->CarryLeftFoot), *(RightFoot - Run->CarryRightFoot).ToString(),
            FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Lean.Y, -1., 1.))),
            FVector::Distance(Session.Player->GetActorLocation(), Run->CarryActor)));
        TestTrue(TEXT("Actual guard leans forward"), Lean.Y > .12 && Lean.Z > .95);
        TestTrue(TEXT("Actual left foot stays planted"), FVector::Distance(LeftFoot, Run->CarryLeftFoot) < 2.);
        TestTrue(TEXT("Actual right foot steps back and lands"), Run->CarryRightFoot.Y - RightFoot.Y > 15.
            && FMath::Abs(RightFoot.Z - Run->CarryRightFoot.Z) < 2.);
        TestTrue(TEXT("Brace does not move the collision capsule"), FVector::Distance(
            Session.Player->GetActorLocation(), Run->CarryActor) < .5);
        AddInfo(FString::Printf(TEXT("Live buckler carry wrist %s elbow %s, guard wrist %s elbow %s, motion %.2f / %.2f cm"),
            *Run->CarryWrist.ToString(), *Run->CarryElbow.ToString(), *Run->GuardWrist.ToString(), *Run->GuardElbow.ToString(),
            FVector::Distance(Run->CarryWrist, Run->GuardWrist), FVector::Distance(Run->CarryElbow, Run->GuardElbow)));
        TestTrue(TEXT("Actual gameplay shield rises more than 40 cm from low carry to high guard"),
            Run->GuardWrist.Z - Run->CarryWrist.Z > 40.);
        TestTrue(TEXT("Actual gameplay guard moves the whole arm"),
            FVector::Distance(Run->CarryWrist, Run->GuardWrist) > 45.
            && FVector::Distance(Run->CarryElbow, Run->GuardElbow) > 12.);
        const FVector Shoulder = Bone(Session, TEXT("upperarm_l"));
        TestTrue(TEXT("Actual guard is raised across the chest rather than extended forward"),
            Run->GuardWrist.Y - Shoulder.Y > 15. && Run->GuardWrist.Y - Shoulder.Y < 26.
            && Shoulder.X - Run->GuardWrist.X > 13.
            && Run->GuardElbow.X - Run->GuardWrist.X > 19.
            && FMath::Abs(Run->GuardWrist.Y - Run->GuardElbow.Y) < 9.);
        const auto Shields = Session.Player->GetComponentsByTag(USceneComponent::StaticClass(), TEXT("FFPracticeBuckler"));
        if (TestEqual(TEXT("A single buckler is present for the orientation check"), Shields.Num(), 1))
        {
            const auto* Shield = CastChecked<USceneComponent>(Shields[0]);
            const FVector Face = Session.Player->GetMesh()->GetComponentTransform().InverseTransformVectorNoScale(
                Shield->GetUpVector());
            AddInfo(FString::Printf(TEXT("Live guard forearm crossing %s, shield face %s"),
                *(Run->GuardWrist - Run->GuardElbow).ToString(), *Face.ToString()));
            TestTrue(TEXT("Actual shield face is upright towards the opponent"), Face.Y > .90 && FMath::Abs(Face.Z) < .30);
        }
        // Deliver an already-resolved visual contact. Native real-contact timing
        // is tested separately; this check observes the evaluated skeletal mesh.
        const FVector Origin = Session.Player->GetActorLocation();
        Combat.OnSwordContact.Broadcast(EFFCombatResult::Blocked, {Origin + FVector(0., 0., 40.), Origin, Origin});
        Run->ShieldSampleTime = Session.GetWorld()->GetTimeSeconds();
        return true;
    });
    Wait(TEXT("sample the live block recoil"), [this, Run, Bone](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        const auto* Visual = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        if (!Visual || Visual->BucklerReactionAge < .075f) { return false; }
        const FVector Wrist = Bone(Session, TEXT("hand_l")), Elbow = Bone(Session, TEXT("lowerarm_l"));
        AddInfo(FString::Printf(TEXT("Live block wrist %s elbow %s, motion %.2f / %.2f cm, sword drift %.2f cm"),
            *Wrist.ToString(), *Elbow.ToString(), FVector::Distance(Wrist, Run->GuardWrist),
            FVector::Distance(Elbow, Run->GuardElbow), FVector::Distance(Bone(Session, TEXT("hand_r")), Run->GuardSwordHand)));
        TestTrue(TEXT("Actual block recoils visibly without sweeping sideways"), Run->GuardWrist.Y - Wrist.Y > 7.
            && FMath::Abs(Wrist.X - Run->GuardWrist.X) < 5.);
        return true;
    });
    Wait(TEXT("settle and trigger a live parry response"), [Run, Bone](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        const auto* Visual = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        if (!Combat.IsGuarding() || !Visual || Visual->BucklerReactionAge < .26f) { return false; }
        Run->GuardWrist = Bone(Session, TEXT("hand_l"));
        Run->GuardElbow = Bone(Session, TEXT("lowerarm_l"));
        Run->GuardSwordHand = Bone(Session, TEXT("hand_r"));
        const FVector Origin = Session.Player->GetActorLocation();
        Combat.OnSwordContact.Broadcast(EFFCombatResult::Parried, {Origin + FVector(0., 0., 40.), Origin, Origin});
        Run->ShieldSampleTime = Session.GetWorld()->GetTimeSeconds();
        return true;
    });
    Wait(TEXT("sample the live buckler deflection"), [this, Run, Bone](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        const auto* Visual = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        if (!Visual || Visual->BucklerReactionAge < .13f) { return false; }
        const FVector Wrist = Bone(Session, TEXT("hand_l")), Elbow = Bone(Session, TEXT("lowerarm_l"));
        AddInfo(FString::Printf(TEXT("Live parry wrist %s elbow %s, motion %.2f / %.2f cm, sword drift %.2f cm"),
            *Wrist.ToString(), *Elbow.ToString(), FVector::Distance(Wrist, Run->GuardWrist),
            FVector::Distance(Elbow, Run->GuardElbow), FVector::Distance(Bone(Session, TEXT("hand_r")), Run->GuardSwordHand)));
        TestTrue(TEXT("Actual gameplay parry sweeps 29 cm or more outward"),
            Wrist.X - Run->GuardWrist.X > 29.);
        TestTrue(TEXT("Actual gameplay parry moves the elbow as well"),
            FVector::Distance(Elbow, Run->GuardElbow) > 14.);
        TestTrue(TEXT("Sword stays prepared through the parry"), FVector::Distance(
            Bone(Session, TEXT("hand_r")), Run->GuardSwordHand) < 2.);
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::RightMouseButton, IE_Released, 0.f));
        return true;
    });
    Press(EKeys::M);
    Wait(TEXT("pause and set partially depleted practice vitals"),
        [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.bPracticeMenu) { return false; }
        Combat.ResetCombat(31.f);
        Combat.DrainSprintStamina(1.f);
        Run->PausedStamina = Combat.GetStamina();
        TestTrue(TEXT("The paused fighter has stamina to restore"), Run->PausedStamina < Combat.GetMaxStamina());
        Run->PausedEnemyPosition = Session.Mine->EnemyLocation();
        return true;
    });
    AddCommand(new FWaitLatentCommand(.8f));
    Wait(TEXT("verify the paused round"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        TestEqual(TEXT("Paused combat keeps health"), Combat.GetHealth(), 31.f);
        TestEqual(TEXT("Paused combat keeps stamina"), Combat.GetStamina(), Run->PausedStamina);
        TestTrue(TEXT("Paused opponent holds position"), Session.Mine->EnemyLocation().Equals(Run->PausedEnemyPosition));
        TestEqual(TEXT("Practice freezes the journey clock"), Session.Camp->Home.ClockSeconds, Run->JourneyClock);
        return true;
    });
    Press(EKeys::Four);
    Wait(TEXT("restore practice vitals in the pause menu"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Combat.GetHealth() != Combat.GetMaxHealth() || Combat.GetStamina() != Combat.GetMaxStamina()) { return false; }
        TestTrue(TEXT("Restoring vitals keeps the menu open"), Session.bPracticeMenu);
        return true;
    });
    Press(EKeys::Seven);
    Wait(TEXT("remove the practice buckler"), [this](AFFRegionSession& Session, auto&)
    {
        if (!Session.bPracticeMenu || Session.bPracticeBuckler) { return false; }
        const auto* Presentation = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        TestTrue(TEXT("Sword-only loadout hides the buckler"), Presentation && !Presentation->HasPlayerBuckler());
        return true;
    });
    Press(EKeys::Seven);
    Wait(TEXT("restore the practice buckler"), [this](AFFRegionSession& Session, auto&)
    {
        if (!Session.bPracticeMenu || !Session.bPracticeBuckler) { return false; }
        const auto* Presentation = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        TestTrue(TEXT("Buckler can be re-equipped in the same round"), Presentation && Presentation->HasPlayerBuckler());
        return true;
    });
    Press(EKeys::M);
    Wait(TEXT("resume the same practice boss"), [this, Run](AFFRegionSession& Session, auto&)
    {
        if (Session.bPracticeMenu) { return false; }
        TestTrue(TEXT("Resuming keeps the current opponent"),
            Run->FirstBoss.IsValid() && Session.Mine->BossActor() == Run->FirstBoss.Get());
        return true;
    });
    Press(EKeys::M);
    Press(EKeys::Five);
    Wait(TEXT("restart the Bellbreaker round"), [this, Run](AFFRegionSession& Session, auto&)
    {
        if (Session.bPracticeMenu || !Session.Mine->IsBoss()) { return false; }
        TestTrue(TEXT("Restart supplies a fresh opponent"),
            !Run->FirstBoss.IsValid() || Session.Mine->BossActor() != Run->FirstBoss.Get());
        TestEqual(TEXT("The restarted opponent has full health"), Session.Mine->EnemyHealth(), Run->BossHealth);
        const auto* Presentation = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        TestTrue(TEXT("Restart equips the selected buckler again"), Presentation && Presentation->HasPlayerBuckler());
        TestEqual(TEXT("Restart skips the intro"), Session.BossScene, uint8(0));
        return true;
    });

    Wait(TEXT("prepare a phase-changing sword hit"), [PositionPlayer](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        PositionPlayer(Session, Session.Mine->EnemyLocation() - FVector(0., 138., 0.));
        Combat.SetDamageBonus(200.f);
        return true;
    });
    Press(EKeys::LeftMouseButton);
    Wait(TEXT("reach phase two without a scene or checkpoint"), [this](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.Mine->IsSecondPhase()) { return false; }
        TestEqual(TEXT("No journey scene at half health"), Session.BossScene, uint8(0));
        TestTrue(TEXT("Floor warnings are active"), Session.Mine->HazardParity() != INDEX_NONE);
        auto* Boss = Session.Mine->BossActor()->FindComponentByClass<UFFCombatComponent>();
        if (TestNotNull(TEXT("Phase two boss"), Boss))
        {
            Combat.ResetCombat(1.f);
            Boss->ShockFloor(Combat, 0.f);
            TestFalse(TEXT("A practice shock can still kill the player"), Combat.IsAlive());
        }
        return true;
    });
    Wait(TEXT("reopen practice after death"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (!Session.bPracticeMenu || Session.Mine->IsFighting()) { return false; }
        TestTrue(TEXT("Practice death leaves the journey intact"), Session.bPracticing && Combat.IsAlive()
            && Session.Camp->Home.Life == Run->Checkpoint.Home.Life && Session.Camp->Home.Caches.IsEmpty()
            && Session.State->GetInventory() == Run->JourneyItems && Session.Mine->HazardParity() == INDEX_NONE);
        return true;
    });
    Press(EKeys::Three);
    Press(EKeys::One);
    Wait(TEXT("switch to the Warden with the selected sword"),
        [this, PositionPlayer](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Session.bPracticeMenu || !Session.Mine->IsFighting() || Session.Mine->IsBoss()) { return false; }
        TestEqual(TEXT("The next round equips the tempered sword"), Session.Mine->GetCombatInventory().GetQuality(), 2);
        const FVector Warden = Session.Mine->EnemyLocation();
        PositionPlayer(Session, FVector(Warden.X - 138., Warden.Y, 96.));
        Combat.SetDamageBonus(200.f);
        return true;
    });
    Wait(TEXT("settle at striking range"), [](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        return Session.Player->GetCharacterMovement()->IsMovingOnGround() && Combat.IsIdle();
    });
    Press(EKeys::LeftMouseButton);
    Wait(TEXT("finish the practice Warden and return to the menu"), [this, Run](AFFRegionSession& Session, auto&)
    {
        if (!Session.bPracticeMenu || Session.Mine->IsFighting()) { return false; }
        TestTrue(TEXT("A practice win stays in practice"), Session.bPracticing);
        TestTrue(TEXT("The winning hit wears only the practice sword"),
            Session.Mine->GetCombatInventory().GetDurability() == Session.Mine->GetCombatInventory().GetMaxDurability() - 1
            && Session.State->GetInventory() == Run->JourneyItems);
        TestFalse(TEXT("A practice win leaves the journey mine uncleared"), Session.Camp->Home.bMineCleared);
        TestEqual(TEXT("The journey clock stays frozen through victory"), Session.Camp->Home.ClockSeconds, Run->JourneyClock);
        return true;
    });
    Press(EKeys::K);
    Press(EKeys::L);
    Press(EKeys::Six);
    Wait(TEXT("return to the original journey"), [this, Run, SameProgress](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        if (Session.bPracticeMenu || Session.bPracticing) { return false; }
        auto* Visual = Session.Player->FindComponentByClass<UFFDuelPresentation>();
        TestTrue(TEXT("Practice restores the drawn journey sword"), Session.bSwordDrawn && Visual && !Session.Sword->IsVisible());
        TestTrue(TEXT("The restored presentation has no practice buckler"), Visual && !Visual->HasPlayerBuckler());
        TestEqual(TEXT("No practice buckler leaks into the journey"),
            Session.Player->GetComponentsByTag(USceneComponent::StaticClass(), TEXT("FFPracticeBuckler")).Num(), 0);
        TestTrue(TEXT("Leaving practice restores the trail position"),
            Session.Player->GetActorLocation().Equals(Run->JourneyPosition, 1.));
        TestTrue(TEXT("Leaving practice restores the view"),
            Session.PC->GetViewTarget() == Session.Player.Get()
            && FMath::IsNearlyEqual(Session.PC->GetControlRotation().Yaw, 72., .1)
            && !Session.PC->IsMoveInputIgnored() && !Session.PC->IsLookInputIgnored());
        TestEqual(TEXT("Leaving practice restores the journey health"), Combat.GetHealth(), 57.f);
        TestEqual(TEXT("Leaving practice restores unspent stamina"), Combat.GetStamina(), Run->JourneyStamina);
        TestEqual(TEXT("Leaving practice restores the journey maximum health"), Combat.GetMaxHealth(), 115.f);
        TestTrue(TEXT("Leaving practice restores the worn journey sword"),
            Session.State->GetInventory() == Run->JourneyItems && Session.Mine->GetCombatInventory() == Run->JourneyItems);
        TestTrue(TEXT("Practice leaves journey progress and home intact"),
            SameProgress(Session.Progress, Run->Checkpoint.Progress) && !Session.Camp->Home.bMineCleared
            && Session.Camp->Home.Life == Run->Checkpoint.Home.Life && Session.Camp->Home.Caches.IsEmpty());
        TestTrue(TEXT("The journey clock resumes where it paused"),
            FMath::IsWithinInclusive(Session.Camp->Home.ClockSeconds, Run->JourneyClock,
                Run->JourneyClock + .2 + Session.GetWorld()->GetDeltaSeconds()));
        FFRegionSave::FRecord Saved;
        if (TestTrue(TEXT("The original journey checkpoint is still readable"),
            FFRegionSave::Load(Run->Slot, Saved) == EResult::Success))
        {
            TestTrue(TEXT("Practice preserves the original checkpoint"),
                Saved.WorldId == Run->Checkpoint.WorldId && Saved.PlayerId == Run->Checkpoint.PlayerId
                && Saved.Position == Run->Checkpoint.Position && Saved.Health == Run->Checkpoint.Health
                && Saved.Home.ClockSeconds == Run->Checkpoint.Home.ClockSeconds && Saved.Inventory == Run->Checkpoint.Inventory
                && SameProgress(Saved.Progress, Run->Checkpoint.Progress));
        }
        return true;
    });

    Wait(TEXT("gather herbs and an ember while the sword is drawn"), [this, IronSwordId](AFFRegionSession& Session, auto&)
    {
        auto& Items = Session.State->EditInventory();
        const FFFEquipmentView Before = Session.GetEquipmentView();
        TestTrue(TEXT("Herbs and an ember bring the pack to four stacks"),
            Items.TryGather(5, Items.GetRevision()).IsEmpty() && Items.TryGather(6, Items.GetRevision()).IsEmpty()
            && Items.GetSlots() == 4);
        const FFFEquipmentView Gathered = Session.GetEquipmentView();
        TestFalse(TEXT("A drag expires after gathering"),
            Session.TryAssignQuickSlot(EFFQuickSlot::Main3, IronSwordId, Before.Stamp).IsEmpty());
        const FFFEquipmentView After = Session.GetEquipmentView();
        TestTrue(TEXT("The stale assignment preserves inventory, bindings, stamp and readiness"),
            Gathered.Inventory == After.Inventory && Gathered.Stamp == After.Stamp
            && After.Bindings[0] == IronSwordId && After.Bindings[2].IsNone()
            && After.ActiveMain == EFFQuickSlot::Main1 && After.bDrawn);
        return true;
    });
    Wait(TEXT("clear the active quick slot"), [this](AFFRegionSession& Session, auto&)
    {
        const FFFEquipmentView Drawn = Session.GetEquipmentView();
        TestTrue(TEXT("The journey sword returns in active slot 1"),
            Drawn.bDrawn && Drawn.ActiveMain == EFFQuickSlot::Main1);
        TestTrue(TEXT("The active slot can be cleared while the sword is drawn"),
            Session.TryClearQuickSlot(EFFQuickSlot::Main1, Drawn.Stamp).IsEmpty());
        const FFFEquipmentView Returned = Session.GetEquipmentView();
        TestEqual(TEXT("The returned sword is the fifth pack stack"), Returned.Inventory.GetSlots(), 5);
        TestEqual(TEXT("The pack contains one returned sword"), Returned.Inventory.GetCount(EFFItem::Sword), 1);
        TestEqual(TEXT("Returning the sword preserves carried weight"),
            Returned.Inventory.GetWeight(), Drawn.Inventory.GetWeight());
        return true;
    });
    Wait(TEXT("unequip a drawn sword"), [this](AFFRegionSession& Session, auto&)
    {
        if (Session.State->GetInventory().IsEquipped()) { return false; }
        const FFFEquipmentView Cleared = Session.GetEquipmentView();
        TestFalse(TEXT("Clearing the active slot resets the view's draw state"), Cleared.bDrawn);
        TestTrue(TEXT("The cleared main-hand slot is empty and inactive"),
            Cleared.Bindings[0].IsNone() && Cleared.ActiveMain == EFFQuickSlot::None);
        TestFalse(TEXT("Unequipping resets readiness"), Session.bSwordDrawn);
        TestFalse(TEXT("Unequipping hides the back sword"), Session.Sword->IsVisible());
        TestNull(TEXT("Unequipping clears the hand sword"), Session.Player->FindComponentByClass<UFFDuelPresentation>());
        return true;
    });

    AddCommand(new FFunctionLatentCommand([Run]()
    {
        FFRegionSave::RemoveTemporary(Run->Slot);
        return true;
    }));
    return true;
}

#endif
