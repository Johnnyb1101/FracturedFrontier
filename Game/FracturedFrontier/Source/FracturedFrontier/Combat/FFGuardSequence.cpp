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

    FTransform ComponentPose(const FCompactPose& Pose, FCompactPoseBoneIndex Bone)
    {
        FTransform Result = Pose[Bone];
        for (auto Parent = Pose.GetParentBoneIndex(Bone); Parent.IsValid(); Parent = Pose.GetParentBoneIndex(Parent))
        {
            Result = Result * Pose[Parent];
        }
        return Result;
    }

    FCompactPoseBoneIndex FindBone(const FCompactPose& Pose, FName Name)
    {
        const FBoneContainer& Bones = Pose.GetBoneContainer();
        return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Bones.GetPoseBoneIndexForBoneName(Name)));
    }

    struct FHandTargets
    {
        explicit FHandTargets(const FCompactPose& Pose, const FVector& Shift = FVector::ZeroVector)
        {
            const FName TargetNames[] = {TEXT("ik_hand_gun"), TEXT("ik_hand_r"), TEXT("ik_hand_l")};
            const FName HandNames[] = {TEXT("hand_r"), TEXT("hand_r"), TEXT("hand_l")};
            for (int32 Index = 0; Index < UE_ARRAY_COUNT(Targets); ++Index)
            {
                Targets[Index] = FindBone(Pose, TargetNames[Index]);
                Hands[Index] = FindBone(Pose, HandNames[Index]);
                if (Targets[Index].IsValid() && Hands[Index].IsValid())
                {
                    FTransform TargetPose = ComponentPose(Pose, Targets[Index]);
                    TargetPose.AddToTranslation(Shift);
                    Offsets[Index] = TargetPose.GetRelativeTransform(ComponentPose(Pose, Hands[Index]));
                }
            }
        }

        void Restore(FCompactPose& Pose) const
        {
            // Both hand targets descend from ik_hand_gun. Rebuild parent first.
            for (int32 Index = 0; Index < UE_ARRAY_COUNT(Targets); ++Index)
            {
                const auto Target = Targets[Index];
                const auto Hand = Hands[Index];
                if (Target.IsValid() && Hand.IsValid() && Pose.GetParentBoneIndex(Target).IsValid())
                {
                    Pose[Target] = (Offsets[Index] * ComponentPose(Pose, Hand)).GetRelativeTransform(
                        ComponentPose(Pose, Pose.GetParentBoneIndex(Target)));
                }
            }
        }

        FCompactPoseBoneIndex Targets[3], Hands[3];
        FTransform Offsets[3];
    };

    void ApplyCarry(FCompactPose& Pose, const FCompactPose& Travel, FCompactPoseBoneIndex Spine,
        float Weight, float ForwardLean, const FVector& Shift)
    {
        const FHandTargets HandTargets(Pose, Shift);

        // Follow the same stride as the feet. Retain some of the armed shoulder
        // and elbow pose for clearance and all local wrist and finger transforms.
        auto Follow = [&](FName Name, float Amount = 1.f)
        {
            const auto Bone = FindBone(Pose, Name);
            if (Bone.IsValid()) { Pose[Bone].BlendWith(Travel[Bone], Weight * Amount); }
        };
        Pose[Spine].BlendWith(Travel[Spine], Weight);
        Follow(TEXT("spine_02"));
        Follow(TEXT("spine_03"));
        Follow(TEXT("spine_04"));
        Follow(TEXT("spine_05"));
        Follow(TEXT("neck_01"));
        Follow(TEXT("neck_02"));
        Follow(TEXT("head"));
        Follow(TEXT("clavicle_l"));
        Follow(TEXT("clavicle_r"));
        Follow(TEXT("upperarm_l"), .6f);
        Follow(TEXT("upperarm_r"), .5f);
        Follow(TEXT("lowerarm_l"), .35f);
        Follow(TEXT("lowerarm_r"), .3f);

        // Negative pitch about mesh X adds forward (+Y) lean to the native jog.
        if (ForwardLean > 0.f)
        {
            const FQuat Parent = ComponentPose(Pose, Pose.GetParentBoneIndex(Spine)).GetRotation();
            const FQuat Lean(Parent.UnrotateVector(FVector::ForwardVector),
                FMath::DegreesToRadians(-ForwardLean * Weight));
            Pose[Spine].SetRotation(Lean * Pose[Spine].GetRotation());
        }
        HandTargets.Restore(Pose);
    }

    void ApplyRelaxedIdle(FCompactPose& Pose, const FCompactPose& Idle, float Weight, bool bBuckler)
    {
        const FHandTargets HandTargets(Pose);
        const FName Arms[] = {TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("upperarm_r"),
            TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("hand_l"), TEXT("hand_r")};
        for (const FName Name : Arms)
        {
            const auto Bone = FindBone(Pose, Name);
            if (Bone.IsValid())
            {
                Pose[Bone].SetRotation(FQuat::Slerp(Pose[Bone].GetRotation(), Idle[Bone].GetRotation(), Weight));
            }
        }

        auto RotateWrist = [&](FCompactPoseBoneIndex Hand, const FVector& From, const FVector& To)
        {
            const FQuat Parent = ComponentPose(Pose, Pose.GetParentBoneIndex(Hand)).GetRotation();
            const FQuat Correct = FQuat::FindBetweenNormals(Parent.UnrotateVector(From), Parent.UnrotateVector(To));
            Pose[Hand].SetRotation(FQuat::Slerp(FQuat::Identity, Correct, Weight) * Pose[Hand].GetRotation());
        };
        const auto SwordHand = FindBone(Pose, TEXT("hand_r"));
        if (SwordHand.IsValid() && Pose.GetParentBoneIndex(SwordHand).IsValid())
        {
            // Match the sword's authored grip axis. Mesh +Y is forward: point
            // the blade straight ahead, 32 degrees down, without lateral flare.
            const FVector Grip = ComponentPose(Pose, SwordHand).GetRotation().RotateVector(FVector(-.8, 0., .6));
            RotateWrist(SwordHand, Grip, FVector(0., .848048, -.529919).GetSafeNormal());
        }
        const auto ShieldHand = FindBone(Pose, TEXT("hand_l"));
        const auto Middle = FindBone(Pose, TEXT("middle_01_l"));
        const auto Index = FindBone(Pose, TEXT("index_01_l"));
        const auto Pinky = FindBone(Pose, TEXT("pinky_01_l"));
        if (bBuckler && ShieldHand.IsValid() && Pose.GetParentBoneIndex(ShieldHand).IsValid()
            && Middle.IsValid() && Index.IsValid() && Pinky.IsValid())
        {
            // Turn the buckler away from the hip while keeping the fingers
            // along the forearm and leaving their grip transforms intact.
            const FVector Finger = (ComponentPose(Pose, Middle).GetLocation()
                - ComponentPose(Pose, ShieldHand).GetLocation()).GetSafeNormal();
            const FVector Across = ComponentPose(Pose, Index).GetLocation() - ComponentPose(Pose, Pinky).GetLocation();
            const FVector Face = FVector::CrossProduct(Finger, Across).GetSafeNormal();
            const FVector Outward = FVector::VectorPlaneProject(FVector::ForwardVector, Finger).GetSafeNormal();
            if (!Face.IsNearlyZero() && !Outward.IsNearlyZero())
            {
                RotateWrist(ShieldHand, Face, Outward);
            }
        }
        HandTargets.Restore(Pose);
    }

    // Brace a stationary fighter as the shield rises. This is visual only:
    // the root/capsule stays in place, and travel blends the brace away.
    void BraceBuckler(FCompactPose& Pose, float RaiseWeight, float TravelWeight)
    {
        const float Still = 1.f - TravelWeight;
        const float Brace = FMath::SmoothStep(0.f, 1.f, RaiseWeight) * Still;
        if (Brace <= KINDA_SMALL_NUMBER) { return; }
        const FBoneContainer& Bones = Pose.GetBoneContainer();
        auto Find = [&Bones](FName Name)
        {
            return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Bones.GetPoseBoneIndexForBoneName(Name)));
        };
        const auto Pelvis = Find(TEXT("pelvis"));
        const auto Spine = Find(TEXT("spine_01"));
        if (!Pelvis.IsValid() || !Spine.IsValid() || !Pose.GetParentBoneIndex(Pelvis).IsValid()
            || Pose.GetParentBoneIndex(Spine) != Pelvis) { return; }

        struct FLeg
        {
            FCompactPoseBoneIndex Thigh, Calf, Foot, Target, Ball;
            FTransform Hip, Knee, Ankle, IKBefore;
            FVector ShoeForward;
        };
        FLeg Legs[] = {
            {Find(TEXT("thigh_l")), Find(TEXT("calf_l")), Find(TEXT("foot_l")), Find(TEXT("ik_foot_l")), Find(TEXT("ball_l"))},
            {Find(TEXT("thigh_r")), Find(TEXT("calf_r")), Find(TEXT("foot_r")), Find(TEXT("ik_foot_r")), Find(TEXT("ball_r"))}
        };
        for (auto& Leg : Legs)
        {
            if (!Leg.Thigh.IsValid() || !Leg.Calf.IsValid() || !Leg.Foot.IsValid() || !Leg.Ball.IsValid()
                || Pose.GetParentBoneIndex(Leg.Calf) != Leg.Thigh || Pose.GetParentBoneIndex(Leg.Foot) != Leg.Calf
                || !Pose.GetParentBoneIndex(Leg.Thigh).IsValid()) { return; }
            Leg.Hip = ComponentPose(Pose, Leg.Thigh);
            Leg.Knee = ComponentPose(Pose, Leg.Calf);
            Leg.Ankle = ComponentPose(Pose, Leg.Foot);
            if (Leg.Target.IsValid()) { Leg.IKBefore = ComponentPose(Pose, Leg.Target); }
            Leg.ShoeForward = (ComponentPose(Pose, Leg.Ball).GetLocation() - Leg.Ankle.GetLocation()).GetSafeNormal2D();
        }

        // Lower the center of mass a little while retaining both shoe heights.
        // Negative rotation around mesh +X leans the upper body toward +Y.
        FTransform PelvisAfter = ComponentPose(Pose, Pelvis);
        PelvisAfter.AddToTranslation(FVector(0., 1.5, -4.) * Brace);
        Pose[Pelvis].SetTranslation(PelvisAfter.GetRelativeTransform(
            ComponentPose(Pose, Pose.GetParentBoneIndex(Pelvis))).GetTranslation());
        FTransform SpineAfter = ComponentPose(Pose, Spine);
        SpineAfter.SetRotation(FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-10. * Brace))
            * SpineAfter.GetRotation());
        Pose[Spine].SetRotation(SpineAfter.GetRelativeTransform(PelvisAfter).GetRotation());

        for (int32 Side = 0; Side < UE_ARRAY_COUNT(Legs); ++Side)
        {
            const auto& Leg = Legs[Side];
            const FVector OldHip = Leg.Hip.GetLocation(), OldKnee = Leg.Knee.GetLocation(), OldFoot = Leg.Ankle.GetLocation();
            const double Upper = FVector::Distance(OldHip, OldKnee), Lower = FVector::Distance(OldKnee, OldFoot);
            if (Upper < 1. || Lower < 1.) { continue; }
            const FVector Hip = ComponentPose(Pose, Leg.Thigh).GetLocation();
            // The lead foot is planted; lift the rear shoe gently while it
            // travels back, then land at its original height and orientation.
            const FVector Step = Side == 1 ? FVector(0., -18. * Brace,
                4.5 * FMath::Sin(UE_PI * RaiseWeight) * Still) : FVector::ZeroVector;
            const FVector ToFoot = OldFoot + Step - Hip;
            const FVector Axis = ToFoot.GetSafeNormal();
            const double Distance = FMath::Clamp(ToFoot.Size(), FMath::Abs(Upper - Lower) + .1, Upper + Lower - .1);
            const FVector OldAxis = (OldFoot - OldHip).GetSafeNormal();
            const FVector OldPole = FVector::VectorPlaneProject(OldKnee - OldHip, OldAxis).GetSafeNormal();
            const FVector ToePole = FVector::VectorPlaneProject(Leg.ShoeForward, Axis).GetSafeNormal();
            const FVector InheritedPole = FQuat::FindBetweenNormals(OldAxis, Axis).RotateVector(OldPole);
            FVector Pole = FMath::Lerp(InheritedPole, ToePole, .6 * Brace).GetSafeNormal();
            if (Pole.IsNearlyZero()) { Pole = ToePole; }
            if (Pole.IsNearlyZero()) { Pole = FVector::VectorPlaneProject(FVector(0., 1., 0.), Axis).GetSafeNormal(); }
            const double Along = (FMath::Square(Upper) - FMath::Square(Lower) + FMath::Square(Distance)) / (2. * Distance);
            const FVector Knee = Hip + Along * Axis + Pole * FMath::Sqrt(FMath::Max(0., FMath::Square(Upper) - FMath::Square(Along)));
            const FVector Foot = Hip + Distance * Axis;

            FTransform ThighAfter = Leg.Hip;
            ThighAfter.SetLocation(Hip);
            ThighAfter.SetRotation(FQuat::FindBetweenNormals((OldKnee - OldHip).GetSafeNormal(),
                (Knee - Hip).GetSafeNormal()) * Leg.Hip.GetRotation());
            FTransform CalfAfter = Leg.Knee;
            CalfAfter.SetLocation(Knee);
            CalfAfter.SetRotation(FQuat::FindBetweenNormals((OldFoot - OldKnee).GetSafeNormal(),
                (Foot - Knee).GetSafeNormal()) * Leg.Knee.GetRotation());
            FTransform FootAfter = Leg.Ankle;
            FootAfter.SetLocation(Foot);
            Pose[Leg.Thigh].SetRotation(ThighAfter.GetRelativeTransform(
                ComponentPose(Pose, Pose.GetParentBoneIndex(Leg.Thigh))).GetRotation());
            Pose[Leg.Calf].SetRotation(CalfAfter.GetRelativeTransform(ThighAfter).GetRotation());
            Pose[Leg.Foot].SetRotation(FootAfter.GetRelativeTransform(CalfAfter).GetRotation());
            if (Leg.Target.IsValid() && Pose.GetParentBoneIndex(Leg.Target).IsValid())
            {
                // The stock post-process rig may have a small authored IK
                // offset. Preserve it instead of snapping to the deform bone.
                FTransform TargetAfter = Leg.IKBefore;
                TargetAfter.AddToTranslation(Foot - OldFoot);
                Pose[Leg.Target] = TargetAfter.GetRelativeTransform(ComponentPose(Pose, Pose.GetParentBoneIndex(Leg.Target)));
            }
        }

        // The sword hand follows the torso's lean without changing its local
        // grip/ready posture. Keep the stock hand IK targets with that hand.
        const auto Hand = Find(TEXT("hand_r"));
        if (Hand.IsValid())
        {
            const FTransform Ready = ComponentPose(Pose, Hand);
            for (const FName Name : {FName(TEXT("ik_hand_gun")), FName(TEXT("ik_hand_r"))})
            {
                const auto IK = Find(Name);
                if (IK.IsValid() && Pose.GetParentBoneIndex(IK).IsValid())
                {
                    Pose[IK] = Ready.GetRelativeTransform(ComponentPose(Pose, Pose.GetParentBoneIndex(IK)));
                }
            }
        }
    }

    // A separate off-hand guard, evaluated only while a buckler is equipped.
    // Solve only the off hand relative to the current braced/standing torso.
    void RaiseBuckler(FCompactPose& Pose, EFFBucklerReaction Reaction, float Age, float RaiseWeight)
    {
        const FBoneContainer& Bones = Pose.GetBoneContainer();
        auto Find = [&Bones](FName Name)
        {
            return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Bones.GetPoseBoneIndexForBoneName(Name)));
        };
        const auto Upper = Find(TEXT("upperarm_l"));
        const auto Lower = Find(TEXT("lowerarm_l"));
        const auto Hand = Find(TEXT("hand_l"));
        const auto Middle = Find(TEXT("middle_01_l"));
        const auto Index = Find(TEXT("index_01_l"));
        const auto Pinky = Find(TEXT("pinky_01_l"));
        if (!Upper.IsValid() || !Lower.IsValid() || !Hand.IsValid() || !Middle.IsValid()
            || !Index.IsValid() || !Pinky.IsValid() || Pose.GetParentBoneIndex(Lower) != Upper
            || Pose.GetParentBoneIndex(Hand) != Lower) { return; }

        const FTransform UpperBefore = ComponentPose(Pose, Upper);
        const FTransform LowerBefore = ComponentPose(Pose, Lower);
        const FTransform HandBefore = ComponentPose(Pose, Hand);
        const FVector Shoulder = UpperBefore.GetLocation();
        const FVector Elbow = LowerBefore.GetLocation();
        const FVector Wrist = HandBefore.GetLocation();
        const double UpperLength = FVector::Distance(Shoulder, Elbow);
        const double LowerLength = FVector::Distance(Elbow, Wrist);
        if (UpperLength < 1. || LowerLength < 1.) { return; }

        // Mannequin mesh space: +Y forward, +X left, +Z up.
        // Carry the shield beside the hip, then lift inward across the upper
        // chest/neck. Keep the forearm across the body, not reaching out
        // forward, so the shield presents its face upright to the opponent.
        const float Raise = FMath::SmoothStep(0.f, 1.f, RaiseWeight);
        FVector Reach = FMath::Lerp(FVector(14., 10., -39.), FVector(-16., 23., 11.), Raise);
        FVector Facing = FMath::Lerp(FVector(.85, .6, 0.), FVector(0., 1., 0.), Raise);
        const FVector LowPole(.6, -.15, -1.);
        FVector ElbowPole = FMath::Lerp(LowPole, FVector(1., .75, -.65), Raise);
        if (Reaction == EFFBucklerReaction::Parry)
        {
            // Contact has already been resolved. Punch forward, carry the
            // enemy's blade outside the body, then settle back to the guard.
            const float Punch = FMath::SmoothStep(0.f, .045f, Age)
                * (1.f - FMath::SmoothStep(.09f, .26f, Age));
            const float Sweep = FMath::SmoothStep(.015f, .11f, Age)
                * (1.f - FMath::SmoothStep(.16f, .38f, Age));
            // Start from the close cross-chest guard and retain the outward
            // end of the previous deflection, opening the elbow only on parry.
            Reach += FVector(43. * Sweep, 5. * Punch + 9. * Sweep, 2. * Sweep) * Raise;
            ElbowPole = FMath::Lerp(ElbowPole, LowPole, Sweep * Raise);
            Facing += FVector(.85 * Sweep, 0., .14 * Sweep) * Raise;
        }
        else if (Reaction == EFFBucklerReaction::Block)
        {
            // A held block absorbs the blow with a compact recoil instead of
            // the lateral deflection. Keep the sword hand completely out of it.
            const float Brace = FMath::SmoothStep(0.f, .065f, Age)
                * (1.f - FMath::SmoothStep(.085f, .24f, Age));
            // With the buckler tucked closer to the chest, limit recoil so
            // the shield does not travel back into the body.
            Reach += FVector(-2., -8., -4.) * Brace * Raise;
            Facing.Z -= .12 * Brace * Raise;
        }
        const FVector Axis = Reach.GetSafeNormal();
        const double Distance = FMath::Clamp(Reach.Size(), FMath::Abs(UpperLength - LowerLength) + .1,
            UpperLength + LowerLength - .1);
        const FVector Pole = FVector::VectorPlaneProject(ElbowPole, Axis).GetSafeNormal();
        const double Along = (FMath::Square(UpperLength) - FMath::Square(LowerLength) + FMath::Square(Distance))
            / (2. * Distance);
        const FVector NewElbow = Shoulder + Axis * Along + Pole * FMath::Sqrt(FMath::Max(0.,
            FMath::Square(UpperLength) - FMath::Square(Along)));
        const FVector NewWrist = Shoulder + Axis * Distance;
        const FVector Fore = (NewWrist - NewElbow).GetSafeNormal();

        FTransform UpperAfter = UpperBefore;
        UpperAfter.SetRotation(FQuat::FindBetweenNormals((Elbow - Shoulder).GetSafeNormal(),
            (NewElbow - Shoulder).GetSafeNormal()) * UpperBefore.GetRotation());
        FTransform LowerAfter = LowerBefore;
        LowerAfter.SetLocation(NewElbow);
        LowerAfter.SetRotation(FQuat::FindBetweenNormals((Wrist - Elbow).GetSafeNormal(), Fore)
            * LowerBefore.GetRotation());

        const FVector Finger = (ComponentPose(Pose, Middle).GetLocation() - Wrist).GetSafeNormal();
        const FVector Across = (ComponentPose(Pose, Index).GetLocation() - ComponentPose(Pose, Pinky).GetLocation()).GetSafeNormal();
        const FVector Dorsal = FVector::CrossProduct(Finger, Across).GetSafeNormal();
        const FVector Face = FVector::VectorPlaneProject(Facing, Fore).GetSafeNormal();
        if (Dorsal.IsNearlyZero() || Face.IsNearlyZero()) { return; }
        const FQuat From = FRotationMatrix::MakeFromZX(Dorsal, Finger).ToQuat();
        const FQuat To = FRotationMatrix::MakeFromZX(Face, Fore).ToQuat();
        FTransform HandAfter = HandBefore;
        HandAfter.SetLocation(NewWrist);
        HandAfter.SetRotation(To * From.Inverse() * HandBefore.GetRotation());

        Pose[Upper].SetRotation(UpperAfter.GetRelativeTransform(ComponentPose(Pose, Pose.GetParentBoneIndex(Upper))).GetRotation());
        Pose[Lower].SetRotation(LowerAfter.GetRelativeTransform(UpperAfter).GetRotation());
        Pose[Hand].SetRotation(HandAfter.GetRelativeTransform(LowerAfter).GetRotation());
        const auto IK = Find(TEXT("ik_hand_l"));
        if (IK.IsValid() && Pose.GetParentBoneIndex(IK).IsValid())
        {
            Pose[IK] = HandAfter.GetRelativeTransform(ComponentPose(Pose, Pose.GetParentBoneIndex(IK)));
        }
    }

    // Jog loops contain three strides. Walk loops contain two except for the
    // three backward directions. Offsets in strides align the clips' first R
    // sync markers with the existing directional jog (including its half-step).
    constexpr float WalkStrides[] = {2.f, 2.f, 2.f, 3.f, 3.f, 3.f, 2.f, 2.f};
    constexpr float WalkOffsets[] = {-.157f, -.194f, .434f, .381f, .381f, .381f, .565f, -.161f};
    constexpr float WalkSpeed = 300.f;

    void SampleTravel(const UAnimSequence& Clip, float Phase,
        const FAnimationPoseData& Guard, FCompactPose& Travel)
    {
        const double Time = FMath::Frac(Phase) * Clip.GetPlayLength();
        Travel.SetBoneContainer(&Guard.GetPose().GetBoneContainer());
        FBlendedCurve Curves;
        Curves.InitFrom(Guard.GetCurve());
        UE::Anim::FStackAttributeContainer Attributes;
        FAnimationPoseData Data(Travel, Curves, Attributes);
        Clip.GetAnimationPose(Data, FAnimExtractContext(Time, true));
    }

    void BlendTravel(FCompactPose& From, const FCompactPose& To, float Alpha)
    {
        for (const FCompactPoseBoneIndex Index : From.ForEachBoneIndex())
        {
            From[Index].BlendWith(To[Index], Alpha);
        }
    }
}

