#if WITH_DEV_AUTOMATION_TESTS

#include "Homestead/FFHomestead.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFMineClaimTest, "FracturedFrontier.Region.Mine.ClaimAndLocker",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFMineClaimTest::RunTest(const FString& Parameters)
{
    FFFInventory Items;
    FFFHomestead Home;
    Home.Owner = FGuid::NewGuid();
    Home.Position = FVector(7000, 0, 96);
    Home.bValley = true;
    TestTrue(TEXT("An uncleared mine cannot be claimed"), !Home.TryClaimMine(Items, 0).IsEmpty()
        && Items == FFFInventory() && !Home.bFieldActive);
    // Add workshop herbs only in this isolated capacity test. The region rejects these nodes on disk.
    for (int32 Node = 0; Node < 6; ++Node)
    {
        TestTrue(TEXT("Gather up to the weight limit"), Items.TryGather(Node, Items.GetRevision()).IsEmpty());
    }
    TestEqual(TEXT("Pack at capacity"), Items.GetWeight(), FFFInventory::MaxWeight);
    Home.bMineCleared = true;
    TestTrue(TEXT("Victory alone does not open storage"),
        !Home.TryMineStore(Items, EFFItem::Ore, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Reject stale claim"), !Home.TryClaimMine(Items, 0).IsEmpty() && !Home.bFieldActive);
    TestTrue(TEXT("Claim credits locker without pack space"), Home.TryClaimMine(Items, Items.GetRevision()).IsEmpty()
        && Home.bFieldActive && Home.MineStored[3] == 1 && Items.IsClaimed(6) && !Items.GetCount(EFFItem::Ember));
    const FFFInventory Before = Items;
    TestTrue(TEXT("Claim cannot be replayed"), !Home.TryClaimMine(Items, Items.GetRevision()).IsEmpty()
        && Items == Before && Home.MineStored[3] == 1);
    TestTrue(TEXT("Full pack leaves reward in locker"),
        !Home.TryMineStore(Items, EFFItem::Ember, false, Items.GetRevision()).IsEmpty()
        && Items == Before && Home.MineStored[3] == 1);
    TestTrue(TEXT("Reject herb and sword"), !Home.TryMineStore(Items, EFFItem::Herb, true, Items.GetRevision()).IsEmpty()
        && !Home.TryMineStore(Items, EFFItem::Sword, false, Items.GetRevision()).IsEmpty() && Items == Before);
    TestTrue(TEXT("One ore makes room for the reward"),
        Home.TryMineStore(Items, EFFItem::Ore, true, Items.GetRevision()).IsEmpty()
        && Home.TryMineStore(Items, EFFItem::Ember, false, Items.GetRevision()).IsEmpty()
        && Home.MineStored[0] == 1 && !Home.MineStored[3] && Items.GetCount(EFFItem::Ember) == 1);
    TestTrue(TEXT("Return reward and withdraw ore"),
        Home.TryMineStore(Items, EFFItem::Ember, true, Items.GetRevision()).IsEmpty()
        && Home.TryMineStore(Items, EFFItem::Ore, false, Items.GetRevision()).IsEmpty()
        && !Home.MineStored[0] && Home.MineStored[3] == 1 && Home.IsValid(Items));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFMineDeathsTest, "FracturedFrontier.Region.Mine.RepeatedDeaths",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFMineDeathsTest::RunTest(const FString& Parameters)
{
    FFFInventory Items;
    FFFHomestead Home;
    Home.Owner = FGuid::NewGuid();
    Home.bValley = true;
    Home.Position = FVector(7000, 0, 96);
    const FVector Floor(7000, 0, 0);
    if (!TestTrue(TEXT("Forge, equip and drop leftover timber"),
        Items.TryGather(0, 0).IsEmpty() && Items.TryGather(2, 1).IsEmpty()
        && Items.TryCraft(EFFRecipe::Forge, false, 2).IsEmpty() && Items.TryEquip(3).IsEmpty()
        && Home.TryDeath(Items, 1, Floor).IsEmpty() && Home.Caches.Num() == 1
        && Items.GetDurability() == 18 && !Home.Caches[0].bHadFieldAnchor))
    {
        return false;
    }
    const FGuid First = Home.Caches[0].Id;
    const FFFInventory AfterFirst = Items;
    TestTrue(TEXT("Duplicate death cannot repeat wear or drops"), !Home.TryDeath(Items, 1, Floor).IsEmpty()
        && Items == AfterFirst && Home.Life == 2 && Home.Caches.Num() == 1);
    Home.bMineCleared = true;
    if (!TestTrue(TEXT("Second cache at same location holds ember and both ore"),
        Home.TryClaimMine(Items, Items.GetRevision()).IsEmpty()
        && Home.TryMineStore(Items, EFFItem::Ember, false, Items.GetRevision()).IsEmpty()
        && Items.TryGather(1, Items.GetRevision()).IsEmpty()
        && Home.TryDeath(Items, 2, Floor).IsEmpty() && Home.Caches.Num() == 2
        && Home.Caches[1].bHadFieldAnchor && Home.Caches[1].Id != First
        && Home.Caches[1].Items[0] == 2 && Home.Caches[1].Items[3] == 1 && Items.GetDurability() == 16))
    {
        return false;
    }
    const FGuid Second = Home.Caches[1].Id;
    TestTrue(TEXT("Empty death still damages equipment once"), Home.TryDeath(Items, 3, Floor).IsEmpty()
        && Home.Caches.Num() == 2 && Items.GetDurability() == 14 && Home.Life == 4);
    TestTrue(TEXT("Recover second cache independently"), Home.TryRecover(Items, Second, Items.GetRevision()).IsEmpty()
        && Home.Caches.Num() == 1 && Home.Caches[0].Id == First && Items.GetCount(EFFItem::Ember) == 1);
    const FFFInventory Recovered = Items;
    TestTrue(TEXT("Cannot replay recovery"), !Home.TryRecover(Items, Second, Items.GetRevision()).IsEmpty()
        && Items == Recovered && Home.Caches.Num() == 1);
    TestTrue(TEXT("First cache still recoverable"), Home.TryRecover(Items, First, Items.GetRevision()).IsEmpty()
        && Items.GetCount(EFFItem::Timber) == 1 && Items.GetCount(EFFItem::Ore) == 2
        && Home.Caches.IsEmpty() && Home.IsValid(Items));
    return true;
}

#endif
