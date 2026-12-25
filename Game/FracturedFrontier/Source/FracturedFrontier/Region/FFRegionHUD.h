#pragma once

#include "Blueprint/UserWidget.h"
#include "FFRegionHUD.generated.h"

class UCanvasPanel;
class UTextBlock;

/** Visual layout lives in WBP_FFRegionHUD. The session supplies only display values. */
UCLASS(Abstract)
class UFFRegionHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    void Display(const FString& Route, const FString& Bearing, const FString& Prompt,
        const FString& Message, int32 Carried, int32 Stored, bool bOpen);

private:
    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Objective;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Direction;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Interaction;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Notice;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> PackCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> StashCount;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UCanvasPanel> ForgePanel;
};
