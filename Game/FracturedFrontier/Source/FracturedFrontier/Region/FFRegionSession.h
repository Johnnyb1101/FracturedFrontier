#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "Interaction/FFInteractionTypes.h"
#include "Homestead/FFHomestead.h"
#include "Inventory/FFEquipment.h"
#include "Region/FFRegionProgress.h"
#include "Persistence/FFRegionSave.h"
#include "FFRegionSession.generated.h"

class AFFRegionTablet;
class UFFBossPresentation;
class UDirectionalLightComponent;

class UStaticMeshComponent;
class AFFCampPiece;
class UFFRegionCamp;
class UFFMineEncounter;
struct FFFRegionView;

class AFFPlayerState;
class AFFWorkshopSite;
class AFracturedFrontierCharacter;
class UFFRegionHUD;
class SFFRegionInventory;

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
    bool CanUseExplorationSword() const;

    // Query on wheel input only. Maps without a matching Journey session leave the camera unrestricted.
    static bool IsCameraZoomBlockedFor(const AFracturedFrontierCharacter& Character);

    // Journey equipment requests run on the game thread. Empty text denotes success.
    FFFEquipmentView GetEquipmentView() const;
    FText TryAssignQuickSlot(EFFQuickSlot QuickSlot, FName ItemId, const FFFEquipmentStamp& Stamp);
    FText TryClearQuickSlot(EFFQuickSlot QuickSlot, const FFFEquipmentStamp& Stamp);
    FText TryActivateQuickSlot(EFFQuickSlot QuickSlot, const FFFEquipmentStamp& Stamp);
    bool IsEquipmentMenuOpen() const { return bEquipmentMenu; }
    bool SetEquipmentMenuOpen(bool bOpen);

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFPracticePlayTest;
    friend class FFFExplorationCombatPlayTest;
    friend class FFFBossRecoveryTest;
    friend class FFFBossPlayTest;
    friend class FFFNightPlayTest;
    friend class FFFRollPlayTest;
    friend class FFFMinePlayTest;
    friend class FFFRegionFollowUpPlayTest;
    friend class FFFRegionPlayTest;
    friend class FFFRegionHomePlayTest;
    friend class FFFRegionInventoryPlayTest;
    friend class FFFRegionCameraZoomTest;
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
    TObjectPtr<UFFMineEncounter> Mine;

    UPROPERTY(VisibleAnywhere, Category="Valley")
    TObjectPtr<UFFBossPresentation> BossView;

    UPROPERTY(VisibleAnywhere, Category="Valley")
    TObjectPtr<UStaticMeshComponent> Sword;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AFFWorkshopSite>> Sites;

    TWeakObjectPtr<UDirectionalLightComponent> Sun;
    TWeakObjectPtr<AFFRegionTablet> Tablet;
    TWeakObjectPtr<AFFCampPiece> OpenChest;
    TWeakObjectPtr<AFFCampPiece> OpenAnchor;
    int32 EncounterLife = 0;
    float RockfallTime = 0.f;
    uint64 TransitionFrame = MAX_uint64;
    FString PendingCheckpoint;
    bool bCheckpointRecovery = false;
    FFRegionSave::FManualSave ManualSave;
    bool bSavingRecovery = false;
    FString PendingSaveLog;
    float SaveWarningTime = 0.f;
    FKey ConfirmLoadKey;
    uint8 BossScene = 0;
    float SceneSeconds = 0.f;
    bool bSkipScene = false;
    bool bBellPending = false;
    bool bRestedBell = false;
    bool bWaitingToLand = false;
    EFFPiece SelectedPiece = EFFPiece::Foundation;
    EFFItem SelectedMaterial = EFFItem::Ore;
    FFFRegionProgress Progress;
    float VigorSeconds = 0.f;
    float TonicSeconds = 0.f;
    float LastDaylight = -1.f;
    bool bSpecialties = false;
    bool bBuilding = false;
    TWeakObjectPtr<AFracturedFrontierCharacter> Player;
    TWeakObjectPtr<AFFPlayerState> State;
    TWeakObjectPtr<APlayerController> PC;
    FGuid WorldId;
    FString Slot = TEXT("FF_Region_Pack");
    FString Feedback;
    TArray<FKey> PendingKeys;
    float FeedbackTime = 0.f;
    float RefreshTime = 0.f;
    bool bRollRequested = false;
    // The journey has one unique sword. Its equipped flag selects the bound hand.
    EFFQuickSlot SwordSlot = EFFQuickSlot::None;
    FGuid EquipmentGeneration;
    bool bEquipmentMenu = false;
    TSharedPtr<SFFRegionInventory> InventoryPanel;
    TSet<FKey> ConsumedReleases;
    EFFQuickSlot GetSwordSlot() const;
    FFFEquipmentStamp EquipmentStamp() const;
    bool CanChangeEquipment() const;
    FText CheckEquipmentRequest(EFFQuickSlot QuickSlot, const FFFEquipmentStamp& Stamp) const;
    void EquipmentChanged();
    void EquipmentKey(FKey Key);
    void ConsumeHeldKeys();
    // Readiness is deliberately transient.
    bool bSwordDrawn = false;
    bool bAtForge = false;
    bool bReady = false;

