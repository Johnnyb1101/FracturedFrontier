#include "Region/FFMineEncounter.h"

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelPresentation.h"
#include "Combat/FFRollPresentation.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Player/FFPlayerState.h"
#include "Region/FFRegionSession.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    constexpr float AttackPause = .42f;
    constexpr float FollowUpWindow = .1f;
    constexpr float RecoveryTolerance = .0000005f; // Float rounding at the 100 ms boundary.
    constexpr float EnemySpeed = 220.f;
    constexpr double EnemyStartX = 5880.;
    constexpr double WestExitX = 4500.;
    constexpr double EastExitX = 6800.;
    constexpr double GalleryHalfWidth = 1060.;

    UFFCombatComponent* EquipCombat(ACharacter& Fighter)
    {
        auto* Combat = NewObject<UFFCombatComponent>(&Fighter, NAME_None, RF_Transient);
        Combat->RegisterComponent();
        return Combat;
    }

    UFFDuelPresentation* ShowCombat(ACharacter& Fighter, UFFCombatComponent* Combat, bool bEnemy)
    {
        auto* Presentation = NewObject<UFFDuelPresentation>(&Fighter, NAME_None, RF_Transient);
        Presentation->RegisterComponent();
        Presentation->Initialize(Combat, bEnemy);
        return Presentation;
    }

    bool IsOutsideGallery(const FVector& Position)
    {
        return Position.X < WestExitX || Position.X > EastExitX || FMath::Abs(Position.Y) > GalleryHalfWidth;
    }

    FVector PursuitTarget(const FVector& Target, double FloorZ, bool bBoss)
    {
        if (bBoss)
        {
            using namespace FFBellCourt;
            return FVector(FMath::Clamp(Target.X, CenterX - 950., CenterX + 950.),
                FMath::Clamp(Target.Y, CenterY - 950., CenterY + 950.), FloorZ);
        }
        return FVector(FMath::Clamp(Target.X, 4720., 6660.), FMath::Clamp(Target.Y, -920., 920.), FloorZ);
    }
}

UFFMineEncounter::UFFMineEncounter()
{
    static ConstructorHelpers::FClassFinder<ACharacter> Duelist(TEXT("/Game/FracturedFrontier/Combat/BP_FFDuelist"));
    OpponentClass = Duelist.Class;
}

void UFFMineEncounter::Initialize(AFracturedFrontierCharacter& LocalPlayer, AFFPlayerState& LocalState)
{
    Player = &LocalPlayer;
    State = &LocalState;
    PlayerCombat = EquipCombat(LocalPlayer);
    PlayerCombat->AddTickPrerequisiteActor(GetOwner());
    // A moving strike must sweep from this frame's updated capsule position.
    PlayerCombat->AddTickPrerequisiteComponent(LocalPlayer.GetCharacterMovement());
    RollPresentation = UFFRollPresentation::Create(*PlayerCombat);
    PlayerCombat->OnCombatResult.AddUObject(this, &ThisClass::OnCombatResult);
    LocalPlayer.GetCharacterMovement()->AddTickPrerequisiteActor(GetOwner());
}

void UFFMineEncounter::EndPlay(const EEndPlayReason::Type Reason)
{
    Reset();
    if (Player.IsValid())
    {
        Player->GetCharacterMovement()->RemoveTickPrerequisiteActor(GetOwner());
    }
    if (IsValid(RollPresentation)) { RollPresentation->DestroyComponent(); }
    if (IsValid(PlayerCombat))
    {
        PlayerCombat->OnCombatResult.RemoveAll(this);
        PlayerCombat->DestroyComponent();
    }
    Super::EndPlay(Reason);
}

const FFFInventory& UFFMineEncounter::GetCombatInventory() const
{
#if UE_BUILD_DEVELOPMENT
    if (PracticeItems) { return *PracticeItems; }
#endif
    return State->GetInventory();
}

FFFInventory& UFFMineEncounter::EditCombatInventory()
{
#if UE_BUILD_DEVELOPMENT
    if (PracticeItems) { return *PracticeItems; }
#endif
    return State->EditInventory();
}

