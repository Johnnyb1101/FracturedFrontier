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
#include "Components/Overlay.h"
#include "Components/ProgressBar.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/TextBlock.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFHomestead.h"

namespace
{
    constexpr float TrailInset = 28.f;
    constexpr float TrailTop = 15.f;
    constexpr float TrailRowGap = 7.f;
    constexpr float NavigationInset = 21.f;
    const FLinearColor HudShade(.017f, .018f, .018f, .95f);
    const FLinearColor HudBrass(.48f, .37f, .23f);
    const FLinearColor HudInk(.88f, .85f, .79f);

    FString KeepBearingPhrasesTogether(const FString& Bearing)
    {
        if (!Bearing.Contains(TEXT("   ")))
        {
            return Bearing;
        }

        // The session separates phrases with padding. Keep compact labels like
        // "Stamina 100" and "R Sheathe" together without matching their words.
        FString DisplayText = Bearing;
        for (int32 Index = 1; Index < DisplayText.Len() - 1; ++Index)
        {
            if (DisplayText[Index] == TEXT(' ') && !FChar::IsWhitespace(Bearing[Index - 1])
                && !FChar::IsWhitespace(Bearing[Index + 1]))
            {
                DisplayText[Index] = TEXT('\u00a0');
            }
        }
        return DisplayText;
    }
}

void UFFRegionHUD::NativeOnInitialized()
{
    Super::NativeOnInitialized();

    // Reuse the Blueprint's text and root visibility rules.
    auto* Shade = WidgetTree->FindWidget<UBorder>(TEXT("TrailShade"));
    auto* Edge = WidgetTree->FindWidget<UBorder>(TEXT("TrailEdge"));
    TrailTitle = WidgetTree->FindWidget<UTextBlock>(TEXT("RegionName"));
    auto* Root = Shade ? Cast<UCanvasPanel>(Shade->GetParent()) : nullptr;
    auto* ShadeSlot = Shade ? Cast<UCanvasPanelSlot>(Shade->Slot) : nullptr;
    auto* EdgeSlot = Edge ? Cast<UCanvasPanelSlot>(Edge->Slot) : nullptr;
    if (!Root || !ShadeSlot || !EdgeSlot || Shade->HasAnyChildren() || Edge->GetParent() != Root || !TrailTitle ||
        TrailTitle->GetParent() != Root || Objective->GetParent() != Root ||
        Direction->GetParent() != Root || Weather->GetParent() != Root)
    {
        return;
    }

    const FAnchorData Layout = ShadeSlot->GetLayout();
    const int32 ZOrder = ShadeSlot->GetZOrder();
    TrailMaxWidth = static_cast<float>(ShadeSlot->GetSize().X);

    auto* Card = WidgetTree->ConstructWidget<USizeBox>();
    TrailCard = Card;
    Card->SetVisibility(ESlateVisibility::HitTestInvisible);
    auto* CardSlot = Root->AddChildToCanvas(Card);
    CardSlot->SetLayout(Layout);
    CardSlot->SetAutoSize(true);
    CardSlot->SetZOrder(ZOrder);

    auto* Layers = WidgetTree->ConstructWidget<UOverlay>();
    Card->SetContent(Layers);
    auto* Backing = Layers->AddChildToOverlay(Shade);
    Backing->SetHorizontalAlignment(HAlign_Fill);
    Backing->SetVerticalAlignment(VAlign_Fill);

    auto* Accent = WidgetTree->ConstructWidget<USizeBox>();
    Accent->SetWidthOverride(static_cast<float>(EdgeSlot->GetSize().X));
    Accent->SetContent(Edge);
    auto* AccentSlot = Layers->AddChildToOverlay(Accent);
    AccentSlot->SetHorizontalAlignment(HAlign_Left);
    AccentSlot->SetVerticalAlignment(VAlign_Fill);

    auto* Rows = WidgetTree->ConstructWidget<UVerticalBox>();
    Shade->SetContent(Rows);
    Shade->SetHorizontalAlignment(HAlign_Fill);
    Shade->SetVerticalAlignment(VAlign_Fill);
    Shade->SetPadding(FMargin(TrailInset, TrailTop));

    Shade->SetBrushColor(HudShade);
    Edge->SetBrushColor(HudBrass);
    BuildVitals(*Rows);
    const bool bHasMap = BuildNavigation(*Root);
    if (!bHasMap)
    {
        Rows->AddChildToVerticalBox(TrailTitle);
    }
    else
    {
        TrailTitle->RemoveFromParent();
    }
    for (const TCHAR* Name : {TEXT("SmallSeal"), TEXT("SmallSealInset")})
    {
        if (UWidget* Seal = WidgetTree->FindWidget(FName(Name)))
        {
            Seal->RemoveFromParent();
        }
    }
    Objective->SetFontSize(23.f);
    Objective->SetColorAndOpacity(HudInk);
    Direction->SetColorAndOpacity(HudInk);
    Weather->SetColorAndOpacity(FLinearColor(.74f, .59f, .40f));

    for (UTextBlock* Row : {Objective.Get(), Direction.Get(), Weather.Get()})
    {
        auto* RowSlot = Rows->AddChildToVerticalBox(Row);
        RowSlot->SetPadding(FMargin(0.f, TrailRowGap, 0.f, 0.f));
        RowSlot->SetHorizontalAlignment(HAlign_Fill);
    }
    for (UTextBlock* Row : {TrailTitle.Get(), Objective.Get(), Direction.Get(), Weather.Get()})
    {
        Row->SetAutoWrapText(false);
        Row->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
    }

    UpdateCornerWidths();
}

