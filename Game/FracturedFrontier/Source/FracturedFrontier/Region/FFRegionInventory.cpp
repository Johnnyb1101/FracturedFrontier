#include "Region/FFRegionInventory.h"

#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/DrawElementTypes.h"
#include "Styling/CoreStyle.h"
#include "Region/FFRegionHUD.h"
#include "Region/FFRegionSession.h"
#include "Widgets/SViewport.h"

namespace
{
    constexpr EFFItem CellOrder[] = {EFFItem::Sword, EFFItem::Tonic, EFFItem::Herb,
        EFFItem::Timber, EFFItem::Ore, EFFItem::Ember};
    static_assert(UE_ARRAY_COUNT(CellOrder) == static_cast<int32>(EFFItem::Count));
    const FSlateRect CloseBox(236, 24, 321, 56);
    const FSlateRect PackTab(29, 58, 68, 87);
    const FSlateRect ControlsTab(68, 58, 132, 87);
    const FSlateRect ActionBox(253, 375, 305, 403);
}

void SFFRegionInventory::Construct(const FArguments& Args)
{
    Session = Args._Session;
    SetCursor(EMouseCursor::Default);
    if (!FApp::CanEverRender()) { return; }

    // Load once on region entry. A Slate brush alone does not keep a transient texture alive.
    const FString Folder = FPaths::ProjectContentDir() / TEXT("FracturedFrontier/UI/Inventory");
    for (const TCHAR* Name : {TEXT("Inventory"), TEXT("Equipment"), TEXT("Bag"), TEXT("Weight"),
        TEXT("Figure"), TEXT("FigureDrawn"), TEXT("Helm"), TEXT("Chest"), TEXT("Legs"), TEXT("Feet"),
        TEXT("Sword"), TEXT("Tonic"), TEXT("Herb"), TEXT("Timber"), TEXT("Ore"), TEXT("Ember")})
    {
        UTexture2D* Texture = FImageUtils::ImportFileAsTexture2D(Folder / (FString(Name) + TEXT(".png")));
        if (!ensureMsgf(Texture, TEXT("Missing pack artwork: %s"), Name)) { continue; }
        Textures.Emplace(Texture);
        FSlateBrush& Brush = Art.Add(FName(Name));
        Brush.DrawAs = ESlateBrushDrawType::Image;
        Brush.SetResourceObject(Texture);
    }
}

FGeometry SFFRegionInventory::DesignGeometry(const FGeometry& Geometry)
{
    // Both drawing and hit testing use the same v11 reference frame, including under DPI scaling.
    const FVector2f Size = Geometry.GetLocalSize();
    const FVector2f Design(866.f, 476.f);
    const float Scale = FMath::Max(.001f, FMath::Min(Size.X / Design.X, Size.Y / Design.Y));
    return Geometry.MakeChild(Design, FSlateLayoutTransform(Scale, (Size - Design * Scale) * .5f));
}

FSlateRect SFFRegionInventory::CellRect(int32 Index)
{
    const float X = 29 + (Index % 6) * 47;
    const float Y = 118 + (Index / 6) * 47;
    return FSlateRect(X, Y, X + 42, Y + 42);
}

FSlateRect SFFRegionInventory::HandRect(int32 Index)
{
    const float X = 524 + Index * 76;
    return FSlateRect(X, 387, X + 71, 448);
}