#if UE_BUILD_DEVELOPMENT
bool UFFMineEncounter::EquipPracticeSword(int32 Quality)
{
    // Exercise normal equipment, damage and wear without borrowing a single journey item.
    FFFInventory Items;
    if (Quality > 0)
    {
        if (!Items.TryGather(0, Items.GetRevision()).IsEmpty()
            || !Items.TryGather(2, Items.GetRevision()).IsEmpty()
            || !Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
            || !Items.TryEquip(Items.GetRevision()).IsEmpty()) { return false; }
        if (Quality == 2 && (!Items.TryGather(6, Items.GetRevision()).IsEmpty()
            || !Items.TryCraft(EFFRecipe::Temper, true, Items.GetRevision()).IsEmpty())) { return false; }
    }
    if (!PracticeItems)
    {
        if (!IsValid(PlayerCombat) || !PlayerCombat->IsIdle()) { return false; }
        PlayerCombat->SuspendJourney();
    }
    PracticeItems = MoveTemp(Items);
    PlayerCombat->SetDamageBonus(PracticeItems->GetDamageBonus());
    if (IsValid(PlayerPresentation)) { PlayerPresentation->SetPlayerSwordQuality(Quality); }
    return true;
}

void UFFMineEncounter::RefillPracticeVitals()
{
    PlayerCombat->RefillPracticeVitals();
}

void UFFMineEncounter::EquipPracticeBuckler(bool bEquipped)
{
    if (!PracticeItems) { return; }
    bPracticeBuckler = bEquipped;
    if (IsValid(PlayerPresentation)) { PlayerPresentation->SetPlayerBuckler(bEquipped); }
}

void UFFMineEncounter::EndPractice()
{
    EquipPracticeBuckler(false);
    PracticeItems.Reset();
    PlayerCombat->SetDamageBonus(GetCombatInventory().GetDamageBonus());
    PlayerCombat->ResumeJourney();
}
#endif

void UFFMineEncounter::SetPreparation(float ExtraStamina, float ExtraHealth, bool bVigor)
{
    if (IsValid(PlayerCombat) && State.IsValid())
    {
        PlayerCombat->SetBonuses(GetCombatInventory().GetDamageBonus(), ExtraStamina, ExtraHealth,
            bVigor ? 1.1f : 1.f);
    }
}

bool UFFMineEncounter::Start(bool bNight)
{
    return StartFight(bNight, false);
}

bool UFFMineEncounter::StartBoss()
{
    return StartFight(false, true);
}

bool UFFMineEncounter::StartFight(bool bNight, bool bBoss)
{
    if (IsBusy() || PendingOutcome != EFFMineOutcome::None || !Player.IsValid() || !State.IsValid()
        || !State->HasAuthority() || !IsValid(PlayerCombat) || !PlayerCombat->IsAlive() || !OpponentClass
        || !Player->GetCharacterMovement()->IsMovingOnGround()
        || (bBoss && FFBellCourt::Outside(Player->GetActorLocation())))
    {
        return false;
    }

    ClearEnemy();
    FHitResult Floor;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(FFMineEnemyFloor), false, Player.Get());
    const FVector Anchor = bBoss ? FVector(FFBellCourt::CenterX, FFBellCourt::BossY, 0.) : FVector(EnemyStartX, 0., 0.);
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Anchor + FVector(0., 0., 240.), Anchor - FVector(0., 0., 40.),
            ECC_Pawn, Query) || Floor.ImpactNormal.Z < .9)
    {
        return false;
    }
    const auto* Defaults = OpponentClass->GetDefaultObject<ACharacter>();
    const double HalfHeight = Defaults->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Spawn = Floor.ImpactPoint + FVector(0., 0., HalfHeight + 2.);
    const FRotator Facing(0., (Player->GetActorLocation() - Spawn).Rotation().Yaw, 0.);
    FActorSpawnParameters Params;
    Params.Owner = GetOwner();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    Enemy = GetWorld()->SpawnActor<ACharacter>(OpponentClass, Spawn, Facing, Params);
    if (!Enemy.IsValid())
    {
        return false;
    }

    Enemy->SpawnDefaultController();
    auto* EnemyMovement = Enemy->GetCharacterMovement();
    EnemyMovement->MaxWalkSpeed = EnemySpeed;
    EnemyMovement->bOrientRotationToMovement = false;
    EnemyMovement->AddTickPrerequisiteActor(GetOwner());
    EnemyCombat = EquipCombat(*Enemy.Get());
    if (bBoss) { EnemyCombat->ConfigureBellbreaker(); }
    else { EnemyCombat->ConfigureWarden(); }
    EnemyCombat->AddTickPrerequisiteComponent(PlayerCombat);
    ShowCombat(*Enemy.Get(), EnemyCombat, true);

    SetCombatFacing(true);
    FollowUp = EFollowUp::None;
    EnsurePlayerPresentation();
    const auto& Inventory = GetCombatInventory();
    PlayerCombat->SetDamageBonus(Inventory.GetDamageBonus());
    PlayerCombat->ResetCombat(PlayerCombat->GetHealth());
    PlayerPresentation->SetPlayerSwordQuality(Inventory.IsEquipped() ? Inventory.GetQuality() : 0);
