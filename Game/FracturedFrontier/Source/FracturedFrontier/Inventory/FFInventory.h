#pragma once

#include "CoreMinimal.h"
#include "FFInventory.generated.h"

// Stable indices in the workshop snapshot. Append new items with a schema change.
enum class EFFItem : uint8 { Ore, Timber, Herb, Ember, Sword, Tonic, Count };
enum class EFFRecipe : uint8 { Forge, Temper, Brew, Repair, Count };

struct FFFItemDefinition
{
    const TCHAR* Name;
    int32 Weight;
    int32 StackLimit;
};

struct FFFRecipeDefinition
{
    const TCHAR* Name;
    const TCHAR* Ingredients;
    int32 Inputs[4]; // Ore, timber, herb, ember
    bool bRequiresSword;
    bool bRequiresSmithing;
};

USTRUCT()
struct FRACTUREDFRONTIER_API FFFInventory
{
    GENERATED_BODY()

public:
    static constexpr int32 NodeCount = 7;
    static constexpr int32 PackSlots = 4;
    static constexpr int32 JourneyPackSlots = 30;
    static constexpr int32 StashSlots = 3;
    static constexpr int32 MaxWeight = 16;

    static EFFItem GetYieldItem(int32 Node);
    static int32 GetYieldCount(int32 Node);
    static const FFFItemDefinition& GetItem(EFFItem Item);
    static const FFFRecipeDefinition& GetRecipe(EFFRecipe Recipe);

    bool IsValid() const;
    // Compare inventory contents across saves, independent of the current mode's capacity.
    bool operator==(const FFFInventory& Other) const;
    bool IsClaimed(int32 Node) const;
    bool IsKnown(EFFRecipe Recipe) const;
    int32 GetRevision() const { return Revision; }
    int32 GetCount(EFFItem Item, bool bStash = false) const;
    void EnableJourneyPack() { bJourneyPack = true; }
    int32 GetPackCapacity() const { return bJourneyPack ? JourneyPackSlots : PackSlots; }
    int32 GetSlots(bool bStash = false) const;
    int32 GetWeight() const;
    int32 GetProficiency() const { return Proficiency; }
    int32 GetTonicsUsed() const;
    bool IsEquipped() const { return bEquipped; }
    int32 GetQuality() const { return Quality; }
    int32 GetDurability() const { return Durability; }
    int32 GetMaxDurability() const { return Quality * 20; }
    float GetDamageBonus() const;

    // Empty text means success. The caller validates interaction range, victory and active effects.
    FText TryGather(int32 Node, int32 ExpectedRevision);
    FText TryTransfer(EFFItem Item, int32 Quantity, bool bToStash, int32 ExpectedRevision);
    FText PreviewCraft(EFFRecipe Recipe, bool bSmithing) const;
    FText TryCraft(EFFRecipe Recipe, bool bSmithing, int32 ExpectedRevision);
    FText TryEquip(int32 ExpectedRevision);
    FText TryDrink(int32 ExpectedRevision);
    bool WearSword();

private:
    friend class UFFWorkshopSaveGame;
    friend struct FFFRegionSnapshot;
    friend struct FFFHomestead;

    FText CheckRequest(int32 ExpectedRevision) const;
    FText FinalizeChange(int32 Steps = 1);
    FText CommitChange(FFFInventory& Next);

    // Runtime rule selected by the owning mode. Workshop and standalone Homestead keep four slots.
    bool bJourneyPack = false;

    // Each item has at most one stack per container in this finite gathering loop.
    UPROPERTY(SaveGame)
    int32 Pack[6] = {};

    UPROPERTY(SaveGame)
    int32 Stash[6] = {};

    // Material units in structures, home storage and death caches. Homestead
    // validation reconciles these totals against the individual world records.
    UPROPERTY(SaveGame)
    int32 External[4] = {};

    UPROPERTY(SaveGame)
    int32 ClaimedNodes = 0;

    UPROPERTY(SaveGame)
    int32 Revision = 0;

    UPROPERTY(SaveGame)
    int32 Proficiency = 0;

    // There is exactly one craftable sword. Its condition follows it between containers.
    UPROPERTY(SaveGame)
    int32 Quality = 0;

    UPROPERTY(SaveGame)
    int32 Durability = 0;

    UPROPERTY(SaveGame)
    bool bEquipped = false;
};
