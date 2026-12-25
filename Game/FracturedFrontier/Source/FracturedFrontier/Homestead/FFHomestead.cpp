#include "Homestead/FFHomestead.h"

#define LOCTEXT_NAMESPACE "FFHomestead"

double FFFHomestead::GetRadius(EFFPiece Piece)
{
    return Piece == EFFPiece::Foundation || Piece == EFFPiece::Shelter ? 210.0 : 85.0;
}

EFFItem FFFHomestead::GetCost(EFFPiece Piece)
{
    if (Piece <= EFFPiece::Chest)
    {
        return EFFItem::Timber;
    }
    return Piece <= EFFPiece::Anchor ? EFFItem::Ore : EFFItem::Count;
}

bool FFFHomestead::InWorld(FVector Location, bool bValley)
{
    return !Location.ContainsNaN()
        && (bValley
            ? (FMath::IsWithinInclusive(Location.X, -1300., 7750.) && FMath::Abs(Location.Y) <= 2200.)
                || (FMath::IsWithinInclusive(Location.X, 1800., 4600.) && FMath::IsWithinInclusive(Location.Y, 2200., 5100.))
            : FMath::IsWithinInclusive(Location.X, -5600., 1450.) && FMath::Abs(Location.Y) <= 1900.);
}

bool FFFHomestead::Has(EFFPiece Piece) const
{
    if (Piece == EFFPiece::FieldAnchor)
    {
        return bFieldActive;
    }
    return Piece < EFFPiece::FieldAnchor && PieceIds[static_cast<int32>(Piece)].IsValid();
}

FVector FFFHomestead::GetLocation(EFFPiece Piece) const
{
    return Piece < EFFPiece::FieldAnchor ? Locations[static_cast<int32>(Piece)] : FVector::ZeroVector;
}

int32 FFFHomestead::GetStored(EFFItem Item) const
{
    return Item < EFFItem::Sword ? Stored[static_cast<int32>(Item)] : 0;
}

FText FFFHomestead::CheckPlacement(EFFPiece Piece, FVector Location) const
{
    if (Piece >= EFFPiece::FieldAnchor || Has(Piece))
    {
        return LOCTEXT("Unique", "Only one of each home piece is allowed.");
    }
    const double Radius = GetRadius(Piece);
    const bool bInsideBuildingGround = bValley
        ? Location.X - Radius >= -1000. && Location.X + Radius <= 1100.
            && Location.Y - Radius >= 320. && Location.Y + Radius <= 1800.
        : Location.X - Radius >= -5100. && Location.X + Radius <= -2000.
            && FMath::Abs(Location.Y) + Radius <= 1450.;
    if (!InWorld(Location, bValley) || Location.Z != 0 || !bInsideBuildingGround)
    {
        return LOCTEXT("Bounds", "Keep the entire piece on the flat building ground.");
    }
    if (!bValley && FVector::Dist2D(Location, FVector(-3100, 0, 0)) < 240 + Radius)
    {
        return LOCTEXT("Start", "Leave the starting area clear.");
    }
    if (Piece != EFFPiece::Foundation && !Has(EFFPiece::Foundation))
    {
        return LOCTEXT("Support", "Place the foundation first.");
    }
    const FVector Foundation = GetLocation(EFFPiece::Foundation);
    if (Piece == EFFPiece::Shelter)
    {
        return Location == Foundation ? FText::GetEmpty() : LOCTEXT("Snap", "Snap the shelter to the foundation.");
    }
    if (Piece != EFFPiece::Foundation && FVector::Dist2D(Location, Foundation) > 1150)
    {
        return LOCTEXT("Range", "Build closer to your foundation.");
    }
    for (int32 Index = 0; Index < PieceCount; ++Index)
    {
        const EFFPiece Existing = static_cast<EFFPiece>(Index);
        if (Has(Existing) && FVector::Dist2D(Location, Locations[Index]) < Radius + GetRadius(Existing) + 50)
        {
            return LOCTEXT("Overlap", "Leave more space between structures.");
        }
    }
    return FText::GetEmpty();
}

