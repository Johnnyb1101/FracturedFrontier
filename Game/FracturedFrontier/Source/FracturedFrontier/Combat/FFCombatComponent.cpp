#include "Combat/FFCombatComponent.h"

#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

struct FFFSwordStrike
{
    float Windup;
    float Active;
    float Recovery;
    float Damage;
    float Cost;
};

namespace
{
    constexpr FFFSwordStrike PlayerLight{.18f, .14f, .32f, 24.f, 22.f};
    // 170 ms of follow-through plus the next 180 ms draw between active swings.
    constexpr float LightLinkRecovery = .17f;
    constexpr FFFSwordStrike PlayerHeavy{.46f, .20f, .48f, 44.f, 38.f};
    constexpr FFFSwordStrike EnemyLight{.70f, .20f, .56f, 18.f, 16.f};
    constexpr FFFSwordStrike EnemyHeavy{1.05f, .26f, .74f, 31.f, 28.f};
    constexpr FFFSwordStrike BellSweep{.65f, .20f, .38f, 18.f, 16.f};
    constexpr FFFSwordStrike BellOverhead{1.35f, .26f, 1.60f, 31.f, 28.f};
    constexpr float ShockDamage = 18.f;
    constexpr float GuardCost = 5.f;
    constexpr float StaminaRecoveryPerSecond = 26.f;
    constexpr float GuardRecoveryScale = .5f;
    constexpr float ParryWindow = .24f;
    constexpr float LightChainGrace = .30f;
    constexpr float DodgeCost = 28.f;
    constexpr double SprintCostPerSecond = 5.;
    constexpr float DodgeDuration = .40f;
    constexpr float DodgeDistance = 340.f;
    constexpr float DodgeLaunchSpeed = 1050.f;
    constexpr float DodgeExitSpeed = 750.f;
    constexpr float DodgeRecovery = .20f;
    // Accumulating frame deltas as floats can undershoot an exact boundary by a fraction of a microsecond.
    constexpr float PhaseClockTolerance = .0000005f;
    constexpr float BladeRadius = 10.f;
    constexpr float HalfArc = 60.f;
    constexpr float HiltDistance = 40.f;
    // The player heavy follows the approved forward thrust. Keep the reach cap
    // and move the point into it, rather than rotating a full-length radial sweep.
    constexpr float ThrustAdvance = 84.f;
    constexpr float ThrustSideOffset = 12.f;
    constexpr float ThrustBladeSpan = 80.f;
    const FVector ChestOffset(0, 0, 12);

    float ThrustTravel(float Alpha)
    {
        // Approximate the authored lunge's progressive acceleration and braking
        // in the active third, not the animation's display-time seconds.
        constexpr float Mid = 16.f / 30.f;
        return Alpha < Mid
            ? FMath::CubicInterp(0.f, .267f, .64f, .8f, Alpha / Mid)
            : FMath::CubicInterp(.64f, .7f, 1.f, 0.f, (Alpha - Mid) / (1.f - Mid));
    }

    bool InDodgeWindow(float Age)
    {
        return Age + PhaseClockTolerance >= .04f && Age + PhaseClockTolerance < .28f;
    }

    float RollTravelAt(float Age)
    {
        // Every roll eases from the same push-off to sprint speed. Held movement
        // caps the handoff at the current walk or sprint speed during recovery.
        const float T = FMath::Clamp(Age / DodgeDuration, 0.f, 1.f);
        return FMath::CubicInterp(0.f, DodgeLaunchSpeed * DodgeDuration,
            DodgeDistance, DodgeExitSpeed * DodgeDuration, T);
    }

    bool InParryWindow(float Age)
    {
        return Age + PhaseClockTolerance >= 0.f && Age + PhaseClockTolerance < ParryWindow;
    }

    bool CanMoveRoll(const ACharacter& Character)
    {
        const auto* Movement = Character.GetCharacterMovement();
        // Unpossessed characters can still be in MOVE_None before the world starts.
        return Movement->IsMovingOnGround() || (!Character.HasActorBegunPlay() && Movement->MovementMode == MOVE_None);
    }
}

