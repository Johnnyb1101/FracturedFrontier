#include "Persistence/FFPrototypeSaveGame.h"

#include "Kismet/GameplayStatics.h"
#include "Player/FFPlayerState.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	constexpr int32 LocalUserIndex = 0;

	bool IsFixtureSlot(const FString& Slot)
	{
		constexpr TCHAR Prefix[] = TEXT("FF_Test_");
		constexpr int32 PrefixLength = UE_ARRAY_COUNT(Prefix) - 1;
		if (Slot.Len() <= PrefixLength || !Slot.StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			return false;
		}

		for (const TCHAR Character : Slot)
		{
			const bool bIsAsciiAlphanumeric = Character < 128 && FChar::IsAlnum(Character);
			if (!bIsAsciiAlphanumeric && Character != TEXT('_') && Character != TEXT('-'))
			{
				return false;
			}
		}

		return true;
	}
}

void UFFPrototypeSaveGame::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	// LoadGameFromSlot can return a partially populated object after a short read.
	if (Ar.IsLoading() && Ar.IsError())
	{
		Version = 0;
	}
}

bool UFFPrototypeSaveGame::IsValidFixture() const
{
	return Version == CurrentVersion
		&& WorldId == AFFPlayerState::TestWorldId()
		&& PersistentPlayerId.IsValid()
		&& (!ActivatedMarkerId.IsValid() || ActivatedMarkerId == AFFPlayerState::SurveyMarkerId());
}

bool UFFPrototypeSaveGame::SaveFixture(const AFFPlayerState& PlayerState, const FString& Slot)
{
	if (!IsFixtureSlot(Slot))
	{
		return false;
	}

	UFFPrototypeSaveGame* Fixture = NewObject<UFFPrototypeSaveGame>();
	Fixture->Version = CurrentVersion;
	Fixture->WorldId = AFFPlayerState::TestWorldId();
	Fixture->PersistentPlayerId = PlayerState.GetPersistentPlayerId();
	Fixture->ActivatedMarkerId = PlayerState.GetActivatedMarkerId();
	if (!Fixture->IsValidFixture())
	{
		return false;
	}

	if (UGameplayStatics::DoesSaveGameExist(Slot, LocalUserIndex))
	{
		const UFFPrototypeSaveGame* Existing =
			Cast<UFFPrototypeSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, LocalUserIndex));
		if (!Existing || !Existing->IsValidFixture() || Existing->PersistentPlayerId != Fixture->PersistentPlayerId)
		{
			return false;
		}
	}

	if (!UGameplayStatics::SaveGameToSlot(Fixture, Slot, LocalUserIndex))
	{
		return false;
	}
	const auto* Readback = Cast<UFFPrototypeSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, LocalUserIndex));
	return Readback && Readback->IsValidFixture()
		&& Readback->PersistentPlayerId == Fixture->PersistentPlayerId
		&& Readback->ActivatedMarkerId == Fixture->ActivatedMarkerId;
}

bool UFFPrototypeSaveGame::LoadFixture(AFFPlayerState& PlayerState, const FString& Slot)
{
	if (!IsFixtureSlot(Slot) || !PlayerState.HasAuthority() || !UGameplayStatics::DoesSaveGameExist(Slot, LocalUserIndex))
	{
		return false;
	}

	const UFFPrototypeSaveGame* Fixture =
		Cast<UFFPrototypeSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, LocalUserIndex));
	if (!Fixture || !Fixture->IsValidFixture())
	{
		return false;
	}

	PlayerState.PersistentPlayerId = Fixture->PersistentPlayerId;
	PlayerState.ActivatedMarkerId = Fixture->ActivatedMarkerId;
	return true;
}
