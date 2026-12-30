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

#endif
