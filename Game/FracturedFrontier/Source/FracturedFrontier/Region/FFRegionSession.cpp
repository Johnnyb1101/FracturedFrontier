#include "Region/FFRegionSession.h"

#include "Algo/Count.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFRegionHUD.h"
#include "Region/FFRegionCamp.h"
#include "Homestead/FFCampPiece.h"
#include "Workshop/FFWorkshopSite.h"

DEFINE_LOG_CATEGORY_STATIC(LogFFRegion, Log, All);

namespace
{
    const FKey PieceKeys[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five};
    constexpr const TCHAR* PieceNames[] = {TEXT("Foundation"), TEXT("Shelter"), TEXT("Chest"), TEXT("Campfire"), TEXT("Home anchor")};
    static_assert(UE_ARRAY_COUNT(PieceNames) == FFFHomestead::PieceCount);
    static_assert(UE_ARRAY_COUNT(PieceKeys) == FFFHomestead::PieceCount);
    constexpr int32 IronId = 0;
    constexpr int32 ForgeId = 7;
}

AFFRegionSession::AFFRegionSession()
{
    PrimaryActorTick.bCanEverTick = true;
    Camp = CreateDefaultSubobject<UFFRegionCamp>(TEXT("Home"));
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Valley")));
    Sword = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CarriedSword"));
    Sword->SetupAttachment(GetRootComponent());
    Sword->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Sword->SetCanEverAffectNavigation(false);
    Sword->SetVisibility(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Blade(TEXT("/Game/FracturedFrontier/Region/SM_ValleySword"));
    Sword->SetStaticMesh(Blade.Object);
}

bool AFFRegionSession::ValidateSites(TConstArrayView<AFFWorkshopSite*> Candidates, bool bLegacy)
{
    uint32 Found = 0;
    for (const AFFWorkshopSite* Site : Candidates)
    {
        if (!IsValid(Site) || Site->SiteId < 0 || Site->SiteId > ForgeId || (Found & (1u << Site->SiteId)))
        {
            return false;
        }
        Found |= 1u << Site->SiteId;
    }
    return Found == ((1u << ForgeId) | (bLegacy ? 1u : 0xfu));
}

void AFFRegionSession::BeginPlay()
{
    Super::BeginPlay();
    PC = GetWorld()->GetFirstPlayerController();
    Player = PC.IsValid() ? Cast<AFracturedFrontierCharacter>(PC->GetCharacter()) : nullptr;
    State = PC.IsValid() ? PC->GetPlayerState<AFFPlayerState>() : nullptr;
    TArray<AFFWorkshopSite*> Authored;
    for (TActorIterator<AFFWorkshopSite> It(GetWorld()); It; ++It)
    {
        Authored.Add(*It);
    }
    if (!Player.IsValid() || !State.IsValid() || !State->HasAuthority() || !HUDClass || !ValidateSites(Authored))
    {
        UE_LOG(LogFFRegion, Error, TEXT("Expected a local valley player, HUD, four gathering sites and forge with unique IDs."));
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
    Sword->AttachToComponent(Player->GetRootComponent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
    Camp->OnUse.BindUObject(this, &ThisClass::UsePiece);
    Camp->Initialize(*Player.Get(), *State.Get());
    for (AFFWorkshopSite* Site : Authored)
    {
        if (Site->SiteId == IronId)
        {
            Deposit = Site;
        }
        else if (Site->SiteId == ForgeId)
        {
            Forge = Site;
        }
        Sites.Add(Site);
        Site->OnUse.BindUObject(this, &ThisClass::UseSite);
    }
    WorldId = FGuid::NewGuid();
    EnableInput(PC.Get());
    for (const FKey& Key : {EKeys::R, EKeys::V, EKeys::I, EKeys::K, EKeys::L, EKeys::J, EKeys::O,
        EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Z, EKeys::X,
        EKeys::H, EKeys::Enter, EKeys::BackSpace, EKeys::G})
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
    if (Player.IsValid() && bExposed)
    {
        Player->SetTraversalScale(1.f);
    }
    for (AFFWorkshopSite* Site : Sites)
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
    WarmthSeconds = FMath::Max(0.f, WarmthSeconds - DeltaSeconds);
    RefreshTime -= DeltaSeconds;
    if ((bAtForge && !InReach(*Forge)) || (OpenChest.IsValid() && !Camp->InReach(*OpenChest.Get())))
    {
        CloseMenu();
        Notify(TEXT("Left storage"));
    }
    for (const FKey& Key : PendingKeys)
    {
        HandleKey(Key);
    }
    UpdateExposure();
    if (RefreshTime <= 0.f || !PendingKeys.IsEmpty())
    {
        Refresh();
    }
    PendingKeys.Reset();
}

void AFFRegionSession::UpdateExposure()
{
    // The raised central traverse is flanked by rock. The covered lower path stays out of the wind.
    const FVector P = Player->GetActorLocation();
    const bool bSlow = WarmthSeconds <= 0.f && FMath::IsWithinInclusive(P.X, 2320., 3190.) && FMath::Abs(P.Y) <= 300.;
    if (bSlow != bExposed)
    {
        bExposed = bSlow;
        Player->SetTraversalScale(bSlow ? .375f : 1.f);
        RefreshTime = 0.f;
    }
}

void AFFRegionSession::CloseMenu()
{
    bAtForge = false;
    OpenChest.Reset();
    bBuilding = false;
    Camp->HidePreview();
    SelectedMaterial = EFFItem::Ore;
    RefreshTime = 0.f;
}

void AFFRegionSession::HandleKey(FKey Key)
{
    if (!State->HasAuthority())
    {
        return;
    }
    auto& Items = State->EditInventory();
    if (Key == EKeys::I || (Key == EKeys::Enter && OpenChest.IsValid()))
    {
        CloseMenu();
    }
    else if (Key == EKeys::H)
    {
        const bool bOpen = !bBuilding;
        CloseMenu();
        bBuilding = bOpen;
        FeedbackTime = 0.f;
    }
    else if (bBuilding)
    {
        for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
        {
            if (Key == PieceKeys[Index])
            {
                SelectedPiece = static_cast<EFFPiece>(Index);
                FeedbackTime = 0.f;
                return;
            }
        }
        if (Key == EKeys::Enter || Key == EKeys::BackSpace)
        {
            const bool bRemove = Key == EKeys::BackSpace;
            const FString Error = Camp->Build(SelectedPiece, bRemove);
            if (Error.IsEmpty())
            {
                const TCHAR* Name = PieceNames[static_cast<int32>(SelectedPiece)];
                Notify(FString::Printf(TEXT("%s %s"), Name, bRemove ? TEXT("removed and refunded") : TEXT("built")));
                LogState(bRemove ? TEXT("Dismantled") : TEXT("Built"));
            }
            else
            {
                Notify(Error);
            }
        }
        else
        {
            Notify(TEXT("Press H to finish building first"));
        }
    }
    else if (Key == EKeys::G)
    {
        const FText Error = Items.TryEquip(Items.GetRevision());
        if (Error.IsEmpty())
        {
            Notify(Items.IsEquipped() ? TEXT("Iron sword equipped") : TEXT("Iron sword returned to pack"));
            LogState(TEXT("Changed equipment"));
        }
        else
        {
            Notify(Error.ToString());
        }
    }
    else if (Key == EKeys::V || Key == EKeys::R)
    {
        Transfer(Key == EKeys::R);
    }
    else if (bAtForge || OpenChest.IsValid())
    {
        if (Key == EKeys::Z || Key == EKeys::X)
        {
            SelectedMaterial = SelectedMaterial == EFFItem::Ore ? EFFItem::Timber : EFFItem::Ore;
        }
        else if (OpenChest.IsValid() && (Key == EKeys::One || Key == EKeys::Two))
        {
            SelectedMaterial = Key == EKeys::One ? EFFItem::Ore : EFFItem::Timber;
        }
        else if (bAtForge && Key == EKeys::One && InReach(*Forge))
        {
            const FText Error = Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision());
            if (Error.IsEmpty())
            {
                Notify(TEXT("Iron sword forged   /   G to equip"));
                LogState(TEXT("Forged"));
            }
            else
            {
                Notify(Error.ToString());
            }
        }
        else
        {
            Notify(TEXT("Close storage with I first"));
        }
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
        || !Sites.Contains(&Site))
    {
        return EFFInteractionResult::InvalidState;
    }
    if (!InReach(Site))
    {
        return EFFInteractionResult::OutOfRange;
    }
    FeedbackTime = RefreshTime = 0.f;
    const bool bWasAtForge = bAtForge;
    CloseMenu();
    if (&Site == Forge)
    {
        bAtForge = !bWasAtForge;
        return EFFInteractionResult::Success;
    }
    FFFInventory& Items = User.EditInventory();
    if (Items.IsClaimed(Site.SiteId))
    {
        Notify(TEXT("Already gathered here"));
        return EFFInteractionResult::AlreadyActivated;
    }
    const FText Error = Items.TryGather(Site.SiteId, Items.GetRevision());
    if (!Error.IsEmpty())
    {
        Notify(Error.ToString());
        return EFFInteractionResult::InvalidState;
    }
    Site.SetAvailable(false);
    Notify(FString::Printf(TEXT("+%d   %s"), Items.GetYieldCount(Site.SiteId), Items.GetItem(Items.GetYieldItem(Site.SiteId)).Name));
    LogState(TEXT("Gathered"));
    return EFFInteractionResult::Success;
}

EFFInteractionResult AFFRegionSession::UsePiece(AFFPlayerState& User, AFFCampPiece& Piece)
{
    if (!bReady || &User != State.Get() || !User.HasAuthority() || !Camp->InReach(Piece))
    {
        return EFFInteractionResult::InvalidState;
    }
    const bool bWasOpen = OpenChest.Get() == &Piece;
    CloseMenu();
    FeedbackTime = 0.f;
    switch (Piece.GetKind())
    {
    case EFFPiece::Chest:
        if (!bWasOpen) { OpenChest = &Piece; }
        break;
    case EFFPiece::Fire:
    case EFFPiece::Shelter:
        if (Camp->Home.Has(EFFPiece::Fire))
        {
            WarmthSeconds = 90.f;
            Notify(TEXT("Rested by the fire   /   90 seconds of warmth"));
            LogState(TEXT("Rested"));
        }
        else
        {
            Notify(TEXT("Build a campfire for warmth on the ridge"));
        }
        break;
    case EFFPiece::Anchor:
        Notify(TEXT("Home anchor active   /   Home marked"));
        break;
    default:
        Notify(TEXT("Build a shelter on this foundation"));
        break;
    }
    return EFFInteractionResult::Success;
}

void AFFRegionSession::Transfer(bool bDeposit)
{
    const bool bChest = OpenChest.IsValid() && Camp->InReach(*OpenChest.Get());
    if (!bChest && !(bAtForge && InReach(*Forge)))
    {
        Notify(TEXT("Open the forge or home chest with E"));
        return;
    }
    FFFInventory& Items = State->EditInventory();
    const FText Error = bChest ? Camp->Home.TryStore(Items, SelectedMaterial, bDeposit, Items.GetRevision())
        : Items.TryTransfer(SelectedMaterial, 1, bDeposit, Items.GetRevision());
    if (!Error.IsEmpty())
    {
        Notify(Error.ToString());
        return;
    }
    Notify(FString::Printf(TEXT("%s   /   %s"), bDeposit ? TEXT("Stored one") : TEXT("Withdrew one"),
        Items.GetItem(SelectedMaterial).Name));
    LogState(bDeposit ? TEXT("Stored") : TEXT("Withdrew"));
}

void AFFRegionSession::Notify(const FString& Text)
{
    Feedback = Text;
    FeedbackTime = 3.5f;
    RefreshTime = 0.f;
}

void AFFRegionSession::DescribeRoute(FFFRegionView& View) const
{
    const FFFInventory& Items = State->GetInventory();
    const FFFHomestead& Home = Camp->Home;
    const FVector P = Player->GetActorLocation();
    FVector Destination(0, 1000, 0);
    double Closest = TNumericLimits<double>::Max();
    for (const AFFWorkshopSite* Site : Sites)
    {
        if (IsValid(Site) && Site != Forge && !Items.IsClaimed(Site->SiteId))
        {
            const double Distance = FVector::DistSquared2D(P, Site->GetActorLocation());
            if (Distance < Closest)
            {
                Closest = Distance;
                Destination = Site->GetActorLocation();
                View.Goal = Items.GetYieldItem(Site->SiteId) == EFFItem::Timber
                    ? TEXT("Gather timber") : TEXT("Gather iron ore");
            }
        }
    }
    if (View.Goal.IsEmpty())
    {
        if (Items.GetCount(EFFItem::Ore, true) || Items.GetCount(EFFItem::Timber, true))
        {
            View.Goal = TEXT("Collect supplies at the forge");
            Destination = Forge->GetActorLocation();
        }
        else if (Home.GetStored(EFFItem::Ore) || Home.GetStored(EFFItem::Timber))
        {
            View.Goal = TEXT("Collect supplies at home");
            Destination = Home.GetLocation(EFFPiece::Chest);
        }
        else if (!Home.Has(EFFPiece::Foundation))
        {
            View.Goal = TEXT("H   /   Build in the gold meadow");
        }
        else
        {
            Destination = Home.GetLocation(EFFPiece::Foundation);
            int32 Count = 0;
            for (int32 Id = 0; Id < FFFHomestead::PieceCount; ++Id)
            {
                Count += Home.Has(static_cast<EFFPiece>(Id)) ? 1 : 0;
            }
            if (Count < FFFHomestead::PieceCount)
            {
                View.Goal = FString::Printf(TEXT("H   /   Finish your home    %d / 5"), Count);
            }
            else if (!Items.GetQuality())
            {
                View.Goal = TEXT("Forge an iron sword");
                Destination = Forge->GetActorLocation();
            }
            else
            {
                View.Goal = Items.IsEquipped() ? TEXT("Home established") : TEXT("G   /   Equip your sword");
                Destination = Home.GetLocation(EFFPiece::Anchor);
            }
        }
    }
    const FVector Delta = Destination - P;
    const double Angle = FRotator::NormalizeAxis(Delta.Rotation().Yaw - PC->GetControlRotation().Yaw);
    const TCHAR* Heading = FMath::Abs(Angle) < 18. ? TEXT("Ahead") : FMath::Abs(Angle) > 140.
        ? TEXT("Behind you") : Angle < 0. ? TEXT("Left") : TEXT("Right");
    View.Bearing = Delta.Size2D() < 290. ? TEXT("Nearby")
        : FString::Printf(TEXT("%s    /    %d m"), Heading, FMath::RoundToInt32(Delta.Size2D() / 100.));
    if (WarmthSeconds > 0.f)
    {
        View.Conditions = FString::Printf(TEXT("Warm    /    %d s     ·     Wind protection"), FMath::CeilToInt(WarmthSeconds));
    }
    else if (bExposed)
    {
        View.Conditions = TEXT("Strong wind   /   Slowed on the ridge");
    }
    else if (P.X > 2050 && P.X < 3410 && P.Y < -460)
    {
        View.Conditions = TEXT("Sheltered trail   /   Normal speed");
    }
    else
    {
        View.Conditions = P.X > 1100 ? TEXT("Windy ridge   /   Green roof marks shelter")
            : TEXT("Home sites   /   Inside the gold outline");
    }
}

void AFFRegionSession::DescribeMenu(FFFRegionView& View)
{
    const auto& Items = State->GetInventory();
    if (bBuilding)
    {
        View.Title = FString::Printf(TEXT("BUILD   /   %s"), PieceNames[static_cast<int32>(SelectedPiece)]);
        for (int32 Id = 0; Id < FFFHomestead::PieceCount; ++Id)
        {
            const auto Piece = static_cast<EFFPiece>(Id);
            View.Actions += FString::Printf(TEXT("[ %d ]    %-18s    %s\n"), Id + 1, PieceNames[Id],
                Camp->Home.Has(Piece) ? TEXT("Built") : Id < 3 ? TEXT("1 timber") : TEXT("1 iron ore"));
        }
        View.Detail = Camp->Preview(SelectedPiece);
        if (View.Detail.IsEmpty()) { View.Detail = TEXT("Ready to place on clear ground"); }
        View.Footer = TEXT("Enter   Place     Backspace   Remove     H   Exit");
    }
    else if (bAtForge || OpenChest.IsValid())
    {
        View.Title = bAtForge ? TEXT("CAMP FORGE") : TEXT("HOME CHEST");
        View.Actions = FString::Printf(TEXT("[ Z / X ]    Select    /    %s\n[ R ]         Store one\n[ V ]         Take one\n\n%s"),
            Items.GetItem(SelectedMaterial).Name, bAtForge ? TEXT("[ 1 ]    Forge iron sword") : TEXT("[ 1 ]    Iron ore       [ 2 ]    Timber"));
        View.Detail = bAtForge ? Items.GetQuality() ? (Items.IsEquipped() ? TEXT("Iron sword equipped") : TEXT("Iron sword forged   /   G to equip"))
            : TEXT("Sword requires 2 iron ore and 1 timber in your pack.")
            : TEXT("Materials stored here stay separate from the forge stash.");
        View.Footer = TEXT("[ I ]    Close storage");
    }
    else
    {
        AActor* Target = nullptr;
        const auto Result = Player->FindInteractionTarget(Target);
        if (Result == EFFInteractionResult::OutOfRange)
        {
            View.Hint = TEXT("Move closer");
        }
        else if (Result == EFFInteractionResult::Success)
        {
            if (const auto* Site = Cast<AFFWorkshopSite>(Target))
            {
                View.Hint = Site == Forge ? TEXT("[ E ]   Open camp forge")
                    : Items.IsClaimed(Site->SiteId) ? TEXT("Already gathered")
                    : Items.GetYieldItem(Site->SiteId) == EFFItem::Timber ? TEXT("[ E ]   Gather timber") : TEXT("[ E ]   Gather iron ore");
            }
            else if (const auto* Piece = Cast<AFFCampPiece>(Target))
            {
                switch (Piece->GetKind())
                {
                case EFFPiece::Chest: View.Hint = TEXT("[ E ]   Open home chest"); break;
                case EFFPiece::Anchor: View.Hint = TEXT("[ E ]   Check home anchor"); break;
                case EFFPiece::Shelter:
                case EFFPiece::Fire: View.Hint = TEXT("[ E ]   Rest at home"); break;
                default: break;
                }
            }
        }
    }
}

void AFFRegionSession::Refresh()
{
    RefreshTime = .08f;
    FFFRegionView View;
    DescribeRoute(View);
    DescribeMenu(View);
    if (FeedbackTime > 0.f) { View.Feedback = Feedback; }
    Sword->SetVisibility(State->GetInventory().IsEquipped());
    HUD->Display(View, State->GetInventory(), Camp->Home);
}

bool AFFRegionSession::IsSafePosition(const FVector& Position, bool bRestoring) const
{
    const auto* Capsule = Player->GetCapsuleComponent();
    const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    FCollisionQueryParams Params(SCENE_QUERY_STAT(FFValleyGround), false, Player.Get());
    if (bRestoring)
    {
        // Restore will test the candidate pieces. The previous house must not obstruct the new one.
        for (TActorIterator<AFFCampPiece> It(GetWorld()); It; ++It) { Params.AddIgnoredActor(*It); }
    }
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
    return Slot.Replace(TEXT("FF_Region_Home"), TEXT("FF_Region_Home_Recovery"));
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
    Record.Home = Camp->Home;
    Record.Home.Position = Record.Position;
    Record.WarmthSeconds = WarmthSeconds;
    const FString TargetSlot = GetSlot(bRecovery);
    FFRegionSave::FRecord Source;
    if (FFRegionSave::Load(TargetSlot, Source) == FFRegionSave::EResult::Missing)
    {
        // A fresh identity must not hide an existing journey before the player imports it.
        const auto Legacy = FFRegionSave::Load(TargetSlot.Replace(TEXT("FF_Region_Home"), TEXT("FF_Region_Valley")), Source);
        if (Legacy != FFRegionSave::EResult::Missing && Source.WorldId.IsValid()
            && (Source.WorldId != Record.WorldId || Source.PlayerId != Record.PlayerId))
        {
            Notify(bRecovery ? TEXT("Load the original copy with O first") : TEXT("Press L to continue your original valley save first"));
            return;
        }
    }
    const auto Result = FFRegionSave::Save(TargetSlot, Record);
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
    const FString TargetSlot = GetSlot(bRecovery);
    EResult Result = FFRegionSave::Load(TargetSlot, Record);
    const bool bImport = Result == EResult::Missing;
    if (bImport)
    {
        // L and O can import their original counterparts. Never fall through an unreadable new slot.
        Result = FFRegionSave::Load(TargetSlot.Replace(TEXT("FF_Region_Home"), TEXT("FF_Region_Valley")), Record);
    }
    if (Result != EResult::Success && Result != EResult::Recovered && Result != EResult::Protected)
    {
        Notify(Result == EResult::Missing ? TEXT("No save in this slot") : TEXT("Save unreadable or incompatible. Files preserved."));
        return;
    }
    // Reject an obstructed snapshot before touching the current player's identity or inventory.
    // The original path used to be flat. Only an older layout can need a relocation.
    const bool bRelocate = bImport && !IsSafePosition(Record.Position, true);
    if (bRelocate)
    {
        Record.Position = FVector(-625., 0., Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.15);
        Record.Home.Position = Record.Position;
    }
    const FTransform Previous = Player->GetActorTransform();
    const FRotator Facing(0.f, Record.Yaw, 0.f);
    if (!IsSafePosition(Record.Position, true) || !Player->TeleportTo(Record.Position, Facing, false, true))
    {
        Notify(TEXT("Saved location is blocked. Journey unchanged."));
        return;
    }
    if (!Camp->Restore(Record.Home))
    {
        Player->SetActorTransform(Previous, false, nullptr, ETeleportType::TeleportPhysics);
        Notify(TEXT("Saved home is blocked. Journey unchanged."));
        return;
    }
    // Load validated the same immutable record on this game thread before any actor changes.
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
    WarmthSeconds = Record.WarmthSeconds;
    for (AFFWorkshopSite* Site : Sites)
    {
        if (IsValid(Site) && Site != Forge) { Site->SetAvailable(!Record.Inventory.IsClaimed(Site->SiteId)); }
    }
    LogState(bRecovery ? TEXT("Loaded copy") : TEXT("Loaded"));
    if (bImport)
    {
        Notify(bRelocate ? TEXT("Trail changed. Returned to camp with your supplies. Original preserved.")
            : TEXT("Valley imported. Original preserved. K saves your new journey."));
    }
    else if (Result == EResult::Protected)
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
    UE_LOG(LogFFRegion, Display, TEXT("%s | world=%s player=%s %s pack=%d stash=%d depleted=%d wood=%d chest=%d pieces=%d equipped=%d warmth=%.1f"),
        Event, *WorldId.ToString(), *State->GetPersistentPlayerId().ToString(), *Player->GetActorLocation().ToString(),
        Items.GetCount(EFFItem::Ore), Items.GetCount(EFFItem::Ore, true), Items.IsClaimed(IronId),
        Items.GetCount(EFFItem::Timber), Camp->Home.GetStored(EFFItem::Ore),
        static_cast<int32>(Algo::CountIf(Camp->Home.PieceIds, [](const FGuid& Id) { return Id.IsValid(); })),
        Items.IsEquipped(), WarmthSeconds);
}
