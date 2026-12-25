#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FFCampHUD.generated.h"

class UCanvasPanel;
class UTextBlock;

UCLASS(Abstract)
class UFFCampHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    void Display(const FString& Time, const FString& Title, const FString& Lines, const FString& Help);

private:
    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> ClockText;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UCanvasPanel> CampPanel;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Heading;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Details;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> ActionText;
};
