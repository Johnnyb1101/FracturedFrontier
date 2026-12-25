#if WITH_DEV_AUTOMATION_TESTS

#include "Feasibility/FFSeedPlan.h"
#include "Algo/Count.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSeedCorpusTest,
    "FracturedFrontier.Feasibility.SeedPlan.Corpus",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSeedCorpusTest::RunTest(const FString& Parameters)
{
    using namespace FFSeedPlan;
    int32 Rejected = 0;
    int32 Retries = 0;
    int32 PeakAttempts = 0;
    int32 SeaRoutes = 0;
    TSet<FString> Topologies;
    TSet<FIntPoint> ResourcePads;
    TSet<FIntPoint> OutpostPads;
    for (int32 Index = 0; Index < 100; ++Index)
    {
        // Sample both signs, zero and the int32 boundaries in a fixed corpus.
        const int32 Seed = Index == 98 ? MIN_int32 : Index == 99 ? MAX_int32 : (Index - 49) * 43000001;
        const FInputs Inputs{Seed};
        const FString Label = FString::Printf(TEXT("Seed %d "), Seed);
        TArray<int32> Order;
        FRandomStream Shuffle(Index);
        for (int32 Cell = 0; Cell < CellCount; ++Cell)
        {
            Order.Add(Cell);
            Order.Swap(Cell, Shuffle.RandRange(0, Cell));
        }

        const FGuid A(1, 0, 0, Index);
        const FGuid B(2, 0, 0, Index);
        const FPlan Plan = Build(Inputs, A);
        const FPlan Fresh = Build(Inputs, B);
        const FPlan Shuffled = Build(Inputs, B, Order);
        TestTrue(Label + TEXT("distinct save owners"), Plan.WorldId == A && Fresh.WorldId == B && Shuffled.WorldId == B);
        for (const FPlan* Other : {&Fresh, &Shuffled})
        {
            TestTrue(Label + TEXT("same canonical result"), Other->Regions == Plan.Regions &&
                Other->Cells == Plan.Cells && Other->Attempts == Plan.Attempts && Other->Failure == Plan.Failure);
        }
        if (!Plan.Failure.IsEmpty())
        {
            ++Rejected;
            AddError(Plan.Failure);
            continue;
        }
        Retries += Plan.Attempts - 1;
        PeakAttempts = FMath::Max(PeakAttempts, Plan.Attempts);
        if (!TestTrue(Label + TEXT("complete plan"), Plan.Regions.Num() == FinalRegion + 1 &&
            Plan.Cells.Num() == CellCount && Plan.Attempts >= 1 && Plan.Attempts <= MaxAttempts))
        {
            continue;
        }

        TestTrue(Label + TEXT("starter at origin"), Plan.Regions[0].Origin == FIntPoint::ZeroValue);
        TestTrue(Label + TEXT("final needs both accomplishments"), !Plan.CanReach(FinalRegion, false, false) &&
            !Plan.CanReach(FinalRegion, true, false) && !Plan.CanReach(FinalRegion, false, true) &&
            Plan.CanReach(FinalRegion, true, true));
        FString Topology;
        TSet<FIntPoint> Tiles;
        TSet<FString> Ids;
        bool bArtifactBeforeGate = false;
        for (int32 Region = 0; Region <= FinalRegion; ++Region)
        {
            const FRegion& R = Plan.Regions[Region];
            Topology += FString::Printf(TEXT("%d,%d,%d/"), R.Origin.X, R.Origin.Y, R.Parent);
            SeaRoutes += R.bSeaRoute ? 1 : 0;
            if (Region < FinalRegion)
            {
                TestTrue(Label + TEXT("ordinary route open"), Plan.CanReach(Region, false, false));
            }
            if (Region > 0 && TestTrue(Label + TEXT("route has earlier parent"), R.Parent >= 0 && R.Parent < Region))
            {
                const FIntPoint Delta = R.Origin - Plan.Regions[R.Parent].Origin;
                TestTrue(Label + TEXT("regions share an edge"), (FMath::Abs(Delta.X) == 2 && Delta.Y == 0) ||
                    (Delta.X == 0 && FMath::Abs(Delta.Y) == 1));
            }
            TArray<ERole> Roles;
            for (int32 Side = 0; Side < 2; ++Side)
            {
                Tiles.Add(R.Origin + FIntPoint(Side, 0));
                TArray<FIntPoint> Pads;
                for (const FSite& Site : Plan.Cells[Region * 2 + Side])
                {
                    const FIntPoint P = Site.Pad.Position;
                    TestTrue(Label + TEXT("safe logical pad"), Site.Pad.Height >= Inputs.SeaLevel &&
                        Site.Pad.Slope <= 20 && Site.Pad.bClearApproach && P.X >= 0 && P.Y >= 0 && P.X < 4 && P.Y < 4);
                    for (const FIntPoint& Other : Pads)
                    {
                        TestTrue(Label + TEXT("pad separation"), FMath::Abs(P.X - Other.X) + FMath::Abs(P.Y - Other.Y) >= 2);
                    }
                    Pads.Add(P);
                    TestTrue(Label + TEXT("unique stable ID"), !Site.Id.IsEmpty() && !Ids.Contains(Site.Id));
                    Ids.Add(Site.Id);
                    Roles.Add(Site.Role);
                }
            }
            TestTrue(Label + TEXT("required regional sites"), Roles.Contains(ERole::Resource) &&
                Roles.Contains(ERole::Boss) && Roles.Contains(ERole::Anchor) && Algo::Count(Roles, ERole::Outpost) >= 2 &&
                (Roles.Contains(ERole::Secret) || Roles.Contains(ERole::Artifact)));
            bArtifactBeforeGate = bArtifactBeforeGate || (Region < FinalRegion && Roles.Contains(ERole::Artifact));
        }
        Topologies.Add(Topology);
        TestTrue(Label + TEXT("artifact accessible before final"), bArtifactBeforeGate);
        TestEqual(Label + TEXT("nonoverlapping regions"), Tiles.Num(), CellCount);
        if (TestTrue(Label + TEXT("starter probe pair"), !Plan.Cells[0].IsEmpty() && !Plan.Cells[1].IsEmpty() &&
            Plan.Cells[0][0].Role == ERole::Resource && Plan.Cells[1][0].Role == ERole::Outpost))
        {
            ResourcePads.Add(Plan.Cells[0][0].Pad.Position);
            OutpostPads.Add(Plan.Cells[1][0].Pad.Position);
        }
    }
    TestTrue(TEXT("Variation in geography and both starter sites"),
        Topologies.Num() > 1 && ResourcePads.Num() > 1 && OutpostPads.Num() > 1 && SeaRoutes > 0);
    AddInfo(FString::Printf(TEXT("S2 seeds=100 rejected=%d retries=%d peakAttempts=%d limit=%d topologies=%d ")
        TEXT("starterResourcePads=%d starterOutpostPads=%d seaRoutes=%d"), Rejected, Retries, PeakAttempts,
        MaxAttempts, Topologies.Num(), ResourcePads.Num(), OutpostPads.Num(), SeaRoutes));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSeedRejectionTest,
    "FracturedFrontier.Feasibility.SeedPlan.Rejection",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSeedRejectionTest::RunTest(const FString& Parameters)
{
    using namespace FFSeedPlan;
    FInputs Flooded{42};
    Flooded.SeaLevel = 100;
    const FPlan Failed = Build(Flooded, FGuid(1, 2, 3, 4));
    const int32 OutOfOrder[] = {7, 1};
    const FPlan Retry = Build(Flooded, FGuid(4, 3, 2, 1), OutOfOrder);
    TestTrue(TEXT("Exhausts bound without exposing partial results"), Failed.Attempts == MaxAttempts &&
        Failed.Cells.IsEmpty() && Failed.Regions.IsEmpty() && !Failed.CanReach(0, true, true));
    TestTrue(TEXT("Reproducible diagnostic identifies seed, cell and condition"), Failed.Failure == Retry.Failure &&
        Failed.Failure.Contains(TEXT("s42.")) && Failed.Failure.Contains(TEXT("cell 0")) &&
        Failed.Failure.Contains(TEXT("dry")));
    AddInfo(TEXT("S2 deliberately impossible fixture: ") + Failed.Failure);
    for (const FInputs& Unsupported : {FInputs{42, 2, 1}, FInputs{42, 1, 2}})
    {
        const FPlan Plan = Build(Unsupported, FGuid());
        TestTrue(TEXT("Unsupported versions fail before generation"), Plan.Attempts == 0 && !Plan.Failure.IsEmpty());
    }
    const int32 Duplicate[] = {3, 3};
    TestFalse(TEXT("Reject duplicate requests"), Build(FInputs{}, FGuid(), Duplicate).Failure.IsEmpty());
    return true;
}

#endif
