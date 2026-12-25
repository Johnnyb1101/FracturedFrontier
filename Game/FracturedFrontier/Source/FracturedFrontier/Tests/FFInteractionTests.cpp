#if WITH_DEV_AUTOMATION_TESTS

#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "Interaction/FFInteractionHarness.h"
#include "Interaction/FFSurveyMarker.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Player/FFPlayerState.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFInteractionAimTest, "FracturedFrontier.Interaction.CameraAim",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFInteractionAimTest::RunTest(const FString& Parameters)
{
	const FVector PawnLocation = FVector::ZeroVector;
	const FVector CameraLocation(-400.0, 80.0, 25.0);
	const FVector DefaultEnd = AFracturedFrontierCharacter::GetInteractionAimEnd(
		CameraLocation, FVector::ForwardVector, PawnLocation, 300.0f);

	TestTrue(TEXT("The aim starts from the camera's shoulder offset and extends past the pawn's reach"),
		DefaultEnd.Equals(FVector(1000.0, 80.0, 25.0)));

	const FVector LongReachEnd = AFracturedFrontierCharacter::GetInteractionAimEnd(
		CameraLocation, FVector::ForwardVector, PawnLocation, 1500.0f);
	TestTrue(TEXT("A custom reach can extend beyond the default aim distance"),
		LongReachEnd.Equals(FVector(1500.0, 80.0, 25.0)));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFInteractionReachTest, "FracturedFrontier.Interaction.Reach",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFInteractionReachTest::RunTest(const FString& Parameters)
{
	const FVector PawnLocation(50.0, 25.0, 100.0);
	constexpr float Reach = 300.0f;

	TestTrue(TEXT("A target in reach from the pawn is eligible"),
		AFracturedFrontierCharacter::IsWithinInteractionRange(PawnLocation, FVector(250.0, 25.0, 100.0), Reach));
	TestTrue(TEXT("A target on the three-dimensional reach boundary is eligible"),
		AFracturedFrontierCharacter::IsWithinInteractionRange(PawnLocation, FVector(230.0, 25.0, 340.0), Reach));
	TestFalse(TEXT("A target above the reach boundary is outside reach"),
		AFracturedFrontierCharacter::IsWithinInteractionRange(PawnLocation, FVector(230.0, 25.0, 341.0), Reach));

	return true;
}

// Drive real key bindings on the isolated test level, including the pawn and save lifecycles.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFInteractionPlayTest, "FracturedFrontier.Interaction.PlayableMap",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFInteractionPlayTest::RunTest(const FString& Parameters)
{
	const FString Map = TEXT("/Game/FracturedFrontier/Tests/L_FFInteractionTest");
	if (!AutomationOpenMap(Map, true))
	{
		AddError(TEXT("Could not open the survey map"));
		return false;
	}

	struct FRun
	{
		FString Slot = TEXT("FF_Test_Play_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FGuid PlayerId;
		TWeakObjectPtr<APawn> Original;
		TArray<EFFInteractionResult> Results;
		float WalkSpeed = 0;
	};
	const TSharedRef<FRun> Run = MakeShared<FRun>();
	using FStep = TFunction<void(APlayerController&, AFracturedFrontierCharacter&, AFFPlayerState&)>;
	auto Step = [this, Run](FStep Action)
	{
		// Leave a frame between input transitions so Enhanced Input can consume each one.
		AddCommand(new FDelayedFunctionLatentCommand([this, Run, Action]()
		{
			UWorld* World = AutomationCommon::GetAnyGameWorld();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			auto* Pawn = PC ? Cast<AFracturedFrontierCharacter>(PC->GetPawn()) : nullptr;
			auto* Player = PC ? PC->GetPlayerState<AFFPlayerState>() : nullptr;
			auto* Harness = World ? Cast<AFFInteractionHarness>(
				UGameplayStatics::GetActorOfClass(World, AFFInteractionHarness::StaticClass())) : nullptr;
			if (!Pawn || !Player || !Harness)
			{
				AddError(TEXT("Survey map is missing the player or harness"));
				return;
			}
			Harness->SurveySlot = Run->Slot;
			Action(*PC, *Pawn, *Player);
		}, 0.12f));
	};
	auto Key = [Step](FKey Button, EInputEvent Event)
	{
		Step([Button, Event](APlayerController& PC, auto&, auto&)
		{
			PC.InputKey(FInputKeyEventArgs::CreateSimulated(Button, Event, Event == IE_Pressed ? 1.f : 0.f));
		});
	};

	Step([this, Run](auto&, AFracturedFrontierCharacter& Pawn, AFFPlayerState& Player)
	{
		Run->PlayerId = Player.GetPersistentPlayerId();
		Run->Original = &Pawn;
		Run->WalkSpeed = Pawn.GetCharacterMovement()->MaxWalkSpeed;
		TestFalse(TEXT("Clean start"), Player.GetActivatedMarkerId().IsValid());
		Pawn.OnInteractionResult.AddLambda([Run](EFFInteractionResult Result) { Run->Results.Add(Result); });
	});
	Key(EKeys::LeftShift, IE_Pressed);
	Step([this, Run](auto&, auto& Pawn, auto&)
	{
		TestTrue(TEXT("Sprint increases speed"), Pawn.GetCharacterMovement()->MaxWalkSpeed > Run->WalkSpeed);
	});
	Key(EKeys::LeftShift, IE_Released);
	Step([this, Run](auto&, auto& Pawn, auto&)
	{
		TestEqual(TEXT("Release restores speed"), Pawn.GetCharacterMovement()->MaxWalkSpeed, Run->WalkSpeed);
	});
	Key(EKeys::LeftShift, IE_Pressed);
	Step([this, Run](APlayerController& PC, auto& Pawn, auto&)
	{
		TestTrue(TEXT("Sprint before focus loss"), Pawn.GetCharacterMovement()->MaxWalkSpeed > Run->WalkSpeed);
		PC.PlayerInput->FlushPressedKeys();
	});
	Step([this, Run](auto&, auto& Pawn, auto&)
	{
		TestEqual(TEXT("Focus loss restores speed"), Pawn.GetCharacterMovement()->MaxWalkSpeed, Run->WalkSpeed);
	});
	Key(EKeys::LeftShift, IE_Released);
	Key(EKeys::E, IE_Pressed);
	Key(EKeys::E, IE_Released);
	Step([this, Run](auto&, auto& Pawn, auto& Player)
	{
		TestTrue(TEXT("One successful press"), Run->Results.Num() == 1 && Run->Results[0] == EFFInteractionResult::Success);
		TestTrue(TEXT("Marker stored"), Player.GetActivatedMarkerId() == AFFPlayerState::SurveyMarkerId());
		TestTrue(TEXT("Repeat refused"), Pawn.TryInteract() == EFFInteractionResult::AlreadyActivated);
	});
	Key(EKeys::K, IE_Pressed);
	Key(EKeys::K, IE_Released);
	Key(EKeys::R, IE_Pressed);
	Key(EKeys::R, IE_Released);
	Step([this, Run, Map](APlayerController& PC, auto& Pawn, auto& Player)
	{
		TestTrue(TEXT("Save key wrote test slot"), UGameplayStatics::DoesSaveGameExist(Run->Slot, 0));
		TestTrue(TEXT("Character was replaced"), Run->Original.Get() != &Pawn);
		TestTrue(TEXT("Same player after respawn"), Player.GetPersistentPlayerId() == Run->PlayerId);
		TestTrue(TEXT("Activation survived respawn"), Pawn.TryInteract() == EFFInteractionResult::AlreadyActivated);
		UGameplayStatics::OpenLevel(&PC, FName(*Map));
	});
	AddCommand(new FWaitForMapToLoadCommand());
	Step([this, Run](auto&, auto&, auto& Player)
	{
		TestTrue(TEXT("Fresh player before disk restore"), Player.GetPersistentPlayerId() != Run->PlayerId);
		TestFalse(TEXT("Fresh marker before disk restore"), Player.GetActivatedMarkerId().IsValid());
	});
	Key(EKeys::L, IE_Pressed);
	Key(EKeys::L, IE_Released);
	Step([this, Run](auto&, auto& Pawn, auto& Player)
	{
		TestTrue(TEXT("Saved player identity restored"), Player.GetPersistentPlayerId() == Run->PlayerId);
		TestTrue(TEXT("Saved activation restored"), Pawn.TryInteract() == EFFInteractionResult::AlreadyActivated);
		Pawn.SetActorLocation(FVector(-650, -65, 99));
	});
	Step([this](APlayerController& PC, auto& Pawn, auto&)
	{
		TestTrue(TEXT("Visible distant marker rejected"), Pawn.TryInteract() == EFFInteractionResult::OutOfRange);
		Pawn.SetActorLocation(FVector(-65, 270, 99));
		PC.SetControlRotation(FRotator(0, -90, 0));
	});
	Step([this](APlayerController& PC, auto& Pawn, auto&)
	{
		const EFFInteractionResult Blocked = Pawn.TryInteract();
		TestTrue(TEXT("Static wall blocks interaction"),
			Blocked == EFFInteractionResult::InvalidTarget || Blocked == EFFInteractionResult::Obstructed);
		PC.SetControlRotation(FRotator(70, 0, 0));
	});
	Step([this](APlayerController& PC, auto& Pawn, auto&)
	{
		TestTrue(TEXT("Empty sky has no target"), Pawn.TryInteract() == EFFInteractionResult::NoTarget);
		PC.SetControlRotation(FRotator::ZeroRotator);
		Pawn.SetActorLocation(FVector(-650, -65, 99));
	});
	Key(EKeys::W, IE_Pressed);
	Key(EKeys::SpaceBar, IE_Pressed);
	Step([this](auto&, auto& Pawn, auto&)
	{
		TestTrue(TEXT("Forward input moves the pawn"), Pawn.GetActorLocation().X > -650);
		TestTrue(TEXT("Jump leaves the ground"), Pawn.GetCharacterMovement()->IsFalling());
	});
	Key(EKeys::W, IE_Released);
	Key(EKeys::SpaceBar, IE_Released);
	Step([this](APlayerController& PC, auto& Pawn, auto& Player)
	{
		AActor* Marker = UGameplayStatics::GetActorOfClass(&PC, AFFSurveyMarker::StaticClass());
		if (TestNotNull(TEXT("Test marker is present"), Marker))
		{
			Marker->Destroy();
			const auto Result = Pawn.TryInteract();
			TestTrue(TEXT("Destroyed marker cannot be used"),
				Result == EFFInteractionResult::NoTarget || Result == EFFInteractionResult::InvalidTarget);
		}
		PC.UnPossess();
		TestTrue(TEXT("Unpossessed character cannot interact"), Pawn.TryInteract() == EFFInteractionResult::InvalidState);
		TestTrue(TEXT("Rejections preserve progress"), Player.GetActivatedMarkerId() == AFFPlayerState::SurveyMarkerId());
		PC.Possess(&Pawn);
	});
	AddCommand(new FDelayedFunctionLatentCommand([Run]()
	{
		UGameplayStatics::DeleteGameInSlot(Run->Slot, 0);
	}));
	return true;
}

#endif
