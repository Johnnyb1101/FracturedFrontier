#include "Inventory/FFInventory.h"

#define LOCTEXT_NAMESPACE "FFInventory"

namespace
{
    constexpr int32 ItemIndex(EFFItem Item)
    {
        return static_cast<int32>(Item);
    }

    constexpr FFFItemDefinition InventoryItems[] = {
        {TEXT("Iron ore"), 2, 4},
        {TEXT("Timber"), 1, 4},
        {TEXT("Herb"), 1, 4},
        {TEXT("Warden ember"), 1, 1},
        {TEXT("Iron sword"), 6, 1},
        {TEXT("Stamina tonic"), 1, 2}
    };

    constexpr FFFRecipeDefinition BenchRecipes[] = {
        {TEXT("Forge iron sword"), TEXT("2 ore + 1 timber"), {2, 1, 0, 0}, false, false},
        {TEXT("Temper sword"), TEXT("1 ember + equipped sword + Smithing"), {0, 0, 0, 1}, true, true},
        {TEXT("Brew stamina tonic"), TEXT("2 herbs"), {0, 0, 2, 0}, false, false},
        {TEXT("Repair sword"), TEXT("Equipped sword, free"), {}, true, false}
    };

    static_assert(UE_ARRAY_COUNT(InventoryItems) == ItemIndex(EFFItem::Count));
    static_assert(UE_ARRAY_COUNT(BenchRecipes) == static_cast<int32>(EFFRecipe::Count));
    static_assert(UE_ARRAY_COUNT(BenchRecipes[0].Inputs) == ItemIndex(EFFItem::Sword));
}

EFFItem FFFInventory::GetYieldItem(int32 Node)
{
    // Two consecutive nodes for each common material, then one Warden reward.
    return Node >= 0 && Node < NodeCount ? static_cast<EFFItem>(Node / 2) : EFFItem::Count;
}

int32 FFFInventory::GetYieldCount(int32 Node)
{
    const EFFItem Item = GetYieldItem(Node);
    return Item == EFFItem::Count ? 0 : (Item == EFFItem::Ember ? 1 : 2);
}

const FFFItemDefinition& FFFInventory::GetItem(EFFItem Item)
{
    static constexpr FFFItemDefinition Unknown = {TEXT("Unknown item"), 0, 0};
    return Item < EFFItem::Count ? InventoryItems[ItemIndex(Item)] : Unknown;
}

const FFFRecipeDefinition& FFFInventory::GetRecipe(EFFRecipe Recipe)
{
    static constexpr FFFRecipeDefinition Unknown = {TEXT("Unknown recipe"), TEXT(""), {}, false, false};
    return Recipe < EFFRecipe::Count ? BenchRecipes[static_cast<int32>(Recipe)] : Unknown;
}

bool FFFInventory::IsClaimed(int32 Node) const
{
    return Node >= 0 && Node < NodeCount && (ClaimedNodes & (1 << Node)) != 0;
}

bool FFFInventory::IsKnown(EFFRecipe Recipe) const
{
    const FFFRecipeDefinition& Definition = GetRecipe(Recipe);
    if (Recipe >= EFFRecipe::Count || (Definition.bRequiresSword && Quality == 0))
    {
        return false;
    }

    // Claims and the forging milestone persist even when all ingredients are spent.
    for (int32 Index = 0; Index < ItemIndex(EFFItem::Sword); ++Index)
    {
        if (Definition.Inputs[Index] && !IsClaimed(2 * Index) && !IsClaimed(2 * Index + 1))
        {
            return false;
        }
    }
    return true;
}

int32 FFFInventory::GetCount(EFFItem Item, bool bStash) const
{
    return Item < EFFItem::Count ? (bStash ? Stash : Pack)[ItemIndex(Item)] : 0;
}

int32 FFFInventory::GetSlots(bool bStash) const
{
    int32 Used = 0;
    for (int32 Index = 0; Index < ItemIndex(EFFItem::Count); ++Index)
    {
        Used += (bStash ? Stash : Pack)[Index] > 0 ? 1 : 0;
    }
    return Used;
}

int32 FFFInventory::GetWeight() const
{
    int32 Weight = bEquipped ? GetItem(EFFItem::Sword).Weight : 0;
    for (int32 Index = 0; Index < ItemIndex(EFFItem::Count); ++Index)
    {
        Weight += Pack[Index] * InventoryItems[Index].Weight;
    }
    return Weight;
}

int32 FFFInventory::GetTonicsUsed() const
{
    // Each brew, forge and temper earns one point. Free repairs never earn practice.
    return Proficiency - Quality - GetCount(EFFItem::Tonic) - GetCount(EFFItem::Tonic, true);
}

float FFFInventory::GetDamageBonus() const
{
    return bEquipped && Durability > 0 ? 5.0f * Quality : 0.0f;
}