UFFCombatComponent::UFFCombatComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
}

void UFFCombatComponent::ConfigureBellbreaker()
{
    Fighter = EFighter::Bellbreaker;
    MaxHealth = 200.f;
    ResetCombat();
}

void UFFCombatComponent::ResumeAfterFracture()
{
    if (Phase == EFFCombatPhase::Paused)
    {
        bSecondPhase = IsBellbreaker();
        EnterPhase(EFFCombatPhase::Idle);
    }
}

void UFFCombatComponent::BladeSegment(const FVector& Origin, float Alpha, FVector& Base, FVector& Tip) const
{
    if (IsThrustAttack())
    {
        const float Travel = ThrustTravel(Alpha);
        const FVector Right = FVector::CrossProduct(FVector::UpVector, SwingForward);
        const float Forward = GetReach() - ThrustAdvance * (1.f - Travel);
        Tip = Origin + SwingForward * Forward + Right * (ThrustSideOffset * (1.f - Travel));
        const FVector Direction = (SwingForward * ThrustAdvance - Right * ThrustSideOffset).GetSafeNormal();
        // Only the exposed blade ahead of the body is dangerous, not the draw
        // behind the capsule. The hilt advances with the point during the lunge.
        const double Span = FMath::Min<double>(ThrustBladeSpan, (Forward - 12.f) / FVector::DotProduct(Direction, SwingForward));
        Base = Tip - Direction * Span;
        return;
    }
    FVector Axis = FVector::UpVector;
    float Angle = FMath::Lerp(HalfArc, -HalfArc, Alpha);
    if (IsOverheadAttack())
    {
        Axis = FVector::CrossProduct(SwingForward, FVector::UpVector);
        if (GetLightCut() == EFFLightCut::Descending && Alpha > .5f)
        {
            // Carry center speed into the follow-through, then brake above the floor.
            // At full reach a 60-degree drop would drive the tip 31 cm underground.
            Angle = FMath::CubicInterp(0.f, -HalfArc, -36.f, 0.f, 2.f * Alpha - 1.f);
        }
    }
    else if (GetLightCut() == EFFLightCut::Reverse)
    {
        Axis = -FVector::UpVector.RotateAngleAxis(48.f, SwingForward);
    }
    const FVector Direction = SwingForward.RotateAngleAxis(Angle, Axis);
    Base = Origin + Direction * HiltDistance;
    Tip = Origin + Direction * GetReach();
}

const FFFSwordStrike& UFFCombatComponent::Strike(bool bHeavy) const
{
    if (IsBellbreaker())
    {
        return bHeavy ? BellOverhead : BellSweep;
    }
    if (IsEnemy())
    {
        return bHeavy ? EnemyHeavy : EnemyLight;
    }
    return bHeavy ? PlayerHeavy : PlayerLight;
}

float UFFCombatComponent::GetAttackCost(bool bHeavy) const
{
    return Strike(bHeavy).Cost;
}

void UFFCombatComponent::SetBonuses(float DamageBonus, float MaxStaminaBonus, float MaxHealthBonus,
    float StaminaRegenMultiplier)
{
    SetDamageBonus(DamageBonus);
    MaxStamina = 100.f + FMath::Max(0.f, MaxStaminaBonus);
    MaxHealth = 100.f + FMath::Max(0.f, MaxHealthBonus);
    StaminaRegenerationMultiplier = FMath::Max(0.f, StaminaRegenMultiplier);
    Stamina = FMath::Min<double>(Stamina, MaxStamina);
    Health = FMath::Min(Health, MaxHealth);
}

void UFFCombatComponent::SetDamageBonus(float DamageBonus)
{
    BonusDamage = FMath::Max(0.f, DamageBonus);
}

