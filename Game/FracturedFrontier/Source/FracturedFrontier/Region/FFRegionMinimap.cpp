#include "FFRegionMinimap.h"

#include "FFBellCourt.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/SlateResourceHandle.h"

namespace
{
    constexpr float DesignSize = 200.f;
    constexpr double VisibleRadiusCm = 4650.;

    // Shared world-space route anchors from FFRegionSession and FFBellCourt.
    // The surrounding contour strokes are an approximate terrain schematic.
    const FVector2D ValleyTrail[] = {
        {-625., 0.}, {100., 45.}, {860., -85.}, {1650., 80.}, {2460., 55.},
        {3250., 0.}, {3950., -65.}, {4630., 0.}, {5060., 0.}, {5670., -30.}
    };
    const FVector2D BellTrail[] = {
        {3250., 0.}, {3130., 830.}, {3200., 1470.}, {3220., 2170.},
        {3200., 3000.}, {FFBellCourt::CenterX, FFBellCourt::CenterY}
    };
    const FVector2D CourtOutline[] = {
        {2200., 2700.}, {4200., 2700.}, {4200., 4700.}, {2200., 4700.}, {2200., 2700.}
    };
    const FVector2D WestSlope[] = {
        {-1800., -1400.}, {-840., -1280.}, {150., -1470.}, {1140., -1120.},
        {2070., -1280.}, {3060., -1480.}, {4160., -1160.}, {4980., -1090.}, {6720., -1290.}
    };
    const FVector2D EastSlope[] = {
        {-1600., 1300.}, {-570., 1100.}, {500., 1380.}, {1440., 1250.},
        {2260., 1570.}, {2450., 2250.}, {2170., 2920.}, {2200., 4210.}, {2750., 4860.}
    };
    const FVector2D NorthSlope[] = {
        {6760., -1600.}, {7000., -420.}, {6760., 450.}, {6330., 1180.},
        {5520., 1610.}, {4830., 2010.}, {4450., 2780.}, {4460., 4470.}
    };

    // One texture-free triangle batch. UE Slate's RHI renderer supplies its
    // built-in white texture when a custom draw element has no resource.
    struct FMapMesh
    {
        FMapMesh(const FSlateRenderTransform& InTransform, const FLinearColor& InTint)
            : Transform(InTransform), Tint(InTint)
        {
            Vertices.Reserve(1600);
            Indices.Reserve(2200);
        }

        SlateIndex AddVertex(FVector2f Point, FColor Color)
        {
            return static_cast<SlateIndex>(Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
                Transform, Point, FVector2f(0.5f, 0.5f), Color)));
        }

        void Triangle(FVector2f A, FVector2f B, FVector2f C, FColor Color)
        {
            Indices.Add(AddVertex(A, Color));
            Indices.Add(AddVertex(B, Color));
            Indices.Add(AddVertex(C, Color));
        }

        void Stroke(FVector2f A, FVector2f B, float Width, FColor Color)
        {
            const FVector2f Delta = (B - A).GetSafeNormal();
            const FVector2f Side = FVector2f(-Delta.Y, Delta.X) * (Width * 0.5f);
            const SlateIndex A0 = AddVertex(A - Side, Color);
            const SlateIndex A1 = AddVertex(A + Side, Color);
            const SlateIndex B0 = AddVertex(B - Side, Color);
            const SlateIndex B1 = AddVertex(B + Side, Color);
            Indices.Append({A0, A1, B0, B0, A1, B1});
        }

        void Disk(FVector2f Center, float Radius, FColor Color, int32 Sides = 96)
        {
            const SlateIndex Origin = AddVertex(Center, Color);
            const SlateIndex First = AddVertex(Center + FVector2f(Radius, 0.f), Color);
            SlateIndex Last = First;
            for (int32 Index = 1; Index < Sides; ++Index)
            {
                const float Angle = UE_TWO_PI * Index / Sides;
                const SlateIndex Next = AddVertex(Center +
                    FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius, Color);
                Indices.Append({Origin, Last, Next});
                Last = Next;
            }
            Indices.Append({Origin, Last, First});
        }

        FColor Color(uint8 R, uint8 G, uint8 B, uint8 A = 255) const
        {
            return (FLinearColor(FColor(R, G, B, A)) * Tint).ToFColorSRGB();
        }

        FSlateRenderTransform Transform;
        FLinearColor Tint;
        TArray<FSlateVertex> Vertices;
        TArray<SlateIndex> Indices;
    };

    bool ClipSegmentToDisk(FVector2d& A, FVector2d& B, double Radius)
    {
        const FVector2d Delta = B - A;
        const double Length = Delta.Size();
        if (Length < UE_DOUBLE_SMALL_NUMBER)
        {
            return false;
        }

        const FVector2d Direction = Delta / Length;
        const double Along = -FVector2d::DotProduct(A, Direction);
        const double Perpendicular = Direction.X * A.Y - Direction.Y * A.X;
        const double ChordSquared = FMath::Square(Radius) - FMath::Square(Perpendicular);
        if (ChordSquared <= 0.)
        {
            return false;
        }

        const double HalfChord = FMath::Sqrt(ChordSquared);
        const double Start = FMath::Max(0., Along - HalfChord);
        const double End = FMath::Min(Length, Along + HalfChord);
        if (Start >= End)
        {
            return false;
        }

        B = A + Direction * End;
        A += Direction * Start;
        return true;
    }
}

