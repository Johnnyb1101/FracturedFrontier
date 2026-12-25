#include "Region/FFRegionProgress.h"

#include "Homestead/FFHomestead.h"
#include "Progression/FFProgression.h"

namespace
{
    constexpr uint16 GatherSites = 0x2f; // Two iron, two timber and one moon herb.
}

uint16 FFFRegionProgress::Milestones(const FFFInventory& Items, const FFFHomestead& Home)
{
    uint16 Earned = 0;
    for (int32 Site = 0; Site < FFFInventory::NodeCount; ++Site)
    {
        if ((GatherSites & (1 << Site)) && Items.IsClaimed(Site)) { Earned |= 1 << Site; }
    }
    if (Items.GetQuality() > 0) { Earned |= Forge; }
    if (Home.bMineCleared) { Earned |= Victory; }
    if (Home.bFieldActive) { Earned |= Claim; }
    if (Home.Has(EFFPiece::Anchor)) { Earned |= Anchor; }
    return Earned;
}

uint16 FFFRegionProgress::Awards(const FFFInventory& Items, const FFFHomestead& Home) const
{
    return Milestones(Items, Home) | (bBellSeal ? Bell : 0);
}

int32 FFFRegionProgress::BaseXP(uint16 Earned)
{
    return 10 * FMath::CountBits(static_cast<uint32>(Earned & GatherSites))
        + 50 * FMath::CountBits(static_cast<uint32>(Earned & (Forge | Victory)))
        + 15 * FMath::CountBits(static_cast<uint32>(Earned & (Claim | Anchor)))
        + ((Earned & Bell) ? 100 : 0);
}

int32 FFFRegionProgress::XPTenths(uint16 Earned) const
{
    // The underlying actions are permanent. Save only which ones earned the extra 10%.
    return 10 * BaseXP(Earned) + BaseXP(RestedAwards & Earned);
}

int32 FFFRegionProgress::AvailablePoints(uint16 Earned) const
{
    const int32 Total = FMath::Min(PointLimit, XPTenths(Earned) / (10 * FFFProgression::ExperiencePerPoint));
    return Total - static_cast<int32>(FMath::CountBits(static_cast<uint32>(Choices)));
}

FString FFFRegionProgress::Unlock(EChoice Choice, uint16 Earned)
{
    if (Choice != Reserve && Choice != Resolve && Choice != Smithing) { return TEXT("Unknown specialty"); }
    if (Choices & Choice) { return TEXT("Already learned"); }
    if (Choice == Resolve && !(Choices & Reserve)) { return TEXT("Learn Reserve first"); }
    if (AvailablePoints(Earned) <= 0) { return TEXT("No unspent points"); }
    Choices |= Choice;
    return FString();
}

bool FFFRegionProgress::IsValid(const FFFInventory& Items, const FFFHomestead& Home) const
{
    const uint16 Earned = Awards(Items, Home);
    // The seal is checkpointed before the defeat shot completes.
    return !(SeenScenes & ~(SeenIntro | SeenTransition | SeenDefeat))
        && (!(SeenScenes & SeenTransition) || (SeenScenes & SeenIntro))
        && (!(SeenScenes & SeenDefeat) || bBellSeal)
        && !(RestedAwards & ~Earned) && !(Choices & ~(Reserve | Resolve | Smithing))
        && (!(Choices & Resolve) || (Choices & Reserve)) && (Items.GetQuality() < 2 || HasSmithing())
        && AvailablePoints(Earned) >= 0;
}

float FFFRegionProgress::ExtraStamina(bool bVigor, bool bTonic) const
{
    return ((Choices & Reserve) ? 10.f : 0.f) + (bVigor ? 10.f : 0.f) + (bTonic ? 30.f : 0.f);
}
