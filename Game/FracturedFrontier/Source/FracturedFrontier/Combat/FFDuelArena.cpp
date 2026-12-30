#include "Combat/FFDuelArena.h"

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelHUD.h"
#include "Combat/FFRollPresentation.h"
#include "Combat/FFDuelPresentation.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "Engine/World.h"
#include "FracturedFrontier.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFHomesteadDirector.h"
#include "InputAction.h"
#include "Kismet/GameplayStatics.h"
#include "Persistence/FFCombatSaveGame.h"
#include "Player/FFPlayerState.h"
#include "Workshop/FFWorkshop.h"

namespace
{
    const FKey SpecialtyKeys[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four};

    UFFCombatComponent* Equip(ACharacter& Fighter, bool bOpponent)
    {
        auto* Combat = NewObject<UFFCombatComponent>(&Fighter);
        if (bOpponent)
        {
            Combat->ConfigureEnemy();
        }
        Combat->RegisterComponent();

        auto* Appearance = NewObject<UFFDuelPresentation>(&Fighter);
        Appearance->RegisterComponent();
        Appearance->Initialize(Combat, bOpponent);
        return Combat;
    }

    void ReturnToStart(ACharacter& Fighter, const FTransform& Start)
    {
        auto* Movement = Fighter.GetCharacterMovement();
        Movement->StopMovementImmediately();
        Fighter.StopJumping();
        Fighter.ConsumeMovementInputVector();
        Fighter.SetActorLocationAndRotation(Start.GetLocation(), Start.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
        Fighter.GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Movement->SetMovementMode(MOVE_Walking);
    }
}

AFFDuelArena::AFFDuelArena()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("OpponentStart")));
}

void AFFDuelArena::BeginPlay()
{
    Super::BeginPlay();
    PC = GetWorld()->GetFirstPlayerController();
    auto* Hero = PC.IsValid() ? Cast<AFracturedFrontierCharacter>(PC->GetCharacter()) : nullptr;
    Player = Hero;
    State = PC.IsValid() ? PC->GetPlayerState<AFFPlayerState>() : nullptr;
    if (!ensure(Player.IsValid() && State.IsValid() && OpponentClass && HUDClass
        && ChallengeAction && LightStrikeAction && HeavyStrikeAction && GuardAction))
    {
        SetActorTickEnabled(false);
        return;
    }

    Home = Player->GetActorTransform();
    Enemy = GetWorld()->SpawnActor<ACharacter>(OpponentClass, GetActorTransform());
    if (!ensure(Enemy.IsValid()))
    {
        SetActorTickEnabled(false);
        return;
    }

    Enemy->SpawnDefaultController();
    auto* Movement = Enemy->GetCharacterMovement();
    Movement->MaxWalkSpeed = PursuitSpeed;
    Movement->bOrientRotationToMovement = false;
    // Resolve movement requests before the character consumes them.
    Movement->AddTickPrerequisiteActor(this);
    Player->GetCharacterMovement()->AddTickPrerequisiteActor(this);
    PlayerCombat = Equip(*Player.Get(), false);
    AddTickPrerequisiteActor(PC.Get());
    PlayerCombat->AddTickPrerequisiteActor(this);
    UFFRollPresentation::Create(*PlayerCombat);
    EnemyCombat = Equip(*Enemy.Get(), true);
    EnemyCombat->AddTickPrerequisiteComponent(PlayerCombat);
    BaseHealth = PlayerCombat->GetMaxHealth();
    PlayerCombat->OnCombatResult.AddUObject(this, &ThisClass::OnResult);

    EnableInput(PC.Get());
    auto* Input = CastChecked<UEnhancedInputComponent>(InputComponent);
    Input->BindAction(ChallengeAction, ETriggerEvent::Started, this, &ThisClass::Challenge);
    Input->BindAction(LightStrikeAction, ETriggerEvent::Started, this, &ThisClass::Strike, false);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &ThisClass::HeavyStrike);
    Input->BindAction(GuardAction, ETriggerEvent::Started, this, &ThisClass::Guard);
    Input->BindAction(GuardAction, ETriggerEvent::Completed, this, &ThisClass::ReleaseGuard);
    Input->BindAction(GuardAction, ETriggerEvent::Canceled, this, &ThisClass::ReleaseGuard);
    Hero->OnDodgeRequested.BindUObject(this, &ThisClass::Dodge);

    for (const FKey& Key : {EKeys::P, EKeys::K, EKeys::L})
    {
        InputComponent->BindKey(Key, IE_Released, this, &ThisClass::QueueMenuKey);
    }
    for (const FKey& Key : SpecialtyKeys)
    {
        InputComponent->BindKey(Key, IE_Released, this, &ThisClass::QueueMenuKey);
    }
    HUD = CreateWidget<UFFDuelHUD>(PC.Get(), HUDClass);
    if (ensure(HUD))
    {
        HUD->AddToViewport();
    }
    ResetArena();
    if (Workshop)
    {
        Slot = TEXT("FF_Test_Workshop");
        Workshop->Initialize(*this);
        if (Homestead)
        {
            Slot = TEXT("FF_Test_Homestead");
            Homestead->Initialize(*this);
        }
    }
    else if (UGameplayStatics::DoesSaveGameExist(Slot, 0))
    {
        Notify(TEXT("Press L before dueling to continue your saved progress."));
        FeedbackTime = 30.f;
    }
}

