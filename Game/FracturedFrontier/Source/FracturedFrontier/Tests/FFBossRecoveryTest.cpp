#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFBellCourt.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFBossRecoveryTest, "FracturedFrontier.Region.BossVictoryRecovery",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFBossRecoveryTest::RunTest(const FString& Parameters)
{
    using FFRegionSave::EResult;
    using FFRegionSave::FRecord;
    using FProgress = FFFRegionProgress;
    using FCheck = TFunction<bool(AFFRegionSession&)>;

    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/Region/L_FFRegion"), true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString Primary = TEXT("FF_Region_Equipment_") + Suffix;
        const FString Recovery = TEXT("FF_Region_Equipment_Recovery_") + Suffix;
        const FString PrimaryA = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Primary + TEXT("_A.sav"));
        const FString PrimaryB = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Primary + TEXT("_B.sav"));
        TArray<uint8> Original;
        const TArray<uint8> Malformed{0x42, 0x65, 0x6c, 0x6c};
        FVector VictoryPosition = FVector::ZeroVector;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();
    const FVector Court(FFBellCourt::CenterX, 3000., 98.);
    const FRotator Facing(0., 90., 0.);

    auto SendKey = [](AFFRegionSession& Session, FKey Button, EInputEvent Event)
    {
        Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Event, Event == IE_Pressed ? 1.f : 0.f));
    };
    auto Wait = [this, Run, SendKey](FString Description, FCheck Check)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, SendKey, Description, Check, Start = -1.]() mutable
        {
            if (Run->bFailed) { return true; }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Session = World ? Cast<AFFRegionSession>(
                UGameplayStatics::GetActorOfClass(World, AFFRegionSession::StaticClass())) : nullptr;
            if (Session && Session->bReady && Session->PC.IsValid() && Session->Player.IsValid() && Session->State.IsValid())
            {
                Session->Slot = Run->Primary;
                if (Check(*Session)) { return true; }
            }
            if (Start < 0.) { Start = FPlatformTime::Seconds(); }
            if (FPlatformTime::Seconds() - Start <= 5.) { return false; }
            if (Session && Session->PC.IsValid()) { SendKey(*Session, EKeys::W, IE_Released); }
            Run->bFailed = true;
            AddError(FString::Printf(TEXT("Boss recovery timed out waiting for %s. Feedback: %s"),
                *Description, Session ? *Session->Feedback : TEXT("session unavailable")));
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
    auto CheckPrimary = [this, Run]()
    {
        FRecord Primary;
        TArray<uint8> Bytes;
        TestTrue(TEXT("Primary still restores the previous unawarded checkpoint"),
            FFRegionSave::Load(Run->Primary, Primary) == EResult::Protected
            && !Primary.Progress.bBellSeal && !(Primary.Progress.RestedAwards & FProgress::Bell));
        TestTrue(TEXT("Primary checkpoint bytes remain intact"),
            FFileHelper::LoadFileToArray(Bytes, *Run->PrimaryA) && Bytes == Run->Original);
        TestTrue(TEXT("The unreadable inactive generation remains intact"),
            FFileHelper::LoadFileToArray(Bytes, *Run->PrimaryB) && Bytes == Run->Malformed);
    };
    auto CheckAward = [this](const FRecord& Record)
    {
        const uint16 Awards = Record.Progress.Awards(Record.Inventory, Record.Home);
        TestTrue(TEXT("Recovery records the seal and its bonus together"),
            Record.Progress.bBellSeal && Record.Progress.RestedAwards == FProgress::Bell);
        TestEqual(TEXT("The recovered rested reward is 110 XP"), Record.Progress.XPTenths(Awards), 1100);
        TestEqual(TEXT("The recovered reward makes two points available"),
            Record.Progress.AvailablePoints(Awards), FProgress::PointLimit);
    };

    Wait(TEXT("prepare clean ground and protect the primary save"),
        [this, Run, Court, Facing, CheckPrimary, bPlaced = false](AFFRegionSession& Session) mutable
    {
        if (!bPlaced)
        {
            Session.Player->GetCharacterMovement()->StopMovementImmediately();
            Session.Player->SetActorLocationAndRotation(Court, Facing, false, nullptr, ETeleportType::TeleportPhysics);
            Session.PC->SetControlRotation(Facing);
            bPlaced = true;
            return false;
        }
        if (!Session.Player->GetCharacterMovement()->IsMovingOnGround()) { return false; }
        Session.Progress.SeenScenes = FProgress::SeenIntro | FProgress::SeenTransition;
        if (!TestTrue(TEXT("Write a prior primary checkpoint and an unreadable inactive generation"),
            Session.Save(false) && FFileHelper::LoadFileToArray(Run->Original, *Run->PrimaryA)
            && FFileHelper::SaveArrayToFile(Run->Malformed, *Run->PrimaryB)))
        {
            Run->bFailed = true;
            return true;
        }

        // Feed the same pending result that the combat outcome sets at the finishing blow.
        Session.bBellPending = true;
        Session.bRestedBell = true;
        Session.CommitBell();
        const bool bPending = TestTrue(TEXT("A failed victory save reports failure and keeps the reward pending"),
            Session.bBellPending && !Session.Progress.bBellSeal && Session.Progress.RestedAwards == 0
            && Session.BossScene == 0 && Session.Feedback.StartsWith(TEXT("Victory not saved")));
        FRecord Recovery;
        TestTrue(TEXT("The failed attempt did not create a recovery copy"),
            FFRegionSave::Load(Run->Recovery, Recovery) == EResult::Missing);
        CheckPrimary();
        Run->bFailed = !bPending;
        return true;
    });

    Press(EKeys::J);
    Wait(TEXT("start the defeat scene after saving the victory to recovery"),
        [this, Run, CheckPrimary, CheckAward](AFFRegionSession& Session)
    {
        if (Session.BossScene != FProgress::SeenDefeat) { return false; }
        TestTrue(TEXT("J completes the victory and selects the recovery timeline"),
            !Session.bBellPending && Session.bCheckpointRecovery && Session.Progress.bBellSeal);
        FRecord Recovery;
        if (!TestTrue(TEXT("Recovery is already readable during the defeat scene"),
            FFRegionSave::Load(Run->Recovery, Recovery) == EResult::Success))
        {
            Run->bFailed = true;
            return true;
        }
        TestFalse(TEXT("The active defeat scene is not yet marked seen"),
            (Recovery.Progress.SeenScenes & FProgress::SeenDefeat) != 0);
        Run->VictoryPosition = Recovery.Position;
        CheckAward(Recovery);
        CheckPrimary();
        return true;
    });
    Wait(TEXT("restore the camera and input when the scene ends"), [this](AFFRegionSession& Session)
    {
        if (Session.BossScene != 0) { return false; }
        TestTrue(TEXT("Controls and the player camera return after the defeat scene"),
            Session.PC->GetViewTarget() == Session.Player.Get() && !Session.PC->IsMoveInputIgnored()
            && !Session.PC->IsLookInputIgnored() && !Session.Mine->IsFighting());
        return true;
    });
    Key(EKeys::W, IE_Pressed);
    Wait(TEXT("walk again after saving the victory"), [Run](AFFRegionSession& Session)
    {
        return Session.Player->GetActorLocation().Y > Run->VictoryPosition.Y + 120.;
    });
    Key(EKeys::W, IE_Released);
    Press(EKeys::O);
    Wait(TEXT("reload the completed recovery checkpoint"), [this, Run, CheckPrimary, CheckAward](AFFRegionSession& Session)
    {
        if (FVector::Dist2D(Session.Player->GetActorLocation(), Run->VictoryPosition) > 15.) { return false; }
        FRecord Recovery;
        TestTrue(TEXT("Reloading recovery returns the victory and the completed scene"),
            Session.bCheckpointRecovery && !Session.bBellPending && Session.Progress.bBellSeal && Session.BossScene == 0
            && FFRegionSave::Load(Run->Recovery, Recovery) == EResult::Success
            && (Session.Progress.SeenScenes & FProgress::SeenDefeat) != 0
            && Session.Progress.SeenScenes == Recovery.Progress.SeenScenes);
        const uint16 Awards = Session.Progress.Awards(Session.State->GetInventory(), Session.Camp->Home);
        TestEqual(TEXT("Reloading the recovered victory keeps the live reward at 110 XP"),
            Session.Progress.XPTenths(Awards), 1100);
        CheckAward(Recovery);
        CheckPrimary();
        return true;
    });

    AddCommand(new FFunctionLatentCommand([Run]()
    {
        FFRegionSave::RemoveTemporary(Run->Recovery);
        FFRegionSave::RemoveTemporary(Run->Primary);
        return true;
    }));
    return true;
}

#endif
