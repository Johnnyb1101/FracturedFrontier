#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/FFInteractionTypes.h"
#include "FFInteractionHarness.generated.h"

class AFFSurveyMarker;
class AFracturedFrontierCharacter;
class UUserWidget;

/** The authored development map needs this actor in the packaged game as well as PIE. */
UCLASS()
class AFFInteractionHarness : public AActor
{
	GENERATED_BODY()

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FFFInteractionPlayTest;
#endif
	FString SurveySlot = TEXT("FF_Test_Survey");

	UPROPERTY(EditInstanceOnly, Category="Harness")
	TObjectPtr<AFFSurveyMarker> Marker;

	UPROPERTY(EditInstanceOnly, Category="Harness")
	TSubclassOf<UUserWidget> FeedbackClass;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> Feedback;

	TWeakObjectPtr<APlayerController> Controller;
	TWeakObjectPtr<AFracturedFrontierCharacter> BoundCharacter;

	void BindPawn(APawn* Pawn);
	void Report(EFFInteractionResult Result);
	void ShowMessage(const FString& Message);
	void Respawn();
	void Save();
	void Load();
};