bool FFFInventory::IsValid() const
{
    static_assert(UE_ARRAY_COUNT(Pack) == ItemIndex(EFFItem::Count));
    static_assert(UE_ARRAY_COUNT(Stash) == ItemIndex(EFFItem::Count));
    static_assert(UE_ARRAY_COUNT(External) == ItemIndex(EFFItem::Sword));
    if (ClaimedNodes < 0 || ClaimedNodes >= (1 << NodeCount) || Revision < 0 || Revision == MAX_int32
        || Quality < 0 || Quality > 2 || Durability < 0 || Durability > GetMaxDurability()
        || Proficiency < Quality || Proficiency > Quality + GetItem(EFFItem::Tonic).StackLimit)
    {
        return false;
    }

    for (int32 Index = 0; Index < ItemIndex(EFFItem::Count); ++Index)
    {
        const int32 Limit = InventoryItems[Index].StackLimit;
        if (Pack[Index] < 0 || Pack[Index] > Limit || Stash[Index] < 0 || Stash[Index] > Limit)
        {
            return false;
        }
    }

    // Reconcile the finite yields with every productive craft, including spent tonics.
    int32 Yields[4] = {};
    int32 MinimumRevision = Proficiency + GetSlots(true) + GetTonicsUsed() + GetMaxDurability() - Durability;
    for (int32 Node = 0; Node < NodeCount; ++Node)
    {
        if (IsClaimed(Node))
        {
            Yields[ItemIndex(GetYieldItem(Node))] += GetYieldCount(Node);
            ++MinimumRevision;
        }
    }
    for (int32 Index = 0; Index < ItemIndex(EFFItem::Sword); ++Index)
    {
        const int32 Spent = (Quality > 0 ? GetRecipe(EFFRecipe::Forge).Inputs[Index] : 0)
            + (Quality == 2 ? GetRecipe(EFFRecipe::Temper).Inputs[Index] : 0)
            + (Proficiency - Quality) * GetRecipe(EFFRecipe::Brew).Inputs[Index];
        if (External[Index] < 0 || External[Index] > Yields[Index]
            || Pack[Index] + Stash[Index] + External[Index] + Spent != Yields[Index])
        {
            return false;
        }
    }

    const int32 SwordCount = GetCount(EFFItem::Sword) + GetCount(EFFItem::Sword, true) + (bEquipped ? 1 : 0);
    MinimumRevision += bEquipped ? 1 : ((Quality == 2 || Durability < GetMaxDurability()) ? 2 : 0);
    return SwordCount == (Quality > 0 ? 1 : 0) && GetTonicsUsed() >= 0
        && Revision >= MinimumRevision && (ClaimedNodes != 0 || Revision == 0)
        && GetSlots() <= GetPackCapacity() && GetSlots(true) <= StashSlots && GetWeight() <= MaxWeight;
}

bool FFFInventory::operator==(const FFFInventory& Other) const
{
    return Revision == Other.Revision && ClaimedNodes == Other.ClaimedNodes && Proficiency == Other.Proficiency
        && Quality == Other.Quality && Durability == Other.Durability && bEquipped == Other.bEquipped
        && FMemory::Memcmp(Pack, Other.Pack, sizeof(Pack)) == 0
        && FMemory::Memcmp(External, Other.External, sizeof(External)) == 0
        && FMemory::Memcmp(Stash, Other.Stash, sizeof(Stash)) == 0;
}

FText FFFInventory::CheckRequest(int32 ExpectedRevision) const
{
    if (!IsValid() || Revision == MAX_int32 - 1)
    {
        return LOCTEXT("InvalidState", "Inventory unavailable.");
    }
    return ExpectedRevision == Revision ? FText::GetEmpty() : LOCTEXT("Stale", "Inventory changed. Try again.");
}

FText FFFInventory::CommitChange(FFFInventory& Next)
{
    if (const FText Error = Next.FinalizeChange(); !Error.IsEmpty())
    {
        return Error;
    }
    *this = Next;
    return FText::GetEmpty();
}

FText FFFInventory::FinalizeChange(int32 Steps)
{
    if (Steps < 1 || Revision >= MAX_int32 - Steps)
    {
        return LOCTEXT("InvalidState", "Inventory unavailable.");
    }
    if (GetSlots() > GetPackCapacity())
    {
        return LOCTEXT("PackFull", "Pack full. Free a slot at the bench.");
    }
    if (GetSlots(true) > StashSlots)
    {
        return LOCTEXT("StashFull", "Bench stash full.");
    }
    if (GetWeight() > MaxWeight)
    {
        return LOCTEXT("Overweight", "Too heavy. Store items at the bench.");
    }
    Revision += Steps;
    if (!IsValid())
    {
        return LOCTEXT("InvalidChange", "Invalid inventory change.");
    }
    return FText::GetEmpty();
}

