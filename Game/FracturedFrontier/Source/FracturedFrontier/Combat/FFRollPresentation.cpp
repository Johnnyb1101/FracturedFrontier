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
    if (!Animation || !Sequence) { return; }
    if (!Montage)
    {
        if (!Combat->IsDodging()) { return; }
        Montage = Animation->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), .04f, .08f);
        if (!Montage) { return; }
        Animation->Montage_Pause(Montage);
        RestRotation = Mesh->GetRelativeRotation().Quaternion();
        const FVector Local = GetOwner()->GetActorQuat().UnrotateVector(Combat->GetDodgeDirection());
        // A back roll keeps the fighter facing their opponent. Side rolls turn the body only.
        bReverse = Local.X < -.01;
        Heading = (bReverse ? -Local : Local).Rotation().Yaw;
    }

    const float Progress = Combat->GetPhaseProgress();
    const bool bMoving = Combat->IsDodging();
    const float Turn = bMoving ? FMath::SmoothStep(0.f, .24f, Progress) : 1.f - FMath::SmoothStep(0.f, .85f, Progress);
    Mesh->SetRelativeRotation(FRotator(0.f, Heading * Turn, 0.f).Quaternion() * RestRotation);

    // First two thirds of the clip cover travel, the last third returns to standing.
    const float Travel = bMoving ? Progress : 1.f;
    const float Recovery = bMoving ? 0.f : Progress;
    const float Sample = bReverse ? (2.2f * (1.f - Travel) + .10f * (1.f - Recovery)) / 3.f
        : (2.f * Travel + Recovery) / 3.f;
    Animation->Montage_SetPosition(Montage, Sequence->GetPlayLength() * Sample);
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
        Mesh->SetRelativeRotation(RestRotation);
    }
    Montage = nullptr;
}

void UFFRollPresentation::EndPlay(const EEndPlayReason::Type Reason)
{
    StopRoll();
    if (IsValid(Mesh)) { Mesh->RemoveTickPrerequisiteComponent(this); }
    Super::EndPlay(Reason);
}
