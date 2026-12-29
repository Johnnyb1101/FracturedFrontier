#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/MemStack.h"

namespace
{
    enum ESwordPoseJoint
    {
        Root, Pelvis, Spine, Shoulder, Elbow, Hand, LeftFoot, RightFoot, JointCount
    };

    constexpr const TCHAR* JointNames[JointCount] = {
        TEXT("root"), TEXT("pelvis"), TEXT("spine_03"), TEXT("upperarm_r"), TEXT("lowerarm_r"),
        TEXT("hand_r"), TEXT("foot_l"), TEXT("foot_r")
    };

    struct FSwordPoseSample
    {
        FTransform Joints[JointCount];

        FVector Position(ESwordPoseJoint Joint) const { return Joints[Joint].GetTranslation(); }
        FQuat Rotation(ESwordPoseJoint Joint) const { return Joints[Joint].GetRotation(); }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordPoseTest, "FracturedFrontier.Combat.SwordMotion.Pose",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordPoseTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    if (!TestNotNull(TEXT("Sword fighter mannequin"), Mesh)) { return false; }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> RequiredBones;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
    {
        RequiredBones.Add(static_cast<FBoneIndexType>(Index));
    }
    const FBoneContainer Bones(RequiredBones, UE::Anim::FCurveFilterSettings(), *Mesh);
    TArray<FCompactPoseBoneIndex> JointIndices;
    for (const TCHAR* Name : JointNames)
    {
        const int32 MeshIndex = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(FString::Printf(TEXT("Mannequin contains %s"), Name), MeshIndex != INDEX_NONE))
        {
            return false;
        }
        JointIndices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex)));
    }

    const auto ReadPose = [&](const UAnimSequence& Clip, double Fraction)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Fraction * Clip.GetPlayLength()));
        FCSPose<FCompactPose> Body;
        Body.InitPose(Pose);

        FSwordPoseSample Sample;
        for (int32 Index = 0; Index < JointCount; ++Index)
        {
            Sample.Joints[Index] = Body.GetComponentSpaceTransform(JointIndices[Index]);
        }
        return Sample;
    };

    // The sequences are authored with windup, active swing, and recovery in equal thirds.
    constexpr int32 StepsPerPhase = 16;
    constexpr int32 Steps = 3 * StepsPerPhase;
    constexpr const TCHAR* ClipNames[] = {
        TEXT("AS_FFSwordOpen"), TEXT("AS_FFSwordReturn"), TEXT("AS_FFSwordDiagonal"),
        TEXT("AS_FFSwordHeavy"), TEXT("AS_FFSwordOverhead")
    };
    enum ESwordClip { Open, Return, Diagonal, Heavy, Overhead };
    constexpr int32 ClipCount = UE_ARRAY_COUNT(ClipNames);
    TArray<FSwordPoseSample> Paths[ClipCount];
    for (int32 ClipIndex = 0; ClipIndex < ClipCount; ++ClipIndex)
    {
        const FString Name = ClipNames[ClipIndex];
        const FString Path = FString::Printf(TEXT("/Game/FracturedFrontier/Combat/%s.%s"), *Name, *Name);
        auto* Clip = LoadObject<UAnimSequence>(nullptr, *Path);
        if (!TestNotNull(Name, Clip)) { return false; }
        if (!TestTrue(Name + TEXT(" has a positive duration"), Clip->GetPlayLength() > 0.)) { return false; }

        auto& Samples = Paths[ClipIndex];
        Samples.Reserve(Steps + 1);
        bool bFinite = true;
        bool bContinuous = true;
        bool bBentElbow = true;
        bool bGripFollowsArc = true;
        double MaxForwardReach = 0.;
        double MaxFootDrift = 0.;
        double MaxTorsoTurn = 0.;
        for (int32 Step = 0; Step <= Steps; ++Step)
        {
            const FSwordPoseSample& Sample = Samples.Add_GetRef(ReadPose(*Clip, static_cast<double>(Step) / Steps));
            for (int32 Joint = 0; Joint < JointCount; ++Joint)
            {
                bFinite &= !Sample.Joints[Joint].ContainsNaN();
                if (Step > 0)
                {
                    const FTransform& Previous = Samples[Step - 1].Joints[Joint];
                    bContinuous &= FVector::Dist(Sample.Joints[Joint].GetTranslation(), Previous.GetTranslation()) < 25.
                        && Sample.Joints[Joint].GetRotation().AngularDistance(Previous.GetRotation()) < 1.0;
                }
            }

            const FSwordPoseSample& Start = Samples[0];
            if (Step >= StepsPerPhase && Step <= 2 * StepsPerPhase)
            {
                // Verify the authored wrist follows the cut even before the visible tip
                // is pinned to the combat sample. Forward is +Y in the mannequin mesh.
                FVector Axis = FVector::UpVector;
                if (ClipIndex == Return) { Axis = -Axis; }
                if (ClipIndex == Diagonal) { Axis = Axis.RotateAngleAxis(35., FVector::RightVector); }
                if (ClipIndex == Overhead) { Axis = FVector::ForwardVector; }
                const double Alpha = static_cast<double>(Step - StepsPerPhase) / StepsPerPhase;
                const FVector Arc = FVector::RightVector.RotateAngleAxis(60. - 120. * Alpha, Axis);
                const FVector Grip = Sample.Rotation(Hand).RotateVector(FVector(-.8, 0., .6));
                bGripFollowsArc &= FVector::DotProduct(Grip, Arc) > .98;
            }
            MaxFootDrift = FMath::Max(MaxFootDrift, FVector::Dist(Sample.Position(LeftFoot), Start.Position(LeftFoot)));
            MaxFootDrift = FMath::Max(MaxFootDrift, FVector::Dist(Sample.Position(RightFoot), Start.Position(RightFoot)));
            MaxTorsoTurn = FMath::Max(MaxTorsoTurn, Sample.Rotation(Spine).AngularDistance(Start.Rotation(Spine)));
            const FVector ShoulderToElbow = Sample.Position(Elbow) - Sample.Position(Shoulder);
            const FVector ElbowToHand = Sample.Position(Hand) - Sample.Position(Elbow);
            const double ArmLength = ShoulderToElbow.Size() + ElbowToHand.Size();
            const FVector ShoulderToHand = ShoulderToElbow + ElbowToHand;
            bBentElbow &= ArmLength > 0. && ShoulderToHand.Size() < .99 * ArmLength;
            if (ArmLength > 0.)
            {
                MaxForwardReach = FMath::Max(MaxForwardReach, ShoulderToHand.Y / ArmLength);
            }
        }
        TestTrue(Name + TEXT(" samples finite joint transforms"), bFinite);
        TestTrue(Name + TEXT(" moves continuously through all three phases"), bContinuous);
        TestTrue(Name + TEXT(" keeps the sword elbow bent"), bBentElbow);
        TestTrue(Name + TEXT(" aligns the grip with the active arc"), bGripFollowsArc);
        TestTrue(FString::Printf(TEXT("%s avoids a straight forward thrust (reach ratio %.2f)"), *Name, MaxForwardReach),
            MaxForwardReach < .92);
        TestTrue(FString::Printf(TEXT("%s keeps the feet planted (drift %.2f cm)"), *Name, MaxFootDrift), MaxFootDrift < 7.);
        TestTrue(FString::Printf(TEXT("%s rotates through the torso (%.2f radians)"), *Name, MaxTorsoTurn), MaxTorsoTurn > .12);
    }

    // Quinn mesh space uses +X to the fighter's left, +Y forward and +Z up.
    const auto ActiveTravel = [&](ESwordClip Clip)
    {
        return Paths[Clip][2 * StepsPerPhase].Position(Hand) - Paths[Clip][StepsPerPhase].Position(Hand);
    };
    const FVector OpenTravel = ActiveTravel(Open);
    const FVector ReturnTravel = ActiveTravel(Return);
    const FVector DiagonalTravel = ActiveTravel(Diagonal);
    const FVector HeavyTravel = ActiveTravel(Heavy);
    const FVector OverheadTravel = ActiveTravel(Overhead);
    TestTrue(TEXT("Opening swing crosses from right to left"), OpenTravel.X > 18.);
    TestTrue(TEXT("Return swing crosses from left to right"), ReturnTravel.X < -18.);
    TestTrue(TEXT("Diagonal swing cuts down from high right to low left"), DiagonalTravel.X > 12. && DiagonalTravel.Z < -12.);
    TestTrue(TEXT("Heavy swing travels laterally more than vertically or forward"),
        FMath::Abs(HeavyTravel.X) > 18. && FMath::Abs(HeavyTravel.X) > FMath::Max(FMath::Abs(HeavyTravel.Z), FMath::Abs(HeavyTravel.Y)));
    TestTrue(TEXT("Overhead swing drops more than it travels laterally"), OverheadTravel.Z < -18.
        && -OverheadTravel.Z > FMath::Abs(OverheadTravel.X));

    for (int32 ClipIndex = Open; ClipIndex < Diagonal; ++ClipIndex)
    {
        const FSwordPoseSample& Finish = Paths[ClipIndex].Last();
        const FSwordPoseSample& Start = Paths[ClipIndex + 1][0];
        for (int32 Joint = 0; Joint < JointCount; ++Joint)
        {
            const FString Label = FString::Printf(TEXT("%s to %s matches %s"), ClipNames[ClipIndex],
                ClipNames[ClipIndex + 1], JointNames[Joint]);
            TestTrue(Label, FVector::Dist(Finish.Joints[Joint].GetTranslation(), Start.Joints[Joint].GetTranslation()) < 2.
                && Finish.Joints[Joint].GetRotation().AngularDistance(Start.Joints[Joint].GetRotation()) < .08);
        }
    }
    return true;
}

#endif