#if UE_BUILD_DEVELOPMENT
    PlayerPresentation->SetPlayerBuckler(PracticeItems.IsSet() && bPracticeBuckler);
#endif

    AttackCount = 0;
    NextAttack = AttackPause;
    bNightFight = bNight;
    bBossFight = bBoss;
    bFighting = true;
    FaceOpponent();
    return true;
}

ACharacter* UFFMineEncounter::BossActor() const
{
    return bBossFight ? Enemy.Get() : nullptr;
}

FVector UFFMineEncounter::EnemyLocation() const
{
    return Enemy.IsValid() ? Enemy->GetActorLocation() : FVector::ZeroVector;
}

bool UFFMineEncounter::AwaitingTransition() const
{
    return IsBoss() && IsValid(EnemyCombat) && EnemyCombat->GetPhase() == EFFCombatPhase::Paused;
}

bool UFFMineEncounter::IsSecondPhase() const
{
    return IsBoss() && IsValid(EnemyCombat) && EnemyCombat->IsSecondPhase();
}

void UFFMineEncounter::ResumeBoss()
{
    if (!AwaitingTransition() || !CanControlFight()) { return; }
    EnemyCombat->ResumeAfterFracture();
    PlayerCombat->ResumeAfterFracture();
    Shock = FFBellCourt::FShock();
    AttackCount = 0;
    NextAttack = AttackPause;
}

void UFFMineEncounter::FaceOpponent()
{
    const FVector ToEnemy = Enemy->GetActorLocation() - Player->GetActorLocation();
    Player->SetActorRotation(FRotator(0., ToEnemy.Rotation().Yaw, 0.));
}

bool UFFMineEncounter::CanControlFight() const
{
    return bFighting && PendingOutcome == EFFMineOutcome::None && Player.IsValid() && Enemy.IsValid()
        && IsValid(PlayerCombat) && IsValid(EnemyCombat);
}

bool UFFMineEncounter::IsBusy() const
{
    return bFighting || PendingOutcome != EFFMineOutcome::None || FollowUp != EFollowUp::None
        || (IsValid(PlayerCombat) && !PlayerCombat->IsIdle());
}

bool UFFMineEncounter::CanUseSword() const
{
    if (bFighting) { return CanControlFight() && !AwaitingTransition(); }
    const auto* Session = Cast<AFFRegionSession>(GetOwner());
    return Session && Session->CanUseExplorationSword() && PendingOutcome == EFFMineOutcome::None
        && Player.IsValid() && Player->IsPlayerControlled() && !Player->IsMoveInputIgnored()
        && Player->GetCharacterMovement()->IsMovingOnGround() && IsValid(PlayerCombat) && PlayerCombat->IsAlive();
}

void UFFMineEncounter::SetCombatFacing(bool bEnabled)
{
    if (!Player.IsValid() || bEnabled == SavedMovementFacing.IsSet()) { return; }
    auto* Movement = Player->GetCharacterMovement();
    if (bEnabled)
    {
        SavedMovementFacing = bool(Movement->bOrientRotationToMovement);
        Movement->bOrientRotationToMovement = false;
    }
    else
    {
        Movement->bOrientRotationToMovement = SavedMovementFacing.GetValue();
        SavedMovementFacing.Reset();
    }
}

void UFFMineEncounter::FaceSwordDirection()
{
    if (bFighting) { FaceOpponent(); }
    else { Player->SetActorRotation(FRotator(0., Player->GetControlRotation().Yaw, 0.)); }
}

void UFFMineEncounter::StartStrike(bool bHeavy, bool bLink)
{
    // The combat clock samples the owner's forward vector when it accepts a cut.
    // A refused link must leave the previous cut facing its original direction.
    const FRotator Previous = Player->GetActorRotation();
    FaceSwordDirection();
    const bool bStarted = bLink ? PlayerCombat->TryLightLink() : PlayerCombat->TryAttack(bHeavy);
    if (bStarted) { SetCombatFacing(true); }
    else if (!bFighting) { Player->SetActorRotation(Previous); }
}