void SFFRegionInventory::Open(APlayerController& Controller, UFFRegionHUD& HUD, const FFFEquipmentView& InView)
{
    Player = &Controller;
    RegionHUD = &HUD;
    bPreviousCursor = Controller.bShowMouseCursor;
    bControls = false;
    Notice.Reset();
    Selected = EFFItem::Count;
    UpdateView(InView);
    HUD.SetVisibility(ESlateVisibility::Collapsed);
    Viewport = Controller.GetWorld()->GetGameViewport();
    Viewport->AddViewportWidgetContent(AsShared(), 100);
    Controller.SetShowMouseCursor(true);
    Controller.SetInputMode(FInputModeGameAndUI().SetWidgetToFocus(Viewport->GetGameViewportWidget())
        .SetHideCursorDuringCapture(false).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    FSlateApplication::Get().OnApplicationActivationStateChanged().AddSP(this, &SFFRegionInventory::ActivationChanged);
}

void SFFRegionInventory::Close()
{
    CancelGesture();
    if (FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().OnApplicationActivationStateChanged().RemoveAll(this);
        if (HasMouseCapture()) { FSlateApplication::Get().ReleaseAllPointerCapture(0); }
    }
    if (RegionHUD.IsValid()) { RegionHUD->SetVisibility(ESlateVisibility::SelfHitTestInvisible); }
    // The controller can be destroyed before this session during map travel.
    if (Viewport.IsValid()) { Viewport->RemoveViewportWidgetContent(AsShared()); }
    Viewport.Reset();
    if (Player.IsValid() && Player->GetWorld())
    {
        Player->SetShowMouseCursor(bPreviousCursor);
        Player->SetInputMode(FInputModeGameOnly());
    }
    Pointer = FVector2f(-1.f);
    Player.Reset();
    RegionHUD.Reset();
}

void SFFRegionInventory::UpdateView(const FFFEquipmentView& InView)
{
    if (View.Stamp != InView.Stamp) { CancelGesture(); }
    View = InView;
    Cells.Reset();
    for (EFFItem Item : CellOrder)
    {
        if (View.Inventory.GetCount(Item) > 0) { Cells.Add(Item); }
    }
    // An active sword lives in its hand, outside the physical pack.
    if (!Cells.Contains(Selected) && !SelectedGear())
    {
        Selected = !View.Owned.IsEmpty() ? View.Owned[0].Item : Cells.IsEmpty() ? EFFItem::Count : Cells[0];
    }
    Invalidate(EInvalidateWidgetReason::Paint);
}

const FFFOwnedEquipment* SFFRegionInventory::SelectedGear() const
{
    return View.Owned.FindByPredicate([this](const FFFOwnedEquipment& Gear) { return Gear.Item == Selected; });
}

EFFQuickSlot SFFRegionInventory::Binding() const
{
    if (const auto* Gear = SelectedGear())
    {
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(View.Bindings); ++Index)
        {
            if (View.Bindings[Index] == Gear->ItemId) { return static_cast<EFFQuickSlot>(Index + 1); }
        }
    }
    return EFFQuickSlot::None;
}

void SFFRegionInventory::HandleSlot(EFFQuickSlot Slot)
{
    if (!Session.IsValid() || !Session->IsEquipmentMenuOpen() || bControls) { return; }
    CancelGesture();
    const auto* Gear = SelectedGear();
    if (!Gear)
    {
        Notice = View.Owned.IsEmpty() ? TEXT("Forge a sword first.") : TEXT("Select the sword first.");
    }
    else
    {
        const bool bClear = Slot == EFFQuickSlot::None;
        const FText Error = bClear ? Session->TryClearQuickSlot(Binding(), View.Stamp)
            : Session->TryAssignQuickSlot(Slot, Gear->ItemId, View.Stamp);
        Notice = !Error.IsEmpty() ? Error.ToString() : bClear ? TEXT("Assignment cleared.")
            : FString::Printf(TEXT("Assigned to %d."), static_cast<int32>(Slot));
        UpdateView(Session->GetEquipmentView());
    }
    Invalidate(EInvalidateWidgetReason::Paint);
}

void SFFRegionInventory::CancelGesture()
{
    Press.Reset();
    bDragging = false;
    Invalidate(EInvalidateWidgetReason::Paint);
}

void SFFRegionInventory::ActivationChanged(bool bActive)
{
    if (!bActive) { CancelGesture(); }
}

void SFFRegionInventory::OnMouseCaptureLost(const FCaptureLostEvent& Event)
{
    CancelGesture();
    SLeafWidget::OnMouseCaptureLost(Event);
}