void AFFDuelArena::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* Hero = Cast<AFracturedFrontierCharacter>(Player.Get()))
    {
        Hero->OnDodgeRequested.Unbind();
    }
    if (PlayerCombat)
    {
        PlayerCombat->OnCombatResult.RemoveAll(this);
    }
    if (PC.IsValid())
    {
        DisableInput(PC.Get());
    }
    if (HUD)
    {
        HUD->RemoveFromParent();
    }
    Super::EndPlay(Reason);
}

void AFFDuelArena::ResetArena(float Health, const FVector* Arrival)
{
    Round = EFFDuelState::Ready;
    if (Workshop)
    {
        Workshop->ClosePack();
    }
    bShowSkills = false;
    AttackNumber = 0;
    NextAttack = .4f;
    RefreshBonuses();
    PlayerCombat->ResetCombat(Health);
    EnemyCombat->ResetCombat();
    ReturnToStart(*Player.Get(), Arrival ? FTransform(Home.GetRotation(), *Arrival) : Home);
    ReturnToStart(*Enemy.Get(), GetActorTransform());
    PC->SetControlRotation(FRotator(-12.f, Home.Rotator().Yaw, 0.f));
    HUDDelay = 0.f;
}

void AFFDuelArena::Challenge()
{
    if (Round == EFFDuelState::Fighting || !Player.IsValid() || !Enemy.IsValid() || !State.IsValid() || !PC.IsValid())
    {
        return;
    }
    if (Homestead && !Homestead->PrepareChallenge())
    {
        return;
    }
    if (Round == EFFDuelState::Lost)
    {
        ResetArena();
        Notify(TEXT("Back at the gate. Your progress is safe."));
        return;
    }

    // Rematches replenish both fighters. A restored challenge keeps the saved health.
    const FVector CourtStart(-254, 0, 100);
    ResetArena(Round == EFFDuelState::Ready ? PlayerCombat->GetHealth() : -1.f, Homestead ? &CourtStart : nullptr);
    Round = EFFDuelState::Fighting;
    if (Workshop)
    {
        Workshop->RefreshSites();
    }
    Notify(TEXT("Watch the windup. Guard just before impact to parry."));
}

bool AFFDuelArena::CanFight() const
{
    return Round == EFFDuelState::Fighting && Player.IsValid() && Enemy.IsValid()
        && PlayerCombat->IsAlive() && EnemyCombat->IsAlive();
}