void UFFCombatComponent::ResetCombat(float NewHealth)
{
    DodgeTickTime = -1.;
    LightCut = EFFLightCut::None;
    EnterPhase(EFFCombatPhase::Idle);
    Health = NewHealth < 0.f ? MaxHealth : NewHealth == 0.f ? 1.f : FMath::Min(NewHealth, MaxHealth);
    bSecondPhase = false;
    if (IsBellbreaker()) { Health = FMath::Max(Health, MaxHealth * .5f); }
    Stamina = MaxStamina;
    StaminaDelay = ParryCooldown = 0.f;
    HealthDelay = 7.f;
}

#if UE_BUILD_DEVELOPMENT
void UFFCombatComponent::SuspendJourney()
{
    check(IsIdle() && !JourneyVitals);
    JourneyVitals = FJourneyVitals{Health, Stamina, HealthDelay, StaminaDelay, ParryCooldown};
}

void UFFCombatComponent::RefillPracticeVitals()
{
    if (JourneyVitals && IsAlive())
    {
        Health = MaxHealth;
        Stamina = MaxStamina;
    }
}

void UFFCombatComponent::ResumeJourney()
{
    check(JourneyVitals);
    ResetCombat(JourneyVitals->Health);
    Stamina = JourneyVitals->Stamina;
    HealthDelay = JourneyVitals->HealthDelay;
    StaminaDelay = JourneyVitals->StaminaDelay;
    ParryCooldown = JourneyVitals->ParryCooldown;
    JourneyVitals.Reset();
}
#endif

void UFFCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ResetCombat();
    Super::EndPlay(EndPlayReason);
}

void UFFCombatComponent::EnterPhase(EFFCombatPhase Next, float Duration)
{
    bEndedRollTravel = false;
    bRecovered = false;
    Phase = Next;
    PhaseTime = 0.f;
    PhaseDuration = Duration;
    bParryReady = false;
    bPaidGuard = false;
    bRollGuardHeld = false;
    if (Next != EFFCombatPhase::Active)
    {
        StruckActors.Reset();
    }
    if (Next != EFFCombatPhase::Active && Next != EFFCombatPhase::Recovery)
    {
        bSwordAction = Next == EFFCombatPhase::Windup;
        // Only a completed sword recovery can carry a cut into the next idle period.
        if (Next != EFFCombatPhase::Idle) { LightCut = EFFLightCut::None; }
    }
}

float UFFCombatComponent::GetPhaseProgress() const
{
    const float Duration = IsGuarding() ? ParryWindow : PhaseDuration;
    return Duration > 0.f ? FMath::Clamp(PhaseTime / Duration, 0.f, 1.f) : 0.f;
}

void UFFCombatComponent::ApplyMovementLimits()
{
    if (AllowsMovement()) { return; }
    auto* Character = Cast<ACharacter>(GetOwner());
    if (!Character) { return; }
    const FVector Input = Character->ConsumeMovementInputVector().GetClampedToMaxSize(1.);
    Character->StopJumping();
    if (!IsAttacking() || IsEnemy() || Input.IsNearlyZero()) { return; }

    // Scale analog input so normal braking, collisions and acceleration still
    // govern travel. Light cuts keep a short stride. Plant before the thrust.
    const bool bHeavy = IsHeavyAttack();
    const float Contact = bHeavy ? 0.f : .38f;
    const float Progress = GetPhaseProgress();
    float Scale = Contact;
    if (Phase == EFFCombatPhase::Windup)
    {
        // A chained cut picks up at the previous cut's actual recovery speed.
        const float Recovered = 1.f - GetLightLinkFraction() * (PlayerLight.Recovery - LightLinkRecovery) / PlayerLight.Recovery;
        const float Entry = FMath::Lerp(Contact, 1.f, FMath::SmoothStep(0.f, 1.f, Recovered));
        Scale = FMath::Lerp(Entry, Contact, FMath::SmoothStep(0.f, bHeavy ? .8f : 1.f, Progress));
    }
    else if (Phase == EFFCombatPhase::Recovery)
    {
        Scale = FMath::Lerp(Contact, 1.f, FMath::SmoothStep(bHeavy ? .15f : 0.f, 1.f, Progress));
    }
    // Restore only input already accepted by the pawn, including forced input.
    if (Scale > 0.f) { Character->AddMovementInput(Input, Scale, true); }
}

