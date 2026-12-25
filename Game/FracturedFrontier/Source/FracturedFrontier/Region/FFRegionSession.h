#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "Interaction/FFInteractionTypes.h"
#include "FFRegionSession.generated.h"

class AFFPlayerState;
class AFFWorkshopSite;
class AFracturedFrontierCharacter;
class UFFRegionHUD;

/** One local session for the authored valley. Gameplay starts without a combat encounter. */
UCLASS()
class AFFRegionSession : public AActor
{
    GENERATED_BODY()

public:
    AFFRegionSession();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFRegionPlayTest;
#endif
    UPROPERTY(EditInstanceOnly, Category="Valley")
    TSubclassOf<UFFRegionHUD> HUDClass;

    UPROPERTY(Transient)
    TObjectPtr<UFFRegionHUD> HUD;

    UPROPERTY(Transient)
    TObjectPtr<AFFWorkshopSite> Deposit;

    UPROPERTY(Transient)
    TObjectPtr<AFFWorkshopSite> Forge;

    TWeakObjectPtr<AFracturedFrontierCharacter> Player;
    TWeakObjectPtr<AFFPlayerState> State;
    TWeakObjectPtr<APlayerController> PC;
    FGuid WorldId;
    FString Slot = TEXT("FF_Region_Valley");
    FString Feedback;
    TArray<FKey> PendingKeys;
    float FeedbackTime = 0.f;
    float RefreshTime = 0.f;
    bool bAtForge = false;
    bool bReady = false;

    static bool ValidateSites(TConstArrayView<AFFWorkshopSite*> Sites);
    bool InReach(const AFFWorkshopSite& Site) const;
    EFFInteractionResult UseSite(AFFPlayerState& User, AFFWorkshopSite& Site);
    void QueueKey(FKey Key);
    void Transfer(bool bDeposit);
    void Notify(const FString& Text);
    void Refresh();
    bool IsSafePosition(const FVector& Position) const;
    void Save(bool bRecovery);
    void Load(bool bRecovery);
    FString GetSlot(bool bRecovery) const;
    void LogState(const TCHAR* Event) const;
};
