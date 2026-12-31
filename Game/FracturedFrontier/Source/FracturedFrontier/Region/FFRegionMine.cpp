#include "Region/FFRegionSession.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFCampPiece.h"
#include "Player/FFPlayerState.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFBossPresentation.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionHUD.h"

bool AFFRegionSession::CanChallenge() const
{
    const FVector P = Player->GetActorLocation();
    return !Camp->Home.bMineCleared && FMath::IsWithinInclusive(P.X, 4750., 5350.) && FMath::Abs(P.Y) < 650.;
}

void AFFRegionSession::RequestRoll()
{
    if (!bReady || BossScene || bBellPending || Mine->AwaitingTransition()) { return; }
    // A second press during recovery cancels a swing but cannot queue another roll.
    Mine->CancelFollowUpForDefense();
    bRollRequested = !Mine->IsRolling() && TransitionFrame != GFrameCounter;
}

bool AFFRegionSession::CanUseExplorationSword() const
{
    return bReady && bSwordDrawn && !JourneySuspended() && !BossScene && !bBellPending
        && TransitionFrame != GFrameCounter && !bBuilding && !bSpecialties && !bAtForge
        && !OpenChest.IsValid() && !OpenAnchor.IsValid() && PC.IsValid() && !PC->IsPaused()
        && State.IsValid() && State->HasAuthority() && State->GetInventory().IsEquipped();
}

void AFFRegionSession::CombatKey(FKey Key)
{
    if (!bReady || BossScene || bBellPending || Mine->AwaitingTransition()
        || !PC.IsValid() || PC->IsPaused()) { return; }
    if (Key == EKeys::RightMouseButton) { Mine->Guard(true); }
    else if (Key == EKeys::LeftMouseButton || Key == EKeys::MiddleMouseButton)
    {
        Mine->Strike(Key == EKeys::MiddleMouseButton);
    }
}

void AFFRegionSession::ReleaseGuard()
{
    if (bReady) { Mine->Guard(false); }
}

bool AFFRegionSession::AtLocker() const
{
    return OpenAnchor.IsValid() && OpenAnchor->GetKind() == EFFPiece::FieldAnchor;
}

void AFFRegionSession::Checkpoint(const FString& Message)
{
    if (JourneySuspended()) { return; }
    TransitionFrame = GFrameCounter;
    // A final blow or interaction can land mid-jump. Only serialize a settled position.
    if (!Player->GetCharacterMovement()->IsMovingOnGround() || !IsSafePosition(Player->GetActorLocation()))
    {
        PendingCheckpoint = Message;
        Notify(Message);
        return;
    }
    PendingCheckpoint.Reset();
    FinishManualSave();
    // O restores a separate timeline. Only an explicit K can promote it to the primary.
    if (Save(bCheckpointRecovery))
    {
        Notify(Message);
    }
    else
    {
        Notify(TEXT("Checkpoint not saved   /   ") + Feedback);
    }
}

