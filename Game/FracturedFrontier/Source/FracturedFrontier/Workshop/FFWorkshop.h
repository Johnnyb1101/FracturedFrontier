#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "Interaction/FFInteractionTypes.h"
#include "FFWorkshop.generated.h"

class AFFDuelArena;
class AFFPlayerState;
class AFFWorkshopSite;
class AFracturedFrontierCharacter;
class UFFWorkshopHUD;

/** Opt-in extension to the training court. The arena owns input and combat timing. */
UCLASS()
class AFFWorkshop : public AActor
{
    GENERATED_BODY()

public:
    AFFWorkshop();
    void Initialize(AFFDuelArena& Duel);
    void Update(float DeltaSeconds);
    bool HandleKey(FKey Key, int32 RecipeIndex);
    void ClosePack();
    void RefreshSites();
    FString GetGuide() const;
    float GetStaminaBonus() const { return TonicRemaining > 0.f ? 30.f : 0.f; }
    void Save(bool bRecovery);
    void Load(bool bRecovery);

protected:
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    friend class AFFHomesteadDirector;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFHomesteadPlayTest;
    friend class FFFWorkshopPlayTest;
#endif

    UPROPERTY(EditInstanceOnly, Category="Workshop")
    TSubclassOf<UFFWorkshopHUD> WorkshopHUDClass;

    UPROPERTY(Transient)
    TObjectPtr<UFFWorkshopHUD> HUD;

    UPROPERTY(Transient)
    TObjectPtr<AFFDuelArena> Arena;

    UPROPERTY(Transient)
    TObjectPtr<AFracturedFrontierCharacter> Character;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AFFWorkshopSite>> Sites;

    bool bPackOpen = false;
    bool bAtForge = false;
    bool bRefreshPack = false;
    int32 SelectedRow = 0;
    float TonicRemaining = 0.f;
    float HintDelay = 0.f;

    bool CanUsePack() const;
    bool InReach(const AFFWorkshopSite& Site) const;
    EFFInteractionResult UseSite(AFFPlayerState& Player, AFFWorkshopSite& Site);
    void InteractionFeedback(EFFInteractionResult Result);
    FString GetAimHint() const;
    void Craft(int32 RecipeIndex);
};
