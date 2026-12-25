#if WITH_DEV_AUTOMATION_TESTS

#include "Homestead/FFHomestead.h"
#include "Misc/AutomationTest.h"

namespace
{
    const FVector Foundation(0, 980, 0);
    const FVector Chest(510, 980, 0);
    const FVector Fire(-510, 980, 0);
    const FVector Anchor(0, 1500, 0);

    FFFHomestead NewValleyHome()
    {
        FFFHomestead Home;
        Home.bValley = true;
        Home.Owner = FGuid::NewGuid();
        Home.Position = FVector(-625, 0, 92);
        return Home;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionCampProgressionTest, "FracturedFrontier.Region.Camp.Progression",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionCampProgressionTest::RunTest(const FString& Parameters)
{
    for (const bool bGearFirst : {false, true})
    {
        FFFHomestead Home = NewValleyHome();
        FFFInventory Pack;
        const FString Path = bGearFirst ? TEXT("Gear first: ") : TEXT("Home first: ");
        const auto Gather = [&](int32 Node)
        {
            return TestTrue(Path + FString::Printf(TEXT("gather site %d"), Node),
                Pack.TryGather(Node, Pack.GetRevision()).IsEmpty());
        };
        const auto Gear = [&]()
        {
            return TestTrue(Path + TEXT("forge with no Smithing"),
                Pack.TryCraft(EFFRecipe::Forge, false, Pack.GetRevision()).IsEmpty())
                && TestTrue(Path + TEXT("equip from the pack"), Pack.TryEquip(Pack.GetRevision()).IsEmpty());
        };
        const auto Build = [&](EFFPiece Piece, const FVector& Point)
        {
            const FText Error = Home.TryBuild(Pack, Piece, Point, Pack.GetRevision());
            return TestTrue(Path + FString::Printf(TEXT("build piece %d: %s"),
                static_cast<int32>(Piece), *Error.ToString()), Error.IsEmpty());
        };

        if (!Gather(0) || !TestEqual(Path + TEXT("opening vein yields exactly two ore"), Pack.GetCount(EFFItem::Ore), 2)
            || !Gather(2) || (bGearFirst && !Gear()) || !Gather(1) || !Gather(3))
        {
            return false;
        }
        if (!Build(EFFPiece::Foundation, Foundation) || !Build(EFFPiece::Shelter, Foundation)
            || !Build(EFFPiece::Chest, Chest))
        {
            return false;
        }

        TestTrue(Path + TEXT("deposit one ore at the forge"),
            Pack.TryTransfer(EFFItem::Ore, 1, true, Pack.GetRevision()).IsEmpty());
        TestTrue(Path + TEXT("deposit one ore in the home chest"),
            Home.TryStore(Pack, EFFItem::Ore, true, Pack.GetRevision()).IsEmpty());
        TestEqual(Path + TEXT("forge stash holds its own ore"), Pack.GetCount(EFFItem::Ore, true), 1);
        TestEqual(Path + TEXT("home chest holds its own ore"), Home.GetStored(EFFItem::Ore), 1);
        TestTrue(Path + TEXT("withdraw from the home chest"),
            Home.TryStore(Pack, EFFItem::Ore, false, Pack.GetRevision()).IsEmpty());
        TestEqual(Path + TEXT("home withdrawal leaves forge stash alone"), Pack.GetCount(EFFItem::Ore, true), 1);
        TestTrue(Path + TEXT("withdraw from the forge stash"),
            Pack.TryTransfer(EFFItem::Ore, 1, false, Pack.GetRevision()).IsEmpty());

        if (!Build(EFFPiece::Fire, Fire) || !Build(EFFPiece::Anchor, Anchor)) { return false; }
        if (!bGearFirst)
        {
            TestEqual(Path + TEXT("two ore left for the sword"), Pack.GetCount(EFFItem::Ore), 2);
            TestEqual(Path + TEXT("one timber left for the sword"), Pack.GetCount(EFFItem::Timber), 1);
            if (!Gear()) { return false; }
        }

        TestTrue(Path + TEXT("ordinary sword equipped at full durability"), Pack.IsEquipped()
            && Pack.GetQuality() == 1 && Pack.GetDurability() == 20);
        TestEqual(Path + TEXT("no extra ore"), Pack.GetCount(EFFItem::Ore), 0);
        TestEqual(Path + TEXT("no extra timber"), Pack.GetCount(EFFItem::Timber), 0);
        TestTrue(Path + TEXT("home and inventory agree on all spent materials"), Home.IsValid(Pack));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionCampPlacementTest, "FracturedFrontier.Region.Camp.Placement",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionCampPlacementTest::RunTest(const FString& Parameters)
{
    FFFHomestead Home = NewValleyHome();
    FFFInventory Pack;
    if (!TestTrue(TEXT("Gather timber"), Pack.TryGather(2, Pack.GetRevision()).IsEmpty())) { return false; }
    const FFFInventory Before = Pack;
    const auto Build = [&](EFFPiece Piece, const FVector& Point)
    {
        return Home.TryBuild(Pack, Piece, Point, Pack.GetRevision()).IsEmpty();
    };

    TestFalse(TEXT("Chest requires a foundation"), Build(EFFPiece::Chest, Chest));
    TestFalse(TEXT("An old meadow location is outside Valley"), Build(EFFPiece::Foundation, FVector(-4000, 0, 0)));
    TestFalse(TEXT("Foundation radius cannot overhang the trail"), Build(EFFPiece::Foundation, FVector(0, 529, 0)));
    TestFalse(TEXT("Foundation cannot float"), Build(EFFPiece::Foundation, Foundation + FVector(0, 0, 1)));
    TestTrue(TEXT("Foundation radius can touch the building boundary"),
        Home.CheckPlacement(EFFPiece::Foundation, FVector(0, 530, 0)).IsEmpty());
    TestTrue(TEXT("Rejected builds leave pack and home untouched"), Pack == Before && !Home.Has(EFFPiece::Foundation));
    if (!TestTrue(TEXT("Build a Valley foundation"), Build(EFFPiece::Foundation, Foundation))) { return false; }

    TestFalse(TEXT("Shelter must snap to the foundation"), Build(EFFPiece::Shelter, Chest));
    TestFalse(TEXT("Chest cannot overlap the foundation"), Build(EFFPiece::Chest, Foundation + FVector(344, 0, 0)));
    TestFalse(TEXT("Fire requires ore in the pack"), Build(EFFPiece::Fire, Fire));
    if (!TestTrue(TEXT("Build a Valley chest"), Build(EFFPiece::Chest, Chest))
        || !TestTrue(TEXT("Gather ore"), Pack.TryGather(0, Pack.GetRevision()).IsEmpty()))
    {
        return false;
    }
    TestTrue(TEXT("Store ore in home chest"), Home.TryStore(Pack, EFFItem::Ore, true, Pack.GetRevision()).IsEmpty());
    TestFalse(TEXT("Occupied chest cannot be dismantled"),
        Home.TryDismantle(Pack, EFFPiece::Chest, Pack.GetRevision()).IsEmpty());
    TestFalse(TEXT("Supporting foundation cannot be dismantled"),
        Home.TryDismantle(Pack, EFFPiece::Foundation, Pack.GetRevision()).IsEmpty());
    TestFalse(TEXT("Stale revision cannot move chest items"),
        Home.TryStore(Pack, EFFItem::Ore, false, Pack.GetRevision() - 1).IsEmpty());
    TestTrue(TEXT("Failed operations leave chest and ledger intact"), Home.Has(EFFPiece::Chest)
        && Home.GetStored(EFFItem::Ore) == 1 && Pack.GetCount(EFFItem::Ore) == 1 && Home.IsValid(Pack));
    TestTrue(TEXT("Withdraw ore from chest"), Home.TryStore(Pack, EFFItem::Ore, false, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Empty chest can be dismantled"), Home.TryDismantle(Pack, EFFPiece::Chest, Pack.GetRevision()).IsEmpty());
    TestFalse(TEXT("Second dismantle never refunds more timber"),
        Home.TryDismantle(Pack, EFFPiece::Chest, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Dismantling refunds exactly one timber and clears chest"), Pack.GetCount(EFFItem::Timber) == 1
        && !Home.Has(EFFPiece::Chest) && Home.IsValid(Pack));
    return true;
}

#endif
