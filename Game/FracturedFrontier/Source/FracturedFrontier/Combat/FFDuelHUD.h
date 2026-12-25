#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FFDuelHUD.generated.h"

class UCanvasPanel;
class UFFCombatComponent;
class UProgressBar;
class UTextBlock;
struct FFFProgression;
enum class EFFDuelState : uint8;

UCLASS(Abstract)
class UFFDuelHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    void Refresh(EFFDuelState Round, const UFFCombatComponent& Player, const UFFCombatComponent& Enemy,
        const FFFProgression& Progress, bool bShowSkills, const FString& Feedback, bool bWorkshop = false, bool bHome = false);

private:
    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UProgressBar> Health;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UProgressBar> Stamina;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UProgressBar> OpponentHealth;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UProgressBar> Windup;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Vitals;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Mastery;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Opponent;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Intent;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Banner;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Prompt;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Hint;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UCanvasPanel> Skills;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Points;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Node1;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Node2;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Node3;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Node4;
};
