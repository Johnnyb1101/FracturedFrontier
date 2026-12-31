#include "Region/FFRegionSession.h"

#include "Algo/Count.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SkeletalMeshComponent.h"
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
#include "Region/FFBossPresentation.h"
#include "Region/FFRegionTablet.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFMineEncounter.h"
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
    Mine = CreateDefaultSubobject<UFFMineEncounter>(TEXT("Mine"));
    BossView = CreateDefaultSubobject<UFFBossPresentation>(TEXT("BellCourt"));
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
    return Found == ((1u << ForgeId) | (bLegacy ? 1u : 0xfu | (1u << MoonHerbId)));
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
        UE_LOG(LogFFRegion, Error, TEXT("Expected a local valley player, HUD, five gathering sites and forge with unique IDs."));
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
    const FName BackBone(TEXT("spine_04"));
    if (USkeletalMeshComponent* Mesh = Player->GetMesh(); Mesh && Mesh->GetBoneIndex(BackBone) != INDEX_NONE)
    {
        // Preserve the existing back placement while letting the sword follow the animated torso.
        Sword->AttachToComponent(Mesh, FAttachmentTransformRules::KeepWorldTransform, BackBone);
    }
    Camp->OnUse.BindUObject(this, &ThisClass::UsePiece);
    if (!Camp->Initialize(*Player.Get(), *State.Get()))
    {
        UE_LOG(LogFFRegion, Error, TEXT("Could not place the mine anchor."));
        SetActorTickEnabled(false);
        return;
    }
    Mine->Initialize(*Player.Get(), *State.Get());
    BossView->Initialize(*PC.Get(), *Player.Get());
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
    InitializeDay();
    WorldId = FGuid::NewGuid();
    AddTickPrerequisiteActor(PC.Get());
    EnableInput(PC.Get());
    for (const FKey& Key : {EKeys::R, EKeys::V, EKeys::I, EKeys::K, EKeys::L, EKeys::J, EKeys::O,
        EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Z, EKeys::X,
        EKeys::H, EKeys::F, EKeys::Enter, EKeys::BackSpace, EKeys::G, EKeys::P, EKeys::Y, EKeys::T})
    {
        [[maybe_unused]] FInputKeyBinding& Binding = InputComponent->BindKey(Key, IE_Released, this, &ThisClass::QueueKey);
#if UE_BUILD_DEVELOPMENT
        Binding.bExecuteWhenPaused = Key == EKeys::One || Key == EKeys::Two || Key == EKeys::Three
            || Key == EKeys::Four || Key == EKeys::Five;
#endif
    }
#if UE_BUILD_DEVELOPMENT
    for (const FKey& Key : {EKeys::M, EKeys::Six, EKeys::Seven})
    {
        InputComponent->BindKey(Key, IE_Released, this, &ThisClass::PracticeKey).bExecuteWhenPaused = true;
    }
#endif
    for (const FKey& Key : {EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton})
    {
        InputComponent->BindKey(Key, IE_Pressed, this, &ThisClass::CombatKey);
    }
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &ThisClass::ReleaseGuard);
    Player->OnDodgeRequested.BindUObject(this, &ThisClass::RequestRoll);
    bReady = true;
    Refresh();
    LogState(TEXT("Started"));
}

void AFFRegionSession::EndPlay(const EEndPlayReason::Type Reason)
{
    FinishManualSave();
#if UE_BUILD_DEVELOPMENT
    if (bPracticeMenu && PC.IsValid()) { PC->SetPause(false); }
#endif
    bReady = false;
    if (Player.IsValid()) { Player->OnDodgeRequested.Unbind(); }
    BossView->StopScene();
    if (Tablet.IsValid()) { Tablet->OnUse.Unbind(); }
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
#if UE_BUILD_DEVELOPMENT
    if (bPracticeMenu) { PracticeKey(Key); return; }
    if (bPracticing || (PC.IsValid() && PC->IsPaused())) { return; }
#endif
    if (BossScene)
    {
        if (Key == EKeys::Enter && (Progress.SeenScenes & BossScene)) { bSkipScene = true; }
        return;
    }
    if (bReady && !Mine->IsBusy() && TransitionFrame != GFrameCounter)
    {
        PendingKeys.AddUnique(Key);
    }
}

