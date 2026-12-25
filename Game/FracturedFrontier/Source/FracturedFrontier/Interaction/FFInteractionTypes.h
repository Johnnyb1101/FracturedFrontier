#pragma once

#include "CoreMinimal.h"
#include "FFInteractionTypes.generated.h"

UENUM(BlueprintType)
enum class EFFInteractionResult : uint8
{
	Success,
	NoTarget,
	OutOfRange,
	Obstructed,
	AlreadyActivated,
	InvalidTarget,
	InvalidState,
};
