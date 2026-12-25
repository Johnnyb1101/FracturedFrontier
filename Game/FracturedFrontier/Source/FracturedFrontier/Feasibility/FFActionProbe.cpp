#include "Feasibility/FFActionProbe.h"

#include "Combat/FFCombatComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogFFActionProbe, Log, All);

namespace
{
    constexpr float SpellCost = 25.f;
    constexpr float CastWindup = .25f;
    constexpr float SpellCooldown = 2.f;
    constexpr float EffectDuration = 1.f;
    constexpr float RadiantDamageBonus = 12.f;

    struct FProbeCombatant
    {
        ACharacter* Actor = nullptr;
        UFFCombatComponent* Combat = nullptr;

        FProbeCombatant(UWorld& World, const FVector& Location, bool bEnemy)
        {
            FActorSpawnParameters Params;
            Params.ObjectFlags |= RF_Transient;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Actor = World.SpawnActor<ACharacter>(Location, FRotator::ZeroRotator, Params);
            if (Actor)
            {
                Actor->GetCharacterMovement()->DisableMovement();
                Combat = NewObject<UFFCombatComponent>(Actor);
                if (bEnemy)
                {
                    Combat->ConfigureEnemy();
                }
                Combat->RegisterComponent();
                Combat->SetComponentTickEnabled(false);
            }
        }

        ~FProbeCombatant()
        {
            if (IsValid(Actor))
            {
                Actor->Destroy();
            }
        }
    };

    class FRadiantEdgeProbe
    {
    public:
        explicit FRadiantEdgeProbe(UFFCombatComponent& InCombat)
            : Combat(InCombat),
              Staff(NewObject<USceneComponent>(Combat.GetOwner(), TEXT("ProbeStaff"), RF_Transient))
        {
            Staff->RegisterComponent();
        }

