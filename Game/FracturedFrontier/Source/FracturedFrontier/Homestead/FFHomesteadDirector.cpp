#include "Homestead/FFHomesteadDirector.h"

#include "Camera/CameraComponent.h"
#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelArena.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InputComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFCampHUD.h"
#include "Homestead/FFCampPiece.h"
#include "Persistence/FFWorkshopSaveGame.h"
#include "Player/FFPlayerState.h"
#include "Workshop/FFWorkshop.h"
#include "Workshop/FFWorkshopSite.h"

namespace
{
    constexpr double DayLength = 240.;
    const FVector MeadowStart(-3100, 0, 100);
    const FKey BuildKeys[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five};
}

AFFHomesteadDirector::AFFHomesteadDirector()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("FieldAnchorSite")));
    Gate = CreateDefaultSubobject<UBoxComponent>(TEXT("CourtBoundary"));
    Gate->SetupAttachment(RootComponent);
    Gate->SetBoxExtent(FVector(35, 620, 400));
    Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Gate->SetCollisionResponseToAllChannels(ECR_Ignore);
    Gate->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Gate->SetGenerateOverlapEvents(false);
}

void AFFHomesteadDirector::Initialize(AFFDuelArena& Duel)
{
    Arena = &Duel;
    Home.Owner = Arena->State->GetPersistentPlayerId();
    Gate->SetWorldLocation(FVector(-1340, 0, 350));
    for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
    {
        Sun = It->FindComponentByClass<UDirectionalLightComponent>();
        break;
    }
    for (const FKey& Key : {EKeys::H, EKeys::M, EKeys::Five, EKeys::Enter, EKeys::BackSpace})
    {
        Arena->InputComponent->BindKey(Key, IE_Released, Arena.Get(), &AFFDuelArena::QueueMenuKey);
    }
    HUD = CreateWidget<UFFCampHUD>(Arena->PC.Get(), CampHUDClass);
    if (ensure(HUD))
    {
        HUD->AddToViewport(2);
    }
    SetLighting();
    Rebuild();
    if (UFFWorkshopSaveGame::ExistsHome(false, Arena->Slot) || UFFWorkshopSaveGame::ExistsHome(true, Arena->Slot))
    {
        Arena->Notify(TEXT("Continue with L or load a recovery copy with O."));
        Arena->FeedbackTime = 12.f;
    }
}

void AFFHomesteadDirector::EndPlay(const EEndPlayReason::Type Reason)
{
    CloseMenu();
    if (HUD) { HUD->RemoveFromParent(); }
    Super::EndPlay(Reason);
}

AFFCampPiece* AFFHomesteadDirector::Spawn(EFFPiece Kind, FVector WorldPosition, bool bPreview)
{
    auto* Part = GetWorld()->SpawnActor<AFFCampPiece>(WorldPosition, FRotator::ZeroRotator);
    if (ensure(Part))
    {
        Part->Configure(Kind, bPreview);
        if (!bPreview)
        {
            Part->OnUse.BindUObject(this, &ThisClass::Use);
            Pieces.Add(Part);
        }
    }
    return Part;
}

void AFFHomesteadDirector::Rebuild()
{
    // Reconstruct presentation only from committed records. Never grant items from actor presence.
    for (AFFCampPiece* Part : Pieces)
    {
        if (IsValid(Part)) { Part->Destroy(); }
    }
    Pieces.Reset();
    if (auto* Field = Spawn(EFFPiece::FieldAnchor, GetActorLocation()))
    {
        Field->SetActive(Home.bFieldActive);
    }
    for (int32 Index = 0; Index < Home.PieceCount; ++Index)
    {
        const auto Kind = static_cast<EFFPiece>(Index);
        if (Home.Has(Kind)) { Spawn(Kind, Home.GetLocation(Kind)); }
    }
    for (const auto& Cache : Home.Caches)
    {
        if (auto* Marker = Spawn(EFFPiece::Cache, Cache.Location))
        {
            Marker->CacheId = Cache.Id;
        }
    }
    Delay = 0.f;
}

