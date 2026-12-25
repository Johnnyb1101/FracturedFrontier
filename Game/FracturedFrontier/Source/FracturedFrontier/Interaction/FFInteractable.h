#pragma once

#include "Interaction/FFInteractionTypes.h"
#include "UObject/Interface.h"
#include "FFInteractable.generated.h"

class AFFPlayerState;

UINTERFACE(MinimalAPI, NotBlueprintable)
class UFFInteractable : public UInterface
{
	GENERATED_BODY()
};

class IFFInteractable
{
	GENERATED_BODY()

public:
	virtual EFFInteractionResult TryInteract(AFFPlayerState& Player) = 0;
};