void UFFMineEncounter::Strike(bool bHeavy)
{
    if (!CanUseSword()) { return; }
    if (PlayerCombat->IsIdle())
    {
        FollowUp = EFollowUp::None;
        if (!bFighting) { RefreshExplorationSword(true); }
        StartStrike(bHeavy, false);
        return;
    }

    if (DefenseFrame != GFrameCounter && PlayerCombat->GetPhase() == EFFCombatPhase::Recovery
        && PlayerCombat->GetFollowUpDelay(bHeavy) <= FollowUpWindow + RecoveryTolerance)
    {
        FollowUp = bHeavy ? EFollowUp::Heavy : EFollowUp::Light;
    }
}

void UFFMineEncounter::CancelFollowUpForDefense()
{
    FollowUp = EFollowUp::None;
    DefenseFrame = GFrameCounter;
}

void UFFMineEncounter::UpdateFollowUp(float DeltaSeconds)
{
    if (FollowUp == EFollowUp::None) { return; }
    if (DeltaSeconds > FollowUpWindow || !CanUseSword() || !Player->IsPlayerControlled() || Player->IsMoveInputIgnored()
        || !Player->GetCharacterMovement()->IsMovingOnGround() || (bFighting && !EnemyCombat->IsAlive()))
    {
        FollowUp = EFollowUp::None;
        return;
    }
    const bool bHeavy = FollowUp == EFollowUp::Heavy;
    if (PlayerCombat->GetPhase() == EFFCombatPhase::Recovery)
    {
        if (bHeavy || !PlayerCombat->IsLightLinkReady()) { return; }
        FollowUp = EFollowUp::None;
        StartStrike(false, true);
        return;
    }

    // Never wait for stamina or a stagger to end.
    FollowUp = EFollowUp::None;
    if (PlayerCombat->IsIdleAfterRecovery()) { Strike(bHeavy); }
}

void UFFMineEncounter::Guard(bool bHeld)
{
    if (!bHeld)
    {
        if (IsValid(PlayerCombat)) { PlayerCombat->StopGuard(); }
        return;
    }
    CancelFollowUpForDefense();
    if (!CanUseSword()) { return; }
    if (!bFighting) { RefreshExplorationSword(true); }
    if (PlayerCombat->StartGuard())
    {
        SetCombatFacing(true);
        FaceSwordDirection();
    }
}

bool UFFMineEncounter::Dodge()
{
    // Read this frame's input before CharacterMovement consumes it. A released key
    // must not turn a neutral back roll into a roll in the previous direction.
    return Player.IsValid() && IsValid(PlayerCombat) && PendingOutcome == EFFMineOutcome::None
        && (!bFighting || CanControlFight()) && PlayerCombat->TryDodge(Player->GetPendingMovementInputVector());
}

bool UFFMineEncounter::IsRolling() const
{
    return IsValid(PlayerCombat) && PlayerCombat->IsRollCommitted();
}

void UFFMineEncounter::UpdateOpponent(float DeltaSeconds)
{
    if (!EnemyCombat->IsIdle())
    {
        NextAttack = AttackPause;
        return;
    }

    NextAttack -= DeltaSeconds;
    const FVector Position = Enemy->GetActorLocation();
    const FVector Target = Player->GetActorLocation();
    const FVector ToPlayer = Target - Position;
    const FRotator Facing(0., ToPlayer.Rotation().Yaw, 0.);
    Enemy->SetActorRotation(Facing);
    if (AController* Controller = Enemy->GetController())
    {
        Controller->SetControlRotation(Facing);
    }

    auto* Movement = Enemy->GetCharacterMovement();
    if (ToPlayer.Size2D() > EnemyCombat->GetReach() - 12.f)
    {
        const FVector Inside = PursuitTarget(Target, Position.Z, bBossFight);
        const FVector Direction = Inside - Position;
        if (Direction.SizeSquared2D() > FMath::Square(18.))
        {
            Enemy->AddMovementInput(Direction.GetSafeNormal2D(), 1.f, true);
        }
        else
        {
            Movement->StopMovementImmediately();
        }
    }
    else
    {
        Movement->StopMovementImmediately();
        // The night Warden opens and closes each sequence with a heavy windup.
        const bool bMiddleStrike = AttackCount % 3 == 1;
        const bool bHeavy = bBossFight ? AttackCount % 2 == 1 : (bNightFight ? !bMiddleStrike : bMiddleStrike);
        if (NextAttack <= 0.f && EnemyCombat->TryAttack(bHeavy))
        {
            ++AttackCount;
        }
    }
}

