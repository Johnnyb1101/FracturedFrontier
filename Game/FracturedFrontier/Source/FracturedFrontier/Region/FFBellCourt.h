#pragma once

#include "CoreMinimal.h"

namespace FFBellCourt
{
    constexpr double CenterX = 3200.;
    constexpr double CenterY = 3700.;
    constexpr double BossY = 4000.;
    constexpr double ExitRadius = 1030.;
    constexpr double FloorHalfWidth = 1000.;
    constexpr double LaneWidth = 500.;

    inline bool Outside(const FVector& Position)
    {
        return FMath::Abs(Position.X - CenterX) > ExitRadius || FMath::Abs(Position.Y - CenterY) > ExitRadius;
    }

    /** Two of four lanes crack at once. The unmarked rim outside the lanes is safe. */
    struct FShock
    {
        static constexpr float Warning = 1.8f;
        static constexpr float Interval = 5.5f;

        int32 Parity() const { return Remaining <= Warning ? NextParity : INDEX_NONE; }
        float Progress() const { return FMath::Max(0.f, 1.f - Remaining / Warning); }

        bool Marks(const FVector& Position) const
        {
            const double X = Position.X - CenterX + FloorHalfWidth;
            return X >= 0. && X < 2. * FloorHalfWidth && FMath::Abs(Position.Y - CenterY) <= FloorHalfWidth
                && FMath::FloorToInt32(X / LaneWidth) % 2 == Parity();
        }

        // Return the instant of contact within the frame or a negative value for no hit.
        float Advance(float Seconds, const FVector& Position)
        {
            // Start the warning on a displayed frame, even after a hitch spans the entire cooldown.
            if (Remaining > Warning)
            {
                Remaining = FMath::Max(Warning, Remaining - Seconds);
                return -1.f;
            }
            if (Seconds < Remaining)
            {
                Remaining -= Seconds;
                return -1.f;
            }
            const float Contact = Remaining;
            const bool bHit = Marks(Position);
            NextParity = 1 - NextParity;
            Remaining = Interval;
            return bHit ? Contact : -1.f;
        }

    private:
        float Remaining = Warning;
        int32 NextParity = 0;
    };
}
