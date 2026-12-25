#include "Interaction/FFInteractionHarness.h"

#include "Blueprint/UserWidget.h"
#include "Components/InputComponent.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "FracturedFrontier.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/FFSurveyMarker.h"
#include "Persistence/FFPrototypeSaveGame.h"
#include "Player/FFPlayerState.h"

void AFFInteractionHarness::BeginPlay()
{
	Super::BeginPlay();
#if !UE_BUILD_SHIPPING
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!ensure(PC && PC->IsLocalController() && Marker && FeedbackClass))
	{
		return;
	}

	Controller = PC;
	Feedback = CreateWidget<UUserWidget>(PC, FeedbackClass);
	if (ensure(Feedback))
	{
		Feedback->AddToViewport();
	}
	PC->GetOnNewPawnNotifier().AddUObject(this, &ThisClass::BindPawn);
	BindPawn(PC->GetPawn());

	EnableInput(PC);
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &ThisClass::Respawn);
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &ThisClass::Save);
	InputComponent->BindKey(EKeys::L, IE_Pressed, this, &ThisClass::Load);
#endif
}

void AFFInteractionHarness::EndPlay(const EEndPlayReason::Type Reason)
{
	BindPawn(nullptr);
	if (Controller.IsValid())
	{
		Controller->GetOnNewPawnNotifier().RemoveAll(this);
		DisableInput(Controller.Get());
	}
	if (Feedback)
	{
		Feedback->RemoveFromParent();
	}
	Super::EndPlay(Reason);
}

void AFFInteractionHarness::BindPawn(APawn* Pawn)
{
	if (BoundCharacter.IsValid())
	{
		BoundCharacter->OnInteractionResult.RemoveAll(this);
	}
	BoundCharacter = Cast<AFracturedFrontierCharacter>(Pawn);
	if (BoundCharacter.IsValid())
	{
		BoundCharacter->OnInteractionResult.AddUObject(this, &ThisClass::Report);
	}
}

void AFFInteractionHarness::ShowMessage(const FString& Message)
{
	UE_LOG(LogFracturedFrontier, Display, TEXT("Survey: %s"), *Message);
	if (Feedback)
	{
		UTextBlock* Label = Cast<UTextBlock>(Feedback->GetWidgetFromName(TEXT("Feedback")));
		if (ensure(Label))
		{
			Label->SetText(FText::FromString(Message));
		}
		const AFFPlayerState* Player = Controller.IsValid() ? Controller->GetPlayerState<AFFPlayerState>() : nullptr;
		UTextBlock* Objective = Cast<UTextBlock>(Feedback->GetWidgetFromName(TEXT("Objective")));
		if (Player && ensure(Objective))
		{
			Objective->SetText(Player->GetActivatedMarkerId().IsValid()
				? FText::FromString(TEXT("Survey complete")) : FText::FromString(TEXT("Survey the marker")));
		}
	}
}

void AFFInteractionHarness::Report(EFFInteractionResult Result)
{
	switch (Result)
	{
	case EFFInteractionResult::Success:          ShowMessage(TEXT("Survey complete. Marker activated.")); break;
	case EFFInteractionResult::AlreadyActivated: ShowMessage(TEXT("You already surveyed this marker.")); break;
	case EFFInteractionResult::OutOfRange:       ShowMessage(TEXT("Move closer to the marker.")); break;
	case EFFInteractionResult::Obstructed:       ShowMessage(TEXT("The path to the marker is blocked.")); break;
	case EFFInteractionResult::NoTarget:         ShowMessage(TEXT("Aim at the survey marker.")); break;
	case EFFInteractionResult::InvalidTarget:    ShowMessage(TEXT("You cannot interact with that.")); break;
	case EFFInteractionResult::InvalidState:     ShowMessage(TEXT("Player is unavailable.")); break;
	}
}

void AFFInteractionHarness::Respawn()
{
	AGameModeBase* Mode = GetWorld()->GetAuthGameMode();
	if (!Mode || !Controller.IsValid())
	{
		ShowMessage(TEXT("Respawn unavailable."));
		return;
	}

	APlayerController* PC = Controller.Get();
	if (APawn* Previous = PC->GetPawn())
	{
		PC->UnPossess();
		Previous->Destroy();
	}
	Mode->RestartPlayer(PC);
	ShowMessage(BoundCharacter.IsValid() ? TEXT("Respawned.") : TEXT("Respawn failed. Press R to retry."));
}

void AFFInteractionHarness::Save()
{
	const AFFPlayerState* Player = Controller.IsValid() ? Controller->GetPlayerState<AFFPlayerState>() : nullptr;
	ShowMessage(Player && UFFPrototypeSaveGame::SaveFixture(*Player, SurveySlot)
		? TEXT("Survey saved.") : TEXT("Cannot save. Try loading the existing survey first."));
}

void AFFInteractionHarness::Load()
{
	AFFPlayerState* Player = Controller.IsValid() ? Controller->GetPlayerState<AFFPlayerState>() : nullptr;
	if (!Player || !IsValid(Marker) || !UFFPrototypeSaveGame::LoadFixture(*Player, SurveySlot))
	{
		ShowMessage(TEXT("No compatible survey found."));
		return;
	}
	Marker->Refresh(*Player);
	ShowMessage(Player->GetActivatedMarkerId().IsValid() ? TEXT("Loaded survey. Marker activated.") : TEXT("Loaded survey. Marker unclaimed."));
}
