#include "Region/FFRegionSession.h"
#include "Components/StaticMeshComponent.h"

#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFBossPresentation.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionHUD.h"

namespace
{
    using ProgressFlags = FFFRegionProgress;
    const FVector BellCircle(FFBellCourt::CenterX, 3000., 0.);
}

bool AFFRegionSession::AtBell() const
{
    return FVector::DistSquared2D(Player->GetActorLocation(), BellCircle) <= FMath::Square(195.);
}

void AFFRegionSession::ChallengeBoss()
{
    CloseMenu();
    FinishManualSave();
    if (!Save(bCheckpointRecovery))
    {
        Notify(TEXT("Story fight blocked   /   ") + Feedback);
        return;
    }
    if (!Mine->StartBoss())
    {
        Notify(TEXT("Could not start   /   Stand on the bell circle and try again"));
        return;
    }
    EncounterLife = Camp->Home.Life;
    Sword->SetVisibility(false);
    PendingCheckpoint.Reset();
    Camp->SetCacheInteraction(false);
    BossView->Crown(Mine->BossActor());
    LogState(TEXT("Challenged Bellbreaker"));
    BeginScene(ProgressFlags::SeenIntro);
}

void AFFRegionSession::BeginScene(uint8 Scene)
{
    BossScene = Scene;
    bSkipScene = bRollRequested = false;
    SceneSeconds = FeedbackTime = 0.f;
    TransitionFrame = GFrameCounter;
    BossView->StartScene();
    BossView->Frame(Scene, 0.f, Mine->EnemyLocation());
    const bool bCanSkip = (Progress.SeenScenes & Scene) != 0;
    if (Scene == ProgressFlags::SeenIntro)
    {
        HUD->Scene(TEXT("The Bellbreaker"), TEXT("The last keeper of the ruined court"), bCanSkip);
    }
    else if (Scene == ProgressFlags::SeenTransition)
    {
        HUD->Scene(TEXT("The bell fractures"), TEXT("Leave the marked stone before the shock"), bCanSkip);
        LogState(TEXT("Bell fractured"));
    }
    else
    {
        HUD->Scene(TEXT("The court falls silent"), bRestedBell
            ? TEXT("Bell Seal recovered    /    +110 XP with Hearth's Vigor")
            : TEXT("Bell Seal recovered    /    +100 XP"), bCanSkip);
    }
}

void AFFRegionSession::AdvanceScene(float DeltaSeconds)
{
    SceneSeconds += DeltaSeconds;
    const float Duration = BossScene == ProgressFlags::SeenIntro ? 2.2f : 2.f;
    if (!bSkipScene && SceneSeconds < Duration)
    {
        BossView->Frame(BossScene, SceneSeconds / Duration, Mine->EnemyLocation());
        return;
    }
    const uint8 Completed = BossScene;
    BossScene = 0;
    BossView->StopScene();
    HUD->Scene(FString(), FString(), false);
    TransitionFrame = GFrameCounter;
    if (Completed == ProgressFlags::SeenTransition)
    {
        BossView->ShowFracture(true);
        Mine->ResumeBoss();
        BossView->UpdateFloor(*Mine);
        LogState(TEXT("Bellbreaker phase two"));
    }
    else if (Completed == ProgressFlags::SeenDefeat)
    {
        Camp->SetCacheInteraction(true);
        Notify(TEXT("Bell Seal recovered   /   [ P ]   View specialties"));
    }
    else
    {
        LogState(TEXT("Bellbreaker phase one"));
    }

    // Only the seen flags change. Never replace the safe snapshot with a mid-fight character.
    if (!(Progress.SeenScenes & Completed))
    {
        Progress.SeenScenes |= Completed;
        FFRegionSave::FRecord Entry;
        const FString Name = GetSlot(bCheckpointRecovery);
        const bool bSameJourney = FFRegionSave::Load(Name, Entry) == FFRegionSave::EResult::Success
            && Entry.WorldId == WorldId && Entry.PlayerId == State->GetPersistentPlayerId()
            && Entry.Progress.bBellSeal == Progress.bBellSeal;
        Entry.Progress.SeenScenes = Progress.SeenScenes;
        if (!bSameJourney || FFRegionSave::Save(Name, Entry) != FFRegionSave::EResult::Success)
        {
            Notify(TEXT("Scene history not saved   /   Last checkpoint kept"));
        }
    }
    Refresh();
}

