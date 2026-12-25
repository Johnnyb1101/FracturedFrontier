#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Homestead/FFHomestead.h"
#include "Interaction/FFInteractable.h"
#include "FFCampPiece.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UPrimitiveComponent;
class UStaticMesh;

UCLASS()
class FRACTUREDFRONTIER_API AFFCampPiece : public AActor, public IFFInteractable
{
	GENERATED_BODY()

public:
	AFFCampPiece();

	void Configure(EFFPiece Kind, bool bPreview = false, bool bValid = true);
	void SetActive(bool bActive);
	EFFPiece GetKind() const { return PieceKind; }
	virtual EFFInteractionResult TryInteract(AFFPlayerState& Player) override;

	FGuid CacheId;
	TDelegate<EFFInteractionResult(AFFPlayerState&, AFFCampPiece&)> OnUse;

private:
	void RebuildPresentation();
	void UpdatePreviewTint();

	UPROPERTY()
	TObjectPtr<UPointLightComponent> AccentLight;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Shapes;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SurfaceMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> GlowMaterial;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> Parts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> ActiveParts;

	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<UMaterialInstanceDynamic>> Materials;

	EFFPiece PieceKind = EFFPiece::Count;
	bool bIsPreview = false;
	bool bValidPreview = true;
	bool bIsActive = false;
};
