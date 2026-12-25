#pragma once

#include "CoreMinimal.h"
#include "Inventory/FFInventory.h"

class AFFPlayerState;

namespace FFRegionSave
{
    struct FRecord
    {
        FGuid WorldId;
        FGuid PlayerId;
        FVector Position = FVector::ZeroVector;
        float Yaw = 0.0f;
        FFFInventory Inventory;
    };

    enum class EResult { Missing, Success, Recovered, Protected, Invalid, WriteFailed };

    // Protected restores the usable generation read-only. Only Success acknowledges a write.
    EResult Load(const FString& Slot, FRecord& Out);
    EResult Save(const FString& Slot, const FRecord& Record);
    // The caller checks the physical spawn location before adopting the saved identity.
    bool Apply(AFFPlayerState& Player, const FRecord& Record);

#if WITH_DEV_AUTOMATION_TESTS
    void RemoveTemporary(const FString& Slot);
#endif
}
