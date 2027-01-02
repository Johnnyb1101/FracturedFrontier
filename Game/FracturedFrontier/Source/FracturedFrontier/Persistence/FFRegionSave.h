#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Homestead/FFHomestead.h"
#include "Inventory/FFEquipment.h"
#include "Region/FFRegionProgress.h"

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
        float VigorSeconds = 0.f;
        float TonicSeconds = 0.f;
        FFFRegionProgress Progress;
        float Health = 100.f;
        EFFQuickSlot SwordSlot = EFFQuickSlot::None;
    };

    enum class EResult { Missing, Success, Recovered, Protected, Invalid, WriteFailed, Pending };

    // One outstanding manual write per journey. Finish verifies the file on the game thread.
    class FManualSave
    {
    public:
        bool IsPending() const { return Write.IsValid(); }
        bool IsReady() const { return Write.IsReady(); }
        EResult Finish();

    private:
        friend EResult Save(const FString&, const FRecord&, FManualSave*);
        FString Path;
        TFuture<TArray<uint8>> Write;
    };

    // Protected restores the usable generation read-only. Only Success acknowledges a write.
    // Valley through Equipment slots are read-only imports. Only Pack slots accept writes.
    EResult Load(const FString& Slot, FRecord& Out);
    EResult Save(const FString& Slot, const FRecord& Record, FManualSave* Manual = nullptr);
    // The caller checks the physical spawn location before adopting the saved identity.
    bool Apply(AFFPlayerState& Player, const FRecord& Record);

#if WITH_DEV_AUTOMATION_TESTS
    void RemoveTemporary(const FString& Slot);
#endif
}