void SFFRegionMinimap::Construct(const FArguments& Args)
{
    SetVisibility(EVisibility::HitTestInvisible);
}

void SFFRegionMinimap::SetTracking(FVector2D WorldPosition, float ControlYawDegrees)
{
    if (!FMath::IsFinite(WorldPosition.X) || !FMath::IsFinite(WorldPosition.Y)
        || !FMath::IsFinite(ControlYawDegrees))
    {
        return;
    }

    const float Yaw = FMath::UnwindDegrees(FMath::Fmod(ControlYawDegrees, 360.f));
    if (!bHasTracking || TrackedPosition != WorldPosition || TrackedYaw != Yaw)
    {
        TrackedPosition = WorldPosition;
        TrackedYaw = Yaw;
        bHasTracking = true;
        Invalidate(EInvalidateWidgetReason::Paint);
    }
}

FVector2D SFFRegionMinimap::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
    return FVector2D(DesignSize, DesignSize);
}

int32 SFFRegionMinimap::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
    const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
    int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
    const FVector2D Size = AllottedGeometry.GetLocalSize();
    if (!FMath::IsFinite(Size.X) || !FMath::IsFinite(Size.Y) || FMath::Min(Size.X, Size.Y) < 2.)
    {
        return LayerId;
    }

    const FVector2f Center(Size * 0.5);
    const float Scale = static_cast<float>(FMath::Min(Size.X, Size.Y) / DesignSize);
    const float FieldRadius = 91.f * Scale;
    FMapMesh Mesh(AllottedGeometry.GetAccumulatedRenderTransform(), InWidgetStyle.GetColorAndOpacityTint());
    Mesh.Disk(Center, 99.f * Scale, Mesh.Color(12, 15, 13));
    Mesh.Disk(Center, 97.f * Scale, Mesh.Color(116, 104, 72));
    Mesh.Disk(Center, 95.5f * Scale, Mesh.Color(33, 37, 32));
    Mesh.Disk(Center, 92.f * Scale, Mesh.Color(65, 68, 51));
    Mesh.Disk(Center, FieldRadius, Mesh.Color(39, 44, 36));

    // +X is north, +Y east. UE yaw is 0 along +X and turns toward +Y.
    const double UnitsPerCm = FieldRadius / VisibleRadiusCm;
    const auto Project = [this, UnitsPerCm](FVector2D Position)
    {
        return FVector2d((Position.Y - TrackedPosition.Y) * UnitsPerCm,
            (TrackedPosition.X - Position.X) * UnitsPerCm);
    };
    const auto WorldStroke = [&](FVector2D Start, FVector2D End, float Width, FColor Color)
    {
        FVector2d A = Project(Start);
        FVector2d B = Project(End);
        const float StrokeWidth = Width * Scale;
        if (ClipSegmentToDisk(A, B, FieldRadius - StrokeWidth * 0.5f - Scale))
        {
            Mesh.Stroke(Center + FVector2f(A), Center + FVector2f(B), StrokeWidth, Color);
        }
    };
    const auto DrawRoute = [&](TArrayView<const FVector2D> Points, FVector2D Offset, float Width, FColor Color)
    {
        for (int32 Index = 1; Index < Points.Num(); ++Index)
        {
            WorldStroke(Points[Index - 1] + Offset, Points[Index] + Offset, Width, Color);
        }
    };

    if (bHasTracking)
    {
        const FColor Contour = Mesh.Color(74, 80, 58);
        const FColor FaintContour = Mesh.Color(57, 66, 49);
        for (int32 Index = 0; Index < 5; ++Index)
        {
            const double Spacing = 265. * Index;
            const FColor Shade = Index % 2 == 0 ? Contour : FaintContour;
            DrawRoute(WestSlope, FVector2D(Spacing * -0.3, -Spacing), 0.9f, Shade);
            DrawRoute(EastSlope, FVector2D(-Spacing * 0.48, Spacing), 0.9f, Shade);
            DrawRoute(NorthSlope, FVector2D(Spacing, Spacing * 0.22), 0.9f, Shade);
        }

        const FColor TrailBed = Mesh.Color(30, 32, 25);
        const FColor TrailInk = Mesh.Color(151, 139, 97);
        DrawRoute(ValleyTrail, FVector2D::ZeroVector, 4.f, TrailBed);
        DrawRoute(BellTrail, FVector2D::ZeroVector, 4.f, TrailBed);
        DrawRoute(ValleyTrail, FVector2D::ZeroVector, 1.55f, TrailInk);
        DrawRoute(BellTrail, FVector2D::ZeroVector, 1.55f, TrailInk);
        DrawRoute(CourtOutline, FVector2D::ZeroVector, 1.f, Mesh.Color(116, 114, 83));

        const auto Landmark = [&](FVector2D Position, float MarkerSize)
        {
            const FVector2d Local = Project(Position);
            const float R = MarkerSize * Scale;
            if (Local.SizeSquared() < FMath::Square(FieldRadius - R - Scale))
            {
                const FVector2f Point = Center + FVector2f(Local);
                Mesh.Disk(Point, R + Scale, Mesh.Color(28, 31, 24), 4);
                Mesh.Disk(Point, R, Mesh.Color(182, 164, 113), 4);
                Mesh.Disk(Point, R * 0.45f, Mesh.Color(58, 57, 39), 4);
            }
        };
        Landmark(FVector2D(5060., 0.), 4.f); // Mine threshold.
        Landmark(FVector2D(FFBellCourt::CenterX, FFBellCourt::CenterY), 4.5f);

        const float Heading = FMath::DegreesToRadians(TrackedYaw);
        const FVector2f Forward(FMath::Sin(Heading), -FMath::Cos(Heading));
        const FVector2f Right(-Forward.Y, Forward.X);
        const auto Arrow = [&](float Length, float Shoulder, float Tail, float Notch, FColor Color)
        {
            const FVector2f Tip = Center + Forward * (Length * Scale);
            const FVector2f Rear = Center - Forward * (Tail * Scale);
            const FVector2f Inner = Center - Forward * (Notch * Scale);
            const FVector2f Wing = Right * (Shoulder * Scale);
            Mesh.Triangle(Tip, Inner, Rear - Wing, Color);
            Mesh.Triangle(Tip, Rear + Wing, Inner, Color);
        };

        Mesh.Disk(Center, 14.f * Scale, Mesh.Color(21, 24, 20, 212), 32);
        Arrow(12.5f, 8.5f, 9.f, 4.5f, Mesh.Color(18, 20, 17));
        Arrow(10.f, 6.f, 6.5f, 2.8f, Mesh.Color(239, 225, 182));
    }

    const FColor CompassInk = Mesh.Color(195, 177, 128);
    const auto CompassStroke = [&](FVector2f A, FVector2f B)
    {
        Mesh.Stroke(Center + A * Scale, Center + B * Scale, 1.25f * Scale, CompassInk);
    };
    Mesh.Disk(Center + FVector2f(0.f, -81.f * Scale), 8.f * Scale, Mesh.Color(28, 32, 25), 32);
    CompassStroke(FVector2f(-2.8f, -77.f), FVector2f(-2.8f, -85.f));
    CompassStroke(FVector2f(-2.8f, -85.f), FVector2f(2.8f, -77.f));
    CompassStroke(FVector2f(2.8f, -77.f), FVector2f(2.8f, -85.f));
    CompassStroke(FVector2f(-90.f, 0.f), FVector2f(-85.f, 0.f));
    CompassStroke(FVector2f(85.f, 0.f), FVector2f(90.f, 0.f));

    FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, FSlateResourceHandle(),
        Mesh.Vertices, Mesh.Indices, nullptr, 0, 0,
        ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect);
    return LayerId;
}
