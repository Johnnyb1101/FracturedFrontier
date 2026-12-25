#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FFWorkshopHUD.generated.h"

class UCanvasPanel;
class UTextBlock;
struct FFFInventory;
struct FFFProgression;

UCLASS(Abstract)
class UFFWorkshopHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    void ShowPack(bool bShow);
    void UpdateHint(const FString& Hint, bool bShowAim, const FFFInventory& Items, float TonicRemaining);
    void UpdatePack(const FFFInventory& Items, const FFFProgression& Progress, bool bAtForge, int32 Selected);

private:
    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UCanvasPanel> Pack;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Crosshair;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> FocusHint;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Condition;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Capacity;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> ItemNames;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Carried;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Stored;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Equipment;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Bench;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Practice;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Controls;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Recipe1;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Recipe2;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Recipe3;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Recipe4;
};
