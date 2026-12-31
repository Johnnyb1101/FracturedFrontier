#include "Combat/FFDuelPresentation.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/FFCombatComponent.h"
#include "Combat/FFGuardSequence.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    const FName RightHand(TEXT("hand_r"));
    const FName LeftHand(TEXT("hand_l"));
    const FName MiddleFinger(TEXT("middle_01_r"));
    const FName DefaultSlot(TEXT("DefaultSlot"));
    const FName ColorParameter(TEXT("Color"));
    constexpr float TrailLifetime = .095f;
    constexpr double GuardOffset = 10.;
    constexpr double BladeLength = 115.;
    constexpr double PointLength = 20.;

    // Let the wrist coast into the next draw, always short of its midpoint.
    // Combat alone determines whether a follow-up starts and when it can hit.
    float SettledDraw(float Seconds)
    {
        return .5f * Seconds / (.09f + Seconds);
    }
}

UFFCombatPoseTick::UFFCombatPoseTick()
{
    PrimaryComponentTick.bCanEverTick = true;
}

void UFFCombatPoseTick::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    UFFDuelPresentation* Visual = Presentation.Get();
    if (Visual && Visual->IsComponentTickEnabled() && IsValid(Visual->Combat) && IsValid(Visual->CharacterMesh))
    {
        Visual->UpdateMontage(Visual->Combat->GetPhase(), Visual->Combat->GetPhaseProgress(), DeltaTime);
    }
}

