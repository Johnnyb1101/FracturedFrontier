#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

class SFFRegionMinimap final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SFFRegionMinimap) {}
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    void SetTracking(FVector2D WorldPosition, float ControlYawDegrees);

    virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
    virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
        const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
        int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
    FVector2D TrackedPosition = FVector2D::ZeroVector;
    float TrackedYaw = 0.f;
    bool bHasTracking = false;
};