void AFFRegionSession::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    SaveWarningTime = FMath::Max(0.f, SaveWarningTime - DeltaSeconds);
    if (ManualSave.IsReady()) { FinishManualSave(); }
    if (!bReady || !Player.IsValid() || !State.IsValid() || !PC.IsValid() || !IsValid(Forge) || !IsValid(Deposit))
    {
        BossView->StopScene();
        bReady = false;
        SetActorTickEnabled(false);
        return;
    }
    if (BossScene)
    {
        AdvanceScene(DeltaSeconds);
        return;
    }
    FeedbackTime = FMath::Max(0.f, FeedbackTime - DeltaSeconds);
    const bool bHadVigor = VigorSeconds > 0.f;
#if UE_BUILD_DEVELOPMENT
    if (bPracticeMenu) { return; }
#endif
    if (!JourneySuspended()) { UpdateTime(DeltaSeconds); }
    RefreshTime -= DeltaSeconds;
    // Resolve the roll after this input frame's movement bindings, before either combatant ticks.
    if (bRollRequested)
    {
        bRollRequested = false;
        if (!bBuilding && !bSpecialties && !bAtForge && !OpenChest.IsValid() && !OpenAnchor.IsValid()
            && TransitionFrame != GFrameCounter && !Mine->IsRolling())
        {
            if (!Mine->Dodge())
            {
                Notify(TEXT("Cannot roll   /   Recover and check stamina"));
            }
            RefreshTime = 0.f;
        }
    }
#if UE_BUILD_DEVELOPMENT
    if (bPracticing)
    {
        UpdatePractice(DeltaSeconds);
        return;
    }
#endif
    UpdateMine(DeltaSeconds, bHadVigor);
    if (BossScene) { return; }
    if ((OpenAnchor.IsValid() && !Camp->InReach(*OpenAnchor.Get()))
        || (bAtForge && !InReach(*Forge)) || (OpenChest.IsValid() && !Camp->InReach(*OpenChest.Get())))
    {
        CloseMenu();
        Notify(TEXT("Left storage"));
    }
    for (const FKey& Key : PendingKeys)
    {
        HandleKey(Key);
    }
    if (!BossScene && (RefreshTime <= 0.f || !PendingKeys.IsEmpty()))
    {
        Refresh();
    }
    PendingKeys.Reset();
}

void AFFRegionSession::CloseMenu()
{
    bAtForge = false;
    OpenChest.Reset();
    OpenAnchor.Reset();
    bBuilding = false;
    bSpecialties = false;
    Camp->HidePreview();
    SelectedMaterial = EFFItem::Ore;
    RefreshTime = 0.f;
}

