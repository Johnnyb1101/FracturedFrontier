#if WITH_DEV_AUTOMATION_TESTS

#include "CoreGlobals.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"
#include "Workshop/FFWorkshopSite.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionPlayTest, "FracturedFrontier.Region.PlayableValley",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFRegionPlayTest::RunTest(const FString& Parameters)
{
    const FString Map = TEXT("/Game/FracturedFrontier/Region/L_FFRegion");
    if (!AutomationOpenMap(Map, true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString Slot = TEXT("FF_Region_Equipment_") + Suffix;
        const FString RecoverySlot = TEXT("FF_Region_Equipment_Recovery_") + Suffix;
        TWeakObjectPtr<AFFRegionSession> FirstSession;
        FGuid PlayerId;
        FGuid WorldId;
        FVector SavedPosition = FVector::ZeroVector;
        FFFInventory SavedInventory;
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
                && Session->State.IsValid() && Session->Deposit && Session->Forge)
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
                AddError(TEXT("Valley timed out waiting for ") + Description);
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
        Session.Player->SetActorLocationAndRotation(Point, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
        Session.PC->SetControlRotation(FRotator(Pitch, 0., 0.));
    };
    auto AimAt = [Wait, PositionPlayer](bool bForge, bool bOutOfRange = false)
    {
        Wait(bForge ? TEXT("approach the forge") : TEXT("approach the ore deposit"),
            [bForge, bOutOfRange, PositionPlayer](AFFRegionSession& Session)
        {
            const AFFWorkshopSite* Site = bForge ? Session.Forge.Get() : Session.Deposit.Get();
            // The character's camera sits 65 cm to the right of the pawn.
            const FVector Offset(bOutOfRange ? -550. : -215., -65., 96.);
            PositionPlayer(Session, Site->GetActorLocation() + Offset, bOutOfRange ? -5. : -15.);
            return true;
        });
        Wait(bForge ? TEXT("aim at the forge") : TEXT("aim at the ore deposit"), [bForge, bOutOfRange](AFFRegionSession& Session)
        {
            const AFFWorkshopSite* Site = bForge ? Session.Forge.Get() : Session.Deposit.Get();
            const auto Expected = bOutOfRange ? EFFInteractionResult::OutOfRange : EFFInteractionResult::Success;
            AActor* Target = nullptr;
            return Session.Player->FindInteractionTarget(Target) == Expected && Target == Site;
        });
    };
    auto VerifyOre = [this, Wait](const FString& Step, int32 Pack, int32 Stash, int32 Revision)
    {
        Wait(Step, [this, Step, Pack, Stash, Revision](AFFRegionSession& Session)
        {
            const auto& Items = Session.State->GetInventory();
            TestEqual(Step + TEXT(" pack ore"), Items.GetCount(EFFItem::Ore), Pack);
            TestEqual(Step + TEXT(" stash ore"), Items.GetCount(EFFItem::Ore, true), Stash);
            TestEqual(Step + TEXT(" inventory revision"), Items.GetRevision(), Revision);
            TestEqual(Step + TEXT(" ore claimed"), Items.IsClaimed(Session.Deposit->SiteId), Pack + Stash > 0);
            return true;
        });
    };

    Wait(TEXT("new valley session"), [this, Run](AFFRegionSession& Session)
    {
        Run->FirstSession = &Session;
        Run->PlayerId = Session.State->GetPersistentPlayerId();
        Run->WorldId = Session.WorldId;
        TestTrue(TEXT("New player has an ID"), Run->PlayerId.IsValid());
        TestTrue(TEXT("New world has an ID"), Run->WorldId.IsValid());
        TestFalse(TEXT("Forge starts closed"), Session.bAtForge);
        TestEqual(TEXT("Ore deposit binds by its authored ID"), Session.Deposit->SiteId, 0);
        TestEqual(TEXT("Forge binds by its authored ID"), Session.Forge->SiteId, 7);

        AFFWorkshopSite* NormalOrder[] = {Session.Deposit.Get(), Session.Forge.Get()};
        AFFWorkshopSite* ReverseOrder[] = {Session.Forge.Get(), Session.Deposit.Get()};
        AFFWorkshopSite* DuplicateOre[] = {Session.Deposit.Get(), Session.Deposit.Get()};
        AFFWorkshopSite* DuplicateForge[] = {Session.Forge.Get(), Session.Forge.Get()};
        AFFWorkshopSite* MissingOre[] = {Session.Forge.Get()};
        AFFWorkshopSite* MissingForge[] = {Session.Deposit.Get()};
        TestTrue(TEXT("The legacy site pair is valid"), AFFRegionSession::ValidateSites(NormalOrder, true));
        TestTrue(TEXT("The legacy load order can be reversed"), AFFRegionSession::ValidateSites(ReverseOrder, true));
        TestFalse(TEXT("Duplicate legacy ore IDs are rejected"), AFFRegionSession::ValidateSites(DuplicateOre, true));
        TestFalse(TEXT("Duplicate legacy forge IDs are rejected"), AFFRegionSession::ValidateSites(DuplicateForge, true));
        TestFalse(TEXT("Missing legacy ore is rejected"), AFFRegionSession::ValidateSites(MissingOre, true));
        TestFalse(TEXT("Missing legacy forge is rejected"), AFFRegionSession::ValidateSites(MissingForge, true));
        TestFalse(TEXT("The legacy pair is incomplete in the expanded layout"), AFFRegionSession::ValidateSites(NormalOrder));

        TArray<AFFWorkshopSite*> Authored;
        for (TActorIterator<AFFWorkshopSite> It(Session.GetWorld()); It; ++It)
        {
            Authored.Add(*It);
        }
        const int32 ExpectedIds[] = {0, 1, 2, 3, 5, 7};
        if (TestEqual(TEXT("The expanded layout has six authored sites"), Authored.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedIds)))
            && TestTrue(TEXT("The expanded authored site set is valid"), AFFRegionSession::ValidateSites(Authored)))
        {
            Authored.Sort([](const AFFWorkshopSite& Left, const AFFWorkshopSite& Right) { return Left.SiteId < Right.SiteId; });
            for (int32 Index = 0; Index < UE_ARRAY_COUNT(ExpectedIds); ++Index)
            {
                TestEqual(TEXT("Expanded layout site ID"), Authored[Index]->SiteId, ExpectedIds[Index]);
            }
            TestFalse(TEXT("The expanded layout is rejected by the legacy rules"), AFFRegionSession::ValidateSites(Authored, true));
            Authored.Swap(0, 5);
            Authored.Swap(1, 4);
            Authored.Swap(2, 3);
            TestTrue(TEXT("The expanded load order can be reversed"), AFFRegionSession::ValidateSites(Authored));
            Authored.Pop();
            TestFalse(TEXT("A missing site is rejected in the expanded layout"), AFFRegionSession::ValidateSites(Authored));
            AFFWorkshopSite* Duplicate = Authored.Last();
            Authored.Add(Duplicate);
            TestFalse(TEXT("A duplicate site is rejected in the expanded layout"), AFFRegionSession::ValidateSites(Authored));
        }
        return true;
    });
    VerifyOre(TEXT("Fresh valley"), 0, 0, 0);

    AimAt(false, true);
    Press(EKeys::E);
    VerifyOre(TEXT("Out-of-range harvest"), 0, 0, 0);

    AimAt(false);
    Press(EKeys::E);
    VerifyOre(TEXT("First harvest"), 2, 0, 1);
    Press(EKeys::E);
    VerifyOre(TEXT("Repeated harvest"), 2, 0, 1);

    AimAt(true);
    Press(EKeys::E);
    Wait(TEXT("open the forge"), [](AFFRegionSession& Session) { return Session.bAtForge; });
    Press(EKeys::R);
    VerifyOre(TEXT("Deposit one ore"), 1, 1, 2);
    Press(EKeys::I);
    Wait(TEXT("close the forge"), [](AFFRegionSession& Session) { return !Session.bAtForge; });
    Wait(TEXT("return to the trail"), [PositionPlayer](AFFRegionSession& Session)
    {
        PositionPlayer(Session, FVector(1000., 0., 100.), 0.);
        return true;
    });
    Press(EKeys::R);
    Press(EKeys::V);
    VerifyOre(TEXT("Transfer away from the forge"), 1, 1, 2);

    Wait(TEXT("record the checkpoint"), [Run](AFFRegionSession& Session)
    {
        Run->SavedPosition = Session.Player->GetActorLocation();
        Run->SavedInventory = Session.State->GetInventory();
        return true;
    });
    Press(EKeys::K);
    Wait(TEXT("save and reopen the valley"), [this, Run, Map](AFFRegionSession& Session)
    {
        if (Session.HasPendingManualSave())
        {
            return false;
        }
        FFRegionSave::FRecord Saved;
        if (FFRegionSave::Load(Run->Slot, Saved) != FFRegionSave::EResult::Success)
        {
            AddError(TEXT("K did not write a readable valley save"));
            Run->bFailed = true;
            return true;
        }
        TestEqual(TEXT("Saved player ID"), Saved.PlayerId, Run->PlayerId);
        TestEqual(TEXT("Saved world ID"), Saved.WorldId, Run->WorldId);
        TestTrue(TEXT("Saved trail position"), Saved.Position.Equals(Run->SavedPosition, 5.));
        TestTrue(TEXT("Saved inventory"), Saved.Inventory == Run->SavedInventory);
        UGameplayStatics::OpenLevel(&Session, FName(*Map));
        return true;
    });
    Wait(TEXT("reopened valley"), [this, Run](AFFRegionSession& Session)
    {
        if (Run->FirstSession.Get() == &Session)
        {
            return false;
        }
        TestTrue(TEXT("Player ID is fresh before loading"), Session.State->GetPersistentPlayerId() != Run->PlayerId);
        TestTrue(TEXT("World ID is fresh before loading"), Session.WorldId != Run->WorldId);
        TestFalse(TEXT("Reopened valley spawns away from the saved position"),
            Session.Player->GetActorLocation().Equals(Run->SavedPosition, 5.));
        return true;
    }, 15.);
    VerifyOre(TEXT("Before explicit load"), 0, 0, 0);

    Press(EKeys::L);
    Wait(TEXT("load the saved valley"), [this, Run](AFFRegionSession& Session)
    {
        if (Session.State->GetPersistentPlayerId() != Run->PlayerId)
        {
            return false;
        }
        TestEqual(TEXT("Loading restores the world ID"), Session.WorldId, Run->WorldId);
        TestTrue(TEXT("Loading restores the player's trail position"), Session.Player->GetActorLocation().Equals(Run->SavedPosition, 5.));
        TestTrue(TEXT("Loading restores the ore claim and inventory"), Session.State->GetInventory() == Run->SavedInventory);
        return true;
    });
    VerifyOre(TEXT("Restored checkpoint"), 1, 1, 2);

    Wait(TEXT("prepare a recovery save above the trail"), [this, Run](AFFRegionSession& Session)
    {
        if (!Session.Player->GetCharacterMovement()->IsMovingOnGround())
        {
            return false;
        }
        FFRegionSave::FRecord Recovery;
        Recovery.WorldId = FGuid::NewGuid();
        Recovery.PlayerId = FGuid::NewGuid();
        Recovery.Position = FVector(1000., 0., 400.);
        Recovery.Home.Owner = Recovery.PlayerId;
        Recovery.Home.Position = Recovery.Position;
        Recovery.Home.bValley = true;
        Run->bFailed = !TestTrue(TEXT("An unsupported recovery position is valid in the save format"),
            FFRegionSave::Save(Run->RecoverySlot, Recovery) == FFRegionSave::EResult::Success);
        return true;
    });
    Press(EKeys::O);
    Wait(TEXT("reject the unsupported recovery position"), [this, Run](AFFRegionSession& Session)
    {
        TestTrue(TEXT("Recovery reports the blocked location"), Session.Feedback.StartsWith(TEXT("Saved location is blocked")));
        TestEqual(TEXT("Rejected recovery preserves the player ID"), Session.State->GetPersistentPlayerId(), Run->PlayerId);
        TestEqual(TEXT("Rejected recovery preserves the world ID"), Session.WorldId, Run->WorldId);
        TestTrue(TEXT("Rejected recovery preserves the trail position"), Session.Player->GetActorLocation().Equals(Run->SavedPosition, 5.));
        TestTrue(TEXT("Rejected recovery preserves inventory"), Session.State->GetInventory() == Run->SavedInventory);
        return true;
    });

    auto WaitForInput = [Wait](const FString& Description, FCheck Check)
    {
        Wait(Description, [Check = MoveTemp(Check)](AFFRegionSession& Session)
        {
            return Session.TransitionFrame != GFrameCounter && Check(Session);
        });
    };
    WaitForInput(TEXT("warn before loading the journey"), [this](AFFRegionSession& Session)
    {
        // Start with checkpoint routing in a recovery copy so an unintended L load is observable.
        Session.bCheckpointRecovery = true;
        Session.ReportManualSaveFailure();
        TestEqual(TEXT("The save warning starts with a 3.5 second window"), Session.SaveWarningTime, 3.5f);
        Session.HandleKey(EKeys::L);
        TestEqual(TEXT("First L asks for confirmation"), Session.Feedback,
            FString(TEXT("Save unverified. Press L again to load.")));
        Session.HandleKey(EKeys::L);
        TestEqual(TEXT("Same-frame L leaves the warning visible"), Session.Feedback,
            FString(TEXT("Save unverified. Press L again to load.")));
        TestTrue(TEXT("Blocked L preserves recovery checkpoint routing"), Session.bCheckpointRecovery);
        return true;
    });
    WaitForInput(TEXT("switch the confirmation to the recovery copy"), [this](AFFRegionSession& Session)
    {
        Session.HandleKey(EKeys::O);
        TestEqual(TEXT("Switching to O requires its own confirmation"), Session.Feedback,
            FString(TEXT("Save unverified. Press O again to load.")));
        return true;
    });
    WaitForInput(TEXT("confirm the recovery load in a later frame"), [this](AFFRegionSession& Session)
    {
        Session.HandleKey(EKeys::O);
        TestTrue(TEXT("A later O reaches the recovery position check"), Session.Feedback.StartsWith(TEXT("Saved location is blocked")));
        TestTrue(TEXT("Rejected O preserves recovery checkpoint routing"), Session.bCheckpointRecovery);
        return true;
    });
    WaitForInput(TEXT("verify a manual save retry"), [this](AFFRegionSession& Session)
    {
        Session.ReportManualSaveFailure();
        Session.HandleKey(EKeys::K);
        if (TestTrue(TEXT("K starts a manual retry"), Session.HasPendingManualSave()))
        {
            Session.FinishManualSave();
            TestEqual(TEXT("The manual retry is verified"), Session.Feedback, FString(TEXT("Journey saved")));
            TestEqual(TEXT("A verified retry clears the warning"), Session.SaveWarningTime, 0.f);
            TestFalse(TEXT("Verified K restores primary checkpoint routing"), Session.bCheckpointRecovery);
        }
        return true;
    });
    WaitForInput(TEXT("start a new warning and let it expire"), [](AFFRegionSession& Session)
    {
        Session.ReportManualSaveFailure();
        Session.HandleKey(EKeys::O);
        // Let the next real tick expire the warning without waiting for the whole window.
        Session.SaveWarningTime = .001f;
        return true;
    });
    WaitForInput(TEXT("load after the warning expires"), [this](AFFRegionSession& Session)
    {
        if (Session.SaveWarningTime > 0.f)
        {
            return false;
        }
        Session.HandleKey(EKeys::L);
        TestEqual(TEXT("After expiry L loads without confirmation"), Session.Feedback, FString(TEXT("Journey restored")));
        return true;
    });

    AimAt(false);
    Press(EKeys::E);
    VerifyOre(TEXT("Repeated harvest after loading"), 1, 1, 2);

    AimAt(true);
    Press(EKeys::E);
    Wait(TEXT("reopen the forge"), [](AFFRegionSession& Session) { return Session.bAtForge; });
    Press(EKeys::V);
    VerifyOre(TEXT("Withdraw one ore"), 2, 0, 3);
    Press(EKeys::V);
    VerifyOre(TEXT("Repeated withdrawal from an empty stash"), 2, 0, 3);

    AddCommand(new FFunctionLatentCommand([Run]()
    {
        FFRegionSave::RemoveTemporary(Run->Slot);
        FFRegionSave::RemoveTemporary(Run->RecoverySlot);
        return true;
    }));
    return true;
}

#endif
