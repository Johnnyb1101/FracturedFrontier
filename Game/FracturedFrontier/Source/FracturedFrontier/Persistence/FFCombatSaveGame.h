#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Progression/FFProgression.h"
#include "FFCombatSaveGame.generated.h"

class AFFPlayerState;

UCLASS()
class FRACTUREDFRONTIER_API UFFCombatSaveGame : public USaveGame
{
    GENERATED_BODY()

public:
    static constexpr int32 CurrentVersion = 1;
    virtual void Serialize(FArchive& Ar) override;

    static bool SaveDuel(const AFFPlayerState& PlayerState, float Health, float BaseMaxHealth,
        const FString& Slot = TEXT("FF_Test_Duel"));
    static bool LoadDuel(AFFPlayerState& PlayerState, float BaseMaxHealth, float& OutHealth,
        const FString& Slot = TEXT("FF_Test_Duel"));

    UPROPERTY(SaveGame)
    int32 Version = 0;

    UPROPERTY(SaveGame)
    FName EncounterId;

    UPROPERTY(SaveGame)
    FGuid PersistentPlayerId;

    UPROPERTY(SaveGame)
    FName EquippedSwordId;

    UPROPERTY(SaveGame)
    float SafeSpawnHealth = 0.0f;

    UPROPERTY(SaveGame)
    FFFProgression Progression;

private:
    bool IsValidDuel(float BaseMaxHealth) const;
    bool Matches(const UFFCombatSaveGame& Other) const;
};