float UFFCombatComponent::GetRecoveryRemaining() const
{
    return Phase == EFFCombatPhase::Recovery ? FMath::Max(0.f, PhaseDuration - PhaseTime) : 0.f;
}

float UFFCombatComponent::GetFollowUpDelay(bool bHeavy) const
{
    if (!bHeavy && Phase == EFFCombatPhase::Recovery &&
        (GetLightCut() == EFFLightCut::Opening || GetLightCut() == EFFLightCut::Reverse))
    {
        return FMath::Max(0.f, LightLinkRecovery - PhaseTime);
    }
    return GetRecoveryRemaining();
}

bool UFFCombatComponent::CanSpend(float Cost) const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    return Stamina >= Cost && IsValid(Character) && Character->HasAuthority()
        && !Character->GetCharacterMovement()->IsFalling();
}

void UFFCombatComponent::Spend(float Cost)
{
    Stamina = FMath::Max(0., Stamina - Cost);
    StaminaDelay = .65f;
    HealthDelay = 7.f;
}

bool UFFCombatComponent::DrainSprintStamina(float Seconds)
{
    if (Seconds > 0.f && GetOwner()->HasAuthority() && AllowsMovement())
    {
        Stamina = FMath::Max(0., Stamina - SprintCostPerSecond * Seconds);
        StaminaDelay = .65f;
    }
    return Stamina > 0.;
}

EFFLightCut UFFCombatComponent::GetContinuableLightCut() const
{
    return IsIdleAfterRecovery() && PhaseTime <= LightChainGrace + PhaseClockTolerance
        ? LightCut : EFFLightCut::None;
}

bool UFFCombatComponent::TryAttack(bool bHeavy)
{
    return IsIdle() && StartAttack(bHeavy, GetContinuableLightCut());
}

bool UFFCombatComponent::IsLightLinkReady() const
{
    return Phase == EFFCombatPhase::Recovery && (GetLightCut() == EFFLightCut::Opening
        || GetLightCut() == EFFLightCut::Reverse) && PhaseTime + PhaseClockTolerance >= LightLinkRecovery;
}

bool UFFCombatComponent::TryLightLink()
{
    return IsLightLinkReady() && StartAttack(false, LightCut);
}

bool UFFCombatComponent::StartAttack(bool bHeavy, EFFLightCut Previous)
{
    const FFFSwordStrike& Attack = Strike(bHeavy);
    if (!CanSpend(Attack.Cost))
    {
        return false;
    }
    // Preserve the point of departure for the animation before the phase changes.
    LightLinkFraction = FMath::Clamp(GetRecoveryRemaining() / (PlayerLight.Recovery - LightLinkRecovery), 0.f, 1.f);
    Spend(Attack.Cost);
    bHeavyAttack = bHeavy;
    SwingForward = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
    PreviousOrigin = GetOwner()->GetActorLocation() + ChestOffset;
    EnterPhase(EFFCombatPhase::Windup, Attack.Windup);
    if (!IsEnemy() && !bHeavy)
    {
        LightCut = Previous == EFFLightCut::Opening ? EFFLightCut::Reverse
            : Previous == EFFLightCut::Reverse ? EFFLightCut::Descending : EFFLightCut::Opening;
    }
    return true;
}

bool UFFCombatComponent::StartGuard()
{
    if (!IsIdle() || !CanSpend(GuardCost))
    {
        return false;
    }
    Spend(GuardCost);
    EnterPhase(EFFCombatPhase::Guard);
    bPaidGuard = true;
    GuardTickTime = -1.;
    bParryReady = ParryCooldown <= 0.f;
    if (bParryReady)
    {
        ParryCooldown = .75f;
    }
    return true;
}

void UFFCombatComponent::StopGuard()
{
    bRollGuardHeld = false;
    if (IsGuarding())
    {
        EnterPhase(EFFCombatPhase::Idle);
    }
}

bool UFFCombatComponent::IsParrying() const
{
    return IsGuarding() && bParryReady && InParryWindow(PhaseTime);
}

