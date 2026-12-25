#include "Feasibility/FFCrossingProbe.h"

#include "AIController.h"
#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelPresentation.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "Feasibility/FFActionProbe.h"
#include "Feasibility/FFSeedPlan.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Navigation/PathFollowingComponent.h"
#include "ProfilingDebugging/CsvProfiler.h"

DEFINE_LOG_CATEGORY_STATIC(LogFFCrossing, Log, All);

namespace
{
    const FVector Pier(-1950, 0, 0);
    const FVector StartPad(-1020, 0, 0);
    const FVector FarPad(1280, 0, 0);

    UFFCombatComponent* EquipProbe(ACharacter& Character, bool bEnemy)
    {
        auto* Combat = NewObject<UFFCombatComponent>(&Character);
        if (bEnemy)
        {
            Combat->ConfigureEnemy();
        }
        Combat->RegisterComponent();
        auto* Appearance = NewObject<UFFDuelPresentation>(&Character);
        Appearance->RegisterComponent();
        Appearance->Initialize(Combat, bEnemy);
        return Combat;
    }

    AActor* Marker(const ULevelStreamingDynamic& Bank, FName Tag)
    {
        for (AActor* Actor : Bank.GetLoadedLevel()->Actors)
        {
            if (IsValid(Actor) && Actor->ActorHasTag(Tag))
            {
                return Actor;
            }
        }
        return nullptr;
    }
}

AFFCrossingProbe::AFFCrossingProbe()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Origin")));
}

void AFFCrossingProbe::BeginPlay()
{
    Super::BeginPlay();
    auto* PC = GetWorld()->GetFirstPlayerController();
    Player = PC ? PC->GetCharacter() : nullptr;
    if (!Player.IsValid() || !OpponentClass || WestBank.IsNull() || EastBank.IsNull())
    {
        Finish(TEXT("Missing character or crossing assets"));
        return;
    }
    Player->DisableInput(PC);
    bTemporary = !FParse::Param(FCommandLine::Get(), TEXT("FFCrossingPersist"))
        && !FParse::Param(FCommandLine::Get(), TEXT("FFCrossingResume"));
    Enter(EStep::Warmup, TEXT("Surveying the crossing"));
}

void AFFCrossingProbe::EndPlay(const EEndPlayReason::Type Reason)
{
    CleanUpSlot();
    Super::EndPlay(Reason);
}

void AFFCrossingProbe::CleanUpSlot()
{
    if (bTemporary && !Slot.IsEmpty())
    {
        FFProbeSave::RemoveTemporary(Slot);
        Slot.Reset();
    }
}

void AFFCrossingProbe::Enter(EStep Next, const TCHAR* Label)
{
    CSV_EVENT_GLOBAL_NOLOG(TEXT("Crossing %s"), Label);
    Step = Next;
    Elapsed = 0.f;
    Started = FPlatformTime::Seconds();
    UE_LOG(LogFFCrossing, Display, TEXT("%s"), Label);
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 10.f, FColor::Cyan, Label);
    }
}

void AFFCrossingProbe::Finish(const TCHAR* Outcome)
{
    // Command-line automation may exit without another map change or EndPlay.
    CleanUpSlot();
    CSV_EVENT_GLOBAL_NOLOG(TEXT("Crossing %s"), Outcome);
    Result = Outcome;
    SetActorTickEnabled(false);
    if (Player.IsValid())
    {
        Player->EnableInput(GetWorld()->GetFirstPlayerController());
    }
    UE_LOG(LogFFCrossing, Display, TEXT("Crossing result %s | phase %d | peak process %.1f MiB"),
        Outcome, static_cast<int32>(Step), FPlatformMemory::GetStats().PeakUsedPhysical / 1048576.);
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 20.f, Passed() ? FColor::Green : FColor::Red,
            Passed() ? TEXT("Crossing passed. Explore both banks with WASD.") : Outcome);
    }
}

void AFFCrossingProbe::Stream(bool bReverse)
{
    Enter(bReverse ? EStep::Restore : EStep::Stream,
        bReverse ? TEXT("Reloading east then west") : TEXT("Streaming west then east"));
    auto Load = [this](const TSoftObjectPtr<UWorld>& Map, double X)
    {
        bool bOk = false;
        auto* Level = ULevelStreamingDynamic::LoadLevelInstanceBySoftObjectPtr(this, Map,
            FVector(X, 0, 0), FRotator::ZeroRotator, bOk);
        return bOk ? Level : nullptr;
    };
    if (bReverse)
    {
        East = Load(EastBank, 850.);
        West = Load(WestBank, -850.);
    }
    else
    {
        West = Load(WestBank, -850.);
        East = Load(EastBank, 850.);
    }
    if (!West || !East)
    {
        Finish(TEXT("Tile request failed"));
    }
}

