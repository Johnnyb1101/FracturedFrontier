#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/MemStack.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRollPoseTest, "FracturedFrontier.Combat.Roll.LaunchPose",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRollPoseTest::RunTest(const FString& Parameters)
{
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    if (!TestNotNull(TEXT("Player mesh"), Mesh)) { return false; }
    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FBoneIndexType> Required;
    for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
    {
        Required.Add(static_cast<FBoneIndexType>(Index));
    }
    const FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(), *Mesh);
    const auto Find = [&](FName Name)
    {
        return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Skeleton.FindBoneIndex(Name)));
    };
    const auto Hip = Find(TEXT("pelvis"));
    const auto Head = Find(TEXT("head"));
    const auto Hand = Find(TEXT("hand_l"));
    const auto Foot = Find(TEXT("foot_r"));
    if (!TestTrue(TEXT("Mannequin has the roll joints"),
        Hip.IsValid() && Head.IsValid() && Hand.IsValid() && Foot.IsValid())) { return false; }

    for (bool bBack : {false, true})
    {
        const FString Label = bBack ? TEXT("Back roll") : TEXT("Forward roll");
        auto* Clip = LoadObject<UAnimSequence>(nullptr, bBack
            ? TEXT("/Game/FracturedFrontier/Combat/AS_FFBackRoll.AS_FFBackRoll")
            : TEXT("/Game/FracturedFrontier/Combat/AS_FFRoll.AS_FFRoll"));
        if (!TestNotNull(Label, Clip)) { return false; }
        struct FSample { FVector Hip, Head, Hand, Foot; };
        const auto Sample = [&](double Time)
        {
            FMemMark Mark(FMemStack::Get());
            FCompactPose Pose;
            Pose.SetBoneContainer(&Bones);
            FBlendedCurve Curves;
            Curves.InitFrom(Bones);
            UE::Anim::FStackAttributeContainer Attributes;
            FAnimationPoseData Data(Pose, Curves, Attributes);
            Clip->GetAnimationPose(Data, FAnimExtractContext(Time));
            FCSPose<FCompactPose> Body;
            Body.InitPose(Pose);
            return FSample{Body.GetComponentSpaceTransform(Hip).GetTranslation(),
                Body.GetComponentSpaceTransform(Head).GetTranslation(),
                Body.GetComponentSpaceTransform(Hand).GetTranslation(),
                Body.GetComponentSpaceTransform(Foot).GetTranslation()};
        };
        // Measure the authored pose in mesh space (+Y forward), independent of the lift and capsule.
        const auto Plant = Sample(1. / 30.);
        const auto Reach = Sample(.10);
        const auto Tuck = Sample(.25);
        const auto Stand = Sample(.59);
        const double Direction = bBack ? -1. : 1.;
        TestTrue(Label + TEXT(" loads the supporting leg"), Plant.Hip.Z < Stand.Hip.Z - 8.);
        TestTrue(Label + TEXT(" extends the trailing leg before tucking"),
            (Reach.Hip.Y - Reach.Foot.Y) * Direction > 55. && (Reach.Head.Y - Reach.Hip.Y) * Direction > 28.);
        if (!bBack)
        {
            TestTrue(TEXT("The free hand reaches ahead of the head"), Reach.Hand.Y > Reach.Head.Y + 15.);
        }
        TestTrue(Label + TEXT(" rolls over the shoulder then returns to standing"),
            Tuck.Head.Z < Tuck.Hip.Z && Stand.Head.Z > Stand.Hip.Z + 55.);
    }
    return true;
}

#endif