bool UFFCombatComponent::TryDodge(FVector WorldDirection)
{
    // Only a fresh guard paid an opening cost to credit toward this roll.
    const float Cost = bPaidGuard ? DodgeCost - GuardCost : DodgeCost;
    if ((!IsIdle() && !IsGuarding()) || !CanSpend(Cost) || WorldDirection.ContainsNaN())
    {
        return false;
    }
    ACharacter* Character = CastChecked<ACharacter>(GetOwner());
    if (!CanMoveRoll(*Character))
    {
        return false;
    }
    Spend(Cost);
    DodgeTickTime = -1.;
    DodgeDirection = WorldDirection.GetSafeNormal2D();
    if (DodgeDirection.IsNearlyZero())
    {
        DodgeDirection = -GetOwner()->GetActorForwardVector().GetSafeNormal2D();
    }
    Character->StopJumping();
    Character->ConsumeMovementInputVector();
    Character->GetCharacterMovement()->StopMovementImmediately();
    EnterPhase(EFFCombatPhase::Dodge, DodgeDuration);
    return true;
}

float UFFCombatComponent::GetRollExitSpeed() const
{
    return bEndedRollTravel ? DodgeExitSpeed : 0.f;
}

void UFFCombatComponent::MoveRoll(float Seconds)
{
    ACharacter* Character = CastChecked<ACharacter>(GetOwner());
    auto* Movement = Character->GetCharacterMovement();
    float PreviousDistance = RollTravelAt(PhaseTime - Seconds);
    // Short swept moves let CharacterMovement follow changing ramps and stop driving at a ledge.
    while (Seconds > 0.f && IsDodging() && CanMoveRoll(*Character))
    {
        const float Step = FMath::Min(Seconds, .025f);
        Seconds -= Step;
        const float Distance = RollTravelAt(PhaseTime - Seconds);
        const FVector Velocity = DodgeDirection * ((Distance - PreviousDistance) / Step);
        PreviousDistance = Distance;
        Movement->MoveSmooth(Velocity, Step);
        if (Movement->IsMovingOnGround())
        {
            Movement->FindFloor(Character->GetActorLocation(), Movement->CurrentFloor, false);
            if (!Movement->CurrentFloor.IsWalkableFloor())
            {
                Movement->SetMovementMode(MOVE_Falling);
                break;
            }
            Movement->AdjustFloorHeight();
            Movement->SetBaseFromFloor(Movement->CurrentFloor);
        }
    }
}

bool UFFCombatComponent::IsInvulnerable() const
{
    return IsDodging() && InDodgeWindow(PhaseTime);
}

void UFFCombatComponent::Interrupt(float Seconds)
{
    if (IsAlive() && Phase != EFFCombatPhase::Paused && Seconds > 0.f)
    {
        EnterPhase(EFFCombatPhase::Stagger, Seconds);
    }
}

void UFFCombatComponent::AdvanceStamina(float Seconds)
{
    if (IsIdle() || IsGuarding())
    {
        const float Rest = FMath::Max(0.f, Seconds - StaminaDelay);
        const float Rate = StaminaRecoveryPerSecond * (IsGuarding() ? GuardRecoveryScale : 1.f);
        Stamina = FMath::Min<double>(MaxStamina, Stamina + Rest * Rate * StaminaRegenerationMultiplier);
    }
    StaminaDelay = FMath::Max(0.f, StaminaDelay - Seconds);
}

void UFFCombatComponent::AdvanceClocks(float Seconds)
{
    AdvanceStamina(Seconds);
    if (IsIdle() && !IsBellbreaker())
    {
        const float Quiet = FMath::Max(0.f, Seconds - HealthDelay);
        Health = FMath::Min(MaxHealth, Health + Quiet * 4.f);
    }
    HealthDelay = FMath::Max(0.f, HealthDelay - Seconds);
    ParryCooldown = FMath::Max(0.f, ParryCooldown - Seconds);
}