#if UE_BUILD_DEVELOPMENT
    bool bPracticeMenu = false;
    bool bPracticing = false;
    bool bPracticeBoss = false;
    int32 PracticeQuality = 1;
    bool bPracticeBuckler = true;
    FTransform JourneyPose;
    FRotator JourneyCamera;
    FString PracticeNote;
    void PracticeKey(FKey Key);
    void SetPracticeMenu(bool bOpen);
    void StartPractice(bool bBoss);
    void UpdatePractice(float DeltaSeconds);
    void LeavePractice();
    void RefreshPractice();
#endif
    bool JourneySuspended() const
    {
#if UE_BUILD_DEVELOPMENT
        return bPracticeMenu || bPracticing;
#else
        return false;
#endif
    }

    static bool ValidateSites(TConstArrayView<AFFWorkshopSite*> Candidates, bool bLegacy = false);
    bool InReach(const AActor& Site) const;
    EFFInteractionResult UseSite(AFFPlayerState& User, AFFWorkshopSite& Site);
    EFFInteractionResult UsePiece(AFFPlayerState& User, AFFCampPiece& Piece);
    static constexpr int32 MoonHerbId = 5;
    EFFInteractionResult UseTablet(AFFPlayerState& User, AFFRegionTablet& Stone);
    bool IsNight() const;
    void InitializeDay();
    void UpdateTime(float DeltaSeconds);
    void RefreshSites();
    void UpdateLighting();
    void WaitAtFire();
    void DrinkTonic();
    void UpdatePreparation();
    void NotifyAward(const FString& Message, uint16 Award, bool bCheckpoint = false);
    void LearnSpecialty(FKey Key);
    void DescribeProgress(FFFRegionView& View) const;
    void CloseMenu();
    void HandleKey(FKey Key);
    void DescribeMenu(FFFRegionView& View);
    void QueueKey(FKey Key);
    void Transfer(bool bDeposit);
    void Notify(const FString& Text);
    void Refresh();
    bool IsSafePosition(const FVector& Position, bool bRestoring = false) const;
    bool Save(bool bRecovery, bool bManual = false);
    bool HasPendingManualSave() const { return ManualSave.IsPending(); }
    void FinishManualSave();
    void ReportManualSaveFailure();
    void ReportSave(bool bRecovery, const FString& Snapshot);
    FString DescribeState() const;
    void Checkpoint(const FString& Message);
    void CombatKey(FKey Key);
    void RequestRoll();
    void ReleaseGuard();
    bool CanChallenge() const;
    bool AtBell() const;
    void ChallengeBoss();
    void BeginScene(uint8 Scene);
    void AdvanceScene(float DeltaSeconds);
    void CommitBell(bool bUseCopy = false);
    void DescribeBoss(FFFRegionView& View) const;
    void UpdateMine(float DeltaSeconds, bool bHadVigor);
    void Respawn(int32 Life);
    void Travel();
    bool FindLanding(bool bHome, FVector& Target) const;
    void StopAtLanding();
    EFFInteractionResult UseMinePiece(AFFCampPiece& Piece);
    bool AtLocker() const;
    void DescribeMine(FFFRegionView& View) const;
    void Load(bool bRecovery);
    FString GetSlot(bool bRecovery) const;
    void LogState(const TCHAR* Event) const;
};
