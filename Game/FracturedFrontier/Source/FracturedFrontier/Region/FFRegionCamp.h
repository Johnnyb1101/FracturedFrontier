#pragma once

#include "Components/ActorComponent.h"
#include "Homestead/FFHomestead.h"
#include "Interaction/FFInteractionTypes.h"
#include "FFRegionCamp.generated.h"

class AFFCampPiece;
class AFFPlayerState;
class AFracturedFrontierCharacter;
struct FCollisionQueryParams;

UCLASS()
class FRACTUREDFRONTIER_API UFFRegionCamp : public UActorComponent
{
    GENERATED_BODY()

public:
    FFFHomestead Home;
    TDelegate<EFFInteractionResult(AFFPlayerState&, AFFCampPiece&)> OnUse;

    bool Initialize(AFracturedFrontierCharacter& Player, AFFPlayerState& State);
    FString Preview(EFFPiece Piece);
    void HidePreview();
    FString Build(EFFPiece Piece, bool bDismantle);
    bool InReach(const AFFCampPiece& Piece) const;
    bool HasAnchor(EFFPiece Kind) const;
    bool FindDrop(FVector From, FVector& Point) const;
    void RemoveCache(AFFCampPiece& Piece);
    void SetCacheInteraction(bool bEnabled);
    bool Restore(const FFFHomestead& Candidate);

protected:
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    bool CanDrop(const FVector& Point, TConstArrayView<FFFCache> Others) const;
    bool CanAct() const;
    FString Placement(EFFPiece Piece, FVector& Point) const;
    FString CheckGround(EFFPiece Piece, const FVector& Point, const FCollisionQueryParams& Query) const;
    AFFCampPiece* Spawn(EFFPiece Piece, const FVector& Point, bool bPreview = false, bool bValid = true) const;

    TWeakObjectPtr<AFracturedFrontierCharacter> Player;
    TWeakObjectPtr<AFFPlayerState> State;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AFFCampPiece>> Pieces;

    UPROPERTY(Transient)
    TObjectPtr<AFFCampPiece> PreviewActor;
};