void UFFCombatComponent::RecordGuardStart(float FrameOffset)
{
    GuardTickTime = GetWorld()->GetTimeSeconds();
    GuardFrameOffset = FrameOffset;
    GuardAgeAtFrameStart = PhaseTime;
    GuardStaminaAtFrameStart = Stamina;
    GuardDelayAtFrameStart = StaminaDelay;
}

void UFFCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    const bool bResumeGuard = bRollGuardHeld;
    bRollGuardHeld = false;
    bEndedRollTravel = false;
    if (IsDodging())
    {
        DodgeTickTime = GetWorld()->GetTimeSeconds();
        DodgeAgeAtFrameStart = PhaseTime;
    }
    else if (IsGuarding())
    {
        RecordGuardStart(0.f);
    }
    // Consume each crossed phase, even when the whole active window falls between frames.
    const FVector Origin = GetOwner()->GetActorLocation() + ChestOffset;
    float Remaining = DeltaTime;
    while (Remaining > 0.f && IsAlive() && Phase != EFFCombatPhase::Paused)
    {
        const float Step = PhaseDuration > 0.f ? FMath::Min(Remaining, PhaseDuration - PhaseTime) : Remaining;
        const float Before = GetPhaseProgress();
        AdvanceClocks(Step);
        PhaseTime += Step;
        Remaining -= Step;
        if (Phase == EFFCombatPhase::Active)
        {
            const FVector Start = FMath::Lerp(Origin, PreviousOrigin, (Remaining + Step) / DeltaTime);
            const FVector End = FMath::Lerp(Origin, PreviousOrigin, Remaining / DeltaTime);
            SweepBlade(Before, GetPhaseProgress(), Start, End, DeltaTime - Remaining - Step, Step);
        }
        else if (IsDodging())
        {
            MoveRoll(Step);
        }

        const float Tolerance = IsRollCommitted() ? PhaseClockTolerance : 0.f;
        if (PhaseDuration > 0.f && PhaseTime + Tolerance >= PhaseDuration)
        {
            const FFFSwordStrike& Attack = Strike(bHeavyAttack);
            switch (Phase)
            {
            case EFFCombatPhase::Windup:
                EnterPhase(EFFCombatPhase::Active, Attack.Active);
                break;
            case EFFCombatPhase::Active:
                EnterPhase(EFFCombatPhase::Recovery, Attack.Recovery);
                break;
            case EFFCombatPhase::Dodge:
                EnterPhase(EFFCombatPhase::Recovery, DodgeRecovery);
                bEndedRollTravel = true;
                break;
            case EFFCombatPhase::Recovery:
                if (bResumeGuard && IsRollCommitted())
                {
                    EnterPhase(EFFCombatPhase::Guard);
                    RecordGuardStart(DeltaTime - Remaining);
                    break;
                }
                EnterPhase(EFFCombatPhase::Idle);
                // A reset or a short stagger can also return to idle between two input updates.
                bRecovered = true;
                break;
            default:
                EnterPhase(EFFCombatPhase::Idle);
                break;
            }
        }
    }
    PreviousOrigin = Origin;
}

void UFFCombatComponent::GetBladeEndpoints(FVector& Base, FVector& Tip) const
{
    const FVector Origin = GetOwner()->GetActorLocation() + ChestOffset;
    if (IsAttacking())
    {
        const float Alpha = Phase == EFFCombatPhase::Windup ? 0.f
            : Phase == EFFCombatPhase::Active ? GetPhaseProgress() : 1.f;
        BladeSegment(Origin, Alpha, Base, Tip);
        return;
    }
    const FVector Forward = GetOwner()->GetActorForwardVector();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
    const FVector Rest = (Forward + Right * .55 - FVector::UpVector * .35).GetSafeNormal();
    FVector Direction = Rest;
    if (IsGuarding())
    {
        Base = Origin + Forward * 35 + Right * 30;
        Direction = (FVector::UpVector - Right).GetSafeNormal();
    }
    else
    {
        Base = Origin + Direction * HiltDistance;
    }
    Tip = Base + Direction * (GetReach() - HiltDistance);
}