UFFDuelPresentation::UFFDuelPresentation()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;

    static const ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static const ConstructorHelpers::FObjectFinder<UStaticMesh> Round(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static const ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
    static const ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Opening(TEXT(
        "/Game/FracturedFrontier/Combat/AS_FFSwordOpen.AS_FFSwordOpen"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> PlayerOpening(TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordOpen_WristTest.AS_FFSwordOpen_WristTest"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> PlayerReturn(TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordReturn_CoordinatedTest.AS_FFSwordReturn_CoordinatedTest"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> PlayerLinkedReturn(TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordLinkedReturn_CoordinatedTest.AS_FFSwordLinkedReturn_CoordinatedTest"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> PlayerDiagonal(TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordDiagonal_EdgeReadyTest.AS_FFSwordDiagonal_EdgeReadyTest"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> PlayerLinkedDiagonal(TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordLinkedDiagonal_EdgeReadyTest.AS_FFSwordLinkedDiagonal_EdgeReadyTest"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Return(TEXT(
        "/Game/FracturedFrontier/Combat/AS_FFSwordReturn.AS_FFSwordReturn"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Diagonal(TEXT(
        "/Game/FracturedFrontier/Combat/AS_FFSwordDiagonal.AS_FFSwordDiagonal"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> LinkedReturn(TEXT(
        "/Game/FracturedFrontier/Combat/AS_FFSwordLinkedReturn.AS_FFSwordLinkedReturn"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> LinkedDiagonal(TEXT(
        "/Game/FracturedFrontier/Combat/AS_FFSwordLinkedDiagonal.AS_FFSwordLinkedDiagonal"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Heavy(TEXT(
        "/Game/FracturedFrontier/Combat/AS_FFSwordHeavy.AS_FFSwordHeavy"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> PlayerHeavy(TEXT(
        "/Game/FracturedFrontier/Combat/Authoring/AS_FFSwordHeavy_ThrustV5.AS_FFSwordHeavy_ThrustV5"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Overhead(TEXT(
        "/Game/FracturedFrontier/Combat/AS_FFSwordOverhead.AS_FFSwordOverhead"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Stagger(TEXT(
        "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Med_01.MM_HitReact_Front_Med_01"));

    BoxShape = Box.Object;
    RoundShape = Round.Object;
    ConeShape = Cone.Object;
    CylinderShape = Cylinder.Object;
    ShapeMaterial = Material.Object;
    OpeningStrike = Opening.Object;
    PlayerOpeningStrike = PlayerOpening.Object;
    PlayerReturnStrike = PlayerReturn.Object;
    PlayerLinkedReturnStrike = PlayerLinkedReturn.Object;
    PlayerDiagonalStrike = PlayerDiagonal.Object;
    PlayerLinkedDiagonalStrike = PlayerLinkedDiagonal.Object;
    ReturnStrike = Return.Object;
    DiagonalStrike = Diagonal.Object;
    LinkedReturnStrike = LinkedReturn.Object;
    LinkedDiagonalStrike = LinkedDiagonal.Object;
    HeavyStrike = Heavy.Object;
    PlayerHeavyStrike = PlayerHeavy.Object;
    OverheadStrike = Overhead.Object;
    StaggerPose = Stagger.Object;
}

void UFFDuelPresentation::Initialize(UFFCombatComponent* InCombat, bool bInEnemy)
{
    const ACharacter* Fighter = Cast<ACharacter>(GetOwner());
    USkeletalMeshComponent* Mesh = Fighter ? Fighter->GetMesh() : nullptr;
    if (Combat || !InCombat || !Mesh || !Mesh->DoesSocketExist(RightHand))
    {
        return;
    }

    Combat = InCombat;
    CharacterMesh = Mesh;
    MeshRest = Mesh->GetRelativeTransform();
    MeshProfile = Mesh->GetCollisionProfileName();
    Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    bEnemy = bInEnemy;
    if (!bEnemy)
    {
        // Never show the old sweeping heavy against the new thrust geometry.
        ensureMsgf(PlayerHeavyStrike, TEXT("Approved player heavy thrust animation is missing"));
        HeavyStrike = PlayerHeavyStrike;
    }
    // The approved light-sword clips form one coherent set for the player only.
    // Never mix a revised seam with a shared clip if an asset is unavailable.
    if (!bEnemy && PlayerOpeningStrike && PlayerReturnStrike && PlayerLinkedReturnStrike
        && PlayerDiagonalStrike && PlayerLinkedDiagonalStrike)
    {
        CarryPose = UFFGuardSequence::Create(this, PlayerOpeningStrike);
        if (CarryPose)
        {
            OpeningStrike = PlayerOpeningStrike;
            ReturnStrike = PlayerReturnStrike;
            LinkedReturnStrike = PlayerLinkedReturnStrike;
            DiagonalStrike = PlayerDiagonalStrike;
            LinkedDiagonalStrike = PlayerLinkedDiagonalStrike;
        }
    }
    Accent = bEnemy ? FLinearColor(.95f, .09f, .025f) : FLinearColor(1.f, .59f, .17f);
    BuildSword();
    if (bEnemy)
    {
        BuildEnemyArmor();
    }
    BuildEffects();

    Combat->OnSwordContact.AddUObject(this, &UFFDuelPresentation::OnSwordContact);
    PoseTick = NewObject<UFFCombatPoseTick>(GetOwner(), NAME_None, RF_Transient);
    PoseTick->Presentation = this;
    PoseTick->RegisterComponent();
    PoseTick->AddTickPrerequisiteComponent(Combat);
    PoseTick->AddTickPrerequisiteComponent(Fighter->GetCharacterMovement());
    Mesh->AddTickPrerequisiteComponent(PoseTick);
    AddTickPrerequisiteComponent(Combat);
    AddTickPrerequisiteComponent(CharacterMesh);
    SetComponentTickEnabled(true);
    UpdateSword(Combat->GetPhase(), Combat->GetPhaseProgress());
}

void UFFDuelPresentation::AddVisual(USceneComponent& Part, USceneComponent& Parent, FName Socket)
{
    Part.SetupAttachment(&Parent, Socket);
    Part.SetMobility(EComponentMobility::Movable);
    GetOwner()->AddInstanceComponent(&Part);
    Part.RegisterComponent();
    Visuals.Add(&Part);
}

UMaterialInstanceDynamic* UFFDuelPresentation::MakeColor(const FLinearColor& Color)
{
    if (UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(ShapeMaterial, this))
    {
        Material->SetVectorParameterValue(ColorParameter, Color);
        return Material;
    }
    return nullptr;
}

UStaticMeshComponent* UFFDuelPresentation::AddShape(USceneComponent& Parent, UStaticMesh* Shape,
    UMaterialInterface* Material, const FVector& Center, const FVector& Size, const FRotator& Rotation,
    bool bCastShadow, FName Socket)
{
    UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(GetOwner());
    Part->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
    Part->SetGenerateOverlapEvents(false);
    Part->SetCanEverAffectNavigation(false);
    Part->SetCastShadow(bCastShadow);
    Part->SetStaticMesh(Shape);
    Part->SetMaterial(0, Material);
    if (Shape)
    {
        const FBox Bounds = Shape->GetBoundingBox();
        const FVector Scale = Size / Bounds.GetSize();
        Part->SetRelativeTransform(FTransform(Rotation, Center - Rotation.RotateVector(Bounds.GetCenter() * Scale), Scale));
    }
    AddVisual(*Part, Parent, Socket);
    return Part;
}

void UFFDuelPresentation::SetPlayerSwordQuality(int32 Quality)
{
    if (!bEnemy && Blade)
    {
        Accent = Quality == 2 ? FLinearColor(1.f, .22f, .04f)
            : Quality == 1 ? FLinearColor(.12f, .92f, .85f) : FLinearColor(1.f, .59f, .17f);
        Blade->SetVectorParameterValue(ColorParameter, Quality == 2 ? FLinearColor(.52f, .097f, .025f)
            : Quality == 1 ? FLinearColor(.04f, .25f, .29f) : FLinearColor(.23f, .31f, .37f));
    }
}

void UFFDuelPresentation::BuildSword()
{
    Sword = NewObject<USceneComponent>(GetOwner());
    AddVisual(*Sword, *CharacterMesh, RightHand);

    UMaterialInterface* Edge = MakeColor(bEnemy ? FLinearColor(.58f, .36f, .29f) : FLinearColor(.72f, .78f, .82f));
    Blade = MakeColor(bEnemy ? FLinearColor(.16f, .045f, .035f) : FLinearColor(.23f, .31f, .37f));
    UMaterialInterface* Hilt = MakeColor(bEnemy ? FLinearColor(.32f, .060f, .024f) : FLinearColor(.57f, .30f, .071f));
    UMaterialInterface* Leather = MakeColor(FLinearColor(.028f, .018f, .016f));
    SwordInlay = MakeColor(Accent);

    // The grip is centered on the palm. The blade runs along local +X.
    const FRotator PointAlongX(-90., 0., 0.);
    // The placeholder grip stays in the palm. Adjust only the steel beyond the crossguard.
    Steel = NewObject<USceneComponent>(GetOwner());
    AddVisual(*Steel, *Sword);
    Steel->SetRelativeLocation(FVector(GuardOffset, 0., 0.));
    AddShape(*Steel, BoxShape, Edge, FVector(48., 0., 0.), FVector(96., 7.1, .85));
    AddShape(*Steel, BoxShape, Blade, FVector(46., 0., 0.), FVector(94., 4.6, 1.8));
    // The cone's length runs along local Z. Keep it rigid, separate from the X-scaled blade.
    SwordPoint = AddShape(*Sword, ConeShape, Edge, FVector(GuardOffset + BladeLength - PointLength * .5, 0., 0.),
        FVector(1.7, 7.1, PointLength), PointAlongX);
    PointRest = SwordPoint->GetRelativeLocation();
    AddShape(*Sword, BoxShape, Hilt, FVector(10., 0., 0.), FVector(8., 8.7, 3.8));
    AddShape(*Steel, BoxShape, SwordInlay, FVector(29., 0., 0.), FVector(49., 1.3, 2.05));

    for (const double Side : {-1., 1.})
    {
        AddShape(*Sword, BoxShape, Hilt, FVector(8., Side * 8.4, 0.), FVector(4.2, 12., 3.8),
            FRotator(0., Side * 17., 0.));
        AddShape(*Sword, RoundShape, SwordInlay, FVector(6.2, Side * 14.2, 0.), FVector(5., 4.7, 4.9));
    }
    AddShape(*Sword, CylinderShape, Leather, FVector(-3., 0., 0.), FVector(4.4, 4.4, 18.), PointAlongX);
    for (int32 Ring = 0; Ring < 4; ++Ring)
    {
        AddShape(*Sword, CylinderShape, Hilt, FVector(-10. + 4.4 * Ring, 0., 0.), FVector(4.65, 4.65, .7), PointAlongX);
    }
    AddShape(*Sword, BoxShape, Hilt, FVector(-14., 0., 0.), FVector(4.8, 5.8, 5.8), FRotator(0., 0., 45.));
    AddShape(*Sword, RoundShape, SwordInlay, FVector(-16.3, 0., 0.), FVector(3.4, 4.3, 4.3));
}

bool UFFDuelPresentation::HasPlayerBuckler() const
{
    return IsValid(Buckler) && Buckler->IsVisible();
}

void UFFDuelPresentation::SetPlayerBuckler(bool bEquipped)
{
    if (bEnemy || !IsValid(CharacterMesh)) { return; }
    if (bEquipped && !IsValid(Buckler)) { BuildBuckler(); }
    if (IsValid(Buckler)) { Buckler->SetVisibility(bEquipped, true); }
    if (!bEquipped) { BucklerRaise = 0.f; BucklerReactionAge = 1.f; }
}

void UFFDuelPresentation::BuildBuckler()
{
    const FName Middle(TEXT("middle_01_l")), Index(TEXT("index_01_l")), Pinky(TEXT("pinky_01_l"));
    if (!CharacterMesh->DoesSocketExist(LeftHand) || !CharacterMesh->DoesSocketExist(Middle)
        || !CharacterMesh->DoesSocketExist(Index) || !CharacterMesh->DoesSocketExist(Pinky)) { return; }

    // Calibrate the center grip in hand space, not facing space. The whole
    // buckler then follows the left hand through strikes, travel and rolls.
    const FTransform Hand = CharacterMesh->GetSocketTransform(LeftHand);
    const FVector Finger = Hand.InverseTransformPosition(CharacterMesh->GetSocketLocation(Middle));
    const FVector Across = Hand.InverseTransformPosition(CharacterMesh->GetSocketLocation(Index))
        - Hand.InverseTransformPosition(CharacterMesh->GetSocketLocation(Pinky));
    const FVector Dorsal = FVector::CrossProduct(Finger, Across).GetSafeNormal();
    if (Dorsal.IsNearlyZero()) { return; }

    Buckler = NewObject<USceneComponent>(GetOwner());
    Buckler->ComponentTags.Add(TEXT("FFPracticeBuckler"));
    AddVisual(*Buckler, *CharacterMesh, LeftHand);
    Buckler->SetRelativeLocation(Finger * .57);
    Buckler->SetRelativeRotation(FRotationMatrix::MakeFromZX(Dorsal, Finger).Rotator());

    // 31 cm iron center-grip shield: dished face, rolled edge, raised boss,
    // rivets and a leather grip behind the boss. Presentation only.
    UMaterialInterface* Iron = MakeColor(FLinearColor(.11f, .14f, .16f));
    UMaterialInterface* Face = MakeColor(FLinearColor(.29f, .33f, .32f));
    UMaterialInterface* Edge = MakeColor(FLinearColor(.51f, .55f, .53f));
    UMaterialInterface* Brass = MakeColor(FLinearColor(.51f, .32f, .13f));
    UMaterialInterface* Leather = MakeColor(FLinearColor(.055f, .032f, .022f));
    AddShape(*Buckler, CylinderShape, Iron, FVector(0., 0., 7.), FVector(31., 31., 2.4));
    AddShape(*Buckler, CylinderShape, Edge, FVector(0., 0., 8.2), FVector(31., 31., .9));
    AddShape(*Buckler, RoundShape, Face, FVector(0., 0., 8.1), FVector(28.4, 28.4, 4.5));
    AddShape(*Buckler, CylinderShape, Brass, FVector(0., 0., 10.4), FVector(13., 13., 1.2));
    AddShape(*Buckler, RoundShape, Edge, FVector(0., 0., 12.1), FVector(10.2, 10.2, 8.5));
    for (int32 Rivet = 0; Rivet < 8; ++Rivet)
    {
        const double Angle = Rivet * UE_PI / 4.;
        AddShape(*Buckler, RoundShape, Brass, FVector(12.5 * FMath::Cos(Angle), 12.5 * FMath::Sin(Angle), 9.4),
            FVector(1.5, 1.5, 1.1));
    }
    for (const double Side : {-1., 1.})
    {
        AddShape(*Buckler, BoxShape, Iron, FVector(0., Side * 6., 3.5), FVector(2., 2., 6.));
    }
    AddShape(*Buckler, CylinderShape, Leather, FVector::ZeroVector, FVector(2.8, 2.8, 13.), FRotator(0., 0., 90.));
}

void UFFDuelPresentation::BuildEnemyArmor()
{
    const FName Tint(TEXT("Tint"));
    const FLinearColor ArmorTint(.20f, .085f, .072f);
    UMaterialInterface* Iron = MakeColor(FLinearColor(.065f, .040f, .044f));
    UMaterialInterface* Plate = MakeColor(FLinearColor(.27f, .071f, .053f));
    for (int32 Slot = 0; Slot < CharacterMesh->GetNumMaterials(); ++Slot)
    {
        UMaterialInterface* Original = CharacterMesh->GetMaterial(Slot);
        OriginalEnemyMaterials.Add(Original);
        UMaterialInstanceDynamic* Tinted = CharacterMesh->CreateDynamicMaterialInstance(Slot);
        if (Tinted)
        {
            Tinted->SetVectorParameterValue(Tint, ArmorTint);
        }
    }

    // Lay out the plates in facing space, then follow the corresponding animated bones.
    auto ArmorPiece = [this](FName Bone, UStaticMesh* Shape, UMaterialInterface* Material,
        const FVector& Offset, const FVector& Size, const FRotator& Rotation = FRotator::ZeroRotator)
    {
        if (CharacterMesh->DoesSocketExist(Bone))
        {
            const FTransform Socket = CharacterMesh->GetSocketTransform(Bone);
            const FQuat Facing = GetOwner()->GetActorQuat();
            const FVector LocalOffset = Socket.InverseTransformVectorNoScale(Facing.RotateVector(Offset));
            const FQuat LocalRotation = Socket.GetRotation().Inverse() * Facing * Rotation.Quaternion();
            AddShape(*CharacterMesh, Shape, Material, LocalOffset, Size, LocalRotation.Rotator(), true, Bone);
        }
    };

    const FName Head(TEXT("head"));
    ArmorPiece(Head, RoundShape, Iron, FVector(1., 0., 5.), FVector(25., 24., 29.));
    ArmorPiece(Head, BoxShape, Plate, FVector(1., 0., 17.5), FVector(16., 4., 8.), FRotator(16., 0., 0.));
    ArmorPiece(Head, BoxShape, Plate, FVector(11.4, 0., 7.1), FVector(5., 19., 7.), FRotator(-9., 0., 0.));
    ArmorPiece(Head, BoxShape, SwordInlay, FVector(14.1, 0., 7.6), FVector(1.2, 15.5, 1.5));

    const FName Chest(TEXT("spine_04"));
    ArmorPiece(Chest, RoundShape, Iron, FVector(10.5, 0., 1.5), FVector(13., 37., 26.));
    ArmorPiece(Chest, BoxShape, Plate, FVector(17.1, 0., 1.5), FVector(2.2, 15., 15.), FRotator(0., 0., 45.));
    for (const double Side : {-1., 1.})
    {
        const FName Shoulder(Side > 0. ? TEXT("upperarm_r") : TEXT("upperarm_l"));
        ArmorPiece(Shoulder, RoundShape, Plate, FVector(1., Side * 3., 4.5), FVector(22., 24., 15.));
        ArmorPiece(Shoulder, BoxShape, Iron, FVector(0., Side * 9.5, 1.), FVector(19., 4., 10.),
            FRotator(0., 0., Side * 20.));
    }
}

void UFFDuelPresentation::BuildEffects()
{
    auto AddLight = [this](USceneComponent& Parent, float Radius)
    {
        UPointLightComponent* Light = NewObject<UPointLightComponent>(GetOwner());
        Light->SetAttenuationRadius(Radius);
        Light->SetCastShadows(false);
        Light->SetVisibility(false);
        AddVisual(*Light, Parent);
        return Light;
    };

    USceneComponent& Root = *GetOwner()->GetRootComponent();
    SwordLight = AddLight(*Sword, 105.f);
    SwordLight->SetRelativeLocation(FVector(54., 0., 5.));
    ImpactLight = AddLight(Root, 100.f);
    ImpactLight->SetAbsolute(true, true, true);
    ImpactMaterial = MakeColor(FLinearColor(1.f, .52f, .12f));
    UMaterialInterface* TrailMaterial = MakeColor(FLinearColor::LerpUsingHSV(Accent, FLinearColor::White, .45f));
    for (int32 Index = 0; Index < 6; ++Index)
    {
        UStaticMeshComponent* Spark = AddShape(Root, BoxShape, ImpactMaterial, FVector::ZeroVector, FVector(1.),
            FRotator::ZeroRotator, false);
        Spark->SetAbsolute(true, true, true);
        Spark->SetVisibility(false);
        Sparks.Add(Spark);
        SparkVelocities.Add(FVector::ZeroVector);
    }
    for (int32 Index = 0; Index < 5; ++Index)
    {
        UStaticMeshComponent* Segment = AddShape(Root, BoxShape, TrailMaterial, FVector::ZeroVector, FVector(1.),
            FRotator::ZeroRotator, false);
        Segment->SetAbsolute(true, true, true);
        Segment->SetVisibility(false);
        Trail.Add(Segment);
        TrailAges.Add(TrailLifetime);
    }
}

void UFFDuelPresentation::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (IsValid(Combat) && IsValid(CharacterMesh))
    {
        const EFFCombatPhase Phase = Combat->GetPhase();
        const float Progress = Combat->GetPhaseProgress();
        DeathTime = Phase == EFFCombatPhase::Dead ? DeathTime + DeltaTime : 0.f;
        SetFallen(Phase == EFFCombatPhase::Dead);
        UpdateImpact(DeltaTime);
        UpdateSword(Phase, Progress);
        UpdateEffects(Phase, Progress, DeltaTime);
    }
}

// Keep the body separate from the movement capsule. The stock death clips translate
// through the other duelist, which can also push the spring arm inside the player.
void UFFDuelPresentation::SetFallen(bool bFallen)
{
    if (bSimulatingFall == bFallen || !CharacterMesh->GetPhysicsAsset())
    {
        return;
    }
    bSimulatingFall = bFallen;
    if (bFallen)
    {
        CharacterMesh->SetCollisionProfileName(TEXT("Ragdoll"));
        CharacterMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
        CharacterMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
        CharacterMesh->SetSimulatePhysics(true);
    }
    else
    {
        CharacterMesh->SetSimulatePhysics(false);
        CharacterMesh->SetCollisionProfileName(MeshProfile);
        CharacterMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
        CharacterMesh->AttachToComponent(GetOwner()->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
        CharacterMesh->SetRelativeTransform(MeshRest, false, nullptr, ETeleportType::TeleportPhysics);
    }
}

void UFFDuelPresentation::UpdateMontage(EFFCombatPhase Phase, float Progress, float DeltaTime)
{
    UAnimInstance* Animation = CharacterMesh->GetAnimInstance();
    if (!Animation)
    {
        return;
    }

    UAnimSequenceBase* Pose = nullptr;
    float Sample = 0.f;
    const bool bBuckler = HasPlayerBuckler();
    if (!bBuckler || (Phase != EFFCombatPhase::Guard && Phase != EFFCombatPhase::Idle))
    {
        // Never replay an interrupted defense after an attack, roll or stagger.
        BucklerReactionAge = 1.f;
    }
    else if (!bFreshImpact)
    {
        // A visual reaction must remain readable even after a long frame.
        // This clock does not govern combat, and attacks still take priority.
        BucklerReactionAge = FMath::Min(1.f, BucklerReactionAge + FMath::Min(DeltaTime, .045f));
    }
    const EFFBucklerReaction Reaction = bBuckler && BucklerReactionAge < ImpactDuration
        ? ImpactResult == EFFCombatResult::Parried ? EFFBucklerReaction::Parry
        : ImpactResult == EFFCombatResult::Blocked ? EFFBucklerReaction::Block : EFFBucklerReaction::None
        : EFFBucklerReaction::None;
    const auto* Fighter = Cast<ACharacter>(GetOwner());
    const bool bGrounded = Fighter && Fighter->GetCharacterMovement()->IsMovingOnGround();
    const FVector Velocity = GetOwner()->GetActorQuat().UnrotateVector(GetOwner()->GetVelocity());
    if (!bBuckler || (Phase != EFFCombatPhase::Guard && Phase != EFFCombatPhase::Idle))
    {
        BucklerRaise = 0.f;
    }
    auto SelectBuckler = [&](bool bRaised)
    {
        if (!BucklerGuardPose) { BucklerGuardPose = UFFGuardSequence::Create(this, OpeningStrike, true); }
        if (BucklerGuardPose)
        {
            // Use one continuous off-hand pose source for carry, lift and
            // release, so the arm travels rather than snapping between wrists.
            BucklerRaise = FMath::FInterpConstantTo(BucklerRaise, bRaised ? 1.f : 0.f, DeltaTime,
                bRaised ? 8.5f : 6.f);
            BucklerGuardPose->Advance(Velocity, DeltaTime, CurrentPose != BucklerGuardPose, Reaction,
                BucklerReactionAge, BucklerRaise, bGrounded, AttackPose);
        }
        Pose = BucklerGuardPose;
        Sample = 0.f;
    };
    if (Combat->IsAttacking())
    {
        if (Combat->IsHeavyAttack())
        {
            Pose = Combat->IsOverheadAttack() ? OverheadStrike : HeavyStrike;
        }
        else
        {
            const bool bStepping = Combat->GetLightLinkFraction() >= .5f;
            switch (Combat->GetLightCut())
            {
            case EFFLightCut::Reverse: Pose = bStepping ? LinkedReturnStrike : ReturnStrike; break;
            case EFFLightCut::Descending: Pose = bStepping ? LinkedDiagonalStrike : DiagonalStrike; break;
            default: Pose = OpeningStrike; break;
            }
        }
        // A late press picks up the wrist where it settled. Ease out the offset
        // before contact so the active arc and its timing are always identical.
        if (Phase != EFFCombatPhase::Windup || Pose != CurrentPose || SettleTime < 0.f)
        {
            // Track signed time from the end of recovery. Only the idle part
            // of a frame that crosses the seam counts toward settling.
            SettleTime = -Combat->GetRecoveryRemaining();
        }
        switch (Phase)
        {
        case EFFCombatPhase::Windup:
            Sample = (Progress + SettledDraw(SettleTime) * FMath::Square(1.f - Progress)) / 3.f;
            break;
        case EFFCombatPhase::Active: Sample = (1.f + Progress) / 3.f; break;
        default: Sample = (2.f + Progress) / 3.f; break;
        }
    }
    else if (bBuckler && (Phase == EFFCombatPhase::Guard
        || (Phase == EFFCombatPhase::Idle && bGrounded
            && (Reaction != EFFBucklerReaction::None || (BucklerGuardPose && CurrentPose == BucklerGuardPose)))))
    {
        // Use the approved ready-to-strike carry as the underlying pose.
        // The off-hand reacts only to resolved contacts. A release can finish
        // its brief visual recovery, but attacks and dodges take precedence.
        SelectBuckler(Phase == EFFCombatPhase::Guard || Reaction != EFFBucklerReaction::None);
    }
    else if (Phase == EFFCombatPhase::Idle && CurrentPose && GetOwner()->GetVelocity().SizeSquared2D() <= 1.)
    {
        const EFFLightCut Previous = Combat->GetContinuableLightCut();
        // The end and start keys share a trajectory. Continue through the seam
        // even if no second click arrives, then let the idle blend take over.
        if (!CarryPose && Previous == EFFLightCut::Opening && (CurrentPose == OpeningStrike || CurrentPose == ReturnStrike))
        {
            Pose = ReturnStrike;
        }
        else if (Previous == EFFLightCut::Reverse &&
            (CurrentPose == ReturnStrike || CurrentPose == LinkedReturnStrike || CurrentPose == DiagonalStrike))
        {
            Pose = DiagonalStrike;
        }
        if (Pose)
        {
            SettleTime = FMath::Max(0.f, SettleTime + DeltaTime);
            Sample = SettledDraw(SettleTime) / 3.f;
        }
    }
    else if (Phase == EFFCombatPhase::Guard)
    {
        if (!GuardPose) { GuardPose = UFFGuardSequence::Create(this); }
        if (GuardPose)
        {
            GuardPose->Advance(Velocity, DeltaTime, CurrentPose != GuardPose);
        }
        Pose = GuardPose;
        Sample = .23f + .10f * FMath::Sin(GetWorld()->GetTimeSeconds() * 2.7f);
    }
    else if (Phase == EFFCombatPhase::Stagger)
    {
        Pose = StaggerPose;
        Sample = FMath::Lerp(.04f, .96f, Progress);
    }

    // The first cut settles into its neutral carry rather than pre-drawing a
    // second attack. Hold the same grip while the natural locomotion drives travel.
    if (!Pose && Phase == EFFCombatPhase::Idle && CarryPose)
    {
        if (bGrounded)
        {
            if (bBuckler)
            {
                SelectBuckler(false);
            }
            else
            {
                CarryPose->Advance(Velocity, DeltaTime, CurrentPose != CarryPose,
                    EFFBucklerReaction::None, 0.f, 0.f, true, AttackPose);
                Pose = CarryPose;
            }
            Sample = 0.f;
            SettleTime = 0.f;
        }
    }

    if (!Combat->IsAttacking() && (Phase != EFFCombatPhase::Idle || !Pose)) { SettleTime = 0.f; }
    // Keep the clip identity for authored link timing. Each montage gets its
    // own immutable source clip so the outgoing one can still blend out.
    const UFFGuardSequence* PreviousStride = nullptr;
    if (Pose != CurrentPose)
    {
        PreviousStride = AttackPose ? AttackPose.Get() : Cast<UFFGuardSequence>(CurrentPose.Get());
        // An idle follow-up can continue straight into windup on the same clip.
        auto* Strike = !bEnemy && (Combat->IsAttacking() || Phase == EFFCombatPhase::Idle)
            ? Cast<UAnimSequence>(Pose) : nullptr;
        AttackPose = Strike ? UFFGuardSequence::Create(this, Strike) : nullptr;
    }
    if (AttackPose) { AttackPose->AdvanceAttack(bGrounded ? Velocity : FVector::ZeroVector, DeltaTime, PreviousStride); }
    if (Pose != CurrentPose || (Pose && !Animation->GetActiveInstanceForMontage(CurrentMontage)))
    {
        const bool bLinked = CurrentPose && Pose &&
            ((CurrentPose == OpeningStrike && (Pose == ReturnStrike || Pose == LinkedReturnStrike))
            || ((CurrentPose == ReturnStrike || CurrentPose == LinkedReturnStrike)
                && (Pose == DiagonalStrike || Pose == LinkedDiagonalStrike)));
        // The clips match at both the early and fully recovered seams. For
        // presses between them, blend from the nearer pose before contact.
        const float Link = Phase == EFFCombatPhase::Windup ? Combat->GetLightLinkFraction() : 0.f;
        const float LinkBlend = .14f * FMath::Min(Link, 1.f - Link);
        if (CurrentMontage)
        {
            Animation->Montage_Stop(bLinked ? LinkBlend : .11f, CurrentMontage);
        }
        CurrentPose = Pose;
        CurrentMontage = nullptr;
        if (Pose)
        {
            UAnimSequenceBase* Source = AttackPose ? AttackPose.Get() : Pose;
            CurrentMontage = Animation->PlaySlotAnimationAsDynamicMontage(Source, DefaultSlot, bLinked ? LinkBlend : .09f, .11f);
            if (CurrentMontage)
            {
                if (FAnimMontageInstance* Instance = Animation->GetActiveInstanceForMontage(CurrentMontage))
                {
                    Instance->PushDisableRootMotion();
                }
                // Sampling a paused montage keeps time and notifies out of combat authority.
                Animation->Montage_Pause(CurrentMontage);
            }
        }
    }
    if (CurrentMontage)
    {
        if (FAnimMontageInstance* Instance = Animation->GetActiveInstanceForMontage(CurrentMontage))
        {
            Instance->SetPosition(CurrentMontage->GetPlayLength() * Sample);
        }
    }
}

void UFFDuelPresentation::UpdateSword(EFFCombatPhase Phase, float Progress)
{
    const FVector Wrist = CharacterMesh->GetSocketLocation(RightHand);
    const FVector Palm = CharacterMesh->DoesSocketExist(MiddleFinger)
        ? FMath::Lerp(Wrist, CharacterMesh->GetSocketLocation(MiddleFinger), .57) : Wrist;
    const FQuat Facing = GetOwner()->GetActorQuat();
    const double Sway = FMath::Sin(GetWorld()->GetTimeSeconds() * 3.4) * .035;
    FVector Direction = Facing.RotateVector(FVector(.65, CarryPose ? -.61 : .41, .41 + Sway)).GetSafeNormal();
    double Length = GuardOffset + BladeLength;
    const bool bBucklerGuard = HasPlayerBuckler() && BucklerGuardPose && CurrentPose == BucklerGuardPose
        && (Phase == EFFCombatPhase::Guard || Phase == EFFCombatPhase::Idle);
    const bool bUseGrip = Combat->IsAttacking() || bBucklerGuard || (Phase == EFFCombatPhase::Idle && CurrentPose
        && (CurrentPose == ReturnStrike || CurrentPose == DiagonalStrike || CurrentPose == CarryPose));
    const FQuat Hand = CharacterMesh->GetSocketQuaternion(RightHand);
    const FVector Grip = Hand.RotateVector(FVector(-.8, 0., .6));
    if (bUseGrip)
    {
        // All sword clips share a grip axis in hand_r space. Follow the wrist through
        // the draw, follow-through and handoff, even if the fighter has turned.
        GripWeight = FMath::Min(1.f, GripWeight + GetWorld()->GetDeltaSeconds() / .09f);
        Direction = FMath::Lerp(Direction, Grip, GripWeight);
    }
    if (Combat->IsAttacking())
    {
        // Ease onto the authoritative tip and stay exactly on it throughout contact.
        FVector Base, Tip;
        Combat->GetBladeEndpoints(Base, Tip);
        const FVector ToTip = Tip - Palm;
        float Weight = 1.f;
        const bool bThrust = Combat->IsThrustAttack();
        // The fixed review sword extends past the existing reach cap at full
        // extension. Ease the display shaft to the exposed combat length on
        // the draw, and restore its carry length during the retreat, instead
        // of snapping lengths between phases.
        constexpr double ThrustDisplayLength = 80.;
        if (Phase == EFFCombatPhase::Windup)
        {
            Weight = FMath::SmoothStep(bThrust ? .66f : .86f, 1.f, Progress);
            if (bThrust) { Length = FMath::Lerp(Length, ThrustDisplayLength, FMath::SmoothStep(.12f, .8f, Progress)); }
        }
        else if (Phase == EFFCombatPhase::Recovery)
        {
            Weight = 1.f - FMath::SmoothStep(0.f, .12f, Progress);
            if (bThrust) { Length = FMath::Lerp(ThrustDisplayLength, Length, FMath::SmoothStep(.12f, .90f, Progress)); }
        }
        Direction = FMath::Lerp(Direction, ToTip.GetSafeNormal(), Weight);
        Length = FMath::Lerp(Length, ToTip.Size(), Weight);
    }
    else if (Phase == EFFCombatPhase::Guard && !HasPlayerBuckler())
    {
        FVector Guard(.35, -.64, Combat->IsParrying() ? .93 : .76);
        if (ImpactAge < ImpactDuration)
        {
            const double Recoil = FMath::Sin(UE_PI * ImpactAge / ImpactDuration);
            if (ImpactResult == EFFCombatResult::Blocked) { Guard.X -= .58 * Recoil; }
            if (ImpactResult == EFFCombatResult::Parried) { Guard.Y += 1.32 * Recoil; }
        }
        Direction = FMath::Lerp(Direction, Facing.RotateVector(Guard), FMath::SmoothStep(0.f, .45f, Progress));
    }
    else if (Phase == EFFCombatPhase::Dodge || Phase == EFFCombatPhase::Stagger)
    {
        const FVector Brace = Facing.RotateVector(FVector(-.38, .66, .37));
        Direction = FMath::Lerp(Direction, Brace, FMath::Sin(Progress * UE_PI));
        if (Phase == EFFCombatPhase::Stagger && ImpactResult == EFFCombatResult::GuardBroken
            && ImpactAge < ImpactDuration)
        {
            const float Drop = FMath::SmoothStep(0.f, .12f, Progress)
                * (1.f - FMath::SmoothStep(.64f, 1.f, ImpactAge / ImpactDuration));
            Direction = FMath::Lerp(Direction, Facing.RotateVector(FVector(-.2, .87, -.86)), Drop);
        }
    }
    else if (Phase == EFFCombatPhase::Dead)
    {
        Direction = FMath::Lerp(Direction, Facing.RotateVector(FVector(.65, .60, .05)),
            FMath::SmoothStep(0.f, .65f, DeathTime));
    }

    if (bUseGrip)
    {
        // An interruption (for example, a parry) blends from the last visible direction.
        GripDirection = Facing.UnrotateVector(Direction.GetSafeNormal());
    }
    else if (GripWeight > 0.f)
    {
        GripWeight = FMath::Max(0.f, GripWeight - GetWorld()->GetDeltaSeconds() / .11f);
        Direction = FMath::Lerp(Direction, Facing.RotateVector(GripDirection), GripWeight);
    }
    Direction.Normalize();
    const float OverheadWeight = Combat->IsOverheadAttack() ? 1.f
        : (!bUseGrip && GripDirection.Z > .88 ? GripWeight : 0.f);
    const FVector Crossguard = FMath::Lerp(FVector::CrossProduct(FVector::UpVector, Direction),
        Facing.GetRightVector(), OverheadWeight);
    FQuat Aim = FQuat(Direction, .68) * FRotationMatrix::MakeFromXY(Direction, Crossguard).ToQuat();
    if (bUseGrip && (!Combat->IsHeavyAttack() || Combat->IsThrustAttack()))
    {
        // The thumb side of the grip sets the edge, even as the blade passes
        // vertical. Carry that roll through the correction to the combat tip.
        const FVector Edge = Hand.RotateVector(FVector(.6, 0., .8));
        const FVector AlignedEdge = FQuat::FindBetweenNormals(Grip, Direction).RotateVector(Edge);
        const FQuat Cut = FRotationMatrix::MakeFromXY(Direction, AlignedEdge).ToQuat();
        Aim = FQuat::Slerp(Aim, Cut, GripWeight);
        GripEdge = Facing.UnrotateVector(Aim.GetRightVector());
    }
    else if (bUseGrip)
    {
        GripEdge = FVector::ZeroVector;
    }
    else if (GripWeight > 0.f && !GripEdge.IsZero())
    {
        // Blend from a fixed local edge so wrist motion during release cannot
        // accumulate extra roll from frame to frame.
        const FQuat Align = FQuat::FindBetweenNormals(Facing.RotateVector(GripDirection), Direction);
        const FVector Edge = Align.RotateVector(Facing.RotateVector(GripEdge));
        Aim = FQuat::Slerp(Aim, FRotationMatrix::MakeFromXY(Direction, Edge).ToQuat(), GripWeight);
    }
    Sword->SetWorldLocationAndRotation(Palm, Aim);
    const double Shaft = Length - GuardOffset - PointLength;
    Steel->SetRelativeScale3D(FVector(Shaft / (BladeLength - PointLength), 1., 1.));
    SwordPoint->SetRelativeLocation(PointRest + FVector(Length - GuardOffset - BladeLength, 0., 0.));
}

void UFFDuelPresentation::OnSwordContact(EFFCombatResult Result, const FFFSwordContact& Contact)
{
    ImpactOrigin = Contact.ImpactPoint;
    BucklerReactionAge = HasPlayerBuckler()
        && (Result == EFFCombatResult::Blocked || Result == EFFCombatResult::Parried) ? 0.f : 1.f;
    if (HasPlayerBuckler() && (Result == EFFCombatResult::Blocked || Result == EFFCombatResult::Parried
        || Result == EFFCombatResult::GuardBroken))
    {
        // The contact rules remain unchanged; display the resolved defense on
        // the visible shield rather than on the old sword/chest contact point.
        const FTransform Shield = Buckler->GetComponentTransform();
        FVector Local = Shield.InverseTransformPosition(Contact.ImpactPoint);
        Local.Z = 0.;
        Local = Local.GetClampedToMaxSize(13.);
        Local.Z = 10.5;
        ImpactOrigin = Shield.TransformPosition(Local);
    }
    ImpactResult = Result;
    ImpactAge = 0.f;
    bFreshImpact = true;

    const FVector Incoming = (Contact.Tip - Contact.Base).GetSafeNormal();
    const FVector Across = FVector::CrossProduct(FVector::UpVector, Incoming).GetSafeNormal();
    const FVector Up = FVector::UpVector;
    FLinearColor Color;
    switch (Result)
    {
    case EFFCombatResult::Blocked:
        Color = FLinearColor(.69f, .78f, 1.f);
        ImpactDuration = HasPlayerBuckler() ? .25f : .19f;
        break;
    case EFFCombatResult::Parried:
        Color = FLinearColor(.06f, .94f, 1.f);
        ImpactDuration = HasPlayerBuckler() ? .40f : .32f;
        break;
    case EFFCombatResult::GuardBroken:
        Color = FLinearColor(1.f, .085f, .018f);
        ImpactDuration = .43f;
        break;
    default:
        Color = FLinearColor(1.f, .46f, .08f);
        ImpactDuration = .24f;
        break;
    }
    ImpactLight->SetLightColor(Color);
    if (ImpactMaterial) { ImpactMaterial->SetVectorParameterValue(ColorParameter, Color); }

    for (int32 Index = 0; Index < Sparks.Num(); ++Index)
    {
        const double Side = Index % 2 == 0 ? -1. : 1.;
        const int32 Pair = Index / 2;
        // A short horizontal deflection, radial parry, falling shards or rising hit spray.
        if (Result == EFFCombatResult::Blocked)
        {
            SparkVelocities[Index] = Across * Side * (310. + Pair * 70.) + Up * (Pair * 52.) - Incoming * 95.;
        }
        else if (Result == EFFCombatResult::Parried)
        {
            const double Angle = 2. * UE_PI * Index / Sparks.Num();
            SparkVelocities[Index] = (Across * FMath::Cos(Angle) + Up * FMath::Sin(Angle)) * 390. + Up * 70.;
        }
        else if (Result == EFFCombatResult::GuardBroken)
        {
            SparkVelocities[Index] = Across * Side * (100. + Pair * 94.) - Up * (180. - Pair * 74.);
        }
        else
        {
            SparkVelocities[Index] = Across * ((Index - 2.5) * 125.) + Up * (165. + Pair * 112.) - Incoming * 80.;
        }
    }
}

void UFFDuelPresentation::UpdateImpact(float DeltaTime)
{
    if (ImpactAge >= ImpactDuration) { return; }
    // Never age a brand-new contact by a hitch which occurred before it was displayed.
    ImpactAge += bFreshImpact ? 0.f : DeltaTime;
    bFreshImpact = false;
    const float Strength = FMath::Max(1.f - ImpactAge / ImpactDuration, 0.f);
    ImpactLight->SetWorldLocation(ImpactOrigin);
    ImpactLight->SetIntensity(1250.f * Strength * Strength);
    ImpactLight->SetVisibility(Strength > 0.f);
    const FVector Gravity(0., 0., -590.);
    const bool bBreak = ImpactResult == EFFCombatResult::GuardBroken;
    for (int32 Index = 0; Index < Sparks.Num(); ++Index)
    {
        const FVector Velocity = SparkVelocities[Index] + Gravity * ImpactAge;
        const FVector Location = ImpactOrigin + SparkVelocities[Index] * ImpactAge
            + Gravity * (.5 * FMath::Square(ImpactAge));
        UStaticMeshComponent* Spark = Sparks[Index];
        Spark->SetWorldLocationAndRotation(Location, Velocity.Rotation());
        Spark->SetWorldScale3D((bBreak ? FVector(.21, .061, .045) : FVector(.18, .029, .029)) * Strength);
        Spark->SetVisibility(Strength > 0.f);
    }
}

void UFFDuelPresentation::UpdateEffects(EFFCombatPhase Phase, float Progress, float DeltaTime)
{
    float Glow = 0.f;
    FLinearColor GlowColor = Accent;
    if (Phase == EFFCombatPhase::Windup)
    {
        Glow = FMath::Lerp(90.f, Combat->IsHeavyAttack() ? 1550.f : 840.f, Progress * Progress);
    }
    else if (Phase == EFFCombatPhase::Active)
    {
        Glow = 660.f * (1.f - Progress);
    }
    else if (Combat->IsParrying() && !HasPlayerBuckler())
    {
        Glow = 1450.f * (1.f - Progress);
        GlowColor = FLinearColor(.40f, .82f, 1.f);
    }
    SwordLight->SetLightColor(GlowColor);
    SwordLight->SetIntensity(Glow);
    SwordLight->SetVisibility(Glow > 1.f);
    if (SwordInlay)
    {
        SwordInlay->SetVectorParameterValue(ColorParameter, FMath::Lerp(Accent, GlowColor * 1.5f, Glow / 1550.f));
    }

    for (int32 Index = 0; Index < Trail.Num(); ++Index)
    {
        if (TrailAges[Index] < TrailLifetime)
        {
            TrailAges[Index] += DeltaTime;
            Trail[Index]->SetVisibility(TrailAges[Index] < TrailLifetime);
        }
    }
    const FVector Tip = Steel->GetComponentTransform().TransformPosition(FVector(BladeLength - PointLength, 0., 0.))
        + Sword->GetForwardVector() * PointLength;
    const FVector Sweep = Tip - PreviousTip;
    if (Phase == EFFCombatPhase::Active && bTrackingTip && Sweep.SizeSquared() > FMath::Square(3.))
    {
        UStaticMeshComponent* Segment = Trail[NextTrail];
        Segment->SetWorldLocationAndRotation((Tip + PreviousTip) * .5, Sweep.Rotation());
        Segment->SetWorldScale3D(FVector(Sweep.Size() * .01, .013, .013));
        Segment->SetVisibility(true);
        TrailAges[NextTrail] = 0.f;
        NextTrail = (NextTrail + 1) % Trail.Num();
    }
    bTrackingTip = Phase == EFFCombatPhase::Active || Phase == EFFCombatPhase::Windup;
    PreviousTip = Tip;
}

void UFFDuelPresentation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (IsValid(Combat))
    {
        Combat->OnSwordContact.RemoveAll(this);
    }
    if (IsValid(CharacterMesh))
    {
        if (IsValid(PoseTick))
        {
            CharacterMesh->RemoveTickPrerequisiteComponent(PoseTick);
        }
        UAnimInstance* Animation = CharacterMesh->GetAnimInstance();
        if (Animation && CurrentMontage)
        {
            Animation->Montage_Stop(.11f, CurrentMontage);
        }
        for (int32 Slot = 0; Slot < OriginalEnemyMaterials.Num(); ++Slot)
        {
            CharacterMesh->SetMaterial(Slot, OriginalEnemyMaterials[Slot]);
        }
    }
    if (IsValid(PoseTick))
    {
        PoseTick->DestroyComponent();
    }
    PoseTick = nullptr;
    for (int32 Index = Visuals.Num() - 1; Index >= 0; --Index)
    {
        if (IsValid(Visuals[Index]))
        {
            Visuals[Index]->DestroyComponent();
        }
    }
    Visuals.Reset();
    Super::EndPlay(EndPlayReason);
}
