#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/FFInventory.h"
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

	FName GetEquippedSwordId() const { return Inventory.IsEquipped() ? FName(TEXT("Item.Sword.Iron")) : EquippedSwordId; }
	const FFFProgression& GetProgression() const { return Progression; }
	const FFFInventory& GetInventory() const { return Inventory; }
	FFFInventory& EditInventory() { return Inventory; }
	bool TryClaimCraftAward();
	EFFSpecialtyUnlockResult TryUnlockSmithing();
	bool RecordSwordHit();
	bool RecordEffectiveDefense();
	bool TryClaimCombatVictory(FName ClaimId);
	EFFSpecialtyUnlockResult TryUnlockSpecialty(FName NodeId);

protected:
	virtual void PostActorCreated() override;

private:
	friend class UFFCombatSaveGame;
	friend class UFFPrototypeSaveGame;
	friend class UFFWorkshopSaveGame;
	friend struct FFFRegionSnapshot;

	FGuid PersistentPlayerId;
	FGuid ActivatedMarkerId;
	FName EquippedSwordId = StarterSwordId();
	FFFProgression Progression;
	FFFInventory Inventory;
};