void SFFRegionInventory::OnMouseLeave(const FPointerEvent& Event)
{
    SLeafWidget::OnMouseLeave(Event);
    if (!Press) { Pointer = FVector2f(-1.f); Invalidate(EInvalidateWidgetReason::Paint); }
}

FReply SFFRegionInventory::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !Player.IsValid()) { return FReply::Handled(); }
    Pointer = DesignGeometry(Geometry).AbsoluteToLocal(Event.GetScreenSpacePosition());
    Press = Pointer;
    PressStamp = View.Stamp;
    bDragging = false;
    if (!bControls)
    {
        for (int32 Index = 0; Index < Cells.Num(); ++Index)
        {
            if (CellRect(Index).ContainsPoint(Pointer))
            {
                Selected = Cells[Index];
                Notice.Reset();
                break;
            }
        }
    }
    Invalidate(EInvalidateWidgetReason::Paint);
    return FReply::Handled().CaptureMouse(AsShared());
}

FReply SFFRegionInventory::OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
    return OnMouseButtonDown(Geometry, Event);
}

FReply SFFRegionInventory::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
    Pointer = DesignGeometry(Geometry).AbsoluteToLocal(Event.GetScreenSpacePosition());
    if (Press && !bControls && !bDragging && SelectedGear() && (Pointer - *Press).SizeSquared() > 16.f)
    {
        const int32 Index = Cells.IndexOfByKey(Selected);
        bDragging = Index != INDEX_NONE && CellRect(Index).ContainsPoint(*Press);
    }
    Invalidate(EInvalidateWidgetReason::Paint);
    return FReply::Handled();
}

void SFFRegionInventory::Click(FVector2f Start)
{
    const auto Hit = [this, Start](FSlateRect Box) { return Box.ContainsPoint(Start) && Box.ContainsPoint(Pointer); };
    if (Hit(CloseBox))
    {
        Session->SetEquipmentMenuOpen(false);
        return;
    }
    if (Hit(ControlsTab) || Hit(PackTab))
    {
        bControls = Hit(ControlsTab);
        Notice.Reset();
        return;
    }
    if (bControls) { return; }
    if (Hit(ActionBox) && SelectedGear())
    {
        if (Binding() != EFFQuickSlot::None) { HandleSlot(EFFQuickSlot::None); }
        else { Notice = TEXT("Choose 1 or 3."); }
        return;
    }
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(View.Bindings); ++Index)
    {
        if (bDragging ? HandRect(Index).ContainsPoint(Pointer) : Hit(HandRect(Index)))
        {
            if (!bDragging && !View.Bindings[Index].IsNone())
            {
                Selected = EFFItem::Sword;
                Notice.Reset();
            }
            else { HandleSlot(static_cast<EFFQuickSlot>(Index + 1)); }
            return;
        }
    }
    if (bDragging) { Notice = TEXT("Drop on 1 or 3."); }
}

FReply SFFRegionInventory::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (Event.GetEffectingButton() != EKeys::LeftMouseButton) { return FReply::Handled(); }
    Pointer = DesignGeometry(Geometry).AbsoluteToLocal(Event.GetScreenSpacePosition());
    if (Press && Session.IsValid() && Session->IsEquipmentMenuOpen() && PressStamp == View.Stamp)
    {
        Click(*Press);
    }
    CancelGesture();
    return FReply::Handled().ReleaseMouseCapture();
}

namespace
{
    const FLinearColor Ink(FColor(240, 232, 215));
    const FLinearColor Brass(FColor(174, 144, 93));
    const FLinearColor Bright(FColor(235, 199, 136));
    const FLinearColor Trim(FColor(81, 71, 54));
    const FLinearColor Empty(FColor(25, 26, 23));
    const FLinearColor Filled(FColor(41, 37, 31));
    const FLinearColor Highlight(FColor(65, 54, 40));

    FName ItemIcon(EFFItem Item)
    {
        static const FName Icons[] = {TEXT("Ore"), TEXT("Timber"), TEXT("Herb"),
            TEXT("Ember"), TEXT("Sword"), TEXT("Tonic")};
        static_assert(UE_ARRAY_COUNT(Icons) == static_cast<int32>(EFFItem::Count));
        return Icons[static_cast<int32>(Item)];
    }

