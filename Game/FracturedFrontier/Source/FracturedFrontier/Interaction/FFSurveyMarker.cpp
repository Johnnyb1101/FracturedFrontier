#include "Interaction/FFSurveyMarker.h"

#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Player/FFPlayerState.h"
#include "UObject/ConstructorHelpers.h"

AFFSurveyMarker::AFFSurveyMarker()
{
	UBoxComponent* Bounds = CreateDefaultSubobject<UBoxComponent>(TEXT("MarkerBounds"));
	SetRootComponent(Bounds);
	Bounds->InitBoxExtent(FVector(42, 42, 96));
	Bounds->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto MakePart = [this](FName Name, FVector Offset, FVector Size, float Angle = 0.f)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(RootComponent);
		Part->SetStaticMesh(Cube.Object);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetRelativeLocation(Offset);
		Part->SetRelativeScale3D(Size / 100.0);
		Part->SetRelativeRotation(FRotator(0, 0, Angle));
		return Part;
	};

	// A split stone plinth framing a diamond. The actor origin is at mid-height.
	MakePart(TEXT("Foot"), FVector(0, 0, -85), FVector(84, 84, 22));
	MakePart(TEXT("Stem"), FVector(0, 0, -39), FVector(35, 40, 70));
	MakePart(TEXT("Cap"), FVector(0, 0, -4), FVector(58, 64, 10));
	MakePart(TEXT("WestSpire"), FVector(0, -33, 32), FVector(20, 11, 72), -5);
	MakePart(TEXT("EastSpire"), FVector(0, 33, 32), FVector(20, 11, 72), 5);
	Crystal = MakePart(TEXT("Crystal"), FVector(0, 0, 47), FVector(28, 39, 39), 45);

	Beacon = CreateDefaultSubobject<UPointLightComponent>(TEXT("Beacon"));
	Beacon->SetupAttachment(RootComponent);
	Beacon->SetRelativeLocation(FVector(-32, 0, 44));
	Beacon->SetCastShadows(false);
	Beacon->SetAttenuationRadius(230.f);
	Beacon->SetIntensity(1800.f);
}

void AFFSurveyMarker::BeginPlay()
{
	Super::BeginPlay();
	SetLit(false);
}

void AFFSurveyMarker::SetLit(bool bActivated)
{
	const FLinearColor& Color = bActivated ? ActiveColor : InactiveColor;
	Crystal->SetVectorParameterValueOnMaterials(TEXT("Color"), FVector(Color.R, Color.G, Color.B));
	Crystal->SetRelativeLocation(FVector(0, 0, bActivated ? 68 : 47));
	Beacon->SetLightColor(Color);
}

void AFFSurveyMarker::Refresh(const AFFPlayerState& Player)
{
	SetLit(Player.GetActivatedMarkerId() == AFFPlayerState::SurveyMarkerId());
}

EFFInteractionResult AFFSurveyMarker::TryInteract(AFFPlayerState& Player)
{
	if (Player.GetActivatedMarkerId() == AFFPlayerState::SurveyMarkerId())
	{
		return EFFInteractionResult::AlreadyActivated;
	}
	if (!Player.TryActivateMarker(AFFPlayerState::SurveyMarkerId()))
	{
		return EFFInteractionResult::InvalidState;
	}
	Refresh(Player);
	return EFFInteractionResult::Success;
}
