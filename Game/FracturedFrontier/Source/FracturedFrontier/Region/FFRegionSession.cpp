#include "Region/FFRegionSession.h"

#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFRegionHUD.h"
#include "Workshop/FFWorkshopSite.h"

DEFINE_LOG_CATEGORY_STATIC(LogFFRegion, Log, All);

namespace
{
    // Valley layout 1 uses the existing workshop definitions for one iron vein and a forge.
    constexpr int32 IronId = 0;
    constexpr int32 ForgeId = 7;
}

AFFRegionSession::AFFRegionSession()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Valley")));
}

bool AFFRegionSession::ValidateSites(TConstArrayView<AFFWorkshopSite*> Sites)
{
    return Sites.Num() == 2 && IsValid(Sites[0]) && IsValid(Sites[1])
        && ((Sites[0]->SiteId == IronId && Sites[1]->SiteId == ForgeId)
            || (Sites[0]->SiteId == ForgeId && Sites[1]->SiteId == IronId));
}

void AFFRegionSession::BeginPlay()
{
    Super::BeginPlay();
    PC = GetWorld()->GetFirstPlayerController();
    Player = PC.IsValid() ? Cast<AFracturedFrontierCharacter>(PC->GetCharacter()) : nullptr;
    State = PC.IsValid() ? PC->GetPlayerState<AFFPlayerState>() : nullptr;
    TArray<AFFWorkshopSite*> Sites;
    for (TActorIterator<AFFWorkshopSite> It(GetWorld()); It; ++It)
    {
        Sites.Add(*It);
    }
    if (!Player.IsValid() || !State.IsValid() || !State->HasAuthority() || !HUDClass || !ValidateSites(Sites))
    {
        UE_LOG(LogFFRegion, Error, TEXT("Expected a local valley player, HUD, iron deposit and forge with unique IDs."));
        SetActorTickEnabled(false);
        return;
    }

    HUD = CreateWidget<UFFRegionHUD>(PC.Get(), HUDClass);
    if (!ensure(HUD))
    {
        SetActorTickEnabled(false);
        return;
    }
    HUD->AddToViewport();
    for (AFFWorkshopSite* Site : Sites)
    {
        if (Site->SiteId == IronId)
        {
            Deposit = Site;
        }
        else
        {
            Forge = Site;
        }
        Site->OnUse.BindUObject(this, &ThisClass::UseSite);
    }
    WorldId = FGuid::NewGuid();
    EnableInput(PC.Get());
    for (const FKey& Key : {EKeys::R, EKeys::V, EKeys::I, EKeys::K, EKeys::L, EKeys::J, EKeys::O})
    {
        InputComponent->BindKey(Key, IE_Released, this, &ThisClass::QueueKey);
    }
    bReady = true;
    Refresh();
    LogState(TEXT("Started"));
}

void AFFRegionSession::EndPlay(const EEndPlayReason::Type Reason)
{
    bReady = false;
    for (auto* Site : {Deposit.Get(), Forge.Get()})
    {
        if (IsValid(Site))
        {
            Site->OnUse.Unbind();
        }
    }
    if (HUD)
    {
        HUD->RemoveFromParent();
    }
    Super::EndPlay(Reason);
}

void AFFRegionSession::QueueKey(FKey Key)
{
    PendingKeys.AddUnique(Key);
}

void AFFRegionSession::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!bReady || !Player.IsValid() || !State.IsValid() || !PC.IsValid() || !IsValid(Forge) || !IsValid(Deposit))
    {
        bReady = false;
        SetActorTickEnabled(false);
        return;
    }
    FeedbackTime = FMath::Max(0.f, FeedbackTime - DeltaSeconds);
    RefreshTime -= DeltaSeconds;
    if (bAtForge && !InReach(*Forge))
    {
        bAtForge = false;
        Notify(TEXT("Left the forge"));
    }
    for (const FKey& Key : PendingKeys)
    {
        if (Key == EKeys::I)
        {
            bAtForge = false;
        }
        else if (Key == EKeys::V || Key == EKeys::R)
        {
            Transfer(Key == EKeys::R);
        }
        else if (bAtForge)
        {
            Notify(TEXT("Close the stash with I first"));
        }
        else if (Key == EKeys::K || Key == EKeys::J)
        {
            Save(Key == EKeys::J);
        }
        else if (Key == EKeys::L || Key == EKeys::O)
        {
            Load(Key == EKeys::O);
        }
    }
    if (RefreshTime <= 0.f || !PendingKeys.IsEmpty())
    {
        Refresh();
    }
    PendingKeys.Reset();
}

