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
