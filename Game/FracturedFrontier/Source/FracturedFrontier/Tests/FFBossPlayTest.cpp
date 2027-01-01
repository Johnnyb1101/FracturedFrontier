#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFCampPiece.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFBellCourt.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFBossPlayTest, "FracturedFrontier.Region.PlayableBoss",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFBossPlayTest::RunTest(const FString& Parameters)
{
    using FFRegionSave::EResult;
    using FFRegionSave::FRecord;
    using FCheck = TFunction<bool(AFFRegionSession&)>;
    using FProgress = FFFRegionProgress;

    const FString Map = TEXT("/Game/FracturedFrontier/Region/L_FFRegion");
    if (!AutomationOpenMap(Map, true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        const FString Slot = TEXT("FF_Region_Equipment_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FRecord Checkpoint;
        TWeakObjectPtr<AFFRegionSession> OldSession;
        int32 Ore = 0;
        int32 Timber = 0;
        int32 XPBeforeVictory = 0;
        double IntroStarted = 0.;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();
    const FVector Entry(FFBellCourt::CenterX, 3000., 98.);
    const FRotator IntoCourt(0., 90., 0.);

    auto SendKey = [](AFFRegionSession& Session, FKey Key, EInputEvent Event)
    {
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Pressed ? 1.f : 0.f));
    };
    auto Wait = [this, Run, SendKey](FString Description, FCheck Check, double Limit = 5.)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, SendKey, Description, Check, Limit, Start = -1.]() mutable
        {
            if (Run->bFailed) { return true; }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Session = World ? Cast<AFFRegionSession>(
                UGameplayStatics::GetActorOfClass(World, AFFRegionSession::StaticClass())) : nullptr;
            if (Session && Session->bReady && Session->PC.IsValid() && Session->Player.IsValid()
                && Session->State.IsValid() && Session->Camp && Session->Mine)
            {
                Session->Slot = Run->Slot;
                if (Check(*Session)) { return true; }
            }
            if (Start < 0.) { Start = FPlatformTime::Seconds(); }
            if (FPlatformTime::Seconds() - Start <= Limit) { return false; }
            if (Session && Session->PC.IsValid())
            {
                for (const FKey& Key : {EKeys::W, EKeys::S, EKeys::MiddleMouseButton}) { SendKey(*Session, Key, IE_Released); }
            }
            Run->bFailed = true;
            AddError(FString::Printf(TEXT("Boss timed out waiting for %s. Feedback: %s. Player HP: %.0f. Boss HP: %.0f"),
                *Description, Session ? *Session->Feedback : TEXT("session unavailable"),
                Session && Session->Mine ? Session->Mine->Health() : -1.f,
                Session && Session->Mine ? Session->Mine->EnemyHealth() : -1.f));
            return true;
        }));
    };
    auto Key = [this, Wait, SendKey](FKey Button, EInputEvent Event)
    {
        Wait(Button.ToString(), [Button, Event, SendKey](AFFRegionSession& Session)
        {
            SendKey(Session, Button, Event);
            return true;
        });
        AddCommand(new FWaitLatentCommand(.04f));
    };
    auto Press = [Key](FKey Button)
    {
        Key(Button, IE_Pressed);
        Key(Button, IE_Released);
    };
    auto Stand = [Wait](FVector Point, FRotator Facing)
    {
        Wait(TEXT("stand on stable ground"), [Point, Facing, bPlaced = false](AFFRegionSession& Session) mutable
        {
            auto* Movement = Session.Player->GetCharacterMovement();
            if (!bPlaced)
            {
                Movement->StopMovementImmediately();
                Session.Player->SetActorLocationAndRotation(Point, Facing, false, nullptr, ETeleportType::TeleportPhysics);
                Session.PC->SetControlRotation(Facing);
                bPlaced = true;
                return false;
            }
            return Movement->IsMovingOnGround();
        });
    };
    auto Walk = [Wait, Key](FKey Button, FString Description, FCheck Arrived)
    {
        Key(Button, IE_Pressed);
        Wait(MoveTemp(Description), MoveTemp(Arrived));
        Key(Button, IE_Released);
    };
    auto CheckControls = [this](AFFRegionSession& Session)
    {
        TestTrue(TEXT("The camera is back on the player"), Session.PC->GetViewTarget() == Session.Player.Get());
        TestFalse(TEXT("Movement is enabled"), Session.PC->IsMoveInputIgnored());
        TestFalse(TEXT("Camera input is enabled"), Session.PC->IsLookInputIgnored());
    };
    auto Challenge = [this, Run, Press, Wait](bool bSkipIntro)
    {
        Press(EKeys::F);
        Wait(TEXT("show the Bellbreaker intro"), [Run](AFFRegionSession& Session)
        {
            if (Session.BossScene != FProgress::SeenIntro) { return false; }
            Run->IntroStarted = Session.GetWorld()->GetTimeSeconds();
            return true;
        });
        if (bSkipIntro)
        {
            Press(EKeys::Enter);
            Wait(TEXT("skip the previously watched intro"), [this, Run](AFFRegionSession& Session)
            {
                if (Session.BossScene != 0) { return false; }
                TestTrue(TEXT("Enter ends the watched intro early"),
                    Session.GetWorld()->GetTimeSeconds() - Run->IntroStarted < 1.5);
                return true;
            });
        }
    };
    auto WaitForFight = [Wait, CheckControls]()
    {
        Wait(TEXT("start combat with restored controls"), [CheckControls](AFFRegionSession& Session)
        {
            if (Session.BossScene != 0 || !Session.Mine->IsBoss()) { return false; }
            CheckControls(Session);
            return true;
        });
    };
    auto RestartAndLoad = [this, Run, Map, Wait, Press, CheckControls](uint8 SeenScenes, bool bVictory)
    {
        Wait(TEXT("reopen the valley during a scene"), [Run, Map](AFFRegionSession& Session)
        {
            Run->OldSession = &Session;
            UGameplayStatics::OpenLevel(&Session, FName(*Map));
            return true;
        });
        Wait(TEXT("open a fresh session"), [Run](AFFRegionSession& Session)
        {
            return &Session != Run->OldSession.Get() && Session.WorldId != Run->Checkpoint.WorldId;
        }, 15.);
        Press(EKeys::L);
        Wait(TEXT("restore the committed journey"), [this, Run, SeenScenes, bVictory, CheckControls](AFFRegionSession& Session)
        {
            if (Session.WorldId != Run->Checkpoint.WorldId) { return false; }
            TestFalse(TEXT("A reopened journey has no running encounter"), Session.Mine->IsFighting());
            TestEqual(TEXT("A reopened journey has no running scene"), Session.BossScene, uint8(0));
            TestEqual(TEXT("Only completed scenes persist"), Session.Progress.SeenScenes, SeenScenes);
            TestEqual(TEXT("The journey restores the committed reward"), Session.Progress.bBellSeal, bVictory);
            TestTrue(TEXT("The journey restores the safe checkpoint"),
                FVector::Dist2D(Session.Player->GetActorLocation(), Run->Checkpoint.Position) < 15.);
            CheckControls(Session);
            return true;
        });
    };

    Stand(Entry, IntoCourt);
    Wait(TEXT("prepare a foreign primary checkpoint"), [this, Run](AFFRegionSession& Session)
    {
        FRecord Foreign;
        Foreign.WorldId = FGuid::NewGuid();
        Foreign.PlayerId = FGuid::NewGuid();
        Foreign.Position = Session.Player->GetActorLocation();
        Foreign.Yaw = Session.PC->GetControlRotation().Yaw;
        Foreign.Home = Session.Camp->Home;
        Foreign.Home.Owner = Foreign.PlayerId;
        Foreign.Home.Position = Foreign.Position;
        Run->Checkpoint = Foreign;
        Run->bFailed = !TestTrue(TEXT("Create another journey in the isolated slot"),
            FFRegionSave::Save(Run->Slot, Foreign) == EResult::Success);
        return true;
    });
    Press(EKeys::F);
    Wait(TEXT("refuse a challenge that cannot save an entry checkpoint"), [this, Run](AFFRegionSession& Session)
    {
        FRecord Existing;
        const bool bRefused = TestTrue(TEXT("Checkpoint failure leaves combat and the intro stopped"),
            !Session.Mine->IsFighting() && Session.BossScene == 0 && Session.Progress.SeenScenes == 0);
        const bool bPreserved = TestTrue(TEXT("Failed entry leaves the foreign journey readable and intact"),
            FFRegionSave::Load(Run->Slot, Existing) == EResult::Success && Existing.WorldId == Run->Checkpoint.WorldId
            && Existing.PlayerId == Run->Checkpoint.PlayerId && Existing.Position == Run->Checkpoint.Position);
        Run->bFailed = !bRefused || !bPreserved;
        FFRegionSave::RemoveTemporary(Run->Slot);
        return true;
    });

    Challenge(false);
    Press(EKeys::Enter);
    Wait(TEXT("verify that an unfinished intro cannot skip and has a safe checkpoint"), [this, Run](AFFRegionSession& Session)
    {
        TestEqual(TEXT("Enter does not skip the unseen intro"), Session.BossScene, FProgress::SeenIntro);
        Run->bFailed = !TestTrue(TEXT("The intro already has an entry checkpoint with no completed scene"),
            FFRegionSave::Load(Run->Slot, Run->Checkpoint) == EResult::Success
            && Run->Checkpoint.Progress.SeenScenes == 0 && !Run->Checkpoint.Progress.bBellSeal);
        return true;
    });
    RestartAndLoad(0, false);

    Stand(Entry, IntoCourt);
    Challenge(false);
    WaitForFight();
    Walk(EKeys::S, TEXT("walk out of the court to retreat"), [](AFFRegionSession& Session)
    {
        return !Session.Mine->IsFighting() && FFBellCourt::Outside(Session.Player->GetActorLocation());
    });
    Wait(TEXT("retreat without a reward"), [this, Run, CheckControls](AFFRegionSession& Session)
    {
        TestTrue(TEXT("Retreat keeps the watched intro and the undefeated court"),
            Session.Progress.SeenScenes == FProgress::SeenIntro && !Session.Progress.bBellSeal);
        CheckControls(Session);
        // Gathering is covered by the valley playtest. Prepare only the materials needed for a real death drop.
        auto& Items = Session.State->EditInventory();
        Run->bFailed = !TestTrue(TEXT("Gather recovery supplies with the starter sword"),
            Items.TryGather(0, Items.GetRevision()).IsEmpty() && Items.TryGather(2, Items.GetRevision()).IsEmpty()
            && Session.State->GetEquippedSwordId() == AFFPlayerState::StarterSwordId());
        Run->Ore = Items.GetCount(EFFItem::Ore);
        Run->Timber = Items.GetCount(EFFItem::Timber);
        return true;
    });

    Stand(Entry, IntoCourt);
    Challenge(true);
    WaitForFight();
    Wait(TEXT("die in combat and return to the meadow"), [this, Run, CheckControls](AFFRegionSession& Session)
    {
        const auto& Home = Session.Camp->Home;
        if (Home.Life != 2 || Home.Caches.Num() != 1 || !Session.Player->GetCharacterMovement()->IsMovingOnGround())
        {
            return false;
        }
        TestTrue(TEXT("Death restores health and returns home"), !Session.Mine->IsFighting()
            && Session.Player->GetActorLocation().X < 1100. && Session.Mine->Health() == 100.f);
        TestTrue(TEXT("Death keeps the recovery cache on the court floor"),
            !FFBellCourt::Outside(Home.Caches[0].Location) && Home.Caches[0].Location.Z == 0.);
        TestEqual(TEXT("The cache contains the gathered ore"), Home.Caches[0].Items[static_cast<int32>(EFFItem::Ore)], Run->Ore);
        TestEqual(TEXT("The cache contains the gathered timber"), Home.Caches[0].Items[static_cast<int32>(EFFItem::Timber)], Run->Timber);
        const auto& Items = Session.State->GetInventory();
        TestTrue(TEXT("The materials leave the pack and the starter sword stays equipped"),
            Items.GetCount(EFFItem::Ore) == 0 && Items.GetCount(EFFItem::Timber) == 0
            && Session.State->GetEquippedSwordId() == AFFPlayerState::StarterSwordId());
        CheckControls(Session);
        return true;
    }, 25.);

    Wait(TEXT("return to the court path"), [IntoCourt, bPlaced = false](AFFRegionSession& Session) mutable
    {
        if (!bPlaced)
        {
            // Match the camera boom's side offset, then walk the last part of the approach.
            const FVector Approach = Session.Camp->Home.Caches[0].Location + FVector(65., -450., 98.);
            Session.Player->SetActorLocationAndRotation(Approach, IntoCourt, false, nullptr, ETeleportType::TeleportPhysics);
            Session.PC->SetControlRotation(FRotator(-15., IntoCourt.Yaw, 0.));
            bPlaced = true;
            return false;
        }
        return Session.Player->GetCharacterMovement()->IsMovingOnGround();
    });
    Walk(EKeys::W, TEXT("walk to the cache before challenging the boss"), [](AFFRegionSession& Session)
    {
        AActor* Target = nullptr;
        if (Session.Player->FindInteractionTarget(Target) != EFFInteractionResult::Success) { return false; }
        const auto* Piece = Cast<AFFCampPiece>(Target);
        return Piece && Piece->GetKind() == EFFPiece::Cache;
    });
    Press(EKeys::E);
    Wait(TEXT("recover the supplies without another challenge"), [this, Run](AFFRegionSession& Session)
    {
        if (!Session.Camp->Home.Caches.IsEmpty()) { return false; }
        const auto& Items = Session.State->GetInventory();
        TestEqual(TEXT("Recover all the dropped ore"), Items.GetCount(EFFItem::Ore), Run->Ore);
        TestEqual(TEXT("Recover all the dropped timber"), Items.GetCount(EFFItem::Timber), Run->Timber);
        TestFalse(TEXT("Recovery does not activate combat"), Session.Mine->IsFighting());
        Run->XPBeforeVictory = Session.Progress.XPTenths(Session.Progress.Awards(Items, Session.Camp->Home));
        return true;
    });

    auto FightUntil = [this, Run, Wait, SendKey](uint8 Scene)
    {
        Wait(TEXT("punish committed swings with the starter sword"),
            [this, Run, Scene, SendKey, Held = FKey(), bAttackHeld = false, bSawWarning = false](AFFRegionSession& Session) mutable
        {
            auto Move = [&](FKey Direction)
            {
                if (Direction == Held) { return; }
                if (Held.IsValid()) { SendKey(Session, Held, IE_Released); }
                Held = Direction;
                if (Held.IsValid()) { SendKey(Session, Held, IE_Pressed); }
            };
            if (bAttackHeld)
            {
                SendKey(Session, EKeys::MiddleMouseButton, IE_Released);
                bAttackHeld = false;
            }
            if (Session.BossScene == Scene)
            {
                Move(FKey());
                if (Scene == FProgress::SeenDefeat)
                {
                    TestTrue(TEXT("The second phase warns of the floor shock"), bSawWarning);
                }
                return true;
            }
            if (!Session.Mine->IsBoss())
            {
                Move(FKey());
                AddError(TEXT("The starter sword attempt ended before the expected scene"));
                Run->bFailed = true;
                return true;
            }
            const int32 Parity = Session.Mine->HazardParity();
            bSawWarning |= Parity != INDEX_NONE;
            auto* Boss = Session.Mine->BossActor();
            auto* Opponent = Boss ? Boss->FindComponentByClass<UFFCombatComponent>() : nullptr;
            auto* PlayerCombat = Session.Player->FindComponentByClass<UFFCombatComponent>();
            if (!Opponent || !PlayerCombat || !PlayerCombat->IsIdle())
            {
                Move(FKey());
                return false;
            }

            const FVector Position = Session.Player->GetActorLocation();
            const FVector ToBoss = Boss->GetActorLocation() - Position;
            const double Distance = ToBoss.Size2D();
            const double CourtWest = FFBellCourt::CenterX - FFBellCourt::FloorHalfWidth;
            const int32 Lane = FMath::FloorToInt32((Position.X - CourtWest) / FFBellCourt::LaneWidth);
            if (Parity != INDEX_NONE && Lane >= 0 && Lane < 4 && Lane % 2 == Parity)
            {
                const double Middle = CourtWest + (Lane + .5) * FFBellCourt::LaneWidth;
                const bool bEast = Lane == 0 || (Lane != 3 && Position.X >= Middle);
                Session.PC->SetControlRotation(FRotator(0., bEast ? 0. : 180., 0.));
                Move(EKeys::W);
                return false;
            }

            Session.PC->SetControlRotation(FRotator(0., ToBoss.Rotation().Yaw, 0.));
            const EFFCombatPhase Phase = Opponent->GetPhase();
            if (Phase == EFFCombatPhase::Windup || Phase == EFFCombatPhase::Active)
            {
                Move(Distance < 225. ? EKeys::S : FKey());
                return false;
            }
            const bool bOpening = Phase == EFFCombatPhase::Recovery && Opponent->IsHeavyAttack()
                && Opponent->GetPhaseProgress() < .55f && Parity == INDEX_NONE;
            if (!bOpening || PlayerCombat->GetStamina() < PlayerCombat->GetAttackCost(true))
            {
                // Close again after each swing. Backing up for the entire combo
                // would eventually step over the retreat line behind the entry.
                Move(Distance > 122. ? EKeys::W : FKey());
                return false;
            }
            if (Distance > 153.)
            {
                Move(EKeys::W);
                return false;
            }
            Move(FKey());
            SendKey(Session, EKeys::MiddleMouseButton, IE_Pressed);
            bAttackHeld = true;
            return false;
        }, 45.);
    };

    Stand(Entry, IntoCourt);
    Challenge(true);
    WaitForFight();
    FightUntil(FProgress::SeenTransition);
    Wait(TEXT("check the fracture boundary before restarting"), [this, Run](AFFRegionSession& Session)
    {
        const auto* Boss = Session.Mine->BossActor();
        const auto* Combat = Boss ? Boss->FindComponentByClass<UFFCombatComponent>() : nullptr;
        TestTrue(TEXT("The first phase stops at half health"),
            Combat && Session.Mine->AwaitingTransition() && Combat->GetHealth() == Combat->GetMaxHealth() * .5f);
        Run->bFailed = !TestTrue(TEXT("The safe checkpoint holds the finished intro before the transition"),
            FFRegionSave::Load(Run->Slot, Run->Checkpoint) == EResult::Success
            && Run->Checkpoint.Progress.SeenScenes == FProgress::SeenIntro && !Run->Checkpoint.Progress.bBellSeal);
        return true;
    });
    RestartAndLoad(FProgress::SeenIntro, false);

    Stand(Entry, IntoCourt);
    Challenge(true);
    WaitForFight();
    FightUntil(FProgress::SeenTransition);
    Wait(TEXT("finish the fracture scene and enter phase two"), [CheckControls](AFFRegionSession& Session)
    {
        if (Session.BossScene != 0 || !Session.Mine->IsSecondPhase()) { return false; }
        CheckControls(Session);
        return true;
    });
    FightUntil(FProgress::SeenDefeat);
    Wait(TEXT("verify that victory was saved before the defeat scene"), [this, Run](AFFRegionSession&)
    {
        Run->bFailed = !TestTrue(TEXT("The victory checkpoint already holds the Bell Seal"),
            FFRegionSave::Load(Run->Slot, Run->Checkpoint) == EResult::Success && Run->Checkpoint.Progress.bBellSeal);
        const auto& Saved = Run->Checkpoint;
        const uint16 Awards = Saved.Progress.Awards(Saved.Inventory, Saved.Home);
        TestEqual(TEXT("The reward grants 100 XP once with ordinary gear"),
            Saved.Progress.XPTenths(Awards) - Run->XPBeforeVictory, 1000);
        TestEqual(TEXT("The win retains the two-point limit"), Saved.Progress.AvailablePoints(Awards), FProgress::PointLimit);
        TestTrue(TEXT("The win leaves the mine, specialties and night gathering optional"), !Saved.Home.bMineCleared
            && !Saved.Home.bFieldActive && Saved.Progress.Choices == 0 && !Saved.Progress.bReadText
            && !Saved.Inventory.IsClaimed(5) && Saved.Inventory.GetQuality() == 0);
        return true;
    });
    RestartAndLoad(FProgress::SeenIntro | FProgress::SeenTransition, true);

    Stand(Entry, IntoCourt);
    Press(EKeys::F);
    Wait(TEXT("keep the boss defeated after reload"), [this, Run, CheckControls](AFFRegionSession& Session)
    {
        TestTrue(TEXT("The cleared court does not begin another encounter or scene"),
            Session.Progress.bBellSeal && !Session.Mine->IsFighting() && Session.BossScene == 0);
        const uint16 Awards = Session.Progress.Awards(Session.State->GetInventory(), Session.Camp->Home);
        TestEqual(TEXT("Loading and challenging again grant no extra XP"),
            Session.Progress.XPTenths(Awards), Run->XPBeforeVictory + 1000);
        CheckControls(Session);
        return true;
    });
    Walk(EKeys::W, TEXT("walk again after loading the win"), [Entry](AFFRegionSession& Session)
    {
        return Session.Player->GetActorLocation().Y > Entry.Y + 120.;
    });

    AddCommand(new FFunctionLatentCommand([Run]()
    {
        FFRegionSave::RemoveTemporary(Run->Slot);
        return true;
    }));
    return true;
}

#endif