bool AFFHomesteadDirector::CanAct() const
{
    return IsValid(Arena) && Arena->State.IsValid() && Arena->State->HasAuthority()
        && Arena->State->GetPersistentPlayerId() == Home.Owner && Arena->Player.IsValid()
        && Arena->Round != EFFDuelState::Fighting && Arena->PlayerCombat->IsAlive() && Arena->PlayerCombat->IsIdle();
}

bool AFFHomesteadDirector::CanReach(const AFFCampPiece& Piece) const
{
    if (!CanAct() || !Pieces.Contains(&Piece)) { return false; }
    const FVector From = Arena->Player->GetActorLocation();
    const FVector To = Piece.GetActorLocation() + FVector(0, 0, 85);
    const double Range = Arena->Workshop->Character->GetInteractionRange();
    const bool bLarge = Piece.GetKind() <= EFFPiece::Shelter;
    if (FVector::Dist(From, To) > Range + (bLarge ? 155 : 65)) { return false; }
    FHitResult Hit;
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(FFHomeReach), false, Arena->Player.Get());
    return !GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params) || Hit.GetActor() == &Piece;
}

void AFFHomesteadDirector::CloseMenu()
{
    Menu = EFFCampMenu::Closed;
    Source.Reset();
    if (IsValid(Preview)) { Preview->Destroy(); }
    Preview = nullptr;
    Delay = 0.f;
}

void AFFHomesteadDirector::Show(EFFCampMenu Mode, AFFCampPiece* From)
{
    CloseMenu();
    Arena->bShowSkills = false;
    Arena->Workshop->ClosePack();
    Menu = Mode;
    Source = From;
    Row = 0;
    Arena->FeedbackTime = 0.f;
}

bool AFFHomesteadDirector::HandleKey(FKey Key)
{
    if (Arena->Round == EFFDuelState::Lost)
    {
        return true; // No save, load or menu operation can split the death checkpoint.
    }
    if (Key == EKeys::I || Key == EKeys::P)
    {
        CloseMenu();
        return false;
    }
    if (!CanAct()) { return false; }
    if (Key == EKeys::H || Key == EKeys::M)
    {
        const auto Next = Key == EKeys::H ? EFFCampMenu::Build : EFFCampMenu::Routes;
        if (Menu == Next) { CloseMenu(); }
        else { Show(Next); }
        return true;
    }
    if (Menu == EFFCampMenu::Closed || Key == EKeys::K || Key == EKeys::L || Key == EKeys::J || Key == EKeys::O)
    {
        return false;
    }
    Delay = 0.f;
    const int32 Number = MakeArrayView(BuildKeys).IndexOfByKey(Key);
    if (Menu == EFFCampMenu::Routes && (Key == EKeys::Z || Key == EKeys::X))
    {
        const int32 Pages = FMath::Max(1, FMath::DivideAndRoundUp(Home.Caches.Num(), 4));
        Row = (Row + (Key == EKeys::X ? 1 : Pages - 1)) % Pages;
    }
    else if (Menu == EFFCampMenu::Build)
    {
        if (Number != INDEX_NONE)
        {
            Selected = static_cast<EFFPiece>(Number);
            Arena->FeedbackTime = 0.f;
        }
        else if (Key == EKeys::Enter || Key == EKeys::BackSpace) { Build(Key == EKeys::BackSpace); }
    }
    else if (Menu == EFFCampMenu::Storage)
    {
        if (Number >= 0 && Number < 4) { Row = Number; }
        else if (Key == EKeys::Z || Key == EKeys::X) { Row = (Row + (Key == EKeys::X ? 1 : 3)) % 4; }
        else if (Key == EKeys::R || Key == EKeys::V) { Store(Key == EKeys::R); }
        else if (Key == EKeys::Enter) { CloseMenu(); }
    }
    else if (Key == EKeys::Enter)
    {
        if (Menu == EFFCampMenu::Travel) { Travel(); }
        else { CloseMenu(); }
    }
    return true;
}

