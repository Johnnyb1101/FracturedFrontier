#include "Player/FFPlayerState.h"

void AFFPlayerState::PostActorCreated()
{
	Super::PostActorCreated();

	if (HasAuthority())
	{
		PersistentPlayerId = FGuid::NewGuid();
	}
}

FGuid AFFPlayerState::TestWorldId()
{
	return FGuid(0x8F93550B, 0x61FF472D, 0xAA4519C9, 0xBCE0C778);
}

FGuid AFFPlayerState::SurveyMarkerId()
{
	return FGuid(0xAB2341F4, 0x6E57402D, 0xB42018B2, 0xD1E85EED);
}

bool AFFPlayerState::TryActivateMarker(const FGuid& MarkerId)
{
	if (!HasAuthority() || !PersistentPlayerId.IsValid() || ActivatedMarkerId.IsValid() || MarkerId != SurveyMarkerId())
	{
		return false;
	}

	ActivatedMarkerId = MarkerId;
	return true;
}

FName AFFPlayerState::StarterSwordId()
{
	static const FName Id(TEXT("Item.Sword.Training"));
	return Id;
}

bool AFFPlayerState::TryClaimCraftAward()
{
	return HasAuthority() && Inventory.GetProficiency() > 0 && Progression.TryClaimCraftAward();
}

EFFSpecialtyUnlockResult AFFPlayerState::TryUnlockSmithing()
{
	return HasAuthority() ? Progression.TryUnlockSmithing() : EFFSpecialtyUnlockResult::NotAuthorized;
}

bool AFFPlayerState::RecordSwordHit()
{
	return HasAuthority() && Progression.RecordSwordHit();
}

bool AFFPlayerState::RecordEffectiveDefense()
{
	return HasAuthority() && Progression.RecordEffectiveDefense();
}

bool AFFPlayerState::TryClaimCombatVictory(FName ClaimId)
{
	return HasAuthority() && Progression.TryClaimCombatVictory(ClaimId);
}

EFFSpecialtyUnlockResult AFFPlayerState::TryUnlockSpecialty(FName NodeId)
{
	return HasAuthority() ? Progression.TryUnlockSpecialty(NodeId) : EFFSpecialtyUnlockResult::NotAuthorized;
}