void AFFRegionSession::UpdateMine(float DeltaSeconds, bool bHadVigor)
{
    if (bBellPending)
    {
        // Hold the defeated actor for its shot even if the write needs a retry.
        if (Player->GetCharacterMovement()->IsMovingOnGround())
        {
            if (bWaitingToLand) { CommitBell(); }
            if (IsSafePosition(Player->GetActorLocation()))
            {
                Player->StopJumping();
                Player->ConsumeMovementInputVector();
                Player->GetCharacterMovement()->StopMovementImmediately();
            }
        }
        return;
    }
    const bool bEncounter = Mine->IsFighting();
    const bool bBoss = Mine->IsBoss();
    const EFFMineOutcome Outcome = Mine->Update(DeltaSeconds);
    if (bBoss)
    {
        BossView->UpdateFloor(*Mine);
        if (Mine->AwaitingTransition())
        {
            BeginScene(FFFRegionProgress::SeenTransition);
            return;
        }
        if (Outcome != EFFMineOutcome::None)
        {
            BossView->ShowFracture(Outcome == EFFMineOutcome::Victory);
            if (Outcome == EFFMineOutcome::Victory)
            {
                bBellPending = true;
                bRestedBell = bHadVigor;
                CommitBell();
                return;
            }
        }
    }
    if (Outcome != EFFMineOutcome::None)
    {
        Camp->SetCacheInteraction(true);
    }
    switch (Outcome)
    {
    case EFFMineOutcome::Death:
        if (bEncounter)
        {
            Respawn(EncounterLife);
            return;
        }
        // FindDrop only has bays in the two arenas. Preserve supplies instead of
        // creating a distant encounter cache for a death elsewhere in the valley.
        {
            FVector Landing;
            if (!FindLanding(true, Landing))
            {
                Landing = FVector(-625., 0., Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.15);
            }
            const bool bReturned = IsSafePosition(Landing)
                && Player->TeleportTo(Landing, FRotator::ZeroRotator, false, true);
            bSwordDrawn = false;
            RockfallTime = VigorSeconds = TonicSeconds = 0.f;
            UpdatePreparation();
            Mine->Reset(Progress.MaxHealth());
            StopAtLanding();
            Notify(bReturned ? TEXT("Respawned   /   Supplies preserved") : TEXT("No safe return. Inventory preserved."));
        }
        return;
    case EFFMineOutcome::Victory:
        Camp->Home.bMineCleared = true;
        NotifyAward(TEXT("Warden defeated   /   Claim the mine at the teal post"), FFFRegionProgress::Victory, true);
        LogState(TEXT("Defeated Warden"));
        return;
    case EFFMineOutcome::Retreat:
        TransitionFrame = GFrameCounter;
        Notify(bBoss ? TEXT("Retreated   /   Return to the bell circle to retry")
            : TEXT("Retreated   /   Return to the gold circle to retry"));
        LogState(TEXT("Retreated"));
        break;
    default:
        break;
    }
    const FVector P = Player->GetActorLocation();
    if (P.X > 7040.)
    {
        if (RockfallTime == 0.f)
        {
            CloseMenu();
            Notify(TEXT("Rockfall!   /   Turn back now"));
        }
        RockfallTime += DeltaSeconds;
        if (RockfallTime >= 1.25f)
        {
            RockfallTime = 0.f;
            Respawn(Camp->Home.Life);
        }
        return;
    }
    if (RockfallTime > 0.f)
    {
        RockfallTime = 0.f;
        Notify(TEXT("Clear of the rockfall"));
    }
    if (!PendingCheckpoint.IsEmpty() && !Mine->IsBusy() && Player->GetCharacterMovement()->IsMovingOnGround()
        && IsSafePosition(P))
    {
        const FString Message = MoveTemp(PendingCheckpoint);
        Checkpoint(Message);
    }
}

bool AFFRegionSession::FindLanding(bool bHome, FVector& Target) const
{
    const double Height = Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.15;
    if (!bHome)
    {
        Target = FVector(5860., -580., Height);
        return IsSafePosition(Target);
    }
    if (!Camp->HasAnchor(EFFPiece::Anchor)) { return false; }
    const FVector Base = Camp->Home.GetLocation(EFFPiece::Anchor);
    for (const FVector& Offset : {FVector(-185., 0., Height), FVector(185., 0., Height),
        FVector(0., -185., Height), FVector(0., 185., Height)})
    {
        Target = Base + Offset;
        if (IsSafePosition(Target)) { return true; }
    }
    return false;
}

void AFFRegionSession::StopAtLanding()
{
    Player->GetCharacterMovement()->StopMovementImmediately();
    Player->ConsumeMovementInputVector();
    Player->StopJumping();
    PC->SetControlRotation(FRotator(-12., 0., 0.));
    CloseMenu();
    TransitionFrame = GFrameCounter;
}

