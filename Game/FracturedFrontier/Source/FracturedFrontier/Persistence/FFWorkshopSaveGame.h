#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "FFWorkshopSaveGame.generated.h"

class AFFPlayerState;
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

    static bool Exists(bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Workshop"));
    static EFFWorkshopSaveResult Save(const AFFPlayerState& Player, float Health, float BaseMaxHealth,
        float TonicRemaining, bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Workshop"));
    static EFFWorkshopSaveResult Load(AFFPlayerState& Player, float BaseMaxHealth, float& OutHealth,
        float& OutTonicRemaining, bool bRecoveryCopy = false, const FString& Slot = TEXT("FF_Test_Workshop"));

    // On load, Protected means a usable snapshot was restored read-only. Only Success acknowledges a save.
    static bool DidLoad(EFFWorkshopSaveResult Result)
    {
        return Result == EFFWorkshopSaveResult::Success || Result == EFFWorkshopSaveResult::Recovered
            || Result == EFFWorkshopSaveResult::Protected;
    }

private:
    friend class FFFWorkshopWriteFailureTest;

    static bool Validate(const FFFWorkshopRecord& Record, float BaseMaxHealth);
    static bool Transfer(FArchive& Ar, FFFWorkshopRecord& Record);
    static void Read(const FString& Path, float BaseMaxHealth, FFFWorkshopRecord& Record);
    static void Inspect(FFFWorkshopPair& Pair, float BaseMaxHealth);
    static EFFWorkshopSaveResult SaveWithWriter(const AFFPlayerState& Player, float Health, float BaseMaxHealth,
        float TonicRemaining, bool bRecoveryCopy, const FString& Slot,
        TFunctionRef<bool(const FString&, const TArray<uint8>&)> Write);
};
