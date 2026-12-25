#include "Region/FFRegionHUD.h"

#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Homestead/FFHomestead.h"

void UFFRegionHUD::Display(const FFFRegionView& View, const FFFInventory& Items, const FFFHomestead& Home)
{
    auto Write = [](UTextBlock* Field, const FString& Text)
    {
        if (Field->GetText().ToString() != Text)
        {
            Field->SetText(FText::FromString(Text));
        }
    };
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
    Write(Equipment, FString::Printf(TEXT("Load   %d / %d     ·     %s"), Items.GetWeight(), FFFInventory::MaxWeight,
        Items.IsEquipped() ? TEXT("Iron sword equipped") : Items.GetQuality() ? TEXT("Iron sword in pack") : TEXT("Training sword")));
    ForgePanel->SetVisibility(View.Title.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    if (!View.Title.IsEmpty())
    {
        Write(ForgeTitle, View.Title);
        Write(StoreKey, View.Actions);
        Write(TakeKey, View.Detail);
        Write(Leave, View.Footer);
    }
}
