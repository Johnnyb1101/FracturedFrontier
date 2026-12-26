#if WITH_DEV_AUTOMATION_TESTS && UE_BUILD_DEVELOPMENT

#include "Combat/FFCombatComponent.h"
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
        const FString Slot = TEXT("FF_Region_Boss_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FFRegionSave::FRecord Checkpoint;
        FFFInventory JourneyItems;
        FVector JourneyPosition = FVector::ZeroVector;
        FVector PausedEnemyPosition = FVector::ZeroVector;
        TWeakObjectPtr<ACharacter> FirstBoss;
        double JourneyClock = 0.;
        float JourneyStamina = 0.f;
        float BossHealth = 0.f;
        float PausedStamina = 0.f;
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

    Press(EKeys::M);
    Wait(TEXT("open practice from the trail"), [this, Run](AFFRegionSession& Session, auto&)
    {
        if (!Session.bPracticeMenu) { return false; }
        TestFalse(TEXT("Opening the menu starts no fight"), Session.Mine->IsFighting());
        TestEqual(TEXT("The practice menu defaults to iron"), Session.PracticeQuality, 1);
        Run->JourneyPosition = Session.Player->GetActorLocation();
        Run->JourneyClock = Session.Camp->Home.ClockSeconds;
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
        Run->FirstBoss = Session.Mine->BossActor();
        Run->BossHealth = Session.Mine->EnemyHealth();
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

    AddCommand(new FFunctionLatentCommand([Run]()
    {
        FFRegionSave::RemoveTemporary(Run->Slot);
        return true;
    }));
    return true;
}

#endif