bool FFFHomestead::IsValid(const FFFInventory& Inventory) const
{
    if (!Owner.IsValid() || !Inventory.IsValid() || Life <= 0 || Caches.Num() > MaxCaches || Caches.Num() >= Life
        || !FMath::IsFinite(ClockSeconds) || ClockSeconds < 0 || ClockSeconds >= 240
        || !InWorld(Position, bValley) || Position.Z < 0 || Position.Z > 500)
    {
        return false;
    }

    if ((!bValley && bMineCleared) || (bValley && (bFieldActive != Inventory.IsClaimed(6)
        || (bFieldActive && !bMineCleared))))
    {
        return false;
    }

    // Rebuild the placement constraints in support order, including exact snap and clearance.
    FFFHomestead Placed;
    Placed.bValley = bValley;
    TSet<FGuid> Seen;
    Seen.Add(Owner);
    int32 External[4] = {};
    for (int32 Index = 0; Index < PieceCount; ++Index)
    {
        const EFFPiece Piece = static_cast<EFFPiece>(Index);
        if (!Has(Piece))
        {
            if (Locations[Index] != FVector::ZeroVector)
            {
                return false;
            }
            continue;
        }
        if (Seen.Contains(PieceIds[Index]) || !Placed.CheckPlacement(Piece, Locations[Index]).IsEmpty())
        {
            return false;
        }
        Seen.Add(PieceIds[Index]);
        Placed.PieceIds[Index] = PieceIds[Index];
        Placed.Locations[Index] = Locations[Index];
        ++External[static_cast<int32>(GetCost(Piece))];
    }

    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Stored); ++Index)
    {
        if (Stored[Index] < 0 || Stored[Index] > FFFInventory::GetItem(static_cast<EFFItem>(Index)).StackLimit
            || (Stored[Index] && !Has(EFFPiece::Chest)))
        {
            return false;
        }
        if (MineStored[Index] < 0 || MineStored[Index] > FFFInventory::GetItem(static_cast<EFFItem>(Index)).StackLimit
            || (MineStored[Index] && (!bValley || !bFieldActive || static_cast<EFFItem>(Index) == EFFItem::Herb)))
        {
            return false;
        }
        External[Index] += Stored[Index] + MineStored[Index];
    }
    bool bSeenActive = false;
    for (const FFFCache& Cache : Caches)
    {
        if (!Cache.Id.IsValid() || Seen.Contains(Cache.Id) || !InWorld(Cache.Location, bValley) || Cache.Location.Z != 0
            || (Cache.bHadFieldAnchor && !bFieldActive) || (bSeenActive && !Cache.bHadFieldAnchor)
            || (bValley && !Cache.bHadFieldAnchor && Cache.Items[static_cast<int32>(EFFItem::Ember)]))
        {
            return false;
        }
        bSeenActive = Cache.bHadFieldAnchor;
        Seen.Add(Cache.Id);
        int32 Weight = 0;
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cache.Items); ++Index)
        {
            const FFFItemDefinition& Item = FFFInventory::GetItem(static_cast<EFFItem>(Index));
            if (Cache.Items[Index] < 0 || Cache.Items[Index] > Item.StackLimit)
            {
                return false;
            }
            External[Index] += Cache.Items[Index];
            Weight += Cache.Items[Index] * Item.Weight;
        }
        if (Weight == 0 || Weight > FFFInventory::MaxWeight)
        {
            return false;
        }
    }
    return FMemory::Memcmp(External, Inventory.External, sizeof(External)) == 0;
}

FText FFFHomestead::CheckRequest(const FFFInventory& Inventory, int32 Revision) const
{
    if (!IsValid(Inventory))
    {
        return LOCTEXT("Invalid", "Home and inventory records disagree.");
    }
    return Inventory.CheckRequest(Revision);
}