bool AFFRegionSession::InReach(const AFFWorkshopSite& Site) const
{
    const FVector Start = Player->GetActorLocation();
    const FVector End = Site.GetActorLocation() + FVector(0, 0, 85);
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(FFValleyReach), false, Player.Get());
    FHitResult Hit;
    return GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params)
        && Hit.GetActor() == &Site && FVector::DistSquared(Start, Hit.ImpactPoint) <= FMath::Square(Player->GetInteractionRange());
}

EFFInteractionResult AFFRegionSession::UseSite(AFFPlayerState& User, AFFWorkshopSite& Site)
{
    if (!bReady || &User != State.Get() || !Player.IsValid() || !User.HasAuthority()
        || (&Site != Forge && &Site != Deposit))
    {
        return EFFInteractionResult::InvalidState;
    }
    if (!InReach(Site))
    {
        return EFFInteractionResult::OutOfRange;
    }
    FeedbackTime = RefreshTime = 0.f;
    if (&Site == Forge)
    {
        bAtForge = !bAtForge;
        return EFFInteractionResult::Success;
    }
    FFFInventory& Items = User.EditInventory();
    if (Items.IsClaimed(IronId))
    {
        Notify(TEXT("All iron has been collected"));
        return EFFInteractionResult::AlreadyActivated;
    }
    const FText Error = Items.TryGather(IronId, Items.GetRevision());
    if (!Error.IsEmpty())
    {
        Notify(Error.ToString());
        return EFFInteractionResult::InvalidState;
    }
    Deposit->SetAvailable(false);
    Notify(TEXT("+2   Iron ore"));
    LogState(TEXT("Gathered"));
    return EFFInteractionResult::Success;
}

void AFFRegionSession::Transfer(bool bDeposit)
{
    if (!bAtForge || !InReach(*Forge) || !State->HasAuthority())
    {
        Notify(TEXT("Open the forge stash with E"));
        return;
    }
    FFFInventory& Items = State->EditInventory();
    const FText Error = Items.TryTransfer(EFFItem::Ore, 1, bDeposit, Items.GetRevision());
    if (!Error.IsEmpty())
    {
        Notify(bDeposit ? TEXT("No ore in your pack") : TEXT("No ore in the stash"));
        return;
    }
    Notify(bDeposit ? TEXT("Stored one iron ore") : TEXT("Withdrew one iron ore"));
    LogState(bDeposit ? TEXT("Stored") : TEXT("Withdrew"));
}

void AFFRegionSession::Notify(const FString& Text)
{
    Feedback = Text;
    FeedbackTime = 3.5f;
    RefreshTime = 0.f;
}

void AFFRegionSession::Refresh()
{
    RefreshTime = .08f;
    const FFFInventory& Items = State->GetInventory();
    const bool bMined = Items.IsClaimed(IronId);
    const int32 Stored = Items.GetCount(EFFItem::Ore, true);
    const FVector ToSite = (bMined ? Forge : Deposit)->GetActorLocation() - Player->GetActorLocation();
    const double Angle = FRotator::NormalizeAxis(ToSite.Rotation().Yaw - PC->GetControlRotation().Yaw);
    const TCHAR* Heading = FMath::Abs(Angle) < 18. ? TEXT("Ahead") : FMath::Abs(Angle) > 140.
        ? TEXT("Behind you") : Angle < 0. ? TEXT("Left") : TEXT("Right");
    const FString Bearing = ToSite.Size2D() < 290. ? TEXT("Nearby")
        : FString::Printf(TEXT("%s    /    %d m"), Heading, FMath::RoundToInt32(ToSite.Size2D() / 100.));
    AActor* Target = nullptr;
    const auto Result = Player->FindInteractionTarget(Target);
    FString Hint;
    if (!bAtForge)
    {
        if (Result == EFFInteractionResult::Success)
        {
            if (Target == Deposit)
            {
                Hint = bMined ? TEXT("Iron vein depleted") : TEXT("[ E ]   Gather iron ore");
            }
            else if (Target == Forge)
            {
                Hint = TEXT("[ E ]   Open forge stash");
            }
        }
        else if (Result == EFFInteractionResult::OutOfRange)
        {
            Hint = TEXT("Move closer");
        }
    }
    const FString Goal = !bMined ? TEXT("Gather iron at the mine")
        : Stored ? TEXT("Iron stored at camp") : TEXT("Store iron at the forge");
    HUD->Display(Goal, Bearing, Hint, FeedbackTime > 0.f ? Feedback : FString(),
        Items.GetCount(EFFItem::Ore), Stored, bAtForge);
}

