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
    static constexpr uint16 Bell = 1 << 10;

    static constexpr uint8 SeenIntro = 1;
    static constexpr uint8 SeenTransition = 2;
    static constexpr uint8 SeenDefeat = 4;

    enum EChoice : uint8 { Reserve = 1, Resolve = 2, Smithing = 4 };
    static constexpr int32 PointLimit = 2;

    uint16 RestedAwards = 0;
    uint8 Choices = 0;
    bool bReadText = false;
    bool bBellSeal = false;
    uint8 SeenScenes = 0;

    static uint16 Milestones(const FFFInventory& Items, const FFFHomestead& Home);
    uint16 Awards(const FFFInventory& Items, const FFFHomestead& Home) const;
    static int32 BaseXP(uint16 Earned);
    int32 XPTenths(uint16 Earned) const;
    int32 AvailablePoints(uint16 Earned) const;
    FString Unlock(EChoice Choice, uint16 Earned);
    bool IsValid(const FFFInventory& Items, const FFFHomestead& Home) const;

    bool HasSmithing() const { return (Choices & Smithing) != 0; }
    float MaxHealth() const { return (Choices & Resolve) ? 115.f : 100.f; }
    float ExtraStamina(bool bVigor, bool bTonic) const;
};
