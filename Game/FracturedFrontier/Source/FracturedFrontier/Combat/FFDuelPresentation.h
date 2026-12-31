#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FFDuelPresentation.generated.h"

class UAnimMontage;
class UAnimSequence;
class UAnimSequenceBase;
class UFFCombatPoseTick;
class UFFGuardSequence;
class UFFCombatComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
enum class EFFCombatPhase : uint8;
enum class EFFCombatResult : uint8;
struct FFFSwordContact;

/** Hand-mounted weapons and animation cues driven by the local duel's combat phases. */
UCLASS()
class FRACTUREDFRONTIER_API UFFDuelPresentation : public UActorComponent
{
    GENERATED_BODY()

public:
    UFFDuelPresentation();
    void Initialize(UFFCombatComponent* Combat, bool bEnemy);
    void SetPlayerSwordQuality(int32 Quality);
    void SetPlayerBuckler(bool bEquipped);
    bool HasPlayerBuckler() const;

protected:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    friend class UFFCombatPoseTick;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFFSwordPresentationTest;
    friend class FFFPracticePlayTest;
#endif
    void BuildSword();
    void BuildBuckler();
    void BuildEnemyArmor();
    void BuildEffects();
    void AddVisual(USceneComponent& Part, USceneComponent& Parent, FName Socket = NAME_None);
    UMaterialInstanceDynamic* MakeColor(const FLinearColor& Color);
    UStaticMeshComponent* AddShape(USceneComponent& Parent, UStaticMesh* Shape, UMaterialInterface* Material,
        const FVector& Center, const FVector& Size, const FRotator& Rotation = FRotator::ZeroRotator,
        bool bCastShadow = true, FName Socket = NAME_None);
    void UpdateMontage(EFFCombatPhase Phase, float Progress, float DeltaTime);
    void SetFallen(bool bFallen);
    void UpdateSword(EFFCombatPhase Phase, float Progress);
    void UpdateEffects(EFFCombatPhase Phase, float Progress, float DeltaTime);
    void OnSwordContact(EFFCombatResult Result, const FFFSwordContact& Contact);
    void UpdateImpact(float DeltaTime);

    UPROPERTY() TObjectPtr<UFFCombatComponent> Combat;
    UPROPERTY() TObjectPtr<USkeletalMeshComponent> CharacterMesh;
    UPROPERTY(Transient) TObjectPtr<UFFCombatPoseTick> PoseTick;
    UPROPERTY() TObjectPtr<USceneComponent> Sword;
    UPROPERTY() TObjectPtr<USceneComponent> Buckler;
    UPROPERTY() TObjectPtr<USceneComponent> Steel;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> SwordPoint;
    UPROPERTY() TObjectPtr<UPointLightComponent> SwordLight;
    UPROPERTY() TObjectPtr<UPointLightComponent> ImpactLight;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SwordInlay;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Blade;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ImpactMaterial;
    UPROPERTY() TArray<TObjectPtr<USceneComponent>> Visuals;
    UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> OriginalEnemyMaterials;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Sparks;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Trail;

    UPROPERTY() TObjectPtr<UStaticMesh> BoxShape;
    UPROPERTY() TObjectPtr<UStaticMesh> RoundShape;
    UPROPERTY() TObjectPtr<UStaticMesh> ConeShape;
    UPROPERTY() TObjectPtr<UStaticMesh> CylinderShape;
    UPROPERTY() TObjectPtr<UMaterialInterface> ShapeMaterial;
    UPROPERTY() TObjectPtr<UAnimSequence> OpeningStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayerOpeningStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayerReturnStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayerLinkedReturnStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayerDiagonalStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayerLinkedDiagonalStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> ReturnStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> DiagonalStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> LinkedReturnStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> LinkedDiagonalStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> HeavyStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayerHeavyStrike;
    UPROPERTY() TObjectPtr<UAnimSequence> OverheadStrike;
    UPROPERTY(Transient) TObjectPtr<UFFGuardSequence> GuardPose;
    UPROPERTY(Transient) TObjectPtr<UFFGuardSequence> BucklerGuardPose;
    UPROPERTY(Transient) TObjectPtr<UFFGuardSequence> CarryPose;
    UPROPERTY() TObjectPtr<UAnimSequence> StaggerPose;
    UPROPERTY() TObjectPtr<UAnimSequenceBase> CurrentPose;
    UPROPERTY(Transient) TObjectPtr<UFFGuardSequence> AttackPose;
    UPROPERTY() TObjectPtr<UAnimMontage> CurrentMontage;

    TArray<FVector> SparkVelocities;
    TArray<float> TrailAges;
    FVector ImpactOrigin = FVector::ZeroVector;
    FVector PreviousTip = FVector::ZeroVector;
    FVector GripDirection = FVector::ForwardVector;
    FVector GripEdge = FVector::ZeroVector;
    float GripWeight = 0.f;
    float SettleTime = 0.f;
    float BucklerRaise = 0.f;
    float BucklerReactionAge = 1.f;
    FVector PointRest = FVector::ZeroVector;
    FLinearColor Accent = FLinearColor::White;
    float DeathTime = 0.f;
    FTransform MeshRest;
    FName MeshProfile;
    bool bSimulatingFall = false;
    EFFCombatResult ImpactResult{};
    float ImpactAge = 1.f;
    float ImpactDuration = 0.f;
    bool bFreshImpact = false;
    int32 NextTrail = 0;
    bool bTrackingTip = false;
    bool bEnemy = false;
};

/** Updates the combat slot before the mesh evaluates its bones for this frame. */
UCLASS(Transient)
class UFFCombatPoseTick : public UActorComponent
{
    GENERATED_BODY()

public:
    UFFCombatPoseTick();

protected:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
    friend class UFFDuelPresentation;
    TWeakObjectPtr<UFFDuelPresentation> Presentation;
};
