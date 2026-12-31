#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FFCombatComponent.generated.h"

class UFFCombatComponent;
struct FFFSwordStrike;

enum class EFFCombatPhase : uint8
{
    Idle, Windup, Active, Recovery, Guard, Dodge, Stagger, Dead, Paused
};

enum class EFFCombatResult : uint8
{
    Hit, Blocked, Parried, GuardBroken, Dodged, Killed
};

enum class EFFLightCut : uint8
{
    None, Opening, Reverse, Descending
};

/** The accepted world-space sample, even when a frame crossed the entire swing. */
struct FFFSwordContact
{
    FVector Base;
    FVector Tip;
    FVector ImpactPoint;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FFFOnSwordContact, EFFCombatResult, const FFFSwordContact&);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FFFOnCombatResult, UFFCombatComponent*, UFFCombatComponent*, EFFCombatResult);
DECLARE_MULTICAST_DELEGATE_OneParam(FFFOnCombatDeath, UFFCombatComponent*);

/** Local sword combat. The native clock owns hit windows, independent of animation notifies. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class FRACTUREDFRONTIER_API UFFCombatComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UFFCombatComponent();
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

    void ConfigureEnemy() { Fighter = EFighter::Duelist; }
    void ConfigureWarden() { Fighter = EFighter::Warden; }
    void ConfigureBellbreaker();
    bool IsSecondPhase() const { return bSecondPhase; }
    void ResumeAfterFracture();
    void ShockFloor(UFFCombatComponent& Target, float ContactOffset);
    void SetBonuses(float DamageBonus, float MaxStaminaBonus, float MaxHealthBonus = 0.f,
        float StaminaRegenMultiplier = 1.f);
    void SetDamageBonus(float DamageBonus);
    void ResetCombat(float NewHealth = -1.f);
#if UE_BUILD_DEVELOPMENT
    void SuspendJourney();
    void RefillPracticeVitals();
    void ResumeJourney();
#endif
    bool TryAttack(bool bHeavy = false);
    /** Only a queued light can overlap the previous cut's recovery. */
    bool IsLightLinkReady() const;
    bool TryLightLink();
    float GetFollowUpDelay(bool bHeavy) const;
    /** 1 at the earliest handoff, 0 after full recovery. */
    float GetLightLinkFraction() const { return bSwordAction ? LightLinkFraction : 0.f; }
    bool StartGuard();
    void StopGuard();
    /** Active fights supply the current input for this tick only. */
    void SetRollGuardHeld(bool bHeld) { bRollGuardHeld = bHeld && IsRollCommitted(); }
    bool TryDodge(FVector WorldDirection);
    bool DrainSprintStamina(float Seconds);
    void Interrupt(float Seconds);

    float GetHealth() const { return Health; }
    float GetMaxHealth() const { return MaxHealth; }
    float GetStamina() const { return static_cast<float>(Stamina); }
    float GetMaxStamina() const { return MaxStamina; }
    float GetReach() const { return IsEnemy() ? 155.f : 160.f; }
    float GetAttackCost(bool bHeavy) const;
    EFFCombatPhase GetPhase() const { return Phase; }
    float GetPhaseProgress() const;
    float GetRecoveryRemaining() const;
    bool IsIdleAfterRecovery() const { return IsIdle() && bRecovered; }
    bool IsAlive() const { return Phase != EFFCombatPhase::Dead; }
    bool IsIdle() const { return Phase == EFFCombatPhase::Idle; }
    bool IsAttacking() const { return bSwordAction; }
    bool IsHeavyAttack() const { return bSwordAction && bHeavyAttack; }
    bool IsThrustAttack() const { return IsHeavyAttack() && !IsEnemy(); }
    bool IsOverheadAttack() const { return (IsHeavyAttack() && IsBellbreaker()) || GetLightCut() == EFFLightCut::Descending; }
    EFFLightCut GetLightCut() const { return bSwordAction ? LightCut : EFFLightCut::None; }
    EFFLightCut GetContinuableLightCut() const;
    bool IsGuarding() const { return Phase == EFFCombatPhase::Guard; }
    bool IsDodging() const { return Phase == EFFCombatPhase::Dodge; }
    bool IsRollCommitted() const { return IsDodging() || (Phase == EFFCombatPhase::Recovery && !bSwordAction); }
    bool AllowsMovement() const { return IsIdle() || IsGuarding() || (IsRollCommitted() && !IsDodging()); }
    /** Filter this frame's player input before character movement consumes it. */
    void ApplyMovementLimits();
    FVector GetDodgeDirection() const { return IsRollCommitted() ? DodgeDirection : FVector::ZeroVector; }
    float GetRollExitSpeed() const;
    bool IsInvulnerable() const;
    bool IsParrying() const;
    /** The committed blade path, held at its first or last sample outside the active window. */
    void GetBladeEndpoints(FVector& Base, FVector& Tip) const;

    /** Defender-only visual feedback. Misses, dodges and floor shocks have no blade contact. */
    FFFOnSwordContact OnSwordContact;
    /** Both participants receive (attacker, defender, outcome). Only the victim receives OnDeath(killer). */
    FFFOnCombatResult OnCombatResult;
    FFFOnCombatDeath OnDeath;

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
#if UE_BUILD_DEVELOPMENT
    struct FJourneyVitals
    {
        float Health;
        double Stamina;
        float HealthDelay;
        float StaminaDelay;
        float ParryCooldown;
    };
    TOptional<FJourneyVitals> JourneyVitals;
