#if WITH_DEV_AUTOMATION_TESTS

#include "Inventory/FFInventory.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFInventoryGatherTest,
    "FracturedFrontier.Inventory.GatherAndTransfer",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFInventoryGatherTest::RunTest(const FString& Parameters)
{
    FFFInventory Items;
    TestTrue(TEXT("An empty pack is valid"), Items.IsValid());
    TestFalse(TEXT("No invalid node"), Items.TryGather(-1, 0).IsEmpty());
    TestFalse(TEXT("No out of range claim"), Items.TryGather(FFFInventory::NodeCount, 0).IsEmpty());
    TestTrue(TEXT("Collect the first ore"), Items.TryGather(0, 0).IsEmpty());
    TestEqual(TEXT("The first claim advances once"), Items.GetRevision(), 1);
    TestEqual(TEXT("The first node yields two ore"), Items.GetCount(EFFItem::Ore), 2);
    const FFFInventory First = Items;
    TestFalse(TEXT("No stale claim"), Items.TryGather(1, 0).IsEmpty());
    TestFalse(TEXT("No repeat claim with fresh revision"), Items.TryGather(0, 1).IsEmpty());
    TestFalse(TEXT("No invalid item"), Items.TryTransfer(EFFItem::Count, 1, true, 1).IsEmpty());
    TestFalse(TEXT("No negative quantity"), Items.TryTransfer(EFFItem::Ore, -1, true, 1).IsEmpty());
    TestFalse(TEXT("No empty transfer"), Items.TryTransfer(EFFItem::Ore, 0, true, 1).IsEmpty());
    TestFalse(TEXT("No excessive quantity"), Items.TryTransfer(EFFItem::Ore, MAX_int32, true, 1).IsEmpty());
    TestTrue(TEXT("Rejected requests keep all state"), Items == First);

    TestTrue(TEXT("Split a stack"), Items.TryTransfer(EFFItem::Ore, 1, true, 1).IsEmpty());
    TestFalse(TEXT("No replay of a partial transfer"), Items.TryTransfer(EFFItem::Ore, 1, true, 1).IsEmpty());
    TestEqual(TEXT("One ore remains in the pack"), Items.GetCount(EFFItem::Ore), 1);
    TestEqual(TEXT("One ore is stored"), Items.GetCount(EFFItem::Ore, true), 1);
    TestTrue(TEXT("Merge the split stack"), Items.TryTransfer(EFFItem::Ore, 1, false, Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Merge frees the stash slot"), Items.GetSlots(true), 0);
    TestTrue(TEXT("Collect the second ore"), Items.TryGather(1, Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Both nodes fill one stack"), Items.GetCount(EFFItem::Ore), FFFInventory::GetItem(EFFItem::Ore).StackLimit);
    TestEqual(TEXT("Only one slot used"), Items.GetSlots(), 1);
    for (int32 Node : {2, 4, 6})
    {
        TestTrue(TEXT("Another resource"), Items.TryGather(Node, Items.GetRevision()).IsEmpty());
    }
    for (EFFItem Item : {EFFItem::Ore, EFFItem::Timber, EFFItem::Herb})
    {
        TestTrue(TEXT("Store one of each common material"), Items.TryTransfer(Item, 1, true, Items.GetRevision()).IsEmpty());
    }
    const FFFInventory Filled = Items;
    TestFalse(TEXT("No fourth stash slot"), Items.TryTransfer(EFFItem::Ember, 1, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Both containers unchanged"), Items == Filled);
    TestTrue(TEXT("Can still merge into full stash"), Items.TryTransfer(EFFItem::Ore, 3, true, Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Full ore stack now stored"), Items.GetCount(EFFItem::Ore, true), 4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFInventoryCapacityTest,
    "FracturedFrontier.Inventory.ProjectedCapacity",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFInventoryCapacityTest::RunTest(const FString& Parameters)
{
    FFFInventory Items;
    for (int32 Node = 0; Node < 6; ++Node)
    {
        TestTrue(TEXT("Gather common materials"), Items.TryGather(Node, Items.GetRevision()).IsEmpty());
    }
    TestEqual(TEXT("At the weight limit"), Items.GetWeight(), FFFInventory::MaxWeight);
    const FFFInventory Heavy = Items;
    const FText Preview = Items.PreviewCraft(EFFRecipe::Forge, false);
    TestFalse(TEXT("Overweight output is forecast"), Preview.IsEmpty());
    TestTrue(TEXT("Forecast agrees with actual rejection"), Preview.EqualTo(Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision())));
    TestFalse(TEXT("Overweight loot rejected"), Items.TryGather(6, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Inputs, claims and proficiency unchanged"), Items == Heavy);

    TestTrue(TEXT("Make room for loot"), Items.TryTransfer(EFFItem::Herb, 1, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Retry the unclaimed loot"), Items.TryGather(6, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Make weight for the sword"), Items.TryTransfer(EFFItem::Timber, 1, true, Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Four stacks remain"), Items.GetSlots(), FFFInventory::PackSlots);
    const FFFInventory Full = Items;
    TestFalse(TEXT("No fifth slot for output"), Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Slot failure preserves inputs"), Items == Full);
    TestTrue(TEXT("Store remaining herbs"), Items.TryTransfer(EFFItem::Herb, 3, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Forge the fourth stack"), Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty());
    const int32 Weight = Items.GetWeight();
    TestTrue(TEXT("Equip the sword"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Equipping frees a slot"), Items.GetSlots(), FFFInventory::PackSlots - 1);
    TestEqual(TEXT("Equipping retains carried weight"), Items.GetWeight(), Weight);
    const FFFInventory Equipped = Items;
    TestFalse(TEXT("Equipped weight blocks a full withdrawal"), Items.TryTransfer(EFFItem::Herb, 4, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Failed withdrawal preserves stash"), Items == Equipped);
    TestTrue(TEXT("Withdraw up to limit"), Items.TryTransfer(EFFItem::Herb, 3, false, Items.GetRevision()).IsEmpty());
    TestFalse(TEXT("No space to pack the sword"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Still equipped and valid"), Items.IsEquipped() && Items.IsValid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFInventorySwordTest,
    "FracturedFrontier.Inventory.SwordLifecycle",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFInventorySwordTest::RunTest(const FString& Parameters)
{
    FFFInventory Items;
    TestFalse(TEXT("No starter wear"), Items.WearSword());
    TestFalse(TEXT("No equipment to switch"), Items.TryEquip(0).IsEmpty());
    TestFalse(TEXT("Unknown recipe ID"), Items.TryCraft(EFFRecipe::Count, true, 0).IsEmpty());
    TestTrue(TEXT("Collect ember before forging"), Items.TryGather(6, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Collect ore"), Items.TryGather(0, Items.GetRevision()).IsEmpty());
    TestFalse(TEXT("Ore alone cannot unlock forging"), Items.IsKnown(EFFRecipe::Forge));
    TestTrue(TEXT("Collect timber"), Items.TryGather(2, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Forge recipe discovered"), Items.IsKnown(EFFRecipe::Forge));
    TestFalse(TEXT("Temper requires a forging milestone"), Items.IsKnown(EFFRecipe::Temper));
    TestTrue(TEXT("Store timber"), Items.TryTransfer(EFFItem::Timber, 2, true, Items.GetRevision()).IsEmpty());
    const FFFInventory Stored = Items;
    TestFalse(TEXT("Only packed ingredients count"), Items.TryCraft(EFFRecipe::Forge, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Missing timber does not consume ore"), Items == Stored);
    TestTrue(TEXT("Retrieve one timber"), Items.TryTransfer(EFFItem::Timber, 1, false, Items.GetRevision()).IsEmpty());
    const FFFInventory Ready = Items;
    TestTrue(TEXT("Valid preview"), Items.PreviewCraft(EFFRecipe::Forge, false).IsEmpty());
    TestTrue(TEXT("Cancel after preview"), Items == Ready);
    TestTrue(TEXT("Forge"), Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Still knows recipe after spending all ore"), Items.IsKnown(EFFRecipe::Forge));
    TestEqual(TEXT("Spent exact ore"), Items.GetCount(EFFItem::Ore), 0);
    TestEqual(TEXT("Spent exact timber"), Items.GetCount(EFFItem::Timber), 0);
    TestTrue(TEXT("Forging reveals tempering"), Items.IsKnown(EFFRecipe::Temper));
    TestTrue(TEXT("Forging reveals repair"), Items.IsKnown(EFFRecipe::Repair));
    TestEqual(TEXT("One proficiency"), Items.GetProficiency(), 1);
    TestEqual(TEXT("Packed sword gives no damage"), Items.GetDamageBonus(), 0.0f);
    TestFalse(TEXT("No second sword"), Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty());
    TestFalse(TEXT("Must equip to temper"), Items.TryCraft(EFFRecipe::Temper, true, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Switch from starter"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Forged sword improves damage"), Items.GetDamageBonus(), 5.0f);
    TestEqual(TEXT("Forged sword condition"), Items.GetDurability(), 20);
    const FFFInventory Forged = Items;
    TestFalse(TEXT("Requires investment"), Items.TryCraft(EFFRecipe::Temper, false, Items.GetRevision()).IsEmpty());
    TestFalse(TEXT("Cannot repair undamaged sword"), Items.TryCraft(EFFRecipe::Repair, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("No lost ember or condition"), Items == Forged);
    TestTrue(TEXT("Wear from successful strike"), Items.WearSword());
    TestTrue(TEXT("Switch to starter"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Store worn sword"), Items.TryTransfer(EFFItem::Sword, 1, true, Items.GetRevision()).IsEmpty());
    TestFalse(TEXT("Cannot equip from stash"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Withdraw sword"), Items.TryTransfer(EFFItem::Sword, 1, false, Items.GetRevision()).IsEmpty());
    TestTrue(TEXT("Re-equip"), Items.TryEquip(Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Condition follows sword"), Items.GetDurability(), 19);
    TestTrue(TEXT("Temper"), Items.TryCraft(EFFRecipe::Temper, true, Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Consumes the ember"), Items.GetCount(EFFItem::Ember), 0);
    TestEqual(TEXT("Upgraded condition"), Items.GetDurability(), 40);
    TestEqual(TEXT("Improved damage"), Items.GetDamageBonus(), 10.0f);
    TestFalse(TEXT("No repeated temper"), Items.TryCraft(EFFRecipe::Temper, true, Items.GetRevision()).IsEmpty());
    for (int32 Hit = 0; Hit < 40; ++Hit)
    {
        TestTrue(TEXT("One wear per hit"), Items.WearSword());
    }
    TestFalse(TEXT("Wear stops at zero"), Items.WearSword());
    TestEqual(TEXT("Worn sword loses its bonus"), Items.GetDamageBonus(), 0.0f);
    TestTrue(TEXT("Bench restores worn sword"), Items.TryCraft(EFFRecipe::Repair, false, Items.GetRevision()).IsEmpty());
    TestEqual(TEXT("Full tempered durability"), Items.GetDurability(), 40);
    TestEqual(TEXT("Repair restores damage"), Items.GetDamageBonus(), 10.0f);
    TestEqual(TEXT("Repair grants no proficiency"), Items.GetProficiency(), 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFInventoryBrewTest,
    "FracturedFrontier.Inventory.BrewAndConsume",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFInventoryBrewTest::RunTest(const FString& Parameters)
{
    FFFInventory Items;
    TestFalse(TEXT("Cannot brew before discovery"), Items.TryCraft(EFFRecipe::Brew, false, 0).IsEmpty());
    TestTrue(TEXT("First herbs"), Items.TryGather(4, 0).IsEmpty());
    TestTrue(TEXT("Second herbs"), Items.TryGather(5, 1).IsEmpty());
    TestTrue(TEXT("First brew"), Items.TryCraft(EFFRecipe::Brew, false, 2).IsEmpty());
    const FFFInventory Brewed = Items;
    TestFalse(TEXT("Replay cannot make another tonic"), Items.TryCraft(EFFRecipe::Brew, false, 2).IsEmpty());
    TestTrue(TEXT("Remaining ingredients intact"), Items == Brewed);
    TestTrue(TEXT("New request makes another tonic"), Items.TryCraft(EFFRecipe::Brew, false, 3).IsEmpty());
    TestTrue(TEXT("Learned recipe retained"), Items.IsKnown(EFFRecipe::Brew));
    TestEqual(TEXT("Two tonics"), Items.GetCount(EFFItem::Tonic), 2);
    TestEqual(TEXT("No herbs left"), Items.GetCount(EFFItem::Herb), 0);
    TestTrue(TEXT("Drink tonic"), Items.TryDrink(4).IsEmpty());
    TestFalse(TEXT("Cannot replay drink"), Items.TryDrink(4).IsEmpty());
    TestEqual(TEXT("One tonic left"), Items.GetCount(EFFItem::Tonic), 1);
    TestTrue(TEXT("Drink second tonic"), Items.TryDrink(5).IsEmpty());
    TestFalse(TEXT("Cannot drink an empty stack"), Items.TryDrink(6).IsEmpty());
    TestEqual(TEXT("Two uses"), Items.GetTonicsUsed(), 2);
    TestEqual(TEXT("Only brewing advanced proficiency"), Items.GetProficiency(), 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFInventoryValidationTest,
    "FracturedFrontier.Inventory.RecordValidation",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFInventoryValidationTest::RunTest(const FString& Parameters)
{
    FFFInventory Original;
    TestTrue(TEXT("Collect ore"), Original.TryGather(0, 0).IsEmpty());
    TestTrue(TEXT("Collect timber"), Original.TryGather(2, 1).IsEmpty());
    TestTrue(TEXT("Forge"), Original.TryCraft(EFFRecipe::Forge, false, 2).IsEmpty());
    TestTrue(TEXT("Equip"), Original.TryEquip(3).IsEmpty());
    const auto Reject = [this, &Original](const TCHAR* Field, int32 Value, int32 Index = 0)
    {
        const FIntProperty* Property = FindFProperty<FIntProperty>(FFFInventory::StaticStruct(), FName(Field));
        if (TestNotNull(Field, Property))
        {
            FFFInventory Corrupt = Original;
            Property->SetPropertyValue_InContainer(&Corrupt, Value, Index);
            TestFalse(Field, Corrupt.IsValid());
            TestFalse(TEXT("Cannot modify invalid inventory"), Corrupt.TryGather(1, Corrupt.GetRevision()).IsEmpty());
        }
    };
    Reject(TEXT("Pack"), 1, static_cast<int32>(EFFItem::Sword));
    Reject(TEXT("Pack"), 1, static_cast<int32>(EFFItem::Ore));
    Reject(TEXT("Pack"), 0, static_cast<int32>(EFFItem::Timber));
    Reject(TEXT("Stash"), MAX_int32);
    Reject(TEXT("Stash"), -1);
    Reject(TEXT("ClaimedNodes"), 1 << FFFInventory::NodeCount);
    Reject(TEXT("Quality"), MAX_int32);
    Reject(TEXT("Durability"), 21);
    Reject(TEXT("Proficiency"), 2);
    Reject(TEXT("Revision"), 0);
    return true;
}

#endif
