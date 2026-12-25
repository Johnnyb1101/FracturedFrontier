#pragma once

#include "CoreMinimal.h"

namespace FFProbeSave
{
    struct FState
    {
        bool bDepleted = false;
        bool bClaimed = false;
    };

    enum class ELoad { Missing, Loaded, Error };

    // An intact compatible snapshot remains readable when its sibling is protected.
    // Save refuses that pair. A distinct slot can hold a recovery copy.
    ELoad Load(const FString& Slot, const FString& ResourceId, const FString& OutpostId, FState& Out);
    bool Save(const FString& Slot, const FString& ResourceId, const FString& OutpostId, const FState& State);

    // Only accepts a disposable slot named Temp_ followed by a GUID in digits format.
    void RemoveTemporary(const FString& Slot);
}
