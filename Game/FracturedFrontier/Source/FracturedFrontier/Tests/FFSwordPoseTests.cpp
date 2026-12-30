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

        double ArmLength() const
        {
            return FVector::Dist(Position(Shoulder), Position(Elbow))
                + FVector::Dist(Position(Elbow), Position(Hand));
        }

        double ArmExtension() const
        {
            const double Length = ArmLength();
            return Length > 0. ? FVector::Dist(Position(Shoulder), Position(Hand)) / Length : 1.;
        }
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
        TEXT("AS_FFSwordLinkedReturn"), TEXT("AS_FFSwordLinkedDiagonal"),
        TEXT("AS_FFSwordHeavy"), TEXT("AS_FFSwordOverhead")
    };
    enum ESwordClip { Open, Return, Diagonal, LinkedReturn, LinkedDiagonal, Heavy, Overhead };
    constexpr int32 ClipCount = UE_ARRAY_COUNT(ClipNames);
    TArray<FSwordPoseSample> Paths[ClipCount];
    for (int32 ClipIndex = 0; ClipIndex < ClipCount; ++ClipIndex)
    {
        const FString Name = ClipNames[ClipIndex];
        const bool bLight = ClipIndex < Heavy;
        const bool bReturn = ClipIndex == Return || ClipIndex == LinkedReturn;
        const bool bDiagonal = ClipIndex == Diagonal || ClipIndex == LinkedDiagonal;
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
        bool bFixedRoot = true;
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
                if (bReturn) { Axis = (-Axis).RotateAngleAxis(48., FVector::RightVector); }
                if (bDiagonal || ClipIndex == Overhead) { Axis = FVector::ForwardVector; }
                const double Alpha = static_cast<double>(Step - StepsPerPhase) / StepsPerPhase;
                double Angle = 60. - 120. * Alpha;
                if (bDiagonal && Alpha > .5)
                {
                    const double Down = 2. * Alpha - 1.;
                    Angle = -Down * (60. - 12. * Down - 12. * Down * Down);
                }
                const FVector Arc = FVector::RightVector.RotateAngleAxis(Angle, Axis);
                const FVector Grip = Sample.Rotation(Hand).RotateVector(FVector(-.8, 0., .6));
                bGripFollowsArc &= FVector::DotProduct(Grip, Arc) > .98;
            }
            MaxFootDrift = FMath::Max(MaxFootDrift, FVector::Dist(Sample.Position(LeftFoot), Start.Position(LeftFoot)));
            MaxFootDrift = FMath::Max(MaxFootDrift, FVector::Dist(Sample.Position(RightFoot), Start.Position(RightFoot)));
            bFixedRoot &= Sample.Position(Root).Equals(Paths[Open][0].Position(Root), .5)
                && Sample.Rotation(Root).AngularDistance(Paths[Open][0].Rotation(Root)) < .02;
            MaxTorsoTurn = FMath::Max(MaxTorsoTurn, Sample.Rotation(Spine).AngularDistance(Start.Rotation(Spine)));
            const double ArmLength = Sample.ArmLength();
            const FVector ShoulderToHand = Sample.Position(Hand) - Sample.Position(Shoulder);
            bBentElbow &= ArmLength > 0. && ShoulderToHand.Size() < (bLight ? .9999 : .99) * ArmLength;
            if (!bLight && ArmLength > 0.)
            {
                MaxForwardReach = FMath::Max(MaxForwardReach, ShoulderToHand.Y / ArmLength);
            }
        }
        TestTrue(Name + TEXT(" samples finite joint transforms"), bFinite);
        TestTrue(Name + TEXT(" moves continuously through all three phases"), bContinuous);
        TestTrue(Name + TEXT(" keeps the sword elbow bent"), bBentElbow);
        TestTrue(Name + TEXT(" aligns the grip with the active arc"), bGripFollowsArc);
        if (bLight)
        {
            TestTrue(Name + TEXT(" keeps the root fixed throughout the combo"), bFixedRoot);
            const int32 MidActive = StepsPerPhase + StepsPerPhase / 2;
            const double Extension = Samples[MidActive].ArmExtension();
            TestTrue(FString::Printf(TEXT("%s nearly extends the sword arm at mid-active (ratio %.4f)"), *Name, Extension),
                Extension >= .97);
            const double DrawExtension = Samples[StepsPerPhase].ArmExtension();
            const double RecoveryExtension = Samples.Last().ArmExtension();
            TestTrue(FString::Printf(TEXT("%s bends the sword arm in the draw and recovery (ratios %.4f and %.4f)"),
                *Name, DrawExtension, RecoveryExtension), FMath::Max(DrawExtension, RecoveryExtension) < Extension - .005);

            const FSwordPoseSample& Before = Samples[MidActive - StepsPerPhase / 8];
            const FSwordPoseSample& After = Samples[MidActive + StepsPerPhase / 8];
            const FVector Travel = After.Position(Hand) - Before.Position(Hand);
            TestTrue(Name + TEXT(" sweeps the hand across the target through mid-active"),
                FMath::Square(Travel.X) + FMath::Square(Travel.Z) > FMath::Square(Travel.Y));
            const FVector Edge = Samples[MidActive].Rotation(Hand).RotateVector(FVector(.6, 0., .8));
            TestTrue(Name + TEXT(" leads with a cutting edge instead of the flat of the blade"),
                FMath::Abs(FVector::DotProduct(Edge, Travel.GetSafeNormal())) > .8);
            const FQuat BeforeWrist = Before.Rotation(Elbow).Inverse() * Before.Rotation(Hand);
            const FQuat AfterWrist = After.Rotation(Elbow).Inverse() * After.Rotation(Hand);
            TestTrue(Name + TEXT(" turns the hand relative to the forearm through mid-active"),
                BeforeWrist.AngularDistance(AfterWrist) > FMath::DegreesToRadians(1.));
        }
        else
        {
            TestTrue(FString::Printf(TEXT("%s avoids a straight forward thrust (reach ratio %.2f)"), *Name, MaxForwardReach),
                MaxForwardReach < .92);
        }
        if (ClipIndex <= Diagonal)
        {
            // Every click can be the last. Step onto the leading foot, transfer
            // weight, then recover the stance before the montage blends to idle.
            const ESwordPoseJoint Lead = ClipIndex == Return ? RightFoot : LeftFoot;
            const ESwordPoseJoint Support = Lead == LeftFoot ? RightFoot : LeftFoot;
            const FSwordPoseSample& Stance = Paths[Open][0];
            double SupportDrift = 0.;
            bool bLifted = false;
            bool bStepped = false;
            for (const FSwordPoseSample& Sample : Samples)
            {
                SupportDrift = FMath::Max(SupportDrift, FVector::Dist(Sample.Position(Support), Stance.Position(Support)));
                const FVector Step = Sample.Position(Lead) - Stance.Position(Lead);
                bLifted |= Step.Z > 5.;
                bStepped |= bLifted && FMath::Abs(Step.Z) < 1. && Step.Y > 12.
                    && Sample.Position(Pelvis).Y > Stance.Position(Pelvis).Y + 6.;
            }
            const FString Plant = FString::Printf(TEXT("%s keeps the support foot planted (drift %.2f cm)"), *Name, SupportDrift);
            AddInfo(Plant);
            TestTrue(Plant, SupportDrift < .5);
            TestTrue(Name + TEXT(" steps forward and transfers weight onto the landing foot"), bStepped);
            TestTrue(Name + TEXT(" recovers the stepping foot before idle"),
                Samples.Last().Position(Lead).Equals(Stance.Position(Lead), 1.));
        }
        else if (!bLight)
        {
            TestTrue(FString::Printf(TEXT("%s keeps the feet planted (drift %.2f cm)"), *Name, MaxFootDrift),
                MaxFootDrift < 7.);
        }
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
    TestTrue(TEXT("Opening swing crosses mostly horizontally from right to left"),
        OpenTravel.X > 18. && OpenTravel.X > FMath::Abs(OpenTravel.Z));
    TestTrue(TEXT("Opening finishes below the middle of the sweep"),
        Paths[Open].Last().Position(Hand).Z < Paths[Open][StepsPerPhase + StepsPerPhase / 2].Position(Hand).Z - 3.);
    TestTrue(TEXT("Return swing rises from low left to high right"), ReturnTravel.X < -18. && ReturnTravel.Z > 12.);
    TestTrue(TEXT("Finisher drops straight down close to the centerline"),
        DiagonalTravel.Z < -40. && FMath::Abs(DiagonalTravel.X) < 12.);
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
