#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/FFInteractable.h"
#include "FFWorkshopSite.generated.h"

class UBoxComponent;
class UMaterialInterface;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class FRACTUREDFRONTIER_API AFFWorkshopSite : public AActor, public IFFInteractable
{
	GENERATED_BODY()

public:
	AFFWorkshopSite();

	UPROPERTY(EditInstanceOnly, Category = "Workshop", meta = (ClampMin = "0", ClampMax = "7"))
	int32 SiteId = 0;

	TDelegate<EFFInteractionResult(AFFPlayerState&, AFFWorkshopSite&)> OnUse;

	// The controller owns the interaction rules. This changes the site's presentation.
	void SetAvailable(bool bInAvailable);
	void SetTargetable(bool bTargetable);
	virtual EFFInteractionResult TryInteract(AFFPlayerState& Player) override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostRegisterAllComponents() override;

private:
	void RebuildPresentation();

	UPROPERTY(VisibleAnywhere, Category = "Workshop")
	TObjectPtr<UBoxComponent> AimBounds;

	UPROPERTY(VisibleAnywhere, Category = "Workshop")
	TObjectPtr<UBoxComponent> PawnBounds;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> HearthLight;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Shapes;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SurfaceMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> CoalMaterial;

	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> Visuals;

	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> AvailableVisuals;

	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> UnavailableVisuals;

	int32 BuiltSiteId = INDEX_NONE;
	bool bAvailable = true;
};
