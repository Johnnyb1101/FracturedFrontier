#include "Combat/FFDuelPresentation.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/FFCombatComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    const FName RightHand(TEXT("hand_r"));
    const FName MiddleFinger(TEXT("middle_01_r"));
    const FName DefaultSlot(TEXT("DefaultSlot"));
    const FName ColorParameter(TEXT("Color"));
    constexpr float TrailLifetime = .095f;
    constexpr float ImpactLifetime = .26f;
    constexpr float BladeTip = 125.f;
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
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Light(TEXT(
        "/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01.MM_Attack_01"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Heavy(TEXT(
        "/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_ChargedAttack.MM_ChargedAttack"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Guard(TEXT(
        "/Game/Characters/Mannequins/Anims/Pistol/MF_Pistol_Idle_ADS.MF_Pistol_Idle_ADS"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Dodge(TEXT(
        "/Game/Characters/Mannequins/Anims/Unarmed/Jump/MM_Dash.MM_Dash"));
    static const ConstructorHelpers::FObjectFinder<UAnimSequence> Stagger(TEXT(
        "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Med_01.MM_HitReact_Front_Med_01"));

    BoxShape = Box.Object;
    RoundShape = Round.Object;
    ConeShape = Cone.Object;
    CylinderShape = Cylinder.Object;
    ShapeMaterial = Material.Object;
    LightStrike = Light.Object;
    HeavyStrike = Heavy.Object;
    GuardPose = Guard.Object;
    DodgePose = Dodge.Object;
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
    Accent = bEnemy ? FLinearColor(.95f, .09f, .025f) : FLinearColor(1.f, .59f, .17f);
    BuildSword();
    if (bEnemy)
    {
        BuildEnemyArmor();
    }
    BuildEffects();

    Combat->OnCombatResult.AddUObject(this, &UFFDuelPresentation::OnCombatResult);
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
    AddShape(*Sword, BoxShape, Edge, FVector(58., 0., 0.), FVector(96., 7.1, .85));
    AddShape(*Sword, BoxShape, Blade, FVector(56., 0., 0.), FVector(94., 4.6, 1.8));
    AddShape(*Sword, ConeShape, Edge, FVector(115., 0., 0.), FVector(1.7, 7.1, 20.), PointAlongX);
    AddShape(*Sword, BoxShape, Hilt, FVector(10., 0., 0.), FVector(8., 8.7, 3.8));
    AddShape(*Sword, BoxShape, SwordInlay, FVector(39., 0., 0.), FVector(49., 1.3, 2.05));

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
    SwordLight = AddLight(*Sword, 140.f);
    SwordLight->SetRelativeLocation(FVector(54., 0., 5.));
    ImpactLight = AddLight(Root, 135.f);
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
        UpdateMontage(Phase, Progress, DeltaTime);
        SetFallen(Phase == EFFCombatPhase::Dead);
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

    DeathTime = Phase == EFFCombatPhase::Dead ? DeathTime + DeltaTime : 0.f;
    UAnimSequence* Pose = nullptr;
    float Sample = 0.f;
    if (Combat->IsAttacking())
    {
        Pose = Combat->IsHeavyAttack() ? HeavyStrike : LightStrike;
        // The early frames chamber the swing. Read each section against the combat clock.
        switch (Phase)
        {
        case EFFCombatPhase::Windup: Sample = FMath::Lerp(.06f, .34f, Progress); break;
        case EFFCombatPhase::Active: Sample = FMath::Lerp(.34f, .68f, Progress); break;
        default: Sample = FMath::Lerp(.68f, .96f, Progress); break;
        }
    }
    else if (Phase == EFFCombatPhase::Guard)
    {
        Pose = GuardPose;
        Sample = .23f + .10f * FMath::Sin(GetWorld()->GetTimeSeconds() * 2.7f);
    }
    else if (Phase == EFFCombatPhase::Dodge)
    {
        Pose = DodgePose;
        Sample = FMath::Lerp(.06f, .90f, Progress);
    }
    else if (Phase == EFFCombatPhase::Stagger)
    {
        Pose = StaggerPose;
        Sample = FMath::Lerp(.04f, .96f, Progress);
    }

    if (Pose != CurrentPose)
    {
        if (CurrentMontage)
        {
            Animation->Montage_Stop(.11f, CurrentMontage);
        }
        CurrentPose = Pose;
        CurrentMontage = nullptr;
        if (Pose)
        {
            CurrentMontage = Animation->PlaySlotAnimationAsDynamicMontage(Pose, DefaultSlot, .09f, .11f);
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
    if (CurrentMontage && Pose)
    {
        Animation->Montage_SetPosition(CurrentMontage, Pose->GetPlayLength() * Sample);
    }
}

void UFFDuelPresentation::UpdateSword(EFFCombatPhase Phase, float Progress)
{
    const FQuat Facing = GetOwner()->GetActorQuat();
    const double Sway = FMath::Sin(GetWorld()->GetTimeSeconds() * 3.4) * .035;
    FVector Direction = Facing.RotateVector(FVector(.65, .41, .41 + Sway));
    if (Combat->IsAttacking())
    {
        FVector Base;
        FVector Tip;
        Combat->GetBladeEndpoints(Base, Tip);
        const FVector Swing = (Tip - Base).GetSafeNormal();
        if (Phase == EFFCombatPhase::Windup)
        {
            const double Lift = (Combat->IsHeavyAttack() ? .84 : .43) * FMath::Sin(Progress * UE_PI);
            Direction = FMath::Lerp(Direction.GetSafeNormal(), Swing, Progress) + FVector::UpVector * Lift;
        }
        else if (Phase == EFFCombatPhase::Recovery)
        {
            Direction = FMath::Lerp(Swing, Direction.GetSafeNormal(), Progress);
        }
        else
        {
            Direction = Swing;
        }
    }
    else if (Phase == EFFCombatPhase::Guard)
    {
        const FVector Guard = Facing.RotateVector(FVector(.35, -.64, Combat->IsParrying() ? .93 : .76));
        Direction = FMath::Lerp(Direction, Guard, FMath::SmoothStep(0.f, .55f, Progress));
    }
    else if (Phase == EFFCombatPhase::Dodge || Phase == EFFCombatPhase::Stagger)
    {
        const FVector Brace = Facing.RotateVector(FVector(-.38, .66, .37));
        Direction = FMath::Lerp(Direction, Brace, FMath::Sin(Progress * UE_PI));
    }
    else if (Phase == EFFCombatPhase::Dead)
    {
        Direction = FMath::Lerp(Direction, Facing.RotateVector(FVector(.65, .60, .05)),
            FMath::SmoothStep(0.f, .65f, DeathTime));
    }

    const FVector Wrist = CharacterMesh->GetSocketLocation(RightHand);
    FVector Palm = Wrist;
    if (CharacterMesh->DoesSocketExist(MiddleFinger))
    {
        Palm = FMath::Lerp(Wrist, CharacterMesh->GetSocketLocation(MiddleFinger), .57);
    }
    Direction.Normalize();
    const FQuat Aim = FRotationMatrix::MakeFromXZ(Direction, FVector::UpVector).ToQuat();
    Sword->SetWorldLocationAndRotation(Palm, FQuat(Direction, .68) * Aim);
}

void UFFDuelPresentation::OnCombatResult(UFFCombatComponent* Attacker, UFFCombatComponent* Defender,
    EFFCombatResult Result)
{
    if (Defender != Combat || Result == EFFCombatResult::Dodged || !Attacker || !Attacker->GetOwner())
    {
        return;
    }

    const FVector From = (Attacker->GetOwner()->GetActorLocation() - GetOwner()->GetActorLocation()).GetSafeNormal2D();
    const FVector Across = FVector::CrossProduct(FVector::UpVector, From);
    const bool bWeaponClash = Result == EFFCombatResult::Blocked || Result == EFFCombatResult::Parried
        || Result == EFFCombatResult::GuardBroken;
    const FLinearColor Color = Result == EFFCombatResult::Parried ? FLinearColor(.42f, .94f, 1.f)
        : FLinearColor(1.f, .57f, .15f);
    if (ImpactMaterial)
    {
        ImpactMaterial->SetVectorParameterValue(ColorParameter, Color);
    }
    ImpactLight->SetLightColor(Color);

    ImpactOrigin = GetOwner()->GetActorLocation() + From * (bWeaponClash ? 51. : 33.) + FVector(0., 0., 24.);
    for (int32 Index = 0; Index < Sparks.Num(); ++Index)
    {
        const double Spread = Index - 2.5;
        SparkVelocities[Index] = Across * (Spread * 78.) + From * (70. + 18. * Index)
            + FVector(0., 0., 115. + (Index % 3) * 58.);
    }
    ImpactAge = 0.f;
}

void UFFDuelPresentation::UpdateEffects(EFFCombatPhase Phase, float Progress, float DeltaTime)
{
    float Glow = 0.f;
    FLinearColor GlowColor = Accent;
    if (Phase == EFFCombatPhase::Windup)
    {
        Glow = FMath::Lerp(180.f, Combat->IsHeavyAttack() ? 2800.f : 1450.f, Progress * Progress);
    }
    else if (Phase == EFFCombatPhase::Active)
    {
        Glow = 950.f * (1.f - Progress);
    }
    else if (Combat->IsParrying())
    {
        Glow = 1450.f * (1.f - Progress);
        GlowColor = FLinearColor(.40f, .82f, 1.f);
    }
    SwordLight->SetLightColor(GlowColor);
    SwordLight->SetIntensity(Glow);
    SwordLight->SetVisibility(Glow > 1.f);
    if (SwordInlay)
    {
        SwordInlay->SetVectorParameterValue(ColorParameter, FMath::Lerp(Accent, GlowColor * 1.5f, Glow / 2800.f));
    }

    for (int32 Index = 0; Index < Trail.Num(); ++Index)
    {
        if (TrailAges[Index] < TrailLifetime)
        {
            TrailAges[Index] += DeltaTime;
            Trail[Index]->SetVisibility(TrailAges[Index] < TrailLifetime);
        }
    }
    const FVector Tip = Sword->GetComponentTransform().TransformPosition(FVector(BladeTip, 0., 0.));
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
    bTrackingTip = Phase == EFFCombatPhase::Active;
    PreviousTip = Tip;

    if (ImpactAge < ImpactLifetime)
    {
        ImpactAge += DeltaTime;
        const float Strength = FMath::Max(1.f - ImpactAge / ImpactLifetime, 0.f);
        ImpactLight->SetWorldLocation(ImpactOrigin);
        ImpactLight->SetIntensity(2100.f * Strength * Strength);
        ImpactLight->SetVisibility(Strength > 0.f);
        for (int32 Index = 0; Index < Sparks.Num(); ++Index)
        {
            const FVector Gravity(0., 0., -590.);
            const FVector Velocity = SparkVelocities[Index] + Gravity * ImpactAge;
            const FVector Location = ImpactOrigin + SparkVelocities[Index] * ImpactAge
                + Gravity * (.5 * FMath::Square(ImpactAge));
            UStaticMeshComponent* Spark = Sparks[Index];
            Spark->SetWorldLocationAndRotation(Location, Velocity.Rotation());
            Spark->SetWorldScale3D(FVector(.075, .015, .015) * Strength);
            Spark->SetVisibility(Strength > 0.f);
        }
    }
}

void UFFDuelPresentation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (IsValid(Combat))
    {
        Combat->OnCombatResult.RemoveAll(this);
    }
    if (IsValid(CharacterMesh))
    {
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