void UFFRegionHUD::BuildVitals(UVerticalBox& Rows)
{
    auto* Meters = WidgetTree->ConstructWidget<UVerticalBox>();
    VitalRows = Meters;
    VitalRows->SetVisibility(ESlateVisibility::Collapsed);
    Rows.AddChildToVerticalBox(Meters)->SetPadding(FMargin(0.f, 0.f, 0.f, 7.f));

    auto AddMeter = [&](const FText& Name, const FLinearColor& Fill, UProgressBar*& Bar, UTextBlock*& Value)
    {
        auto* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
        Meters->AddChildToVerticalBox(Line)->SetPadding(FMargin(0.f, 2.f, 0.f, 4.f));

        auto MakeText = [&]()
        {
            auto* Label = WidgetTree->ConstructWidget<UTextBlock>();
            Label->SetFont(Objective->GetFont());
            Label->SetFontSize(18.f);
            Label->SetColorAndOpacity(HudInk);
            return Label;
        };

        auto* Label = MakeText();
        Label->SetText(Name);
        auto* LabelWidth = WidgetTree->ConstructWidget<USizeBox>();
        LabelWidth->SetMinDesiredWidth(92.f);
        LabelWidth->SetContent(Label);
        Line->AddChildToHorizontalBox(LabelWidth)->SetVerticalAlignment(VAlign_Center);

        FProgressBarStyle Style;
        Style.SetBackgroundImage(FSlateColorBrush(FLinearColor(.16f, .155f, .14f)));
        Style.SetFillImage(FSlateColorBrush(Fill));
        Bar = WidgetTree->ConstructWidget<UProgressBar>();
        Bar->SetWidgetStyle(Style);
        Bar->SetBorderPadding(FVector2D::ZeroVector);
        Bar->SetFillColorAndOpacity(FLinearColor::White);
        auto* Thin = WidgetTree->ConstructWidget<USizeBox>();
        Thin->SetHeightOverride(6.f);
        Thin->SetContent(Bar);
        auto* MeterSlot = Line->AddChildToHorizontalBox(Thin);
        MeterSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        MeterSlot->SetPadding(FMargin(8.f, 0.f, 12.f, 0.f));
        MeterSlot->SetVerticalAlignment(VAlign_Center);

        Value = MakeText();
        Value->SetJustification(ETextJustify::Right);
        auto* ValueWidth = WidgetTree->ConstructWidget<USizeBox>();
        ValueWidth->SetMinDesiredWidth(89.f);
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

bool UFFRegionHUD::BuildNavigation(UCanvasPanel& Root)
{
    auto* Backing = WidgetTree->FindWidget<UBorder>(TEXT("ProgressShade"));
    auto* Edge = WidgetTree->FindWidget<UBorder>(TEXT("ProgressEdge"));
    auto* BackingSlot = Backing ? Cast<UCanvasPanelSlot>(Backing->Slot) : nullptr;
    if (!BackingSlot || Backing->GetParent() != &Root || Backing->HasAnyChildren() ||
        !Edge || Edge->GetParent() != &Root || !Experience || !Effects || !Supplies)
    {
        return false;
    }

    auto* Column = WidgetTree->ConstructWidget<USizeBox>();
    NavigationColumn = Column;
    Column->SetVisibility(ESlateVisibility::HitTestInvisible);
    auto* Anchor = Root.AddChildToCanvas(Column);
    Anchor->SetLayout(BackingSlot->GetLayout());
    Anchor->SetZOrder(BackingSlot->GetZOrder());
    Anchor->SetAutoSize(true);
    NavigationMaxWidth = static_cast<float>(BackingSlot->GetSize().X);

    auto* Rows = WidgetTree->ConstructWidget<UVerticalBox>();
    Column->SetContent(Rows);
    auto* MapAndTime = WidgetTree->ConstructWidget<UVerticalBox>();
    MapReadout = MapAndTime;
    auto* MapRow = Rows->AddChildToVerticalBox(MapAndTime);
    MapRow->SetHorizontalAlignment(HAlign_Right);
    MapRow->SetPadding(FMargin(0.f, 0.f, 0.f, 11.f));

    auto* Square = WidgetTree->ConstructWidget<USizeBox>();
    MapSize = Square;
    MapAndTime->AddChildToVerticalBox(Square);
    auto* Face = WidgetTree->ConstructWidget<UOverlay>();
    Square->SetContent(Face);

    auto* Host = WidgetTree->ConstructWidget<UNativeWidgetHost>();
    Minimap = SNew(SFFRegionMinimap);
    Host->SetContent(Minimap.ToSharedRef());
    auto* HostSlot = Face->AddChildToOverlay(Host);
    HostSlot->SetHorizontalAlignment(HAlign_Fill);
    HostSlot->SetVerticalAlignment(VAlign_Fill);

    auto* Name = WidgetTree->ConstructWidget<UTextBlock>();
    Name->SetFont(TrailTitle->GetFont());
    Name->SetFontSize(17.f);
    Name->SetText(NSLOCTEXT("FFRegionHUD", "VerdantWilds", "Verdant Wilds"));
    Name->SetColorAndOpacity(HudInk);
    Name->SetShadowColorAndOpacity(FLinearColor::Black);
    Name->SetShadowOffset(FVector2D(0.f, 1.f));
    auto* Label = Face->AddChildToOverlay(Name);
    Label->SetPadding(FMargin(0.f, 0.f, 0.f, 20.f));
    Label->SetHorizontalAlignment(HAlign_Center);
    Label->SetVerticalAlignment(VAlign_Bottom);

    auto* ClockShade = WidgetTree->ConstructWidget<UBorder>();
    ClockShade->SetBrushColor(HudShade);
    ClockShade->SetPadding(FMargin(14.f, 3.f));
    auto* ClockRow = MapAndTime->AddChildToVerticalBox(ClockShade);
    ClockRow->SetHorizontalAlignment(HAlign_Center);
    ClockRow->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));

    auto* Clock = WidgetTree->ConstructWidget<UTextBlock>();
    ClockText = Clock;
    Clock->SetFont(Objective->GetFont());
    Clock->SetFontSize(19.f);
    Clock->SetColorAndOpacity(HudInk);
    ClockShade->SetContent(Clock);

    // The existing status text still belongs to the right column. Flow it
    // below the map so longer effect and practice text has room to wrap.
    if (UWidget* Rule = WidgetTree->FindWidget(TEXT("ProgressRule")))
    {
        Rule->RemoveFromParent();
    }
    Edge->RemoveFromParent();
    Rows->AddChildToVerticalBox(Backing);
    Backing->SetBrushColor(HudShade);
    Backing->SetPadding(FMargin(NavigationInset, 12.f));
    Backing->SetHorizontalAlignment(HAlign_Fill);
    auto* Status = WidgetTree->ConstructWidget<UVerticalBox>();
    Backing->SetContent(Status);
    for (UTextBlock* Line : {Experience.Get(), Effects.Get(), Supplies.Get()})
    {
        Status->AddChildToVerticalBox(Line)->SetPadding(FMargin(0.f, 1.f, 0.f, 2.f));
        Line->SetAutoWrapText(false);
        Line->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
        Line->SetFontSize(16.f);
        Line->SetColorAndOpacity(HudInk);
    }
    return true;
}

