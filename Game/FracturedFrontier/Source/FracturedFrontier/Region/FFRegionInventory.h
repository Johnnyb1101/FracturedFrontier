#pragma once

#include "CoreMinimal.h"
#include "Inventory/FFEquipment.h"
#include "Widgets/SLeafWidget.h"

class AFFRegionSession;
class UFFRegionHUD;
class UGameViewportClient;
class UTexture2D;

// The viewport keeps keyboard focus. The panel owns pointer gestures and a read-only
// snapshot, while the session remains the only writer of bindings and equipped state.
class SFFRegionInventory final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SFFRegionInventory) {}
        SLATE_ARGUMENT(AFFRegionSession*, Session)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    void Open(APlayerController& Controller, UFFRegionHUD& HUD, const FFFEquipmentView& InView);
    void Close();
    void UpdateView(const FFFEquipmentView& InView);
    void HandleSlot(EFFQuickSlot Slot);

    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(866, 476); }
    virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry,
        const FSlateRect& Cull, FSlateWindowElementList& Elements, int32 Layer,
        const FWidgetStyle& Style, bool bEnabled) const override;
    virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
    virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override;
    virtual void OnMouseLeave(const FPointerEvent& Event) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFRegionInventoryPlayTest;
#endif
    TWeakObjectPtr<AFFRegionSession> Session;
    TWeakObjectPtr<APlayerController> Player;
    TWeakObjectPtr<UFFRegionHUD> RegionHUD;
    TWeakObjectPtr<UGameViewportClient> Viewport;
    bool bPreviousCursor = false;
    FFFEquipmentView View;
    TArray<EFFItem> Cells;
    EFFItem Selected = EFFItem::Count;
    FString Notice;
    bool bControls = false;
    bool bDragging = false;
    FVector2f Pointer = FVector2f(-1.f);
    TOptional<FVector2f> Press;
    FFFEquipmentStamp PressStamp;
    TArray<TStrongObjectPtr<UTexture2D>> Textures;
    TMap<FName, FSlateBrush> Art;

    static FGeometry DesignGeometry(const FGeometry& Geometry);
    static FSlateRect CellRect(int32 Index);
    static FSlateRect HandRect(int32 Index);
    const FFFOwnedEquipment* SelectedGear() const;
    EFFQuickSlot Binding() const;
    void CancelGesture();
    void ActivationChanged(bool bActive);
    void Click(FVector2f Start);
};