void AFFDuelArena::FaceOpponent()
{
    const FVector ToEnemy = Enemy->GetActorLocation() - Player->GetActorLocation();
    Player->SetActorRotation(FRotator(0, ToEnemy.Rotation().Yaw, 0));
}

void AFFDuelArena::Strike(bool bHeavy)
{
    if (!CanFight())
    {
        return;
    }
    if (PlayerCombat->IsIdle())
    {
        FaceOpponent();
    }
    if (!PlayerCombat->TryAttack(bHeavy))
    {
        Notify(PlayerCombat->GetStamina() < PlayerCombat->GetAttackCost(bHeavy)
            ? TEXT("Not enough stamina") : TEXT("Recover before striking"));
    }
}

void AFFDuelArena::Guard()
{
    if (!CanFight() || PlayerCombat->IsRollCommitted())
    {
        return;
    }
    if (PlayerCombat->StartGuard())
    {
        FaceOpponent();
    }
    else
    {
        Notify(TEXT("Recover before guarding."));
    }
}

void AFFDuelArena::ReleaseGuard()
{
    if (IsValid(PlayerCombat))
    {
        PlayerCombat->StopGuard();
    }
}

void AFFDuelArena::Dodge()
{
    bRollRequested = CanFight() && !PlayerCombat->IsRollCommitted();
}

void AFFDuelArena::UpdateOpponent(float DeltaSeconds)
{
    // This opponent has a clear arena floor. A committed attack cannot track a sidestep.
    if (!EnemyCombat->IsIdle())
    {
        NextAttack = PauseBetweenAttacks;
        return;
    }
    NextAttack -= DeltaSeconds;
    const FVector ToPlayer = Player->GetActorLocation() - Enemy->GetActorLocation();
    const FRotator Facing(0.f, ToPlayer.Rotation().Yaw, 0.f);
    Enemy->SetActorRotation(Facing);
    if (AController* Controller = Enemy->GetController())
    {
        Controller->SetControlRotation(Facing);
    }
    if (ToPlayer.Size2D() > EnemyCombat->GetReach() - 12.f)
    {
        Enemy->AddMovementInput(ToPlayer.GetSafeNormal2D(), 1.f, true);
    }
    else if (NextAttack <= 0.f)
    {
        Enemy->GetCharacterMovement()->StopMovementImmediately();
        if (EnemyCombat->TryAttack(AttackNumber % 3 == 1))
        {
            ++AttackNumber;
        }
    }
}

void AFFDuelArena::QueueMenuKey(FKey Key)
{
    // Input devices can send several release events in one frame. Apply each request once.
    MenuKeys.AddUnique(Key);
}