void AFFRegionSession::HandleKey(FKey Key)
{
    if (JourneySuspended() || !State->HasAuthority() || BossScene || Mine->IsBusy()
        || TransitionFrame == GFrameCounter || RockfallTime > 0.f)
    {
        return;
    }
    if (bBellPending)
    {
        if (Key == EKeys::F || Key == EKeys::J) { CommitBell(Key == EKeys::J); }
        else if (Key == EKeys::L || Key == EKeys::O) { Load(Key == EKeys::O); }
        return;
    }
    auto& Items = State->EditInventory();
    if (Key == EKeys::I || (Key == EKeys::Enter && OpenChest.IsValid()))
    {
        CloseMenu();
    }
    else if (Key == EKeys::P)
    {
        const bool bOpen = !bSpecialties;
        CloseMenu();
        bSpecialties = bOpen;
        FeedbackTime = 0.f;
    }
    else if (bSpecialties)
    {
        LearnSpecialty(Key);
    }
    else if (Key == EKeys::Y)
    {
        WaitAtFire();
    }
    else if (Key == EKeys::T)
    {
        DrinkTonic();
    }
    else if (Key == EKeys::Enter && OpenAnchor.IsValid())
    {
        Travel();
    }
    else if (Key == EKeys::F && AtBell() && !Progress.bBellSeal)
    {
        ChallengeBoss();
    }
    else if (Key == EKeys::F && CanChallenge())
    {
        CloseMenu();
        if (Mine->Start(IsNight()))
        {
            Sword->SetVisibility(false);
            Camp->SetCacheInteraction(false);
            EncounterLife = Camp->Home.Life;
            FeedbackTime = 0.f;
            LogState(TEXT("Challenged Warden"));
        }
        else
        {
            Notify(TEXT("Stand on the marked ground to challenge the Warden"));
        }
    }
    else if (Key == EKeys::H && (Player->GetActorLocation().X > 3800. || Player->GetActorLocation().Y > 2200.))
    {
        CloseMenu();
        Notify(TEXT("Build and craft only at the main base"));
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
                if (SelectedPiece == EFFPiece::Anchor && !bRemove)
                {
                    NotifyAward(TEXT("Home anchor built"), FFFRegionProgress::Anchor);
                }
                else
                {
                    Notify(FString::Printf(TEXT("%s %s"), Name, bRemove ? TEXT("removed and refunded") : TEXT("built")));
                }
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
            bSwordDrawn = false;
            Notify(Items.IsEquipped() ? TEXT("Iron sword equipped") : TEXT("Iron sword returned to pack"));
            LogState(TEXT("Changed equipment"));
        }
        else
        {
            Notify(Error.ToString());
        }
    }
    else if (Key == EKeys::R && !bAtForge && !OpenChest.IsValid() && !OpenAnchor.IsValid())
    {
        if (!Items.IsEquipped()) { Notify(TEXT("Equip a sword with G first")); }
        else
        {
            bSwordDrawn = !bSwordDrawn;
            Notify(bSwordDrawn ? TEXT("Sword drawn") : TEXT("Sword sheathed"));
        }
    }
    else if (Key == EKeys::V || Key == EKeys::R)
    {
        Transfer(Key == EKeys::R);
    }
    else if (bAtForge || OpenChest.IsValid() || OpenAnchor.IsValid())
    {
        if (Key == EKeys::Z || Key == EKeys::X)
        {
            constexpr EFFItem Materials[] = {EFFItem::Ore, EFFItem::Timber, EFFItem::Ember, EFFItem::Herb};
            const int32 Count = AtLocker() ? 3 : 4;
            int32 Current = 0;
            while (Current < Count && Materials[Current] != SelectedMaterial) { ++Current; }
            SelectedMaterial = Materials[(Current + (Key == EKeys::X ? 1 : Count - 1)) % Count];
        }
        else if (OpenChest.IsValid() && (Key == EKeys::One || Key == EKeys::Two))
        {
            SelectedMaterial = Key == EKeys::One ? EFFItem::Ore : EFFItem::Timber;
        }
        else if (bAtForge && InReach(*Forge)
            && (Key == EKeys::One || Key == EKeys::Two || Key == EKeys::Three || Key == EKeys::Four))
        {
            const EFFRecipe Recipe = Key == EKeys::One ? EFFRecipe::Forge : Key == EKeys::Two ? EFFRecipe::Temper
                : Key == EKeys::Three ? EFFRecipe::Brew : EFFRecipe::Repair;
            const FText Error = Items.TryCraft(Recipe, Progress.HasSmithing(), Items.GetRevision());
            if (!Error.IsEmpty())
            {
                Notify(Error.ToString());
                return;
            }
            if (Recipe == EFFRecipe::Forge)
            {
                NotifyAward(TEXT("Iron sword forged   /   G to equip"), FFFRegionProgress::Forge);
                LogState(TEXT("Forged"));
            }
            else if (Recipe == EFFRecipe::Temper)
            {
                Notify(TEXT("Tempered the iron sword with a Warden ember"));
                LogState(TEXT("Tempered"));
            }
            else if (Recipe == EFFRecipe::Brew)
            {
                Notify(TEXT("Stamina tonic brewed   /   T to drink"));
                LogState(TEXT("Brewed"));
            }
            else
            {
                Notify(TEXT("Sword repaired"));
                LogState(TEXT("Repaired"));
            }
        }
        else
        {
            Notify(TEXT("Close storage with I first"));
        }
    }
    else if (Key == EKeys::K || Key == EKeys::J)
    {
        FinishManualSave();
        Save(Key == EKeys::J, true);
    }
    else if (Key == EKeys::L || Key == EKeys::O)
    {
        Load(Key == EKeys::O);
    }
}

