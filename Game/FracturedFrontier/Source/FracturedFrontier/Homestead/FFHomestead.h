#pragma once

#include "CoreMinimal.h"
#include "Inventory/FFInventory.h"

// The first five IDs are also stable slots in the world snapshot.
enum class EFFPiece : uint8 { Foundation, Shelter, Chest, Fire, Anchor, FieldAnchor, Cache, Count };

struct FRACTUREDFRONTIER_API FFFCache
{
    FGuid Id;
    FVector Location = FVector::ZeroVector;
    int32 Items[4] = {};
    bool bHadFieldAnchor = false;
};

// One authored world and one owner per record. The placed chest owns Stored.
// Positions are in world units, with structures and cache markers on the ground.
struct FRACTUREDFRONTIER_API FFFHomestead
{
    static constexpr int32 PieceCount = static_cast<int32>(EFFPiece::FieldAnchor);
    static constexpr int32 MaxCaches = 13; // At least one unit per cache, at most 4+4+4+1 gathered.

    FGuid Owner;
    int32 Life = 1;
    double ClockSeconds = 60.0;
    bool bFieldActive = false;
    bool bValley = false;
    // In the valley the mine claim activates the field anchor and opens the locker.
    bool bMineCleared = false;
    int32 MineStored[4] = {};
    FVector Position = FVector(-3100, 0, 100);
    FGuid PieceIds[PieceCount] = {};
    FVector Locations[PieceCount] = {};
    int32 Stored[4] = {};
    TArray<FFFCache> Caches;

    static double GetRadius(EFFPiece Piece);
    static EFFItem GetCost(EFFPiece Piece);
    static bool InWorld(FVector Location, bool bValley = false);
    bool Has(EFFPiece Piece) const;
    FVector GetLocation(EFFPiece Piece) const;
    int32 GetStored(EFFItem Item) const;
    bool IsValid(const FFFInventory& Inventory) const;

    // Range, live collision, actor authority and action state are checked by the caller.
    // These transactions update both records on success and neither on failure.
    FText CheckPlacement(EFFPiece Piece, FVector Location) const;
    FText TryBuild(FFFInventory& Inventory, EFFPiece Piece, FVector Location, int32 Revision);
    FText TryDismantle(FFFInventory& Inventory, EFFPiece Piece, int32 Revision);
    FText TryStore(FFFInventory& Inventory, EFFItem Item, bool bDeposit, int32 Revision);
    FText TryClaimMine(FFFInventory& Inventory, int32 Revision);
    FText TryMineStore(FFFInventory& Inventory, EFFItem Item, bool bDeposit, int32 Revision);
    FText TryDeath(FFFInventory& Inventory, int32 ExpectedLife, FVector Location);
    FText TryRecover(FFFInventory& Inventory, FGuid Id, int32 Revision);

private:
    FText CheckRequest(const FFFInventory& Inventory, int32 Revision) const;
    FText Commit(FFFInventory& Inventory, FFFInventory& NextInventory, FFFHomestead& Next);
};