void UFFRegionHUD::UpdateCornerWidths()
{
    if (!TrailCard)
    {
        return;
    }

    const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), UE_SMALL_NUMBER);
    const double ViewportWidth = UWidgetLayoutLibrary::GetViewportSize(this).X / Scale;
    auto FitWidth = [&](const USizeBox& Card, float Desired)
    {
        const double Offset = FMath::Abs(CastChecked<UCanvasPanelSlot>(Card.Slot)->GetPosition().X);
        return ViewportWidth > 0.0
            ? static_cast<float>(FMath::Clamp(ViewportWidth * .43 - Offset, 1.0, static_cast<double>(Desired)))
            : Desired;
    };

    const float LeftWidth = FitWidth(*TrailCard, TrailMaxWidth);
    if (!FMath::IsNearlyEqual(LeftWidth, TrailCard->GetWidthOverride()))
    {
        TrailCard->SetWidthOverride(LeftWidth);
        const float TextWidth = FMath::Max(1.f, LeftWidth - 2.f * TrailInset);
        if (!NavigationColumn)
        {
            TrailTitle->SetWrapTextAt(TextWidth);
        }
        for (UTextBlock* Row : {Objective.Get(), Direction.Get(), Weather.Get()})
        {
            Row->SetWrapTextAt(TextWidth);
        }
    }

    if (NavigationColumn)
    {
        const float RightWidth = FitWidth(*NavigationColumn, NavigationMaxWidth);
        if (!FMath::IsNearlyEqual(RightWidth, NavigationColumn->GetWidthOverride()))
        {
            NavigationColumn->SetWidthOverride(RightWidth);
            const float Diameter = FMath::Min(212.f, RightWidth);
            MapSize->SetWidthOverride(Diameter);
            MapSize->SetHeightOverride(Diameter);
            for (UTextBlock* Row : {Experience.Get(), Effects.Get(), Supplies.Get()})
            {
                Row->SetWrapTextAt(FMath::Max(1.f, RightWidth - 2.f * NavigationInset));
            }
        }
    }
}