void AFFRegionSession::Travel()
{
    if (!OpenAnchor.IsValid() || !Camp->InReach(*OpenAnchor.Get()) || Mine->IsFighting()
        || !Player->GetCharacterMovement()->IsMovingOnGround())
    {
        Notify(TEXT("Stand beside the anchor to travel"));
        return;
    }
    if (!Camp->HasAnchor(EFFPiece::Anchor) || !Camp->HasAnchor(EFFPiece::FieldAnchor))
    {
        Notify(Camp->Home.bFieldActive ? TEXT("Build your anchor at the main base") : TEXT("Claim the mine first"));
        return;
    }
    const bool bHome = AtLocker();
    FVector Destination;
    if (!FindLanding(bHome, Destination) || !Player->TeleportTo(Destination, FRotator::ZeroRotator, false, true))
    {
        Notify(TEXT("Arrival blocked   /   Travel cancelled"));
        return;
    }
    StopAtLanding();
    Notify(bHome ? TEXT("Main base") : TEXT("Mine outpost"));
    LogState(bHome ? TEXT("Travelled home") : TEXT("Travelled to mine"));
}

void AFFRegionSession::Respawn(int32 Life)
{
    bSwordDrawn = false;
    // Stage the inventory, death marker and landing together. A failed spawn cannot charge wear twice.
    FVector Drop, Landing;
    auto Home = Camp->Home;
    auto Items = State->GetInventory();
    if (!FindLanding(true, Landing))
    {
        Landing = FVector(-625., 0., Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.15);
    }
    const bool bReadyToMove = IsSafePosition(Landing) && Camp->FindDrop(Player->GetActorLocation(), Drop)
        && Home.TryDeath(Items, Life, Drop).IsEmpty();
    Home.Position = Landing;
    const FTransform Before = Player->GetActorTransform();
    const bool bMoved = bReadyToMove && Player->TeleportTo(Landing, FRotator::ZeroRotator, false, true);
    if (!bMoved || !Camp->Restore(Home))
    {
        if (bMoved) { Player->SetActorTransform(Before, false, nullptr, ETeleportType::TeleportPhysics); }
        Mine->Reset(Progress.MaxHealth());
        Notify(TEXT("No safe return. Inventory preserved."));
        return;
    }
    State->EditInventory() = MoveTemp(Items);
    VigorSeconds = TonicSeconds = 0.f;
    UpdatePreparation();
    Mine->Reset(Progress.MaxHealth());
    StopAtLanding();
    LogState(TEXT("Respawned"));
    Checkpoint(Home.Caches.IsEmpty() ? TEXT("Respawned   /   No supplies dropped")
        : Home.Caches.Last().Location.Y > 2200. ? TEXT("Respawned   /   Recover supplies at Bell Court")
        : TEXT("Respawned   /   Recover supplies in the mine"));
}

EFFInteractionResult AFFRegionSession::UseMinePiece(AFFCampPiece& Piece)
{
    auto& Home = Camp->Home;
    auto& Items = State->EditInventory();
    if (Piece.GetKind() == EFFPiece::Cache)
    {
        const FGuid Id = Piece.CacheId;
        if (const FText Error = Home.TryRecover(Items, Id, Items.GetRevision()); !Error.IsEmpty())
        {
            Notify(Error.ToString());
            return EFFInteractionResult::InvalidState;
        }
        const bool bPartial = Home.Caches.ContainsByPredicate([Id](const FFFCache& C) { return C.Id == Id; });
        if (!bPartial) { Camp->RemoveCache(Piece); }
        LogState(TEXT("Recovered supplies"));
        Checkpoint(bPartial ? TEXT("Pack full   /   Remaining supplies kept here") : TEXT("Supplies recovered"));
        return EFFInteractionResult::Success;
    }
    if (Home.bFieldActive)
    {
        OpenAnchor = &Piece;
        SelectedMaterial = EFFItem::Ember;
        return EFFInteractionResult::Success;
    }
    if (const FText Error = Home.TryClaimMine(Items, Items.GetRevision()); !Error.IsEmpty())
    {
        Notify(Home.bMineCleared ? Error.ToString() : TEXT("Defeat the Warden first"));
        return EFFInteractionResult::InvalidState;
    }
    Piece.SetActive(true);
    NotifyAward(TEXT("Mine claimed   /   Anchor active   /   One ember stored here"), FFFRegionProgress::Claim, true);
    LogState(TEXT("Claimed mine"));
    return EFFInteractionResult::Success;
}

