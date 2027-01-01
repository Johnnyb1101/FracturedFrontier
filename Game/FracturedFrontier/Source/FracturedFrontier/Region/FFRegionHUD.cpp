#include "Region/FFRegionHUD.h"

#include "Region/FFRegionMinimap.h"
#include "Brushes/SlateColorBrush.h"
#include "Combat/FFCombatComponent.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/NativeWidgetHost.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/TextBlock.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/SWidget.h"

namespace
{
    constexpr float VitalsWidth = 336.f;
    constexpr float MinimapDiameter = 212.f;
    constexpr float ContextMaxWidth = 580.f;
    constexpr float ContextInset = 14.f;
    const FLinearColor HudShade(.017f, .018f, .018f, .95f);
    const FLinearColor HudBrass(.48f, .37f, .23f);
    const FLinearColor HudInk(.88f, .85f, .79f);
}

void UFFRegionHUD::NativeOnInitialized()
{
    Super::NativeOnInitialized();

    auto* Root = Cast<UCanvasPanel>(WidgetTree->RootWidget);
    auto* TrailShade = WidgetTree->FindWidget(TEXT("TrailShade"));
    auto* VitalsAnchor = TrailShade ? Cast<UCanvasPanelSlot>(TrailShade->Slot) : nullptr;
    if (!Root || !VitalsAnchor || TrailShade->GetParent() != Root)
    {
        return;
    }

    BuildVitals(*Root, *VitalsAnchor);
    auto* ProgressShade = WidgetTree->FindWidget(TEXT("ProgressShade"));
    auto* MapAnchor = ProgressShade ? Cast<UCanvasPanelSlot>(ProgressShade->Slot) : nullptr;
    if (MapAnchor && ProgressShade->GetParent() == Root)
    {
        BuildNavigation(*Root, *MapAnchor);
    }
    BuildContext(*Root);

    // The Blueprint still owns the art and controls for active panels. Remove
    // the old standalone widgets so they cannot reappear after a boss scene.
    for (const TCHAR* Name : {
        TEXT("TrailShade"), TEXT("TrailEdge"), TEXT("SmallSeal"), TEXT("SmallSealInset"), TEXT("RegionName"),
        TEXT("Objective"), TEXT("Direction"), TEXT("Weather"),
        TEXT("ProgressShade"), TEXT("ProgressEdge"), TEXT("ProgressRule"),
        TEXT("Experience"), TEXT("Effects"), TEXT("Supplies")})
    {
        if (UWidget* Widget = WidgetTree->FindWidget(FName(Name)); Widget && Widget->GetParent() == Root)
        {
            Widget->RemoveFromParent();
        }
    }

    for (UWidget* Widget : Root->GetAllChildren())
    {
        if (const auto* WidgetSlot = Cast<UCanvasPanelSlot>(Widget->Slot))
        {
            const FAnchors Anchors = WidgetSlot->GetAnchors();
            if (Anchors.Minimum == Anchors.Maximum && Anchors.Minimum.Y == 1.f
                && (Anchors.Minimum.X == 0.f || Anchors.Minimum.X == 1.f))
            {
                Widget->RemoveFromParent();
            }
        }
    }

    UpdateWidths();
}