FText FFFHomestead::Commit(FFFInventory& Inventory, FFFInventory& NextInventory, FFFHomestead& Next)
{
    // Reconcile pack transfers in addition to any reward minted directly into storage.
    // Account for wear per durability point,
    // as required by the workshop revision check, while publishing just one transaction.
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Stored); ++Index)
    {
        NextInventory.External[Index] += Inventory.Pack[Index] - NextInventory.Pack[Index];
    }
    const int32 Steps = FMath::Max(1, Inventory.GetDurability() - NextInventory.GetDurability());
    if (const FText Error = NextInventory.FinalizeChange(Steps); !Error.IsEmpty())
    {
        return Error;
    }
    if (!Next.IsValid(NextInventory))
    {
        return LOCTEXT("InvalidChange", "Invalid home change.");
    }
    Inventory = NextInventory;
    *this = MoveTemp(Next);
    return FText::GetEmpty();
}

FText FFFHomestead::TryBuild(FFFInventory& Inventory, EFFPiece Piece, FVector Location, int32 Revision)
{
    if (const FText Error = CheckRequest(Inventory, Revision); !Error.IsEmpty())
    {
        return Error;
    }
    if (const FText Error = CheckPlacement(Piece, Location); !Error.IsEmpty())
    {
        return Error;
    }
    const EFFItem Cost = GetCost(Piece);
    if (!Inventory.GetCount(Cost))
    {
        return LOCTEXT("Missing", "Bring the building material in your pack.");
    }
    FFFInventory Items = Inventory;
    FFFHomestead Next = *this;
    --Items.Pack[static_cast<int32>(Cost)];
    Next.PieceIds[static_cast<int32>(Piece)] = FGuid::NewGuid();
    Next.Locations[static_cast<int32>(Piece)] = Location;
    return Commit(Inventory, Items, Next);
}

FText FFFHomestead::TryDismantle(FFFInventory& Inventory, EFFPiece Piece, int32 Revision)
{
    if (const FText Error = CheckRequest(Inventory, Revision); !Error.IsEmpty())
    {
        return Error;
    }
    if (Piece >= EFFPiece::Anchor || !Has(Piece))
    {
        return LOCTEXT("Permanent", "This piece cannot be dismantled.");
    }
    if (Piece == EFFPiece::Foundation)
    {
        for (int32 Index = 1; Index < PieceCount; ++Index)
        {
            if (PieceIds[Index].IsValid())
            {
                return LOCTEXT("Supporting", "Other structures still need the foundation.");
            }
        }
    }
    if (Piece == EFFPiece::Chest)
    {
        for (int32 Amount : Stored)
        {
            if (Amount)
            {
                return LOCTEXT("Occupied", "Empty the chest first.");
            }
        }
    }
    FFFInventory Items = Inventory;
    FFFHomestead Next = *this;
    ++Items.Pack[static_cast<int32>(GetCost(Piece))];
    Next.PieceIds[static_cast<int32>(Piece)].Invalidate();
    Next.Locations[static_cast<int32>(Piece)] = FVector::ZeroVector;
    return Commit(Inventory, Items, Next);
}

FText FFFHomestead::TryStore(FFFInventory& Inventory, EFFItem Item, bool bDeposit, int32 Revision)
{
    if (const FText Error = CheckRequest(Inventory, Revision); !Error.IsEmpty())
    {
        return Error;
    }
    if (!Has(EFFPiece::Chest) || Item >= EFFItem::Sword || !(bDeposit ? Inventory.GetCount(Item) : GetStored(Item)))
    {
        return LOCTEXT("Storage", "Select an available material at the home chest.");
    }
    FFFInventory Items = Inventory;
    FFFHomestead Next = *this;
    const int32 Index = static_cast<int32>(Item);
    const int32 Change = bDeposit ? 1 : -1;
    Items.Pack[Index] -= Change;
    Next.Stored[Index] += Change;
    return Commit(Inventory, Items, Next);
}

FText FFFHomestead::TryClaimMine(FFFInventory& Inventory, int32 Revision)
{
    if (const FText Error = CheckRequest(Inventory, Revision); !Error.IsEmpty())
    {
        return Error;
    }
    if (!bValley || !bMineCleared || bFieldActive || Inventory.IsClaimed(6))
    {
        return LOCTEXT("ClaimMine", "Only a cleared, unclaimed mine can be claimed.");
    }
    FFFInventory Items = Inventory;
    FFFHomestead Next = *this;
    Next.bFieldActive = true;
    Items.ClaimedNodes |= 1 << 6;
    ++Items.External[static_cast<int32>(EFFItem::Ember)];
    ++Next.MineStored[static_cast<int32>(EFFItem::Ember)];
    return Commit(Inventory, Items, Next);
}

