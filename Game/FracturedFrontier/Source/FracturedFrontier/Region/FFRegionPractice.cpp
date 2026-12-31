#include "Region/FFRegionSession.h"

#if UE_BUILD_DEVELOPMENT

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Player/FFPlayerState.h"
#include "Region/FFBossPresentation.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionHUD.h"

namespace
{
    const TCHAR* PracticeSwordName(int32 Quality)
    {
        return Quality == 2 ? TEXT("Tempered sword") : Quality == 1 ? TEXT("Iron sword") : TEXT("Training sword");
    }
}

void AFFRegionSession::SetPracticeMenu(bool bOpen)
{
    if (bOpen && !PC->SetPause(true))
    {
        if (bPracticing && !Mine->IsFighting()) { LeavePractice(); }
        Notify(TEXT("Practice requires a local, pausable game"));
        return;
    }
    if (!bOpen)
    {
        if (bPracticeMenu) { PC->SetPause(false); }
        if (!PC->IsInputKeyDown(EKeys::RightMouseButton)) { ReleaseGuard(); }
    }
    bPracticeMenu = bOpen;
    PendingKeys.Reset();
    bRollRequested = false;
    TransitionFrame = GFrameCounter;
    if (!bOpen) { HUD->PracticePanel(false, bPracticing, Mine->IsFighting(), FString(), false, FString()); }
    Refresh();
}

void AFFRegionSession::PracticeKey(FKey Key)
{
    // Flushing held keys can dispatch the same release again in this input frame.
    if (!bReady || TransitionFrame == GFrameCounter || !PC.IsValid() || !Player.IsValid()
        || !State.IsValid() || !State->HasAuthority()
        || GetNetMode() != NM_Standalone || BossScene || bBellPending) { return; }
    if (!bPracticeMenu)
    {
        if (Key != EKeys::M || PC->IsPaused()) { return; }
        // Let the pending outcome reopen the menu after a lethal contact.
        if (Mine->IsFighting() && (Mine->Health() <= 0.f || Mine->EnemyHealth() <= 0.f)) { return; }
        if (!bPracticing)
        {
            if (Mine->IsBusy() || RockfallTime > 0.f || !PendingCheckpoint.IsEmpty() || bBuilding
                || bAtForge || bSpecialties || OpenChest.IsValid() || OpenAnchor.IsValid()
                || !Player->GetCharacterMovement()->IsMovingOnGround() || !IsSafePosition(Player->GetActorLocation()))
            {
                Notify(TEXT("Finish your encounter or menu and stand on clear ground"));
                return;
            }
        }
        FinishManualSave();
        PracticeNote.Reset();
        SetPracticeMenu(true);
        return;
    }

    if (Key == EKeys::M || Key == EKeys::Six)
    {
        if (bPracticing && (Key == EKeys::Six || !Mine->IsFighting())) { LeavePractice(); }
        else { SetPracticeMenu(false); }
    }
    else if (Key == EKeys::One || Key == EKeys::Two || (Key == EKeys::Five && bPracticing))
    {
        StartPractice(Key == EKeys::Five ? bPracticeBoss : Key == EKeys::Two);
    }
    else if (Key == EKeys::Three)
    {
        const int32 Next = (PracticeQuality + 1) % 3;
        if (!bPracticing || Mine->EquipPracticeSword(Next))
        {
            PracticeQuality = Next;
            PracticeNote = bPracticing ? TEXT("Practice weapon changed") : TEXT("Weapon selected for your next fight");
        }
        else { PracticeNote = TEXT("Could not equip that sword"); }
    }
    else if (Key == EKeys::Four && bPracticing && Mine->IsFighting())
    {
        Mine->RefillPracticeVitals();
        PracticeNote = TEXT("Health and stamina restored");
    }
    else if (Key == EKeys::Seven)
    {
        bPracticeBuckler = !bPracticeBuckler;
        if (bPracticing) { Mine->EquipPracticeBuckler(bPracticeBuckler); }
        PracticeNote = bPracticeBuckler ? TEXT("Iron buckler selected") : TEXT("Sword-only loadout selected");
    }
    if (bPracticeMenu)
    {
        TransitionFrame = GFrameCounter;
        Refresh();
    }
}