    // Positions are local to the design frame. Keep the same layer for adjacent
    // primitives so Slate can combine neighboring boxes and text runs.
    struct FPackPainter
    {
        const FGeometry& Frame;
        FSlateWindowElementList& Elements;
        const TMap<FName, FSlateBrush>& Art;
        int32 Layer;
        const FSlateBrush* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
        TSharedRef<FSlateFontMeasure> Fonts = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();

        FPaintGeometry At(FSlateRect Bounds) const
        {
            return Frame.ToPaintGeometry(Bounds.GetSize2f(), FSlateLayoutTransform(Bounds.GetTopLeft2f()));
        }

        void Box(FSlateRect Bounds, FLinearColor Color) const
        {
            FSlateDrawElement::MakeBox(Elements, Layer, At(Bounds), White, ESlateDrawEffect::None, Color);
        }

        void Tile(FSlateRect Bounds, FLinearColor Border, FLinearColor Color) const
        {
            Box(Bounds, Border);
            Box(Bounds.InsetBy(FMargin(.8f)), Color);
        }

        void Icon(FName Name, FSlateRect Bounds, float Opacity = 1.f) const
        {
            if (const auto* Brush = Art.Find(Name))
            {
                FSlateDrawElement::MakeBox(Elements, Layer, At(Bounds), Brush,
                    ESlateDrawEffect::None, FLinearColor(1.f, 1.f, 1.f, Opacity));
            }
        }

        void Label(const FString& Text, FSlateRect Bounds, float Size = 8.f, FLinearColor Color = Ink,
            EHorizontalAlignment Align = HAlign_Left, bool bBold = false) const
        {
            if (Text.IsEmpty()) { return; }
            FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
            FVector2f Extent = Fonts->Measure(Text, Font);
            const float Width = Bounds.Right - Bounds.Left;
            if (Extent.X > Width)
            {
                Font.Size *= Width / Extent.X;
                Extent = Fonts->Measure(Text, Font);
            }
            const float X = Align == HAlign_Right ? Bounds.Right - Extent.X
                : Align == HAlign_Center ? Bounds.GetCenter2f().X - Extent.X * .5f : Bounds.Left;
            const FVector2f Pos(X, Bounds.GetCenter2f().Y - Extent.Y * .5f);
            FSlateDrawElement::MakeText(Elements, Layer, Frame.ToPaintGeometry(Extent, FSlateLayoutTransform(Pos)),
                Text, Font, ESlateDrawEffect::None, Color);
        }

        void Line(TArray<FVector2f> Points, FLinearColor Color, float Thickness = 1.f) const
        {
            FSlateDrawElement::MakeLines(Elements, Layer, Frame.ToPaintGeometry(), MoveTemp(Points),
                ESlateDrawEffect::None, Color, true, Thickness);
        }

        void Panel(FSlateRect Bounds) const
        {
            for (int32 Spread = 1; Spread <= 13; ++Spread)
            {
                Box(Bounds.InsetBy(FMargin(-Spread, 3 - Spread, -Spread, -Spread - 3)), FLinearColor(0, 0, 0, .006f * (14 - Spread)));
            }
            Box(Bounds, FLinearColor(FColor(113, 96, 73)));
            Box(FSlateRect(Bounds.Left, Bounds.Top, Bounds.Right, Bounds.Top + 1), Brass);
            const FSlateRect Inside = Bounds.InsetBy(FMargin(1));
            FSlateDrawElement::MakeGradient(Elements, Layer, At(Inside), {
                FSlateGradientStop(FVector2f::ZeroVector, FLinearColor(FColor(43, 38, 32))),
                FSlateGradientStop(Inside.GetSize2f(), FLinearColor(FColor(19, 21, 20)))}, Orient_Horizontal);
            for (float Y = Inside.Top; Y < Inside.Bottom - 6; Y += 5.f)
            {
                Line({{Inside.Left, Y}, {Inside.Right, Y + 6}}, FLinearColor(1.f, .74f, .4f, .012f));
            }
        }
    };
}