bool AFFRegionSession::InReach(const AActor& Site) const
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
    if (!bReady || JourneySuspended() || BossScene || bBellPending || Mine->IsBusy()
        || RockfallTime > 0.f || TransitionFrame == GFrameCounter
        || &User != State.Get() || !Player.IsValid() || !User.HasAuthority()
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
    if (Site.SiteId == MoonHerbId && !IsNight())
    {
        Notify(TEXT("Moon herbs bloom after dark"));
        return EFFInteractionResult::InvalidState;
    }
    const FText Error = Items.TryGather(Site.SiteId, Items.GetRevision());
    if (!Error.IsEmpty())
    {
        Notify(Error.ToString());
        return EFFInteractionResult::InvalidState;
    }
    Site.SetAvailable(false);
    NotifyAward(FString::Printf(TEXT("+%d   %s"), Items.GetYieldCount(Site.SiteId),
        Items.GetItem(Items.GetYieldItem(Site.SiteId)).Name), 1 << Site.SiteId);
    LogState(TEXT("Gathered"));
    return EFFInteractionResult::Success;
}

EFFInteractionResult AFFRegionSession::UsePiece(AFFPlayerState& User, AFFCampPiece& Piece)
{
    if (!bReady || JourneySuspended() || BossScene || bBellPending || Mine->IsBusy()
        || RockfallTime > 0.f || TransitionFrame == GFrameCounter
        || &User != State.Get() || !User.HasAuthority() || !Camp->InReach(Piece))
    {
        return EFFInteractionResult::InvalidState;
    }
    const bool bWasOpen = OpenChest.Get() == &Piece || OpenAnchor.Get() == &Piece;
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
            VigorSeconds = 600.f;
            UpdatePreparation();
            Notify(TEXT("Hearth's Vigor   /   +10 stamina, +10% recovery and XP for 10 min"));
            LogState(TEXT("Rested"));
        }
        else
        {
            Notify(TEXT("Build a campfire to rest at home"));
        }
        break;
    case EFFPiece::Anchor:
        if (!bWasOpen) { OpenAnchor = &Piece; }
        break;
    case EFFPiece::FieldAnchor:
    case EFFPiece::Cache:
        if (!bWasOpen) { return UseMinePiece(Piece); }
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
    const bool bLocker = AtLocker() && Camp->InReach(*OpenAnchor.Get());
    if (!bChest && !bLocker && !(bAtForge && InReach(*Forge)))
    {
        Notify(TEXT("Open storage with E"));
        return;
    }
    FFFInventory& Items = State->EditInventory();
    const FText Error = bLocker ? Camp->Home.TryMineStore(Items, SelectedMaterial, bDeposit, Items.GetRevision())
        : bChest ? Camp->Home.TryStore(Items, SelectedMaterial, bDeposit, Items.GetRevision())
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
        if (IsValid(Site) && Site != Forge && Site->SiteId != MoonHerbId && !Items.IsClaimed(Site->SiteId))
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
    if (!Home.Caches.IsEmpty())
    {
        const auto& Cache = Home.Caches.Last();
        const bool bCourt = Cache.Location.Y > 2200.;
        const bool bRoute = !bCourt && P.X < 1600. && Home.Has(EFFPiece::Anchor) && Cache.bHadFieldAnchor;
        Destination = bRoute ? Home.GetLocation(EFFPiece::Anchor) : Cache.Location;
        View.Goal = bCourt ? TEXT("Recover supplies at Bell Court")
            : bRoute ? TEXT("Use home anchor for recovery") : TEXT("Recover your supplies");
        if (bCourt && P.Y < 2100.)
        {
            Destination = P.X < 3000. ? FVector(3250, 0, 0) : FVector(3200, 1470, 0);
        }
    }
    else if (P.Y > 1100. && P.X > 1850.)
    {
        View.Goal = Progress.bBellSeal ? TEXT("Bell Court   /   Cleared") : TEXT("Challenge the Bellbreaker");
        Destination = Progress.bBellSeal ? FVector(3200, 1450, 0) : FVector(3200, 3000, 0);
    }
    else if (!Progress.bBellSeal && P.X > 2950. && P.X < 3750. && P.Y > -300.)
    {
        Destination = FVector(3200, 1420, 0);
        View.Goal = TEXT("Follow the bells to the court");
    }
    else if (P.X > 3750. || (Home.Has(EFFPiece::Anchor) && Items.IsEquipped() && !Home.bFieldActive))
    {
        if (!Home.bMineCleared)
        {
            View.Goal = TEXT("Optional   /   Face the Warden");
            Destination = FVector(5060, 0, 0);
        }
        else
        {
            View.Goal = Home.bFieldActive ? TEXT("Mine outpost") : TEXT("Claim the mine");
            Destination = FVector(6260, -580, 0);
        }
    }
    const FVector Delta = Destination - P;
    const double Angle = FRotator::NormalizeAxis(Delta.Rotation().Yaw - PC->GetControlRotation().Yaw);
    const TCHAR* Heading = FMath::Abs(Angle) < 18. ? TEXT("Ahead") : FMath::Abs(Angle) > 140.
        ? TEXT("Behind") : Angle < 0. ? TEXT("Left") : TEXT("Right");
    View.Bearing = Delta.Size2D() < 290. ? TEXT("Nearby")
        : FString::Printf(TEXT("%s %dm"), Heading, FMath::RoundToInt32(Delta.Size2D() / 100.));
    if (P.X > 1100. && !Items.IsClaimed(MoonHerbId))
    {
        View.Conditions = IsNight() ? TEXT("Moon herbs bloom by the covered path") : TEXT("Moon herbs bloom at night");
    }
    else if (P.Y < 0 && P.X < 1000. && !Progress.bReadText)
    {
        View.Conditions = TEXT("Look for an inscription near the forge");
    }
    else
    {
        View.Conditions = P.X > 1100. ? TEXT("Follow the trail to the mine") : TEXT("Home sites   /   Inside the gold outline");
    }
}