void AFFRegionSession::StartPractice(bool bBoss)
{
    if (!Mine->EquipPracticeSword(PracticeQuality))
    {
        PracticeNote = TEXT("Could not prepare the practice weapon");
        return;
    }
    Mine->EquipPracticeBuckler(bPracticeBuckler);
    if (!bPracticing)
    {
        JourneyPose = Player->GetActorTransform();
        JourneyCamera = PC->GetControlRotation();
        bPracticing = true;
        Camp->SetCacheInteraction(false);
    }
    bPracticeBoss = bBoss;
    Mine->Reset(-1.f);
    Sword->SetVisibility(false);
    BossView->UpdateFloor(*Mine);
    BossView->ShowFracture(false);
    const double Height = Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.15;
    // Leave room for a full back roll and 50 cm of clearance before retreating.
    const FVector Start = bBoss ? FVector(FFBellCourt::CenterX, 3060., Height) : FVector(5220., 0., Height);
    const FRotator Facing(0., bBoss ? 90. : 0., 0.);
    if (!IsSafePosition(Start) || !Player->TeleportTo(Start, Facing, false, true))
    {
        PracticeNote = TEXT("Arena entrance blocked. Retry or return.");
        return;
    }
    StopAtLanding();
    Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    PC->SetControlRotation(FRotator(-12., Facing.Yaw, 0.));
    // ChallengeBoss writes a checkpoint and its scenes persist progress. Practice bypasses both.
    if (!(bBoss ? Mine->StartBoss() : Mine->Start(IsNight())))
    {
        PracticeNote = TEXT("Could not start this fight. Retry or return.");
        return;
    }
    if (bBoss) { BossView->Crown(Mine->BossActor()); }
    FeedbackTime = 0.f;
    SetPracticeMenu(false);
}

void AFFRegionSession::UpdatePractice(float DeltaSeconds)
{
    // Consume every outcome here. The journey must never see a practice kill, death or retreat.
    const EFFMineOutcome Outcome = Mine->Update(DeltaSeconds);
    if (Mine->AwaitingTransition())
    {
        BossView->ShowFracture(true);
        Mine->ResumeBoss();
    }
    BossView->UpdateFloor(*Mine);
    if (Outcome != EFFMineOutcome::None)
    {
        PracticeNote = Outcome == EFFMineOutcome::Victory ? TEXT("Victory   /   Round complete")
            : Outcome == EFFMineOutcome::Death ? TEXT("Defeat   /   No supplies lost") : TEXT("Left the arena");
        Mine->Reset(-1.f);
        SetPracticeMenu(true);
        return;
    }
    if (RefreshTime <= 0.f) { Refresh(); }
}

void AFFRegionSession::LeavePractice()
{
    Mine->Reset(-1.f);
    BossView->UpdateFloor(*Mine);
    if (!IsSafePosition(JourneyPose.GetLocation())
        || !Player->TeleportTo(JourneyPose.GetLocation(), JourneyPose.Rotator(), false, true))
    {
        PracticeNote = TEXT("Return blocked. Your journey is still paused.");
        return;
    }
    StopAtLanding();
    Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    PC->SetControlRotation(JourneyCamera);
    BossView->ShowFracture(Progress.bBellSeal);
    Camp->SetCacheInteraction(true);
    Mine->EndPractice();
    bPracticing = false;
    Notify(TEXT("Back in your journey"));
    SetPracticeMenu(false);
}

void AFFRegionSession::RefreshPractice()
{
    const FString SwordName = PracticeSwordName(PracticeQuality);
    if (bPracticeMenu)
    {
        HUD->PracticePanel(true, bPracticing, Mine->IsFighting(), SwordName, bPracticeBuckler, PracticeNote);
        return;
    }
    FFFRegionView View;
    DescribeMine(View);
    DescribeBoss(View);
    View.Experience = TEXT("PRACTICE     /     [ M ]   Menu");
    View.Effects = SwordName + (bPracticeBuckler ? TEXT(" + Iron buckler") : TEXT(""))
        + (IsNight() ? TEXT("     /     Night") : TEXT("     /     Day"));
    View.Supplies = TEXT("Journey paused     /     No saves or rewards");
    if (FeedbackTime > 0.f) { View.Feedback = Feedback; }
    Sword->SetVisibility(false);
    HUD->Display(View, Mine->GetCombatInventory(), Camp->Home);
}

#endif
