#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Feasibility/FFProbeSave.h"
#include "FFCrossingProbe.generated.h"

class AAIController;
class ACharacter;
class UFFCombatComponent;
class ULevelStreamingDynamic;

/** Opt-in test map only. Drives one traversal, encounter, eviction and reverse reload. */
UCLASS()
class AFFCrossingProbe : public AActor
{
    GENERATED_BODY()

public:
    AFFCrossingProbe();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    bool IsFinished() const { return !Result.IsEmpty(); }
    bool Passed() const { return Result == TEXT("PASS"); }
    const FString& GetResult() const { return Result; }

private:
    UPROPERTY(EditInstanceOnly, Category="Crossing")
    TSubclassOf<ACharacter> OpponentClass;

    UPROPERTY(EditInstanceOnly, Category="Crossing")
    TSoftObjectPtr<UWorld> WestBank;

    UPROPERTY(EditInstanceOnly, Category="Crossing")
    TSoftObjectPtr<UWorld> EastBank;

    UPROPERTY(Transient)
    TObjectPtr<ULevelStreamingDynamic> West;

    UPROPERTY(Transient)
    TObjectPtr<ULevelStreamingDynamic> East;

    TWeakObjectPtr<ACharacter> Player;
    TWeakObjectPtr<ACharacter> Enemy;
    TWeakObjectPtr<AAIController> AI;
    TWeakObjectPtr<UFFCombatComponent> Defender;
    TWeakObjectPtr<UFFCombatComponent> Attacker;

    enum class EStep { Warmup, Stream, Harvest, Spawn, Path, Pursue, Strike, Retreat, Evict, Restore };
    FFProbeSave::FState SiteState;
    EStep Step = EStep::Warmup;
    float Elapsed = 0.f;
    float DecisionDelay = 0.f;
    double Started = 0.;
    double MaxDetour = 0.;
    int32 Decisions = 0;
    FString Result;
    FString Slot;
    FString ResourceId;
    FString OutpostId;
    FVector Ore;
    FVector Flag;
    bool bTemporary = true;
    bool bCrossed = false;

    void Enter(EStep Next, const TCHAR* Label);
    void Finish(const TCHAR* Outcome);
    void CleanUpSlot();
    void Stream(bool bReverse);
    bool Landing(const FVector& Point, FVector& Destination) const;
    bool Travel(const FVector& Point);
    bool CheckTerrain() const;
    bool ApplySites(const FFProbeSave::FState& State);
    bool SpawnEncounter();
    void Unload();
};
