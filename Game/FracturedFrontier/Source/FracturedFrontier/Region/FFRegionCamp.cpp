#include "Region/FFRegionCamp.h"

#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Homestead/FFCampPiece.h"
#include "Player/FFPlayerState.h"

void UFFRegionCamp::Initialize(AFracturedFrontierCharacter& LocalPlayer, AFFPlayerState& LocalState)
{
    Player = &LocalPlayer;
    State = &LocalState;
    Home = FFFHomestead();
    Home.bValley = true;
    Home.Owner = LocalState.GetPersistentPlayerId();
    Home.Position = LocalPlayer.GetActorLocation();
    Pieces.SetNum(FFFHomestead::PieceCount);
}

void UFFRegionCamp::EndPlay(const EEndPlayReason::Type Reason)
{
    HidePreview();
    for (AFFCampPiece* Piece : Pieces)
    {
        if (IsValid(Piece)) { Piece->Destroy(); }
    }
    Pieces.Reset();
    OnUse.Unbind();
    Super::EndPlay(Reason);
}

bool UFFRegionCamp::CanAct() const
{
    return Player.IsValid() && State.IsValid() && State->HasAuthority()
        && State->GetPersistentPlayerId() == Home.Owner;
}

AFFCampPiece* UFFRegionCamp::Spawn(EFFPiece Piece, const FVector& Point, bool bPreview, bool bValid) const
{
    FActorSpawnParameters Params;
    Params.Owner = GetOwner();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AFFCampPiece* Actor = GetWorld()->SpawnActor<AFFCampPiece>(Point, FRotator::ZeroRotator, Params);
    if (Actor)
    {
        Actor->Configure(Piece, bPreview, bValid);
        if (!bPreview) { Actor->OnUse = OnUse; }
    }
    return Actor;
}

FString UFFRegionCamp::CheckGround(EFFPiece Piece, const FVector& Point, const FCollisionQueryParams& Query) const
{
    const double Half = Piece <= EFFPiece::Shelter ? 145. : 60.;
    const FVector Clearance(Half, Half, 138.);
    if (GetWorld()->OverlapBlockingTestByChannel(Point + FVector(0, 0, 145), FQuat::Identity, ECC_Pawn,
        FCollisionShape::MakeBox(Clearance), Query))
    {
        return TEXT("Keep the building site clear.");
    }

    for (double X : {-Half, Half})
    {
        for (double Y : {-Half, Half})
        {
            const FVector Corner = Point + FVector(X, Y, 0);
            FHitResult Ground;
            if (!GetWorld()->LineTraceSingleByChannel(Ground, Corner + FVector(0, 0, 45),
                Corner - FVector(0, 0, 30), ECC_Pawn, Query) || !Ground.GetActor()
                || !Ground.GetActor()->ActorHasTag(TEXT("ValleyGround")) || Ground.ImpactNormal.Z < .96
                || FMath::Abs(Ground.ImpactPoint.Z) > 5.)
            {
                return TEXT("Uneven or unsupported ground.");
            }
        }
    }
    return FString();
}

FString UFFRegionCamp::Placement(EFFPiece Piece, FVector& Point) const
{
    if (!CanAct() || Piece >= EFFPiece::FieldAnchor)
    {
        return TEXT("Building is unavailable.");
    }

    const FVector From = Player->GetActorLocation();
    const FRotator Yaw(0, Player->GetControlRotation().Yaw, 0);
    Point = (From + Yaw.Vector() * (Piece <= EFFPiece::Shelter ? 475. : 325.)).GridSnap(25.);
    Point.Z = 0;
    if (!Player->GetCharacterMovement()->IsMovingOnGround())
    {
        return TEXT("Stand on level ground.");
    }
    if (Piece == EFFPiece::Shelter && Home.Has(EFFPiece::Foundation))
    {
        const FVector Base = Home.GetLocation(EFFPiece::Foundation);
        if (FVector::Dist2D(Base, Point) > 240. || FVector::Dist2D(Base, From) > 540.)
        {
            return TEXT("Face your nearby foundation.");
        }
        Point = Base;
    }
    if (const FText Error = Home.CheckPlacement(Piece, Point); !Error.IsEmpty())
    {
        return Error.ToString();
    }
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(FFValleyBuild), false, Player.Get());
    if (FVector::Dist2D(From, Point) < Home.GetRadius(Piece) + 45.
        || GetWorld()->LineTraceTestByChannel(From, Point + FVector(0, 0, 68), ECC_Pawn, Query))
    {
        return TEXT("Keep the path to the building site clear.");
    }
    if (const FString Error = CheckGround(Piece, Point, Query); !Error.IsEmpty())
    {
        return Error;
    }
    const EFFItem Cost = Home.GetCost(Piece);
    if (!State->GetInventory().GetCount(Cost))
    {
        return Cost == EFFItem::Timber ? TEXT("Carry one timber.") : TEXT("Carry one iron ore.");
    }
    return FString();
}

