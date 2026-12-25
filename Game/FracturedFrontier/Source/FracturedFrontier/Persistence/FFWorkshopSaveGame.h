#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "FFWorkshopSaveGame.generated.h"

class AFFPlayerState;
struct FFFHomestead;
struct FFFWorkshopRecord;
struct FFFWorkshopPair;

enum class EFFWorkshopSaveResult : uint8
{
    Success,
    Recovered,
    Protected,
    Missing,
    Invalid,
    WriteFailed
};

UCLASS()
class FRACTUREDFRONTIER_API UFFWorkshopSaveGame : public USaveGame
{
    GENERATED_BODY()

public:
    static constexpr uint32 CurrentVersion = 1;
    static constexpr uint32 HomesteadVersion = 1;

    static bool Exists(bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Workshop"));
    static EFFWorkshopSaveResult Save(const AFFPlayerState& Player, float Health, float BaseMaxHealth,
        float TonicRemaining, bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Workshop"));
    static EFFWorkshopSaveResult Load(AFFPlayerState& Player, float BaseMaxHealth, float& OutHealth,
        float& OutTonicRemaining, bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Workshop"));

    static bool ExistsHome(bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Homestead"));
    static EFFWorkshopSaveResult SaveHome(const AFFPlayerState& Player, const FFFHomestead& Home, float Health,
        float BaseMaxHealth, float TonicRemaining, bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Homestead"));
    static EFFWorkshopSaveResult LoadHome(AFFPlayerState& Player, FFFHomestead& Home, float BaseMaxHealth,
        float& OutHealth, float& OutTonicRemaining, bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Homestead"));

    // Explicit one-way import into an empty pair. Never mutate the Workshop source.
    static EFFWorkshopSaveResult MigrateWorkshop(float BaseMaxHealth,
        const FString& Source = TEXT("FF_Test_Workshop"), const FString& Destination = TEXT("FF_Test_Homestead"));

    // On load, Protected means a usable snapshot was restored read-only. Only Success acknowledges a save.
    static bool DidLoad(EFFWorkshopSaveResult Result)
    {
        return Result == EFFWorkshopSaveResult::Success || Result == EFFWorkshopSaveResult::Recovered
            || Result == EFFWorkshopSaveResult::Protected;
    }

private:
    friend class FFFWorkshopWriteFailureTest;
    friend class FFFHomesteadWriteFailureTest;

    static bool Validate(const FFFWorkshopRecord& Record, float BaseMaxHealth);
    static bool Transfer(FArchive& Ar, FFFWorkshopRecord& Record);
    static void Read(const FString& Path, float BaseMaxHealth, bool bHome, FFFWorkshopRecord& Record);
    static void Inspect(FFFWorkshopPair& Pair, float BaseMaxHealth, bool bHome);
    static EFFWorkshopSaveResult LoadSnapshot(AFFPlayerState& Player, FFFHomestead* Home, float BaseMaxHealth,
        float& OutHealth, float& OutTonicRemaining, bool bRecoveryCopy, const FString& Slot);
    static EFFWorkshopSaveResult SaveWithWriter(const AFFPlayerState& Player, float Health, float BaseMaxHealth,
        float TonicRemaining, bool bRecoveryCopy, const FString& Slot,
        TFunctionRef<bool(const FString&, const TArray<uint8>&)> Write, const FFFHomestead* Home = nullptr);
    static EFFWorkshopSaveResult WriteRecord(FFFWorkshopRecord& Record, const FFFWorkshopPair& Pair,
        float BaseMaxHealth, TFunctionRef<bool(const FString&, const TArray<uint8>&)> Write);
};