void AFFDuelArena::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Player.IsValid() || !Enemy.IsValid() || !State.IsValid() || !PC.IsValid()
        || !IsValid(PlayerCombat) || !IsValid(EnemyCombat))
    {
        if (PC.IsValid())
        {
            DisableInput(PC.Get());
        }
        SetActorTickEnabled(false);
        return;
    }

    for (const FKey& Key : MenuKeys)
    {
        if (Homestead && Homestead->HandleKey(Key))
        {
            continue;
        }
        if (Key == EKeys::P) { ToggleSkills(); }
        else if (Key == EKeys::K) { Save(); }
        else if (Key == EKeys::L) { Load(); }
        else if (Workshop && Key == EKeys::J) { Save(true); }
        else if (Workshop && Key == EKeys::O) { Load(true); }
        else if (!Workshop || !Workshop->HandleKey(Key, MakeArrayView(SpecialtyKeys).IndexOfByKey(Key)))
        {
            Purchase(Key);
        }
    }
    MenuKeys.Reset();
    if (Homestead)
    {
        Homestead->Update(DeltaSeconds);
    }
    if (Workshop)
    {
        Workshop->Update(DeltaSeconds);
    }

    if (bRollRequested)
    {
        bRollRequested = false;
        if (CanFight() && !PlayerCombat->TryDodge(Player->GetPendingMovementInputVector()))
        {
            Notify(TEXT("Roll unavailable. Recover and check stamina."));
        }
    }
    if (CanFight())
    {
        if (PlayerCombat->IsRollCommitted())
        {
            PlayerCombat->SetRollGuardHeld(PC->IsInputKeyDown(EKeys::RightMouseButton));
        }
        UpdateOpponent(DeltaSeconds);
        if (PlayerCombat->IsIdle() || PlayerCombat->IsGuarding())
        {
            FaceOpponent();
        }
    }
    Player->GetCharacterMovement()->bOrientRotationToMovement = Round != EFFDuelState::Fighting;
    if (!PlayerCombat->AllowsMovement())
    {
        Player->ConsumeMovementInputVector();
        Player->StopJumping();
    }

    FeedbackTime -= DeltaSeconds;
    HUDDelay -= DeltaSeconds;
    if (HUD && HUDDelay <= 0.f)
    {
        const bool bGuide = Workshop && !bShowSkills && (Round == EFFDuelState::Ready || Round == EFFDuelState::Won);
        HUD->Refresh(Round, *PlayerCombat, *EnemyCombat, State->GetProgression(), bShowSkills,
            FeedbackTime > 0.f ? Feedback : bGuide ? Workshop->GetGuide() : FString(), Workshop != nullptr, Homestead != nullptr);
        HUDDelay = 1.f / 30.f;
    }
}

void AFFDuelArena::OnResult(UFFCombatComponent* Attacker, UFFCombatComponent* Defender, EFFCombatResult Result)
{
    const bool bDealt = Attacker == PlayerCombat && Defender == EnemyCombat;
    if (Round != EFFDuelState::Fighting || !State.IsValid()
        || (!bDealt && (Attacker != EnemyCombat || Defender != PlayerCombat)))
    {
        return;
    }
    if (bDealt && (Result == EFFCombatResult::Hit || Result == EFFCombatResult::Killed))
    {
        State->RecordSwordHit();
        if (Workshop)
        {
            State->EditInventory().WearSword();
        }
    }
    if (!bDealt && (Result == EFFCombatResult::Blocked || Result == EFFCombatResult::Parried))
    {
        State->RecordEffectiveDefense();
    }
    RefreshBonuses();
    switch (Result)
    {
    case EFFCombatResult::Hit:
        Notify(bDealt ? TEXT("Sword hit") : TEXT("Hit taken"));
        break;
    case EFFCombatResult::Parried:
        Notify(TEXT("Parried! Release guard and counter."));
        break;
    case EFFCombatResult::Blocked:
        Notify(TEXT("Blocked"));
        break;
    case EFFCombatResult::GuardBroken:
        Notify(TEXT("Guard broken"));
        break;
    case EFFCombatResult::Dodged:
        Notify(TEXT("Evaded"));
        break;
    case EFFCombatResult::Killed:
        Round = bDealt ? EFFDuelState::Won : EFFDuelState::Lost;
        CastChecked<ACharacter>(Defender->GetOwner())->GetCharacterMovement()->DisableMovement();
        CastChecked<ACharacter>(Defender->GetOwner())->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if (bDealt)
        {
            const bool bFirst = State->TryClaimCombatVictory(FFFProgression::DuelVictoryId());
            bShowSkills = bFirst;
            if (Workshop && bFirst)
            {
                Notify(TEXT("Victory! +2 points. Loot the Warden chest."));
            }
            else
            {
                Notify(bFirst ? TEXT("Victory! Spend your two skill points.") : TEXT("Victory! First win reward already claimed."));
            }
        }
        else
        {
            Notify(TEXT("Defeated. You keep your skills and equipment."));
        }
        if (Workshop)
        {
            Workshop->RefreshSites();
        }
        if (Homestead)
        {
            Homestead->FinishChallenge(bDealt);
        }
        break;
    }
}