void UFFCombatComponent::SweepBlade(float From, float To, const FVector& StartOrigin, const FVector& EndOrigin,
    float StartOffset, float Seconds)
{
    // Adjacent blade sphere sweeps overlap at the tip. Never sweep a teleport across the map.
    const double Motion = FVector::Distance(StartOrigin, EndOrigin);
    const FVector Start = Motion > GetReach() ? EndOrigin : StartOrigin;
    const double Arc = IsThrustAttack()
        ? FVector2D(ThrustAdvance, ThrustSideOffset).Size() * FMath::Abs(ThrustTravel(To) - ThrustTravel(From))
        : FMath::DegreesToRadians(2.f * HalfArc * (To - From)) * GetReach();
    const int32 Steps = FMath::Max(1, FMath::CeilToInt32((Arc + FVector::Distance(Start, EndOrigin)) / (1.5 * BladeRadius)));
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(FFSword), false, GetOwner());
    const FCollisionObjectQueryParams Pawns(ECC_Pawn);
    TArray<FHitResult> Hits;
    for (int32 Index = 0; Index <= Steps; ++Index)
    {
        const float Alpha = static_cast<float>(Index) / Steps;
        const FVector Origin = FMath::Lerp(Start, EndOrigin, Alpha);
        FVector Base, Tip;
        BladeSegment(Origin, FMath::Lerp(From, To, Alpha), Base, Tip);
        GetWorld()->SweepMultiByObjectType(Hits, Base, Tip,
            FQuat::Identity, Pawns, FCollisionShape::MakeSphere(BladeRadius), Query);
        for (const FHitResult& Hit : Hits)
        {
            ACharacter* Target = Cast<ACharacter>(Hit.GetActor());
            if (!IsValid(Target) || Hit.GetComponent() != Target->GetCapsuleComponent() || StruckActors.Contains(Target))
            {
                continue;
            }
            auto* Defender = Target->FindComponentByClass<UFFCombatComponent>();
            if (!IsValid(Defender) || !Defender->IsAlive() || Defender->IsEnemy() == IsEnemy())
            {
                continue;
            }
            FCollisionQueryParams Sight = Query;
            Sight.AddIgnoredActor(Target);
            const FVector Chest = Target->GetActorLocation() + ChestOffset;
            if (GetWorld()->LineTraceTestByChannel(Origin, Chest, ECC_Visibility, Sight)
                || GetWorld()->LineTraceTestByChannel(Origin, Chest, ECC_Pawn, Sight))
            {
                continue;
            }
            StruckActors.Add(Target);
            // An initial overlap doesn't have a unique surface impact point.
            const FFFSwordContact Contact{Base, Tip, Hit.bStartPenetrating
                ? FMath::ClosestPointOnSegment(Chest, Base, Tip) : FVector(Hit.ImpactPoint)};
            ResolveContact(*Defender, StartOffset + Alpha * Seconds, &Contact);
            if (Phase != EFFCombatPhase::Active)
            {
                return; // Parry or a gameplay callback interrupted this swing.
            }
        }
    }
}

void UFFCombatComponent::ShockFloor(UFFCombatComponent& Target, float ContactOffset)
{
    if (bSecondPhase && IsAlive() && !Target.IsEnemy() && Target.IsAlive() && ContactOffset >= 0.f)
    {
        ResolveContact(Target, ContactOffset, nullptr);
    }
}

void UFFCombatComponent::ResolveContact(UFFCombatComponent& Defender, float ContactOffset, const FFFSwordContact* Contact)
{
    if (Defender.Phase == EFFCombatPhase::Paused) { return; }
    const EFFCombatResult Result = Defender.ReceiveStrike(*this, ContactOffset, Contact == nullptr);
    if (Contact && Result != EFFCombatResult::Dodged)
    {
        Defender.OnSwordContact.Broadcast(Result, *Contact);
    }
    OnCombatResult.Broadcast(this, &Defender, Result);
    Defender.OnCombatResult.Broadcast(this, &Defender, Result);
    if (Result == EFFCombatResult::Killed)
    {
        Defender.OnDeath.Broadcast(this);
    }
}