void AFFRegionSession::DescribeMine(FFFRegionView& View) const
{
    const auto& Home = Camp->Home;
    const FVector P = Player->GetActorLocation();
    if (Mine->IsBoss() || P.Y > 2200.) { return; }
    if (Mine->IsFighting())
    {
        View.Goal = FString::Printf(TEXT("Mine Warden    /    %d HP"), FMath::CeilToInt(Mine->EnemyHealth()));
        View.Bearing = FString::Printf(TEXT("Health   %d       Stamina   %d"),
            FMath::CeilToInt(Mine->Health()), FMath::FloorToInt(Mine->Stamina()));
        View.Conditions = Mine->Cue();
        View.Hint.Reset();
        View.Title = Mine->IsNightFight() ? TEXT("WARDEN   /   Night") : TEXT("WARDEN   /   Day");
        View.Actions = TEXT("[ Left click ]    Strike\n[ Middle click ]  Heavy attack\n[ Right click ]  Block or parry\n[ RMB + Space ]  Roll");
        View.Detail = TEXT("Block just before the hit to parry. Strike while the Warden recovers.");
        View.Footer = TEXT("Leave the chamber to retreat");
        return;
    }
    if (P.X > 3800.)
    {
        View.Conditions = P.X > 6420. && FMath::Abs(P.Y) < 380. ? TEXT("Danger   /   Lethal rockfall past red line")
            : Home.bFieldActive ? TEXT("Mine anchor active   /   Locker at post") : Home.bMineCleared ? TEXT("Mine gallery   /   Look for the teal post") : TEXT("Mine gallery   /   Gold ring marks challenge");
        if (!bSpecialties && !Mine->IsBusy() && CanChallenge() && View.Hint.IsEmpty()) { View.Hint = TEXT("[ F ]   Challenge the Warden"); }
    }
    if (!OpenAnchor.IsValid()) { return; }

    View.Hint.Reset();
    if (AtLocker())
    {
        const auto& Items = State->GetInventory();
        View.Title = TEXT("MINE   /   Anchor active");
        View.Actions = FString::Printf(TEXT("Iron ore  %d     Timber  %d     Ember  %d\n\n[ Z / X ]   Select   /   %s\n[ R ]   Store one      [ V ]   Take one"),
            Home.MineStored[0], Home.MineStored[1], Home.MineStored[3], Items.GetItem(SelectedMaterial).Name);
        View.Detail = Home.Has(EFFPiece::Anchor) ? TEXT("Your pack travels with you. The locker stays here.")
            : TEXT("Build an anchor at the main base to travel home.");
        View.Footer = Home.Has(EFFPiece::Anchor) ? TEXT("[ Enter ]   Travel home      [ I ]   Close") : TEXT("[ I ]   Close");
    }
    else
    {
        View.Title = TEXT("MAIN BASE   /   Anchor");
        View.Actions = Home.bFieldActive ? TEXT("Mine outpost   /   Active") : TEXT("Mine outpost   /   Unclaimed");
        View.Detail = !Home.bFieldActive ? TEXT("Defeat the Warden and claim the mine to unlock its anchor.")
            : !Home.Caches.IsEmpty() && Home.Caches.Last().Location.Y < 2200. && Home.Caches.Last().bHadFieldAnchor ? TEXT("Travel to the mine, then walk to your supplies.")
            : TEXT("Your respawn point stays at the main base.");
        View.Footer = Home.bFieldActive ? TEXT("[ Enter ]   Travel to mine      [ I ]   Close") : TEXT("[ I ]   Close");
    }
}