UFFGuardSequence::UFFGuardSequence(const FObjectInitializer& Initializer) : Super(Initializer)
{
    if (HasAnyFlags(RF_ClassDefaultObject))
    {
        Guard = ConstructorHelpers::FObjectFinder<UAnimSequence>(TEXT(
            "/Game/Characters/Mannequins/Anims/Pistol/MF_Pistol_Idle_ADS.MF_Pistol_Idle_ADS")).Object;
        RelaxedIdle = ConstructorHelpers::FObjectFinder<UAnimSequence>(TEXT(
            "/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle")).Object;
        for (const TCHAR* Direction : Directions)
        {
            const FString Path = FString::Printf(TEXT(
                "/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_%s.MF_Unarmed_Jog_%s"),
                Direction, Direction);
            Steps.Add(ConstructorHelpers::FObjectFinder<UAnimSequence>(*Path).Object);
            const FString WalkPath = FString::Printf(TEXT(
                "/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_%s.MF_Unarmed_Walk_%s"),
                Direction, Direction);
            Walks.Add(ConstructorHelpers::FObjectFinder<UAnimSequence>(*WalkPath).Object);
        }
    }
}

UFFGuardSequence* UFFGuardSequence::Create(UObject* Outer, UAnimSequence* Stance, bool bBuckler)
{
    auto* Sequence = NewObject<UFFGuardSequence>(Outer, NAME_None, RF_Transient);
    const auto* Defaults = GetDefault<UFFGuardSequence>();
    Sequence->Guard = Stance ? Stance : Defaults->Guard.Get();
    Sequence->RelaxedIdle = Defaults->RelaxedIdle;
    Sequence->bBucklerGuard = bBuckler;
    Sequence->Steps = Defaults->Steps;
    Sequence->Walks = Defaults->Walks;
    if (!ensure(Sequence->Guard && Sequence->RelaxedIdle && Sequence->Steps.Num() == DirectionCount
        && !Sequence->Steps.Contains(nullptr) && Sequence->Walks.Num() == DirectionCount
        && !Sequence->Walks.Contains(nullptr))) { return nullptr; }
    Sequence->SetSkeleton(Sequence->Guard->GetSkeleton());
    return Sequence;
}

