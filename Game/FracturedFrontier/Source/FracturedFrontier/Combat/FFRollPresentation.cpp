#include "Combat/FFRollPresentation.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/FFCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "UObject/ConstructorHelpers.h"

UFFRollPresentation::UFFRollPresentation()
{
    PrimaryComponentTick.bCanEverTick = true;
    static ConstructorHelpers::FObjectFinder<UAnimSequence> Roll(
        TEXT("/Game/FracturedFrontier/Combat/AS_FFRoll.AS_FFRoll"));
    Sequence = Roll.Object;
    static ConstructorHelpers::FObjectFinder<UAnimSequence> Back(
        TEXT("/Game/FracturedFrontier/Combat/AS_FFBackRoll.AS_FFBackRoll"));
    BackRoll = Back.Object;
}

UFFRollPresentation* UFFRollPresentation::Create(UFFCombatComponent& PlayerCombat)
{
    auto* Character = CastChecked<ACharacter>(PlayerCombat.GetOwner());
    auto* Visual = NewObject<UFFRollPresentation>(Character, NAME_None, RF_Transient);
    Visual->Combat = &PlayerCombat;
    Visual->Mesh = Character->GetMesh();
    Visual->RegisterComponent();
    Visual->AddTickPrerequisiteComponent(&PlayerCombat);
    Visual->Mesh->AddTickPrerequisiteComponent(Visual);
    return Visual;
}

void UFFRollPresentation::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaSeconds, TickType, TickFunction);
    if (!IsValid(Combat) || !Combat->IsRollCommitted() || !IsValid(Mesh)
        || (!Combat->IsDodging() && GetOwner()->GetVelocity().SizeSquared2D() > 1.))
    {
        StopRoll();
        return;
    }

    UAnimInstance* Animation = Mesh->GetAnimInstance();
    if (!Animation || !Sequence || !BackRoll) { return; }
    if (!Montage)
    {
        if (!Combat->IsDodging()) { return; }
        const FVector Local = GetOwner()->GetActorQuat().UnrotateVector(Combat->GetDodgeDirection());
        // Backward travel has its own push-off so the fighter can keep facing the opponent.
        const bool bBackward = Local.X < -.01;
        Heading = (bBackward ? -Local : Local).Rotation().Yaw;
        Montage = Animation->PlaySlotAnimationAsDynamicMontage(bBackward ? BackRoll : Sequence, TEXT("DefaultSlot"), .03f, .08f);
        if (!Montage) { return; }
        Animation->Montage_Pause(Montage);
        RestLocation = Mesh->GetRelativeLocation();
        RestRotation = Mesh->GetRelativeRotation().Quaternion();
    }

    const float Progress = Combat->GetPhaseProgress();
    const bool bMoving = Combat->IsDodging();
    const float Turn = bMoving ? FMath::SmoothStep(0.f, .15f, Progress) : 1.f - FMath::SmoothStep(0.f, .85f, Progress);
    // Both 30 Hz clips plant a foot at frame 1 and take weight on the shoulder at frame 8.
    // Lift only between those contacts. Collision and the camera follow the floor.
    const float Launch = bMoving ? FMath::Clamp((12.f * Progress - 1.f) / 7.f, 0.f, 1.f) : 1.f;
    const float Lift = 45.f * 4.f * Launch * (1.f - Launch);
    Mesh->SetRelativeLocationAndRotation(RestLocation + FVector::UpVector * Lift,
        FRotator(0.f, Heading * Turn, 0.f).Quaternion() * RestRotation);

    // First two thirds of the clip cover travel, the last third returns to standing.
    const float Sample = bMoving ? 2.f * Progress / 3.f : (2.f + Progress) / 3.f;
    Animation->Montage_SetPosition(Montage, Montage->GetPlayLength() * Sample);
}

void UFFRollPresentation::StopRoll()
{
    if (!Montage) { return; }
    if (IsValid(Mesh))
    {
        if (UAnimInstance* Animation = Mesh->GetAnimInstance())
        {
            Animation->Montage_Stop(.07f, Montage);
        }
        if (Mesh->GetAttachParent() && !Mesh->IsSimulatingPhysics())
        {
            Mesh->SetRelativeLocationAndRotation(RestLocation, RestRotation);
        }
    }
    Montage = nullptr;
}

void UFFRollPresentation::EndPlay(const EEndPlayReason::Type Reason)
{
    StopRoll();
    if (IsValid(Mesh)) { Mesh->RemoveTickPrerequisiteComponent(this); }
    Super::EndPlay(Reason);
}
