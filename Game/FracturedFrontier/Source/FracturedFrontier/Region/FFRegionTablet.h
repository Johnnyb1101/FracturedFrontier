#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/FFInteractable.h"
#include "FFRegionTablet.generated.h"

class UStaticMeshComponent;

UCLASS()
class AFFRegionTablet : public AActor, public IFFInteractable
{
    GENERATED_BODY()

public:
    AFFRegionTablet();

    TDelegate<EFFInteractionResult(AFFPlayerState&, AFFRegionTablet&)> OnUse;
    virtual EFFInteractionResult TryInteract(AFFPlayerState& Player) override;

private:
    UPROPERTY(VisibleAnywhere, Category="Valley")
    TObjectPtr<UStaticMeshComponent> Stone;
};
