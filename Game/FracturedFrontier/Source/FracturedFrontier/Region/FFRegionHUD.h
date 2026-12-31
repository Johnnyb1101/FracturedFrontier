#pragma once

#include "Blueprint/UserWidget.h"
#include "FFRegionHUD.generated.h"

class UCanvasPanel;
class UBorder;
class USizeBox;
class UTextBlock;

struct FFFRegionView
{
    FString Goal, Bearing, Conditions, Hint, Feedback;
    FString Experience, Effects, Supplies;
    FString Title, Actions, Detail, Footer;
    FString BossName;
    float BossFraction = 0.f;
};

/** Renders session display values using the region widget and its responsive trail card. */
UCLASS(Abstract)
class UFFRegionHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    void Display(const FFFRegionView& View, const struct FFFInventory& Items, const struct FFFHomestead& Home);

    void Scene(const FString& Heading, const FString& Subtitle, bool bCanSkip);

#if UE_BUILD_DEVELOPMENT
    void PracticePanel(bool bShow, bool bInPractice, bool bFighting, const FString& SwordName, bool bBuckler, const FString& Note);
#endif

protected:
    virtual void NativeOnInitialized() override;

private:
    void UpdateTrailWidth();

    UPROPERTY(Transient)
    TObjectPtr<USizeBox> TrailCard;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> TrailTitle;

    float TrailMaxWidth = 0.f;

#if UE_BUILD_DEVELOPMENT
    TWeakObjectPtr<UCanvasPanel> PracticeOverlay;
    TWeakObjectPtr<UTextBlock> PracticeSword;
    TWeakObjectPtr<UTextBlock> PracticeShield;
    TWeakObjectPtr<UTextBlock> PracticeStatus;
    TWeakObjectPtr<UTextBlock> PracticeReturn;
    TWeakObjectPtr<UTextBlock> PracticeResume;
    TWeakObjectPtr<UTextBlock> PracticeRetry;
    TWeakObjectPtr<UTextBlock> PracticeRefill;
#endif
    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UCanvasPanel> BossScenePanel;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UCanvasPanel> BossVitalPanel;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> BossHeading;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> BossSubtitle;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> BossSkip;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> BossVitalText;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UBorder> BossVitalFill;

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