void AFFRegionSession::DescribeMenu(FFFRegionView& View)
{
    const auto& Items = State->GetInventory();
    if (bSpecialties || Mine->IsRolling()) { return; }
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
        View.Actions = FString::Printf(TEXT("[ Z / X ]   Select   /   %s\n[ R ]   Store one     [ V ]   Take one\n\n%s"),
            Items.GetItem(SelectedMaterial).Name, bAtForge
                ? TEXT("[ 1 ]   Forge sword     [ 2 ]   Temper\n[ 3 ]   Brew tonic         [ 4 ]   Repair")
                : TEXT("[ 1 ]    Iron ore       [ 2 ]    Timber"));
        if (bAtForge)
        {
            View.Detail = TEXT("Sword needs 2 ore and 1 timber. Brew with 2 herbs. Temper with Smithing and a Warden ember.");
        }
        else
        {
            View.Detail = TEXT("The home chest and forge store materials separately.");
        }
        if (SelectedMaterial == EFFItem::Ember || SelectedMaterial == EFFItem::Herb)
        {
            View.Detail = FString::Printf(TEXT("%s   /   Pack %d    Forge %d    Chest %d"), Items.GetItem(SelectedMaterial).Name,
                Items.GetCount(SelectedMaterial), Items.GetCount(SelectedMaterial, true), Camp->Home.GetStored(SelectedMaterial));
        }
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
                    : Site->SiteId == MoonHerbId ? (IsNight() ? TEXT("[ E ]   Gather moon herbs") : TEXT("Blooms at night"))
                    : Items.GetYieldItem(Site->SiteId) == EFFItem::Timber ? TEXT("[ E ]   Gather timber") : TEXT("[ E ]   Gather iron ore");
            }
            else if (Target == Tablet.Get())
            {
                View.Hint = Progress.bReadText ? TEXT("[ E ]   Read inscription again") : TEXT("[ E ]   Read ancient inscription");
            }
            else if (const auto* Piece = Cast<AFFCampPiece>(Target))
            {
                switch (Piece->GetKind())
                {
                case EFFPiece::Chest: View.Hint = TEXT("[ E ]   Open home chest"); break;
                case EFFPiece::Anchor: View.Hint = TEXT("[ E ]   Check home anchor"); break;
                case EFFPiece::FieldAnchor:
                    View.Hint = Camp->Home.bFieldActive ? TEXT("[ E ]   Mine locker and travel")
                        : Camp->Home.bMineCleared ? TEXT("[ E ]   Claim mine and unlock anchor") : TEXT("Defeat the Warden first");
                    break;
                case EFFPiece::Cache: View.Hint = TEXT("[ E ]   Recover dropped supplies"); break;
                case EFFPiece::Shelter: View.Hint = TEXT("[ E ]   Rest at home"); break;
                case EFFPiece::Fire:
                    View.Hint = IsNight() ? TEXT("[ E ]   Rest      [ Y ]   Wait for dawn") : TEXT("[ E ]   Rest      [ Y ]   Wait for night");
                    break;
                default: break;
                }
            }
        }
    }
}