FString UFFRegionCamp::Preview(EFFPiece Piece)
{
    if (!CanAct() || Piece >= EFFPiece::FieldAnchor)
    {
        HidePreview();
        return TEXT("Building is unavailable.");
    }
    FVector Point = FVector::ZeroVector;
    const FString Error = Placement(Piece, Point);
    if (IsValid(PreviewActor))
    {
        PreviewActor->SetActorLocation(Point);
        PreviewActor->Configure(Piece, true, Error.IsEmpty());
    }
    else
    {
        PreviewActor = Spawn(Piece, Point, true, Error.IsEmpty());
    }
    return Error;
}

void UFFRegionCamp::HidePreview()
{
    if (IsValid(PreviewActor)) { PreviewActor->Destroy(); }
    PreviewActor = nullptr;
}

bool UFFRegionCamp::InReach(const AFFCampPiece& Piece) const
{
    const EFFPiece Kind = Piece.GetKind();
    if (!CanAct() || Kind >= EFFPiece::FieldAnchor || Pieces[static_cast<int32>(Kind)].Get() != &Piece)
    {
        return false;
    }
    const FVector From = Player->GetActorLocation();
    const FVector To = Piece.GetActorLocation() + FVector(0, 0, 85);
    const double Reach = Player->GetInteractionRange() + (Kind <= EFFPiece::Shelter ? 155. : 65.);
    if (FVector::DistSquared(From, To) > FMath::Square(Reach)) { return false; }
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(FFValleyCampReach), false, Player.Get());
    return !GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Query) || Hit.GetActor() == &Piece;
}

FString UFFRegionCamp::Build(EFFPiece Piece, bool bDismantle)
{
    if (!CanAct() || Piece >= EFFPiece::FieldAnchor)
    {
        return TEXT("Building is unavailable.");
    }
    const int32 Index = static_cast<int32>(Piece);
    auto& Items = State->EditInventory();
    if (bDismantle)
    {
        AFFCampPiece* Actor = Pieces[Index];
        if (!IsValid(Actor) || !InReach(*Actor))
        {
            return TEXT("Move closer to the piece to dismantle it.");
        }
        if (const FText Error = Home.TryDismantle(Items, Piece, Items.GetRevision()); !Error.IsEmpty())
        {
            return Error.ToString();
        }
        Actor->Destroy();
        Pieces[Index] = nullptr;
        return FString();
    }

    FVector Point = FVector::ZeroVector;
    if (const FString Error = Placement(Piece, Point); !Error.IsEmpty()) { return Error; }
    FFFInventory NextItems = Items;
    FFFHomestead NextHome = Home;
    if (const FText Error = NextHome.TryBuild(NextItems, Piece, Point, Items.GetRevision()); !Error.IsEmpty())
    {
        return Error.ToString();
    }
    AFFCampPiece* Actor = Spawn(Piece, Point);
    if (!Actor) { return TEXT("Could not place this structure."); }
    Pieces[Index] = Actor;
    Home = MoveTemp(NextHome);
    Items = MoveTemp(NextItems);
    return FString();
}

bool UFFRegionCamp::Restore(const FFFHomestead& Candidate)
{
    if (!CanAct() || !Candidate.bValley) { return false; }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(FFValleyCampRestore), false, Player.Get());
    for (const AFFCampPiece* Piece : Pieces)
    {
        if (IsValid(Piece)) { Query.AddIgnoredActor(Piece); }
    }
    for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
    {
        const EFFPiece Piece = static_cast<EFFPiece>(Index);
        if (Candidate.Has(Piece) && !CheckGround(Piece, Candidate.GetLocation(Piece), Query).IsEmpty())
        {
            return false;
        }
    }

    TArray<TObjectPtr<AFFCampPiece>> Restored;
    Restored.SetNum(FFFHomestead::PieceCount);
    const auto DiscardRestored = [&Restored]()
    {
        for (AFFCampPiece* Piece : Restored)
        {
            if (IsValid(Piece)) { Piece->Destroy(); }
        }
    };
    for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
    {
        const EFFPiece Piece = static_cast<EFFPiece>(Index);
        if (!Candidate.Has(Piece)) { continue; }
        Restored[Index] = Spawn(Piece, Candidate.GetLocation(Piece));
        if (!Restored[Index])
        {
            DiscardRestored();
            return false;
        }
    }
    const auto* Capsule = Player->GetCapsuleComponent();
    if (GetWorld()->OverlapBlockingTestByChannel(Candidate.Position, FQuat::Identity, ECC_Pawn,
        Capsule->GetCollisionShape(), Query))
    {
        DiscardRestored();
        return false;
    }

    HidePreview();
    for (AFFCampPiece* Piece : Pieces)
    {
        if (IsValid(Piece)) { Piece->Destroy(); }
    }
    Pieces = MoveTemp(Restored);
    Home = Candidate;
    return true;
}