        void EquipStaff()
        {
            Staff->AttachToComponent(Combat.GetOwner()->GetRootComponent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
        }

        bool TryAttack()
        {
            return WindupRemaining <= 0.f && Combat.TryAttack();
        }

        bool TryCast()
        {
            if (!Combat.GetOwner()->HasAuthority() || !Combat.IsIdle() || !HasEquippedStaff()
                || Mana < SpellCost || CooldownRemaining > 0.f)
            {
                return false;
            }

            // An accepted cast spends mana and starts its cooldown, even if interrupted.
            Mana -= SpellCost;
            CooldownRemaining = SpellCooldown;
            WindupRemaining = CastWindup;
            return true;
        }

        void Advance(float Seconds)
        {
            while (Seconds > 0.f)
            {
                if (!Combat.IsIdle() || !HasEquippedStaff())
                {
                    WindupRemaining = 0.f;
                }

                // Split combat ticks at spell transitions so a sword sweep uses the bonus in force at impact.
                const float TimeToWindup = WindupRemaining > 0.f ? WindupRemaining : Seconds;
                const float TimeToExpiry = EffectRemaining > 0.f ? EffectRemaining : Seconds;
                const float Step = FMath::Min3(Seconds, TimeToWindup, TimeToExpiry);
                Combat.TickComponent(Step, LEVELTICK_All, &Combat.PrimaryComponentTick);
                Seconds -= Step;
                CooldownRemaining = FMath::Max(0.f, CooldownRemaining - Step);

                if (EffectRemaining > 0.f)
                {
                    EffectRemaining -= Step;
                    if (EffectRemaining <= 0.f)
                    {
                        Combat.SetBonuses(0.f, 0.f);
                    }
                }
                if (WindupRemaining > 0.f)
                {
                    WindupRemaining -= Step;
                    if (WindupRemaining <= 0.f)
                    {
                        EffectRemaining = EffectDuration;
                        Combat.SetBonuses(RadiantDamageBonus, 0.f);
                    }
                }
            }
        }

        float GetMana() const { return Mana; }
        bool HasEffect() const { return EffectRemaining > 0.f; }

    private:
        bool HasEquippedStaff() const
        {
            return Staff->IsRegistered() && Staff->GetAttachParent() == Combat.GetOwner()->GetRootComponent();
        }

        UFFCombatComponent& Combat;
        USceneComponent* Staff;
        float Mana = 3.f * SpellCost;
        float WindupRemaining = 0.f;
        float CooldownRemaining = 0.f;
        float EffectRemaining = 0.f;
    };
}

bool FFActionProbe::Run(UWorld* World)
{
    if (!IsValid(World) || !World->IsGameWorld() || World->GetNetMode() == NM_Client)
    {
        UE_LOG(LogFFActionProbe, Error, TEXT("S1 action probe FAIL: an authoritative game world is required"));
        return false;
    }

    // Only the crossing map or an isolated test world may run simulated melee sweeps.
    if (World->GetGameInstance() && UWorld::RemovePIEPrefix(World->GetOutermost()->GetName())
        != TEXT("/Game/FracturedFrontier/Tests/Feasibility/L_FFCrossing"))
    {
        return false;
    }
    const FProbeCombatant Caster(*World, FVector(0, 0, 10000), false);
    const FProbeCombatant Target(*World, FVector(145, 0, 10000), true);
    if (!Caster.Combat || !Target.Combat)
    {
        UE_LOG(LogFFActionProbe, Error, TEXT("S1 action probe FAIL: could not spawn both test combatants"));
        return false;
    }

    FRadiantEdgeProbe Probe(*Caster.Combat);
    UFFCombatComponent& Sword = *Caster.Combat;
    UFFCombatComponent& Defender = *Target.Combat;
    bool bPassed = true;
    const auto Check = [&bPassed](bool bCondition, const TCHAR* Description)
    {
        if (!bCondition)
        {
            UE_LOG(LogFFActionProbe, Error, TEXT("S1 action probe check failed: %s"), Description);
            bPassed = false;
        }
    };

    const float InitialMana = Probe.GetMana();
    Check(!Probe.TryCast() && Probe.GetMana() == InitialMana, TEXT("unequipped staff rejects casting without spending mana"));
    Probe.EquipStaff();

    const float InitialStamina = Sword.GetStamina();
    Check(Probe.TryAttack(), TEXT("native sword attack starts"));
    Check(Sword.GetStamina() == InitialStamina - Sword.GetAttackCost(false), TEXT("sword pays one stamina cost"));
    Check(!Probe.TryCast() && Probe.GetMana() == InitialMana, TEXT("sword windup blocks spell casting"));
    Probe.Advance(.125f);
    Sword.Interrupt(.125f);
    Probe.Advance(.75f);
    Check(Defender.GetHealth() == Defender.GetMaxHealth(), TEXT("interrupted sword windup deals no damage"));

    Check(Probe.TryAttack(), TEXT("sword can restart after interruption"));
    Probe.Advance(.75f);
    const float BaselineDamage = Defender.GetMaxHealth() - Defender.GetHealth();
    Check(BaselineDamage > 0.f, TEXT("native sword sweep damages the test target"));
    Defender.ResetCombat();

    Check(Probe.TryCast(), TEXT("equipped staff starts Radiant Edge windup"));
    Check(Probe.GetMana() == InitialMana - SpellCost, TEXT("spell pays one mana cost"));
    Check(!Probe.TryAttack() && !Probe.TryCast(), TEXT("spell windup blocks another action"));
    Probe.Advance(.125f);
    Check(!Probe.HasEffect(), TEXT("windup does not apply Radiant Edge early"));
    Sword.Interrupt(.125f);
    Probe.Advance(.25f);
    Check(Sword.IsIdle() && !Probe.HasEffect(), TEXT("native interruption cancels the pending spell"));
    Check(!Probe.TryCast() && Probe.GetMana() == InitialMana - SpellCost,
        TEXT("cooldown and mana spend survive cancellation"));
    Probe.Advance(SpellCooldown - .375f);

    Check(Probe.TryCast(), TEXT("spell can restart when cooldown expires"));
    Probe.Advance(CastWindup);
    Check(Probe.HasEffect(), TEXT("completed windup applies Radiant Edge"));
    Check(Probe.TryAttack(), TEXT("native sword attack starts with Radiant Edge active"));
    Probe.Advance(.75f);
    Check(Defender.GetMaxHealth() - Defender.GetHealth() == BaselineDamage + RadiantDamageBonus,
        TEXT("Radiant Edge increases actual sword damage"));
    Defender.ResetCombat();

    Probe.Advance(.125f);
    Check(Probe.HasEffect() && Probe.TryAttack(), TEXT("sword windup can begin before the effect expires"));
    Probe.Advance(.75f);
    Check(!Probe.HasEffect() && Defender.GetMaxHealth() - Defender.GetHealth() == BaselineDamage,
        TEXT("effect expires during a long tick before the second sword reaches its active window"));

    Probe.Advance(.125f);
    Check(Probe.TryCast() && Probe.GetMana() == 0.f, TEXT("third cast spends remaining mana"));
    Probe.Advance(SpellCooldown);
    Check(!Probe.TryCast(), TEXT("insufficient mana blocks casting after cooldown"));

    UE_LOG(LogFFActionProbe, Display, TEXT("S1 action probe %s (base sword damage %.1f, Radiant Edge bonus %.1f)"),
        bPassed ? TEXT("PASS") : TEXT("FAIL"), BaselineDamage, RadiantDamageBonus);
    return bPassed;
}

bool UFFActionProbeLibrary::RunActionProbe(const UObject* WorldContextObject)
{
    UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
    return FFActionProbe::Run(World);
}