void AFFRegionSession::Refresh()
{
    RefreshTime = .08f;
#if UE_BUILD_DEVELOPMENT
    if (JourneySuspended())
    {
        RefreshPractice();
        return;
    }
#endif
    FFFRegionView View;
    DescribeRoute(View);
    DescribeProgress(View);
    DescribeMenu(View);
    DescribeMine(View);
    DescribeBoss(View);
#if UE_BUILD_DEVELOPMENT
    if (!Mine->IsBusy() && !bBellPending) { View.Effects += TEXT("    [ M ]   Practice"); }
#endif
    if (View.Title.IsEmpty() && !Mine->IsFighting())
    {
        View.Bearing += FString::Printf(TEXT("   ·   RMB+Space Roll   ·   Stamina %d"), FMath::FloorToInt(Mine->Stamina()));
    }
    if (FeedbackTime > 0.f) { View.Feedback = Feedback; }
    const bool bEquipped = State->GetInventory().IsEquipped();
    if (!bEquipped) { bSwordDrawn = false; }
    Mine->RefreshExplorationSword(bSwordDrawn);
    Sword->SetVisibility(bEquipped && !bSwordDrawn && !Mine->IsBusy());
    if (bEquipped && View.Title.IsEmpty() && !Mine->IsFighting())
    {
        View.Bearing += bSwordDrawn ? TEXT("   /   R Sheathe") : TEXT("   /   R Draw");
    }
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
    return Slot.Replace(TEXT("FF_Region_Boss"), TEXT("FF_Region_Boss_Recovery"));
}

namespace
{
    FFRegionSave::EResult ReadJourney(const FString& SlotName, FFRegionSave::FRecord& Record, bool& bImport)
    {
        using FFRegionSave::EResult;
        EResult Result = FFRegionSave::Load(SlotName, Record);
        bImport = Result == EResult::Missing;
        // Do not fall through a damaged, protected or unknown format to a much older journey.
        for (const TCHAR* Earlier : {TEXT("FF_Region_Night"), TEXT("FF_Region_Mine"), TEXT("FF_Region_Home"), TEXT("FF_Region_Valley")})
        {
            if (Result != EResult::Missing) { break; }
            Result = FFRegionSave::Load(SlotName.Replace(TEXT("FF_Region_Boss"), Earlier), Record);
        }
        return Result;
    }
}

void AFFRegionSession::ReportSave(bool bRecovery, const FString& Snapshot)
{
    Notify(bRecovery ? TEXT("Recovery copy saved") : TEXT("Journey saved"));
    UE_LOG(LogFFRegion, Display, TEXT("%s | %s"), bRecovery ? TEXT("Saved copy") : TEXT("Saved"), *Snapshot);
}

void AFFRegionSession::ReportManualSaveFailure()
{
    Notify(TEXT("Could not verify the save"));
    // Other notifications can replace Feedback before the next load request.
    SaveWarningTime = FeedbackTime;
    ConfirmLoadKey = FKey();
}