FText AFFHomesteadDirector::Placement(FVector& Point) const
{
    const FVector From = Arena->Player->GetActorLocation();
    const FRotator Yaw(0, Arena->PC->GetControlRotation().Yaw, 0);
    Point = (From + Yaw.Vector() * (Selected <= EFFPiece::Shelter ? 475. : 325.)).GridSnap(25.);
    Point.Z = 0;
    if (!CanAct() || !Arena->Player->GetCharacterMovement()->IsMovingOnGround())
    {
        return FText::FromString(TEXT("Stand on level ground."));
    }
    if (Selected == EFFPiece::Shelter && Home.Has(EFFPiece::Foundation))
    {
        const FVector Base = Home.GetLocation(EFFPiece::Foundation);
        if (FVector::Dist2D(Base, Point) > 240. || FVector::Dist2D(Base, From) > 540.)
        {
            return FText::FromString(TEXT("Face your nearby foundation."));
        }
        Point = Base;
    }
    const FText Error = Home.CheckPlacement(Selected, Point);
    if (!Error.IsEmpty()) { return Error; }

    const double Radius = Home.GetRadius(Selected);
    const double Half = Selected <= EFFPiece::Shelter ? 145. : 60.;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(FFBuild), false, Arena->Player.Get());
    if (FVector::Dist2D(From, Point) < Radius + 45. ||
        GetWorld()->OverlapBlockingTestByChannel(Point + FVector(0, 0, 145), FQuat::Identity, ECC_Pawn,
            FCollisionShape::MakeBox(FVector(Half, Half, 138)), Query) ||
        GetWorld()->LineTraceTestByChannel(From, Point + FVector(0, 0, 68), ECC_Pawn, Query))
    {
        return FText::FromString(TEXT("Keep the site and path clear."));
    }
    for (double X : {-Half, Half})
    {
        for (double Y : {-Half, Half})
        {
            FHitResult Ground;
            const FVector Corner = Point + FVector(X, Y, 0);
            if (!GetWorld()->LineTraceSingleByChannel(Ground, Corner + FVector(0, 0, 45), Corner - FVector(0, 0, 30),
                ECC_Pawn, Query) || Ground.ImpactNormal.Z < .96 || FMath::Abs(Ground.ImpactPoint.Z) > 5.)
            {
                return FText::FromString(TEXT("Uneven or unsupported ground."));
            }
        }
    }
    if (!Arena->State->GetInventory().GetCount(Home.GetCost(Selected)))
    {
        return FText::FromString(Selected <= EFFPiece::Chest ? TEXT("Carry one timber.") : TEXT("Carry one iron ore."));
    }
    return FText::GetEmpty();
}

void AFFHomesteadDirector::Build(bool bRemove)
{
    auto& Items = Arena->State->EditInventory();
    FText Error;
    if (bRemove)
    {
        const auto* Part = Pieces.FindByPredicate([this](const auto& P) { return P->GetKind() == Selected; });
        if (!Part || !CanReach(**Part))
        {
            Arena->Notify(TEXT("Move closer to the piece to dismantle it."));
            return;
        }
        Error = Home.TryDismantle(Items, Selected, Items.GetRevision());
    }
    else
    {
        FVector Point;
        Error = Placement(Point);
        if (Error.IsEmpty())
        {
            Error = Home.TryBuild(Items, Selected, Point, Items.GetRevision());
        }
    }
    if (!Error.IsEmpty())
    {
        Arena->Notify(Error.ToString());
        return;
    }
    Rebuild();
    Arena->Notify(bRemove ? TEXT("Dismantled. Material returned.") :
        Selected == EFFPiece::Anchor ? TEXT("Home anchor built. Respawn set.") : TEXT("Built. Select another piece or press H."));
    if (!bRemove)
    {
        for (int32 I = 0; I < Home.PieceCount; ++I)
        {
            if (!Home.Has(static_cast<EFFPiece>(I)))
            {
                Selected = static_cast<EFFPiece>(I);
                return;
            }
        }
        CloseMenu();
    }
}

