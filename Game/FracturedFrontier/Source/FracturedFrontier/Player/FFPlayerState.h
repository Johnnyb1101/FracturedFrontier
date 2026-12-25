#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "FFPlayerState.generated.h"

class UFFPrototypeSaveGame;

UCLASS()
class FRACTUREDFRONTIER_API AFFPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	static FGuid TestWorldId();
	static FGuid SurveyMarkerId();

	FGuid GetPersistentPlayerId() const { return PersistentPlayerId; }
	FGuid GetActivatedMarkerId() const { return ActivatedMarkerId; }
	bool TryActivateMarker(const FGuid& MarkerId);

protected:
	virtual void PostActorCreated() override;

private:
	friend class UFFPrototypeSaveGame;

	FGuid PersistentPlayerId;
	FGuid ActivatedMarkerId;
};