FText FFFInventory::TryGather(int32 Node, int32 ExpectedRevision)
{
    if (const FText Error = CheckRequest(ExpectedRevision); !Error.IsEmpty())
    {
        return Error;
    }
    if (GetYieldItem(Node) == EFFItem::Count || IsClaimed(Node))
    {
        return LOCTEXT("NoYield", "Nothing left to collect.");
    }
    FFFInventory Next = *this;
    Next.ClaimedNodes |= 1 << Node;
    Next.Pack[ItemIndex(GetYieldItem(Node))] += GetYieldCount(Node);
    return CommitChange(Next);
}

FText FFFInventory::TryTransfer(EFFItem Item, int32 Quantity, bool bToStash, int32 ExpectedRevision)
{
    if (const FText Error = CheckRequest(ExpectedRevision); !Error.IsEmpty())
    {
        return Error;
    }
    if (Quantity <= 0 || Quantity > GetCount(Item, !bToStash))
    {
        return LOCTEXT("Quantity", "Select an available quantity.");
    }
    FFFInventory Next = *this;
    const int32 Deposit = bToStash ? Quantity : -Quantity;
    Next.Pack[ItemIndex(Item)] -= Deposit;
    Next.Stash[ItemIndex(Item)] += Deposit;
    return CommitChange(Next);
}

FText FFFInventory::PreviewCraft(EFFRecipe Recipe, bool bSmithing) const
{
    FFFInventory Preview = *this;
    return Preview.TryCraft(Recipe, bSmithing, Revision);
}

FText FFFInventory::TryCraft(EFFRecipe Recipe, bool bSmithing, int32 ExpectedRevision)
{
    if (const FText Error = CheckRequest(ExpectedRevision); !Error.IsEmpty())
    {
        return Error;
    }
    if (!IsKnown(Recipe))
    {
        return LOCTEXT("Unknown", "Recipe not yet discovered.");
    }
    const FFFRecipeDefinition& Definition = GetRecipe(Recipe);
    if ((Recipe == EFFRecipe::Forge && Quality > 0) || (Recipe == EFFRecipe::Temper && Quality == 2))
    {
        return LOCTEXT("AlreadyCrafted", "Already crafted.");
    }
    if (Definition.bRequiresSword && !bEquipped)
    {
        return LOCTEXT("NeedSword", "Equip the iron sword first.");
    }
    if (Definition.bRequiresSmithing && !bSmithing)
    {
        return LOCTEXT("NeedSmithing", "Learn Smithing first.");
    }
    if (Recipe == EFFRecipe::Repair && Durability == GetMaxDurability())
    {
        return LOCTEXT("NoRepair", "Sword at full durability.");
    }

    FFFInventory Next = *this;
    for (int32 Index = 0; Index < ItemIndex(EFFItem::Sword); ++Index)
    {
        if (Pack[Index] < Definition.Inputs[Index])
        {
            return LOCTEXT("Missing", "Bring the ingredients in your pack.");
        }
        Next.Pack[Index] -= Definition.Inputs[Index];
    }
    if (Recipe == EFFRecipe::Brew)
    {
        ++Next.Pack[ItemIndex(EFFItem::Tonic)];
    }
    else
    {
        if (Recipe == EFFRecipe::Forge)
        {
            ++Next.Pack[ItemIndex(EFFItem::Sword)];
            Next.Quality = 1;
        }
        else if (Recipe == EFFRecipe::Temper)
        {
            Next.Quality = 2;
        }
        Next.Durability = Next.GetMaxDurability();
    }
    if (Recipe != EFFRecipe::Repair)
    {
        ++Next.Proficiency;
    }
    return CommitChange(Next);
}

FText FFFInventory::TryEquip(int32 ExpectedRevision)
{
    if (const FText Error = CheckRequest(ExpectedRevision); !Error.IsEmpty())
    {
        return Error;
    }
    if (!bEquipped && !GetCount(EFFItem::Sword))
    {
        return LOCTEXT("NoSword", "An iron sword is needed in your pack.");
    }
    FFFInventory Next = *this;
    Next.Pack[ItemIndex(EFFItem::Sword)] += bEquipped ? 1 : -1;
    Next.bEquipped = !bEquipped;
    return CommitChange(Next);
}

FText FFFInventory::TryDrink(int32 ExpectedRevision)
{
    if (const FText Error = CheckRequest(ExpectedRevision); !Error.IsEmpty())
    {
        return Error;
    }
    if (!GetCount(EFFItem::Tonic))
    {
        return LOCTEXT("NoTonic", "No stamina tonic in your pack.");
    }
    FFFInventory Next = *this;
    --Next.Pack[ItemIndex(EFFItem::Tonic)];
    return CommitChange(Next);
}

bool FFFInventory::WearSword()
{
    if (!bEquipped || Durability <= 0 || !CheckRequest(Revision).IsEmpty())
    {
        return false;
    }
    FFFInventory Next = *this;
    --Next.Durability;
    return CommitChange(Next).IsEmpty();
}

#undef LOCTEXT_NAMESPACE
