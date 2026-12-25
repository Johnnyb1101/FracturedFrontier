#include "Workshop/FFWorkshopHUD.h"

#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Inventory/FFInventory.h"
#include "Progression/FFProgression.h"

namespace
{
    FString EquippedText(const FFFInventory& Items)
    {
        if (!Items.IsEquipped())
        {
            return TEXT("Training sword");
        }
        return FString::Printf(TEXT("%s   /   +%.0f damage   /   %d of %d"),
            Items.GetQuality() == 2 ? TEXT("Tempered") : TEXT("Iron sword"), Items.GetDamageBonus(),
            Items.GetDurability(), Items.GetMaxDurability());
    }

    void SetWorkshopText(UTextBlock* Field, const FString& Text)
    {
        if (Field->GetText().ToString() != Text)
        {
            Field->SetText(FText::FromString(Text));
        }
    }
}

void UFFWorkshopHUD::ShowPack(bool bShow)
{
    Pack->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UFFWorkshopHUD::UpdateHint(const FString& Hint, bool bShowAim, const FFFInventory& Items, float TonicRemaining)
{
    Crosshair->SetVisibility(bShowAim ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    SetWorkshopText(FocusHint, Hint);
    FString Status = EquippedText(Items);
    if (TonicRemaining > 0.f)
    {
        Status += FString::Printf(TEXT("     /     Tonic  %ds"), FMath::CeilToInt(TonicRemaining));
    }
    SetWorkshopText(Condition, Status);
}

void UFFWorkshopHUD::UpdatePack(const FFFInventory& Items, const FFFProgression& Progress, bool bAtForge, int32 Selected)
{
    SetWorkshopText(Capacity, FString::Printf(TEXT("PACK   %d / %d      WEIGHT   %d / %d      STASH   %d / %d"),
        Items.GetSlots(), Items.PackSlots, Items.GetWeight(), Items.MaxWeight, Items.GetSlots(true), Items.StashSlots));
    FString Names, Counts, Stash;
    for (int32 Row = 0; Row < static_cast<int32>(EFFItem::Count); ++Row)
    {
        const EFFItem Item = static_cast<EFFItem>(Row);
        Names += FString::Printf(TEXT("%s  %s\n"), Row == Selected ? TEXT(">") : TEXT("  "), Items.GetItem(Item).Name);
        Counts += FString::Printf(TEXT("%d\n"), Items.GetCount(Item));
        Stash += FString::Printf(TEXT("%d\n"), Items.GetCount(Item, true));
    }
    SetWorkshopText(ItemNames, Names);
    SetWorkshopText(Carried, Counts);
    SetWorkshopText(Stored, Stash);
    FString Gear = Items.IsEquipped()
        ? FString::Printf(TEXT("Iron sword equipped    /    +%.0f damage"), Items.GetDamageBonus())
        : TEXT("Training sword equipped");
    if (Items.GetQuality() > 0)
    {
        Gear += FString::Printf(TEXT("\n%s   /   Durability %d of %d"),
            Items.GetQuality() == 2 ? TEXT("Tempered iron") : TEXT("Standard iron"),
            Items.GetDurability(), Items.GetMaxDurability());
        if (Items.GetDurability() == 0)
        {
            Gear += TEXT("   /   Repair at forge");
        }
    }
    SetWorkshopText(Equipment, Gear);
    SetWorkshopText(Practice, FString::Printf(TEXT("Crafting   %d      /      %d skill points\n%s"),
        Items.GetProficiency(), Progress.GetAvailablePoints(),
        Progress.IsSmithingUnlocked() ? TEXT("Smithing learned   /   Tempering enabled")
        : Progress.HasCraftAward() ? TEXT("[ B ]   Learn Smithing for 1 point") : TEXT("Craft once to unlock Smithing")));
    SetWorkshopText(Bench, bAtForge ? TEXT("FORGE     /     1-4   CRAFT") : TEXT("RECIPES     /     E AT THE FORGE TO CRAFT"));
    SetWorkshopText(Controls, bAtForge ? TEXT("Z / X   Select      R   Store one      V   Take one      G   Equip / stow      T   Drink      I   Close")
        : TEXT("G   Equip / stow sword       T   Drink tonic       J   Save recovery copy       O   Load copy       I   Close"));
    UTextBlock* Fields[] = {Recipe1, Recipe2, Recipe3, Recipe4};
    static_assert(UE_ARRAY_COUNT(Fields) == static_cast<int32>(EFFRecipe::Count));
    const TCHAR* Clues[] = {TEXT("Gather iron ore and timber"), TEXT("Forge a sword and loot the Warden chest"),
        TEXT("Gather herbs"), TEXT("Forge an iron sword")};
    const TCHAR* Effects[] = {TEXT("+5 damage"), TEXT("+10 damage"), TEXT("+30 stamina for 60s"), TEXT("Full durability")};
    static_assert(UE_ARRAY_COUNT(Fields) == UE_ARRAY_COUNT(Clues) && UE_ARRAY_COUNT(Fields) == UE_ARRAY_COUNT(Effects));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Fields); ++Index)
    {
        const EFFRecipe Recipe = static_cast<EFFRecipe>(Index);
        if (!Items.IsKnown(Recipe))
        {
            SetWorkshopText(Fields[Index], FString::Printf(TEXT("[ %d ]   Undiscovered\n%s"), Index + 1, Clues[Index]));
            continue;
        }
        const auto& Definition = Items.GetRecipe(Recipe);
        const auto Error = Items.PreviewCraft(Recipe, Progress.IsSmithingUnlocked());
        SetWorkshopText(Fields[Index], FString::Printf(TEXT("[ %d ]   %s   /   %s\n%s\n%s"), Index + 1, Definition.Name,
            Effects[Index], Definition.Ingredients, Error.IsEmpty() ? TEXT("Ready at the forge") : *Error.ToString()));
    }
}