void UFFRegionHUD::BuildVitals(UCanvasPanel& Root, const UCanvasPanelSlot& OldAnchor)
{
    const FAnchorData Layout = OldAnchor.GetLayout();
    const int32 ZOrder = OldAnchor.GetZOrder();

    auto* Card = WidgetTree->ConstructWidget<USizeBox>();
    VitalsCard = Card;
    Card->SetVisibility(ESlateVisibility::Collapsed);
    auto* Anchor = Root.AddChildToCanvas(Card);
    Anchor->SetLayout(Layout);
    Anchor->SetAutoSize(true);
    Anchor->SetZOrder(ZOrder);

    auto* Meters = WidgetTree->ConstructWidget<UVerticalBox>();
    Card->SetContent(Meters);

    auto AddMeter = [&](const FText& Name, const FLinearColor& Fill, UProgressBar*& Bar, UTextBlock*& Value)
    {
        auto* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
        Meters->AddChildToVerticalBox(Line)->SetPadding(FMargin(0.f, 1.f, 0.f, 2.f));

        FProgressBarStyle Style;
        Style.SetBackgroundImage(FSlateColorBrush(FLinearColor(.075f, .075f, .067f)));
        Style.SetFillImage(FSlateColorBrush(Fill));
        Bar = WidgetTree->ConstructWidget<UProgressBar>();
        Bar->SetWidgetStyle(Style);
        Bar->SetBorderPadding(FVector2D::ZeroVector);
        Bar->SetFillColorAndOpacity(FLinearColor::White);

        auto* Rim = WidgetTree->ConstructWidget<UBorder>();
        Rim->SetBrushColor(HudBrass);
        Rim->SetPadding(FMargin(1.f));
        Rim->SetContent(Bar);
        auto* Thin = WidgetTree->ConstructWidget<USizeBox>();
        Thin->SetHeightOverride(10.f);
        Thin->SetContent(Rim);
        auto* MeterSlot = Line->AddChildToHorizontalBox(Thin);
        MeterSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        MeterSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
        MeterSlot->SetVerticalAlignment(VAlign_Center);

#if WITH_ACCESSIBILITY
        Bar->TakeWidget()->SetAccessibleBehavior(EAccessibleBehavior::Custom, Name);
#endif

        auto ValueFont = Interaction->GetFont();
        ValueFont.OutlineSettings.OutlineSize = 2;
        ValueFont.OutlineSettings.OutlineColor = FLinearColor(.012f, .014f, .012f);
        Value = WidgetTree->ConstructWidget<UTextBlock>();
        Value->SetFont(ValueFont);
        Value->SetFontSize(17.f);
        Value->SetColorAndOpacity(HudInk);
        Value->SetJustification(ETextJustify::Right);
        auto* ValueWidth = WidgetTree->ConstructWidget<USizeBox>();
        ValueWidth->SetWidthOverride(91.f);
        ValueWidth->SetContent(Value);
        Line->AddChildToHorizontalBox(ValueWidth)->SetVerticalAlignment(VAlign_Center);
    };

    UProgressBar* Meter = nullptr;
    UTextBlock* Value = nullptr;
    AddMeter(NSLOCTEXT("FFRegionHUD", "Health", "Health"), FLinearColor(.49f, .205f, .16f), Meter, Value);
    HealthMeter = Meter;
    HealthValue = Value;
    AddMeter(NSLOCTEXT("FFRegionHUD", "Stamina", "Stamina"), FLinearColor(.29f, .39f, .23f), Meter, Value);
    StaminaMeter = Meter;
    StaminaValue = Value;
}

void UFFRegionHUD::BuildNavigation(UCanvasPanel& Root, const UCanvasPanelSlot& OldAnchor)
{
    auto* Map = WidgetTree->ConstructWidget<UVerticalBox>();
    MapReadout = Map;
    Map->SetVisibility(ESlateVisibility::Collapsed);
    auto* Anchor = Root.AddChildToCanvas(Map);
    Anchor->SetLayout(OldAnchor.GetLayout());
    Anchor->SetZOrder(OldAnchor.GetZOrder());
    Anchor->SetAutoSize(true);

    auto* Name = WidgetTree->ConstructWidget<UTextBlock>();
    Name->SetFont(Interaction->GetFont());
    Name->SetFontSize(17.f);
    Name->SetText(NSLOCTEXT("FFRegionHUD", "VerdantWilds", "Verdant Wilds"));
    Name->SetColorAndOpacity(HudInk);
    auto* LabelBacking = WidgetTree->ConstructWidget<UBorder>();
    LabelBacking->SetBrushColor(HudShade);
    LabelBacking->SetPadding(FMargin(10.f, 3.f));
    LabelBacking->SetContent(Name);
    auto* LabelRow = Map->AddChildToVerticalBox(LabelBacking);
    LabelRow->SetHorizontalAlignment(HAlign_Center);
    LabelRow->SetPadding(FMargin(0.f, 0.f, 0.f, 5.f));

    auto* Square = WidgetTree->ConstructWidget<USizeBox>();
    MapSize = Square;
    Map->AddChildToVerticalBox(Square)->SetHorizontalAlignment(HAlign_Center);
    auto* Host = WidgetTree->ConstructWidget<UNativeWidgetHost>();
    Minimap = SNew(SFFRegionMinimap);
    Host->SetContent(Minimap.ToSharedRef());
    Square->SetContent(Host);

}

