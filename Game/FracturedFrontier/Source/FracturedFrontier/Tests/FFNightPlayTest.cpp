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
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionSession.h"
#include "Region/FFRegionTablet.h"
#include "Tests/AutomationCommon.h"
#include "Workshop/FFWorkshopSite.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFNightPlayTest, "FracturedFrontier.Region.PlayableNight",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFNightPlayTest::RunTest(const FString& Parameters)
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
        TWeakObjectPtr<AFFRegionSession> FirstSession;
        FFRegionSave::FRecord Saved;
        int32 RevisionBeforeHerb = 0;
        float MaxStamina = 0.f;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();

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
                && Session->State.IsValid() && Session->Camp && Session->Forge)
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
                AddError(FString::Printf(TEXT("Valley night timed out waiting for %s. Feedback: %s"),
                    *Description, Session ? *Session->Feedback : TEXT("session unavailable")));
            }
            return Run->bFailed;
        }));
    };
    auto Press = [this, Wait](FKey Button)
    {
        for (const EInputEvent Event : {IE_Pressed, IE_Released})
        {
            Wait(Button.ToString(), [Button, Event](AFFRegionSession& Session)
            {
                Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Event, Event == IE_Pressed ? 1.f : 0.f));
                return true;
            });
            AddCommand(new FWaitLatentCommand(.04f));
        }
    };
    auto PositionPlayer = [](AFFRegionSession& Session, const FVector& Point, double Pitch)
    {
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.Player->SetActorLocationAndRotation(Point, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
        Session.PC->SetControlRotation(FRotator(Pitch, 0., 0.));
    };
    auto AimAt = [Wait, PositionPlayer](const FString& Description, TFunction<AActor*(AFFRegionSession&)> Find)
    {
        Wait(Description, [Find, PositionPlayer, bMoved = false](AFFRegionSession& Session) mutable
        {
            AActor* Actor = Find(Session);
            if (!Actor)
            {
                return false;
            }
            if (!bMoved)
            {
                // The third-person camera sits 65 cm to the right of the pawn.
                PositionPlayer(Session, Actor->GetActorLocation() + FVector(-215., -65., 96.), -15.);
                bMoved = true;
                return false;
            }
            AActor* Target = nullptr;
            return Session.Player->FindInteractionTarget(Target) == EFFInteractionResult::Success && Target == Actor;
        });
    };
    auto AimAtHerb = [AimAt]()
    {
        AimAt(TEXT("aim at the moon herb"), [](AFFRegionSession& Session) -> AActor*
        {
            for (TActorIterator<AFFWorkshopSite> It(Session.GetWorld()); It; ++It)
            {
                if (It->SiteId == 5)
                {
                    return *It;
                }
            }
            return nullptr;
        });
    };
    auto AimAtFire = [AimAt]()
    {
        AimAt(TEXT("aim at the campfire"), [](AFFRegionSession& Session) -> AActor*
        {
            for (TActorIterator<AFFCampPiece> It(Session.GetWorld()); It; ++It)
            {
                if (It->GetKind() == EFFPiece::Fire && It->OnUse.IsBound())
                {
                    return *It;
                }
            }
            return nullptr;
        });
    };

    Wait(TEXT("prepare a home campfire"), [this, Run](AFFRegionSession& Session)
    {
        Run->FirstSession = &Session;
        const auto* Combat = Session.Player->FindComponentByClass<UFFCombatComponent>();
        if (!TestNotNull(TEXT("Valley player has a stamina component"), Combat))
        {
            Run->bFailed = true;
            return true;
        }
        Run->MaxStamina = Combat->GetMaxStamina();
        auto Items = Session.State->GetInventory();
        auto Home = Session.Camp->Home;
        // PlayableHome covers gathering the materials and building the campfire.
        const bool bPrepared = Items.TryGather(0, Items.GetRevision()).IsEmpty()
            && Items.TryGather(1, Items.GetRevision()).IsEmpty()
            && Items.TryGather(2, Items.GetRevision()).IsEmpty()
            && Home.TryBuild(Items, EFFPiece::Foundation, FVector(-200., 975., 0.), Items.GetRevision()).IsEmpty()
            && Home.TryBuild(Items, EFFPiece::Fire, FVector(-600., 975., 0.), Items.GetRevision()).IsEmpty()
            && Session.Camp->Restore(Home);
        Run->bFailed = !TestTrue(TEXT("Prepare a supported home and campfire"), bPrepared);
        if (bPrepared)
        {
            Session.State->EditInventory() = Items;
            Run->RevisionBeforeHerb = Items.GetRevision();
        }
        TestFalse(TEXT("The fresh valley starts in daylight"), Session.IsNight());
        return true;
    });
    AimAtHerb();
    Press(EKeys::E);
    Wait(TEXT("deny harvesting by day"), [this, Run](AFFRegionSession& Session)
    {
        const auto& Items = Session.State->GetInventory();
        TestFalse(TEXT("Daylight leaves the moon herb unclaimed"), Items.IsClaimed(5));
        TestEqual(TEXT("Daylight yields no herbs"), Items.GetCount(EFFItem::Herb), 0);
        TestEqual(TEXT("Denied harvesting preserves the inventory revision"), Items.GetRevision(), Run->RevisionBeforeHerb);
        return true;
    });

    AimAtFire();
    Press(EKeys::Y);
    Wait(TEXT("wait until night at the fire"), [this](AFFRegionSession& Session)
    {
        if (!Session.IsNight())
        {
            return false;
        }
        TestEqual(TEXT("Waiting by itself grants no Hearth's Vigor"), Session.VigorSeconds, 0.f);
        return true;
    });
    Press(EKeys::Y);
    Wait(TEXT("wait until morning at the fire"), [](AFFRegionSession& Session) { return !Session.IsNight(); });
    Press(EKeys::E);
    Wait(TEXT("rest in the morning"), [this](AFFRegionSession& Session)
    {
        if (Session.VigorSeconds <= 0.f)
        {
            return false;
        }
        TestFalse(TEXT("Rest grants Hearth's Vigor during the day"), Session.IsNight());
        return true;
    });
    Press(EKeys::Y);
    Wait(TEXT("wait until the next night"), [](AFFRegionSession& Session) { return Session.IsNight(); });
    AimAtHerb();
    Press(EKeys::E);
    Wait(TEXT("harvest the moon herb at night"), [this](AFFRegionSession& Session)
    {
        const auto& Items = Session.State->GetInventory();
        if (!Items.IsClaimed(5))
        {
            return false;
        }
        TestEqual(TEXT("A moon herb harvest yields two herbs"), Items.GetCount(EFFItem::Herb), 2);
        TestTrue(TEXT("Hearth's Vigor remains active while exploring"), Session.VigorSeconds > 0.f);
        TestTrue(TEXT("The moon herb harvest earned rested experience"), (Session.Progress.RestedAwards & (1 << 5)) != 0);
        return true;
    });

    AimAt(TEXT("aim at the tablet"), [](AFFRegionSession& Session)
    {
        return UGameplayStatics::GetActorOfClass(Session.GetWorld(), AFFRegionTablet::StaticClass());
    });
    Press(EKeys::E);
    Wait(TEXT("learn the tonic extension from the tablet"), [](AFFRegionSession& Session)
    {
        return Session.Progress.bReadText;
    });

    AimAt(TEXT("aim at the forge"), [](AFFRegionSession& Session) -> AActor* { return Session.Forge.Get(); });
    Press(EKeys::E);
    Wait(TEXT("open the forge"), [](AFFRegionSession& Session) { return Session.bAtForge; });
    Press(EKeys::Three);
    Wait(TEXT("brew a tonic"), [this](AFFRegionSession& Session)
    {
        const auto& Items = Session.State->GetInventory();
        if (Items.GetCount(EFFItem::Tonic) != 1)
        {
            return false;
        }
        TestEqual(TEXT("Brewing consumes the harvested herbs"), Items.GetCount(EFFItem::Herb), 0);
        return true;
    });
    Press(EKeys::I);
    Press(EKeys::T);
    Wait(TEXT("drink the extended tonic"), [this](AFFRegionSession& Session)
    {
        if (Session.TonicSeconds <= 0.f)
        {
            return false;
        }
        TestTrue(TEXT("The tablet extends the tonic to 90 seconds"),
            Session.TonicSeconds > 85.f && Session.TonicSeconds <= 90.f);
        TestEqual(TEXT("Drinking consumes the tonic"), Session.State->GetInventory().GetCount(EFFItem::Tonic), 0);
        return true;
    });

    Press(EKeys::E);
    Wait(TEXT("reopen the forge"), [](AFFRegionSession& Session) { return Session.bAtForge; });
    Press(EKeys::One);
    Wait(TEXT("forge the sword for a specialty point"), [](AFFRegionSession& Session)
    {
        return Session.State->GetInventory().GetCount(EFFItem::Sword) == 1;
    });
    Press(EKeys::I);
    Press(EKeys::P);
    Press(EKeys::Two);
    Wait(TEXT("enforce the Resolve prerequisite"), [this](AFFRegionSession& Session)
    {
        TestEqual(TEXT("Resolve requires Reserve even with an unspent point"), Session.Progress.Choices, uint8(0));
        return true;
    });
    Press(EKeys::One);
    Wait(TEXT("learn Reserve"), [this, Run](AFFRegionSession& Session)
    {
        if (!(Session.Progress.Choices & FFFRegionProgress::Reserve))
        {
            return false;
        }
        const auto* Combat = Session.Player->FindComponentByClass<UFFCombatComponent>();
        if (TestNotNull(TEXT("Prepared player has a stamina component"), Combat))
        {
            TestEqual(TEXT("Reserve, Hearth's Vigor and stamina tonic bonuses stack"),
                Combat->GetMaxStamina(), Run->MaxStamina + 50.f);
        }
        return true;
    });
    Press(EKeys::I);

    Wait(TEXT("stand on checkpoint-safe ground"), [PositionPlayer, bMoved = false](AFFRegionSession& Session) mutable
    {
        if (!bMoved)
        {
            PositionPlayer(Session, FVector(1000., 0., 100.), 0.);
            bMoved = true;
            return false;
        }
        return Session.Player->GetCharacterMovement()->IsMovingOnGround();
    });
    Press(EKeys::K);
    Wait(TEXT("save and reopen the night journey"), [this, Run, Map](AFFRegionSession& Session)
    {
        if (Session.HasPendingManualSave())
        {
            return false;
        }
        if (!TestTrue(TEXT("K wrote a readable night journey"),
            FFRegionSave::Load(Run->Slot, Run->Saved) == FFRegionSave::EResult::Success))
        {
            Run->bFailed = true;
            return true;
        }
        TestTrue(TEXT("Checkpoint records the tablet and herb claim"),
            Run->Saved.Progress.bReadText && Run->Saved.Inventory.IsClaimed(5));
        TestTrue(TEXT("Checkpoint records both active effect timers"),
            Run->Saved.VigorSeconds > 0.f && Run->Saved.TonicSeconds > 0.f);
        TestEqual(TEXT("Checkpoint records Reserve"), Run->Saved.Progress.Choices, uint8(FFFRegionProgress::Reserve));
        UGameplayStatics::OpenLevel(&Session, FName(*Map));
        return true;
    });
    Wait(TEXT("reopen a fresh valley before loading"), [this, Run](AFFRegionSession& Session)
    {
        if (Run->FirstSession.Get() == &Session)
        {
            return false;
        }
        TestFalse(TEXT("A fresh journey has not read the tablet"), Session.Progress.bReadText);
        TestTrue(TEXT("A fresh journey has no active effects"), Session.VigorSeconds == 0.f && Session.TonicSeconds == 0.f);
        return true;
    }, 15.);
    Press(EKeys::L);
    Wait(TEXT("load the saved night journey"), [this, Run](AFFRegionSession& Session)
    {
        if (Session.State->GetPersistentPlayerId() != Run->Saved.PlayerId)
        {
            return false;
        }
        TestTrue(TEXT("The night phase survives the reload"), Session.IsNight());
        TestTrue(TEXT("The moon herb claim and inventory survive the reload"), Session.State->GetInventory() == Run->Saved.Inventory);
        TestTrue(TEXT("The tablet knowledge survives the reload"), Session.Progress.bReadText);
        TestEqual(TEXT("The Reserve specialty survives the reload"), Session.Progress.Choices, Run->Saved.Progress.Choices);
        TestTrue(TEXT("Hearth's Vigor resumes from its saved time"),
            Session.VigorSeconds > 0.f && Session.VigorSeconds <= Run->Saved.VigorSeconds);
        TestTrue(TEXT("The tonic resumes from its saved time"),
            Session.TonicSeconds > 0.f && Session.TonicSeconds <= Run->Saved.TonicSeconds);
        return true;
    });

    Wait(TEXT("expire each effect across sunrise"), [this, Run](AFFRegionSession& Session)
    {
        const auto* Combat = Session.Player->FindComponentByClass<UFFCombatComponent>();
        if (!TestNotNull(TEXT("Combat restored"), Combat)) { return true; }
        const uint16 Awards = FFFRegionProgress::Milestones(Session.State->GetInventory(), Session.Camp->Home);
        const int32 Earned = Session.Progress.XPTenths(Awards);
        Session.Camp->Home.ClockSeconds = 239.75;
        Session.UpdateTime(Session.TonicSeconds + 1.f);
        TestFalse(TEXT("The natural cycle crosses dawn"), Session.IsNight());
        TestEqual(TEXT("Tonic expires first"), Session.TonicSeconds, 0.f);
        TestEqual(TEXT("Reserve and Hearth's Vigor remain"), Combat->GetMaxStamina(), Run->MaxStamina + 20.f);
        Session.UpdateTime(Session.VigorSeconds + 1.f);
        TestEqual(TEXT("Hearth's Vigor expires"), Session.VigorSeconds, 0.f);
        TestEqual(TEXT("Only the permanent Reserve remains"), Combat->GetMaxStamina(), Run->MaxStamina + 10.f);
        TestEqual(TEXT("All previously earned XP remains"), Session.Progress.XPTenths(Awards), Earned);
        Session.Camp->Home.ClockSeconds = 119.75;
        Session.UpdateTime(.25f);
        TestTrue(TEXT("Night starts at the midpoint"), Session.IsNight());
        TestTrue(TEXT("The next night cannot reset the harvest"), Session.State->GetInventory().IsClaimed(5));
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
