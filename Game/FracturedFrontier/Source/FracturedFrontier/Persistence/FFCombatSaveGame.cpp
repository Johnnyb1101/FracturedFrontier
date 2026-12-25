#include "Persistence/FFCombatSaveGame.h"

#include "Kismet/GameplayStatics.h"
#include "Player/FFPlayerState.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    constexpr int32 DuelLocalUserIndex = 0;

    FName DuelEncounterId()
    {
        static const FName Id(TEXT("Encounter.TrainingDuel"));
        return Id;
    }

    bool IsDuelSlot(const FString& Slot)
    {
        const FString DuelSlot(TEXT("FF_Test_Duel"));
        if (Slot.Equals(DuelSlot, ESearchCase::CaseSensitive))
        {
            return true;
        }

#if WITH_DEV_AUTOMATION_TESTS
        // The automation suite needs its own slots and never writes to the interactive duel slot.
        const FString TestPrefix = DuelSlot + TEXT("_");
        if (Slot.Len() != TestPrefix.Len() + 32 || !Slot.StartsWith(TestPrefix, ESearchCase::CaseSensitive))
        {
            return false;
        }
        const FString Suffix = Slot.RightChop(TestPrefix.Len());
        FGuid FixtureId;
        return FGuid::ParseExact(Suffix, EGuidFormats::Digits, FixtureId) && FixtureId.IsValid()
            && Suffix.Equals(FixtureId.ToString(EGuidFormats::Digits), ESearchCase::IgnoreCase);
#else
        return false;
#endif
    }
}

void UFFCombatSaveGame::Serialize(FArchive& Ar)
{
    Super::Serialize(Ar);
    // LoadGameFromSlot can return a partially populated object after a short read.
    if (Ar.IsLoading() && Ar.IsError())
    {
        Version = 0;
    }
}

bool UFFCombatSaveGame::IsValidDuel(float BaseMaxHealth) const
{
    if (GetClass() != StaticClass() || Version != CurrentVersion || EncounterId != DuelEncounterId() || !PersistentPlayerId.IsValid()
        || EquippedSwordId != AFFPlayerState::StarterSwordId() || !Progression.IsValid() || Progression.HasCraftAward()
        || !FMath::IsFinite(BaseMaxHealth) || BaseMaxHealth <= 0.0f)
    {
        return false;
    }

    const float MaxHealth = BaseMaxHealth + Progression.GetCombatBonuses().MaxHealthBonus;
    return FMath::IsFinite(MaxHealth) && FMath::IsFinite(SafeSpawnHealth)
        && SafeSpawnHealth > 0.0f && SafeSpawnHealth <= MaxHealth;
}

bool UFFCombatSaveGame::Matches(const UFFCombatSaveGame& Other) const
{
    return Version == Other.Version
        && EncounterId == Other.EncounterId
        && PersistentPlayerId == Other.PersistentPlayerId
        && EquippedSwordId == Other.EquippedSwordId
        && SafeSpawnHealth == Other.SafeSpawnHealth
        && Progression == Other.Progression;
}

bool UFFCombatSaveGame::SaveDuel(const AFFPlayerState& PlayerState, float Health, float BaseMaxHealth,
    const FString& Slot)
{
    if (!PlayerState.HasAuthority() || !IsDuelSlot(Slot))
    {
        return false;
    }

    UFFCombatSaveGame* Save = NewObject<UFFCombatSaveGame>();
    Save->Version = CurrentVersion;
    Save->EncounterId = DuelEncounterId();
    Save->PersistentPlayerId = PlayerState.GetPersistentPlayerId();
    Save->EquippedSwordId = PlayerState.GetEquippedSwordId();
    Save->SafeSpawnHealth = Health;
    Save->Progression = PlayerState.GetProgression();
    if (!Save->IsValidDuel(BaseMaxHealth))
    {
        return false;
    }

    if (UGameplayStatics::DoesSaveGameExist(Slot, DuelLocalUserIndex))
    {
        const auto* Existing = Cast<UFFCombatSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, DuelLocalUserIndex));
        if (!Existing || !Existing->IsValidDuel(BaseMaxHealth) || Existing->PersistentPlayerId != Save->PersistentPlayerId)
        {
            return false;
        }
    }

    if (!UGameplayStatics::SaveGameToSlot(Save, Slot, DuelLocalUserIndex))
    {
        return false;
    }
    const auto* Readback = Cast<UFFCombatSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, DuelLocalUserIndex));
    return Readback && Readback->IsValidDuel(BaseMaxHealth) && Readback->Matches(*Save);
}

bool UFFCombatSaveGame::LoadDuel(AFFPlayerState& PlayerState, float BaseMaxHealth, float& OutHealth,
    const FString& Slot)
{
    if (!PlayerState.HasAuthority() || !IsDuelSlot(Slot) || !UGameplayStatics::DoesSaveGameExist(Slot, DuelLocalUserIndex))
    {
        return false;
    }

    const auto* Save = Cast<UFFCombatSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, DuelLocalUserIndex));
    if (!Save || !Save->IsValidDuel(BaseMaxHealth))
    {
        return false;
    }

    PlayerState.PersistentPlayerId = Save->PersistentPlayerId;
    PlayerState.EquippedSwordId = Save->EquippedSwordId;
    PlayerState.Progression = Save->Progression;
    OutHealth = Save->SafeSpawnHealth;
    return true;
}