float UFFGuardSequence::GetPlayLength() const
{
    return Guard ? Guard->GetPlayLength() : 0.f;
}

UFFGuardSequence::FStride UFFGuardSequence::SnapshotStride() const
{
    FScopeLock Lock(&StrideLock);
    return Stride;
}

void UFFGuardSequence::AdvanceAttack(const FVector& LocalVelocity, float DeltaSeconds, const UFFGuardSequence* Previous)
{
    const FStride Entry = Previous ? Previous->SnapshotStride() : FStride();
    FScopeLock Lock(&StrideLock);
    if (Previous) { Stride = Entry; }
    Stride.bAttack = true;
    Stride.CarryWeight = 0.f;
    UpdateStride(LocalVelocity, DeltaSeconds);
}

void UFFGuardSequence::Advance(const FVector& LocalVelocity, float DeltaSeconds, bool bNewGuard,
    EFFBucklerReaction Reaction, float ReactionAge, float RaiseWeight, bool bMovingCarry, const UFFGuardSequence* Previous)
{
    const FStride Entry = Previous ? Previous->SnapshotStride() : FStride();
    FScopeLock Lock(&StrideLock);
    if (bNewGuard) { Stride = Entry; }
    Stride.bAttack = false;
    Stride.Reaction = Reaction;
    Stride.ReactionAge = ReactionAge;
    Stride.RaiseWeight = RaiseWeight;
    Stride.CarryWeight = bMovingCarry ? 1.f - FMath::SmoothStep(0.f, 1.f, RaiseWeight) : 0.f;
    UpdateStride(LocalVelocity, DeltaSeconds);
}