bool AFFCrossingProbe::Landing(const FVector& Point, FVector& Destination) const
{
    const auto* Capsule = Player->GetCapsuleComponent();
    const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(FFCrossing), false, Player.Get());
    FHitResult Floor;
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Point + FVector(0, 0, 140),
        Point - FVector(0, 0, 30), ECC_WorldStatic, Query) || Floor.ImpactNormal.Z < .85
        || FMath::Abs(Floor.ImpactPoint.Z - Point.Z) > 12.)
    {
        return false;
    }
    Destination = Floor.ImpactPoint + FVector(0, 0, HalfHeight + 3.);
    return !GetWorld()->OverlapBlockingTestByChannel(Destination, FQuat::Identity, ECC_Pawn,
        Capsule->GetCollisionShape(), Query);
}

bool AFFCrossingProbe::Travel(const FVector& Point)
{
    FVector Destination;
    const double BeforeTravel = FPlatformTime::Seconds();
    if (!Landing(Point, Destination))
    {
        return false;
    }
    // Landing already checked the full capsule. Never let FindTeleportSpot adjust the destination.
    if (!Player->TeleportTo(Destination, FRotator::ZeroRotator, false, true))
    {
        return false;
    }
    Player->GetCharacterMovement()->StopMovementImmediately();
    UE_LOG(LogFFCrossing, Display, TEXT("Travel %.3f ms"), 1000. * (FPlatformTime::Seconds() - BeforeTravel));
    return true;
}

bool AFFCrossingProbe::CheckTerrain() const
{
    FVector Spot;
    if (!Marker(*West, TEXT("River")) || !Marker(*East, TEXT("River"))
        || !Landing(StartPad, Spot) || !Landing(FarPad, Spot)
        || !Landing(Ore, Spot) || !Landing(Flag, Spot) || !Landing(FVector(-550, 625, 94), Spot))
    {
        return false;
    }
    // Both ends of the bridge and the shared edge at X=0 must support a full capsule.
    for (int32 X = -350; X <= 350; X += 25)
    {
        if (!Landing(FVector(X, 0, 0), Spot) || FMath::Abs(Spot.Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 3.) > 1.)
        {
            return false;
        }
    }
    return true;
}

bool AFFCrossingProbe::ApplySites(const FFProbeSave::FState& State)
{
    AActor* Resource = Marker(*West, TEXT("Ore"));
    AActor* Claim = Marker(*East, TEXT("Claim"));
    if (!Resource || !Claim)
    {
        return false;
    }
    Resource->SetActorLocation(Ore + FVector(0, 0, 48));
    Claim->SetActorLocation(Flag + FVector(0, 0, 72));
    Resource->SetActorHiddenInGame(State.bDepleted);
    Claim->SetActorHiddenInGame(!State.bClaimed);
    return Resource->IsHidden() == State.bDepleted && Claim->IsHidden() != State.bClaimed
        && Resource->GetActorLocation().Equals(Ore + FVector(0, 0, 48), 1.)
        && Claim->GetActorLocation().Equals(Flag + FVector(0, 0, 72), 1.);
}

bool AFFCrossingProbe::SpawnEncounter()
{
    // One local opponent, only when both banks are resident and the player is in range.
    FVector Spawn;
    if (!West->IsLevelVisible() || !East->IsLevelVisible() || Player->GetDistanceTo(this) > 1500.
        || !Landing(FarPad, Spawn))
    {
        return false;
    }
    const double BeforeSpawn = FPlatformTime::Seconds();
    Enemy = GetWorld()->SpawnActor<ACharacter>(OpponentClass, Spawn, FRotator(0, 180, 0));
    if (!Enemy.IsValid())
    {
        return false;
    }
    Enemy->SpawnDefaultController();
    AI = Cast<AAIController>(Enemy->GetController());
    Enemy->GetCharacterMovement()->MaxWalkSpeed = 410.f;
    Attacker = EquipProbe(*Enemy.Get(), true);
    Defender = EquipProbe(*Player.Get(), false);
    UE_LOG(LogFFCrossing, Display, TEXT("Encounter spawn %.2f ms"), 1000. * (FPlatformTime::Seconds() - BeforeSpawn));
    return AI.IsValid();
}