void UFFRegionHUD::UpdateCornerReadouts(const FFFRegionView& View, const FFFHomestead& Home)
{
    const APawn* Pawn = GetOwningPlayerPawn();
    const UFFCombatComponent* Combat = Pawn ? Pawn->FindComponentByClass<UFFCombatComponent>() : nullptr;
    if (VitalRows)
    {
        const bool bReady = Combat && Combat->GetMaxHealth() > 0.f && Combat->GetMaxStamina() > 0.f;
        VitalRows->SetVisibility(bReady ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        if (bReady)
        {
            auto UpdateMeter = [](UProgressBar& Bar, UTextBlock& Value, float Current, float Maximum, bool bRoundUp)
            {
                Current = FMath::Clamp(Current, 0.f, Maximum);
                Bar.SetPercent(Current / Maximum);
                const int32 Number = bRoundUp ? FMath::CeilToInt(Current) : FMath::FloorToInt(Current);
                const FString Text = FString::Printf(TEXT("%d / %d"), Number, FMath::RoundToInt(Maximum));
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
            // Match the existing homestead clock. Each cycle starts at 06:00.
            const int32 Minute = (360 + static_cast<int32>(Home.ClockSeconds * 6.)) % 1440;
            const FString Time = FString::Printf(TEXT("%02d:%02d"), Minute / 60, Minute % 60);
            if (ClockText->GetText().ToString() != Time)
            {
                ClockText->SetText(FText::FromString(Time));
            }
        }
    }
}

#if UE_BUILD_DEVELOPMENT

void UFFRegionHUD::PracticePanel(bool bShow, bool bInPractice, bool bFighting,
    const FString& SwordName, bool bBuckler, const FString& Note)
{
    // Replace the journey shortcuts while their actions are unavailable.
    for (const TCHAR* Name : {TEXT("GuideBacking"), TEXT("HomeHint"), TEXT("SaveHint"), TEXT("CopyHint")})
    {
        if (UWidget* Guide = WidgetTree->FindWidget(FName(Name)))
        {
            Guide->SetVisibility(bInPractice ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
        }
    }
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
            Field->SetFont(Objective->GetFont());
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

void UFFRegionHUD::Display(const FFFRegionView& View, const FFFInventory& Items, const FFFHomestead& Home)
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
    Write(Experience, View.Experience);
    Write(Effects, View.Effects);
    Write(Supplies, View.Supplies);
    Write(Objective, View.Goal);
    Write(Direction, TrailCard ? KeepBearingPhrasesTogether(View.Bearing) : View.Bearing);
    Write(Weather, View.Conditions);
    if (TrailCard)
    {
        UpdateCornerWidths();
        for (UTextBlock* Row : {Objective.Get(), Direction.Get(), Weather.Get()})
        {
            Row->SetVisibility(Row->GetText().IsEmpty() ? ESlateVisibility::Collapsed
                : ESlateVisibility::HitTestInvisible);
        }
    }
    UpdateCornerReadouts(View, Home);
    if (NavigationColumn)
    {
        for (UTextBlock* Row : {Experience.Get(), Effects.Get(), Supplies.Get()})
        {
            Row->SetVisibility(Row->GetText().IsEmpty() ? ESlateVisibility::Collapsed
                : ESlateVisibility::HitTestInvisible);
        }
    }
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
    const FString Sword = Items.GetQuality()
        ? FString::Printf(TEXT("%s %d/%d%s"), Items.GetQuality() > 1 ? TEXT("Tempered") : TEXT("Iron"), Items.GetDurability(), Items.GetMaxDurability(),
            Items.IsEquipped() ? TEXT(" equipped") : TEXT(" packed"))
        : TEXT("Training sword");
    Write(Equipment, FString::Printf(TEXT("Load %d/%d   ·   %s   ·   Ember %d"), Items.GetWeight(), FFFInventory::MaxWeight,
        *Sword, Items.GetCount(EFFItem::Ember)));
    ForgePanel->SetVisibility(View.Title.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    if (!View.Title.IsEmpty())
    {
        Write(ForgeTitle, View.Title);
        Write(StoreKey, View.Actions);
        Write(TakeKey, View.Detail);
        Write(Leave, View.Footer);
    }
}
