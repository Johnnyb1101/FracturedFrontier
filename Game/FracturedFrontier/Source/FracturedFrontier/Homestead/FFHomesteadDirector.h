#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Homestead/FFHomestead.h"
#include "InputCoreTypes.h"
#include "Interaction/FFInteractionTypes.h"
#include "FFHomesteadDirector.generated.h"

class AFFCampPiece;
class AFFDuelArena;
class AFFPlayerState;
class UBoxComponent;
class UDirectionalLightComponent;
class UFFCampHUD;

enum class EFFCampMenu : uint8 { Closed, Build, Storage, Routes, Travel };

/** The authored valley opts into construction and world recovery without changing older maps. */
UCLASS()
class AFFHomesteadDirector : public AActor
{
    GENERATED_BODY()

public:
    AFFHomesteadDirector();
    void Initialize(AFFDuelArena& Duel);
    void Update(float DeltaSeconds);
    bool HandleKey(FKey Key);
    bool PrepareChallenge();
    void FinishChallenge(bool bWon);
    void CloseMenu();
    bool Available(int32 SiteId) const { return SiteId != 5 || Home.ClockSeconds >= 120.; }
    FString GetHint(AActor* Target, EFFInteractionResult Result) const;
    FString Guide() const;
    void Save(bool bRecovery);
    void Load(bool bRecovery);

protected:
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFHomesteadPlayTest;
#endif
    UPROPERTY(EditInstanceOnly, Category="Camp")
    TSubclassOf<UFFCampHUD> CampHUDClass;

    UPROPERTY(Transient)
    TObjectPtr<UFFCampHUD> HUD;

    UPROPERTY(Transient)
    TObjectPtr<AFFDuelArena> Arena;

    UPROPERTY(Transient)
    TObjectPtr<UDirectionalLightComponent> Sun;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AFFCampPiece>> Pieces;

    UPROPERTY(Transient)
    TObjectPtr<AFFCampPiece> Preview;

    UPROPERTY()
    TObjectPtr<UBoxComponent> Gate;

    TWeakObjectPtr<AFFCampPiece> Source;
    FFFHomestead Home;
    EFFCampMenu Menu = EFFCampMenu::Closed;
    EFFPiece Selected = EFFPiece::Foundation;
    int32 Row = 0;
    int32 EncounterLife = 0;
    float Delay = 0.f;
    float RespawnDelay = 0.f;
    float AutoSaveDelay = 90.f;
    bool bUsingCopy = false;

    bool CanAct() const;
    bool CanReach(const AFFCampPiece& Piece) const;
    bool SafeFloor(FVector Point, FVector& Out, bool bCache = false) const;
    bool Landing(FVector Center, FVector& Out, bool bCache = false) const;
    bool RespawnPoint(FVector& Out) const;
    void Respawn();
    void Travel();
    void SetLighting();
    void Rebuild();
    void RefreshPanel();
    void Show(EFFCampMenu Mode, AFFCampPiece* From = nullptr);
    FString Direction(FVector Destination) const;
    AFFCampPiece* Spawn(EFFPiece Kind, FVector WorldPosition, bool bPreview = false);
    EFFInteractionResult Use(AFFPlayerState& Player, AFFCampPiece& Piece);
    FText Placement(FVector& Point) const;
    void Build(bool bRemove);
    void Store(bool bDeposit);
    void Rest(bool bPassTime);
    bool Checkpoint(bool bCopy, bool bAutomatic);
};
