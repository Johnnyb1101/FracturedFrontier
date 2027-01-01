#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Components/BoxComponent.h"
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
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFMinePlayTest, "FracturedFrontier.Region.PlayableMine",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFMinePlayTest::RunTest(const FString& Parameters)
{
    const FString Map = TEXT("/Game/FracturedFrontier/Region/L_FFRegion");
    if (!AutomationOpenMap(Map, true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        const FString Slot = TEXT("FF_Region_Equipment_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString RecoverySlot = Slot.Replace(TEXT("FF_Region_Equipment"), TEXT("FF_Region_Equipment_Recovery"));
        TWeakObjectPtr<UBoxComponent> Blocker;
        TWeakObjectPtr<AFFRegionSession> FirstSession;
        FFRegionSave::FRecord Saved;
        float EnemyHealthBeforeSwing = 0.f;
        int32 DurabilityBeforeDeath = 0;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();
    constexpr int32 Ember = static_cast<int32>(EFFItem::Ember);

    using FCheck = TFunction<bool(AFFRegionSession&)>;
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
            if (Session && Session->bReady && Session->PC.IsValid() && Session->Player.IsValid()
                && Session->State.IsValid() && Session->Camp && Session->Mine)
            {
                Session->Slot = Run->Slot;
                if (Check(*Session))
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
                AddError(FString::Printf(TEXT("Mine timed out waiting for %s. Feedback: %s. Warden health: %.0f"),
                    *Description, Session ? *Session->Feedback : TEXT("session unavailable"),
                    Session && Session->Mine ? Session->Mine->EnemyHealth() : -1.f));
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
    auto PositionPlayer = [](AFFRegionSession& Session, const FVector& Point, double Pitch)
    {
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.Player->SetActorLocationAndRotation(
            Point, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
        Session.PC->SetControlRotation(FRotator(Pitch, 0., 0.));
    };
    auto Stand = [Wait, PositionPlayer](const FVector& Point)
    {
        Wait(TEXT("stand on the mine route"), [Point, PositionPlayer, bMoved = false](AFFRegionSession& Session) mutable
        {
            if (!bMoved)
            {
                PositionPlayer(Session, Point, 0.);
                bMoved = true;
                return false;
            }
            return Session.Player->GetCharacterMovement()->IsMovingOnGround();
        });
    };
    auto UsePiece = [Wait, PositionPlayer, Press](EFFPiece Piece)
    {
        Wait(FString::Printf(TEXT("aim at mine route piece %d"), static_cast<int32>(Piece)),
            [Piece, PositionPlayer, bMoved = false](AFFRegionSession& Session) mutable
        {
            for (TActorIterator<AFFCampPiece> It(Session.GetWorld()); It; ++It)
            {
                if (It->GetKind() != Piece || !It->OnUse.IsBound())
                {
                    continue;
                }
                if (!bMoved)
                {
                    // The camera sits 65 cm to the right of the pawn. Let its view settle.
                    PositionPlayer(Session, It->GetActorLocation() + FVector(-215., -65., 96.), -15.);
                    bMoved = true;
                    return false;
                }
                AActor* Target = nullptr;
                return Session.Player->FindInteractionTarget(Target) == EFFInteractionResult::Success && Target == *It;
            }
            return false;
        });
        Press(EKeys::E);
    };

    Wait(TEXT("prepare an iron sword and home anchor"), [this, Run](AFFRegionSession& Session)
    {
        Run->FirstSession = &Session;
        TestFalse(TEXT("The Warden starts undefeated"), Session.Camp->Home.bMineCleared);
        TestFalse(TEXT("The mine anchor starts dormant"), Session.Camp->Home.bFieldActive);

        // PlayableHome covers gathering, smithing and building through the controls.
        // Prepare that inventory and home here so this route can start with the mine.
        auto Items = Session.State->GetInventory();
        auto Home = Session.Camp->Home;
        for (const int32 SiteId : {0, 1, 2})
        {
            if (!TestTrue(TEXT("Prepare gathered materials"), Items.TryGather(SiteId, Items.GetRevision()).IsEmpty()))
            {
                Run->bFailed = true;
                return true;
            }
        }
        const bool bPrepared =
            Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
            && Items.TryEquip(Items.GetRevision()).IsEmpty()
            && Home.TryBuild(Items, EFFPiece::Foundation, FVector(0., 975., 0.), Items.GetRevision()).IsEmpty()
            && Home.TryBuild(Items, EFFPiece::Anchor, FVector(0., 1500., 0.), Items.GetRevision()).IsEmpty()
            // Repeat a fight directly on a previous drop. Its interaction box must not block sword sweeps.
            && Home.TryDeath(Items, 1, FVector(5220., 0., 0.)).IsEmpty()
            && Home.Caches.Num() == 1 && Home.Caches[0].Items[0] == 1
            && Session.Camp->Restore(Home);
        Run->bFailed = !TestTrue(TEXT("Prepare a forged, equipped sword and a supported home anchor"), bPrepared);
        if (bPrepared)
        {
            Session.State->EditInventory() = Items;
        }
        return true;
    });

    UsePiece(EFFPiece::FieldAnchor);
    Wait(TEXT("deny a claim while the Warden lives"), [this](AFFRegionSession& Session)
    {
        const auto& Home = Session.Camp->Home;
        TestFalse(TEXT("An uncleared mine cannot activate the outpost"), Home.Has(EFFPiece::FieldAnchor));
        TestEqual(TEXT("An uncleared mine has no ember reward"), Home.MineStored[Ember], 0);
        return true;
    });
    Stand(FVector(5220., 0., 96.));
    Press(EKeys::F);
    Wait(TEXT("challenge the Warden"), [](AFFRegionSession& Session)
    {
        return Session.Mine->IsFighting() && Session.Mine->EnemyHealth() > 0.f;
    });
    Press(EKeys::K);
    Wait(TEXT("reject a save during the encounter"), [this, Run](AFFRegionSession& Session)
    {
        FFRegionSave::FRecord Record;
        TestTrue(TEXT("The Warden encounter is still active"), Session.Mine->IsFighting());
        TestTrue(TEXT("Combat cannot create a checkpoint"), FFRegionSave::Load(Run->Slot, Record) == FFRegionSave::EResult::Missing);
        return true;
    });

    for (const bool bHeavy : {true, true, false})
    {
        const FKey Attack = bHeavy ? EKeys::MiddleMouseButton : EKeys::LeftMouseButton;
        Wait(TEXT("read the Warden windup and strike"), [Run, bHeavy, Attack, SendKey](AFFRegionSession& Session)
        {
            auto* PlayerCombat = Session.Player->FindComponentByClass<UFFCombatComponent>();
            if (!Session.Mine->IsFighting() || !PlayerCombat || !PlayerCombat->IsIdle()
                || PlayerCombat->GetStamina() < PlayerCombat->GetAttackCost(bHeavy))
            {
                return false;
            }
            for (TActorIterator<ACharacter> It(Session.GetWorld()); It; ++It)
            {
                if (*It == Session.Player.Get() || FVector::DistSquared2D(It->GetActorLocation(),
                    Session.Player->GetActorLocation()) > FMath::Square(175.))
                {
                    continue;
                }
                const auto* Warden = It->FindComponentByClass<UFFCombatComponent>();
                if (Warden && Warden->GetPhase() == EFFCombatPhase::Windup && Warden->GetPhaseProgress() < .20f)
                {
                    Run->EnemyHealthBeforeSwing = Session.Mine->EnemyHealth();
                    SendKey(Session, Attack, IE_Pressed);
                    return true;
                }
            }
            return false;
        }, 8.);
        AddCommand(new FWaitLatentCommand(.04f));
        Key(Attack, IE_Released);
        Wait(TEXT("land a sword hit"), [Run](AFFRegionSession& Session)
        {
            return Session.Camp->Home.bMineCleared || Session.Mine->EnemyHealth() < Run->EnemyHealthBeforeSwing;
        });
    }
    Wait(TEXT("defeat the Warden without claiming the outpost"), [this](AFFRegionSession& Session)
    {
        if (Session.Mine->IsFighting() || !Session.Camp->Home.bMineCleared)
        {
            return false;
        }
        TestFalse(TEXT("Victory leaves the mine anchor dormant until claimed"), Session.Camp->Home.bFieldActive);
        return true;
    });

    UsePiece(EFFPiece::Cache);
    Wait(TEXT("the earlier drop is usable again after combat"), [](AFFRegionSession& Session)
    {
        return Session.Camp->Home.Caches.IsEmpty() && Session.State->GetInventory().GetCount(EFFItem::Ore) == 1;
    });
    UsePiece(EFFPiece::FieldAnchor);
    Wait(TEXT("claim the outpost and activate its anchor"), [this](AFFRegionSession& Session)
    {
        const auto& Home = Session.Camp->Home;
        if (!Home.Has(EFFPiece::FieldAnchor))
        {
            return false;
        }
        TestEqual(TEXT("The first claim delivers one ember to the locker"), Home.MineStored[Ember], 1);
        TestEqual(TEXT("The ember stays in the locker until withdrawn"), Session.State->GetInventory().GetCount(EFFItem::Ember), 0);
        return true;
    });
    UsePiece(EFFPiece::FieldAnchor);
    Press(EKeys::V);
    Wait(TEXT("withdraw one ember from the mine locker"), [this, Run](AFFRegionSession& Session)
    {
        const auto& Items = Session.State->GetInventory();
        if (Items.GetCount(EFFItem::Ember) != 1)
        {
            return false;
        }
        TestEqual(TEXT("Withdrawal empties the ember locker"), Session.Camp->Home.MineStored[Ember], 0);
        Run->DurabilityBeforeDeath = Items.GetDurability();
        return true;
    });
    Press(EKeys::Enter);
    Wait(TEXT("travel from the mine to the home anchor"), [](AFFRegionSession& Session)
    {
        return FVector::Dist2D(Session.Player->GetActorLocation(), Session.Camp->Home.GetLocation(EFFPiece::Anchor)) < 500.;
    });

    auto TravelToMine = [UsePiece, Press, Wait]()
    {
        UsePiece(EFFPiece::Anchor);
        Press(EKeys::Enter);
        Wait(TEXT("travel from home to the mine landing"), [](AFFRegionSession& Session)
        {
            return FVector::Dist2D(Session.Player->GetActorLocation(), FVector(5860., -580., 92.)) < 50.;
        });
    };
    UsePiece(EFFPiece::Anchor);
    Wait(TEXT("block only the mine landing"), [Run](AFFRegionSession& Session)
    {
        Run->Blocker = NewObject<UBoxComponent>(&Session);
        Run->Blocker->InitBoxExtent(FVector(80., 80., 115.));
        Run->Blocker->SetWorldLocation(FVector(5860., -580., 115.));
        Run->Blocker->SetCollisionProfileName(TEXT("BlockAll"));
        Run->Blocker->RegisterComponent();
        return true;
    });
    Press(EKeys::Enter);
    Wait(TEXT("refuse obstructed travel"), [this, Run](AFFRegionSession& Session)
    {
        TestTrue(TEXT("Blocked arrival leaves anchor open and player at home"),
            Session.Feedback.StartsWith(TEXT("Arrival blocked")) && Session.OpenAnchor.IsValid()
            && Session.Player->GetActorLocation().X < 1100.);
        TestEqual(TEXT("Cancelled travel preserves cargo"), Session.State->GetInventory().GetCount(EFFItem::Ember), 1);
        if (Run->Blocker.IsValid()) { Run->Blocker->DestroyComponent(); }
        return true;
    });
    Press(EKeys::I);
    TravelToMine();
    Stand(FVector(6930., 0., 96.));
    Key(EKeys::W, IE_Pressed);
    Wait(TEXT("walk into the marked rockfall"), [](AFFRegionSession& Session)
    {
        return Session.Player->GetActorLocation().X > 7040.;
    });
    Key(EKeys::W, IE_Released);
    Wait(TEXT("respawn and drop the ember in a recovery cache"), [this, Run](AFFRegionSession& Session)
    {
        const auto& Home = Session.Camp->Home;
        const auto& Items = Session.State->GetInventory();
        if (Home.Life != 3 || Home.Caches.Num() != 1 || Session.Mine->Health() <= 0.f
            || !Session.Player->GetCharacterMovement()->IsMovingOnGround())
        {
            return false;
        }
        TestTrue(TEXT("Rockfall death returns the player to the home meadow"), Session.Player->GetActorLocation().X < 1100.);
        TestTrue(TEXT("The mine remains active after rockfall death"), Home.Has(EFFPiece::FieldAnchor));
        TestTrue(TEXT("The cache is outside the rockfall"), Home.Caches[0].Location.X < 7040.);
        TestEqual(TEXT("The cache contains one dropped ember"), Home.Caches[0].Items[Ember], 1);
        TestEqual(TEXT("The dropped ember leaves the player's pack"), Items.GetCount(EFFItem::Ember), 0);
        TestTrue(TEXT("The equipped sword stays with the player"), Items.IsEquipped());
        TestEqual(TEXT("Rockfall death costs sword durability"), Items.GetDurability(),
            Run->DurabilityBeforeDeath - Items.GetMaxDurability() / 10);
        return true;
    }, 10.);

    Press(EKeys::K);
    Wait(TEXT("save the active mine and reopen the valley"), [this, Run, Map](AFFRegionSession& Session)
    {
        if (Session.HasPendingManualSave())
        {
            return false;
        }
        if (!TestTrue(TEXT("K wrote a readable mine checkpoint"),
            FFRegionSave::Load(Run->Slot, Run->Saved) == FFRegionSave::EResult::Success))
        {
            Run->bFailed = true;
            return true;
        }
        TestEqual(TEXT("The checkpoint belongs to the current world"), Run->Saved.WorldId, Session.WorldId);
        TestTrue(TEXT("The checkpoint records the defeated Warden and active outpost"),
            Run->Saved.Home.bMineCleared && Run->Saved.Home.bFieldActive);
        TestTrue(TEXT("The checkpoint records the uncollected ember cache"),
            Run->Saved.Home.Caches.Num() == 1 && Run->Saved.Home.Caches[0].Items[Ember] == 1);
        UGameplayStatics::OpenLevel(&Session, FName(*Map));
        return true;
    });
    Wait(TEXT("reopen a fresh valley"), [this, Run](AFFRegionSession& Session)
    {
        if (&Session == Run->FirstSession.Get())
        {
            return false;
        }
        TestFalse(TEXT("The fresh valley is unclaimed before explicit load"), Session.Camp->Home.bFieldActive);
        return true;
    }, 15.);
    Press(EKeys::L);
    Wait(TEXT("restore the mine and the uncollected cache"), [this, Run](AFFRegionSession& Session)
    {
        if (Session.State->GetPersistentPlayerId() != Run->Saved.PlayerId)
        {
            return false;
        }
        const auto& Home = Session.Camp->Home;
        TestEqual(TEXT("Loading restores the mine's world ID"), Session.WorldId, Run->Saved.WorldId);
        TestTrue(TEXT("Loading restores the claimed and defeated mine"), Home.bMineCleared && Home.bFieldActive);
        TestEqual(TEXT("Loading restores the current life"), Home.Life, 3);
        TestTrue(TEXT("Loading restores the cache identity and ember"),
            Home.Caches.Num() == 1 && Run->Saved.Home.Caches.Num() == 1
            && Home.Caches[0].Id == Run->Saved.Home.Caches[0].Id && Home.Caches[0].Items[Ember] == 1);
        TestTrue(TEXT("Loading restores inventory including the equipped sword"),
            Session.State->GetInventory() == Run->Saved.Inventory);
        return true;
    });
    TravelToMine();
    UsePiece(EFFPiece::Cache);
    Wait(TEXT("recover the ember and remove the cache"), [this](AFFRegionSession& Session)
    {
        const auto& Items = Session.State->GetInventory();
        if (Items.GetCount(EFFItem::Ember) != 1 || !Session.Camp->Home.Caches.IsEmpty())
        {
            return false;
        }
        TestEqual(TEXT("Recovery leaves nothing in the mine locker"), Session.Camp->Home.MineStored[Ember], 0);
        TestTrue(TEXT("The recovered inventory and outpost pass world validation"), Session.Camp->Home.IsValid(Items));
        return true;
    });

    // Keep a recovery copy with the ember in hand and a newer primary with it in storage.
    Press(EKeys::J);
    UsePiece(EFFPiece::FieldAnchor);
    Press(EKeys::R);
    Press(EKeys::I);
    Press(EKeys::K);
    Press(EKeys::O);
    Wait(TEXT("load the older copy"), [](AFFRegionSession& Session)
    {
        return Session.State->GetInventory().GetCount(EFFItem::Ember) == 1 && Session.bCheckpointRecovery;
    });
    Stand(FVector(7230., 0., 96.));
    Wait(TEXT("death checkpoints only the loaded recovery copy"), [this, Run](AFFRegionSession& Session)
    {
        if (Session.Camp->Home.Life != 4) { return false; }
        FFRegionSave::FRecord Main, Copy;
        TestTrue(TEXT("Main journey retains the stored ember and its previous life"),
            FFRegionSave::Load(Run->Slot, Main) == FFRegionSave::EResult::Success
            && Main.Home.Life == 3 && Main.Home.Caches.IsEmpty() && Main.Home.MineStored[Ember] == 1);
        TestTrue(TEXT("Recovery journey holds its own dropped ember"),
            FFRegionSave::Load(Run->RecoverySlot, Copy) == FFRegionSave::EResult::Success
            && Copy.Home.Life == 4 && Copy.Home.Caches.Num() == 1 && Copy.Home.Caches[0].Items[Ember] == 1);
        return true;
    }, 8.);

    AddCommand(new FFunctionLatentCommand([Run]()
    {
        FFRegionSave::RemoveTemporary(Run->RecoverySlot);
        FFRegionSave::RemoveTemporary(Run->Slot);
        return true;
    }));
    return true;
}

#endif