#endif
    const FFFSwordStrike& Strike(bool bHeavy) const;
    void BladeSegment(const FVector& Origin, float Alpha, FVector& Base, FVector& Tip) const;
    void EnterPhase(EFFCombatPhase Next, float Duration = 0.f);
    bool CanSpend(float Cost) const;
    bool StartAttack(bool bHeavy, EFFLightCut Previous);
    void Spend(float Cost);
    void AdvanceStamina(float Seconds);
    void AdvanceClocks(float Seconds);
    void RecordGuardStart(float FrameOffset);
    void MoveRoll(float Seconds);
    void SweepBlade(float From, float To, const FVector& StartOrigin, const FVector& EndOrigin,
        float StartOffset, float Seconds);
    void ResolveContact(UFFCombatComponent& Defender, float ContactOffset, const FFFSwordContact* Contact);
    EFFCombatResult ReceiveStrike(UFFCombatComponent& Source, float ContactOffset, bool bFloorShock);

    float Health = 100.f;
    float MaxHealth = 100.f;
    // Small per-frame sprint costs must accumulate accurately even at high frame rates.
    double Stamina = 100.;
    float MaxStamina = 100.f;
    float BonusDamage = 0.f;
    float StaminaRegenerationMultiplier = 1.f;
    float StaminaDelay = 0.f;
    float HealthDelay = 0.f;
    float ParryCooldown = 0.f;
    enum class EFighter : uint8 { Player, Duelist, Warden, Bellbreaker };
    EFighter Fighter = EFighter::Player;
    bool IsEnemy() const { return Fighter != EFighter::Player; }
    bool IsBellbreaker() const { return Fighter == EFighter::Bellbreaker; }
    bool bSecondPhase = false;
    bool bParryReady = false;
    bool bPaidGuard = false;
    bool bRollGuardHeld = false;
    double GuardTickTime = -1.;
    float GuardFrameOffset = 0.f;
    float GuardAgeAtFrameStart = 0.f;
    double GuardStaminaAtFrameStart = 0.;
    float GuardDelayAtFrameStart = 0.f;

    EFFCombatPhase Phase = EFFCombatPhase::Idle;
    float PhaseTime = 0.f;
    float PhaseDuration = 0.f;
    bool bRecovered = false;
    bool bSwordAction = false;
    bool bHeavyAttack = false;
    EFFLightCut LightCut = EFFLightCut::None;
    float LightLinkFraction = 0.f;
    FVector SwingForward = FVector::ForwardVector;
    FVector PreviousOrigin = FVector::ZeroVector;
    FVector DodgeDirection = FVector::ZeroVector;
    bool bEndedRollTravel = false;
    double DodgeTickTime = -1.;
    float DodgeAgeAtFrameStart = 0.f;
    TSet<TWeakObjectPtr<AActor>> StruckActors;
};
