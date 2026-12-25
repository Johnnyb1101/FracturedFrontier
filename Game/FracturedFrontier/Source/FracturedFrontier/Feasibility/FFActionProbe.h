#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "FFActionProbe.generated.h"

class UWorld;

namespace FFActionProbe
{
    FRACTUREDFRONTIER_API bool Run(UWorld* World);
}

UCLASS()
class FRACTUREDFRONTIER_API UFFActionProbeLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "Fractured Frontier|Feasibility", meta = (WorldContext = "WorldContextObject"))
    static bool RunActionProbe(const UObject* WorldContextObject);
};
