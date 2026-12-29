#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "Engine/SkeletalMesh.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Misc/MemStack.h"

namespace FFSwordFlow
{
    enum ESwordFlowJoint
    {
        Pelvis, Spine01, Spine02, Spine03, Spine04, Spine05, Shoulder, Elbow, Hand, MiddleFinger, JointCount
    };

    constexpr const TCHAR* JointNames[JointCount] = {
        TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"),
        TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("middle_01_r")
    };

    constexpr const TCHAR* ClipNames[] = {
        TEXT("AS_FFSwordOpen"), TEXT("AS_FFSwordReturn"), TEXT("AS_FFSwordDiagonal"),
        TEXT("AS_FFSwordHeavy"), TEXT("AS_FFSwordOverhead")
    };

    struct FSwordFlowSegment
    {
        FVector Start;
        FVector End;
    };

    double TorsoClearance(const FSwordFlowSegment& Segment, const FVector (&Joints)[JointCount])
    {
        double Clearance = TNumericLimits<double>::Max();
        for (int32 Joint = Pelvis; Joint < Spine05; ++Joint)
        {
            FVector NearestOnSegment;
            FVector NearestOnTorso;
            FMath::SegmentDistToSegmentSafe(Segment.Start, Segment.End, Joints[Joint], Joints[Joint + 1],
                NearestOnSegment, NearestOnTorso);
            Clearance = FMath::Min(Clearance, FVector::Dist(NearestOnSegment, NearestOnTorso));
        }
        return Clearance;
    }

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordFlowTest, "FracturedFrontier.Combat.SwordMotion.Flow",
        EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

    bool FFFSwordFlowTest::RunTest(const FString& Parameters)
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

        const struct
        {
            const TCHAR* Name;
            double Minimum;
        } ClearanceLimits[] = {
            { TEXT("upper arm"), 12. },
            { TEXT("forearm"), 15. },
            { TEXT("grip from pommel to palm"), 14. }
        };

        // Windup, active swing, and recovery each use one normalized third.
        constexpr int32 StepsPerPhase = 36;
        constexpr int32 Steps = 3 * StepsPerPhase;
        constexpr int32 LinkWindow = StepsPerPhase / 12;
        TArray<FVector> WristPaths[UE_ARRAY_COUNT(ClipNames)];
        TArray<FVector> TipPaths[UE_ARRAY_COUNT(ClipNames)];
        for (int32 ClipIndex = 0; ClipIndex < UE_ARRAY_COUNT(ClipNames); ++ClipIndex)
        {
            const FString Name = ClipNames[ClipIndex];
            const FString Path = FString::Printf(TEXT("/Game/FracturedFrontier/Combat/%s.%s"), *Name, *Name);
            auto* Clip = LoadObject<UAnimSequence>(nullptr, *Path);
            if (!TestNotNull(Name, Clip)) { return false; }
            if (!TestTrue(Name + TEXT(" has a positive duration"), Clip->GetPlayLength() > 0.)) { return false; }

            double MinimumClearances[UE_ARRAY_COUNT(ClearanceLimits)] = {
                TNumericLimits<double>::Max(), TNumericLimits<double>::Max(), TNumericLimits<double>::Max()
            };
            int32 MinimumSteps[UE_ARRAY_COUNT(ClearanceLimits)] = {};
            auto& Wrists = WristPaths[ClipIndex];
            Wrists.Reserve(Steps + 1);
            auto& Tips = TipPaths[ClipIndex];
            Tips.Reserve(Steps + 1);
            for (int32 Step = 0; Step <= Steps; ++Step)
            {
                FMemMark Mark(FMemStack::Get());
                FCompactPose Pose;
                Pose.SetBoneContainer(&Bones);
                FBlendedCurve Curves;
                Curves.InitFrom(Bones);
                UE::Anim::FStackAttributeContainer Attributes;
                FAnimationPoseData Data(Pose, Curves, Attributes);
                const double Fraction = static_cast<double>(Step) / Steps;
                Clip->GetAnimationPose(Data, FAnimExtractContext(Fraction * Clip->GetPlayLength()));
                FCSPose<FCompactPose> Body;
                Body.InitPose(Pose);

                FVector Joints[JointCount];
                for (int32 Joint = 0; Joint < JointCount; ++Joint)
                {
                    const FTransform& Transform = Body.GetComponentSpaceTransform(JointIndices[Joint]);
                    if (Transform.ContainsNaN())
                    {
                        AddError(FString::Printf(TEXT("%s has an invalid %s transform at %.1f%%"),
                            *Name, JointNames[Joint], 100. * Fraction));
                        return false;
                    }
                    Joints[Joint] = Transform.GetTranslation();
                }
                const FVector Palm = FMath::Lerp(Joints[Hand], Joints[MiddleFinger], .57);
                const FVector GripAxis = Body.GetComponentSpaceTransform(JointIndices[Hand]).GetRotation()
                    .RotateVector(FVector(-.8, 0., .6));
                const FVector Pommel = Palm - 16. * GripAxis;
                const FSwordFlowSegment Segments[] = {
                    { Joints[Shoulder], Joints[Elbow] },
                    { Joints[Elbow], Joints[Hand] },
                    { Pommel, Palm }
                };
                for (int32 Index = 0; Index < UE_ARRAY_COUNT(Segments); ++Index)
                {
                    const double Distance = TorsoClearance(Segments[Index], Joints);
                    if (Distance < MinimumClearances[Index])
                    {
                        MinimumClearances[Index] = Distance;
                        MinimumSteps[Index] = Step;
                    }
                }
                Wrists.Add(Joints[Hand]);
                // The blade is at its resting length outside active contact.
                Tips.Add(Palm + 125. * GripAxis);
            }

            for (int32 Index = 0; Index < UE_ARRAY_COUNT(ClearanceLimits); ++Index)
            {
                const auto& Limit = ClearanceLimits[Index];
                const FString Measurement = FString::Printf(TEXT("%s %s has %.2f cm minimum torso clearance at %.1f%% (requires %.0f cm)"),
                    *Name, Limit.Name, MinimumClearances[Index], 100. * MinimumSteps[Index] / Steps, Limit.Minimum);
                AddInfo(Measurement);
                TestTrue(Measurement, MinimumClearances[Index] >= Limit.Minimum);
            }
        }

