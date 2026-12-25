#include "Feasibility/FFSeedPlan.h"

#include "Math/RandomStream.h"
#include "Misc/Crc.h"

namespace FFSeedPlan
{
    // Fixed field order and integer units. Version 1 uses separate streams for the
    // regional tree, each cell's terrain and each cell's placement preferences.
    static FRandomStream Stream(const FString& Key, const TCHAR* Domain, int32 Cell, int32 Attempt)
    {
        const FString Name = FString::Printf(TEXT("%s.%s.%d.%d"), *Key, Domain, Cell, Attempt);
        return FRandomStream(static_cast<int32>(FCrc::StrCrc32(*Name)));
    }

    static TArray<FRegion> GrowRegions(FRandomStream Random)
    {
        TArray<FRegion> Regions = {{FIntPoint::ZeroValue, INDEX_NONE, false}};
        // Choose a free boundary edge in canonical parent/direction order. Each
        // new region connects directly to a less dangerous, reachable parent.
        const FIntPoint Steps[] = {{2, 0}, {-2, 0}, {0, 1}, {0, -1}};
        while (Regions.Num() <= FinalRegion)
        {
            TArray<FRegion> Edges;
            for (int32 Parent = 0; Parent < Regions.Num(); ++Parent)
            {
                for (const FIntPoint& Step : Steps)
                {
                    const FIntPoint Next = Regions[Parent].Origin + Step;
                    if (!Regions.ContainsByPredicate([Next](const FRegion& R) { return R.Origin == Next; }))
                    {
                        Edges.Add(FRegion{Next, Parent, false});
                    }
                }
            }
            FRegion NextRegion = Edges[Random.RandRange(0, Edges.Num() - 1)];
            NextRegion.bSeaRoute = Regions.Num() > 1 && Random.RandRange(0, 2) == 0;
            Regions.Add(NextRegion);
        }
        return Regions;
    }

    bool FPlan::CanReach(int32 Region, bool bRegionalBossDefeated, bool bHasArtifact) const
    {
        if (!Regions.IsValidIndex(Region) || (Region == FinalRegion && !(bRegionalBossDefeated && bHasArtifact)))
        {
            return false;
        }
        while (Region > 0)
        {
            const int32 Parent = Regions[Region].Parent;
            if (Parent < 0 || Parent >= Region)
            {
                return false;
            }
            Region = Parent;
        }
        return true;
    }

    static TArray<FSite> PlaceSites(const FString& Key, int32 Cell, int32 Attempt, int32 SeaLevel)
    {
        FRandomStream Terrain = Stream(Key, TEXT("terrain"), Cell, Attempt);
        FRandomStream Placement = Stream(Key, TEXT("placement"), Cell, Attempt);
        TArray<FPad> Pads;
        // Each pad represents a potential landmark with an approach to the tile
        // crossing. S3 must check actual geometry, clearance and navigation.
        for (int32 Pad = 0; Pad < 16; ++Pad)
        {
            const int32 Height = Terrain.RandRange(0, 99);
            const int32 Slope = Terrain.RandRange(0, 30);
            const bool bClearApproach = Terrain.RandRange(0, 9) != 0;
            if (Height >= SeaLevel && Slope <= 20 && bClearApproach)
            {
                Pads.Add(FPad{FIntPoint(Pad % 4, Pad / 4), Height, Slope, bClearApproach});
            }
        }

        const bool bLeft = Cell % 2 == 0;
        const ERole Roles[] = {
            bLeft ? ERole::Resource : ERole::Outpost,
            bLeft ? ERole::Outpost : ERole::Boss,
            bLeft ? ERole::Anchor : (Cell == 3 ? ERole::Artifact : ERole::Secret)
        };
        TArray<FSite> Sites;
        for (const ERole Role : Roles)
        {
            if (Pads.IsEmpty())
            {
                return {};
            }
            const FPad Chosen = Pads[Placement.RandRange(0, Pads.Num() - 1)];
            const FString Id = FString::Printf(TEXT("%s.c%d.r%d"), *Key, Cell, static_cast<int32>(Role));
            Sites.Add(FSite{Id, Role, Chosen});
            // Four pads per axis plus a one-unit border between tiles.
            Pads.RemoveAll([Chosen](const FPad& P)
            {
                const FIntPoint Delta = P.Position - Chosen.Position;
                return FMath::Abs(Delta.X) + FMath::Abs(Delta.Y) < 2;
            });
        }
        return Sites;
    }

    FPlan Build(const FInputs& Inputs, const FGuid& WorldId, TConstArrayView<int32> CellOrder)
    {
        FPlan Plan;
        Plan.WorldId = WorldId;
        const FString Key = FString::Printf(TEXT("g%d.d%d.s%d.w%d"), Inputs.GeneratorVersion,
            Inputs.DefinitionsVersion, Inputs.Seed, Inputs.SeaLevel);
        if (Inputs.GeneratorVersion != 1 || Inputs.DefinitionsVersion != 1 ||
            Inputs.SeaLevel < 0 || Inputs.SeaLevel > 100)
        {
            Plan.Failure = Key + TEXT(" unsupported generation inputs");
            return Plan;
        }

        TArray<int32> Order;
        for (int32 Cell : CellOrder)
        {
            if (Cell < 0 || Cell >= CellCount || Order.Contains(Cell))
            {
                Plan.Failure = Key + TEXT(" invalid or repeated cell");
                return Plan;
            }
            Order.Add(Cell);
        }
        // Fill in any unrequested cells so a partial load cannot skip validation.
        for (int32 Cell = 0; Cell < CellCount; ++Cell)
        {
            Order.AddUnique(Cell);
        }

        Plan.Regions = GrowRegions(Stream(Key, TEXT("regions"), INDEX_NONE, 0));
        Plan.Cells.SetNum(CellCount);
        int32 FailedCell = INDEX_NONE;
        for (int32 Attempt = 1; Attempt <= MaxAttempts; ++Attempt)
        {
            Plan.Attempts = Attempt;
            for (int32 Cell : Order)
            {
                Plan.Cells[Cell] = PlaceSites(Key, Cell, Attempt, Inputs.SeaLevel);
            }
            FailedCell = Plan.Cells.IndexOfByPredicate([](const TArray<FSite>& Sites) { return Sites.IsEmpty(); });
            if (FailedCell == INDEX_NONE)
            {
                return Plan;
            }
        }
        Plan.Regions.Reset();
        Plan.Cells.Reset();
        Plan.Failure = FString::Printf(TEXT("%s cell %d lacks dry, level, clear, separated pads after %d attempts"),
            *Key, FailedCell, Plan.Attempts);
        return Plan;
    }
}