int32 SFFRegionInventory::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull,
    FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
    const FGeometry Frame = DesignGeometry(Geometry);
    FPackPainter Draw{Frame, Elements, Art, Layer};
    Draw.Panel(FSlateRect(19, 19, 330, 452));
    Draw.Panel(FSlateRect(514, 19, 833, 458));
    ++Draw.Layer;
    Draw.Icon(TEXT("Bag"), FSlateRect(29, 31, 46, 48));
    Draw.Icon(TEXT("Inventory"), FSlateRect(54, 25, 174, 53));
    Draw.Tile(FSlateRect(245, 31, 271, 48), Brass, Empty);
    Draw.Label(TEXT("Tab"), FSlateRect(245, 31, 271, 48), 7, Ink, HAlign_Center, true);
    Draw.Label(TEXT("Close"), FSlateRect(276, 28, 318, 51), 8, CloseBox.ContainsPoint(Pointer) ? Bright : Ink);
    Draw.Box(FSlateRect(29, 58, 305, 59), Trim);
    Draw.Box(FSlateRect(29, 86, 305, 87), Trim);
    Draw.Box(FSlateRect(29, 422, 305, 423), Trim);
    Draw.Label(TEXT("Pack"), PackTab, 9, !bControls || PackTab.ContainsPoint(Pointer) ? Bright : Ink, HAlign_Center);
    Draw.Label(TEXT("Controls"), ControlsTab, 9, bControls || ControlsTab.ContainsPoint(Pointer) ? Bright : Ink, HAlign_Center);
    Draw.Box(bControls ? FSlateRect(68, 84, 132, 87) : FSlateRect(29, 84, 68, 87), Brass);

    const auto& Items = View.Inventory;
    const bool bTempered = Items.GetQuality() == 2;
    const auto HandName = bTempered ? TEXT("Tempered sword") : TEXT("Iron sword");
    if (bControls)
    {
        Draw.Label(TEXT("Inventory"), FSlateRect(30, 98, 305, 119), 11, Bright, HAlign_Left, true);
        float Y = 123;
        auto KeyRow = [&Draw, &Y](const TCHAR* Action, const TCHAR* Key)
        {
            Draw.Label(Action, FSlateRect(30, Y, 222, Y + 22), 8.7f);
            Draw.Label(Key, FSlateRect(223, Y, 304, Y + 22), 8.5f, Bright, HAlign_Right, true);
            Draw.Box(FSlateRect(30, Y + 23, 305, Y + 23.6f), Trim);
            Y += 26;
        };
        KeyRow(TEXT("Open or close pack"), TEXT("Tab"));
        KeyRow(TEXT("Select an item"), TEXT("Click"));
        KeyRow(TEXT("Assign main hand"), TEXT("Drag / 1 / 3"));
        KeyRow(TEXT("Clear selected assignment"), TEXT("Backspace"));
        Draw.Label(TEXT("Journey"), FSlateRect(30, 237, 305, 258), 11, Bright, HAlign_Left, true);
        Y = 264;
        KeyRow(TEXT("Activate assigned hand"), TEXT("1 - 4"));
        KeyRow(TEXT("Draw or stow"), TEXT("R"));
        KeyRow(TEXT("Use tonic"), TEXT("T"));
        KeyRow(TEXT("Save / load"), TEXT("K / L"));
        KeyRow(TEXT("Recovery save / load"), TEXT("J / O"));
    }
    else
    {
        Draw.Label(FString::Printf(TEXT("%d / %d slots"), Items.GetSlots(), Items.GetPackCapacity()),
            FSlateRect(160, 92, 305, 114), 8.5f, Ink, HAlign_Right);
        for (int32 Index = 0; Index < Items.GetPackCapacity(); ++Index)
        {
            const FSlateRect Cell = CellRect(Index);
            if (!Cells.IsValidIndex(Index))
            {
                Draw.Tile(Cell, Trim, Empty);
                continue;
            }
            const EFFItem Item = Cells[Index];
            const bool bHot = Item == Selected || Cell.ContainsPoint(Pointer);
            Draw.Tile(Cell, bHot ? Brass : Trim, bHot ? Highlight : Filled);
            Draw.Icon(ItemIcon(Item), Cell.InsetBy(FMargin(3)));
            const int32 Quantity = Items.GetCount(Item);
            if (Item != EFFItem::Sword)
            {
                const FSlateRect Badge(Cell.Right - 13, Cell.Bottom - 14, Cell.Right - 1, Cell.Bottom - 1);
                Draw.Box(Badge, FLinearColor(0, 0, 0, .65f));
                Draw.Label(FString::FromInt(Quantity), Badge, 8.2f, Ink, HAlign_Center, true);
            }
        }

        Draw.Box(FSlateRect(29, 355, 305, 356), Trim);
        if (Selected != EFFItem::Count)
        {
            Draw.Icon(ItemIcon(Selected), FSlateRect(29, 371, 65, 407));
            const auto& Def = Items.GetItem(Selected);
            const int32 Count = FMath::Max(1, Items.GetCount(Selected));
            const bool bWeapon = SelectedGear() != nullptr;
            Draw.Label(bWeapon ? HandName : Def.Name, FSlateRect(69, 360, 249, 380), 10.7f, Ink, HAlign_Left, true);
            const TCHAR* Category = bWeapon ? TEXT("Main hand") : Selected == EFFItem::Tonic ? TEXT("Consumable") : TEXT("Material");
            Draw.Label(FString::Printf(TEXT("%s  ·  %d kg"), Category, Def.Weight * Count), FSlateRect(69, 382, 250, 398), 8.2f);
            if (bWeapon)
            {
                const int32 Bound = static_cast<int32>(Binding());
                Draw.Label(Bound ? FString::Printf(TEXT("Assigned to %d"), Bound) : TEXT("Unassigned"),
                    FSlateRect(69, 400, 248, 416), 8.f, Bright);
                Draw.Tile(ActionBox, Bright, ActionBox.ContainsPoint(Pointer) ? Bright : Brass);
                Draw.Label(Bound ? TEXT("Clear") : TEXT("Assign"), ActionBox, 8.4f, Empty, HAlign_Center, true);
            }
            else
            {
                Draw.Label(FString::Printf(TEXT("%d in pack  ·  %d kg each"), Count, Def.Weight), FSlateRect(69, 400, 303, 416), 8.f, Bright);
            }
        }
        else
        {
            Draw.Label(TEXT("Empty pack"), FSlateRect(30, 367, 305, 387), 10.7f, Ink, HAlign_Left, true);
            Draw.Label(TEXT("Gather supplies to fill your pack."), FSlateRect(30, 389, 305, 409), 8.4f, Bright);
        }
    }
    Draw.Icon(TEXT("Weight"), FSlateRect(29, 430, 41, 442));
    Draw.Label(FString::Printf(TEXT("%d / %d kg"), Items.GetWeight(), Items.MaxWeight), FSlateRect(44, 426, 117, 446), 8);
    const FString Feedback = bControls ? TEXT("Tab closes inventory.") : !Notice.IsEmpty() ? Notice
        : SelectedGear() && Binding() == EFFQuickSlot::None ? TEXT("Drag or press 1 or 3.") : TEXT("");
    Draw.Label(Feedback, FSlateRect(118, 426, 305, 446), 7.8f, Bright, HAlign_Right);

    Draw.Icon(TEXT("Equipment"), FSlateRect(524, 25, 644, 53));
    Draw.Label(TEXT("0 / 4 armor"), FSlateRect(705, 28, 823, 51), 8.5f, Ink, HAlign_Right);
    Draw.Box(FSlateRect(524, 56, 823, 57), Trim);
    Draw.Box(FSlateRect(524, 380, 823, 381), Trim);
    for (float Radius : {112.f, 118.f})
    {
        TArray<FVector2f> Ring;
        for (int32 Step = 0; Step <= 96; ++Step)
        {
            const float A = UE_TWO_PI * Step / 96.f;
            Ring.Add({674 + FMath::Cos(A) * Radius * .8f, 214 + FMath::Sin(A) * Radius});
        }
        Draw.Line(MoveTemp(Ring), FLinearColor(.35f, .24f, .1f, .17f));
    }
    Draw.Line({{589, 100}, {621, 100}, {639, 82}, {673, 82}}, Trim);
    Draw.Line({{759, 127}, {732, 127}, {705, 142}}, Trim);
    Draw.Line({{589, 309}, {622, 309}, {647, 278}}, Trim);
    Draw.Line({{759, 324}, {724, 324}, {697, 342}}, Trim);
    ++Draw.Layer;
    const bool bDrawn = View.bDrawn && FFEquipment::IsMainSlot(View.ActiveMain);
    Draw.Icon(bDrawn ? TEXT("FigureDrawn") : TEXT("Figure"), FSlateRect(565, 65, 783, 365));
    auto Armor = [&Draw](const TCHAR* Label, FName Icon, float X, float Y)
    {
        Draw.Tile(FSlateRect(X, Y, X + 39, Y + 39), Trim, Empty);
        Draw.Icon(Icon, FSlateRect(X + 3, Y + 3, X + 36, Y + 36), .22f);
        Draw.Label(Label, FSlateRect(X - 8, Y + 40, X + 47, Y + 54), 8.2f, Ink, HAlign_Center);
    };
    Armor(TEXT("Head"), TEXT("Helm"), 535, 78);
    Armor(TEXT("Chest"), TEXT("Chest"), 773, 107);
    Armor(TEXT("Legs"), TEXT("Legs"), 535, 286);
    Armor(TEXT("Feet"), TEXT("Feet"), 773, 302);
    const auto* Gear = bControls ? nullptr : SelectedGear();
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(View.Bindings); ++Index)
    {
        const FSlateRect Card = HandRect(Index);
        const float X = Card.Left;
        const EFFQuickSlot Slot = static_cast<EFFQuickSlot>(Index + 1);
        const bool bAssigned = !View.Bindings[Index].IsNone();
        const bool bActive = View.ActiveMain == Slot || View.ActiveOff == Slot;
        const bool bMatch = Gear && Gear->AllowedSlots.Contains(Slot);
        const bool bHover = !bControls && Card.ContainsPoint(Pointer);
        Draw.Tile(Card, bActive ? Bright : bMatch ? Brass : Trim, bHover || bActive ? Highlight : Filled);
        const FSlateRect Key(X + 29, 391, X + 42, 406);
        Draw.Tile(Key, bMatch ? Bright : Brass, Empty);
        Draw.Label(FString::FromInt(Index + 1), Key, 7.5f, Ink, HAlign_Center);
        Draw.Label(FFEquipment::IsMainSlot(Slot) ? TEXT("Main hand") : TEXT("Off hand"),
            FSlateRect(X + 2, 406, X + 69, 420), 7.6f, Ink, HAlign_Center);
        if (bAssigned) { Draw.Icon(TEXT("Sword"), FSlateRect(X + 3, 419, X + 17, 433)); }
        Draw.Label(bAssigned ? HandName : TEXT("Empty"), FSlateRect(X + (bAssigned ? 17 : 2), 419, X + 69, 433),
            7.6f, Ink, HAlign_Center);
        if (bActive)
        {
            Draw.Label(View.bDrawn ? TEXT("Drawn") : TEXT("Stowed"), FSlateRect(X, 433, X + 71, 446), 7, Bright, HAlign_Center);
        }
    }
    if (bDragging && Gear)
    {
        ++Draw.Layer;
        Draw.Icon(ItemIcon(Selected), FSlateRect(Pointer - FVector2f(20.f), Pointer + FVector2f(20.f)), .85f);
    }
    return Draw.Layer;
}