        constexpr double MinimumWristTravel = .5;
        constexpr double MaximumWristGap = 2.;
        constexpr double MinimumDirectionAgreement = .25;
        constexpr int32 LightLinks = 2;
        for (int32 Link = 0; Link < LightLinks; ++Link)
        {
            const auto& Previous = WristPaths[Link];
            const auto& Next = WristPaths[Link + 1];
            const FVector Incoming = Previous.Last() - Previous[Steps - LinkWindow];
            const FVector Outgoing = Next[LinkWindow] - Next[0];
            const double IncomingTravel = Incoming.Size();
            const double OutgoingTravel = Outgoing.Size();
            const double Gap = FVector::Dist(Previous.Last(), Next[0]);
            const double DirectionAgreement = FVector::DotProduct(Incoming.GetSafeNormal(), Outgoing.GetSafeNormal());
            const FString LinkName = FString::Printf(TEXT("%s to %s"), ClipNames[Link], ClipNames[Link + 1]);
            TestTrue(FString::Printf(TEXT("%s has matching wrist positions (gap %.2f cm)"), *LinkName, Gap),
                Gap < MaximumWristGap && Gap < FMath::Min(IncomingTravel, OutgoingTravel));
            TestTrue(FString::Printf(TEXT("%s carries wrist motion through the link (%.2f cm in, %.2f cm out)"),
                *LinkName, IncomingTravel, OutgoingTravel), IncomingTravel > MinimumWristTravel && OutgoingTravel > MinimumWristTravel);
            TestTrue(FString::Printf(TEXT("%s continues in a consistent wrist direction (dot %.2f)"), *LinkName, DirectionAgreement),
                DirectionAgreement > MinimumDirectionAgreement);

            const auto& FirstTip = TipPaths[Link];
            const auto& SecondTip = TipPaths[Link + 1];
            const FVector TipIn = FirstTip.Last() - FirstTip[Steps - LinkWindow];
            const FVector TipOut = SecondTip[LinkWindow] - SecondTip[0];
            TestTrue(LinkName + TEXT(" carries the sword through the handoff without reversing or stopping"),
                FirstTip.Last().Equals(SecondTip[0], 2.) && TipIn.Size() > 1. && TipOut.Size() > 1.
                && FVector::DotProduct(TipIn.GetSafeNormal(), TipOut.GetSafeNormal()) > MinimumDirectionAgreement);
            AddInfo(FString::Printf(TEXT("%s wrist %.2f cm in, %.2f cm out, gap %.2f cm, direction %.2f"),
                *LinkName, IncomingTravel, OutgoingTravel, Gap, DirectionAgreement));
        }
        return true;
    }
}

#endif
