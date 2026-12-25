#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "Progression/FFProgression.h"
#include "FFPlayerState.generated.h"

class UFFCombatSaveGame;
class UFFPrototypeSaveGame;

UCLASS()
class FRACTUREDFRONTIER_API AFFPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	static FGuid TestWorldId();
	static FGuid SurveyMarkerId();
	static FName StarterSwordId();

	FGuid GetPersistentPlayerId() const { return PersistentPlayerId; }
	FGuid GetActivatedMarkerId() const { return ActivatedMarkerId; }
	bool TryActivateMarker(const FGuid& MarkerId);

	FName GetEquippedSwordId() const { return EquippedSwordId; }
	const FFFProgression& GetProgression() const { return Progression; }
	bool RecordSwordHit();
	bool RecordEffectiveDefense();
	bool TryClaimCombatVictory(FName ClaimId);
	EFFSpecialtyUnlockResult TryUnlockSpecialty(FName NodeId);

protected:
	virtual void PostActorCreated() override;

private:
	friend class UFFCombatSaveGame;
	friend class UFFPrototypeSaveGame;

	FGuid PersistentPlayerId;
	FGuid ActivatedMarkerId;
	FName EquippedSwordId = StarterSwordId();
	FFFProgression Progression;
};
