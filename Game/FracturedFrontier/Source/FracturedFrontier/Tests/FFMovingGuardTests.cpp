#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimationPoseData.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "Combat/FFGuardSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/MemStack.h"
#include "UObject/Package.h"

namespace
{
    struct FGuardPoseSample
    {
        FTransform Root;
        FQuat Spine;
        FQuat Hand;
        FVector LeftFoot;
        FVector RightFoot;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFMovingGuardPoseTest, "FracturedFrontier.Combat.MovingGuard.Pose",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFMovingGuardPoseTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    if (!TestNotNull(TEXT("Mannequin mesh"), Mesh)) { return false; }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> RequiredBones;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
    {
        RequiredBones.Add(static_cast<FBoneIndexType>(Index));
    }
    const FBoneContainer Bones(RequiredBones, UE::Anim::FCurveFilterSettings(), *Mesh);
    const auto FindBone = [&](FName Name)
    {
        return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Skeleton.FindBoneIndex(Name)));
    };
    const auto Root = FindBone(TEXT("root"));
    const auto Spine = FindBone(TEXT("spine_03"));
    const auto Hand = FindBone(TEXT("hand_r"));
    const auto LeftFoot = FindBone(TEXT("foot_l"));
    const auto RightFoot = FindBone(TEXT("foot_r"));
    if (!TestTrue(TEXT("Pose contains the root, spine, sword hand and both feet"),
        Root.IsValid() && Spine.IsValid() && Hand.IsValid() && LeftFoot.IsValid() && RightFoot.IsValid()))
    {
        return false;
    }

    const auto ReadPose = [&](const UFFGuardSequence& Guard)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Guard.GetAnimationPose(Data, FAnimExtractContext(.23 * Guard.GetPlayLength()));
        FCSPose<FCompactPose> ComponentPose;
        ComponentPose.InitPose(Pose);
        return FGuardPoseSample{
            ComponentPose.GetComponentSpaceTransform(Root),
            ComponentPose.GetComponentSpaceTransform(Spine).GetRotation(),
            ComponentPose.GetComponentSpaceTransform(Hand).GetRotation(),
            ComponentPose.GetComponentSpaceTransform(LeftFoot).GetTranslation(),
            ComponentPose.GetComponentSpaceTransform(RightFoot).GetTranslation()};
    };

    const struct { const TCHAR* Name; FVector Velocity; } Directions[] = {
        {TEXT("Forward"), FVector(120., 0., 0.)}, {TEXT("Backward"), FVector(-120., 0., 0.)},
        {TEXT("Right strafe"), FVector(0., 120., 0.)}, {TEXT("Left strafe"), FVector(0., -120., 0.)}
    };
    constexpr int32 DirectionCount = UE_ARRAY_COUNT(Directions);
    constexpr int32 SampleCount = 12;
    constexpr float Delta = 1.f / 60.f;
    TArray<FGuardPoseSample> Paths[DirectionCount];
    for (int32 Direction = 0; Direction < DirectionCount; ++Direction)
    {
        const FString Name = Directions[Direction].Name;
        auto* Guard = UFFGuardSequence::Create(GetTransientPackage());
        if (!TestNotNull(Name + TEXT(" guard sequence"), Guard)) { return false; }
        const FGuardPoseSample Idle = ReadPose(*Guard);
        auto& Path = Paths[Direction];
        bool bRootStill = true;
        bool bUpperAnchored = true;
        bool bLeftSteps = false;
        bool bRightSteps = false;
        for (int32 Sample = 0; Sample < SampleCount; ++Sample)
        {
            for (int32 Frame = 0; Frame < 6; ++Frame)
            {
                Guard->Advance(Directions[Direction].Velocity, Delta);
            }
            const FGuardPoseSample Pose = ReadPose(*Guard);
            Path.Add(Pose);
            bRootStill &= Pose.Root.Equals(Idle.Root, .001);
            bUpperAnchored &= Pose.Spine.AngularDistance(Idle.Spine) < .01 && Pose.Hand.AngularDistance(Idle.Hand) < .01;
            bLeftSteps |= !Pose.LeftFoot.Equals(Path[0].LeftFoot, 1.);
            bRightSteps |= !Pose.RightFoot.Equals(Path[0].RightFoot, 1.);
        }
        TestTrue(Name + TEXT(" keeps the guard root in place"), bRootStill);
        TestTrue(Name + TEXT(" keeps the guard spine and sword hand rotated in place"), bUpperAnchored);
        TestTrue(Name + TEXT(" animates both feet over time"), bLeftSteps && bRightSteps);

        for (int32 Previous = 0; Previous < Direction; ++Previous)
        {
            bool bDistinctSteps = false;
            for (int32 Sample = 0; Sample < SampleCount; ++Sample)
            {
                const auto& Other = Paths[Previous][Sample];
                bDistinctSteps |= !Path[Sample].LeftFoot.Equals(Other.LeftFoot, 1.)
                    || !Path[Sample].RightFoot.Equals(Other.RightFoot, 1.);
            }
            TestTrue(Name + TEXT(" uses different steps from ") + Directions[Previous].Name, bDistinctSteps);
        }

        for (int32 Frame = 0; Frame < 30; ++Frame)
        {
            Guard->Advance(FVector::ZeroVector, Delta);
        }
        const FGuardPoseSample Stopped = ReadPose(*Guard);
        TestTrue(Name + TEXT(" settles both feet back into the idle guard"),
            Stopped.LeftFoot.Equals(Idle.LeftFoot, .01) && Stopped.RightFoot.Equals(Idle.RightFoot, .01));
    }
    return true;
}

#endif