void UFFRegionHUD::BuildContext(UCanvasPanel& Root)
{
    auto* Card = WidgetTree->ConstructWidget<USizeBox>();
    ContextCard = Card;
    Card->SetVisibility(ESlateVisibility::Collapsed);
    auto* Anchor = Root.AddChildToCanvas(Card);
    Anchor->SetAnchors(FAnchors(.5f, .79f));
    Anchor->SetAlignment(FVector2D(.5, 1.));
    Anchor->SetAutoSize(true);
    Anchor->SetZOrder(10);

    auto* Stack = WidgetTree->ConstructWidget<UVerticalBox>();
    Card->SetContent(Stack);
    for (UTextBlock* Line : {Interaction.Get(), Notice.Get()})
    {
        auto* Shade = WidgetTree->ConstructWidget<UBorder>();
        Shade->SetBrushColor(HudShade);
        Shade->SetPadding(FMargin(ContextInset, 5.f));
        Shade->SetContent(Line);
        auto* Row = Stack->AddChildToVerticalBox(Shade);
        Row->SetHorizontalAlignment(HAlign_Center);
        Row->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));
        Line->SetJustification(ETextJustify::Center);
        Line->SetAutoWrapText(false);
        Line->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
    }
}

void UFFRegionHUD::UpdateWidths()
{
    const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), UE_SMALL_NUMBER);
    const double ViewportWidth = UWidgetLayoutLibrary::GetViewportSize(this).X / Scale;
    auto FitWidth = [&](const UWidget& Card, float Desired)
    {
        const double Offset = FMath::Abs(CastChecked<UCanvasPanelSlot>(Card.Slot)->GetPosition().X);
        return ViewportWidth > 0.0
            ? static_cast<float>(FMath::Clamp(ViewportWidth * .43 - Offset, 1.0, static_cast<double>(Desired)))
            : Desired;
    };
    if (VitalsCard)
    {
        const float LeftWidth = FitWidth(*VitalsCard, VitalsWidth);
        if (!FMath::IsNearlyEqual(LeftWidth, VitalsCard->GetWidthOverride()))
        {
            VitalsCard->SetWidthOverride(LeftWidth);
        }
    }
    if (ContextCard)
    {
        const float Width = ViewportWidth > 0.0
            ? static_cast<float>(FMath::Clamp(ViewportWidth * .57, 1.0, static_cast<double>(ContextMaxWidth)))
            : ContextMaxWidth;
        if (!FMath::IsNearlyEqual(Width, ContextCard->GetWidthOverride()))
        {
            ContextCard->SetWidthOverride(Width);
            Interaction->SetWrapTextAt(FMath::Max(1.f, Width - 2.f * ContextInset));
            Notice->SetWrapTextAt(FMath::Max(1.f, Width - 2.f * ContextInset));
        }
    }
    if (MapReadout)
    {
        const float Diameter = FitWidth(*MapReadout, MinimapDiameter);
        if (!FMath::IsNearlyEqual(Diameter, MapSize->GetWidthOverride()))
        {
            MapSize->SetWidthOverride(Diameter);
            MapSize->SetHeightOverride(Diameter);
        }
    }
}

