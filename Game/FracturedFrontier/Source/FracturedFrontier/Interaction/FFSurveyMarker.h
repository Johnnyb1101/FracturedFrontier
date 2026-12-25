#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/FFInteractable.h"
#include "FFSurveyMarker.generated.h"

class UPointLightComponent;
class UStaticMeshComponent;

/** One authored site. The player record owns discovery, the marker only presents it. */
UCLASS()
class AFFSurveyMarker : public AActor, public IFFInteractable
{
	GENERATED_BODY()

public:
	AFFSurveyMarker();
	virtual EFFInteractionResult TryInteract(AFFPlayerState& Player) override;
	void Refresh(const AFFPlayerState& Player);

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Crystal;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Beacon;

	UPROPERTY(EditDefaultsOnly, Category="Marker")
	FLinearColor InactiveColor = FLinearColor(1.f, 0.38f, 0.06f);

	UPROPERTY(EditDefaultsOnly, Category="Marker")
	FLinearColor ActiveColor = FLinearColor(0.02f, 1.f, 0.75f);

	void SetLit(bool bActivated);
	virtual void BeginPlay() override;
};
