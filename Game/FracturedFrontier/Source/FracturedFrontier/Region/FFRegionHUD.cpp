#include "Region/FFRegionHUD.h"

#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"

void UFFRegionHUD::Display(const FString& Route, const FString& Bearing, const FString& Prompt,
    const FString& Message, int32 Carried, int32 Stored, bool bOpen)
{
    auto Write = [](UTextBlock* Field, const FString& Text)
    {
        if (Field->GetText().ToString() != Text)
        {
            Field->SetText(FText::FromString(Text));
        }
    };
    Write(Objective, Route);
    Write(Direction, Bearing);
    Write(Interaction, Prompt);
    Write(Notice, Message);
    Write(PackCount, FString::FromInt(Carried));
    Write(StashCount, FString::FromInt(Stored));
    ForgePanel->SetVisibility(bOpen ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
