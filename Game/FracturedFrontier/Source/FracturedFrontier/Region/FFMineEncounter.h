#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "FFMineEncounter.generated.h"

class ACharacter;
class AFracturedFrontierCharacter;
class AFFPlayerState;
class UFFCombatComponent;
class UFFDuelPresentation;
class UFFRollPresentation;
enum class EFFCombatResult : uint8;

enum class EFFMineOutcome : uint8 { None, Victory, Death, Retreat };

/** Controls the optional gallery fight. The region session applies its outcome. */
UCLASS()
class UFFMineEncounter : public UActorComponent
{
    GENERATED_BODY()

public:
    UFFMineEncounter();
    void Initialize(AFracturedFrontierCharacter& LocalPlayer, AFFPlayerState& LocalState);
    void SetPreparation(float ExtraStamina, float ExtraHealth, bool bVigor);
    bool Start(bool bNight = false);
    void Strike(bool bHeavy);
    void Guard(bool bHeld);
    bool Dodge();
    bool IsRolling() const;
    bool IsBusy() const { return bFighting || IsRolling(); }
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
    bool CanControlFight() const;
    void UpdateOpponent(float DeltaSeconds);
    void FaceOpponent();
    void OnCombatResult(UFFCombatComponent* Attacker, UFFCombatComponent* Defender, EFFCombatResult Result);
    void Finish(EFFMineOutcome Outcome);
    void ClearEnemy();
    void ClearPlayerPresentation();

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
    EFFMineOutcome PendingOutcome = EFFMineOutcome::None;
    ECollisionResponse SavedCameraResponse = ECR_Ignore;
    bool bFighting = false;
    bool bNightFight = false;
    bool bPlayerMovementDisabled = false;
    bool bOrientPlayerToMovement = true;
    float NextAttack = 0.f;
    float CorpseTime = 0.f;
    int32 AttackCount = 0;
};
