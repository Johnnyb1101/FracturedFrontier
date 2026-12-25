#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Persistence/FFPrototypeSaveGame.h"
#include "Player/FFPlayerState.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	constexpr int32 FixtureUserIndex = 0;

	struct FScopedPersistenceFixture
	{
		const FString Slot = TEXT("FF_Test_Persistence_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);

		~FScopedPersistenceFixture()
		{
			if (UGameplayStatics::DoesSaveGameExist(Slot, FixtureUserIndex))
			{
				UGameplayStatics::DeleteGameInSlot(Slot, FixtureUserIndex);
			}
			if (World)
			{
				World->DestroyWorld(false);
			}
		}

		AFFPlayerState* SpawnPlayerState() const
		{
			return World ? World->SpawnActor<AFFPlayerState>() : nullptr;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPersistenceRoundTripTest,
	"FracturedFrontier.Persistence.RoundTrip",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFPersistenceRoundTripTest::RunTest(const FString& Parameters)
{
	const FScopedPersistenceFixture Fixture;
	AFFPlayerState* Original = Fixture.SpawnPlayerState();
	AFFPlayerState* Fresh = Fixture.SpawnPlayerState();
	if (!TestNotNull(TEXT("Original player state"), Original) || !TestNotNull(TEXT("Fresh player state"), Fresh))
	{
		return false;
	}

	const FGuid PlayerId = Original->GetPersistentPlayerId();
	TestTrue(TEXT("The original player has a runtime identity"), PlayerId.IsValid());
	TestTrue(TEXT("The fresh player starts with a different identity"), Fresh->GetPersistentPlayerId() != PlayerId);

	if (!TestTrue(TEXT("Save an unset marker"), UFFPrototypeSaveGame::SaveFixture(*Original, Fixture.Slot)))
	{
		return false;
	}

	TestFalse(TEXT("A different player cannot overwrite the occupied slot"),
		UFFPrototypeSaveGame::SaveFixture(*Fresh, Fixture.Slot));

	const FGuid MarkerId = AFFPlayerState::SurveyMarkerId();
	TestTrue(TEXT("Activate the marker before loading the unset marker"), Fresh->TryActivateMarker(MarkerId));
	if (!TestTrue(TEXT("Load the saved identity into the fresh player"),
		UFFPrototypeSaveGame::LoadFixture(*Fresh, Fixture.Slot)))
	{
		return false;
	}

	TestTrue(TEXT("Saved identity was restored"), Fresh->GetPersistentPlayerId() == PlayerId);
	TestFalse(TEXT("The marker is still unset"), Fresh->GetActivatedMarkerId().IsValid());

	TestFalse(TEXT("An unknown marker cannot be activated"), Fresh->TryActivateMarker(AFFPlayerState::TestWorldId()));
	TestTrue(TEXT("The survey marker can be activated"), Fresh->TryActivateMarker(MarkerId));
	TestFalse(TEXT("The same marker cannot be activated twice"), Fresh->TryActivateMarker(MarkerId));
	TestTrue(TEXT("Save the activated marker in the same slot"), UFFPrototypeSaveGame::SaveFixture(*Fresh, Fixture.Slot));

	AFFPlayerState* Reloaded = Fixture.SpawnPlayerState();
	if (!TestNotNull(TEXT("Reloaded player state"), Reloaded))
	{
		return false;
	}

	TestTrue(TEXT("Load the activated marker"), UFFPrototypeSaveGame::LoadFixture(*Reloaded, Fixture.Slot));
	TestTrue(TEXT("Identity survived the second load"), Reloaded->GetPersistentPlayerId() == PlayerId);
	TestTrue(TEXT("Activated marker survived the second load"), Reloaded->GetActivatedMarkerId() == MarkerId);

	// Simulate a short write at the end of an otherwise valid snapshot.
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Read back the fixture"), UGameplayStatics::LoadDataFromSlot(Bytes, Fixture.Slot, FixtureUserIndex)
		&& Bytes.Num() > 1))
	{
		return false;
	}
	Bytes.Pop();
	TestTrue(TEXT("Write a truncated fixture"), UGameplayStatics::SaveDataToSlot(Bytes, Fixture.Slot, FixtureUserIndex));
	TestFalse(TEXT("Reject a partial load"), UFFPrototypeSaveGame::LoadFixture(*Reloaded, Fixture.Slot));
	TestFalse(TEXT("Preserve a truncated save"), UFFPrototypeSaveGame::SaveFixture(*Reloaded, Fixture.Slot));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFPersistenceRejectedFixtureTest,
	"FracturedFrontier.Persistence.RejectedFixture",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFPersistenceRejectedFixtureTest::RunTest(const FString& Parameters)
{
	const FScopedPersistenceFixture Fixture;
	AFFPlayerState* Player = Fixture.SpawnPlayerState();
	if (!TestNotNull(TEXT("Player state"), Player))
	{
		return false;
	}

	const FGuid PlayerId = Player->GetPersistentPlayerId();
	const FGuid MarkerId = AFFPlayerState::SurveyMarkerId();
	const FGuid WorldId = AFFPlayerState::TestWorldId();
	TestFalse(TEXT("Reject non-test slots"), UFFPrototypeSaveGame::LoadFixture(*Player, TEXT("PlayerSave")));
	TestFalse(TEXT("Reject paths within fixture names"), UFFPrototypeSaveGame::LoadFixture(*Player, TEXT("FF_Test_../Player")));
	TestTrue(TEXT("Activate a marker before testing failed loads"), Player->TryActivateMarker(MarkerId));
	TestFalse(TEXT("A missing fixture cannot be loaded"), UFFPrototypeSaveGame::LoadFixture(*Player, Fixture.Slot));
	TestTrue(TEXT("Missing fixture preserves the player identity"), Player->GetPersistentPlayerId() == PlayerId);
	TestTrue(TEXT("Missing fixture preserves the activated marker"), Player->GetActivatedMarkerId() == MarkerId);

	const FGuid OtherPlayerId = FGuid::NewGuid();
	const int32 CurrentVersion = UFFPrototypeSaveGame::CurrentVersion;
	const struct
	{
		const TCHAR* Description;
		int32 Version;
		FGuid WorldId;
		FGuid PlayerId;
		FGuid MarkerId;
	} InvalidFixtures[] = {
		{TEXT("Wrong world"), CurrentVersion, MarkerId, OtherPlayerId, FGuid()},
		{TEXT("Unknown marker"), CurrentVersion, WorldId, OtherPlayerId, WorldId},
		{TEXT("Unsupported version"), CurrentVersion + 1, WorldId, OtherPlayerId, FGuid()},
		{TEXT("Missing identity"), CurrentVersion, WorldId, FGuid(), FGuid()},
	};

	for (const auto& Invalid : InvalidFixtures)
	{
		const FString Description = Invalid.Description;
		UFFPrototypeSaveGame* InvalidFixture = NewObject<UFFPrototypeSaveGame>();
		InvalidFixture->Version = Invalid.Version;
		InvalidFixture->WorldId = Invalid.WorldId;
		InvalidFixture->PersistentPlayerId = Invalid.PlayerId;
		InvalidFixture->ActivatedMarkerId = Invalid.MarkerId;
		if (!TestTrue(Description + TEXT(" fixture was written"),
			UGameplayStatics::SaveGameToSlot(InvalidFixture, Fixture.Slot, FixtureUserIndex)))
		{
			return false;
		}

		TArray<uint8> OriginalData;
		if (!TestTrue(Description + TEXT(" fixture bytes were read"),
			UGameplayStatics::LoadDataFromSlot(OriginalData, Fixture.Slot, FixtureUserIndex)))
		{
			return false;
		}

		TestFalse(Description + TEXT(" fixture is rejected on load"),
			UFFPrototypeSaveGame::LoadFixture(*Player, Fixture.Slot));
		TestTrue(Description + TEXT(" preserves the player identity"), Player->GetPersistentPlayerId() == PlayerId);
		TestTrue(Description + TEXT(" preserves the activated marker"), Player->GetActivatedMarkerId() == MarkerId);
		TestFalse(Description + TEXT(" fixture cannot be overwritten"),
			UFFPrototypeSaveGame::SaveFixture(*Player, Fixture.Slot));

		TArray<uint8> CurrentData;
		TestTrue(Description + TEXT(" fixture bytes were preserved"),
			UGameplayStatics::LoadDataFromSlot(CurrentData, Fixture.Slot, FixtureUserIndex) && CurrentData == OriginalData);
	}

	return true;
}

#endif
