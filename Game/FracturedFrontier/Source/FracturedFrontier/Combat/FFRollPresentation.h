#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FFRollPresentation.generated.h"

class UAnimMontage;
class UAnimSequence;
class UFFCombatComponent;
class USkeletalMeshComponent;

/** Samples the in-place shoulder roll on the combat clock. Never drives the capsule or camera. */
UCLASS()
class UFFRollPresentation : public UActorComponent
{
    GENERATED_BODY()

public:
    UFFRollPresentation();
    static UFFRollPresentation* Create(UFFCombatComponent& PlayerCombat);

protected:
    virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    void StopRoll();

    UPROPERTY()
    TObjectPtr<UAnimSequence> Sequence;

    UPROPERTY()
    TObjectPtr<UAnimSequence> BackRoll;

    UPROPERTY(Transient)
    TObjectPtr<UAnimMontage> Montage;

    UPROPERTY(Transient)
    TObjectPtr<UFFCombatComponent> Combat;

    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> Mesh;

    FVector RestLocation = FVector::ZeroVector;
    FQuat RestRotation = FQuat::Identity;
    float Heading = 0.f;
};
