#include "Region/FFRegionHUD.h"

#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Homestead/FFHomestead.h"

void UFFRegionHUD::Display(const FFFRegionView& View, const FFFInventory& Items, const FFFHomestead& Home)
{
    auto Write = [](UTextBlock* Field, const FString& Text)
    {
        if (Field && Field->GetText().ToString() != Text)
        {
            Field->SetText(FText::FromString(Text));
        }
    };
    Write(Experience, View.Experience);
    Write(Effects, View.Effects);
    Write(Supplies, View.Supplies);
    Write(Objective, View.Goal);
    Write(Direction, View.Bearing);
    Write(Weather, View.Conditions);
    Write(Interaction, View.Hint);
    Write(Notice, View.Feedback);
    auto Row = [&](EFFItem Type, UTextBlock* Pack, UTextBlock* Forge, UTextBlock* Chest)
    {
        Write(Pack, FString::FromInt(Items.GetCount(Type)));
        Write(Forge, FString::FromInt(Items.GetCount(Type, true)));
        Write(Chest, Home.Has(EFFPiece::Chest) ? FString::FromInt(Home.GetStored(Type)) : FString(TEXT("-")));
    };
    Row(EFFItem::Ore, PackCount, StashCount, ChestCount);
    Row(EFFItem::Timber, WoodPackCount, WoodStashCount, WoodChestCount);
    const FString Sword = Items.GetQuality()
        ? FString::Printf(TEXT("%s %d/%d%s"), Items.GetQuality() > 1 ? TEXT("Tempered") : TEXT("Iron"), Items.GetDurability(), Items.GetMaxDurability(),
            Items.IsEquipped() ? TEXT(" equipped") : TEXT(" packed"))
        : TEXT("Training sword");
    Write(Equipment, FString::Printf(TEXT("Load %d/%d   ·   %s   ·   Ember %d"), Items.GetWeight(), FFFInventory::MaxWeight,
        *Sword, Items.GetCount(EFFItem::Ember)));
    ForgePanel->SetVisibility(View.Title.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    if (!View.Title.IsEmpty())
    {
        Write(ForgeTitle, View.Title);
        Write(StoreKey, View.Actions);
        Write(TakeKey, View.Detail);
        Write(Leave, View.Footer);
    }
}
