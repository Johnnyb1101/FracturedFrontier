// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FracturedFrontierCharacter.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Controller.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputActionValue.h"
#include "FracturedFrontier.h"
#include "Interaction/FFInteractable.h"
#include "Player/FFPlayerState.h"

AFracturedFrontierCharacter::AFracturedFrontierCharacter()
{
	// Set size for collision capsule
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);

	// Don't rotate when the controller rotates. Let that just affect the camera.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	// Configure character movement
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

	// Note: For faster iteration times these variables, and many more, can be tweaked in the Character Blueprint
	// instead of recompiling to adjust them
	GetCharacterMovement()->JumpZVelocity = 500.f;
	GetCharacterMovement()->AirControl = 0.35f;
	GetCharacterMovement()->MaxWalkSpeed = 500.f;
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.f;
	GetCharacterMovement()->BrakingDecelerationWalking = 2000.f;
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;

	// Create a camera boom (pulls in towards the player if there is a collision)
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.0f;
	CameraBoom->bUsePawnControlRotation = true;

	// Create a follow camera
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// Note: The skeletal mesh and anim blueprint references on the Mesh component (inherited from Character)
	// are set in the derived blueprint asset named ThirdPersonCharacter (to avoid direct content references in C++)
}

void AFracturedFrontierCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// Set up action bindings
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent)) {

		// Jumping
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

		// Moving
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AFracturedFrontierCharacter::Move);
		EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AFracturedFrontierCharacter::Look);

		// Looking
		EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AFracturedFrontierCharacter::Look);

		if (SprintAction)
		{
			EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Started, this, &AFracturedFrontierCharacter::StartSprint);
			EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Completed, this, &AFracturedFrontierCharacter::StopSprint);
			EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Canceled, this, &AFracturedFrontierCharacter::StopSprint);
		}

		if (InteractAction)
		{
			EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Started, this, &AFracturedFrontierCharacter::Interact);
		}
	}
	else
	{
		UE_LOG(LogFracturedFrontier, Error, TEXT("'%s' Failed to find an Enhanced Input component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(this));
	}
}

void AFracturedFrontierCharacter::UnPossessed()
{
	StopSprint();
	Super::UnPossessed();
}

void AFracturedFrontierCharacter::SetTraversalScale(float Scale)
{
	const float Next = FMath::Clamp(Scale, 0.1f, 1.f);
	if (Next != TraversalScale)
	{
		// Retain the unscaled walk speed even when sprint starts or ends on the ridge.
		GetCharacterMovement()->MaxWalkSpeed *= Next / TraversalScale;
		TraversalScale = Next;
	}
}

void AFracturedFrontierCharacter::StartSprint()
{
	if (WalkSpeedBeforeSprint.IsSet())
	{
		return;
	}

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	WalkSpeedBeforeSprint = Movement->MaxWalkSpeed / TraversalScale;
	Movement->MaxWalkSpeed = FMath::Max(Movement->MaxWalkSpeed, SprintSpeed * TraversalScale);
}

void AFracturedFrontierCharacter::StopSprint()
{
	if (WalkSpeedBeforeSprint.IsSet())
	{
		GetCharacterMovement()->MaxWalkSpeed = WalkSpeedBeforeSprint.GetValue() * TraversalScale;
		WalkSpeedBeforeSprint.Reset();
	}
}

void AFracturedFrontierCharacter::Interact()
{
	OnInteractionResult.Broadcast(TryInteract());
}

EFFInteractionResult AFracturedFrontierCharacter::TryInteract()
{
	AActor* TargetActor = nullptr;
	const EFFInteractionResult Result = FindInteractionTarget(TargetActor);
	return Result == EFFInteractionResult::Success
		? CastChecked<IFFInteractable>(TargetActor)->TryInteract(*GetPlayerState<AFFPlayerState>()) : Result;
}

EFFInteractionResult AFracturedFrontierCharacter::FindInteractionTarget(AActor*& TargetActor) const
{
	TargetActor = nullptr;
	const UWorld* World = GetWorld();
	AFFPlayerState* Player = GetPlayerState<AFFPlayerState>();
	if (!World || !GetController() || !IsValid(Player))
	{
		return EFFInteractionResult::InvalidState;
	}

	const FVector PawnLocation = GetActorLocation();
	const FVector CameraLocation = FollowCamera->GetComponentLocation();
	const FVector AimEnd = GetInteractionAimEnd(CameraLocation, FollowCamera->GetForwardVector(), PawnLocation,
		InteractionRange);
	const FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(FFInteraction), false, this);

	FHitResult AimHit;
	if (!World->LineTraceSingleByChannel(AimHit, CameraLocation, AimEnd, ECC_Visibility, TraceParams))
	{
		return EFFInteractionResult::NoTarget;
	}

	TargetActor = AimHit.GetActor();
	IFFInteractable* Target = IsValid(TargetActor) ? Cast<IFFInteractable>(TargetActor) : nullptr;
	if (!Target)
	{
		return EFFInteractionResult::InvalidTarget;
	}

	if (!IsWithinInteractionRange(PawnLocation, AimHit.ImpactPoint, InteractionRange))
	{
		return EFFInteractionResult::OutOfRange;
	}

	FHitResult ReachHit;
	if (World->LineTraceSingleByChannel(ReachHit, PawnLocation, AimHit.ImpactPoint, ECC_Visibility, TraceParams)
		&& ReachHit.GetActor() != TargetActor)
	{
		return EFFInteractionResult::Obstructed;
	}

	return EFFInteractionResult::Success;
}