void UFFMineEncounter::OnCombatResult(UFFCombatComponent* Attacker, UFFCombatComponent* Defender, EFFCombatResult Result)
{
    if (PendingOutcome != EFFMineOutcome::None || !State.IsValid())
    {
        return;
    }

    if (Attacker == PlayerCombat
        && (Result == EFFCombatResult::Hit || Result == EFFCombatResult::Killed))
    {
        auto& Inventory = EditCombatInventory();
        Inventory.WearSword();
        PlayerCombat->SetDamageBonus(Inventory.GetDamageBonus());
        if (!bFighting || Defender != EnemyCombat) { return; }
        if (AwaitingTransition() && Enemy.IsValid())
        {
            Enemy->ConsumeMovementInputVector();
            Enemy->GetCharacterMovement()->StopMovementImmediately();
        }
        if (Result == EFFCombatResult::Killed)
        {
            PendingOutcome = EFFMineOutcome::Victory;
        }
    }
    else if (Defender == PlayerCombat && Result == EFFCombatResult::Killed)
    {
        PendingOutcome = EFFMineOutcome::Death;
        // The session respawns this pawn. Keep its mesh attached while the result is queued.
        if (IsValid(PlayerPresentation))
        {
            PlayerPresentation->SetComponentTickEnabled(false);
        }
    }
}

EFFMineOutcome UFFMineEncounter::Update(float DeltaSeconds)
{
    if (PendingOutcome != EFFMineOutcome::None)
    {
        // Native sword sweeps broadcast synchronously. Tear down only after the sweep returns.
        const EFFMineOutcome Outcome = PendingOutcome;
        PendingOutcome = EFFMineOutcome::None;
        Finish(Outcome);
        return Outcome;
    }
    if (!bFighting)
    {
        if (Player.IsValid() && IsValid(PlayerCombat)) { UpdatePlayer(DeltaSeconds); }
        if (CorpseTime > 0.f)
        {
            CorpseTime -= DeltaSeconds;
            if (CorpseTime <= 0.f) { ClearEnemy(); }
        }
        return EFFMineOutcome::None;
    }
    if (!CanControlFight() || !State.IsValid()
        || (bBossFight ? FFBellCourt::Outside(Player->GetActorLocation()) : IsOutsideGallery(Player->GetActorLocation())))
    {
        Finish(EFFMineOutcome::Retreat);
        return EFFMineOutcome::Retreat;
    }

    if (AwaitingTransition())
    {
        FollowUp = EFollowUp::None;
        return EFFMineOutcome::None;
    }
    if (IsSecondPhase())
    {
        const float Contact = Shock.Advance(DeltaSeconds, Player->GetActorLocation());
        if (Contact >= 0.f)
        {
            EnemyCombat->ShockFloor(*PlayerCombat, Contact);
            if (PendingOutcome == EFFMineOutcome::Death)
            {
                PendingOutcome = EFFMineOutcome::None;
                Finish(EFFMineOutcome::Death);
                return EFFMineOutcome::Death;
            }
        }
    }
    UpdatePlayer(DeltaSeconds);
    UpdateOpponent(DeltaSeconds);
    return EFFMineOutcome::None;
}

void UFFMineEncounter::UpdatePlayer(float DeltaSeconds)
{
    if (IsRolling())
    {
        const auto* PC = Cast<APlayerController>(Player->GetController());
        const bool bHeld = PC && PC->IsInputKeyDown(EKeys::RightMouseButton) && CanUseSword();
        PlayerCombat->SetRollGuardHeld(bHeld);
        if (bHeld) { CancelFollowUpForDefense(); }
    }
    UpdateFollowUp(DeltaSeconds);
    SetCombatFacing(bFighting || PlayerCombat->IsAttacking() || PlayerCombat->IsGuarding());
    if ((bFighting && PlayerCombat->IsIdle()) || PlayerCombat->IsGuarding())
    {
        FaceSwordDirection();
    }
    PlayerCombat->ApplyMovementLimits();
}

