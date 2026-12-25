#pragma once

#include "CoreMinimal.h"

// S2 logical fixture. Each region occupies two side-by-side tiles.
namespace FFSeedPlan
{
    constexpr int32 FinalRegion = 4;
    constexpr int32 CellCount = (FinalRegion + 1) * 2;
    constexpr int32 MaxAttempts = 8;

    struct FInputs
    {
        int32 Seed = 0;
        int32 GeneratorVersion = 1;
        int32 DefinitionsVersion = 1;
        int32 SeaLevel = 15; // Percentile in the synthetic terrain sample.
    };

    struct FRegion
    {
        FIntPoint Origin;
        int32 Parent;
        bool bSeaRoute;
        bool operator==(const FRegion&) const = default;
    };

    enum class ERole : uint8 { Resource, Outpost, Anchor, Boss, Artifact, Secret };

    struct FPad
    {
        FIntPoint Position;
        int32 Height;
        int32 Slope;
        bool bClearApproach;
        bool operator==(const FPad&) const = default;
    };

    struct FSite
    {
        FString Id;
        ERole Role;
        FPad Pad;
        bool operator==(const FSite&) const = default;
    };

    struct FPlan
    {
        FGuid WorldId; // Save owner only. Never used to derive a stream or a site ID.
        TArray<FRegion> Regions;
        TArray<TArray<FSite>> Cells;
        int32 Attempts = 0;
        FString Failure;

        bool CanReach(int32 Region, bool bRegionalBossDefeated, bool bHasArtifact) const;
    };

    FPlan Build(const FInputs& Inputs, const FGuid& WorldId, TConstArrayView<int32> CellOrder = {});
}