FVector AFracturedFrontierCharacter::GetInteractionAimEnd(const FVector& CameraLocation, const FVector& AimDirection,
	const FVector& PawnLocation, float Reach)
{
	// Look beyond reach so a visible target can report that it is too far away.
	constexpr float MinimumAimDistance = 1000.0f;
	const double CameraOffset = FMath::Max(0.0, FVector::DotProduct(PawnLocation - CameraLocation, AimDirection));
	return CameraLocation + AimDirection * (CameraOffset + FMath::Max(MinimumAimDistance, Reach));
}

bool AFracturedFrontierCharacter::IsWithinInteractionRange(const FVector& PawnLocation, const FVector& ImpactPoint,
	float Reach)
{
	return FVector::DistSquared(PawnLocation, ImpactPoint) <= FMath::Square(static_cast<double>(Reach));
}

void AFracturedFrontierCharacter::Move(const FInputActionValue& Value)
{
	// input is a Vector2D
	FVector2D MovementVector = Value.Get<FVector2D>();

	// route the input
	DoMove(MovementVector.X, MovementVector.Y);
}

void AFracturedFrontierCharacter::Look(const FInputActionValue& Value)
{
	// input is a Vector2D
	FVector2D LookAxisVector = Value.Get<FVector2D>();

	// route the input
	DoLook(LookAxisVector.X, LookAxisVector.Y);
}

void AFracturedFrontierCharacter::DoMove(float Right, float Forward)
{
	if (GetController() != nullptr)
	{
		// find out which way is forward
		const FRotator Rotation = GetController()->GetControlRotation();
		const FRotator YawRotation(0, Rotation.Yaw, 0);

		// get forward vector
		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);

		// get right vector
		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		// add movement
		AddMovementInput(ForwardDirection, Forward);
		AddMovementInput(RightDirection, Right);
	}
}

void AFracturedFrontierCharacter::DoLook(float Yaw, float Pitch)
{
	if (GetController() != nullptr)
	{
		// add yaw and pitch input to controller
		AddControllerYawInput(Yaw);
		AddControllerPitchInput(Pitch);
	}
}

void AFracturedFrontierCharacter::DoJumpStart()
{
	// signal the character to jump
	Jump();
}

void AFracturedFrontierCharacter::DoJumpEnd()
{
	// signal the character to stop jumping
	StopJumping();
}
