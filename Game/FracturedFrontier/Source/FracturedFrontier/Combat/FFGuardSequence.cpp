#include "Combat/FFGuardSequence.h"

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    // Clockwise from forward, in the fighter's local space.
    constexpr const TCHAR* Directions[] = {
        TEXT("Fwd"), TEXT("Fwd_Right"), TEXT("Right"), TEXT("Bwd_Right"),
        TEXT("Bwd"), TEXT("Bwd_Left"), TEXT("Left"), TEXT("Fwd_Left")
    };
    constexpr int32 DirectionCount = UE_ARRAY_COUNT(Directions);
    constexpr float ClipSpeed = 600.f; // cm/s of root travel in these mannequin jogs

    void SampleLegs(const UAnimSequence& Clip, int32 Sector, float Phase,
        const FAnimationPoseData& Guard, FCompactPose& Legs)
    {
        // Each loop contains three strides. Right and backward start on the other foot.
        const float Offset = Sector >= 2 && Sector <= 5 ? 1.f / 6.f : 0.f;
        const double Time = FMath::Frac(Phase + Offset) * Clip.GetPlayLength();
        Legs.SetBoneContainer(&Guard.GetPose().GetBoneContainer());
        FBlendedCurve Curves;
        Curves.InitFrom(Guard.GetCurve());
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Legs, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Time, true));
    }
}

UFFGuardSequence::UFFGuardSequence(const FObjectInitializer& Initializer) : Super(Initializer)
{
    if (HasAnyFlags(RF_ClassDefaultObject))
    {
        Guard = ConstructorHelpers::FObjectFinder<UAnimSequence>(TEXT(
            "/Game/Characters/Mannequins/Anims/Pistol/MF_Pistol_Idle_ADS.MF_Pistol_Idle_ADS")).Object;
        for (const TCHAR* Direction : Directions)
        {
            const FString Path = FString::Printf(TEXT(
                "/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_%s.MF_Unarmed_Jog_%s"),
                Direction, Direction);
            Steps.Add(ConstructorHelpers::FObjectFinder<UAnimSequence>(*Path).Object);
        }
    }
}

UFFGuardSequence* UFFGuardSequence::Create(UObject* Outer, UAnimSequence* Stance)
{
    auto* Sequence = NewObject<UFFGuardSequence>(Outer, NAME_None, RF_Transient);
    const auto* Defaults = GetDefault<UFFGuardSequence>();
    Sequence->Guard = Stance ? Stance : Defaults->Guard.Get();
    Sequence->Steps = Defaults->Steps;
    if (!ensure(Sequence->Guard && Sequence->Steps.Num() == DirectionCount
        && !Sequence->Steps.Contains(nullptr))) { return nullptr; }
    Sequence->SetSkeleton(Sequence->Guard->GetSkeleton());
    return Sequence;
}

float UFFGuardSequence::GetPlayLength() const
{
    return Guard ? Guard->GetPlayLength() : 0.f;
}

void UFFGuardSequence::Advance(const FVector& LocalVelocity, float DeltaSeconds, bool bNewGuard)
{
    const float Speed = LocalVelocity.Size2D();
    FScopeLock Lock(&StrideLock);
    if (bNewGuard) { Stride = FStride(); }
    Stride.Weight = FMath::FInterpConstantTo(Stride.Weight, FMath::Clamp(Speed / 120.f, 0.f, 1.f), DeltaSeconds, 10.f);
    if (Speed < 1.f) { return; }

    const float Heading = FRotator::ClampAxis(LocalVelocity.Rotation().Yaw) / 45.f;
    Stride.Sector = FMath::FloorToInt(Heading) % DirectionCount;
    Stride.DirectionAlpha = FMath::Frac(Heading);
    const int32 Next = (Stride.Sector + 1) % DirectionCount;
    const float Length = FMath::Lerp(Steps[Stride.Sector]->GetPlayLength(), Steps[Next]->GetPlayLength(),
        Stride.DirectionAlpha);
    Stride.Phase = FMath::Frac(Stride.Phase + Speed * DeltaSeconds / (ClipSpeed * Length));
}

void UFFGuardSequence::GetAnimationPose(FAnimationPoseData& Output, const FAnimExtractContext& Context) const
{
    // Animation evaluation can run on a worker. Snapshot the inputs before decompressing any clips.
    FStride Frame;
    {
        FScopeLock Lock(&StrideLock);
        Frame = Stride;
    }
    Guard->GetAnimationPose(Output, Context);
    if (Frame.Weight <= 0.f) { return; }

    FCompactPose& Pose = Output.GetPose();
    const FBoneContainer& Bones = Pose.GetBoneContainer();
    auto Find = [&Bones](FName Name)
    {
        return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Bones.GetPoseBoneIndexForBoneName(Name)));
    };
    const auto Pelvis = Find(TEXT("pelvis"));
    const auto Spine = Find(TEXT("spine_01"));
    const auto FootRoot = Find(TEXT("ik_foot_root"));
    if (!Pelvis.IsValid() || !Spine.IsValid() || Pose.GetParentBoneIndex(Spine) != Pelvis) { return; }

    FCompactPose From, To;
    SampleLegs(*Steps[Frame.Sector], Frame.Sector, Frame.Phase, Output, From);
    if (Frame.DirectionAlpha > 0.f)
    {
        const int32 Next = (Frame.Sector + 1) % DirectionCount;
        SampleLegs(*Steps[Next], Next, Frame.Phase, Output, To);
    }

    // Keep the guard's root and spine orientation. Only the hips, legs and foot targets follow travel.
    const FQuat GuardRotation = Pose[Pelvis].GetRotation() * Pose[Spine].GetRotation();
    for (const FCompactPoseBoneIndex Index : Pose.ForEachBoneIndex())
    {
        const bool bLeg = Index == Pelvis || (Bones.BoneIsChildOf(Index, Pelvis)
            && Index != Spine && !Bones.BoneIsChildOf(Index, Spine));
        const bool bFootTarget = FootRoot.IsValid() && (Index == FootRoot || Bones.BoneIsChildOf(Index, FootRoot));
        if (!bLeg && !bFootTarget) { continue; }
        FTransform Step = From[Index];
        if (Frame.DirectionAlpha > 0.f) { Step.BlendWith(To[Index], Frame.DirectionAlpha); }
        Pose[Index].BlendWith(Step, Frame.Weight);
    }
    Pose[Spine].SetRotation(Pose[Pelvis].GetRotation().Inverse() * GuardRotation);
}