EFFCombatResult UFFCombatComponent::ReceiveStrike(UFFCombatComponent& Source, float ContactOffset, bool bFloorShock)
{
    HealthDelay = 7.f;
    // A radial sample can precede the end of a long frame by an entire protection window.
    // If the defender has yet to tick this frame, PhaseTime is still its starting age.
    const double FrameTime = GetWorld()->GetTimeSeconds();
    const bool bRolledThisFrame = DodgeTickTime == FrameTime;
    const float RollAge = bRolledThisFrame ? DodgeAgeAtFrameStart : PhaseTime;
    if ((bRolledThisFrame || IsDodging()) && InDodgeWindow(RollAge + ContactOffset))
    {
        return EFFCombatResult::Dodged;
    }
    const FVector Incoming = (Source.GetOwner()->GetActorLocation() - GetOwner()->GetActorLocation()).GetSafeNormal2D();
    // A long frame may contain a sword hit before the roll's recovery finished.
    const bool bGuardTicked = GuardTickTime == FrameTime;
    const float GuardContact = ContactOffset - (bGuardTicked ? GuardFrameOffset : 0.f);
    if (!bFloorShock && IsGuarding() && GuardContact + PhaseClockTolerance >= 0.f
        && FVector::DotProduct(GetOwner()->GetActorForwardVector(), Incoming) >= .25)
    {
        const float GuardAge = bGuardTicked ? GuardAgeAtFrameStart : PhaseTime;
        if (bParryReady && InParryWindow(GuardAge + GuardContact))
        {
            bParryReady = false;
            Source.Interrupt(1.10f);
            return EFFCombatResult::Parried;
        }
        // Split this frame at sword contact. Stamina recovered later cannot save the block.
        const float Elapsed = PhaseTime - GuardAge;
        const float BeforeHit = bGuardTicked ? FMath::Clamp(GuardContact, 0.f, Elapsed) : ContactOffset;
        const double Available = Stamina;
        if (bGuardTicked)
        {
            Stamina = GuardStaminaAtFrameStart;
            StaminaDelay = GuardDelayAtFrameStart;
        }
        AdvanceStamina(BeforeHit);
        // Replaying recovery must never refund a separate cost such as sprinting.
        if (bGuardTicked) { Stamina = FMath::Min(Stamina, Available); }
        Spend(Source.IsHeavyAttack() ? 42.f : 22.f);
        const bool bBroken = Stamina <= 0.f;
        if (bBroken) { Interrupt(.95f); }
        // Count the delay from impact, whether the defender's tick is pending or complete.
        StaminaDelay += BeforeHit;
        if (bGuardTicked)
        {
            GuardStaminaAtFrameStart = Stamina;
            GuardDelayAtFrameStart = StaminaDelay;
            AdvanceStamina(Elapsed);
        }
        return bBroken ? EFFCombatResult::GuardBroken : EFFCombatResult::Blocked;
    }

    const float Damage = bFloorShock ? ShockDamage : Source.Strike(Source.IsHeavyAttack()).Damage + Source.BonusDamage;
    if (IsBellbreaker() && !bSecondPhase && Health - Damage <= MaxHealth * .5f)
    {
        // Cancel both actions inside the contact callback, before either clock can advance again.
        Health = MaxHealth * .5f;
        EnterPhase(EFFCombatPhase::Paused);
        Source.EnterPhase(EFFCombatPhase::Paused);
        return EFFCombatResult::Hit;
    }
    Health = FMath::Max(0.f, Health - Damage);
    if (Health <= 0.f)
    {
        EnterPhase(EFFCombatPhase::Dead);
        return EFFCombatResult::Killed;
    }
    // Light hits must not reset the Warden's attack delay, swing or existing parry opening.
    const bool bHeavyStrike = !bFloorShock && Source.IsHeavyAttack();
    if (!IsBellbreaker() && (Fighter != EFighter::Warden || bHeavyStrike))
    {
        Interrupt(bHeavyStrike ? .52f : .35f);
    }
    return EFFCombatResult::Hit;
}