void UFFMineEncounter::Finish(EFFMineOutcome Outcome)
{
    FollowUp = EFollowUp::None;
    bFighting = false;
    bNightFight = false;
    ClearPlayerPresentation();
    if (Player.IsValid())
    {
        auto* Movement = Player->GetCharacterMovement();
        SetCombatFacing(false);
        if (Outcome == EFFMineOutcome::Death)
        {
            Movement->DisableMovement();
            bPlayerMovementDisabled = true;
        }
        else if (IsValid(PlayerCombat) && !(Outcome == EFFMineOutcome::Retreat && IsRolling()))
        {
            PlayerCombat->ResetCombat(PlayerCombat->GetHealth());
        }
    }

    if (Outcome == EFFMineOutcome::Victory && Enemy.IsValid())
    {
        Enemy->GetCharacterMovement()->DisableMovement();
        Enemy->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        CorpseTime = .85f;
    }
    else
    {
        ClearEnemy();
    }
}

void UFFMineEncounter::ClearEnemy()
{
    if (Enemy.IsValid())
    {
        AController* Controller = Enemy->GetController();
        Enemy->Destroy();
        if (IsValid(Controller)) { Controller->Destroy(); }
    }
    Enemy.Reset();
    bBossFight = false;
    EnemyCombat = nullptr;
    CorpseTime = 0.f;
}

void UFFMineEncounter::ClearPlayerPresentation()
{
    if (IsValid(PlayerPresentation))
    {
        PlayerPresentation->DestroyComponent();
        PlayerPresentation = nullptr;
        if (Player.IsValid())
        {
            Player->GetMesh()->SetCollisionResponseToChannel(ECC_Camera, SavedCameraResponse);
        }
    }
}

void UFFMineEncounter::EnsurePlayerPresentation()
{
    if (IsValid(PlayerPresentation) || !Player.IsValid() || !IsValid(PlayerCombat)) { return; }
    SavedCameraResponse = Player->GetMesh()->GetCollisionResponseToChannel(ECC_Camera);
    PlayerPresentation = ShowCombat(*Player.Get(), PlayerCombat, false);
}

void UFFMineEncounter::RefreshExplorationSword(bool bDrawn)
{
    // Fight and roll presentation own their current clip. Do not replace either
    // during a committed action or borrow the practice inventory for exploration.
    if (IsBusy() || !Player.IsValid() || !State.IsValid() || !IsValid(PlayerCombat)) { return; }
    const FFFInventory& Inventory = State->GetInventory();
    PlayerCombat->SetDamageBonus(Inventory.GetDamageBonus());
    if (bDrawn && Inventory.IsEquipped())
    {
        EnsurePlayerPresentation();
        if (IsValid(PlayerPresentation)) { PlayerPresentation->SetPlayerSwordQuality(Inventory.GetQuality()); }
    }
    else
    {
        ClearPlayerPresentation();
    }
}

void UFFMineEncounter::Reset(float NewHealth)
{
    FollowUp = EFollowUp::None;
    SetCombatFacing(false);
    if (bFighting)
    {
        Finish(EFFMineOutcome::Retreat);
    }
    ClearPlayerPresentation();
    ClearEnemy();
    PendingOutcome = EFFMineOutcome::None;
    if (IsValid(PlayerCombat)) { PlayerCombat->ResetCombat(NewHealth); }
    if (bPlayerMovementDisabled && Player.IsValid())
    {
        auto* Movement = Player->GetCharacterMovement();
        Movement->StopMovementImmediately();
        Player->ConsumeMovementInputVector();
        Player->StopJumping();
        Movement->SetMovementMode(MOVE_Walking);
    }
    bPlayerMovementDisabled = false;
}

float UFFMineEncounter::Health() const
{
    return IsValid(PlayerCombat) ? PlayerCombat->GetHealth() : 100.f;
}

float UFFMineEncounter::Stamina() const
{
    return IsValid(PlayerCombat) ? PlayerCombat->GetStamina() : 100.f;
}

float UFFMineEncounter::EnemyHealth() const
{
    return IsValid(EnemyCombat) ? EnemyCombat->GetHealth() : 0.f;
}

FString UFFMineEncounter::Cue() const
{
    if (!bFighting || !IsValid(EnemyCombat)) { return FString(); }

    switch (EnemyCombat->GetPhase())
    {
    case EFFCombatPhase::Windup:
        if (bBossFight) { return EnemyCombat->IsHeavyAttack() ? TEXT("Overhead   /   Step aside") : TEXT("Sweep coming"); }
        return EnemyCombat->IsHeavyAttack() ? TEXT("Heavy swing coming") : TEXT("Swing coming");
    case EFFCombatPhase::Recovery:
    case EFFCombatPhase::Stagger:
        return bBossFight ? TEXT("Opening   /   Strike now") : TEXT("Defender open");
    default:
        return FString();
    }
}
