#include "Region/FFRegionProgress.h"

#include "Homestead/FFHomestead.h"
#include "Progression/FFProgression.h"

namespace
{
    constexpr uint16 GatherSites = 0x2f; // Two iron, two timber and one moon herb.
}

uint16 FFFRegionProgress::Milestones(const FFFInventory& Items, const FFFHomestead& Home)
{
    uint16 Awards = 0;
    for (int32 Site = 0; Site < FFFInventory::NodeCount; ++Site)
    {
        if ((GatherSites & (1 << Site)) && Items.IsClaimed(Site)) { Awards |= 1 << Site; }
    }
    if (Items.GetQuality() > 0) { Awards |= Forge; }
    if (Home.bMineCleared) { Awards |= Victory; }
    if (Home.bFieldActive) { Awards |= Claim; }
    if (Home.Has(EFFPiece::Anchor)) { Awards |= Anchor; }
    return Awards;
}

int32 FFFRegionProgress::BaseXP(uint16 Awards)
{
    return 10 * FMath::CountBits(static_cast<uint32>(Awards & GatherSites))
        + 50 * FMath::CountBits(static_cast<uint32>(Awards & (Forge | Victory)))
        + 15 * FMath::CountBits(static_cast<uint32>(Awards & (Claim | Anchor)));
}

int32 FFFRegionProgress::XPTenths(uint16 Awards) const
{
    // The underlying actions are permanent. Save only which ones earned the extra 10%.
    return 10 * BaseXP(Awards) + BaseXP(RestedAwards & Awards);
}

int32 FFFRegionProgress::AvailablePoints(uint16 Awards) const
{
    const int32 Total = FMath::Min(PointLimit, XPTenths(Awards) / (10 * FFFProgression::ExperiencePerPoint));
    return Total - static_cast<int32>(FMath::CountBits(static_cast<uint32>(Choices)));
}

FString FFFRegionProgress::Unlock(EChoice Choice, uint16 Awards)
{
    if (Choice != Reserve && Choice != Resolve && Choice != Smithing) { return TEXT("Unknown specialty"); }
    if (Choices & Choice) { return TEXT("Already learned"); }
    if (Choice == Resolve && !(Choices & Reserve)) { return TEXT("Learn Reserve first"); }
    if (AvailablePoints(Awards) <= 0) { return TEXT("No unspent points"); }
    Choices |= Choice;
    return FString();
}

bool FFFRegionProgress::IsValid(const FFFInventory& Items, const FFFHomestead& Home) const
{
    const uint16 Awards = Milestones(Items, Home);
    return !(RestedAwards & ~Awards) && !(Choices & ~(Reserve | Resolve | Smithing))
        && (!(Choices & Resolve) || (Choices & Reserve)) && (Items.GetQuality() < 2 || HasSmithing())
        && AvailablePoints(Awards) >= 0;
}

float FFFRegionProgress::ExtraStamina(bool bVigor, bool bTonic) const
{
    return ((Choices & Reserve) ? 10.f : 0.f) + (bVigor ? 10.f : 0.f) + (bTonic ? 30.f : 0.f);
}
