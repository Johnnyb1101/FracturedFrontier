#pragma once

#include "CoreMinimal.h"

struct FFFHomestead;
struct FFFInventory;

// Stable bit positions in the regional save. The first six positions match gathering sites.
struct FFFRegionProgress
{
    static constexpr uint16 Claim = 1 << 6;
    static constexpr uint16 Forge = 1 << 7;
    static constexpr uint16 Victory = 1 << 8;
    static constexpr uint16 Anchor = 1 << 9;

    enum EChoice : uint8 { Reserve = 1, Resolve = 2, Smithing = 4 };
    static constexpr int32 PointLimit = 2;

    uint16 RestedAwards = 0;
    uint8 Choices = 0;
    bool bReadText = false;

    static uint16 Milestones(const FFFInventory& Items, const FFFHomestead& Home);
    static int32 BaseXP(uint16 Awards);
    int32 XPTenths(uint16 Awards) const;
    int32 AvailablePoints(uint16 Awards) const;
    FString Unlock(EChoice Choice, uint16 Awards);
    bool IsValid(const FFFInventory& Items, const FFFHomestead& Home) const;

    bool HasSmithing() const { return (Choices & Smithing) != 0; }
    float MaxHealth() const { return (Choices & Resolve) ? 115.f : 100.f; }
    float ExtraStamina(bool bVigor, bool bTonic) const;
};
