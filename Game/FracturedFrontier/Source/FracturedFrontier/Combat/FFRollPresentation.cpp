#include "Combat/FFRollPresentation.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/FFCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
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
    Visual->AddTickPrerequisiteComponent(Character->GetCharacterMovement());
    Visual->Mesh->AddTickPrerequisiteComponent(Visual);
    return Visual;
}

void UFFRollPresentation::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaSeconds, TickType, TickFunction);
    if (!IsValid(Combat) || !Combat->IsRollCommitted() || !IsValid(Mesh))
    {
        StopRoll();
        return;
    }

    UAnimInstance* Animation = Mesh->GetAnimInstance();
    if (!Animation || !Sequence || !BackRoll) { return; }
    if (!Montage)
    {
        if (!Combat->IsDodging()) { return; }
        const FVector Direction = Combat->GetDodgeDirection();
        // Backward travel has its own push-off so the fighter can keep facing the opponent.
        const bool bBackward = FVector::DotProduct(GetOwner()->GetActorForwardVector(), Direction) < -.01;
        Heading = (bBackward ? -Direction : Direction).Rotation().Yaw;
        Montage = Animation->PlaySlotAnimationAsDynamicMontage(bBackward ? BackRoll : Sequence, TEXT("DefaultSlot"), .03f, .08f);
        if (!Montage) { return; }
        Animation->Montage_Pause(Montage);
        RestLocation = Mesh->GetRelativeLocation();
        RestRotation = Mesh->GetRelativeRotation().Quaternion();
    }

    auto* Instance = Animation->GetInstanceForMontage(Montage);
    if (!Instance) { StopRoll(); return; }
    const float Progress = Combat->GetPhaseProgress();
    const bool bMoving = Combat->IsDodging();
    // Keep sampling the last third of the clip even after blend-out removes it from the active list.
    const float Sample = bMoving ? 2.f * Progress / 3.f : (2.f + Progress) / 3.f;
    Instance->SetPosition(Montage->GetPlayLength() * Sample);
    float Turn = bMoving ? FMath::SmoothStep(0.f, .15f, Progress) : 1.f - FMath::SmoothStep(0.f, .85f, Progress);
    if (!bMoving)
    {
        // Movement resumes immediately. Fade the turn with the pose instead of snapping
        // the body back to the actor's facing on the first walking or sprinting frame.
        Turn *= Instance->GetWeight();
        if (Instance->IsActive() && GetOwner()->GetVelocity().SizeSquared2D() > 1.)
        {
            Animation->Montage_Stop(.10f, Montage);
        }
    }
    // In exploration the actor may already be turning toward the held input.
    const float RelativeYaw = FRotator::NormalizeAxis(Heading - GetOwner()->GetActorRotation().Yaw);
    // Both 30 Hz clips plant a foot at frame 1 and take weight on the shoulder at frame 7.
    // Lift only between those contacts. Collision and the camera follow the floor.
    const float Launch = bMoving ? FMath::Clamp((12.f * Progress - 1.f) / 6.f, 0.f, 1.f) : 1.f;
    const float Lift = 30.f * 4.f * Launch * (1.f - Launch);
    Mesh->SetRelativeLocationAndRotation(RestLocation + FVector::UpVector * Lift,
        FRotator(0.f, RelativeYaw * Turn, 0.f).Quaternion() * RestRotation);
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
