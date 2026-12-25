#pragma once

#include "Blueprint/UserWidget.h"
#include "FFRegionHUD.generated.h"

class UCanvasPanel;
class UTextBlock;

struct FFFRegionView
{
    FString Goal, Bearing, Conditions, Hint, Feedback;
    FString Experience, Effects, Supplies;
    FString Title, Actions, Detail, Footer;
};

/** Visual layout lives in WBP_FFRegionHUD. The session supplies only display values. */
UCLASS(Abstract)
class UFFRegionHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    void Display(const FFFRegionView& View, const struct FFFInventory& Items, const struct FFFHomestead& Home);

private:
    UPROPERTY(meta=(BindWidgetOptional))
    TObjectPtr<UTextBlock> Experience;

    UPROPERTY(meta=(BindWidgetOptional))
    TObjectPtr<UTextBlock> Effects;

    UPROPERTY(meta=(BindWidgetOptional))
    TObjectPtr<UTextBlock> Supplies;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Objective;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Direction;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Weather;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Interaction;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Notice;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> PackCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> StashCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> ChestCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> WoodPackCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> WoodStashCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> WoodChestCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Equipment;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> ForgeTitle;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> StoreKey;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> TakeKey;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Leave;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UCanvasPanel> ForgePanel;
};
