#include "Region/FFBossPresentation.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionProgress.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    UStaticMeshComponent* Decoration(AActor& Owner, UStaticMesh* Mesh, USceneComponent* Parent, FName Socket = NAME_None)
    {
        auto* Part = NewObject<UStaticMeshComponent>(&Owner, NAME_None, RF_Transient);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCanEverAffectNavigation(false);
        Part->SetStaticMesh(Mesh);
        Part->SetVisibility(false);
        Part->SetupAttachment(Parent, Socket);
        Part->RegisterComponent();
        return Part;
    }
}

UFFBossPresentation::UFFBossPresentation()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Crest(TEXT("/Game/FracturedFrontier/Region/SM_BellCrown"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Crack(TEXT("/Game/FracturedFrontier/Region/SM_BellFracture"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Warning(TEXT("/Game/FracturedFrontier/Region/SM_BellWarning"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Fault(TEXT("/Game/FracturedFrontier/Region/SM_BellFault"));
    CrownMesh = Crest.Object;
    CrackMesh = Crack.Object;
    WarningMesh = Warning.Object;
    FaultMesh = Fault.Object;
}

void UFFBossPresentation::Initialize(APlayerController& Controller, ACharacter& Character)
{
    PC = &Controller;
    Player = &Character;
    AActor& Owner = *GetOwner();
    Fracture = Decoration(Owner, CrackMesh, Owner.GetRootComponent());
    Fracture->SetWorldLocation(FVector::ZeroVector);
    for (int32 Index = 0; Index < 2; ++Index)
    {
        Warnings.Add(Decoration(Owner, WarningMesh, Owner.GetRootComponent()));
        Faults.Add(Decoration(Owner, FaultMesh, Owner.GetRootComponent()));
    }
}

void UFFBossPresentation::Crown(ACharacter* Boss)
{
    const FName Head(TEXT("head"));
    if (Boss && Boss->GetMesh() && Boss->GetMesh()->DoesSocketExist(Head))
    {
        UStaticMeshComponent* Crest = Decoration(*Boss, CrownMesh, Boss->GetMesh(), Head);
        Crest->SetWorldRotation(Boss->GetActorQuat());
        Crest->SetVisibility(true);
    }
}

void UFFBossPresentation::ShowFracture(bool bVisible)
{
    Fracture->SetVisibility(bVisible);
}

void UFFBossPresentation::UpdateFloor(const UFFMineEncounter& Fight)
{
    using namespace FFBellCourt;
    const int32 Parity = Fight.HazardParity();
    for (int32 Index = 0; Index < Warnings.Num(); ++Index)
    {
        if (Parity != ShownParity)
        {
            const double X = CenterX - FloorHalfWidth + LaneWidth * (2 * Index + Parity + .5);
            Warnings[Index]->SetWorldLocation(FVector(X, CenterY, 5.));
            Faults[Index]->SetWorldLocation(FVector(X, CenterY, 7.));
            Warnings[Index]->SetVisibility(Parity != INDEX_NONE);
            Faults[Index]->SetVisibility(Parity != INDEX_NONE);
        }
        if (Parity != INDEX_NONE)
        {
            // The outer chevrons show the entire hit zone before the interior fissures spread.
            const float T = Fight.HazardProgress();
            Faults[Index]->SetWorldScale3D(FVector(.3f + T * .7f, .1f + T * .9f, 1.f));
        }
    }
    ShownParity = Parity;
}

void UFFBossPresentation::StartScene()
{
    PreviousTarget = PC->GetViewTarget();
    PreviousLook = PC->GetControlRotation();
    bShowing = true;
    PC->SetIgnoreMoveInput(true);
    PC->SetIgnoreLookInput(true);
    Player->GetCharacterMovement()->StopMovementImmediately();
    Player->StopJumping();
    Player->ConsumeMovementInputVector();
    FActorSpawnParameters Params;
    Params.ObjectFlags |= RF_Transient;
    Camera = GetWorld()->SpawnActor<ACameraActor>(Params);
    if (Camera.IsValid())
    {
        auto* Lens = Camera->GetCameraComponent();
        Lens->bConstrainAspectRatio = false;
        Lens->SetFieldOfView(62.f);
        PC->SetViewTarget(Camera.Get());
    }
}

void UFFBossPresentation::Frame(uint8 Scene, float Alpha, const FVector& Focus)
{
    Player->StopJumping();
    Player->ConsumeMovementInputVector();
    const float Ease = FMath::SmoothStep(0.f, 1.f, Alpha);
    FVector Location, Target;
    if (Scene == FFFRegionProgress::SeenIntro)
    {
        Location = Focus + FMath::Lerp(FVector(320, -530, 151), FVector(48, -296, 4), Ease);
        Target = Focus + FVector(0, 0, FMath::Lerp(119., 54., Ease));
    }
    else if (Scene == FFFRegionProgress::SeenTransition)
    {
        ShowFracture(Alpha >= .26f);
        Location = FMath::Lerp(FVector(3435, 3840, 424), FVector(3170, 3080, 889), Ease);
        Target = FMath::Lerp(FVector(3200, 4780, 571), FVector(3200, 4010, 235), Ease);
    }
    else
    {
        Location = Focus + FMath::Lerp(FVector(-278, -315, 78), FVector(-65, -444, 240), Ease);
        Target = FMath::Lerp(Focus, FVector(3200, 4720, 504), Ease * .72f);
    }
    if (Camera.IsValid())
    {
        Camera->SetActorLocationAndRotation(Location, (Target - Location).Rotation());
    }
}

void UFFBossPresentation::StopScene()
{
    if (!bShowing) { return; }
    bShowing = false;
    if (PC.IsValid())
    {
        PC->SetIgnoreMoveInput(false);
        PC->SetIgnoreLookInput(false);
        AActor* Target = PreviousTarget.IsValid() ? PreviousTarget.Get() : Player.Get();
        if (Target) { PC->SetViewTarget(Target); }
        PC->SetControlRotation(PreviousLook);
    }
    if (Camera.IsValid()) { Camera->Destroy(); }
    Camera.Reset();
}
