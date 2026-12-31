#pragma once

#include "Animation/AnimSequenceBase.h"
#include "FFGuardSequence.generated.h"

class UAnimSequence;

/** Presentation of an already-resolved defensive contact, never an input or hit window. */
enum class EFFBucklerReaction : uint8 { None, Block, Parry };

/** Per-fighter montage source for armed poses during travel. */
UCLASS(Transient, NotBlueprintable)
class UFFGuardSequence final : public UAnimSequenceBase
{
    GENERATED_BODY()

public:
    explicit UFFGuardSequence(const FObjectInitializer& Initializer);
    static UFFGuardSequence* Create(UObject* Outer, UAnimSequence* Stance = nullptr, bool bBuckler = false);
    void Advance(const FVector& LocalVelocity, float DeltaSeconds, bool bNewGuard = false,
        EFFBucklerReaction Reaction = EFFBucklerReaction::None, float ReactionAge = 0.f, float RaiseWeight = 1.f,
        bool bMovingCarry = false, const UFFGuardSequence* Previous = nullptr);
    void AdvanceAttack(const FVector& LocalVelocity, float DeltaSeconds, const UFFGuardSequence* Previous = nullptr);

    virtual float GetPlayLength() const override;
    virtual void GetAnimationPose(FAnimationPoseData& Output, const FAnimExtractContext& Context) const override;

private:
    UPROPERTY()
    TObjectPtr<UAnimSequence> Guard;

    UPROPERTY()
    TObjectPtr<UAnimSequence> RelaxedIdle;

    UPROPERTY()
    TArray<TObjectPtr<UAnimSequence>> Steps;

    UPROPERTY()
    TArray<TObjectPtr<UAnimSequence>> Walks;

    struct FStride
    {
        int32 Sector = 0;
        float DirectionAlpha = 0.f;
        float Phase = 0.f;
        float Weight = 0.f;
        float CarryWeight = 0.f;
        bool bAttack = false;
        float WalkWeight = 0.f;
        float ForwardLean = 0.f;
        EFFBucklerReaction Reaction = EFFBucklerReaction::None;
        float ReactionAge = 0.f;
        float RaiseWeight = 1.f;
    };
    FStride SnapshotStride() const;
    void UpdateStride(const FVector& LocalVelocity, float DeltaSeconds);
    FStride Stride;
    bool bBucklerGuard = false;
    mutable FCriticalSection StrideLock;
};
