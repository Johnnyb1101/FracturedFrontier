#pragma once

#include "Inventory/FFInventory.h"

enum class EFFQuickSlot : uint8 { None = 0, Main1 = 1, Off2 = 2, Main3 = 3, Off4 = 4 };

namespace FFEquipment
{
    inline bool IsMainSlot(EFFQuickSlot Slot)
    {
        return Slot == EFFQuickSlot::Main1 || Slot == EFFQuickSlot::Main3;
    }

    inline bool OwnsSword(const FFFInventory& Items)
    {
        return Items.IsEquipped() || Items.GetCount(EFFItem::Sword) == 1;
    }
}

// A drag must still belong to this session and to the same inventory and bindings.
struct FFFEquipmentStamp
{
    FGuid Generation;
    int32 InventoryRevision = INDEX_NONE;

    bool operator==(const FFFEquipmentStamp&) const = default;
};

struct FFFOwnedEquipment
{
    FName ItemId;
    EFFItem Item;
    TArray<EFFQuickSlot> AllowedSlots;
};

// A snapshot, never a writable reference to the player's inventory. Slots 1–4 use indices 0–3.
struct FFFEquipmentView
{
    FFFEquipmentStamp Stamp;
    FFFInventory Inventory;
    TArray<FFFOwnedEquipment> Owned;
    FName Bindings[4] = {};
    EFFQuickSlot ActiveMain = EFFQuickSlot::None;
    EFFQuickSlot ActiveOff = EFFQuickSlot::None;
    bool bDrawn = false;
};