void AFFCrossingProbe::Unload()
{
    Enemy->Destroy();
    if (AI.IsValid())
    {
        AI->Destroy();
    }
    for (auto* Bank : { West.Get(), East.Get() })
    {
        Bank->SetShouldBeVisible(false);
        Bank->SetShouldBeLoaded(false);
        Bank->SetIsRequestingUnloadAndRemoval(true);
    }
    Enter(EStep::Evict, TEXT("Unloading both banks from the safe pier"));
}

void AFFCrossingProbe::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Elapsed += DeltaSeconds;
    if (Elapsed > 18.f || !Player.IsValid())
    {
        Finish(TEXT("Crossing timed out or player missing"));
        return;
    }
    switch (Step)
    {
    case EStep::Warmup:
    {
        if (Elapsed < .75f)
        {
            return;
        }
        int32 Seed = 42;
        FParse::Value(FCommandLine::Get(), TEXT("FFCrossingSeed="), Seed);
        const FGuid WorldId = FGuid::NewGuid();
        Slot = bTemporary ? TEXT("Temp_") + WorldId.ToString(EGuidFormats::Digits)
            : FString::Printf(TEXT("Crossing_%d"), Seed);
        const auto Plan = FFSeedPlan::Build({Seed}, WorldId);
        if (!Plan.Failure.IsEmpty() || !FFActionProbe::Run(GetWorld()))
        {
            Finish(TEXT("Seed or action probe failed"));
            return;
        }
        const auto& Resource = Plan.Cells[0][0];
        const auto& Claim = Plan.Cells[1][0];
        ResourceId = Resource.Id;
        OutpostId = Claim.Id;
        Ore = FVector(-1410 + 80 * Resource.Pad.Position.X, -580 + 80 * Resource.Pad.Position.Y, 0);
        Flag = FVector(1100 + 80 * Claim.Pad.Position.X, 350 + 80 * Claim.Pad.Position.Y, 0);
        UE_LOG(LogFFCrossing, Display, TEXT("Seed %d | ore %s | outpost %s"), Seed, *Ore.ToString(), *Flag.ToString());
        Stream(false);
        break;
    }
    case EStep::Stream:
    case EStep::Restore:
    {
        if (!West->IsLevelVisible() || !East->IsLevelVisible())
        {
            return;
        }
        UE_LOG(LogFFCrossing, Display, TEXT("Both banks visible %.2f ms"), 1000. * (FPlatformTime::Seconds() - Started));
        SiteState = {};
        const double BeforeRead = FPlatformTime::Seconds();
        const auto Read = FFProbeSave::Load(Slot, ResourceId, OutpostId, SiteState);
        UE_LOG(LogFFCrossing, Display, TEXT("Read %.3f ms"), 1000. * (FPlatformTime::Seconds() - BeforeRead));
        UE_LOG(LogFFCrossing, Display, TEXT("Sites before apply: depleted=%d claimed=%d"), SiteState.bDepleted, SiteState.bClaimed);
        if (Step == EStep::Stream && FParse::Param(FCommandLine::Get(), TEXT("FFCrossingResume"))
            && (Read != FFProbeSave::ELoad::Loaded || !SiteState.bDepleted || !SiteState.bClaimed))
        {
            Finish(TEXT("A prior process did not persist both sites"));
            return;
        }
        const FTransform Before = Player->GetActorTransform();
        if (Travel(FVector(80, 485, 0)) || Travel(FVector(730, 0, 0)) || !Before.Equals(Player->GetActorTransform()))
        {
            Finish(TEXT("Rejected travel moved the player"));
            return;
        }
        if (Read == FFProbeSave::ELoad::Error || !CheckTerrain() || !ApplySites(SiteState))
        {
            Finish(TEXT("Unsafe terrain or unreadable site state"));
            return;
        }
        if (Step == EStep::Restore)
        {
            Finish(SiteState.bDepleted && SiteState.bClaimed && Travel(FarPad) && Travel(StartPad)
                ? TEXT("PASS") : TEXT("Restored sites or return trip failed"));
            return;
        }
        if (!Travel(StartPad))
        {
            Finish(TEXT("Unsafe arrival"));
            return;
        }
        Enter(EStep::Harvest, TEXT("Checking the resource site"));
        break;
    }
    case EStep::Harvest:
        // Keep site persistence and character creation off the frame that registered both banks.
        if (Elapsed >= .25f)
        {
            SiteState.bDepleted = true;
            if (!FFProbeSave::Save(Slot, ResourceId, OutpostId, SiteState) || !ApplySites(SiteState))
            {
                Finish(TEXT("Resource depletion failed"));
                return;
            }
            Enter(EStep::Spawn, TEXT("Preparing the encounter"));
        }
        break;
    case EStep::Spawn:
        if (!SpawnEncounter())
        {
            Finish(TEXT("Encounter spawn failed"));
            return;
        }
        Enter(EStep::Path, TEXT("Waiting for a complete route across the bridge"));
        break;
    case EStep::Path:
    case EStep::Pursue:
    {
        if (!AI.IsValid() || !Enemy.IsValid() || !Attacker.IsValid())
        {
            Finish(TEXT("Opponent missing"));
            return;
        }
        const FVector Position = Enemy->GetActorLocation();
        if (Step == EStep::Pursue)
        {
            MaxDetour = FMath::Max(MaxDetour, FMath::Abs(Position.Y));
            bCrossed |= FMath::Abs(Position.X) < 100. && FMath::Abs(Position.Y) < 180. && Position.Z > 70.;
        }
        // Observe the route each frame, but cap decisions at 5 Hz. Never accept a partial path.
        DecisionDelay -= DeltaSeconds;
        if (DecisionDelay > 0.f)
        {
            return;
        }
        DecisionDelay = .2f;
        ++Decisions;
        if (Step == EStep::Path)
        {
            if (AI->MoveToLocation(StartPad + FVector(116, 0, 0), 15.f, false, true, true, true, nullptr, false)
                == EPathFollowingRequestResult::RequestSuccessful)
            {
                UE_LOG(LogFFCrossing, Display, TEXT("Route ready %.2f ms"), 1000. * (FPlatformTime::Seconds() - Started));
                Enter(EStep::Pursue, TEXT("Testing the detour and bridge"));
            }
            return;
        }
        if (Enemy->GetDistanceTo(Player.Get()) <= Attacker->GetReach())
        {
            AI->StopMovement();
            Enemy->SetActorRotation((Player->GetActorLocation() - Position).Rotation());
            UE_LOG(LogFFCrossing, Display, TEXT("Detour %.0f cm, bridge=%d, decisions=%d, pursuit=%.2f s"),
                MaxDetour, bCrossed, Decisions, Elapsed);
            if (MaxDetour < 210. || !bCrossed || !Attacker->TryAttack())
            {
                Finish(TEXT("Invalid route or rejected attack"));
                return;
            }
            Enter(EStep::Strike, TEXT("Checking the enemy hit"));
        }
        break;
    }
    case EStep::Strike:
    {
        if (!Defender.IsValid() || !Attacker.IsValid())
        {
            Finish(TEXT("Missing combatant"));
            return;
        }
        if (Defender->GetHealth() < Defender->GetMaxHealth() && Attacker->IsIdle())
        {
            // Exercise a claim delta, without awarding an actual outpost or changing the player's inventory.
            const FFProbeSave::FState Both{true, true};
            const double BeforeSave = FPlatformTime::Seconds();
            const bool bSaved = FFProbeSave::Save(Slot, ResourceId, OutpostId, Both);
            UE_LOG(LogFFCrossing, Display, TEXT("Claim save %.3f ms"), 1000. * (FPlatformTime::Seconds() - BeforeSave));
            if (!bSaved || !ApplySites(Both))
            {
                Finish(TEXT("Claim failed"));
                return;
            }
            Enter(EStep::Retreat, TEXT("Returning to the pier"));
        }
        break;
    }
    case EStep::Retreat:
        if (!Enemy.IsValid() || !Travel(Pier))
        {
            Finish(TEXT("Retreat failed"));
            return;
        }
        Unload();
        break;
    case EStep::Evict:
        if (!West->IsLevelLoaded() && !East->IsLevelLoaded())
        {
            FVector Spot;
            if (Travel(StartPad) || Travel(FarPad) || !Landing(Pier, Spot)
                || !Player->GetActorLocation().Equals(Spot, 5.))
            {
                Finish(TEXT("Stale collision or missing pier after eviction"));
                return;
            }
            UE_LOG(LogFFCrossing, Display, TEXT("Eviction %.2f ms"), 1000. * (FPlatformTime::Seconds() - Started));
            Stream(true);
        }
        break;
    }
}