bool AFFRegionSession::IsSafePosition(const FVector& Position) const
{
    const auto* Capsule = Player->GetCapsuleComponent();
    const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(FFValleyGround), false, Player.Get());
    FHitResult Floor;
    return GetWorld()->LineTraceSingleByChannel(Floor, Position, Position - FVector(0, 0, HalfHeight + 6.),
            ECC_Pawn, Params)
        && Floor.GetActor() && Floor.GetActor()->ActorHasTag(TEXT("ValleyGround"))
        && Floor.ImpactNormal.Z > .9 && Floor.Distance >= HalfHeight - .1f
        && !GetWorld()->OverlapBlockingTestByChannel(Position, FQuat::Identity, ECC_Pawn,
            Capsule->GetCollisionShape(), Params);
}

FString AFFRegionSession::GetSlot(bool bRecovery) const
{
    if (!bRecovery)
    {
        return Slot;
    }
    return Slot.Replace(TEXT("FF_Region_Valley"), TEXT("FF_Region_Valley_Recovery"));
}

void AFFRegionSession::Save(bool bRecovery)
{
    if (!State->HasAuthority() || !Player->GetCharacterMovement()->IsMovingOnGround()
        || !IsSafePosition(Player->GetActorLocation()))
    {
        Notify(TEXT("Stand on clear ground to save"));
        return;
    }
    FFRegionSave::FRecord Record;
    Record.WorldId = WorldId;
    Record.PlayerId = State->GetPersistentPlayerId();
    Record.Position = Player->GetActorLocation();
    Record.Yaw = PC->GetControlRotation().Yaw;
    Record.Inventory = State->GetInventory();
    const auto Result = FFRegionSave::Save(GetSlot(bRecovery), Record);
    switch (Result)
    {
    case FFRegionSave::EResult::Success:
        Notify(bRecovery ? TEXT("Recovery copy saved") : TEXT("Journey saved"));
        LogState(bRecovery ? TEXT("Saved copy") : TEXT("Saved"));
        break;
    case FFRegionSave::EResult::Protected:
        Notify(bRecovery ? TEXT("Recovery files protected") : TEXT("Save protected. Load with L before saving a copy."));
        break;
    case FFRegionSave::EResult::Invalid:
        Notify(bRecovery ? TEXT("Recovery slot unavailable. Try O to load.") : TEXT("Load with L before saving. Existing files preserved."));
        break;
    default:
        Notify(TEXT("Could not verify the save"));
        break;
    }
}

void AFFRegionSession::Load(bool bRecovery)
{
    using FFRegionSave::EResult;
    FFRegionSave::FRecord Record;
    const EResult Result = FFRegionSave::Load(GetSlot(bRecovery), Record);
    if (Result != EResult::Success && Result != EResult::Recovered && Result != EResult::Protected)
    {
        Notify(Result == EResult::Missing ? TEXT("No save in this slot") : TEXT("Save unreadable or incompatible. Files preserved."));
        return;
    }
    // Reject an obstructed snapshot before touching the current player's identity or inventory.
    const FTransform Previous = Player->GetActorTransform();
    const FRotator Facing(0.f, Record.Yaw, 0.f);
    if (!IsSafePosition(Record.Position) || !Player->TeleportTo(Record.Position, Facing, false, true))
    {
        Notify(TEXT("Saved location is blocked. Journey unchanged."));
        return;
    }
    if (!FFRegionSave::Apply(*State.Get(), Record))
    {
        Player->SetActorTransform(Previous, false, nullptr, ETeleportType::TeleportPhysics);
        Notify(TEXT("Could not restore this journey"));
        return;
    }
    Player->GetCharacterMovement()->StopMovementImmediately();
    Player->StopJumping();
    PC->SetControlRotation(Facing);
    WorldId = Record.WorldId;
    Deposit->SetAvailable(!Record.Inventory.IsClaimed(IronId));
    LogState(bRecovery ? TEXT("Loaded copy") : TEXT("Loaded"));
    if (Result == EResult::Protected)
    {
        Notify(bRecovery ? TEXT("Recovery copy loaded read-only") : TEXT("Protected save loaded. Use J for a copy."));
    }
    else if (Result == EResult::Recovered)
    {
        Notify(TEXT("Recovered the last intact save"));
    }
    else
    {
        Notify(bRecovery ? TEXT("Recovery copy restored") : TEXT("Journey restored"));
    }
}

void AFFRegionSession::LogState(const TCHAR* Event) const
{
    const auto& Items = State->GetInventory();
    UE_LOG(LogFFRegion, Display, TEXT("%s | world=%s player=%s %s pack=%d stash=%d depleted=%d"),
        Event, *WorldId.ToString(), *State->GetPersistentPlayerId().ToString(), *Player->GetActorLocation().ToString(),
        Items.GetCount(EFFItem::Ore), Items.GetCount(EFFItem::Ore, true), Items.IsClaimed(IronId));
}