void AFFRegionSession::FinishManualSave()
{
    if (!HasPendingManualSave()) { return; }
    if (ManualSave.Finish() == FFRegionSave::EResult::Success)
    {
        // Only a verified K can switch checkpoints away from a loaded recovery copy.
        if (!bSavingRecovery) { bCheckpointRecovery = false; }
        SaveWarningTime = 0.f;
        ReportSave(bSavingRecovery, PendingSaveLog);
    }
    else
    {
        ReportManualSaveFailure();
        UE_LOG(LogFFRegion, Warning, TEXT("Manual save verification failed for %s"), *GetSlot(bSavingRecovery));
    }
    PendingSaveLog.Reset();
}

bool AFFRegionSession::Save(bool bRecovery, bool bManual)
{
    if (JourneySuspended()) { return false; }
    if (!State->HasAuthority() || Mine->IsBusy() || RockfallTime > 0.f || Player->GetActorLocation().X > 7040.
        || !Player->GetCharacterMovement()->IsMovingOnGround()
        || !IsSafePosition(Player->GetActorLocation()))
    {
        Notify(TEXT("Stand on clear ground to save"));
        return false;
    }
    FFRegionSave::FRecord Record;
    Record.WorldId = WorldId;
    Record.PlayerId = State->GetPersistentPlayerId();
    Record.Position = Player->GetActorLocation();
    Record.Yaw = PC->GetControlRotation().Yaw;
    Record.Inventory = State->GetInventory();
    Record.Home = Camp->Home;
    Record.Home.Position = Record.Position;
    Record.VigorSeconds = VigorSeconds;
    Record.TonicSeconds = TonicSeconds;
    Record.Progress = Progress;
    Record.Health = Mine->Health();
    const FString TargetSlot = GetSlot(bRecovery);
    FFRegionSave::FRecord Source;
    bool bImport = false;
    const auto Prior = ReadJourney(TargetSlot, Source, bImport);
    if (Prior != FFRegionSave::EResult::Missing && (Source.WorldId != Record.WorldId || Source.PlayerId != Record.PlayerId))
    {
        Notify(bRecovery ? TEXT("Load your existing copy with O first") : TEXT("Load with L first. Existing journey preserved."));
        return false;
    }
    const auto Result = FFRegionSave::Save(TargetSlot, Record, bManual ? &ManualSave : nullptr);
    switch (Result)
    {
    case FFRegionSave::EResult::Pending:
        bSavingRecovery = bRecovery;
        PendingSaveLog = DescribeState();
        Notify(bRecovery ? TEXT("Saving recovery copy...") : TEXT("Saving journey..."));
        return false; // The request has started but has not been verified.
    case FFRegionSave::EResult::Success:
        ReportSave(bRecovery, DescribeState());
        return true;
    case FFRegionSave::EResult::Protected:
        Notify(bRecovery ? TEXT("Recovery files protected") : TEXT("Save protected. Use J for a copy."));
        break;
    case FFRegionSave::EResult::Invalid:
        Notify(bRecovery ? TEXT("Recovery slot unavailable. Try O to load.") : TEXT("Load with L before saving. Existing files preserved."));
        break;
    default:
        if (bManual && Result == FFRegionSave::EResult::WriteFailed) { ReportManualSaveFailure(); }
        else { Notify(TEXT("Could not verify the save")); }
        break;
    }
    return false;
}

