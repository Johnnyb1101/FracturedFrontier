#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FFBossPresentation.generated.h"

class ACameraActor;
class ACharacter;
class UFFMineEncounter;
class UStaticMesh;
class UStaticMeshComponent;

/** Local visuals only. The encounter owns hit timing and the session owns scene completion. */
UCLASS()
class UFFBossPresentation : public UActorComponent
{
    GENERATED_BODY()

public:
    UFFBossPresentation();
    void Initialize(APlayerController& Controller, ACharacter& Character);
    void Crown(ACharacter* Boss);
    void UpdateFloor(const UFFMineEncounter& Fight);
    void ShowFracture(bool bVisible);
    void StartScene();
    void Frame(uint8 Scene, float Alpha, const FVector& Focus);
    void StopScene();

private:
    UPROPERTY()
    TObjectPtr<UStaticMesh> CrownMesh;

    UPROPERTY()
    TObjectPtr<UStaticMesh> CrackMesh;

    UPROPERTY()
    TObjectPtr<UStaticMesh> WarningMesh;

    UPROPERTY()
    TObjectPtr<UStaticMesh> FaultMesh;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Fracture;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMeshComponent>> Warnings;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMeshComponent>> Faults;

    TWeakObjectPtr<APlayerController> PC;
    TWeakObjectPtr<ACharacter> Player;
    TWeakObjectPtr<ACameraActor> Camera;
    TWeakObjectPtr<AActor> PreviousTarget;
    FRotator PreviousLook = FRotator::ZeroRotator;
    bool bShowing = false;
    int32 ShownParity = INDEX_NONE;
};