void AFFHomesteadDirector::Store(bool bDeposit)
{
    if (!Source.IsValid() || Source->GetKind() != EFFPiece::Chest || !CanReach(*Source.Get()))
    {
        CloseMenu();
        Arena->Notify(TEXT("Move closer to your chest."));
        return;
    }
    auto& Items = Arena->State->EditInventory();
    const FText Error = Home.TryStore(Items, static_cast<EFFItem>(Row), bDeposit, Items.GetRevision());
    Arena->Notify(Error.IsEmpty() ? (bDeposit ? TEXT("Stored one material.") : TEXT("Retrieved one material.")) : Error.ToString());
}

void AFFHomesteadDirector::Rest(bool bPassTime)
{
    if (bPassTime)
    {
        const double WakeTime = Available(5) ? 12. : 132.;
        const float Elapsed = static_cast<float>(FMath::Fmod(WakeTime + DayLength - Home.ClockSeconds, DayLength));
        Home.ClockSeconds = WakeTime;
        Arena->Workshop->TonicRemaining = FMath::Max(0.f, Arena->Workshop->TonicRemaining - Elapsed);
        SetLighting();
        Arena->Workshop->RefreshSites();
    }
    Arena->RefreshBonuses();
    Arena->PlayerCombat->ResetCombat();
    Arena->Notify(!bPassTime ? TEXT("Sheltered. Health and stamina restored.")
        : Available(5) ? TEXT("Rested until night. Moon herbs are in bloom.") : TEXT("Rested until morning."));
}

EFFInteractionResult AFFHomesteadDirector::Use(AFFPlayerState& Player, AFFCampPiece& Piece)
{
    if (&Player != Arena->State.Get() || !CanReach(Piece)) { return EFFInteractionResult::InvalidState; }
    const auto Kind = Piece.GetKind();
    Show(EFFCampMenu::Closed);
    if (Kind == EFFPiece::Chest) { Show(EFFCampMenu::Storage, &Piece); }
    else if (Kind == EFFPiece::Foundation) { Show(EFFCampMenu::Build); Selected = EFFPiece::Shelter; }
    else if (Kind == EFFPiece::Fire || Kind == EFFPiece::Shelter) { Rest(Kind == EFFPiece::Fire); }
    else if (Kind == EFFPiece::FieldAnchor && !Home.bFieldActive)
    {
        Home.bFieldActive = true;
        Piece.SetActive(true);
        Arena->Notify(TEXT("Court anchor activated. M shows routes."));
    }
    else if (Kind == EFFPiece::Anchor || Kind == EFFPiece::FieldAnchor)
    {
        Show(EFFCampMenu::Travel, &Piece);
    }
    else if (Kind == EFFPiece::Cache)
    {
        auto& Items = Player.EditInventory();
        const FGuid Id = Piece.CacheId;
        const FText Error = Home.TryRecover(Items, Id, Items.GetRevision());
        if (!Error.IsEmpty())
        {
            Arena->Notify(Error.ToString());
            return EFFInteractionResult::InvalidState;
        }
        const bool bRemains = Home.Caches.ContainsByPredicate([&Id](const auto& C) { return C.Id == Id; });
        if (!bRemains)
        {
            Pieces.Remove(&Piece);
            Piece.Destroy();
        }
        Arena->Notify(bRemains ? TEXT("Pack full. Remaining items stay here.") : TEXT("Death cache recovered."));
        Checkpoint(bUsingCopy, true);
    }
    return EFFInteractionResult::Success;
}

