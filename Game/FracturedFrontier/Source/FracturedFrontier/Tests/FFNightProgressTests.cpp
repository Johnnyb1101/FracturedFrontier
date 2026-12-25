#include "Region/FFRegionProgress.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFNightProgressTest, "FracturedFrontier.Region.NightProgress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FFFNightProgressTest::RunTest(const FString& Parameters)
{
    using F = FFFRegionProgress;
    F Progress;
    const uint16 First = 0x07 | F::Anchor;
    const uint16 Forged = First | F::Forge;
    const uint16 All = 0x2f | F::Anchor | F::Forge | F::Victory | F::Claim;
    TestEqual(TEXT("45 XP is short of a point"), Progress.AvailablePoints(First), 0);
    TestEqual(TEXT("An ordinary forge earns the first point"), Progress.AvailablePoints(Forged), 1);
    TestEqual(TEXT("No rest required for both points"), Progress.AvailablePoints(Forged | F::Victory), 2);
    Progress.RestedAwards = F::Forge;
    TestEqual(TEXT("A rested forge reaches exactly 100 XP"), Progress.XPTenths(Forged), 1000);
    TestEqual(TEXT("Earlier second point"), Progress.AvailablePoints(Forged), 2);
    Progress.RestedAwards |= F::Anchor;
    TestEqual(TEXT("Preserve fractional experience"), Progress.XPTenths(Forged), 1015);
    TestFalse(TEXT("Resolve requires Reserve"), Progress.Unlock(F::Resolve, Forged).IsEmpty());
    TestTrue(TEXT("Learn Reserve"), Progress.Unlock(F::Reserve, Forged).IsEmpty());
    TestFalse(TEXT("Cannot spend twice on the same choice"), Progress.Unlock(F::Reserve, Forged).IsEmpty());
    TestEqual(TEXT("Reserve plus both temporary effects"), Progress.ExtraStamina(true, true), 50.f);
    TestEqual(TEXT("Only tonic expired"), Progress.ExtraStamina(true, false), 20.f);
    TestEqual(TEXT("Only vigor expired"), Progress.ExtraStamina(false, true), 40.f);
    TestEqual(TEXT("Permanent bonus after both expire"), Progress.ExtraStamina(false, false), 10.f);
    TestEqual(TEXT("No lost XP when effects end"), Progress.XPTenths(Forged), 1015);

    F Smith = Progress;
    TestTrue(TEXT("Reserve unlocks Resolve"), Progress.Unlock(F::Resolve, Forged).IsEmpty());
    TestEqual(TEXT("Defensive build"), Progress.MaxHealth(), 115.f);
    TestTrue(TEXT("Alternate build spends on Smithing"), Smith.Unlock(F::Smithing, Forged).IsEmpty());
    TestTrue(TEXT("Smith can temper"), Smith.HasSmithing());
    TestEqual(TEXT("No free health for smith"), Smith.MaxHealth(), 100.f);
    Smith.RestedAwards = All;
    TestFalse(TEXT("No third choice even at maximum XP"), Smith.Unlock(F::Resolve, All).IsEmpty());
    TestFalse(TEXT("Defensive build cannot temper"), Progress.Unlock(F::Smithing, All).IsEmpty());
    return true;
}
#endif