void AFFDuelArena::RefreshBonuses()
{
    FFFCombatBonuses Bonuses = State->GetProgression().GetCombatBonuses();
    if (Workshop)
    {
        const auto& Items = State->GetInventory();
        Bonuses.DamageBonus += Items.GetDamageBonus();
        Bonuses.MaxStaminaBonus += Workshop->GetStaminaBonus();
        if (auto* Appearance = Player->FindComponentByClass<UFFDuelPresentation>())
        {
            Appearance->SetPlayerSwordQuality(Items.IsEquipped() ? Items.GetQuality() : 0);
        }
    }
    PlayerCombat->SetBonuses(Bonuses.DamageBonus, Bonuses.MaxStaminaBonus, Bonuses.MaxHealthBonus);
}

void AFFDuelArena::ToggleSkills()
{
    if (Round == EFFDuelState::Fighting)
    {
        Notify(TEXT("Choose skills between bouts."));
        return;
    }
    if (Workshop)
    {
        Workshop->ClosePack();
    }
    bShowSkills = !bShowSkills;
    HUDDelay = 0.f;
}

void AFFDuelArena::Purchase(FKey Key)
{
    if (!bShowSkills || Round == EFFDuelState::Fighting || !State.IsValid())
    {
        return;
    }
    const auto Nodes = FFFProgression::GetSpecialtyNodes();
    const int32 Index = MakeArrayView(SpecialtyKeys).IndexOfByKey(Key);
    if (!Nodes.IsValidIndex(Index))
    {
        return;
    }
    const auto& Node = Nodes[Index];
    const EFFSpecialtyUnlockResult Result = State->TryUnlockSpecialty(Node.Id);
    if (Result == EFFSpecialtyUnlockResult::Unlocked)
    {
        RefreshBonuses();
        Notify(Node.Name.ToString() + TEXT(" unlocked"));
    }
    else
    {
        Notify(FFFProgression::GetUnlockResultText(Result).ToString());
    }
}

void AFFDuelArena::Save(bool bRecovery)
{
    if (Round == EFFDuelState::Fighting || Round == EFFDuelState::Lost || !IsValid(PlayerCombat) || !PlayerCombat->IsIdle())
    {
        Notify(TEXT("Save while standing safely between bouts."));
        return;
    }
    if (Homestead)
    {
        Homestead->Save(bRecovery);
        return;
    }
    if (Workshop)
    {
        Workshop->Save(bRecovery);
        return;
    }
    const bool bSaved = State.IsValid() && UFFCombatSaveGame::SaveDuel(*State.Get(), PlayerCombat->GetHealth(), BaseHealth, Slot);
    Notify(bSaved ? TEXT("Duel progress saved.") : TEXT("Cannot save. Load an existing duel first."));
}

void AFFDuelArena::Load(bool bRecovery)
{
    if (Round == EFFDuelState::Fighting)
    {
        Notify(TEXT("Load between bouts."));
        return;
    }
    if (Homestead)
    {
        Homestead->Load(bRecovery);
        return;
    }
    if (Workshop)
    {
        Workshop->Load(bRecovery);
        return;
    }
    float Health;
    if (!State.IsValid() || !Player.IsValid() || !Enemy.IsValid()
        || !UFFCombatSaveGame::LoadDuel(*State.Get(), BaseHealth, Health, Slot))
    {
        Notify(TEXT("No compatible duel save found."));
        return;
    }
    ResetArena(Health);
    Notify(TEXT("Duel progress restored."));
}

void AFFDuelArena::Notify(const FString& Message)
{
    Feedback = Message;
    FeedbackTime = Round == EFFDuelState::Fighting ? 1.3f : 3.f;
    HUDDelay = 0.f;
    UE_LOG(LogFracturedFrontier, Display, TEXT("Duel: %s"), *Message);
}