bool AFFHomesteadDirector::SafeFloor(FVector Point, FVector& Out, bool bCache) const
{
    Point.Z = 0;
    if (!Home.InWorld(Point)) { return false; }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(FFArrival), false, Arena->Player.Get());
    FHitResult Floor;
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Point + FVector(0, 0, 175), Point - FVector(0, 0, 25), ECC_Pawn, Query)
        || Floor.ImpactNormal.Z < .9 || FMath::Abs(Floor.ImpactPoint.Z) > 8.)
    {
        return false;
    }

    const auto* Capsule = Arena->Player->GetCapsuleComponent();
    const double Half = Capsule->GetScaledCapsuleHalfHeight();
    const FVector Center = Floor.ImpactPoint + FVector(0, 0, Half + 4.);
    if (GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, ECC_Pawn,
            FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius() + 3.f, Half), Query))
    {
        return false;
    }
    // The opponent returns to this start after a defeat or a load.
    if (FVector::Dist2D(Point, Arena->GetActorLocation()) < 120.) { return false; }
    if (bCache)
    {
        if (FVector::Dist2D(Point, GetActorLocation()) < 155. || Point.Size2D() > 1280.) { return false; }
        for (const auto& Cache : Home.Caches)
        {
            if (FVector::Dist2D(Point, Cache.Location) < 135.) { return false; }
        }
        for (const auto& Node : Arena->Workshop->Sites)
        {
            if (IsValid(Node) && FVector::Dist2D(Point, Node->GetActorLocation()) < 175.) { return false; }
        }
    }
    Out = bCache ? Point : Center;
    return true;
}

bool AFFHomesteadDirector::Landing(FVector Center, FVector& Out, bool bCache) const
{
    if (bCache && SafeFloor(Center, Out, true)) { return true; }
    const int32 Rings = bCache ? 6 : 2;
    for (int32 Ring = 0; Ring < Rings; ++Ring)
    {
        for (int32 Index = 0; Index < 12; ++Index)
        {
            const FVector Offset = FVector(-225. - 75. * Ring, -86, 0).RotateAngleAxis(30. * Index, FVector::UpVector);
            const FVector Point = Center + Offset;
            if (SafeFloor(Point, Out, bCache)) { return true; }
        }
    }
    return false;
}

bool AFFHomesteadDirector::RespawnPoint(FVector& Out) const
{
    return (Home.Has(EFFPiece::Anchor) && Landing(Home.GetLocation(EFFPiece::Anchor), Out))
        || SafeFloor(MeadowStart, Out) || Landing(MeadowStart, Out);
}

bool AFFHomesteadDirector::PrepareChallenge()
{
    // Reserve enough counter space for all possible damaging blows and one death.
    const auto& Pack = Arena->State->GetInventory();
    if (!Home.IsValid(Pack) || Home.Life >= MAX_int32 - 1 || Pack.GetRevision() >= MAX_int32 - 64)
    {
        Arena->Notify(TEXT("Save state cannot support a duel. Load a copy."));
        return false;
    }
    if (!CanAct() || Arena->Player->GetActorLocation().Size2D() > 760.)
    {
        Arena->Notify(TEXT("Stand inside the gold ring to duel."));
        return false;
    }
    CloseMenu();
    EncounterLife = Home.Life;
    Gate->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    for (AFFCampPiece* Part : Pieces)
    {
        // Interactable proxies must not obstruct sword sweeps.
        if (Part->GetKind() == EFFPiece::Cache) { Part->SetActorEnableCollision(false); }
    }
    return true;
}

void AFFHomesteadDirector::FinishChallenge(bool bWon)
{
    Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    for (AFFCampPiece* Part : Pieces) { Part->SetActorEnableCollision(true); }
    if (!bWon)
    {
        Arena->Notify(TEXT("Defeated. Returning to safety..."));
        RespawnDelay = 1.4f;
    }
}

