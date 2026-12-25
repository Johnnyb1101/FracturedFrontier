#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "FFDuelArena.generated.h"

class ACharacter;
class AFFPlayerState;
class AFFHomesteadDirector;
class AFFWorkshop;
class UFFCombatComponent;
class UFFDuelHUD;
class UInputAction;
enum class EFFCombatResult : uint8;

enum class EFFDuelState : uint8 { Ready, Fighting, Won, Lost };

/** One authored, single-player encounter. Other maps keep their original pawn and controls. */
UCLASS()
class AFFDuelArena : public AActor
{
    GENERATED_BODY()

public:
    AFFDuelArena();
    virtual void Tick(float DeltaSeconds) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    friend class AFFWorkshop;
    friend class AFFHomesteadDirector;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFHomesteadPlayTest;
    friend class FFFDuelPlayTest;
    friend class FFFWorkshopPlayTest;
#endif

    UPROPERTY(EditInstanceOnly, Category="Duel")
    TObjectPtr<AFFWorkshop> Workshop;

    UPROPERTY(EditInstanceOnly, Category="Duel")
    TObjectPtr<AFFHomesteadDirector> Homestead;

    UPROPERTY(EditInstanceOnly, Category="Duel")
    TSubclassOf<UFFDuelHUD> HUDClass;

    UPROPERTY(EditInstanceOnly, Category="Opponent")
    TSubclassOf<ACharacter> OpponentClass;

    UPROPERTY(EditAnywhere, Category="Opponent", meta=(ClampMin="1"))
    float PursuitSpeed = 215.f;

    UPROPERTY(EditAnywhere, Category="Opponent", meta=(ClampMin="0"))
    float PauseBetweenAttacks = .48f;

    UPROPERTY(EditInstanceOnly, Category="Actions")
    TObjectPtr<UInputAction> ChallengeAction;

    UPROPERTY(EditInstanceOnly, Category="Actions")
    TObjectPtr<UInputAction> LightStrikeAction;

    UPROPERTY(EditInstanceOnly, Category="Actions")
    TObjectPtr<UInputAction> HeavyStrikeAction;

    UPROPERTY(EditInstanceOnly, Category="Actions")
    TObjectPtr<UInputAction> GuardAction;

    UPROPERTY(EditInstanceOnly, Category="Actions")
    TObjectPtr<UInputAction> DodgeAction;

    UPROPERTY(Transient)
    TObjectPtr<UFFDuelHUD> HUD;

    UPROPERTY(Transient)
    TObjectPtr<UFFCombatComponent> PlayerCombat;

    UPROPERTY(Transient)
    TObjectPtr<UFFCombatComponent> EnemyCombat;

    TWeakObjectPtr<ACharacter> Player;
    TWeakObjectPtr<ACharacter> Enemy;
    TWeakObjectPtr<AFFPlayerState> State;
    TWeakObjectPtr<APlayerController> PC;
    FTransform Home;
    EFFDuelState Round = EFFDuelState::Ready;
    FString Slot = TEXT("FF_Test_Duel");
    FString Feedback;
    float FeedbackTime = 0.f;
    float NextAttack = 0.f;
    float BaseHealth = 0.f;
    float HUDDelay = 0.f;
    int32 AttackNumber = 0;
    bool bShowSkills = false;
    bool bRollRequested = false;
    TArray<FKey, TInlineAllocator<7>> MenuKeys;

    void QueueMenuKey(FKey Key);
    void ResetArena(float Health = -1.f, const FVector* Arrival = nullptr);
    void Challenge();
    void UpdateOpponent(float DeltaSeconds);
    void FaceOpponent();
    void Strike(bool bHeavy);
    void Guard();
    void ReleaseGuard();
    void Dodge();
    void OnResult(UFFCombatComponent* Attacker, UFFCombatComponent* Defender, EFFCombatResult Result);
    void RefreshBonuses();
    void ToggleSkills();
    void Purchase(FKey Key);
    void Save(bool bRecovery = false);
    void Load(bool bRecovery = false);
    void Notify(const FString& Message);
    bool CanFight() const;
};
