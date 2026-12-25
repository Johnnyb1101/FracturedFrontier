#pragma once

#include "CoreMinimal.h"
#include "Homestead/FFHomestead.h"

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
        FFFHomestead Home;
        float WarmthSeconds = 0.f;
    };

    enum class EResult { Missing, Success, Recovered, Protected, Invalid, WriteFailed };

    // Protected restores the usable generation read-only. Only Success acknowledges a write.
    // Valley slots import the original ore-only format. Only Home slots accept writes.
    EResult Load(const FString& Slot, FRecord& Out);
    EResult Save(const FString& Slot, const FRecord& Record);
    // The caller checks the physical spawn location before adopting the saved identity.
    bool Apply(AFFPlayerState& Player, const FRecord& Record);

#if WITH_DEV_AUTOMATION_TESTS
    void RemoveTemporary(const FString& Slot);
#endif
}
