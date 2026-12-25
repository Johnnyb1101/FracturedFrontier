#if WITH_DEV_AUTOMATION_TESTS

#include "Feasibility/FFActionProbe.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFActionProbeTest, "FracturedFrontier.Feasibility.ActionProbe.NativeLifecycle",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFActionProbeTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Isolated game world"), World))
    {
        return false;
    }

    TestTrue(TEXT("Native runner validates sword and spell actions"), FFActionProbe::Run(World));
    TestFalse(TEXT("Native runner destroys both test combatants"), static_cast<bool>(TActorIterator<ACharacter>(World)));
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFActionProbeBlueprintTest, "FracturedFrontier.Feasibility.ActionProbe.BlueprintEntryPoint",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFActionProbeBlueprintTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Isolated game world"), World))
    {
        return false;
    }

    auto* Library = GetMutableDefault<UFFActionProbeLibrary>();
    UFunction* RunFunction = Library->FindFunction(GET_FUNCTION_NAME_CHECKED(UFFActionProbeLibrary, RunActionProbe));
    if (TestNotNull(TEXT("Reflected probe function"), RunFunction))
    {
        TestTrue(TEXT("Function is callable from Blueprints"), RunFunction->HasAnyFunctionFlags(FUNC_BlueprintCallable));
        struct
        {
            const UObject* WorldContextObject;
            bool ReturnValue;
        } Call{ World, false };
        Library->ProcessEvent(RunFunction, &Call);
        TestTrue(TEXT("Reflected entry point executes the probe"), Call.ReturnValue);
        TestFalse(TEXT("Reflected entry point destroys both combatants"), static_cast<bool>(TActorIterator<ACharacter>(World)));
    }
    World->DestroyWorld(false);
    return true;
}

#endif
