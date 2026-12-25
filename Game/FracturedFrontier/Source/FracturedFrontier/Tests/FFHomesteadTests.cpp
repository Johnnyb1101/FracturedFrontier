#if WITH_DEV_AUTOMATION_TESTS

#include "Homestead/FFHomestead.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomeConstructionTest,
    "FracturedFrontier.Homestead.Construction",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomeConstructionTest::RunTest(const FString& Parameters)
{
    FFFHomestead Home;
    Home.Owner = FGuid::NewGuid();
    FFFInventory Pack;
    const FVector Base(-4000, 0, 0);
    const FVector Chest(-4000, 500, 0);
    const FVector Fire(-4000, -500, 0);
    const FVector Anchor(-4400, 0, 0);
    const auto Build = [&](EFFPiece Piece, FVector Location)
    {
        return Home.TryBuild(Pack, Piece, Location, Pack.GetRevision()).IsEmpty();
    };
    TestFalse(TEXT("No free foundation"), Build(EFFPiece::Foundation, Base));
    for (int32 Node : {0, 1, 2, 3})
    {
        TestTrue(TEXT("Gather all ore and timber"), Pack.TryGather(Node, Pack.GetRevision()).IsEmpty());
    }
    const FFFInventory Full = Pack;
    TestFalse(TEXT("No anchor before foundation"), Build(EFFPiece::Anchor, Anchor));
    TestFalse(TEXT("No crafted field anchor"), Build(EFFPiece::FieldAnchor, Base));
    TestFalse(TEXT("No floating pieces"), Build(EFFPiece::Foundation, Base + FVector(0, 0, 1)));
    TestFalse(TEXT("Keep spawn clear"), Build(EFFPiece::Foundation, FVector(-3500, 0, 0)));
    TestFalse(TEXT("Reject footprint over boundary"), Build(EFFPiece::Foundation, FVector(-4891, 0, 0)));
    TestTrue(TEXT("Exact boundary allowed"), Home.CheckPlacement(EFFPiece::Foundation, FVector(-4890, 0, 0)).IsEmpty());
    TestTrue(TEXT("Rejected placements spend nothing"), Pack == Full);
    TestTrue(TEXT("Build foundation"), Build(EFFPiece::Foundation, Base));
    TestFalse(TEXT("Only one home"), Build(EFFPiece::Foundation, FVector(-4500, 0, 0)));
    TestFalse(TEXT("Stale placement"), Home.TryBuild(Pack, EFFPiece::Chest, Chest, Full.GetRevision()).IsEmpty());
    TestFalse(TEXT("Shelter requires snap"), Build(EFFPiece::Shelter, Chest));
    TestTrue(TEXT("Snapped shelter"), Build(EFFPiece::Shelter, Base));
    TestFalse(TEXT("Reject remote chest"), Build(EFFPiece::Chest, FVector(-4000, 1151, 0)));
    TestFalse(TEXT("Reject overlap"), Build(EFFPiece::Chest, Base + FVector(0, 344, 0)));
    TestTrue(TEXT("Adjacent chest fits"), Home.CheckPlacement(EFFPiece::Chest, Base + FVector(0, 345, 0)).IsEmpty());
    TestTrue(TEXT("Place storage"), Build(EFFPiece::Chest, Chest));
    TestFalse(TEXT("Other pieces cannot share storage footprint"), Build(EFFPiece::Fire, Chest));
    TestTrue(TEXT("Place fire"), Build(EFFPiece::Fire, Fire));
    TestTrue(TEXT("Place anchor"), Build(EFFPiece::Anchor, Anchor));
    TestFalse(TEXT("Permanent anchor"), Home.TryDismantle(Pack, EFFPiece::Anchor, Pack.GetRevision()).IsEmpty());
    TestFalse(TEXT("Retain support"), Home.TryDismantle(Pack, EFFPiece::Foundation, Pack.GetRevision()).IsEmpty());
    TestEqual(TEXT("Ore remains for sword"), Pack.GetCount(EFFItem::Ore), 2);
    TestEqual(TEXT("Timber remains for sword"), Pack.GetCount(EFFItem::Timber), 1);
    TestTrue(TEXT("Can forge alongside complete home"), Pack.TryCraft(EFFRecipe::Forge, false, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("All finite materials accounted for"), Home.IsValid(Pack));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomeStorageTest,
    "FracturedFrontier.Homestead.StorageAndRefunds",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomeStorageTest::RunTest(const FString& Parameters)
{
    FFFHomestead Home;
    Home.Owner = FGuid::NewGuid();
    FFFInventory Pack;
    for (int32 Node : {0, 2, 3, 4, 6})
    {
        TestTrue(TEXT("Gather"), Pack.TryGather(Node, Pack.GetRevision()).IsEmpty());
    }
    const auto Store = [&](EFFItem Item, bool bDeposit)
    {
        return Home.TryStore(Pack, Item, bDeposit, Pack.GetRevision()).IsEmpty();
    };
    const auto Remove = [&](EFFPiece Piece)
    {
        return Home.TryDismantle(Pack, Piece, Pack.GetRevision()).IsEmpty();
    };
    TestFalse(TEXT("Storage requires chest"), Store(EFFItem::Ore, true));
    TestTrue(TEXT("Foundation"), Home.TryBuild(Pack, EFFPiece::Foundation, FVector(-4000, 0, 0), Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Chest"), Home.TryBuild(Pack, EFFPiece::Chest, FVector(-4000, 500, 0), Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Fire"), Home.TryBuild(Pack, EFFPiece::Fire, FVector(-4000, -500, 0), Pack.GetRevision()).IsEmpty());
    for (EFFItem Item : {EFFItem::Ore, EFFItem::Timber, EFFItem::Herb, EFFItem::Ember})
    {
        TestTrue(TEXT("Store all four material types"), Store(Item, true));
        TestEqual(TEXT("Independent of forge"), Pack.GetCount(Item, true), 0);
    }
    TestFalse(TEXT("No dismantling occupied storage"), Remove(EFFPiece::Chest));
    for (EFFItem Item : {EFFItem::Timber, EFFItem::Herb, EFFItem::Ember})
    {
        TestTrue(TEXT("Withdraw"), Store(Item, false));
    }
    TestTrue(TEXT("Brew"), Pack.TryCraft(EFFRecipe::Brew, false, Pack.GetRevision()).IsEmpty());
    TestFalse(TEXT("Chest excludes tonics"), Store(EFFItem::Tonic, true));
    TestTrue(TEXT("Fill fourth slot"), Pack.TryGather(5, Pack.GetRevision()).IsEmpty());
    const FFFInventory Full = Pack;
    TestFalse(TEXT("Full pack blocks refund"), Remove(EFFPiece::Fire));
    TestFalse(TEXT("Full pack blocks withdrawal"), Store(EFFItem::Ore, false));
    TestTrue(TEXT("Failed actions preserve both sides"), Home.Has(EFFPiece::Fire)
        && Home.GetStored(EFFItem::Ore) == 1 && Pack == Full && Home.IsValid(Pack));
    TestTrue(TEXT("Make room at forge"), Pack.TryTransfer(EFFItem::Herb, 2, true, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Refund fire"), Remove(EFFPiece::Fire));
    TestFalse(TEXT("No second refund"), Remove(EFFPiece::Fire));
    TestTrue(TEXT("Withdraw into existing ore stack"), Store(EFFItem::Ore, false));
    TestTrue(TEXT("Remove empty chest"), Remove(EFFPiece::Chest));
    TestTrue(TEXT("Remove last support"), Remove(EFFPiece::Foundation));
    TestEqual(TEXT("All timber returned"), Pack.GetCount(EFFItem::Timber), 4);
    TestEqual(TEXT("All ore returned"), Pack.GetCount(EFFItem::Ore), 2);
    TestTrue(TEXT("Stash and ledger preserved"), Pack.GetCount(EFFItem::Herb, true) == 2 && Home.IsValid(Pack));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomeDeathTest,
    "FracturedFrontier.Homestead.DeathAndWear",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomeDeathTest::RunTest(const FString& Parameters)
{
    FFFHomestead Home;
    Home.Owner = FGuid::NewGuid();
    FFFInventory Pack;
    const FVector Site(100, 0, 0);
    TestTrue(TEXT("Death before gathering"), Home.TryDeath(Pack, 1, Site).IsEmpty());
    TestTrue(TEXT("No empty cache or invalid revision"), Home.Caches.IsEmpty() && Home.Life == 2 && Home.IsValid(Pack));
    for (int32 Node : {0, 2, 4, 6})
    {
        TestTrue(TEXT("Gather"), Pack.TryGather(Node, Pack.GetRevision()).IsEmpty());
    }
    TestTrue(TEXT("Forge"), Pack.TryCraft(EFFRecipe::Forge, false, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Brew"), Pack.TryCraft(EFFRecipe::Brew, false, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Stash timber"), Pack.TryTransfer(EFFItem::Timber, 1, true, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Death carrying an unequipped sword"), Home.TryDeath(Pack, 2, Site).IsEmpty());
    TestTrue(TEXT("Keep gear, tonic and stash"), Pack.GetCount(EFFItem::Sword) == 1 && Pack.GetDurability() == 20
        && Pack.GetCount(EFFItem::Tonic) == 1 && Pack.GetCount(EFFItem::Timber, true) == 1);
    if (!TestEqual(TEXT("Only ember dropped"), Home.Caches.Num(), 1))
    {
        return false;
    }
    TestTrue(TEXT("Ember moved once"), Home.Caches[0].Items[3] == 1 && Pack.GetCount(EFFItem::Ember) == 0);
    TestTrue(TEXT("More ore"), Pack.TryGather(1, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Fill fourth slot"), Pack.TryGather(5, Pack.GetRevision()).IsEmpty());
    const FFFInventory Full = Pack;
    TestFalse(TEXT("No fifth slot for ember"), Home.TryRecover(Pack, Home.Caches[0].Id, Pack.GetRevision()).IsEmpty());
    if (!TestTrue(TEXT("Full pack leaves cache intact"), Pack == Full && Home.Caches.Num() == 1 && Home.IsValid(Pack)))
    {
        return false;
    }
    TestTrue(TEXT("Store ore"), Pack.TryTransfer(EFFItem::Ore, 2, true, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Store herbs"), Pack.TryTransfer(EFFItem::Herb, 2, true, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Equip"), Pack.TryEquip(Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Equipped wear without drops"), Home.TryDeath(Pack, 3, Site).IsEmpty());
    TestEqual(TEXT("Ten percent forged wear"), Pack.GetDurability(), 18);
    TestFalse(TEXT("Repeated event rejected"), Home.TryDeath(Pack, 3, Site).IsEmpty());
    TestTrue(TEXT("No extra wear or cache"), Pack.GetDurability() == 18 && Home.Caches.Num() == 1);
    TestTrue(TEXT("Recover ember"), Home.TryRecover(Pack, Home.Caches[0].Id, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Temper"), Pack.TryCraft(EFFRecipe::Temper, true, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Tempered death"), Home.TryDeath(Pack, 4, Site).IsEmpty());
    TestEqual(TEXT("Ten percent tempered wear"), Pack.GetDurability(), 36);
    for (int32 Hit = 0; Hit < 35; ++Hit)
    {
        TestTrue(TEXT("Wear sword"), Pack.WearSword());
    }
    TestTrue(TEXT("Death with one durability"), Home.TryDeath(Pack, 5, Site).IsEmpty());
    TestTrue(TEXT("Clamp to zero and retain equipment"), Pack.IsEquipped() && Pack.GetDurability() == 0 && Home.IsValid(Pack));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomeRecoveryTest,
    "FracturedFrontier.Homestead.PartialRecovery",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomeRecoveryTest::RunTest(const FString& Parameters)
{
    FFFHomestead Home;
    Home.Owner = FGuid::NewGuid();
    FFFInventory Pack;
    const FVector Site(0, 0, 0);
    TestTrue(TEXT("Ore"), Pack.TryGather(0, 0).IsEmpty());
    TestTrue(TEXT("More ore"), Pack.TryGather(1, 1).IsEmpty());
    TestFalse(TEXT("Unsafe cache location"), Home.TryDeath(Pack, 1, FVector(-6000, 0, 0)).IsEmpty());
    TestTrue(TEXT("Drop four ore"), Home.TryDeath(Pack, 1, Site).IsEmpty());
    if (!TestEqual(TEXT("One cache"), Home.Caches.Num(), 1))
    {
        return false;
    }
    const FGuid First = Home.Caches[0].Id;
    for (int32 Node : {2, 3, 4, 5, 6})
    {
        TestTrue(TEXT("Gather remaining resources"), Pack.TryGather(Node, Pack.GetRevision()).IsEmpty());
    }
    const int32 Revision = Pack.GetRevision();
    TestTrue(TEXT("Partial recovery"), Home.TryRecover(Pack, First, Revision).IsEmpty());
    if (!TestEqual(TEXT("Cache retained"), Home.Caches.Num(), 1))
    {
        return false;
    }
    TestTrue(TEXT("Pack fits three ore, leaves one"), Pack.GetCount(EFFItem::Ore) == 3 && Home.Caches[0].Items[0] == 1);
    const FFFInventory Heavy = Pack;
    TestFalse(TEXT("Too heavy for last unit"), Home.TryRecover(Pack, First, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("No change"), Pack == Heavy && Home.IsValid(Pack));
    Home.bFieldActive = true;
    TestTrue(TEXT("Second death at the same location"), Home.TryDeath(Pack, 2, Site).IsEmpty());
    if (!TestEqual(TEXT("Previous cache retained"), Home.Caches.Num(), 2))
    {
        return false;
    }
    const FGuid Second = Home.Caches[1].Id;
    TestTrue(TEXT("Unique IDs and activation at each death"), First != Second && !Home.Caches[0].bHadFieldAnchor
        && Home.Caches[1].bHadFieldAnchor);
    TestFalse(TEXT("No stale partial pickup"), Home.TryRecover(Pack, First, Revision).IsEmpty());
    TestTrue(TEXT("Finish first cache"), Home.TryRecover(Pack, First, Pack.GetRevision()).IsEmpty());
    TestFalse(TEXT("No duplicate pickup"), Home.TryRecover(Pack, First, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Recover what fits from second"), Home.TryRecover(Pack, Second, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Free weight at forge"), Pack.TryTransfer(EFFItem::Ore, 1, true, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("Finish second cache"), Home.TryRecover(Pack, Second, Pack.GetRevision()).IsEmpty());
    TestTrue(TEXT("No loss or duplication"), Home.Caches.IsEmpty() && Home.IsValid(Pack)
        && Pack.GetCount(EFFItem::Ore) == 3 && Pack.GetCount(EFFItem::Ore, true) == 1
        && Pack.GetCount(EFFItem::Timber) == 4 && Pack.GetCount(EFFItem::Herb) == 4 && Pack.GetCount(EFFItem::Ember) == 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomeValidationTest,
    "FracturedFrontier.Homestead.RecordValidation",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFHomeValidationTest::RunTest(const FString& Parameters)
{
    FFFHomestead Home;
    Home.Owner = FGuid::NewGuid();
    FFFInventory Pack;
    TestTrue(TEXT("Gather"), Pack.TryGather(2, 0).IsEmpty());
    TestTrue(TEXT("Build"), Home.TryBuild(Pack, EFFPiece::Foundation, FVector(-4000, 0, 0), 1).IsEmpty());
    TestTrue(TEXT("Die"), Home.TryDeath(Pack, 1, FVector::ZeroVector).IsEmpty());
    if (!TestEqual(TEXT("One cache"), Home.Caches.Num(), 1))
    {
        return false;
    }
    const auto Reject = [&](const TCHAR* Label, auto Mutate)
    {
        FFFHomestead Copy = Home;
        Mutate(Copy);
        TestFalse(Label, Copy.IsValid(Pack));
        TestFalse(TEXT("Cannot mutate corrupt records"), Copy.TryDeath(Pack, Copy.Life, FVector::ZeroVector).IsEmpty());
    };
    Reject(TEXT("No owner"), [](FFFHomestead& Copy) { Copy.Owner.Invalidate(); });
    Reject(TEXT("Duplicate ID"), [](FFFHomestead& Copy) { Copy.Caches[0].Id = Copy.PieceIds[0]; });
    Reject(TEXT("Impossible discovery"), [](FFFHomestead& Copy) { Copy.Caches[0].bHadFieldAnchor = true; });
    Reject(TEXT("Missing materials"), [](FFFHomestead& Copy) { Copy.Caches.Reset(); });
    Reject(TEXT("Extra materials"), [](FFFHomestead& Copy) { Copy.Caches[0].Items[0] = 1; });
    Reject(TEXT("Unbounded quantity"), [](FFFHomestead& Copy) { Copy.Stored[0] = MAX_int32; });
    Reject(TEXT("Invalid position"), [](FFFHomestead& Copy) { Copy.Position.X = -5601; });
    Reject(TEXT("Out of day"), [](FFFHomestead& Copy) { Copy.ClockSeconds = 240; });
    Reject(TEXT("Obstructed spawn"), [](FFFHomestead& Copy) { Copy.Locations[0] = FVector(-3100, 0, 0); });
    Reject(TEXT("Storage without chest"), [](FFFHomestead& Copy) { Copy.Caches.Reset(); Copy.Stored[1] = 1; });
    return true;
}

#endif