void AFFHomesteadDirector::Respawn()
{
    // Wait until combat callbacks have unwound. Commit only after both destinations are safe.
    FVector Arrival, Drop;
    if (!RespawnPoint(Arrival) || !Landing(Arena->Player->GetActorLocation(), Drop, true))
    {
        Arena->Notify(TEXT("Finding a safe respawn point..."));
        RespawnDelay = 1.f;
        return;
    }
    auto& Items = Arena->State->EditInventory();
    const int32 Before = Home.Caches.Num();
    const FText Error = Home.TryDeath(Items, EncounterLife, Drop);
    if (!Error.IsEmpty())
    {
        Arena->Notify(Error.ToString());
        RespawnDelay = 1.f;
        return;
    }
    EncounterLife = 0;
    Arena->ResetArena(-1.f, &Arrival);
    Rebuild();
    Arena->Notify(Home.Caches.Num() > Before ? TEXT("Resources dropped. M shows the route back.")
        : TEXT("Respawned. No carried resources to drop."));
    Checkpoint(bUsingCopy, true);
}

void AFFHomesteadDirector::Travel()
{
    if (!Source.IsValid() || !CanReach(*Source.Get()) || !Home.Has(EFFPiece::Anchor) || !Home.bFieldActive)
    {
        Arena->Notify(TEXT("Build at home and activate the court anchor."));
        return;
    }
    const bool bOutbound = Source->GetKind() == EFFPiece::Anchor;
    if (!bOutbound && Source->GetKind() != EFFPiece::FieldAnchor) { return; }
    const FVector Target = bOutbound ? GetActorLocation() : Home.GetLocation(EFFPiece::Anchor);
    FVector Arrival;
    if (!Landing(Target, Arrival))
    {
        Arena->Notify(TEXT("Arrival blocked. Travel cancelled."));
        return;
    }
    auto* Pawn = Arena->Player.Get();
    if (!Pawn->SetActorLocation(Arrival, false, nullptr, ETeleportType::TeleportPhysics))
    {
        Arena->Notify(TEXT("Travel failed. Try again."));
        return;
    }
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    Pawn->ConsumeMovementInputVector();
    Arena->PC->SetControlRotation(FRotator(-15, 0, 0));
    CloseMenu();
    Arena->Notify(bOutbound ? TEXT("Court anchor. Continue on foot.") : TEXT("Returned to your home anchor."));
}

void AFFHomesteadDirector::SetLighting()
{
    if (!Sun) { return; }
    const float Daylight = FMath::Clamp(.5f + 2.f * FMath::Sin(static_cast<float>(Home.ClockSeconds / DayLength * TWO_PI)), 0.f, 1.f);
    Sun->SetIntensity(FMath::Lerp(1.15f, 8.5f, Daylight));
    Sun->SetLightColor(FMath::Lerp(FLinearColor(.20f, .36f, .94f), FLinearColor(1.f, .79f, .58f), Daylight));
    // Preserve the visible night contrast when the default camera adapts to the moonlight.
    auto& Exposure = Arena->Workshop->Character->GetFollowCamera()->PostProcessSettings;
    Exposure.bOverride_AutoExposureBias = true;
    Exposure.AutoExposureBias = FMath::Lerp(-2.15f, 1.f, Daylight);
}

void AFFHomesteadDirector::Update(float DeltaSeconds)
{
    const bool bNight = Available(5);
    Home.ClockSeconds = FMath::Fmod(Home.ClockSeconds + DeltaSeconds, DayLength);
    if (bNight != Available(5)) { Arena->Workshop->RefreshSites(); }
    if (Arena->Round == EFFDuelState::Lost)
    {
        RespawnDelay -= DeltaSeconds;
        if (RespawnDelay <= 0.f) { Respawn(); }
    }
    AutoSaveDelay -= DeltaSeconds;
    if (AutoSaveDelay <= 0.f && CanAct() && Arena->Player->GetCharacterMovement()->IsMovingOnGround())
    {
        Checkpoint(bUsingCopy, true);
    }
    Delay -= DeltaSeconds;
    if (Delay <= 0.f)
    {
        if ((Menu == EFFCampMenu::Storage || Menu == EFFCampMenu::Travel) &&
            (!Source.IsValid() || !CanReach(*Source.Get())))
        {
            CloseMenu();
        }
        SetLighting();
        RefreshPanel();
        Delay = Menu == EFFCampMenu::Build ? .04f : .15f;
    }
}

