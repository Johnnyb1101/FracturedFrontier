#if WITH_DEV_AUTOMATION_TESTS

#include "Feasibility/FFCrossingProbe.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFCrossingPlayTest, "FracturedFrontier.Feasibility.Streaming.Crossing",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFCrossingPlayTest::RunTest(const FString& Parameters)
{
    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/Tests/Feasibility/L_FFCrossing"), true))
    {
        AddError(TEXT("Could not open the crossing"));
        return false;
    }

    AddCommand(new FFunctionLatentCommand([this, Start = FPlatformTime::Seconds()]()
    {
        UWorld* World = AutomationCommon::GetAnyGameWorld();
        const auto* Probe = World ? Cast<AFFCrossingProbe>(
            UGameplayStatics::GetActorOfClass(World, AFFCrossingProbe::StaticClass())) : nullptr;
        if (Probe && Probe->IsFinished())
        {
            TestTrue(TEXT("Crossing result ") + Probe->GetResult(), Probe->Passed());
            return true;
        }
        if (FPlatformTime::Seconds() - Start > 50.)
        {
            AddError(TEXT("No crossing result within 50 seconds"));
            return true;
        }
        return false;
    }));
    return true;
}

#endif
