#pragma once

#include "Animation/AnimSequenceBase.h"
#include "FFGuardSequence.generated.h"

class UAnimSequence;

/** Presentation of an already-resolved defensive contact, never an input or hit window. */
enum class EFFBucklerReaction : uint8 { None, Block, Parry };

/** Per-fighter montage source. A held upper-body pose while travel drives the feet. */
UCLASS(Transient, NotBlueprintable)
class UFFGuardSequence final : public UAnimSequenceBase
{
    GENERATED_BODY()

public:
    explicit UFFGuardSequence(const FObjectInitializer& Initializer);
    static UFFGuardSequence* Create(UObject* Outer, UAnimSequence* Stance = nullptr, bool bBuckler = false);
    void Advance(const FVector& LocalVelocity, float DeltaSeconds, bool bNewGuard = false,
        EFFBucklerReaction Reaction = EFFBucklerReaction::None, float ReactionAge = 0.f, float RaiseWeight = 1.f);

    virtual float GetPlayLength() const override;
    virtual void GetAnimationPose(FAnimationPoseData& Output, const FAnimExtractContext& Context) const override;

private:
    UPROPERTY()
    TObjectPtr<UAnimSequence> Guard;

    UPROPERTY()
    TArray<TObjectPtr<UAnimSequence>> Steps;

    struct FStride
    {
        int32 Sector = 0;
        float DirectionAlpha = 0.f;
        float Phase = 0.f;
        float Weight = 0.f;
        EFFBucklerReaction Reaction = EFFBucklerReaction::None;
        float ReactionAge = 0.f;
        float RaiseWeight = 1.f;
    };
    FStride Stride;
    bool bBucklerGuard = false;
    mutable FCriticalSection StrideLock;
};