FText FFFHomestead::TryMineStore(FFFInventory& Inventory, EFFItem Item, bool bDeposit, int32 Revision)
{
    if (const FText Error = CheckRequest(Inventory, Revision); !Error.IsEmpty())
    {
        return Error;
    }
    const int32 Index = static_cast<int32>(Item);
    if (!bValley || !bFieldActive || Item >= EFFItem::Sword || Item == EFFItem::Herb
        || !(bDeposit ? Inventory.GetCount(Item) : MineStored[Index]))
    {
        return LOCTEXT("MineStorage", "Select an available material at the claimed mine locker.");
    }
    FFFInventory Items = Inventory;
    FFFHomestead Next = *this;
    const int32 Change = bDeposit ? 1 : -1;
    Items.Pack[Index] -= Change;
    Next.MineStored[Index] += Change;
    return Commit(Inventory, Items, Next);
}

FText FFFHomestead::TryDeath(FFFInventory& Inventory, int32 ExpectedLife, FVector Location)
{
    if (!IsValid(Inventory) || Life != ExpectedLife || Life == MAX_int32 || !InWorld(Location, bValley) || Location.Z != 0)
    {
        return LOCTEXT("Death", "Invalid death event or cache location.");
    }
    FFFInventory Items = Inventory;
    FFFHomestead Next = *this;
    ++Next.Life;
    FFFCache Cache;
    bool bHasDrop = false;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cache.Items); ++Index)
    {
        Cache.Items[Index] = Items.Pack[Index];
        Items.Pack[Index] = 0;
        bHasDrop |= Cache.Items[Index] > 0;
    }
    if (bHasDrop)
    {
        Cache.Id = FGuid::NewGuid();
        Cache.Location = Location;
        Cache.bHadFieldAnchor = bFieldActive;
        Next.Caches.Add(Cache);
    }
    if (Items.IsEquipped())
    {
        Items.Durability = FMath::Max(0, Items.Durability - Items.GetMaxDurability() / 10);
    }
    if (!bHasDrop && Items.GetDurability() == Inventory.GetDurability())
    {
        // An empty starter pack must keep its zero inventory revision.
        Life = Next.Life;
        return FText::GetEmpty();
    }
    return Commit(Inventory, Items, Next);
}

FText FFFHomestead::TryRecover(FFFInventory& Inventory, FGuid Id, int32 Revision)
{
    if (const FText Error = CheckRequest(Inventory, Revision); !Error.IsEmpty())
    {
        return Error;
    }
    const int32 Slot = Caches.IndexOfByPredicate([Id](const FFFCache& Cache) { return Cache.Id == Id; });
    if (Slot == INDEX_NONE)
    {
        return LOCTEXT("MissingCache", "This cache is no longer available.");
    }
    FFFInventory Items = Inventory;
    FFFHomestead Next = *this;
    bool bMoved = false;
    bool bRemaining = false;
    FFFCache& Cache = Next.Caches[Slot];
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cache.Items); ++Index)
    {
        const FFFItemDefinition& Item = FFFInventory::GetItem(static_cast<EFFItem>(Index));
        while (Cache.Items[Index] && Items.Pack[Index] < Item.StackLimit
            && (Items.Pack[Index] || Items.GetSlots() < FFFInventory::PackSlots)
            && Items.GetWeight() + Item.Weight <= FFFInventory::MaxWeight)
        {
            --Cache.Items[Index];
            ++Items.Pack[Index];
            bMoved = true;
        }
        bRemaining |= Cache.Items[Index] > 0;
    }
    if (!bMoved)
    {
        return LOCTEXT("Full", "Make room in your pack first.");
    }
    if (!bRemaining)
    {
        Next.Caches.RemoveAt(Slot);
    }
    return Commit(Inventory, Items, Next);
}

#undef LOCTEXT_NAMESPACE