void UFFGuardSequence::UpdateStride(const FVector& LocalVelocity, float DeltaSeconds)
{
    const float Speed = LocalVelocity.Size2D();
    Stride.Weight = FMath::FInterpConstantTo(Stride.Weight, FMath::Clamp(Speed / 120.f, 0.f, 1.f), DeltaSeconds, 10.f);
    if (Speed < 1.f) { return; }

    Stride.ForwardLean = 7.f * FMath::SmoothStep(250.f, 750.f, Speed)
        * FMath::Max(0.f, float(LocalVelocity.X) / Speed);
    Stride.WalkWeight = 1.f - FMath::SmoothStep(WalkSpeed, 500.f, Speed);
    const float Heading = FRotator::ClampAxis(LocalVelocity.Rotation().Yaw) / 45.f;
    Stride.Sector = FMath::FloorToInt(Heading) % DirectionCount;
    Stride.DirectionAlpha = FMath::Frac(Heading);
    const int32 Next = (Stride.Sector + 1) % DirectionCount;
    const float Length = FMath::Lerp(Steps[Stride.Sector]->GetPlayLength(), Steps[Next]->GetPlayLength(),
        Stride.DirectionAlpha);
    auto WalkDistance = [&](int32 Sector)
    {
        return WalkSpeed * Walks[Sector]->GetPlayLength() * 3.f / WalkStrides[Sector];
    };
    const float Distance = FMath::Lerp(ClipSpeed * Length,
        FMath::Lerp(WalkDistance(Stride.Sector), WalkDistance(Next), Stride.DirectionAlpha),
        Stride.bAttack ? Stride.WalkWeight : Stride.WalkWeight * Stride.CarryWeight);
    // Two jog loops (six strides) wrap cleanly for both walk lengths.
    Stride.Phase = FMath::Fmod(Stride.Phase + Speed * DeltaSeconds / Distance, 2.f);
}

