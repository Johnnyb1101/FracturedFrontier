// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Interaction/FFInteractionTypes.h"
#include "Logging/LogMacros.h"
#include "Misc/Optional.h"
#include "FracturedFrontierCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UInputAction;
struct FInputActionValue;

DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);
DECLARE_MULTICAST_DELEGATE_OneParam(FFFOnInteractionResult, EFFInteractionResult);
DECLARE_DELEGATE(FFFOnDodgeRequested);

/**
 *  A simple player-controllable third person character
 *  Implements a controllable orbiting camera
 */
UCLASS(abstract)
class AFracturedFrontierCharacter : public ACharacter
{
	GENERATED_BODY()

	/** Camera boom positioning the camera behind the character */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USpringArmComponent* CameraBoom;

	/** Follow camera */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UCameraComponent* FollowCamera;

protected:

	/** Jump Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* JumpAction;

	/** Move Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MoveAction;

	/** Look Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* LookAction;

	/** Mouse Look Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MouseLookAction;

	/** Optional hold-to-sprint action. */
	UPROPERTY(EditDefaultsOnly, Category="Input")
	TObjectPtr<UInputAction> SprintAction;

	/** Optional action for interacting with the aimed target. */
	UPROPERTY(EditDefaultsOnly, Category="Input")
	TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(EditDefaultsOnly, Category="Movement", meta=(ClampMin="0"))
	float SprintSpeed = 750.0f;

	/** Maximum distance from the character to the target hit point, in centimeters. */
	UPROPERTY(EditDefaultsOnly, Category="Interaction", meta=(ClampMin="1"))
	float InteractionRange = 300.0f;

public:

	/** Constructor */
	AFracturedFrontierCharacter();

	EFFInteractionResult TryInteract();
	EFFInteractionResult FindInteractionTarget(AActor*& TargetActor) const;
	float GetInteractionRange() const { return InteractionRange; }

	FFFOnInteractionResult OnInteractionResult;
	FFFOnDodgeRequested OnDodgeRequested;

protected:

	/** Initialize input action bindings */
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	virtual void UnPossessed() override;
	virtual bool CanJumpInternal_Implementation() const override;

protected:

	/** Called for movement input */
	void Move(const FInputActionValue& Value);

	/** Called for looking input */
	void Look(const FInputActionValue& Value);

public:

	/** Handles move inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoMove(float Right, float Forward);

	/** Handles look inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoLook(float Yaw, float Pitch);

	/** Handles jump pressed inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpStart();

	/** Handles jump pressed inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpEnd();

public:

	/** Returns CameraBoom subobject **/
	FORCEINLINE class USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	/** Returns FollowCamera subobject **/
	FORCEINLINE class UCameraComponent* GetFollowCamera() const { return FollowCamera; }

private:
	bool IsRolling() const;
	void StartSprint();
	void StopSprint();
	UFUNCTION()
	void UpdateSprint(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);
	void Interact();

	static FVector GetInteractionAimEnd(const FVector& CameraLocation, const FVector& AimDirection,
		const FVector& PawnLocation, float Reach);
	static bool IsWithinInteractionRange(const FVector& PawnLocation, const FVector& ImpactPoint, float Reach);

	bool bSprintHeld = false;
	TOptional<float> WalkSpeedBeforeSprint;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FFFInteractionAimTest;
	friend class FFFInteractionReachTest;
#endif
};
