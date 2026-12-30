#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Inventory/FFInventory.h"
#include "Region/FFBellCourt.h"
#include "FFMineEncounter.generated.h"

class ACharacter;
class AFracturedFrontierCharacter;
class AFFPlayerState;
class UFFCombatComponent;
class UFFDuelPresentation;
class UFFRollPresentation;
enum class EFFCombatResult : uint8;

enum class EFFMineOutcome : uint8 { None, Victory, Death, Retreat };

/** Owns regional combat, including sword use between the gallery and bell court duels. */
UCLASS()
class UFFMineEncounter : public UActorComponent
{
    GENERATED_BODY()

public:
    UFFMineEncounter();
    void Initialize(AFracturedFrontierCharacter& LocalPlayer, AFFPlayerState& LocalState);
    void SetPreparation(float ExtraStamina, float ExtraHealth, bool bVigor);
    const FFFInventory& GetCombatInventory() const;
    void RefreshExplorationSword(bool bDrawn);
#if UE_BUILD_DEVELOPMENT
    bool EquipPracticeSword(int32 Quality);
    void EquipPracticeBuckler(bool bEquipped);
    void RefillPracticeVitals();
    void EndPractice();
#endif
    bool Start(bool bNight = false);
    bool StartBoss();
    bool IsBoss() const { return bFighting && bBossFight; }
    bool IsSecondPhase() const;
    bool AwaitingTransition() const;
    void ResumeBoss();
    ACharacter* BossActor() const;
    FVector EnemyLocation() const;
    int32 HazardParity() const { return IsSecondPhase() ? Shock.Parity() : INDEX_NONE; }
    float HazardProgress() const { return IsSecondPhase() ? Shock.Progress() : 0.f; }
    void Strike(bool bHeavy);
    void CancelFollowUpForDefense();
    void Guard(bool bHeld);
    bool Dodge();
    bool IsRolling() const;
    bool IsBusy() const;
    bool IsFighting() const { return bFighting; }
    bool IsNightFight() const { return bFighting && bNightFight; }
    void Reset(float Health = 100.f);
    float Health() const;
    float Stamina() const;
    float EnemyHealth() const;
    FString Cue() const;
    EFFMineOutcome Update(float DeltaSeconds);

protected:
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
#if UE_BUILD_DEVELOPMENT
    TOptional<FFFInventory> PracticeItems;
    bool bPracticeBuckler = false;
#endif
    FFFInventory& EditCombatInventory();
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFCombatFollowUpTest;
#endif
    void UpdateFollowUp(float DeltaSeconds);
    bool StartFight(bool bNight, bool bBoss);
    bool CanControlFight() const;
    bool CanUseSword() const;
    void StartStrike(bool bHeavy, bool bLink);
    void FaceSwordDirection();
    void SetCombatFacing(bool bEnabled);
    void UpdatePlayer(float DeltaSeconds);
    void UpdateOpponent(float DeltaSeconds);
    void FaceOpponent();
    void OnCombatResult(UFFCombatComponent* Attacker, UFFCombatComponent* Defender, EFFCombatResult Result);
    void Finish(EFFMineOutcome Outcome);
    void ClearEnemy();
    void ClearPlayerPresentation();
    void EnsurePlayerPresentation();

    UPROPERTY()
    TSubclassOf<ACharacter> OpponentClass;

    UPROPERTY(Transient)
    TObjectPtr<UFFCombatComponent> PlayerCombat;

    UPROPERTY(Transient)
    TObjectPtr<UFFCombatComponent> EnemyCombat;

    UPROPERTY(Transient)
    TObjectPtr<UFFDuelPresentation> PlayerPresentation;

    UPROPERTY(Transient)
    TObjectPtr<UFFRollPresentation> RollPresentation;

    TWeakObjectPtr<AFracturedFrontierCharacter> Player;
    TWeakObjectPtr<AFFPlayerState> State;
    TWeakObjectPtr<ACharacter> Enemy;
    enum class EFollowUp : uint8 { None, Light, Heavy };
    EFollowUp FollowUp = EFollowUp::None;
    uint64 DefenseFrame = MAX_uint64;
    EFFMineOutcome PendingOutcome = EFFMineOutcome::None;
    ECollisionResponse SavedCameraResponse = ECR_Ignore;
    bool bFighting = false;
    bool bNightFight = false;
    bool bBossFight = false;
    FFBellCourt::FShock Shock;
    bool bPlayerMovementDisabled = false;
    TOptional<bool> SavedMovementFacing;
    float NextAttack = 0.f;
    float CorpseTime = 0.f;
    int32 AttackCount = 0;
};