void UFFGuardSequence::GetAnimationPose(FAnimationPoseData& Output, const FAnimExtractContext& Context) const
{
    // Animation evaluation can run on a worker. Snapshot the inputs before decompressing any clips.
    const FStride Frame = SnapshotStride();
    Guard->GetAnimationPose(Output, Context);
    if (bBucklerGuard)
    {
        BraceBuckler(Output.GetPose(), Frame.RaiseWeight, Frame.Weight);
        RaiseBuckler(Output.GetPose(), Frame.Reaction, Frame.ReactionAge, Frame.RaiseWeight);
    }
    auto SettleArms = [&]
    {
        const float IdleWeight = Frame.CarryWeight * (1.f - FMath::SmoothStep(0.f, 1.f, Frame.Weight));
        if (IdleWeight > KINDA_SMALL_NUMBER)
        {
            FCompactPose Idle;
            SampleTravel(*RelaxedIdle, 0.f, Output, Idle);
            ApplyRelaxedIdle(Output.GetPose(), Idle, IdleWeight, bBucklerGuard);
        }
    };
    if (Frame.Weight <= 0.f)
    {
        SettleArms();
        return;
    }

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

    const float WalkWeight = Frame.bAttack ? Frame.WalkWeight : Frame.WalkWeight * Frame.CarryWeight;
    auto SampleDirection = [&](int32 Sector, FCompactPose& Result)
    {
        const float JogOffset = Sector >= 2 && Sector <= 5 ? 1.f / 6.f : 0.f;
        // Add one loop so a negative sync offset wraps into the previous step.
        const float WalkPhase = 1.f + (Frame.Phase * 3.f + WalkOffsets[Sector]) / WalkStrides[Sector];
        if (WalkWeight >= 1.f)
        {
            SampleTravel(*Walks[Sector], WalkPhase, Output, Result);
            return;
        }
        SampleTravel(*Steps[Sector], Frame.Phase + JogOffset, Output, Result);
        if (WalkWeight > 0.f)
        {
            FCompactPose Walk;
            SampleTravel(*Walks[Sector], WalkPhase, Output, Walk);
            BlendTravel(Result, Walk, WalkWeight);
        }
    };
    FCompactPose Travel;
    SampleDirection(Frame.Sector, Travel);
    if (Frame.DirectionAlpha > 0.f)
    {
        FCompactPose Next;
        SampleDirection((Frame.Sector + 1) % DirectionCount, Next);
        BlendTravel(Travel, Next, Frame.DirectionAlpha);
    }

    // Keep the original guard orientation as the raised endpoint of the blend.
    const FVector SpineBefore = ComponentPose(Pose, Spine).GetLocation();
    const FQuat GuardRotation = Pose[Pelvis].GetRotation() * Pose[Spine].GetRotation();
    for (const FCompactPoseBoneIndex Index : Pose.ForEachBoneIndex())
    {
        const bool bLeg = Index == Pelvis || (Bones.BoneIsChildOf(Index, Pelvis)
            && Index != Spine && !Bones.BoneIsChildOf(Index, Spine));
        const bool bFootTarget = FootRoot.IsValid() && (Index == FootRoot || Bones.BoneIsChildOf(Index, FootRoot));
        if (bLeg || bFootTarget) { Pose[Index].BlendWith(Travel[Index], Frame.Weight); }
    }
    Pose[Spine].SetRotation(Pose[Pelvis].GetRotation().Inverse() * GuardRotation);
    if (Frame.bAttack)
    {
        // The attack owns the entire upper body. Move its independent hand
        // targets by the same displacement as the base of the spine.
        const FVector Shift = ComponentPose(Pose, Spine).GetLocation() - SpineBefore;
        const auto HandRoot = Find(TEXT("ik_hand_root"));
        if (HandRoot.IsValid() && Pose.GetParentBoneIndex(HandRoot).IsValid())
        {
            const FTransform Parent = ComponentPose(Pose, Pose.GetParentBoneIndex(HandRoot));
            Pose[HandRoot].AddToTranslation(Parent.InverseTransformVector(Shift));
        }
        return;
    }
    if (Frame.CarryWeight > KINDA_SMALL_NUMBER)
    {
        // Hip travel has already shifted both hands. Include that shift in their
        // IK targets, fading back to the original stationary targets on raise.
        const FVector Shift = (ComponentPose(Pose, Spine).GetLocation() - SpineBefore) * Frame.CarryWeight;
        ApplyCarry(Pose, Travel, Spine, Frame.Weight * Frame.CarryWeight, Frame.ForwardLean, Shift);
    }
    SettleArms();
}
