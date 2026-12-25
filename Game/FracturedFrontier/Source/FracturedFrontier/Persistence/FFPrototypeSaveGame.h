#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "FFPrototypeSaveGame.generated.h"

class AFFPlayerState;

UCLASS()
class FRACTUREDFRONTIER_API UFFPrototypeSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentVersion = 1;
	virtual void Serialize(FArchive& Ar) override;

	static bool SaveFixture(const AFFPlayerState& PlayerState, const FString& Slot);
	static bool LoadFixture(AFFPlayerState& PlayerState, const FString& Slot);

	UPROPERTY(SaveGame)
	int32 Version = 0;

	UPROPERTY(SaveGame)
	FGuid WorldId;

	UPROPERTY(SaveGame)
	FGuid PersistentPlayerId;

	UPROPERTY(SaveGame)
	FGuid ActivatedMarkerId;

private:
	bool IsValidFixture() const;
};