void AFFRegionSession::Load(bool bRecovery)
{
    if (JourneySuspended() || Mine->IsBusy()) { return; }
    FinishManualSave();
    const FKey LoadKey = bRecovery ? EKeys::O : EKeys::L;
    if (SaveWarningTime > 0.f && ConfirmLoadKey != LoadKey)
    {
        ConfirmLoadKey = LoadKey;
        TransitionFrame = GFrameCounter; // Require a separate input frame to confirm.
        Notify(bRecovery ? TEXT("Save unverified. Press O again to load.")
            : TEXT("Save unverified. Press L again to load."));
        FeedbackTime = SaveWarningTime; // The prompt expires with the original warning.
        return;
    }
    using FFRegionSave::EResult;
    FFRegionSave::FRecord Record;
    const FString TargetSlot = GetSlot(bRecovery);
    bool bImport = false;
    const EResult Result = ReadJourney(TargetSlot, Record, bImport);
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
    if (Record.Position.X > 7040. || !IsSafePosition(Record.Position, true)
        || !Player->TeleportTo(Record.Position, Facing, false, true))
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
    SaveWarningTime = 0.f;
    bBellPending = bWaitingToLand = false;
    bCheckpointRecovery = bRecovery;
    Progress = Record.Progress;
    BossView->ShowFracture(Progress.bBellSeal);
    VigorSeconds = Record.VigorSeconds;
    TonicSeconds = Record.TonicSeconds;
    UpdatePreparation();
    bSwordDrawn = false;
    Mine->Reset(Record.Health);
    PendingCheckpoint.Reset();
    TransitionFrame = GFrameCounter;
    Player->GetCharacterMovement()->StopMovementImmediately();
    Player->StopJumping();
    PC->SetControlRotation(Facing);
    WorldId = Record.WorldId;
    RefreshSites();
    UpdateLighting();
    LogState(bRecovery ? TEXT("Loaded copy") : TEXT("Loaded"));
    if (bImport)
    {
        Notify(bRelocate ? TEXT("Trail changed. Returned to camp with your supplies. Original preserved.")
            : TEXT("Journey imported. Original preserved. K saves your new journey."));
    }
    else if (Result == EResult::Protected)
    {
        Notify(bRecovery ? TEXT("Recovery copy loaded read-only") : TEXT("Protected save loaded. Use J for a copy."));
    }
    else if (Result == EResult::Recovered)
    {
        Notify(TEXT("Recovered the last intact save"));
    }
#if UE_BUILD_DEVELOPMENT
    else if (!bRecovery && Progress.bBellSeal)
    {
        Notify(TEXT("Journey restored. Bellbreaker defeated.   [ M ] then [ 2 ]   Practice"));
    }
#endif
    else
    {
        Notify(bRecovery ? TEXT("Recovery restored   /   Checkpoints stay in this copy until K") : TEXT("Journey restored"));
    }
}

void AFFRegionSession::LogState(const TCHAR* Event) const
{
    UE_LOG(LogFFRegion, Display, TEXT("%s | %s"), Event, *DescribeState());
}

FString AFFRegionSession::DescribeState() const
{
    const auto& Items = State->GetInventory();
    return FString::Printf(TEXT("world=%s player=%s %s pack=%d stash=%d depleted=%d wood=%d chest=%d pieces=%d equipped=%d vigor=%.1f cleared=%d claimed=%d locker=%d ember=%d life=%d caches=%d wear=%d hp=%.0f clock=%.1f night=%d herbs=%d tonic=%d duration=%.1f text=%d choices=%d xp=%.1f quality=%d seal=%d scenes=%d"),
        *WorldId.ToString(), *State->GetPersistentPlayerId().ToString(), *Player->GetActorLocation().ToString(),
        Items.GetCount(EFFItem::Ore), Items.GetCount(EFFItem::Ore, true), Items.IsClaimed(IronId),
        Items.GetCount(EFFItem::Timber), Camp->Home.GetStored(EFFItem::Ore),
        static_cast<int32>(Algo::CountIf(Camp->Home.PieceIds, [](const FGuid& Id) { return Id.IsValid(); })),
        Items.IsEquipped(), VigorSeconds, Camp->Home.bMineCleared, Camp->Home.bFieldActive,
        Camp->Home.MineStored[static_cast<int32>(EFFItem::Ember)], Items.GetCount(EFFItem::Ember),
        Camp->Home.Life, Camp->Home.Caches.Num(), Items.GetDurability(), Mine->Health(),
        Camp->Home.ClockSeconds, IsNight(), Items.GetCount(EFFItem::Herb), Items.GetCount(EFFItem::Tonic),
        TonicSeconds, Progress.bReadText, Progress.Choices,
        Progress.XPTenths(Progress.Awards(Items, Camp->Home)) / 10., Items.GetQuality(), Progress.bBellSeal, Progress.SeenScenes);
}
