#include "Region/FFRegionHUD.h"

#include "Components/CanvasPanel.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Homestead/FFHomestead.h"

#if UE_BUILD_DEVELOPMENT
#include "Blueprint/WidgetTree.h"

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
    Write(Direction, View.Bearing);
    Write(Weather, View.Conditions);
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
