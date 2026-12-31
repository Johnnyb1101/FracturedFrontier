#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFBucklerGuardPoseTest, "FracturedFrontier.Combat.Buckler.GuardPose",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFBucklerGuardPoseTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    if (!TestNotNull(TEXT("Mannequin mesh"), Mesh)) { return false; }
    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Id = 0; Id < Skeleton.GetNum(); ++Id) { Required.Add(static_cast<FBoneIndexType>(Id)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    const TArray<FName> Names = {TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"),
        TEXT("middle_01_l"), TEXT("index_01_l"), TEXT("pinky_01_l"), TEXT("hand_r"), TEXT("root"),
        TEXT("foot_l"), TEXT("foot_r"), TEXT("spine_03"), TEXT("pelvis"),
        TEXT("thigh_l"), TEXT("calf_l"), TEXT("thigh_r"), TEXT("calf_r"),
        TEXT("ball_l"), TEXT("ball_r")};
    TArray<FCompactPoseBoneIndex> Indices;
    for (const FName Name : Names)
    {
        const auto Index = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Skeleton.FindBoneIndex(Name)));
        if (!TestTrue(Name.ToString() + TEXT(" exists"), Index.IsValid())) { return false; }
        Indices.Add(Index);
    }
    auto* Opening = LoadObject<UAnimSequence>(nullptr, TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordOpen_WristTest.AS_FFSwordOpen_WristTest"));
    if (!TestNotNull(TEXT("Approved opening stance"), Opening)) { return false; }
    auto* Sword = UFFGuardSequence::Create(GetTransientPackage(), Opening);
    auto* Buckler = UFFGuardSequence::Create(GetTransientPackage(), Opening, true);
    if (!TestNotNull(TEXT("Sword-ready carry"), Sword) || !TestNotNull(TEXT("Buckler guard"), Buckler)) { return false; }
    const auto Sample = [&](const UFFGuardSequence& Guard)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Guard.GetAnimationPose(Data, FAnimExtractContext(0.));
        FCSPose<FCompactPose> Component;
        Component.InitPose(Pose);
        TArray<FTransform> Result;
        for (const auto Index : Indices) { Result.Add(Component.GetComponentSpaceTransform(Index)); }
        return Result;
    };
    for (const FVector Velocity : {FVector::ZeroVector, FVector(120., 0., 0.), FVector(0., -120., 0.)})
    {
        Sword->Advance(Velocity, .2f, true);
        Buckler->Advance(Velocity, .2f, true, EFFBucklerReaction::None, 0.f, 0.f);
        const auto Carry = Sample(*Buckler);
        Buckler->Advance(Velocity, .2f, true);
        const auto A = Sample(*Sword);
        const auto B = Sample(*Buckler);
        const FVector Shoulder = B[0].GetLocation(), Elbow = B[1].GetLocation(), Wrist = B[2].GetLocation();
        const FVector Dorsal = FVector::CrossProduct(B[3].GetLocation() - Wrist,
            B[4].GetLocation() - B[5].GetLocation()).GetSafeNormal();
        TestTrue(TEXT("Buckler is tucked close in front of the upper chest"),
            Wrist.Y - Shoulder.Y > 15. && Wrist.Y - Shoulder.Y < 26.);
        TestTrue(TEXT("Wrist reaches inward across the chest"), Shoulder.X - Wrist.X > 13.);
        TestTrue(TEXT("Forearm crosses the chest rather than pointing forward"),
            Elbow.X - Wrist.X > 19. && FMath::Abs(Wrist.Y - Elbow.Y) < 9.);
        TestTrue(TEXT("Bent elbow stays below the wrist"), Wrist.Z - Elbow.Z > 10.);
        TestTrue(TEXT("Buckler face is upright and points forward"), Dorsal.Y > .92 && FMath::Abs(Dorsal.Z) < .25);
        TestTrue(TEXT("Shield arm rises from the hip to chest level"), Wrist.Z - Carry[2].GetLocation().Z > 40.);
        TestTrue(TEXT("Guard is a whole-arm lift, not a wrist twist"),
            FVector::Distance(Wrist, Carry[2].GetLocation()) > 45.
            && FVector::Distance(Elbow, Carry[1].GetLocation()) > 12.);
        TestTrue(TEXT("Upper arm length preserved"), FMath::IsNearlyEqual(FVector::Distance(Shoulder, Elbow),
            FVector::Distance(A[0].GetLocation(), A[1].GetLocation()), .1));
        TestTrue(TEXT("Forearm length preserved"), FMath::IsNearlyEqual(FVector::Distance(Elbow, Wrist),
            FVector::Distance(A[1].GetLocation(), A[2].GetLocation()), .1));
        if (Velocity.IsNearlyZero())
        {
            const FVector Lean = (B[10].GetRotation() * A[10].GetRotation().Inverse()).RotateVector(FVector::UpVector);
            TestTrue(TEXT("Torso leans forward about ten degrees"), Lean.Y > .14 && Lean.Z > .95);
            TestTrue(TEXT("Root stays exactly in place"), B[7].Equals(A[7], .001));
            TestTrue(TEXT("Pelvis lowers in the brace"), FMath::IsNearlyEqual(
                A[11].GetLocation().Z - B[11].GetLocation().Z, 4., .1));
            TestTrue(TEXT("Left shoe stays planted"), B[8].Equals(A[8], .1) && B[16].Equals(A[16], .1));
            TestTrue(TEXT("Right shoe steps back without changing its landing height"),
                FMath::IsNearlyEqual(A[9].GetLocation().Y - B[9].GetLocation().Y, 18., .1)
                && FMath::IsNearlyEqual(B[9].GetLocation().Z, A[9].GetLocation().Z, .1)
                && B[9].GetRotation().AngularDistance(A[9].GetRotation()) < .01);
            TestTrue(TEXT("Sword arm retains its ready pose relative to the leaning torso"),
                B[6].GetRelativeTransform(B[10]).Equals(A[6].GetRelativeTransform(A[10]), .001));
            for (const int32 Thigh : {12, 14})
            {
                const int32 Foot = Thigh == 12 ? 8 : 9, Toe = Thigh == 12 ? 16 : 17;
                const FVector Hip = B[Thigh].GetLocation(), Knee = B[Thigh+1].GetLocation(), Ankle = B[Foot].GetLocation();
                const FVector Axis = (Ankle - Hip).GetSafeNormal();
                const FVector KneePole = FVector::VectorPlaneProject(Knee - Hip, Axis).GetSafeNormal();
                const FVector ToePole = FVector::VectorPlaneProject((B[Toe].GetLocation() - Ankle).GetSafeNormal2D(), Axis).GetSafeNormal();
                TestTrue(TEXT("Braced leg retains both bone lengths"),
                    FMath::IsNearlyEqual(FVector::Distance(Hip, Knee),
                        FVector::Distance(A[Thigh].GetLocation(), A[Thigh+1].GetLocation()), .1)
                    && FMath::IsNearlyEqual(FVector::Distance(Knee, Ankle),
                        FVector::Distance(A[Thigh+1].GetLocation(), A[Foot].GetLocation()), .1));
                TestTrue(TEXT("Braced knee tracks the shoe rather than swinging sideways"),
                    FVector::DotProduct(KneePole, ToePole) > .5);
            }
            Buckler->Advance(Velocity, .2f, true, EFFBucklerReaction::None, 0.f, .5f);
            const auto Step = Sample(*Buckler);
            TestTrue(TEXT("Rear foot lifts clearly during the step"), Step[9].GetLocation().Z - A[9].GetLocation().Z > 3.);
            TestTrue(TEXT("Left foot remains planted throughout the step"), Step[8].Equals(A[8], .1));
            Buckler->Advance(Velocity, .2f, true, EFFBucklerReaction::None, 0.f, 0.f);
            const auto Released = Sample(*Buckler);
            TestTrue(TEXT("Release returns both legs and torso to the original carry"),
                Released[8].Equals(A[8], .001) && Released[9].Equals(A[9], .001) && Released[10].Equals(A[10], .001));
        }
        else
        {
            for (int32 Id = 6; Id < Names.Num(); ++Id)
            {
                TestTrue(Names[Id].ToString() + TEXT(" stays identical to the approved carry when traveling"),
                    B[Id].Equals(A[Id], .001));
            }
        }
        const auto React = [&](EFFBucklerReaction Reaction, float Age)
        {
            Buckler->Advance(Velocity, .2f, true, Reaction, Age);
            const auto Frame = Sample(*Buckler);
            for (int32 Id = 6; Id < Names.Num(); ++Id)
            {
                TestTrue(Names[Id].ToString() + TEXT(" stays in the ready stance during contact"),
                    Frame[Id].Equals(B[Id], .001));
            }
            TestTrue(TEXT("Reaction preserves the upper arm length"), FMath::IsNearlyEqual(
                FVector::Distance(Frame[0].GetLocation(), Frame[1].GetLocation()),
                FVector::Distance(Shoulder, Elbow), .1));
            TestTrue(TEXT("Reaction preserves the forearm length"), FMath::IsNearlyEqual(
                FVector::Distance(Frame[1].GetLocation(), Frame[2].GetLocation()),
                FVector::Distance(Elbow, Wrist), .1));
            return Frame;
        };
        const auto Block = React(EFFBucklerReaction::Block, .075f);
        const auto Punch = React(EFFBucklerReaction::Parry, .045f);
        const auto Parry = React(EFFBucklerReaction::Parry, .13f);
        TestTrue(TEXT("Block absorbs the contact without excessive backward travel"),
            Wrist.Y - Block[2].GetLocation().Y > 7. && Wrist.Y - Block[2].GetLocation().Y < 10.);
        TestTrue(TEXT("Block does not perform a parry sweep"), FMath::Abs(Wrist.X - Block[2].GetLocation().X) < 4.);
        TestTrue(TEXT("Parry makes a broad outward shield sweep"), Parry[2].GetLocation().X - Wrist.X > 29.);
        TestTrue(TEXT("Parry opens the elbow as well"), FVector::Distance(Parry[1].GetLocation(), Elbow) > 14.);
        TestTrue(TEXT("Parry first punches the shield forward"), Punch[2].GetLocation().Y - Wrist.Y > 1.);
        const auto Start = React(EFFBucklerReaction::Parry, 0.f);
        const auto Return = React(EFFBucklerReaction::Parry, .40f);
        const auto BlockReturn = React(EFFBucklerReaction::Block, .25f);
        TestTrue(TEXT("Parry starts from the held guard"), Start[2].Equals(B[2], .001));
        TestTrue(TEXT("Parry returns to the held guard"), Return[2].Equals(B[2], .001));
        TestTrue(TEXT("Block returns to the held guard"), BlockReturn[2].Equals(B[2], .001));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFMovingCarryPoseTest, "FracturedFrontier.Combat.MovingGuard.DrawnCarry",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFMovingCarryPoseTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    auto* Opening = LoadObject<UAnimSequence>(nullptr, TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordOpen_WristTest.AS_FFSwordOpen_WristTest"));
    if (!TestNotNull(TEXT("Mannequin mesh"), Mesh) || !TestNotNull(TEXT("Approved opening stance"), Opening))
    {
        return false;
    }

    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Id = 0; Id < Skeleton.GetNum(); ++Id) { Required.Add(static_cast<FBoneIndexType>(Id)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    enum EBone { Root, Spine, LeftFoot, RightFoot, LeftArm, RightArm, LeftForearm, RightForearm, LeftHand, RightHand,
        LeftTarget, RightTarget, GunTarget, LeftFingers, RightFingers };
    const FName Names[] = {TEXT("root"), TEXT("spine_03"), TEXT("foot_l"), TEXT("foot_r"),
        TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("hand_l"), TEXT("hand_r"),
        TEXT("ik_hand_l"), TEXT("ik_hand_r"), TEXT("ik_hand_gun"), TEXT("middle_01_l"), TEXT("middle_01_r")};
    TArray<FCompactPoseBoneIndex> Indices;
    for (const FName Name : Names)
    {
        const auto Index = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Skeleton.FindBoneIndex(Name)));
        if (!TestTrue(Name.ToString() + TEXT(" exists"), Index.IsValid())) { return false; }
        Indices.Add(Index);
    }
    const auto Sample = [&](const UFFGuardSequence& Sequence)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Sequence.GetAnimationPose(Data, FAnimExtractContext(0.));
        FCSPose<FCompactPose> Component;
        Component.InitPose(Pose);
        TArray<FTransform> Result;
        for (const auto Index : Indices) { Result.Add(Component.GetComponentSpaceTransform(Index)); }
        return Result;
    };
    const auto SamePose = [](const TArray<FTransform>& A, const TArray<FTransform>& B)
    {
        for (int32 Id = 0; Id < A.Num(); ++Id)
        {
            if (!A[Id].Equals(B[Id], .001)) { return false; }
        }
        return true;
    };

    for (const bool bBuckler : {false, true})
    {
        auto* Reference = UFFGuardSequence::Create(GetTransientPackage(), Opening, bBuckler);
        auto* Carry = UFFGuardSequence::Create(GetTransientPackage(), Opening, bBuckler);
        if (!TestNotNull(TEXT("Reference carry"), Reference) || !TestNotNull(TEXT("Moving carry"), Carry))
        {
            return false;
        }
        constexpr float Delta = 1.f / 60.f;
        Reference->Advance(FVector::ZeroVector, Delta, true, EFFBucklerReaction::None, 0.f, 0.f);
        const auto Ready = Sample(*Reference);
        Carry->Advance(FVector::ZeroVector, Delta, true, EFFBucklerReaction::None, 0.f, 0.f, true);
        const auto Idle = Sample(*Carry);
        TestTrue(TEXT("Relaxing the arms keeps the root, torso and feet on the ready pose"),
            Idle[Root].Equals(Ready[Root], .001) && Idle[Spine].Equals(Ready[Spine], .001)
            && Idle[LeftFoot].Equals(Ready[LeftFoot], .001) && Idle[RightFoot].Equals(Ready[RightFoot], .001));
        const EBone Shoulders[] = {LeftArm, RightArm};
        const EBone Elbows[] = {LeftForearm, RightForearm};
        const EBone Hands[] = {LeftHand, RightHand};
        for (int32 Side = 0; Side < UE_ARRAY_COUNT(Hands); ++Side)
        {
            const FVector Shoulder = Idle[Shoulders[Side]].GetLocation();
            const FVector Elbow = Idle[Elbows[Side]].GetLocation();
            const FVector Wrist = Idle[Hands[Side]].GetLocation();
            const double OutwardSign = Side == 0 ? 1. : -1.;
            TestTrue(FString::Printf(TEXT("%s arm hangs beside the body (wrist from shoulder %.1f, %.1f, %.1f cm)"),
                Side == 0 ? TEXT("Left") : TEXT("Right"), Wrist.X - Shoulder.X, Wrist.Y - Shoulder.Y, Wrist.Z - Shoulder.Z),
                Shoulder.Z - Elbow.Z > 15. && Elbow.Z - Wrist.Z > 12.
                && (Wrist.X - Shoulder.X) * OutwardSign > -5. && FMath::Abs(Wrist.Y - Shoulder.Y) < 24.);
        }
        const FVector SwordGrip = Idle[RightHand].GetRotation().RotateVector(FVector(-.8, 0., .6));
        const FVector Palm = FMath::Lerp(Idle[RightHand].GetLocation(), Idle[RightFingers].GetLocation(), .57);
        const FVector Tip = Palm + SwordGrip * 125.;
        const double Clearance = Tip.Z - FMath::Max(Idle[LeftFoot].GetLocation().Z, Idle[RightFoot].GetLocation().Z);
        const double DownAngle = FMath::RadiansToDegrees(FMath::Atan2(-SwordGrip.Z, SwordGrip.Size2D()));
        AddInfo(FString::Printf(TEXT("Relaxed %s sword: mesh heading %s, downward angle %.2f deg, clearance above shoes %.2f cm"),
            bBuckler ? TEXT("buckler") : TEXT("sword-only"), *SwordGrip.ToString(), DownAngle, Clearance));
        TestTrue(TEXT("The sword points straight ahead and 30–35 degrees down, clear of the planted shoes"),
            FMath::Abs(SwordGrip.X) < .05 && SwordGrip.Y > .80 && DownAngle >= 30. && DownAngle <= 35.
            && Clearance > 5.);
        const auto OffsetMatches = [&](const TArray<FTransform>& Pose, EBone Bone, EBone Parent)
        {
            return Pose[Bone].GetRelativeTransform(Pose[Parent]).Equals(
                Ready[Bone].GetRelativeTransform(Ready[Parent]), .001);
        };
        TestTrue(TEXT("The relaxed pose preserves both finger grips and hand IK offsets"),
            OffsetMatches(Idle, LeftTarget, LeftHand) && OffsetMatches(Idle, RightTarget, RightHand)
            && OffsetMatches(Idle, GunTarget, RightHand)
            && OffsetMatches(Idle, LeftFingers, LeftHand) && OffsetMatches(Idle, RightFingers, RightHand));

        Carry->Advance(FVector(200., 0., 0.), Delta, false, EFFBucklerReaction::None, 0.f, 0.f, true);
        const auto FirstStep = Sample(*Carry);
        Carry->Advance(FVector(200., 0., 0.), Delta * 6.f, true, EFFBucklerReaction::None, 0.f, 0.f, true);
        const auto FirstGait = Sample(*Carry);
        const double FirstStepAngle = FirstStep[RightHand].GetRotation().AngularDistance(Idle[RightHand].GetRotation());
        const double GaitAngle = FirstGait[RightHand].GetRotation().AngularDistance(Idle[RightHand].GetRotation());
        TestTrue(TEXT("The first step starts blending the sword hand out of the relaxed stance"),
            FirstStepAngle > .01 && FirstStepAngle < GaitAngle);
        const auto ForwardTilt = [&](const TArray<FTransform>& Pose)
        {
            const FQuat Tilt = Pose[Spine].GetRotation() * Idle[Spine].GetRotation().Inverse();
            const FVector Up = Tilt.RotateVector(FVector::UpVector);
            return FMath::RadiansToDegrees(FMath::Atan2(Up.Y, Up.Z));
        };
        const float Speeds[] = {200.f, 500.f, 750.f};
        double MeanTilt[UE_ARRAY_COUNT(Speeds)] = {};
        for (int32 SpeedIndex = 0; SpeedIndex < UE_ARRAY_COUNT(Speeds); ++SpeedIndex)
        {
            const FVector Velocity(Speeds[SpeedIndex], 0., 0.);
            const FString Gait = FString::Printf(TEXT("%s at %.0f cm/s"), bBuckler ? TEXT("Buckler") : TEXT("Sword"), Speeds[SpeedIndex]);
            constexpr int32 SettleFrames = 12;
            constexpr int32 SampleFrames = 120;
            bool bRootStill = true, bGripPreserved = true;
            FQuat FirstSpine = FQuat::Identity;
            double TorsoTravel = 0.;
            FVector FirstShoulders[2];
            double ShoulderTravel[2] = {};
            double MinArmLead[2] = {TNumericLimits<double>::Max(), TNumericLimits<double>::Max()};
            double MaxArmLead[2] = {-TNumericLimits<double>::Max(), -TNumericLimits<double>::Max()};
            double SumFootLead = 0., SumArmLead[2] = {}, SumOppositeLead[2] = {};
            for (int32 Frame = 0; Frame < SettleFrames + SampleFrames; ++Frame)
            {
                Reference->Advance(Velocity, Delta, Frame == 0, EFFBucklerReaction::None, 0.f, 0.f);
                Carry->Advance(Velocity, Delta, Frame == 0, EFFBucklerReaction::None, 0.f, 0.f, true);
                const auto Base = Sample(*Reference);
                const auto Drawn = Sample(*Carry);
                bRootStill &= Drawn[Root].Equals(Base[Root], .001);
                const auto SameReadyOffset = [&](EBone Bone, EBone Parent)
                {
                    return OffsetMatches(Drawn, Bone, Parent);
                };
                if (Frame < SettleFrames) { continue; }

                bGripPreserved &= SameReadyOffset(LeftHand, LeftForearm) && SameReadyOffset(RightHand, RightForearm)
                    && SameReadyOffset(LeftTarget, LeftHand) && SameReadyOffset(RightTarget, RightHand)
                    && SameReadyOffset(GunTarget, RightHand)
                    && SameReadyOffset(LeftFingers, LeftHand) && SameReadyOffset(RightFingers, RightHand);

                const FQuat SpineRotation = Drawn[Spine].GetRotation();
                if (Frame == SettleFrames) { FirstSpine = SpineRotation; }
                TorsoTravel = FMath::Max(TorsoTravel, FirstSpine.AngularDistance(SpineRotation));
                MeanTilt[SpeedIndex] += ForwardTilt(Drawn) / SampleFrames;

                const double FootLead = Drawn[RightFoot].GetLocation().Y - Drawn[LeftFoot].GetLocation().Y;
                SumFootLead += FootLead;
                for (int32 Side = 0; Side < UE_ARRAY_COUNT(Shoulders); ++Side)
                {
                    const FVector Shoulder = Drawn[Shoulders[Side]].GetLocation();
                    if (Frame == SettleFrames) { FirstShoulders[Side] = Shoulder; }
                    ShoulderTravel[Side] = FMath::Max(ShoulderTravel[Side], FVector::Distance(Shoulder, FirstShoulders[Side]));
                    const FVector UpperArm = Drawn[Elbows[Side]].GetLocation() - Shoulder;
                    const double ArmLead = FVector::DotProduct(SpineRotation.UnrotateVector(UpperArm),
                        Idle[Spine].GetRotation().UnrotateVector(FVector::RightVector));
                    MinArmLead[Side] = FMath::Min(MinArmLead[Side], ArmLead);
                    MaxArmLead[Side] = FMath::Max(MaxArmLead[Side], ArmLead);
                    SumArmLead[Side] += ArmLead;
                    SumOppositeLead[Side] += ArmLead * FootLead;
                }
            }
            const double LeftCovariance = SumOppositeLead[0] - SumArmLead[0] * SumFootLead / SampleFrames;
            const double RightCovariance = SumOppositeLead[1] - SumArmLead[1] * SumFootLead / SampleFrames;
            TestTrue(Gait + FString::Printf(TEXT(" rotates the torso and moves both shoulders (%.2f degrees, %.2f and %.2f cm)"),
                FMath::RadiansToDegrees(TorsoTravel), ShoulderTravel[0], ShoulderTravel[1]),
                TorsoTravel > FMath::DegreesToRadians(1.) && ShoulderTravel[0] > 1. && ShoulderTravel[1] > 1.);
            const double LeftSwing = MaxArmLead[0] - MinArmLead[0], RightSwing = MaxArmLead[1] - MinArmLead[1];
            TestTrue(Gait + FString::Printf(TEXT(" swings both arms against the opposite leading foot (%.2f and %.2f cm, covariance sums %.2f and %.2f)"),
                LeftSwing, RightSwing, LeftCovariance, RightCovariance),
                LeftSwing > 2. && RightSwing > 2. && LeftCovariance > 0. && RightCovariance < 0.);
            TestTrue(Gait + TEXT(" keeps the root in place"), bRootStill);
            TestTrue(Gait + TEXT(" preserves wrist, finger and hand IK offsets"), bGripPreserved);
        }
        TestTrue(FString::Printf(TEXT("Sprint leans farther forward than walk or run (%.1f, %.1f, %.1f degrees)"),
            MeanTilt[0], MeanTilt[1], MeanTilt[2]), MeanTilt[2] > 3. && MeanTilt[2] > MeanTilt[0] + 2.
            && MeanTilt[2] > MeanTilt[1] + 2.);

        const auto Traveling = Sample(*Carry);
        Carry->Advance(FVector::ZeroVector, Delta, false, EFFBucklerReaction::None, 0.f, 0.f, true);
        const auto Slowing = Sample(*Carry);
        const double TravelingTilt = Traveling[Spine].GetRotation().AngularDistance(Idle[Spine].GetRotation());
        const double SlowingTilt = Slowing[Spine].GetRotation().AngularDistance(Idle[Spine].GetRotation());
        TestTrue(TEXT("The first stop frame blends the sprint torso toward idle"),
            SlowingTilt > .01 && SlowingTilt < TravelingTilt);
        for (int32 Frame = 1; Frame < 30; ++Frame)
        {
            Carry->Advance(FVector::ZeroVector, Delta, false, EFFBucklerReaction::None, 0.f, 0.f, true);
        }
        TestTrue(TEXT("Stopping settles both arms back to the relaxed stance"), SamePose(Sample(*Carry), Idle));

        for (const FVector Direction : {FVector::RightVector, -FVector::ForwardVector})
        {
            // Match distance traveled per sample so both speeds evaluate the same directional gait phase.
            bool bSameTorso = true;
            for (int32 Frame = 0; Frame < 30; ++Frame)
            {
                Reference->Advance(Direction * 500., Delta, Frame == 0, EFFBucklerReaction::None, 0.f, 0.f, true);
                Carry->Advance(Direction * 750., Delta * (500.f / 750.f), Frame == 0,
                    EFFBucklerReaction::None, 0.f, 0.f, true);
                if (Frame >= 12)
                {
                    bSameTorso &= Sample(*Reference)[Spine].GetRotation().AngularDistance(
                        Sample(*Carry)[Spine].GetRotation()) < .01;
                }
            }
            TestTrue(Direction.Y > 0. ? TEXT("Fast strafing does not add forward sprint lean")
                : TEXT("Fast backpedaling does not add forward sprint lean"), bSameTorso);
        }

        if (bBuckler)
        {
            const FVector JogVelocity(500., 0., 0.);
            Carry->Advance(JogVelocity, .2f, true, EFFBucklerReaction::None, 0.f, 0.f, true);
            const auto Relaxed = Sample(*Carry);
            Carry->Advance(JogVelocity, .2f, true, EFFBucklerReaction::None, 0.f, .5f, true);
            const auto Raising = Sample(*Carry);
            Carry->Advance(JogVelocity, .2f, true, EFFBucklerReaction::None, 0.f, 1.f, true);
            const auto Raised = Sample(*Carry);
            const double RaiseDistance = Relaxed[Spine].GetRotation().AngularDistance(Raised[Spine].GetRotation());
            TestTrue(TEXT("Partially raising guard blends from the relaxed travel torso toward full guard"),
                Raising[Spine].GetRotation().AngularDistance(Raised[Spine].GetRotation()) < RaiseDistance
                && Raising[Spine].GetRotation().AngularDistance(Relaxed[Spine].GetRotation()) < RaiseDistance);
            for (const auto Reaction : {EFFBucklerReaction::None, EFFBucklerReaction::Parry})
            {
                const FVector Velocity(500., 0., 0.);
                Reference->Advance(Velocity, .2f, true, Reaction, .13f, 1.f);
                Carry->Advance(Velocity, .2f, true, Reaction, .13f, 1.f, true);
                TestTrue(TEXT("Full guard and parry retain their approved moving poses"),
                    SamePose(Sample(*Carry), Sample(*Reference)));
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFMovingAttackPoseTest, "FracturedFrontier.Combat.MovingAttack.Pose",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFMovingAttackPoseTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    if (!TestNotNull(TEXT("Mannequin mesh"), Mesh)) { return false; }
    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index) { Required.Add(static_cast<FBoneIndexType>(Index)); }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    const auto Bone = [&](FName Name) { return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Skeleton.FindBoneIndex(Name))); };
    const TArray<FCompactPoseBoneIndex> Indices = {Bone(TEXT("root")), Bone(TEXT("spine_01")), Bone(TEXT("hand_r")),
        Bone(TEXT("foot_l")), Bone(TEXT("foot_r")), Bone(TEXT("ik_hand_r"))};
    for (const auto Index : Indices)
    {
        if (!TestTrue(TEXT("Required attacking bone exists"), Index.IsValid())) { return false; }
    }
    constexpr int32 Root = 0, Spine = 1, Hand = 2, Left = 3, Right = 4, HandIK = 5;
    const auto Sample = [&](const UAnimSequenceBase& Sequence, double Fraction)
    {
        FMemMark Mark(FMemStack::Get());
        FCompactPose Pose;
        Pose.SetBoneContainer(&Bones);
        FBlendedCurve Curves;
        Curves.InitFrom(Bones);
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Pose, Curves, Attributes);
        Sequence.GetAnimationPose(Data, FAnimExtractContext(Fraction * Sequence.GetPlayLength()));
        FCSPose<FCompactPose> ComponentPose;
        ComponentPose.InitPose(Pose);
        TArray<FTransform> Result;
        for (const auto Index : Indices) { Result.Add(ComponentPose.GetComponentSpaceTransform(Index)); }
        return Result;
    };
    const FVector Travel(500., 0., 0.);
    const TCHAR* Paths[] = {
        TEXT("/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordOpen_WristTest.AS_FFSwordOpen_WristTest"),
        TEXT("/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordHeavy_ThrustV5.AS_FFSwordHeavy_ThrustV5")
    };
    constexpr double ActiveSample = .46;
    for (const TCHAR* Path : Paths)
    {
        auto* Strike = LoadObject<UAnimSequence>(nullptr, Path);
        if (!TestNotNull(TEXT("Approved authored strike"), Strike)) { return false; }
        const FString Name = Strike->GetName();
        auto* Carry = UFFGuardSequence::Create(GetTransientPackage(), Strike);
        auto* Moving = UFFGuardSequence::Create(GetTransientPackage(), Strike);
        if (!TestNotNull(Name + TEXT(" carry proxy"), Carry) || !TestNotNull(Name + TEXT(" attack proxy"), Moving)) { return false; }
        TestEqual(Name + TEXT(" retains authored duration"), Moving->GetPlayLength(), Strike->GetPlayLength());
        const auto Authored = Sample(*Strike, ActiveSample);
        Moving->AdvanceAttack(FVector::ZeroVector, 1.f / 60.f);
        const auto Stationary = Sample(*Moving, ActiveSample);
        for (int32 Index = 0; Index < Authored.Num(); ++Index)
        {
            TestTrue(Name + TEXT(" retains stationary strike pose"), Stationary[Index].Equals(Authored[Index], .002));
        }
        Carry->Advance(Travel, .25f, true, EFFBucklerReaction::None, 0.f, 0.f, true);
        const auto Approach = Sample(*Carry, 0.);
        Moving->AdvanceAttack(Travel, 0.f, Carry);
        const auto Entry = Sample(*Moving, ActiveSample);
        TestTrue(Name + TEXT(" inherits both approach foot positions without a gait restart"),
            FVector::Distance(Entry[Left].GetLocation(), Approach[Left].GetLocation()) < 1.
            && FVector::Distance(Entry[Right].GetLocation(), Approach[Right].GetLocation()) < 1.);
        bool bLeftMoves = false, bRightMoves = false;
        for (int32 Frame = 0; Frame < 24; ++Frame)
        {
            Moving->AdvanceAttack(Travel, 1.f / 60.f);
            const auto Step = Sample(*Moving, ActiveSample);
            bLeftMoves |= FVector::Distance(Step[Left].GetLocation(), Entry[Left].GetLocation()) > 3.;
            bRightMoves |= FVector::Distance(Step[Right].GetLocation(), Entry[Right].GetLocation()) > 3.;
            TestTrue(Name + TEXT(" travel does not move the authored root"), Step[Root].Equals(Authored[Root], .002));
            TestTrue(Name + TEXT(" retains the upper-body strike and grip orientation"),
                Step[Spine].GetRotation().AngularDistance(Authored[Spine].GetRotation()) < .01
                && Step[Hand].GetRotation().AngularDistance(Authored[Hand].GetRotation()) < .01);
            TestTrue(Name + TEXT(" preserves sword hand relative to the strike torso"),
                Step[Hand].GetRelativeTransform(Step[Spine]).Equals(Authored[Hand].GetRelativeTransform(Authored[Spine]), .01));
            TestTrue(Name + TEXT(" carries the hand IK target with the wrist"),
                (Step[HandIK].GetLocation() - Step[Hand].GetLocation()).Equals(
                    Authored[HandIK].GetLocation() - Authored[Hand].GetLocation(), .05));
        }
        TestTrue(Name + TEXT(" moves both feet through the attack independent of strike time"), bLeftMoves && bRightMoves);
        const auto Exit = Sample(*Moving, ActiveSample);
        Carry->Advance(Travel, 0.f, true, EFFBucklerReaction::None, 0.f, 0.f, true, Moving);
        const auto Recovery = Sample(*Carry, 0.);
        TestTrue(Name + TEXT(" carries gait phase into restored locomotion"),
            FVector::Distance(Exit[Left].GetLocation(), Recovery[Left].GetLocation()) < 1.
            && FVector::Distance(Exit[Right].GetLocation(), Recovery[Right].GetLocation()) < 1.);
        for (int32 Frame = 0; Frame < 30; ++Frame) { Moving->AdvanceAttack(FVector::ZeroVector, 1.f / 60.f); }
        const auto Planted = Sample(*Moving, ActiveSample);
        for (int32 Index = 0; Index < Authored.Num(); ++Index)
        {
            TestTrue(Name + TEXT(" returns to authentic planted strike pose"), Planted[Index].Equals(Authored[Index], .002));
        }
    }
    return true;
}

#endif