void UFFRegionHUD::UpdateCornerReadouts(const FFFRegionView& View)
{
    const APawn* Pawn = GetOwningPlayerPawn();
    const UFFCombatComponent* Combat = Pawn ? Pawn->FindComponentByClass<UFFCombatComponent>() : nullptr;
    if (VitalsCard)
    {
        const bool bReady = Combat && Combat->GetMaxHealth() > 0.f && Combat->GetMaxStamina() > 0.f;
        VitalsCard->SetVisibility(bReady ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        if (bReady)
        {
            auto UpdateMeter = [](UProgressBar& Bar, UTextBlock& Value, float Current, float Maximum, bool bRoundUp)
            {
                Current = FMath::Clamp(Current, 0.f, Maximum);
                Bar.SetPercent(Current / Maximum);
                const int32 Number = bRoundUp ? FMath::CeilToInt(Current) : FMath::FloorToInt(Current);
                const FString Text = FString::Printf(TEXT("%d/%d"), Number, FMath::RoundToInt(Maximum));
                if (Value.GetText().ToString() != Text)
                {
                    Value.SetText(FText::FromString(Text));
                }
            };
            UpdateMeter(*HealthMeter, *HealthValue, Combat->GetHealth(), Combat->GetMaxHealth(), true);
            UpdateMeter(*StaminaMeter, *StaminaValue, Combat->GetStamina(), Combat->GetMaxStamina(), false);
        }
    }

    if (MapReadout)
    {
        const bool bShow = Pawn && View.Title.IsEmpty();
        MapReadout->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        if (bShow)
        {
            const APlayerController* Controller = GetOwningPlayer();
            const float Yaw = Controller ? Controller->GetControlRotation().Yaw : Pawn->GetActorRotation().Yaw;
            Minimap->SetTracking(FVector2D(Pawn->GetActorLocation()), Yaw);
        }
    }
}

#if UE_BUILD_DEVELOPMENT

void UFFRegionHUD::PracticePanel(bool bShow, bool bInPractice, bool bFighting,
    const FString& SwordName, bool bBuckler, const FString& Note)
{
    if (!PracticeOverlay.IsValid())
    {
        auto* Root = CastChecked<UCanvasPanel>(BossScenePanel->GetParent());
        auto* Overlay = WidgetTree->ConstructWidget<UCanvasPanel>();
        PracticeOverlay = Overlay;
        auto* Screen = Root->AddChildToCanvas(Overlay);
        Screen->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
        Screen->SetOffsets(FMargin(0.f));
        Screen->SetZOrder(100);
        auto* Shade = WidgetTree->ConstructWidget<UBorder>();
        Shade->SetBrushColor(FLinearColor(.005f, .012f, .015f, .67f));
        auto* Fill = Overlay->AddChildToCanvas(Shade);
        Fill->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
        Fill->SetOffsets(FMargin(0.f));

        auto* Card = WidgetTree->ConstructWidget<UCanvasPanel>();
        auto* Center = Overlay->AddChildToCanvas(Card);
        Center->SetAnchors(FAnchors(.5f));
        Center->SetAlignment(FVector2D(.5, .5));
        Center->SetPosition(FVector2D::ZeroVector);
        Center->SetSize(FVector2D(700., 658.));
        const FLinearColor Gold(1.f, .64f, .25f);
        const FLinearColor Mint(.34f, .91f, .8f);
        const FLinearColor White(.95f, .95f, .88f);
        auto Box = [&](double X, double Y, double W, double H, FLinearColor Color)
        {
            auto* Line = WidgetTree->ConstructWidget<UBorder>();
            Line->SetBrushColor(Color);
            auto* Layout = Card->AddChildToCanvas(Line);
            Layout->SetPosition(FVector2D(X, Y));
            Layout->SetSize(FVector2D(W, H));
        };
        auto Label = [&](double X, double Y, float Size, FLinearColor Color, const TCHAR* Value)
        {
            auto* Field = WidgetTree->ConstructWidget<UTextBlock>();
            Field->SetFont(Interaction->GetFont());
            Field->SetFontSize(Size);
            Field->SetColorAndOpacity(Color);
            Field->SetText(FText::FromString(Value));
            auto* Layout = Card->AddChildToCanvas(Field);
            Layout->SetPosition(FVector2D(X, Y));
            Layout->SetAutoSize(true);
            return Field;
        };
        Box(0., 0., 700., 658., FLinearColor(.012f, .029f, .029f, .99f));
        Box(0., 0., 700., 5., Gold);
        Label(42., 29., 17.f, Gold, TEXT("DEVELOPMENT     /     VERDANT WILDS"));
        Label(40., 65., 34.f, White, TEXT("Combat practice"));
        Label(42., 128., 18.f, Mint, TEXT("Your journey stays paused. No saves, rewards or item loss."));
        Box(42., 181., 616., 1., FLinearColor(.13f, .22f, .21f));
        auto Row = [&](int32 Number, const TCHAR* Title)
        {
            const double Y = 205. + (Number - 1) * 47.;
            Box(42., Y, 42., 41., FLinearColor(.043f, .109f, .097f));
            Label(55., Y + 3., 21.f, Mint, *FString::FromInt(Number));
            return Label(107., Y + 3., 21.f, White, Title);
        };
        Row(1, TEXT("Fight the Mine Warden"));
        Row(2, TEXT("Fight the Bellbreaker"));
        Row(3, TEXT("Switch weapon"));
        PracticeSword = Label(405., 208. + 47. * 2., 21.f, Gold, TEXT(""));
        PracticeRefill = Row(4, TEXT("Restore health and stamina"));
        PracticeRetry = Row(5, TEXT("Restart encounter"));
        PracticeReturn = Row(6, TEXT("Return to journey"));
        Row(7, TEXT("Toggle off-hand shield"));
        PracticeShield = Label(405., 208. + 47. * 6., 21.f, Gold, TEXT(""));
        Box(42., 543., 616., 1., FLinearColor(.13f, .22f, .21f));
        PracticeStatus = Label(42., 562., 18.f, Mint, TEXT(""));
        PracticeResume = Label(42., 604., 19.f, Gold, TEXT(""));
    }
    PracticeOverlay->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (bShow)
    {
        PracticeSword->SetText(FText::FromString(SwordName));
        PracticeShield->SetText(FText::FromString(bBuckler ? TEXT("Iron buckler") : TEXT("None")));
        PracticeRefill->SetRenderOpacity(bFighting ? 1.f : .35f);
        PracticeRetry->SetRenderOpacity(bInPractice ? 1.f : .35f);
        PracticeReturn->SetRenderOpacity(bInPractice ? 1.f : .35f);
        PracticeStatus->SetText(FText::FromString(!Note.IsEmpty() ? Note
            : bFighting ? TEXT("Round paused") : TEXT("Choose 1 or 2 to travel straight to a fight.")));
        PracticeResume->SetText(FText::FromString(bFighting ? TEXT("[ M ]   Resume fight") : TEXT("[ M ]   Back to journey")));
    }
}
#endif

void UFFRegionHUD::Scene(const FString& Heading, const FString& Subtitle, bool bCanSkip)
{
    const bool bShow = !Heading.IsEmpty();
    for (UWidget* Child : BossScenePanel->GetParent()->GetAllChildren())
    {
#if UE_BUILD_DEVELOPMENT
        if (Child == PracticeOverlay.Get()) { continue; }
#endif
        Child->SetVisibility((Child == BossScenePanel) == bShow
            ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    }
    BossHeading->SetText(FText::FromString(Heading));
    BossSubtitle->SetText(FText::FromString(Subtitle));
    BossSkip->SetText(FText::FromString(bCanSkip ? TEXT("[ Enter ]   Skip") : TEXT("")));
}

void UFFRegionHUD::Display(const FFFRegionView& View)
{
    auto Write = [](UTextBlock* Field, const FString& Text)
    {
        if (Field && Field->GetText().ToString() != Text)
        {
            Field->SetText(FText::FromString(Text));
        }
    };
    BossVitalPanel->SetVisibility(View.BossName.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    if (!View.BossName.IsEmpty())
    {
        Write(BossVitalText, View.BossName);
        CastChecked<UCanvasPanelSlot>(BossVitalFill->Slot)->SetSize(FVector2D(656. * View.BossFraction, 10.));
    }
    UpdateWidths();
    UpdateCornerReadouts(View);
    Write(Interaction, View.Hint);
    Write(Notice, View.Feedback);
    if (ContextCard)
    {
        for (UTextBlock* Line : {Interaction.Get(), Notice.Get()})
        {
            Line->GetParent()->SetVisibility(Line->GetText().IsEmpty() ? ESlateVisibility::Collapsed
                : ESlateVisibility::HitTestInvisible);
        }
        ContextCard->SetVisibility(View.Hint.IsEmpty() && View.Feedback.IsEmpty()
            ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    }
    ForgePanel->SetVisibility(View.Title.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    if (!View.Title.IsEmpty())
    {
        Write(ForgeTitle, View.Title);
        Write(StoreKey, View.Actions);
        Write(TakeKey, View.Detail);
        Write(Leave, View.Footer);
    }
}
