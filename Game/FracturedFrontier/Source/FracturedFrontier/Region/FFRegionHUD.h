#pragma once

#include "Blueprint/UserWidget.h"
#include "FFRegionHUD.generated.h"

class UCanvasPanel;
class UCanvasPanelSlot;
class UBorder;
class UProgressBar;
class USizeBox;
class UTextBlock;
class UVerticalBox;
class SFFRegionMinimap;

struct FFFRegionView
{
    FString Hint, Feedback;
    FString Experience, Effects, Supplies;
    FString Title, Actions, Detail, Footer;
    FString BossName;
    float BossFraction = 0.f;
};

/** Owns the region HUD layout and reads presentation values from the current journey. */
UCLASS(Abstract)
class UFFRegionHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    void Display(const FFFRegionView& View);

    void Scene(const FString& Heading, const FString& Subtitle, bool bCanSkip);

#if UE_BUILD_DEVELOPMENT
    void PracticePanel(bool bShow, bool bInPractice, bool bFighting, const FString& SwordName, bool bBuckler, const FString& Note);
#endif

protected:
    virtual void NativeOnInitialized() override;

private:
    void BuildVitals(UCanvasPanel& Root, UBorder& Backing, const UCanvasPanelSlot& OldAnchor);
    bool BuildNavigation(UCanvasPanel& Root);
    void BuildContext(UCanvasPanel& Root);
    void UpdateWidths();
    void UpdateCornerReadouts(const FFFRegionView& View);

    UPROPERTY(Transient)
    TObjectPtr<USizeBox> VitalsCard;

    UPROPERTY(Transient)
    TObjectPtr<USizeBox> ContextCard;

    UPROPERTY(Transient)
    TObjectPtr<UProgressBar> HealthMeter;

    UPROPERTY(Transient)
    TObjectPtr<UProgressBar> StaminaMeter;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> HealthValue;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> StaminaValue;

    UPROPERTY(Transient)
    TObjectPtr<USizeBox> NavigationColumn;

    UPROPERTY(Transient)
    TObjectPtr<UVerticalBox> MapReadout;

    UPROPERTY(Transient)
    TObjectPtr<USizeBox> MapSize;

    TSharedPtr<SFFRegionMinimap> Minimap;
    float NavigationMaxWidth = 0.f;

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
    TObjectPtr<UTextBlock> Interaction;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> Notice;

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
