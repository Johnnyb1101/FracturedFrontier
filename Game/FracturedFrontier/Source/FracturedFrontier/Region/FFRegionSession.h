#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "Interaction/FFInteractionTypes.h"
#include "Homestead/FFHomestead.h"
#include "FFRegionSession.generated.h"

class UStaticMeshComponent;
class AFFCampPiece;
class UFFRegionCamp;
struct FFFRegionView;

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
    friend class FFFRegionHomePlayTest;
#endif
    UPROPERTY(EditInstanceOnly, Category="Valley")
    TSubclassOf<UFFRegionHUD> HUDClass;

    UPROPERTY(Transient)
    TObjectPtr<UFFRegionHUD> HUD;

    UPROPERTY(Transient)
    TObjectPtr<AFFWorkshopSite> Deposit;

    UPROPERTY(Transient)
    TObjectPtr<AFFWorkshopSite> Forge;

    UPROPERTY(VisibleAnywhere, Category="Valley")
    TObjectPtr<UFFRegionCamp> Camp;

    UPROPERTY(VisibleAnywhere, Category="Valley")
    TObjectPtr<UStaticMeshComponent> Sword;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AFFWorkshopSite>> Sites;

    TWeakObjectPtr<AFFCampPiece> OpenChest;
    EFFPiece SelectedPiece = EFFPiece::Foundation;
    EFFItem SelectedMaterial = EFFItem::Ore;
    float WarmthSeconds = 0.f;
    bool bExposed = false;
    bool bBuilding = false;
    TWeakObjectPtr<AFracturedFrontierCharacter> Player;
    TWeakObjectPtr<AFFPlayerState> State;
    TWeakObjectPtr<APlayerController> PC;
    FGuid WorldId;
    FString Slot = TEXT("FF_Region_Home");
    FString Feedback;
    TArray<FKey> PendingKeys;
    float FeedbackTime = 0.f;
    float RefreshTime = 0.f;
    bool bAtForge = false;
    bool bReady = false;

    static bool ValidateSites(TConstArrayView<AFFWorkshopSite*> Candidates, bool bLegacy = false);
    bool InReach(const AFFWorkshopSite& Site) const;
    EFFInteractionResult UseSite(AFFPlayerState& User, AFFWorkshopSite& Site);
    EFFInteractionResult UsePiece(AFFPlayerState& User, AFFCampPiece& Piece);
    void UpdateExposure();
    void CloseMenu();
    void HandleKey(FKey Key);
    void DescribeRoute(FFFRegionView& View) const;
    void DescribeMenu(FFFRegionView& View);
    void QueueKey(FKey Key);
    void Transfer(bool bDeposit);
    void Notify(const FString& Text);
    void Refresh();
    bool IsSafePosition(const FVector& Position, bool bRestoring = false) const;
    void Save(bool bRecovery);
    void Load(bool bRecovery);
    FString GetSlot(bool bRecovery) const;
    void LogState(const TCHAR* Event) const;
};
