#if WITH_DEV_AUTOMATION_TESTS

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
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionFollowUpPlayTest, "FracturedFrontier.Region.PlayableFollowUp",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFRegionFollowUpPlayTest::RunTest(const FString& Parameters)
{
    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/Region/L_FFRegion"), true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        const FString Slot = TEXT("FF_Region_Equipment_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        TWeakObjectPtr<AFFRegionSession> Session;
        TWeakObjectPtr<UFFCombatComponent> Combat;
        FDelegateHandle ContactHandle;
        double OpeningAt = 0.;
        double PressAt = 0.;
        double LaterPressAt = 0.;
        double RecoveryEndsAt = 0.;
        double SettledAt = -1.;
        float OpeningStamina = 0.f;
        int32 OpeningDurability = 0;
        int32 Hits = 0;
        bool bFollowUpStarted = false;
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
            if (FPlatformTime::Seconds() - Start > 5.)
            {
                Run->bFailed = true;
                AddError(FString::Printf(TEXT("Follow-up timed out waiting for %s. Feedback: %s"),
                    *Description, Session ? *Session->Feedback : TEXT("session unavailable")));
            }
            return Run->bFailed;
        }));
    };
    auto SendKey = [](AFFRegionSession& Session, FKey Key, EInputEvent Event)
    {
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Pressed ? 1.f : 0.f));
    };
    auto PositionPlayer = [](AFFRegionSession& Session, FVector Point)
    {
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.Player->SetActorLocationAndRotation(
            Point, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
        Session.PC->SetControlRotation(FRotator::ZeroRotator);
    };

    Wait(TEXT("prepare the test sword"), [this, Run](AFFRegionSession& Session, UFFCombatComponent& Combat)
    {
        Run->Session = &Session;
        Run->Combat = &Combat;
        Session.Slot = Run->Slot;
        auto Items = Session.State->GetInventory();
        for (const int32 SiteId : {0, 1, 2})
        {
            if (!TestTrue(TEXT("Gather starter materials"), Items.TryGather(SiteId, Items.GetRevision()).IsEmpty()))
            {
                Run->bFailed = true;
                return true;
            }
        }
        Run->bFailed = !TestTrue(TEXT("Forge and equip a sword to measure wear"),
            Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
            && Items.TryEquip(Items.GetRevision()).IsEmpty());
        if (Run->bFailed) { return true; }
        Session.State->EditInventory() = Items;
        Run->ContactHandle = Combat.OnCombatResult.AddLambda([Run, PlayerCombat = &Combat](
            UFFCombatComponent* Attacker, UFFCombatComponent*, EFFCombatResult Result)
        {
            if (Attacker == PlayerCombat && (Result == EFFCombatResult::Hit || Result == EFFCombatResult::Killed))
            {
                ++Run->Hits;
            }
        });
        return true;
    });

    const FVector RetreatPoint(4450., 0., 96.);
    auto Challenge = [Wait, SendKey, PositionPlayer, RetreatPoint]()
    {
        Wait(TEXT("return to the challenge mark"), [PositionPlayer, RetreatPoint, bLeft = false](
            AFFRegionSession& Session, UFFCombatComponent& Combat) mutable
        {
            if (Session.Mine->IsFighting())
            {
                if (!bLeft) { PositionPlayer(Session, RetreatPoint); bLeft = true; }
                return false;
            }
            if (!Combat.IsIdle()) { return false; }
            PositionPlayer(Session, FVector(5220., 0., 96.));
            return true;
        });
        Wait(TEXT("press F on the challenge mark"), [SendKey](AFFRegionSession& Session, auto&)
        {
            if (!Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
            SendKey(Session, EKeys::F, IE_Pressed);
            return true;
        });
        Wait(TEXT("release F to enter the fight"), [SendKey](AFFRegionSession& Session, auto&)
        {
            SendKey(Session, EKeys::F, IE_Released);
            return true;
        });
        Wait(TEXT("see the Warden fight start"), [](AFFRegionSession& Session, auto&)
        {
            return Session.Mine->IsFighting() && Session.Mine->EnemyHealth() > 0.f;
        });
    };

    struct FScenario
    {
        FString Name;
        FKey LaterKey;
        FKey ExpectedFollowUp;
        bool bRoll = false;
        bool bEarly = false;
        bool bRetreat = false;
    };
    const FScenario Scenarios[] = {
        {TEXT("Early heavy during light recovery"), {}, {}, false, true},
        {TEXT("Buffered light during light recovery"), {}, EKeys::LeftMouseButton, false, true},
        {TEXT("Late heavy during light recovery"), {}, EKeys::MiddleMouseButton},
        {TEXT("Late light during roll recovery"), {}, EKeys::LeftMouseButton, true},
        {TEXT("Later light replaces heavy"), EKeys::LeftMouseButton, EKeys::LeftMouseButton},
        {TEXT("Guard clears heavy"), EKeys::RightMouseButton, {}},
        {TEXT("C leaves queued heavy intact"), EKeys::C, EKeys::MiddleMouseButton},
        {TEXT("RMB and Space clear heavy during attack recovery"), EKeys::SpaceBar, {}},
        {TEXT("Guard clears light during roll recovery"), EKeys::RightMouseButton, {}, true},
        {TEXT("RMB and Space clear light without repeating roll"), EKeys::SpaceBar, {}, true},
        {TEXT("Retreat during roll recovery clears heavy"), {}, {}, true, false, true},
    };
    for (const FScenario& Scenario : Scenarios)
    {
        Challenge();
        const FKey OpeningKey = Scenario.bRoll ? EKeys::SpaceBar : EKeys::LeftMouseButton;
        const bool bBufferedLight = Scenario.bEarly && Scenario.ExpectedFollowUp == EKeys::LeftMouseButton;
        const FKey FollowUpKey = bBufferedLight || (Scenario.bRoll && !Scenario.bRetreat) ? EKeys::LeftMouseButton : EKeys::MiddleMouseButton;
        Wait(Scenario.Name + TEXT(" position"), [PositionPlayer](AFFRegionSession& Session, auto&)
        {
            const FVector Warden = Session.Mine->EnemyLocation();
            PositionPlayer(Session, FVector(Warden.X - 138., Warden.Y, 96.));
            return true;
        });
        Wait(Scenario.Name + TEXT(" open"), [Run, Scenario, OpeningKey, SendKey, GuardAt = -1.](
            AFFRegionSession& Session, UFFCombatComponent& Combat) mutable
        {
            const double Now = Session.GetWorld()->GetTimeSeconds();
            if (GuardAt < 0.)
            {
                if (!Combat.IsIdle() || !Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
                Run->Hits = 0;
                Run->OpeningDurability = Session.State->GetInventory().GetDurability();
                Run->OpeningStamina = Combat.GetStamina() - (Scenario.bRoll ? 28.f : Combat.GetAttackCost(false));
                Run->SettledAt = -1.;
                Run->bFollowUpStarted = false;
                if (Scenario.bRoll)
                {
                    GuardAt = Now;
                    SendKey(Session, EKeys::RightMouseButton, IE_Pressed);
                    return false;
                }
            }
            if (Scenario.bRoll)
            {
                if (Now <= GuardAt) { return false; }
                SendKey(Session, EKeys::W, IE_Pressed);
            }
            Run->OpeningAt = Now;
            SendKey(Session, OpeningKey, IE_Pressed);
            return true;
        });
        Wait(Scenario.Name + TEXT(" start"), [this, Run, Scenario, OpeningKey, SendKey](
            AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            if (Scenario.bRoll ? !Combat.IsDodging() : !Combat.IsAttacking()) { return false; }
            TestEqual(Scenario.Name + TEXT(" spends the opening cost once"), Combat.GetStamina(), Run->OpeningStamina);
            if (Scenario.bRoll)
            {
                SendKey(Session, EKeys::W, IE_Released);
                if (Scenario.LaterKey != EKeys::SpaceBar)
                {
                    SendKey(Session, EKeys::RightMouseButton, IE_Released);
                }
            }
            SendKey(Session, OpeningKey, IE_Released);
            return true;
        });
        if (!Scenario.bRoll && Scenario.LaterKey == EKeys::SpaceBar)
        {
            Wait(Scenario.Name + TEXT(" hold RMB before queueing the attack"), [SendKey](
                AFFRegionSession& Session, UFFCombatComponent& Combat)
            {
                if (Combat.GetRecoveryRemaining() <= .095f) { return false; }
                SendKey(Session, EKeys::RightMouseButton, IE_Pressed);
                return true;
            });
        }
        Wait(Scenario.Name + TEXT(" press the follow-up"), [this, Run, Scenario, FollowUpKey, bBufferedLight, SendKey](
            AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            const float Remaining = Combat.GetRecoveryRemaining();
            const float Target = bBufferedLight ? .225f : (Scenario.bEarly ? .195f : .095f);
            if (Remaining <= 0.f || Remaining > Target) { return false; }
            if (Scenario.bEarly && Remaining <= .100f)
            {
                AddError(Scenario.Name + TEXT(" missed the early recovery window"));
                Run->bFailed = true;
                return true;
            }
            TestEqual(Scenario.Name + TEXT(" opening hit count"), Run->Hits, Scenario.bRoll ? 0 : 1);
            Run->PressAt = Session.GetWorld()->GetTimeSeconds();
            Run->LaterPressAt = Run->PressAt;
            Run->RecoveryEndsAt = Run->PressAt + Remaining;
            AddInfo(FString::Printf(TEXT("%s: %s pressed at %.0f ms with %.0f ms of recovery left, %.1f stamina, hit count %d"),
                *Scenario.Name, *FollowUpKey.ToString(), (Run->PressAt - Run->OpeningAt) * 1000.,
                Remaining * 1000., Combat.GetStamina(), Run->Hits));
            SendKey(Session, FollowUpKey, IE_Pressed);
            return true;
        });
        if (Scenario.LaterKey.IsValid() || Scenario.bRetreat)
        {
            Wait(Scenario.Name + TEXT(" change intent during recovery"),
                [this, Run, Scenario, RetreatPoint, SendKey, PositionPlayer](
                    AFFRegionSession& Session, UFFCombatComponent& Combat)
            {
                if (Session.GetWorld()->GetTimeSeconds() <= Run->PressAt) { return false; }
                if (!TestTrue(Scenario.Name + TEXT(" changes intent before recovery ends"),
                    Combat.GetRecoveryRemaining() > 0.f))
                {
                    Run->bFailed = true;
                    return true;
                }
                TestEqual(Scenario.Name + TEXT(" spends nothing on a pending attack"),
                    Combat.GetStamina(), Run->OpeningStamina);
                Run->LaterPressAt = Session.GetWorld()->GetTimeSeconds();
                if (Scenario.bRetreat) { PositionPlayer(Session, RetreatPoint); }
                else { SendKey(Session, Scenario.LaterKey, IE_Pressed); }
                return true;
            });
        }
        Wait(Scenario.Name + TEXT(" resolve once"), [this, Run, Scenario, FollowUpKey, SendKey](
            AFFRegionSession& Session, UFFCombatComponent& Combat)
        {
            const double Now = Session.GetWorld()->GetTimeSeconds();
            const bool bLinksLight = !Scenario.bRoll && Scenario.ExpectedFollowUp == EKeys::LeftMouseButton;
            const bool bLinked = bLinksLight && Combat.GetLightCut() == EFFLightCut::Reverse;
            if (Scenario.LaterKey == EKeys::SpaceBar)
            {
                TestTrue(Scenario.Name + TEXT(" keeps the pawn grounded"),
                    Session.Player->GetCharacterMovement()->IsMovingOnGround());
                TestFalse(Scenario.Name + TEXT(" starts no roll during recovery"), Combat.IsDodging());
            }
            if (!Run->bFollowUpStarted && !bLinked && Combat.GetRecoveryRemaining() > 0.f)
            {
                TestEqual(Scenario.Name + TEXT(" keeps the opening recovery committed"),
                    Combat.GetStamina(), Run->OpeningStamina);
                return false;
            }

            if (Scenario.ExpectedFollowUp.IsValid() && !Run->bFollowUpStarted)
            {
                if (Combat.IsIdle() && Now <= Run->RecoveryEndsAt + Session.GetWorld()->GetDeltaSeconds())
                {
                    return false;
                }
                const bool bHeavy = Scenario.ExpectedFollowUp == EKeys::MiddleMouseButton;
                if (!TestTrue(Scenario.Name + TEXT(" starts the chosen attack"),
                    Combat.IsAttacking() && Combat.IsHeavyAttack() == bHeavy))
                {
                    Run->bFailed = true;
                    return true;
                }
                if (bLinksLight)
                {
                    const double LinkAt = Run->RecoveryEndsAt - .15;
                    const double Latest = FMath::Max(LinkAt, Run->LaterPressAt) + 3. * Session.GetWorld()->GetDeltaSeconds();
                    const double StartedAt = Now - Combat.GetPhaseProgress() * .18;
                    TestTrue(Scenario.Name + TEXT(" starts the reverse cut in the link window"),
                        bLinked && Combat.GetPhase() == EFFCombatPhase::Windup && StartedAt >= LinkAt - .001
                        && StartedAt <= Latest && StartedAt < Run->RecoveryEndsAt);
                    if (Scenario.bEarly)
                    {
                        TestTrue(Scenario.Name + TEXT(" carries the step through the cut"), Combat.GetLightLinkFraction() >= .5f);
                    }
                }
                else
                {
                    TestTrue(Scenario.Name + TEXT(" waits until recovery ends"), Now >= Run->RecoveryEndsAt - .001);
                }
                const float Cost = Combat.GetAttackCost(bHeavy);
                TestTrue(Scenario.Name + TEXT(" spends one follow-up cost on start"),
                    FMath::IsNearlyEqual(Combat.GetStamina(), Run->OpeningStamina - Cost, 1.5f));
                AddInfo(FString::Printf(TEXT("%s: attack started by %.0f ms with %.1f stamina, hit count %d"),
                    *Scenario.Name, (Now - Run->OpeningAt) * 1000., Combat.GetStamina(), Run->Hits));
                Run->bFollowUpStarted = true;
            }

            // The faster pair can finish before the Warden's counter lands.
            // Still require the full held-input check after that stagger.
            if (bLinksLight && Run->SettledAt >= 0. && Combat.GetPhase() == EFFCombatPhase::Stagger)
            {
                TestEqual(Scenario.Name + TEXT(" both cuts landed before the counter"), Run->Hits, 2);
                TestTrue(Scenario.Name + TEXT(" took damage from the counter"), Combat.GetHealth() < Combat.GetMaxHealth());
                AddInfo(Scenario.Name + TEXT(" Warden counter landed after recovery"));
                Run->SettledAt = -1.;
            }
            if (!Combat.IsIdle() && Run->bFollowUpStarted && Run->SettledAt < 0.) { return false; }
            const bool bRestoresGuard = Scenario.bRoll
                && (Scenario.LaterKey == EKeys::RightMouseButton || Scenario.LaterKey == EKeys::SpaceBar);
            const bool bExpectedPhase = bRestoresGuard ? Combat.IsGuarding() : Combat.IsIdle();
            if (!TestTrue(Scenario.Name + (bRestoresGuard ? TEXT(" restores guard") : TEXT(" leaves combat idle")),
                bExpectedPhase))
            {
                Run->bFailed = true;
                return true;
            }
            if (bRestoresGuard)
            {
                TestFalse(Scenario.Name + TEXT(" restores guard without parry"), Combat.IsParrying());
            }
            if (Run->SettledAt < 0.) { Run->SettledAt = Now; }
            // Keep the buttons down past recovery to detect an unintended repeat.
            if (Now - Run->SettledAt < .15) { return false; }

            const int32 ExpectedHits = (Scenario.bRoll ? 0 : 1) + (Scenario.ExpectedFollowUp.IsValid() ? 1 : 0);
            TestEqual(Scenario.Name + TEXT(" hit count"), Run->Hits, ExpectedHits);
            TestEqual(Scenario.Name + TEXT(" sword wear"),
                Session.State->GetInventory().GetDurability(), Run->OpeningDurability - ExpectedHits);
            TestEqual(Scenario.Name + TEXT(" fight state"), Session.Mine->IsFighting(), !Scenario.bRetreat);
            if (!Scenario.ExpectedFollowUp.IsValid())
            {
                TestTrue(Scenario.Name + TEXT(" spends no additional stamina"), Combat.GetStamina() >= Run->OpeningStamina);
            }
            SendKey(Session, FollowUpKey, IE_Released);
            if (Scenario.LaterKey.IsValid()) { SendKey(Session, Scenario.LaterKey, IE_Released); }
            if (Scenario.LaterKey == EKeys::SpaceBar) { SendKey(Session, EKeys::RightMouseButton, IE_Released); }
            return true;
        });
    }

    Challenge();
    Wait(TEXT("check the new fight for stale input"), [this, Run, Started = -1.](
        AFFRegionSession& Session, UFFCombatComponent& Combat) mutable
    {
        TestTrue(TEXT("Re-entering starts idle"), Combat.IsIdle());
        TestEqual(TEXT("Re-entering has full stamina"), Combat.GetStamina(), Combat.GetMaxStamina());
        TestEqual(TEXT("The retreat swing never hits"), Run->Hits, 0);
        const double Now = Session.GetWorld()->GetTimeSeconds();
        if (Started < 0.) { Started = Now; }
        return Now - Started >= .15;
    });
    AddCommand(new FFunctionLatentCommand([Run, SendKey]()
    {
        if (Run->Session.IsValid() && Run->Session->PC.IsValid())
        {
            for (const FKey& Key : {EKeys::F, EKeys::W, EKeys::C, EKeys::MiddleMouseButton, EKeys::SpaceBar,
                EKeys::LeftMouseButton, EKeys::RightMouseButton})
            {
                SendKey(*Run->Session.Get(), Key, IE_Released);
            }
        }
        if (Run->Combat.IsValid()) { Run->Combat->OnCombatResult.Remove(Run->ContactHandle); }
        FFRegionSave::RemoveTemporary(Run->Slot);
        return true;
    }));
    return true;
}

#endif
