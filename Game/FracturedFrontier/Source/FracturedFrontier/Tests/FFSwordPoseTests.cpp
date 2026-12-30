#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "Combat/FFGuardSequence.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordOpeningGripTest, "FracturedFrontier.Combat.SwordMotion.OpeningGrip",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordOpeningGripTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto* Baseline = LoadObject<UAnimSequence>(nullptr,
        TEXT("/Game/FracturedFrontier/Combat/AS_FFSwordOpen.AS_FFSwordOpen"));
    auto* Candidate = LoadObject<UAnimSequence>(nullptr,
        TEXT("/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordOpen_GripTest.AS_FFSwordOpen_GripTest"));
    if (!TestNotNull(TEXT("Quinn mesh"), Mesh) || !TestNotNull(TEXT("Opening baseline"), Baseline)
        || !TestNotNull(TEXT("Editable opening grip bake"), Candidate)) { return false; }
    TestEqual(TEXT("Phase-mapped animation duration is unchanged"), Candidate->GetPlayLength(), Baseline->GetPlayLength());

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    TArray<FCompactPoseBoneIndex> Indices;
    for (const TCHAR* Name : JointNames)
    {
        const int32 Index = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(Name, Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    const auto Read = [&](const UAnimSequence& Clip, double Fraction)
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
        for (int32 Joint = 0; Joint < JointCount; ++Joint)
        {
            Sample.Joints[Joint] = Body.GetComponentSpaceTransform(Indices[Joint]);
        }
        return Sample;
    };

    double FootDrift = 0., WristDrift = 0., MinGripAgreement = 1., MaxRoll = 0.;
    const FVector Grip(-.8, 0., .6);
    const FVector CuttingEdge(.6, 0., .8);
    for (int32 Step = 0; Step <= 180; ++Step)
    {
        const double Fraction = Step / 180.;
        const FSwordPoseSample A = Read(*Baseline, Fraction);
        const FSwordPoseSample B = Read(*Candidate, Fraction);
        for (ESwordPoseJoint Joint : { Root, Pelvis, LeftFoot, RightFoot })
        {
            FootDrift = FMath::Max(FootDrift, FVector::Dist(A.Position(Joint), B.Position(Joint)));
        }
        WristDrift = FMath::Max(WristDrift, FVector::Dist(A.Position(Hand), B.Position(Hand)));
        MaxRoll = FMath::Max(MaxRoll, A.Rotation(Hand).AngularDistance(B.Rotation(Hand)));
        if (Step >= 60 && Step <= 120)
        {
            MinGripAgreement = FMath::Min(MinGripAgreement, FVector::DotProduct(
                A.Rotation(Hand).RotateVector(Grip), B.Rotation(Hand).RotateVector(Grip)));
        }
        // The recovery can link at .17 of its .32 second window, or after full recovery.
        if (Step == 0 || Step == 152 || Step == 180)
        {
            TestTrue(TEXT("Opening grip rejoins the unchanged combo"),
                A.Rotation(Hand).AngularDistance(B.Rotation(Hand)) < FMath::DegreesToRadians(1.));
        }
    }
    TestTrue(TEXT("Opening grip bake preserves root, pelvis and support motion"), FootDrift < .1);
    TestTrue(TEXT("Opening grip bake preserves wrist trajectory"), WristDrift < .4);
    TestTrue(TEXT("Opening grip bake preserves active blade direction"), MinGripAgreement > .999);
    TestTrue(TEXT("Opening grip bake adds visible wrist roll"), MaxRoll > FMath::DegreesToRadians(25.));
    const FVector Travel = Read(*Candidate, .52).Position(Hand) - Read(*Candidate, .48).Position(Hand);
    TestTrue(TEXT("Opening grip presents a cutting edge at contact"),
        FMath::Abs(FVector::DotProduct(Read(*Candidate, .5).Rotation(Hand).RotateVector(CuttingEdge), Travel.GetSafeNormal())) > .8);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordCarryTest, "FracturedFrontier.Combat.SwordMotion.CenteredCarry",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordCarryTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto Load = [](const TCHAR* Name, bool bCandidate)
    {
        const FString Asset = FString::Printf(TEXT("AS_FFSword%s%s"), Name, bCandidate ? TEXT("_CarryTest") : TEXT(""));
        return LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/FracturedFrontier/Combat/%s%s.%s"),
            bCandidate ? TEXT("Authoring/") : TEXT(""), *Asset, *Asset));
    };
    auto* Open = Load(TEXT("Open"), true);
    auto* Return = Load(TEXT("Return"), true);
    auto* Linked = Load(TEXT("LinkedReturn"), true);
    auto* Baseline = Load(TEXT("Open"), false);
    if (!TestNotNull(TEXT("Quinn"), Mesh) || !TestNotNull(TEXT("Opening carry"), Open)
        || !TestNotNull(TEXT("Late return"), Return) || !TestNotNull(TEXT("Early return"), Linked)
        || !TestNotNull(TEXT("Original opening"), Baseline)) { return false; }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    const FName Names[] = { TEXT("hand_r"), TEXT("foot_l"), TEXT("foot_r"), TEXT("ball_r"), TEXT("pelvis") };
    TArray<FCompactPoseBoneIndex> Indices;
    for (FName Name : Names)
    {
        const int32 Index = Skeleton.FindBoneIndex(Name);
        if (!TestTrue(Name.ToString(), Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    const auto Read = [&](const UAnimSequenceBase& Clip, double Time)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Time));
        FCSPose<FCompactPose> Body;
        Body.InitPose(Pose);
        TArray<FTransform> Sample;
        for (FCompactPoseBoneIndex Index : Indices) { Sample.Add(Body.GetComponentSpaceTransform(Index)); }
        return Sample;
    };
    const FVector Grip(-.8, 0., .6), Palm(0., 1., 0.);
    const auto Start = Read(*Open, 0.);
    const auto Mid = Read(*Open, 56. / 30.);
    const auto OriginalMid = Read(*Baseline, 56. / 30.);
    const auto Early = Read(*Open, 2. + .17 / .32);
    const auto End = Read(*Open, 3.);
    TestTrue(TEXT("Neutral blade points forward and inward"), Start[0].GetRotation().RotateVector(Grip).X > .4
        && Start[0].GetRotation().RotateVector(Grip).Y > .4);
    TestTrue(TEXT("Left step reaches farther than the previous opening"), Mid[1].GetLocation().Y > OriginalMid[1].GetLocation().Y + 7.);
    TestTrue(TEXT("Rear heel releases as weight shifts"), Mid[2].GetLocation().Z > Start[2].GetLocation().Z + 4.);
    TestTrue(TEXT("Rear forefoot stays nearly planted during the heel lift"), FVector::Dist(Mid[3].GetLocation(), Start[3].GetLocation()) < 3.);
    TestTrue(TEXT("Opening recovers palm-down for the early return"), Early[0].GetRotation().RotateVector(Palm).Z < -.7);
    for (const auto& Pair : { TPair<UAnimSequence*, double>(Return, 3.), TPair<UAnimSequence*, double>(Linked, 2. + .17 / .32) })
    {
        const auto From = Read(*Open, Pair.Value);
        const auto To = Read(*Pair.Key, 0.);
        for (int32 Index = 0; Index < From.Num(); ++Index)
        {
            TestTrue(TEXT("Opening and return match at their link"), From[Index].GetLocation().Equals(To[Index].GetLocation(), 1.5)
                && From[Index].GetRotation().AngularDistance(To[Index].GetRotation()) < .08);
        }
        TestTrue(TEXT("Return starts active swing palm-down"), Read(*Pair.Key, 1.)[0].GetRotation().RotateVector(Palm).Z < -.6);
        TestTrue(TEXT("Return preserves the next-cut wrist seam"), Read(*Pair.Key, 3.)[0].GetRotation().AngularDistance(
            Read(*Load(TEXT("Return"), false), 3.)[0].GetRotation()) < .08);
    }
    TestTrue(TEXT("Full opening recovery returns to neutral"), End[0].Equals(Start[0], .01));
    UFFGuardSequence* Carry = UFFGuardSequence::Create(GetTransientPackage(), Open);
    if (!TestNotNull(TEXT("Locomotion carry"), Carry)) { return false; }
    for (float Speed : { 160.f, 600.f })
    {
        Carry->Advance(FVector(Speed, 0., 0.), .2f, true);
        const auto Moving = Read(*Carry, 0.);
        TestTrue(TEXT("Walk and run preserve the carry wrist orientation"),
            Moving[0].GetRotation().AngularDistance(Start[0].GetRotation()) < .02);
        TestTrue(TEXT("Walk and run animate the feet independently"), !Moving[1].GetLocation().Equals(Start[1].GetLocation(), 2.));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordWristContinuityTest, "FracturedFrontier.Combat.SwordMotion.WristContinuity",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordWristContinuityTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto Load = [](const TCHAR* Cut, const TCHAR* Version)
    {
        const FString Name = FString::Printf(TEXT("AS_FFSword%s_%sTest"), Cut, Version);
        return LoadObject<UAnimSequence>(nullptr,
            *FString::Printf(TEXT("/Game/FracturedFrontier/Combat/Authoring/%s.%s"), *Name, *Name));
    };
    auto* Opening = Load(TEXT("Open"), TEXT("Wrist"));
    auto* Return = Load(TEXT("Return"), TEXT("Wrist"));
    auto* Linked = Load(TEXT("LinkedReturn"), TEXT("Wrist"));
    auto* OldOpening = Load(TEXT("Open"), TEXT("Carry"));
    auto* OldReturn = Load(TEXT("Return"), TEXT("Carry"));
    auto* OldLinked = Load(TEXT("LinkedReturn"), TEXT("Carry"));
    if (!TestNotNull(TEXT("Quinn"), Mesh) || !TestNotNull(TEXT("New opening"), Opening)
        || !TestNotNull(TEXT("New return"), Return) || !TestNotNull(TEXT("New linked return"), Linked)
        || !TestNotNull(TEXT("Previous opening"), OldOpening) || !TestNotNull(TEXT("Previous return"), OldReturn)
        || !TestNotNull(TEXT("Previous linked return"), OldLinked)) { return false; }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    enum EJoint { Wrist, Forearm, RootBone, Hips, LeftShoe, RightShoe, ShoulderBone, RearToe, Count };
    const TCHAR* Names[Count] = { TEXT("hand_r"), TEXT("lowerarm_r"), TEXT("root"), TEXT("pelvis"),
        TEXT("foot_l"), TEXT("foot_r"), TEXT("upperarm_r"), TEXT("ball_r") };
    TArray<FCompactPoseBoneIndex> Indices;
    for (const TCHAR* Name : Names)
    {
        const int32 Index = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(Name, Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    auto Read = [&](const UAnimSequenceBase& Clip, double Time)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Time));
        FCSPose<FCompactPose> Body;
        Body.InitPose(Pose);
        TArray<FTransform> Sample;
        for (FCompactPoseBoneIndex Index : Indices) { Sample.Add(Body.GetComponentSpaceTransform(Index)); }
        return Sample;
    };
    const FVector PalmNormal(0., 1., 0.), AlongHand(-1., 0., 0.), Grip(-.8, 0., .6);
    auto Bend = [&](const TArray<FTransform>& P)
    {
        const FVector H = P[Wrist].GetRotation().RotateVector(AlongHand);
        const FVector F = P[Forearm].GetRotation().RotateVector(AlongHand);
        return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(H, F), -1., 1.)));
    };
    const auto Neutral = Read(*Opening, 0.);
    const auto OldNeutral = Read(*OldOpening, 0.);
    AddInfo(FString::Printf(TEXT("Neutral hand/forearm bend: %.2f degrees (previously %.2f)"), Bend(Neutral), Bend(OldNeutral)));
    TestTrue(TEXT("Neutral palm faces inward in Quinn coordinates"), Neutral[Wrist].GetRotation().RotateVector(PalmNormal).X > .6);
    TestTrue(TEXT("Relaxed neutral wrist is aligned with its forearm"), Bend(Neutral) < 20. && Bend(OldNeutral) - Bend(Neutral) > 45.);
    TestTrue(TEXT("Neutral sword stays centered"), FVector::DotProduct(Neutral[Wrist].GetRotation().RotateVector(Grip),
        OldNeutral[Wrist].GetRotation().RotateVector(Grip)) > .999);

    // Measure roll while transporting the previous palm along the moving blade
    // axis. Endpoints alone cannot distinguish the wrong-way full wrist turn.
    double TotalRoll = 0., MinRoll = 100.;
    for (int32 Frame = 60; Frame < 76; ++Frame)
    {
        const FQuat A = Read(*Opening, Frame / 30.)[Wrist].GetRotation();
        const FQuat B = Read(*Opening, (Frame + 1) / 30.)[Wrist].GetRotation();
        const FVector OldAxis = A.RotateVector(Grip), NewAxis = B.RotateVector(Grip);
        const FVector PreviousPalm = FQuat::FindBetweenNormals(OldAxis, NewAxis).RotateVector(A.RotateVector(PalmNormal));
        const FVector NextPalm = B.RotateVector(PalmNormal);
        const double Roll = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(NewAxis,
            FVector::CrossProduct(PreviousPalm, NextPalm)), FVector::DotProduct(PreviousPalm, NextPalm)));
        TotalRoll += Roll;
        MinRoll = FMath::Min(MinRoll, Roll);
    }
    AddInfo(FString::Printf(TEXT("Follow-through roll: %.2f degrees, minimum key step %.2f degrees"), TotalRoll, MinRoll));
    TestTrue(TEXT("Follow-through takes the corrected single-direction palm-down path"), TotalRoll > 90. && TotalRoll < 165. && MinRoll > -.5);
    const auto Prepare = Read(*Opening, 76. / 30.);
    TestTrue(TEXT("Opening hand reaches palm-down without excessive bend"),
        Prepare[Wrist].GetRotation().RotateVector(PalmNormal).Z < -.85 && Bend(Prepare) < 25.);

    const UAnimSequence* Clips[] = { Opening, Return, Linked };
    const UAnimSequence* Previous[] = { OldOpening, OldReturn, OldLinked };
    for (int32 Cut = 0; Cut < 3; ++Cut)
    {
        TestEqual(TEXT("Phase mapping remains three seconds"), Clips[Cut]->GetPlayLength(), Previous[Cut]->GetPlayLength());
        double MaxSupportDrift = 0., MaxWristDrift = 0., MinGripAgreement = 1.;
        for (int32 Frame = 0; Frame <= 90; ++Frame)
        {
            const auto A = Read(*Clips[Cut], Frame / 30.);
            const auto B = Read(*Previous[Cut], Frame / 30.);
            for (EJoint Joint : { RootBone, Hips, LeftShoe, RightShoe, ShoulderBone, RearToe })
            {
                MaxSupportDrift = FMath::Max(MaxSupportDrift, FVector::Dist(A[Joint].GetLocation(), B[Joint].GetLocation()));
            }
            MaxWristDrift = FMath::Max(MaxWristDrift, FVector::Dist(A[Wrist].GetLocation(), B[Wrist].GetLocation()));
            if (Frame >= 30 && Frame <= 60)
            {
                MinGripAgreement = FMath::Min(MinGripAgreement, FVector::DotProduct(A[Wrist].GetRotation().RotateVector(Grip),
                    B[Wrist].GetRotation().RotateVector(Grip)));
            }
        }
        TestTrue(TEXT("Approved footwork, torso and wrist path remain stationary relative to previous animation"),
            MaxSupportDrift < .1 && MaxWristDrift < .1);
        TestTrue(TEXT("Active blade direction stays unchanged"), MinGripAgreement > .999);
        if (Cut > 0)
        {
            const auto Start = Read(*Clips[Cut], 0.);
            const auto Seam = Read(*Opening, Cut == 1 ? 3. : 2. + .17 / .32);
            TestTrue(TEXT("The wrist matches the selected handoff"), Start[Wrist].GetLocation().Equals(Seam[Wrist].GetLocation(), 1.5)
                && Start[Wrist].GetRotation().AngularDistance(Seam[Wrist].GetRotation()) < .08);
            const auto Draw = Read(*Clips[Cut], 12. / 30.);
            TestTrue(TEXT("Early return preparation is palm down and wrist relaxed"),
                Draw[Wrist].GetRotation().RotateVector(PalmNormal).Z < -.7 && Bend(Draw) < 30.);
            TestTrue(TEXT("Return unloads the wrist before contact"), Bend(Read(*Clips[Cut], 1.5)) < 30.);
            TestTrue(TEXT("Third attack seam remains unchanged"), Read(*Clips[Cut], 3.)[Wrist].GetRotation().AngularDistance(
                Read(*Previous[Cut], 3.)[Wrist].GetRotation()) < .02);
        }
    }
    UFFGuardSequence* Carry = UFFGuardSequence::Create(GetTransientPackage(), Opening);
    if (!TestNotNull(TEXT("Updated locomotion carry"), Carry)) { return false; }
    for (float Speed : { 160.f, 600.f })
    {
        Carry->Advance(FVector(Speed, 0., 0.), .2f, true);
        const auto Moving = Read(*Carry, 0.);
        TestTrue(TEXT("Walking and running carry the corrected wrist"),
            Moving[Wrist].GetRotation().AngularDistance(Neutral[Wrist].GetRotation()) < .02 && Bend(Moving) < 20.);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordRisingHandoffTest, "FracturedFrontier.Combat.SwordMotion.RisingHandoff",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordRisingHandoffTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto Load = [](const TCHAR* Name, bool bAuthoring = true)
    {
        return LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/FracturedFrontier/Combat/%s%s.%s"),
            bAuthoring ? TEXT("Authoring/") : TEXT(""), Name, Name));
    };
    auto* Return = Load(TEXT("AS_FFSwordReturn_RiseTest"));
    auto* Linked = Load(TEXT("AS_FFSwordLinkedReturn_RiseTest"));
    auto* OldReturn = Load(TEXT("AS_FFSwordReturn_WristTest"));
    auto* OldLinked = Load(TEXT("AS_FFSwordLinkedReturn_WristTest"));
    auto* Third = Load(TEXT("AS_FFSwordLinkedDiagonal_RiseLinkTest"));
    auto* OldThird = Load(TEXT("AS_FFSwordLinkedDiagonal"), false);
    if (!TestNotNull(TEXT("Quinn"), Mesh) || !TestNotNull(TEXT("Rising return"), Return)
        || !TestNotNull(TEXT("Rising linked return"), Linked) || !TestNotNull(TEXT("Previous return"), OldReturn)
        || !TestNotNull(TEXT("Previous linked return"), OldLinked) || !TestNotNull(TEXT("Third link"), Third)
        || !TestNotNull(TEXT("Original third"), OldThird)) { return false; }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    enum EJoint { Wrist, Shoulder, RootBone, Hips, LeftFoot, RightFoot, RearToe, Spine, Count };
    const TCHAR* Names[Count] = { TEXT("hand_r"), TEXT("upperarm_r"), TEXT("root"), TEXT("pelvis"),
        TEXT("foot_l"), TEXT("foot_r"), TEXT("ball_r"), TEXT("spine_03") };
    TArray<FCompactPoseBoneIndex> Indices;
    for (const TCHAR* Name : Names)
    {
        const int32 Index = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(Name, Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    auto Read = [&](const UAnimSequenceBase& Clip, double Time)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Time));
        FCSPose<FCompactPose> Body;
        Body.InitPose(Pose);
        TArray<FTransform> Sample;
        for (FCompactPoseBoneIndex Index : Indices) { Sample.Add(Body.GetComponentSpaceTransform(Index)); }
        return Sample;
    };
    const FVector Grip(-.8, 0., .6);
    auto Height = [](const TArray<FTransform>& P) { return P[Wrist].GetLocation().Z - P[Shoulder].GetLocation().Z; };
    auto Up = [&](const TArray<FTransform>& P) { return P[Wrist].GetRotation().RotateVector(Grip).Z; };
    auto Same = [](const FTransform& A, const FTransform& B, double Position, double Angle)
    {
        return FVector::Dist(A.GetLocation(), B.GetLocation()) < Position && A.GetRotation().AngularDistance(B.GetRotation()) < Angle;
    };
    const double SeamTime = 2. + .17 / .32;
    for (const auto& Pair : { TPair<UAnimSequence*, UAnimSequence*>(Return, OldReturn),
        TPair<UAnimSequence*, UAnimSequence*>(Linked, OldLinked) })
    {
        TestEqual(TEXT("Return timing unchanged"), Pair.Key->GetPlayLength(), Pair.Value->GetPlayLength());
        bool bFeetUnchanged = true, bActiveUnchanged = true;
        for (int32 Frame = 0; Frame <= 90; ++Frame)
        {
            const auto A = Read(*Pair.Key, Frame / 30.);
            const auto B = Read(*Pair.Value, Frame / 30.);
            for (EJoint Joint : { RootBone, Hips, LeftFoot, RightFoot, RearToe })
            {
                bFeetUnchanged &= Same(A[Joint], B[Joint], .15, .02);
            }
            if (Frame <= 60)
            {
                for (int32 Joint = 0; Joint < Count; ++Joint)
                {
                    bActiveUnchanged &= Same(A[Joint], B[Joint], .15, .02);
                }
            }
        }
        TestTrue(TEXT("Return preserves root, pelvis and footwork"), bFeetUnchanged);
        TestTrue(TEXT("Return preserves opening seam and active strike"), bActiveUnchanged);
        const auto NewSeam = Read(*Pair.Key, SeamTime);
        const auto OldSeam = Read(*Pair.Value, SeamTime);
        AddInfo(FString::Printf(TEXT("Second swing early link: hand %.2f cm above shoulder, blade up %.3f (previous height %.2f)"),
            Height(NewSeam), Up(NewSeam), Height(OldSeam)));
        TestTrue(TEXT("The next strike can start from an elevated blade"), Height(NewSeam) > 34. && Up(NewSeam) > .96
            && Height(NewSeam) > Height(OldSeam) + 8.);
        TestTrue(TEXT("The follow-through rises by frame 72"), Height(Read(*Pair.Key, 72. / 30.)) > 34.);
        TestTrue(TEXT("Full recovery preserves the previous delayed seam"), Same(Read(*Pair.Key, 3.)[Wrist], Read(*Pair.Value, 3.)[Wrist], .15, .02));
    }
    const auto From = Read(*Linked, SeamTime);
    const auto To = Read(*Third, 0.);
    TestTrue(TEXT("Early second-to-third handoff has no wrist snap"), Same(From[Wrist], To[Wrist], 1.5, .08));
    for (int32 Frame = 0; Frame <= 20; ++Frame)
    {
        const auto P = Read(*Third, Frame / 30.);
        TestTrue(TEXT("Third entry retains overhead chamber"), Height(P) > 34. && Up(P) > .9);
    }
    bool bDownstrokeUnchanged = true;
    for (int32 Frame = 20; Frame <= 90; ++Frame)
    {
        const auto A = Read(*Third, Frame / 30.), B = Read(*OldThird, Frame / 30.);
        for (int32 Joint = 0; Joint < Count; ++Joint) { bDownstrokeUnchanged &= Same(A[Joint], B[Joint], .15, .02); }
    }
    TestTrue(TEXT("Third attack downstroke remains unchanged"), bDownstrokeUnchanged);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordCoordinatedReturnTest, "FracturedFrontier.Combat.SwordMotion.CoordinatedReturn",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordCoordinatedReturnTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto Load = [](const TCHAR* Name)
    {
        return LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/FracturedFrontier/Combat/Authoring/%s.%s"), Name, Name));
    };
    auto* Opening = Load(TEXT("AS_FFSwordOpen_WristTest"));
    auto* Return = Load(TEXT("AS_FFSwordReturn_CoordinatedTest"));
    auto* Linked = Load(TEXT("AS_FFSwordLinkedReturn_CoordinatedTest"));
    auto* Third = Load(TEXT("AS_FFSwordDiagonal_EdgeReadyTest"));
    auto* LinkedThird = Load(TEXT("AS_FFSwordLinkedDiagonal_EdgeReadyTest"));
    auto* OldReturn = Load(TEXT("AS_FFSwordReturn_RiseTest"));
    auto* OldLinked = Load(TEXT("AS_FFSwordLinkedReturn_RiseTest"));
    if (!TestNotNull(TEXT("Quinn"), Mesh) || !TestNotNull(TEXT("Locked opening"), Opening)
        || !TestNotNull(TEXT("Return"), Return) || !TestNotNull(TEXT("Linked return"), Linked)
        || !TestNotNull(TEXT("Third"), Third) || !TestNotNull(TEXT("Linked third"), LinkedThird)
        || !TestNotNull(TEXT("Previous return"), OldReturn) || !TestNotNull(TEXT("Previous linked return"), OldLinked)) { return false; }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    enum EJoint { Wrist, Shoulder, RootBone, Hips, LeftFoot, RightFoot, Count };
    const TCHAR* Names[Count] = { TEXT("hand_r"), TEXT("upperarm_r"), TEXT("root"), TEXT("pelvis"), TEXT("foot_l"), TEXT("foot_r") };
    TArray<FCompactPoseBoneIndex> Indices;
    for (const TCHAR* Name : Names)
    {
        const int32 Index = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(Name, Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    auto Read = [&](const UAnimSequenceBase& Clip, double Time)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Time));
        FCSPose<FCompactPose> Body;
        Body.InitPose(Pose);
        TArray<FTransform> Sample;
        for (FCompactPoseBoneIndex Index : Indices) { Sample.Add(Body.GetComponentSpaceTransform(Index)); }
        return Sample;
    };
    const FVector Grip(-.8, 0., .6), Palm(0., 1., 0.);
    const double Early = 2. + .17 / .32;
    const UAnimSequence* Returns[] = { Return, Linked };
    const UAnimSequence* Baselines[] = { OldReturn, OldLinked };
    const UAnimSequence* Thirds[] = { Third, LinkedThird };
    for (int32 Cut = 0; Cut < 2; ++Cut)
    {
        const auto Start = Read(*Returns[Cut], 0.);
        const auto OpeningEnd = Read(*Opening, Cut == 0 ? 3. : Early);
        TestEqual(TEXT("Return phase duration is unchanged"), Returns[Cut]->GetPlayLength(), Baselines[Cut]->GetPlayLength());
        for (int32 Joint = 0; Joint < Count; ++Joint)
        {
            TestTrue(TEXT("The approved opening still connects to the new return"),
                Start[Joint].GetLocation().Equals(OpeningEnd[Joint].GetLocation(), 1.5)
                && Start[Joint].GetRotation().AngularDistance(OpeningEnd[Joint].GetRotation()) < .08);
        }
        const auto Plant = Read(*Returns[Cut], 48. / 30.);
        double MaxLeft = 0., MaxRightAfter = 0., Lift = 0., EarlyRoll = 0., LateRoll = 0., MinBladeAgreement = 1.;
        FQuat Previous = Start[Wrist].GetRotation();
        for (int32 Frame = 1; Frame <= 90; ++Frame)
        {
            const auto P = Read(*Returns[Cut], Frame / 30.);
            MaxLeft = FMath::Max(MaxLeft, FVector::Dist(P[LeftFoot].GetLocation(), Start[LeftFoot].GetLocation()));
            if (Frame >= 48) { MaxRightAfter = FMath::Max(MaxRightAfter, FVector::Dist(P[RightFoot].GetLocation(), Plant[RightFoot].GetLocation())); }
            Lift = FMath::Max(Lift, P[RightFoot].GetLocation().Z - Start[RightFoot].GetLocation().Z);
            const FQuat H = P[Wrist].GetRotation();
            const FVector OldAxis = Previous.RotateVector(Grip), NewAxis = H.RotateVector(Grip);
            const FVector Transported = FQuat::FindBetweenNormals(OldAxis, NewAxis).RotateVector(Previous.RotateVector(Palm));
            const FVector NewPalm = H.RotateVector(Palm);
            const double Delta = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(NewAxis,
                FVector::CrossProduct(Transported, NewPalm)), FVector::DotProduct(Transported, NewPalm)));
            if (Frame <= 72) { EarlyRoll = FMath::Max(EarlyRoll, FMath::Abs(Delta)); }
            else { LateRoll = FMath::Max(LateRoll, FMath::Abs(Delta)); }
            MinBladeAgreement = FMath::Min(MinBladeAgreement, FVector::DotProduct(NewAxis,
                Read(*Baselines[Cut], Frame / 30.)[Wrist].GetRotation().RotateVector(Grip)));
            Previous = H;
        }
        const double Travel = FVector::Dist(Plant[RightFoot].GetLocation(), Start[RightFoot].GetLocation());
        AddInfo(FString::Printf(TEXT("Left planted drift %.3f cm; right step %.2f cm, lift %.2f cm, land drift %.3f cm; early/late roll %.2f/%.2f degrees per key"),
            MaxLeft, Travel, Lift, MaxRightAfter, EarlyRoll, LateRoll));
        TestTrue(TEXT("One right step with stationary left support and no second shuffle"), MaxLeft < 1.5 && MaxRightAfter < 1.5
            && Travel > 17. && Travel < 40. && Lift > 4. && Lift < 12.);
        TestTrue(TEXT("No axial grip roll before the high chamber"), EarlyRoll < 1.5);
        TestTrue(TEXT("Late grip rotation is smooth and deliberate"), LateRoll > 1. && LateRoll < 12.);
        TestTrue(TEXT("The authored blade direction is retained"), MinBladeAgreement > .995);
        const auto Seam = Read(*Returns[Cut], Cut == 0 ? 3. : Early);
        const auto ThirdStart = Read(*Thirds[Cut], 0.);
        TestTrue(TEXT("Second ends in high chamber"), Seam[Wrist].GetLocation().Z > Seam[Shoulder].GetLocation().Z + 34.
            && Seam[Wrist].GetRotation().RotateVector(Grip).Z > .96);
        for (int32 Joint = 0; Joint < Count; ++Joint)
        {
            TestTrue(TEXT("Third inherits the coordinated stance and grip"), Seam[Joint].GetLocation().Equals(ThirdStart[Joint].GetLocation(), 1.5)
                && Seam[Joint].GetRotation().AngularDistance(ThirdStart[Joint].GetRotation()) < .08);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordEdgeReadyDownstrokeTest, "FracturedFrontier.Combat.SwordMotion.EdgeReadyDownstroke",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordEdgeReadyDownstrokeTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto Load = [](const TCHAR* Name, bool bAuthoring = true)
    {
        return LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/FracturedFrontier/Combat/%s%s.%s"),
            bAuthoring ? TEXT("Authoring/") : TEXT(""), Name, Name));
    };
    auto* Reference = Load(TEXT("AS_FFSwordOpen"), false);
    auto* Delayed = Load(TEXT("AS_FFSwordDiagonal_EdgeReadyTest"));
    auto* Linked = Load(TEXT("AS_FFSwordLinkedDiagonal_EdgeReadyTest"));
    auto* PreviousDelayed = Load(TEXT("AS_FFSwordDiagonal_InwardAlignedTest"));
    auto* PreviousLinked = Load(TEXT("AS_FFSwordLinkedDiagonal_InwardAlignedTest"));
    if (!TestNotNull(TEXT("Quinn"), Mesh) || !TestNotNull(TEXT("Sword reference"), Reference)
        || !TestNotNull(TEXT("Edge-ready delayed third"), Delayed) || !TestNotNull(TEXT("Edge-ready linked third"), Linked)
        || !TestNotNull(TEXT("Previous delayed third"), PreviousDelayed)
        || !TestNotNull(TEXT("Previous linked third"), PreviousLinked)) { return false; }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    enum EJoint { Wrist, Middle, Shoulder, Elbow, RootBone, Hips, LeftFoot, RightFoot, Count };
    const TCHAR* Names[Count] = { TEXT("hand_r"), TEXT("middle_01_r"), TEXT("upperarm_r"), TEXT("lowerarm_r"),
        TEXT("root"), TEXT("pelvis"), TEXT("foot_l"), TEXT("foot_r") };
    TArray<FCompactPoseBoneIndex> Indices;
    for (const TCHAR* Name : Names)
    {
        const int32 Index = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(Name, Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    auto Read = [&](const UAnimSequenceBase& Clip, double Time)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Time));
        FCSPose<FCompactPose> Body;
        Body.InitPose(Pose);
        TArray<FTransform> Sample;
        for (FCompactPoseBoneIndex Index : Indices) { Sample.Add(Body.GetComponentSpaceTransform(Index)); }
        return Sample;
    };
    const FVector Grip(-.8, 0., .6), Edge(.6, 0., .8), Palm(0., 1., 0.);
    const auto ReferencePose = Read(*Reference, 0.);
    const FVector GripOffset = ReferencePose[Wrist].GetRotation().UnrotateVector(
        .57 * (ReferencePose[Middle].GetLocation() - ReferencePose[Wrist].GetLocation()));
    // Match the fixed-length review sword. The combat system still owns live hit geometry.
    constexpr double ReferenceTipDistance = 125.;
    for (const auto& Pair : { TPair<UAnimSequence*, UAnimSequence*>(Delayed, PreviousDelayed),
        TPair<UAnimSequence*, UAnimSequence*>(Linked, PreviousLinked) })
    {
        TestEqual(TEXT("Downstroke duration is unchanged"), Pair.Key->GetPlayLength(), Pair.Value->GetPlayLength());
        TArray<FVector> Tips;
        TArray<FQuat> Hands;
        double MaxSupportDrift = 0., MaxWristDrift = 0., MinBladeAgreement = 1., MaxBend = 0.;
        double DrawRoll = 0., MaxOutwardDraw = 0., MaxActiveRoll = 0.;
        for (int32 Frame = 0; Frame <= 90; ++Frame)
        {
            const auto Current = Read(*Pair.Key, Frame / 30.);
            const auto Previous = Read(*Pair.Value, Frame / 30.);
            for (EJoint Joint : { RootBone, Hips, Shoulder, LeftFoot, RightFoot })
            {
                MaxSupportDrift = FMath::Max(MaxSupportDrift, FVector::Dist(Current[Joint].GetLocation(), Previous[Joint].GetLocation()));
            }
            const FQuat Hand = Current[Wrist].GetRotation();
            const FVector Axis = Hand.RotateVector(Grip);
            MaxWristDrift = FMath::Max(MaxWristDrift, FVector::Dist(Current[Wrist].GetLocation(), Previous[Wrist].GetLocation()));
            MinBladeAgreement = FMath::Min(MinBladeAgreement, FVector::DotProduct(Axis, Previous[Wrist].GetRotation().RotateVector(Grip)));
            const FVector Forearm = (Current[Wrist].GetLocation() - Current[Elbow].GetLocation()).GetSafeNormal();
            MaxBend = FMath::Max(MaxBend, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
                FVector::DotProduct(Forearm, Hand.RotateVector(FVector(-1., 0., 0.))), -1., 1.))));
            Tips.Add(Current[Wrist].GetLocation() + Hand.RotateVector(GripOffset) + Axis * ReferenceTipDistance);
            if (Frame > 0)
            {
                const FQuat Before = Hands.Last();
                const FVector Transported = FQuat::FindBetweenNormals(Before.RotateVector(Grip), Axis).RotateVector(Before.RotateVector(Palm));
                const FVector CurrentPalm = Hand.RotateVector(Palm);
                const double Roll = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Axis,
                    FVector::CrossProduct(Transported, CurrentPalm)), FVector::DotProduct(Transported, CurrentPalm)));
                if (Frame <= 28)
                {
                    DrawRoll += Roll;
                    MaxOutwardDraw = FMath::Max(MaxOutwardDraw, Roll);
                }
                else if (Frame <= 60) { MaxActiveRoll = FMath::Max(MaxActiveRoll, FMath::Abs(Roll)); }
            }
            Hands.Add(Hand);
            if (Frame == 0 || Frame >= 78)
            {
                for (int32 Joint = 0; Joint < Count; ++Joint)
                {
                    TestTrue(TEXT("Third strike preserves the inherited entry and settled recovery"),
                        Current[Joint].GetLocation().Equals(Previous[Joint].GetLocation(), .1)
                        && Current[Joint].GetRotation().AngularDistance(Previous[Joint].GetRotation()) < .02);
                }
            }
        }
        double MinEdgeAlignment = 1.;
        for (int32 Frame = 28; Frame <= 60; ++Frame)
        {
            const FVector Axis = Hands[Frame].RotateVector(Grip);
            const FVector Travel = FVector::VectorPlaneProject(Tips[Frame + 1] - Tips[Frame - 1], Axis).GetSafeNormal();
            const double Alignment = FMath::Abs(FVector::DotProduct(Hands[Frame].RotateVector(Edge), Travel));
            MinEdgeAlignment = FMath::Min(MinEdgeAlignment, Alignment);
        }
        AddInfo(FString::Printf(TEXT("%s edge agreement %.5f; draw roll %.2f degrees; active roll %.3f degrees/key; bend %.2f degrees"),
            *Pair.Key->GetName(), MinEdgeAlignment, DrawRoll, MaxActiveRoll, MaxBend));
        TestTrue(TEXT("The cutting edge is ready before active entry and remains aligned through contact"), MinEdgeAlignment > .98);
        TestTrue(TEXT("Prepare the grip inward before the descent, with no later axial roll"),
            DrawRoll < -15. && MaxOutwardDraw < .2 && MaxActiveRoll < .25);
        TestTrue(TEXT("Preserve the approved wrist trajectory, body and blade direction"),
            MaxSupportDrift < .02 && MaxWristDrift < .1 && MinBladeAgreement > .999);
        TestTrue(TEXT("No excessive wrist bend"), MaxBend < 60.);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordHeavyThrustPoseTest, "FracturedFrontier.Combat.SwordMotion.HeavyThrust",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordHeavyThrustPoseTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto* Clip = LoadObject<UAnimSequence>(nullptr,
        TEXT("/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordHeavy_ThrustV5.AS_FFSwordHeavy_ThrustV5"));
    auto* Carry = LoadObject<UAnimSequence>(nullptr,
        TEXT("/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordOpen_WristTest.AS_FFSwordOpen_WristTest"));
    if (!TestNotNull(TEXT("Quinn"), Mesh) || !TestNotNull(TEXT("Approved heavy thrust"), Clip)
        || !TestNotNull(TEXT("Approved carry"), Carry)) { return false; }
    TestEqual(TEXT("Heavy still uses three normalized display seconds"), Clip->GetPlayLength(), Carry->GetPlayLength());
    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    TArray<FCompactPoseBoneIndex> Indices;
    for (const TCHAR* Name : JointNames)
    {
        const int32 Index = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(Name, Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    for (const TCHAR* Name : { TEXT("thigh_l"), TEXT("calf_l"), TEXT("ball_l") })
    {
        const int32 Index = Skeleton.FindBoneIndex(FName(Name));
        if (!TestTrue(Name, Index != INDEX_NONE)) { return false; }
        Indices.Add(Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)));
    }
    struct FThrustSample : FSwordPoseSample
    {
        FVector LeadHip, LeadKnee, LeadBall;
    };
    auto Read = [&](const UAnimSequence& Sequence, const double Time)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Sequence.GetAnimationPose(Data, FAnimExtractContext(Time));
        FCSPose<FCompactPose> Body;
        Body.InitPose(Pose);
        FThrustSample Sample;
        for (int32 Index = 0; Index < JointCount; ++Index)
        {
            Sample.Joints[Index] = Body.GetComponentSpaceTransform(Indices[Index]);
        }
        Sample.LeadHip = Body.GetComponentSpaceTransform(Indices[JointCount]).GetLocation();
        Sample.LeadKnee = Body.GetComponentSpaceTransform(Indices[JointCount + 1]).GetLocation();
        Sample.LeadBall = Body.GetComponentSpaceTransform(Indices[JointCount + 2]).GetLocation();
        return Sample;
    };
    const auto Neutral = Read(*Carry, 0.);
    const auto Planted = Read(*Clip, 39. / 30.);
    const FVector Grip(-.8, 0., .6), Palm(0., 1., 0.), HandAxis(-1., 0., 0.);
    const FVector ForwardThrust = FVector(.14, .99, .015).GetSafeNormal();
    const FVector ShoeForward = FVector::VectorPlaneProject(Neutral.LeadBall - Neutral.Position(LeftFoot), FVector::UpVector).GetSafeNormal();
    TArray<FVector> TipPath;
    double MaxSupportDrift = 0., MaxExtension = 0., MaxWristBend = 0., MinAlignment = 1., MaxRoll = 0.;
    double MinKneeAgreement = 1., MaxKneeTurn = 0., MaxKneeTravel = 0., MinKneeFlexion = 180.;
    FVector PreviousPole = FVector::ZeroVector, PreviousKnee = FVector::ZeroVector;
    FQuat PreviousHand = FQuat::Identity;
    for (int32 Frame = 0; Frame <= 90; ++Frame)
    {
        const auto Sample = Read(*Clip, Frame / 30.);
        TestTrue(TEXT("Heavy thrust has no root motion"), Sample.Position(Root).Equals(Neutral.Position(Root), .01));
        if (Frame == 0 || Frame == 90)
        {
            for (int32 Joint = 0; Joint < JointCount; ++Joint)
            {
                TestTrue(TEXT("Heavy enters and leaves the approved carry"), Sample.Joints[Joint].Equals(Neutral.Joints[Joint], .01));
            }
        }
        if (Frame >= 39 && Frame <= 72)
        {
            MaxSupportDrift = FMath::Max(MaxSupportDrift, FVector::Dist(Sample.Position(LeftFoot), Planted.Position(LeftFoot)));
        }
        // Keep the bending plane aligned to the lead shoe, even when the
        // turning pelvis brings the hip/ankle line near a straight leg.
        const FVector LegAxis = (Sample.Position(LeftFoot) - Sample.LeadHip).GetSafeNormal();
        const FVector KneePole = FVector::VectorPlaneProject(Sample.LeadKnee - Sample.LeadHip, LegAxis).GetSafeNormal();
        const FVector DesiredPole = FVector::VectorPlaneProject(ShoeForward, LegAxis).GetSafeNormal();
        MinKneeAgreement = FMath::Min(MinKneeAgreement, FVector::DotProduct(KneePole, DesiredPole));
        const FVector Thigh = (Sample.LeadKnee - Sample.LeadHip).GetSafeNormal();
        const FVector Shin = (Sample.Position(LeftFoot) - Sample.LeadKnee).GetSafeNormal();
        MinKneeFlexion = FMath::Min(MinKneeFlexion, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
            FVector::DotProduct(Thigh, Shin), -1., 1.))));
        if (Frame > 0)
        {
            MaxKneeTurn = FMath::Max(MaxKneeTurn, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
                FVector::DotProduct(PreviousPole, KneePole), -1., 1.))));
            MaxKneeTravel = FMath::Max(MaxKneeTravel, FVector::Dist(PreviousKnee, Sample.LeadKnee));
        }
        PreviousPole = KneePole;
        PreviousKnee = Sample.LeadKnee;
        const FQuat Rotation = Sample.Rotation(Hand);
        const FVector Forearm = (Sample.Position(Hand) - Sample.Position(Elbow)).GetSafeNormal();
        MaxWristBend = FMath::Max(MaxWristBend, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
            FVector::DotProduct(Forearm, Rotation.RotateVector(HandAxis)), -1., 1.))));
        if (Frame >= 30 && Frame <= 60)
        {
            const FVector Axis = Rotation.RotateVector(Grip);
            TipPath.Add(Sample.Position(Hand) + 125. * Axis);
            MinAlignment = FMath::Min(MinAlignment, FVector::DotProduct(Axis, ForwardThrust));
            MaxExtension = FMath::Max(MaxExtension, Sample.ArmExtension());
            if (Frame > 30)
            {
                const FQuat Transport = FQuat::FindBetweenNormals(PreviousHand.RotateVector(Grip), Axis) * PreviousHand;
                MaxRoll = FMath::Max(MaxRoll, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
                    FVector::DotProduct(Transport.RotateVector(Palm), Rotation.RotateVector(Palm)), -1., 1.))));
            }
        }
        PreviousHand = Rotation;
    }
    double MaxLateralTravel = 0.;
    for (const FVector& Tip : TipPath)
    {
        MaxLateralTravel = FMath::Max(MaxLateralTravel, FVector::VectorPlaneProject(Tip - TipPath[0], ForwardThrust).Size());
    }
    const double Advance = FVector::DotProduct(TipPath.Last() - TipPath[0], ForwardThrust);
    const double Step = Planted.Position(LeftFoot).Y - Neutral.Position(LeftFoot).Y;
    AddInfo(FString::Printf(TEXT("V5 thrust: %.2f cm advance, %.2f cm lateral, %.3f extension, %.2f cm lead step, %.2f deg maximum wrist bend"),
        Advance, MaxLateralTravel, MaxExtension, Step, MaxWristBend));
    AddInfo(FString::Printf(TEXT("Lead knee: %.5f toe-plane agreement, %.2f degrees/key turn, %.2f cm/key travel, %.2f degrees minimum flexion"),
        MinKneeAgreement, MaxKneeTurn, MaxKneeTravel, MinKneeFlexion));
    TestTrue(TEXT("Full arm extension without locking the elbow"), MaxExtension > .90 && MaxExtension < .98);
    TestTrue(TEXT("The committed thrust stays straight and wrist roll is prepared before contact"),
        Advance > 80. && MaxLateralTravel < 2. && MinAlignment > .999 && MaxRoll < .3);
    TestTrue(TEXT("The longer step plants and stays fixed through the thrust"), Step > 34. && Step < 38. && MaxSupportDrift < .05);
    TestTrue(TEXT("Lead knee tracks the toes throughout the thrust without flipping or locking"),
        MinKneeAgreement > .995 && MaxKneeTurn < 5. && MaxKneeTravel < 4. && MinKneeFlexion > 10.);
    TestTrue(TEXT("Wrist remains anatomically bent"), MaxWristBend < 55.);
    return true;
}

#endif