void AFFRegionSession::CommitBell(bool bUseCopy)
{
    if (!bBellPending || Progress.bBellSeal) { return; }
    bWaitingToLand = !Player->GetCharacterMovement()->IsMovingOnGround();
    if (bWaitingToLand) { return; }

    // Keep the result pending if the write fails. Retry uses the bonus at the finishing blow.
    const FFFRegionProgress Before = Progress;
    Progress.bBellSeal = true;
    if (bRestedBell) { Progress.RestedAwards |= ProgressFlags::Bell; }
    FinishManualSave();
    const bool bCopy = bUseCopy || bCheckpointRecovery;
    if (!Save(bCopy))
    {
        Progress = Before;
        Notify(TEXT("Victory not saved   /   ") + Feedback);
        return;
    }
    bBellPending = false;
    bCheckpointRecovery = bCopy;
    LogState(TEXT("Defeated Bellbreaker"));
    BeginScene(ProgressFlags::SeenDefeat);
}

void AFFRegionSession::DescribeBoss(FFFRegionView& View) const
{
    if (bBellPending)
    {
        View.Goal = TEXT("Bell Seal   /   Save pending");
        View.Bearing = TEXT("[ F ]   Retry     /     [ J ]   Save copy");
        View.Conditions = TEXT("L or O   /   Reload and discard victory");
        View.Hint = TEXT("Choose a save to finish the fight");
        return;
    }
    if (Mine->IsBoss())
    {
        View.BossName = FString::Printf(TEXT("THE BELLBREAKER     /     %s     /     %d HP"),
            Mine->IsSecondPhase() ? TEXT("II") : TEXT("I"), FMath::CeilToInt(Mine->EnemyHealth()));
        View.BossFraction = Mine->EnemyHealth() / 200.f;
        View.Goal = TEXT("Bell Court");
        View.Bearing = FString::Printf(TEXT("Health   %d       Stamina   %d"),
            FMath::CeilToInt(Mine->Health()), FMath::FloorToInt(Mine->Stamina()));
        View.Conditions = Mine->Cue();
        View.Hint.Reset();
        if (Mine->HazardParity() != INDEX_NONE)
        {
            View.Hint = FString::Printf(TEXT("Leave the cracks     /     %.1f s"),
                FFBellCourt::FShock::Warning * (1.f - Mine->HazardProgress()));
        }
        else if (View.Conditions.IsEmpty())
        {
            View.Conditions = TEXT("Cross the outer line to retreat");
        }
        return;
    }
    const FVector P = Player->GetActorLocation();
    if (P.X > 1850. && P.Y > 1100.)
    {
        View.Conditions = Progress.bBellSeal ? TEXT("Bell Seal recovered    /    [ P ]")
            : TEXT("Find the gold circle at the entrance");
        if (AtBell() && !bSpecialties && !Mine->IsRolling() && View.Hint.IsEmpty())
        {
#if UE_BUILD_DEVELOPMENT
            View.Conditions = Progress.bBellSeal ? TEXT("Bellbreaker defeated") : TEXT("Practice leaves your save unchanged");
            View.Hint = Progress.bBellSeal
                ? TEXT("[ M ] then [ 2 ]   Practice the Bellbreaker")
                : TEXT("[ F ]   Story fight      /      [ M ] then [ 2 ]   Practice");
#else
            if (!Progress.bBellSeal) { View.Hint = TEXT("[ F ]   Challenge the Bellbreaker"); }
#endif
        }
    }
    else if (P.X > 1100. && P.X < 3800. && !Progress.bBellSeal)
    {
        View.Conditions = TEXT("Bell Court   /   Turn at the small bell");
    }
}