bool AFFHomesteadDirector::Checkpoint(bool bCopy, bool bAutomatic)
{
    AutoSaveDelay = 90.f;
    FFFHomestead Snapshot = Home;
    Snapshot.Position = Arena->Player->GetActorLocation();
    const auto Result = UFFWorkshopSaveGame::SaveHome(*Arena->State.Get(), Snapshot, Arena->PlayerCombat->GetHealth(),
        Arena->BaseHealth, Arena->Workshop->TonicRemaining, bCopy, Arena->Slot);
    if (Result != EFFWorkshopSaveResult::Success)
    {
        Arena->Notify(Result == EFFWorkshopSaveResult::WriteFailed ? TEXT("Save failed verification. Check disk space.")
            : bCopy ? TEXT("Copy protected. O loads the existing copy.") : TEXT("Save protected. L to load or J for a copy."));
        return false;
    }
    bUsingCopy = bCopy;
    Home.Position = Snapshot.Position;
    if (!bAutomatic)
    {
        Arena->Notify(bCopy ? TEXT("Home recovery copy saved.") : TEXT("Home and journey saved."));
    }
    return true;
}

void AFFHomesteadDirector::Save(bool bRecovery)
{
    if (CanAct() && Arena->Player->GetCharacterMovement()->IsMovingOnGround())
    {
        Checkpoint(bRecovery, false);
    }
    else { Arena->Notify(TEXT("Stand safely on the ground to save.")); }
}

void AFFHomesteadDirector::Load(bool bRecovery)
{
    if (!CanAct()) { return; }
    // The reserved start cannot be built on. Check it before replacing any live records.
    FVector SafeStart;
    if (!SafeFloor(MeadowStart, SafeStart))
    {
        Arena->Notify(TEXT("Starting ground is blocked. Load cancelled."));
        return;
    }
    float Health = 0.f;
    float Remaining = 0.f;
    const auto Result = UFFWorkshopSaveGame::LoadHome(*Arena->State.Get(), Home, Arena->BaseHealth, Health,
        Remaining, bRecovery, Arena->Slot);
    if (!UFFWorkshopSaveGame::DidLoad(Result))
    {
        Arena->Notify(Result == EFFWorkshopSaveResult::Missing ? TEXT("No home save here.") : TEXT("No valid home save. Progress unchanged."));
        return;
    }
    bUsingCopy = bRecovery;
    AutoSaveDelay = 90.f;
    CloseMenu();
    // A later layout can block an old drop. Preserve its identity and contents, and
    // find distinct walkable ground in the court before rebuilding its marker.
    auto Drops = MoveTemp(Home.Caches);
    Home.Caches.Reset();
    for (auto& Drop : Drops)
    {
        FVector SafeDrop;
        if (Landing(Drop.Location, SafeDrop, true) || Landing(FVector::ZeroVector, SafeDrop, true))
        {
            Drop.Location = SafeDrop;
        }
        Home.Caches.Add(MoveTemp(Drop));
    }
    Rebuild();
    SetLighting();
    FVector Arrival;
    if (!SafeFloor(Home.Position, Arrival) && !RespawnPoint(Arrival)) { Arrival = SafeStart; }
    Arena->Workshop->TonicRemaining = Remaining;
    Arena->ResetArena(Health, &Arrival);
    Arena->Workshop->RefreshSites();
    Arena->Notify(Result == EFFWorkshopSaveResult::Recovered ? TEXT("Damaged save. Last good home restored.")
        : Result == EFFWorkshopSaveResult::Protected ? TEXT("Loaded read-only. Originals protected.")
        : bRecovery ? TEXT("Home recovery copy loaded.") : TEXT("Home and journey restored."));
}
