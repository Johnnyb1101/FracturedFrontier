#include "Region/FFRegionTablet.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"

AFFRegionTablet::AFFRegionTablet()
{
    Stone = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Stone"));
    SetRootComponent(Stone);
    Stone->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    auto* Aim = CreateDefaultSubobject<UBoxComponent>(TEXT("Inscription"));
    Aim->SetupAttachment(Stone);
    Aim->SetRelativeLocation(FVector(0, 0, 85));
    Aim->SetBoxExtent(FVector(35, 51, 85));
    Aim->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Aim->SetCollisionResponseToAllChannels(ECR_Ignore);
    Aim->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Aim->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
}

EFFInteractionResult AFFRegionTablet::TryInteract(AFFPlayerState& Player)
{
    return OnUse.IsBound() ? OnUse.Execute(Player, *this) : EFFInteractionResult::InvalidState;
}
