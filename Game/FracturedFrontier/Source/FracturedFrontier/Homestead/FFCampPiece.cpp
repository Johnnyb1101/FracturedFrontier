#include "Homestead/FFCampPiece.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	enum class EShape : uint8 { Block, Round, Cylinder, Cone };

	const FName ColorParameter(TEXT("Color"));
	const FName EmissiveParameter(TEXT("Emissive"));
	constexpr uint32 GlowFlag = 0x01000000u;
	constexpr uint32 Timber = 0x81604A;
	constexpr uint32 DarkTimber = 0x4C362E;
	constexpr uint32 EndGrain = 0xB78B62;
	constexpr uint32 Stone = 0x646C63;
	constexpr uint32 DarkStone = 0x383F42;
	constexpr uint32 Iron = 0x353D42;
	constexpr uint32 Brass = 0xD4A45F;
	constexpr uint32 Canvas = 0xC6AE7D;
	constexpr uint32 ClothTeal = 0x3E7773;
	constexpr uint32 Flame = 0xFF6E27;
	constexpr uint32 Crystal = 0x56E7D4;

	struct FCampBatch
	{
		EShape Shape;
		uint32 Color;
		bool bGlow;
		TArray<FTransform> Instances;
	};

	struct FCampBounds
	{
		FVector Center;
		FVector HalfExtent;
		bool bBlocksPawn;
	};

	struct FCampGeometry
	{
		TArray<FCampBatch> Batches;
		TArray<FCampBounds> Bounds;

		void Add(EShape Shape, uint32 Color, const FVector& Center, const FVector& Size,
			const FRotator& Rotation = FRotator::ZeroRotator, bool bGlow = false)
		{
			FCampBatch* Batch = Batches.FindByPredicate([=](const FCampBatch& Candidate)
			{
				return Candidate.Shape == Shape && Candidate.Color == Color && Candidate.bGlow == bGlow;
			});
			if (!Batch)
			{
				Batch = &Batches.Add_GetRef({Shape, Color, bGlow, {}});
			}
			Batch->Instances.Emplace(Rotation, Center, Size);
		}

		void Along(EShape Shape, uint32 Color, const FVector& Start, const FVector& End,
			double Width, double Depth, bool bGlow = false)
		{
			const FVector Axis = End - Start;
			const FRotator Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Axis.GetSafeNormal()).Rotator();
			Add(Shape, Color, (Start + End) / 2., FVector(Width, Depth, Axis.Length()), Rotation, bGlow);
		}
	};

	void MakeFoundation(FCampGeometry& Camp)
	{
		constexpr uint32 Boards[] = {0x9B7456, Timber, 0xA78060, 0x89674F};
		for (double X : {-123., 123.})
		{
			for (double Y : {-121., 0., 121.})
			{
				Camp.Add(EShape::Block, Stone, {X, Y, -3}, {32, 39, 13}, {0, Y * .1, 0});
			}
			Camp.Add(EShape::Block, DarkTimber, {X, 0, 0}, {32, 284, 8});
		}
		for (int32 Board = 0; Board < 12; ++Board)
		{
			const double Y = -115.5 + 21. * Board;
			Camp.Add(EShape::Block, Boards[Board % UE_ARRAY_COUNT(Boards)], {0, Y, 2}, {249, 20, 6});
			for (double X : {-107., 107.})
			{
				Camp.Add(EShape::Round, Iron, {X, Y + 2, 5}, {3, 3, 1});
			}
		}
		for (double Y : {-134., 134.})
		{
			Camp.Add(EShape::Block, DarkTimber, {0, Y, 1}, {288, 20, 9});
			Camp.Add(EShape::Block, EndGrain, {0, Y, 5}, {276, 4, 2});
		}
		Camp.Add(EShape::Block, EndGrain, {-131, 0, 3}, {19, 249, 6});
		Camp.Bounds.Add({FVector(0, 0, 1), FVector(144, 144, 6), false});
	}

	void MakeShelter(FCampGeometry& Camp)
	{
		for (double Side : {-1., 1.})
		{
			const double Y = Side * 122;
			for (double X : {-112., 111.})
			{
				Camp.Add(EShape::Block, Stone, {X, Y, 15}, {24, 24, 22}, {0, Side * 7, 0});
				Camp.Add(EShape::Block, DarkTimber, {X, Y, 107}, {16, 16, 182});
				for (double Z : {38., 180.})
				{
					Camp.Add(EShape::Block, EndGrain, {X, Y, Z}, {20, 20, 4});
				}
			}
			Camp.Add(EShape::Block, Timber, {0, Y, 192}, {245, 17, 13});
			Camp.Add(EShape::Block, DarkTimber, {0, Y, 29}, {235, 12, 8});
			Camp.Along(EShape::Block, EndGrain, {-112, Y, 129}, {-66, Y, 192}, 9, 10);
			Camp.Along(EShape::Block, EndGrain, {112, Y, 131}, {66, Y, 192}, 9, 10);

			// A low pallet wall and a tall rear windbreak leave the whole front open.
			for (int32 Board = 0; Board < 10; ++Board)
			{
				const double X = -96. + Board * 21.;
				const double Height = 77. + (Board * 7 % 15);
				Camp.Add(EShape::Block, Board % 2 == 0 ? Timber : EndGrain,
					{X, Y, 8 + Height / 2.}, {19, 8, Height}, {0, 0, Side * 2.});
			}
			Camp.Add(EShape::Block, DarkTimber, {0, Y - Side * 7, 83}, {232, 10, 9});
			Camp.Bounds.Add({FVector(0, Y, 46), FVector(121, 8, 44), true});
			Camp.Bounds.Add({FVector(-112, Y, 140), FVector(9, 9, 52), true});
			Camp.Bounds.Add({FVector(111, Y, 140), FVector(9, 9, 52), true});

			const FRotator Slope(0, 0, Side * 28);
			const FVector RoofCenter(0, Side * 64, 232);
			constexpr uint32 RoofStrips[] = {Canvas, 0xB69D70, 0xD3B986, 0xBFA575, Canvas};
			for (int32 Strip = 0; Strip < UE_ARRAY_COUNT(RoofStrips); ++Strip)
			{
				const double X = -110. + 55. * Strip;
				const FVector Center = RoofCenter + FVector(X, 0, (Strip % 2) * -1.4);
				Camp.Add(EShape::Block, RoofStrips[Strip], Center, {57, 147, 5}, Slope);
				Camp.Add(EShape::Block, 0x927A54, Center + FVector(-27, 0, 2.5), {2.5, 145, 2}, Slope);
			}
			Camp.Add(EShape::Block, ClothTeal, {-131, Side * 65, 233}, {18, 145, 7}, Slope);
			Camp.Add(EShape::Block, ClothTeal, {0, Side * 128, 199}, {271, 12, 10}, Slope);
			for (double X : {-111., 112.})
			{
				Camp.Along(EShape::Block, DarkTimber, {X, 0, 260}, {X, Side * 121, 190}, 10, 11);
			}
		}
		Camp.Add(EShape::Block, DarkTimber, {0, 0, 263}, {278, 10, 10});
		Camp.Add(EShape::Block, EndGrain, {-113, 0, 187}, {12, 246, 12});
		Camp.Add(EShape::Block, ClothTeal, {-122, 69, 163}, {6, 43, 43});
		Camp.Add(EShape::Block, EndGrain, {-126, 69, 150}, {3, 43, 4});
		Camp.Add(EShape::Block, Canvas, {-126, 69, 166}, {3, 13, 13}, {0, 0, 45});
		Camp.Bounds.Add({FVector(-123, 69, 163), FVector(6, 23, 23), false});
		Camp.Add(EShape::Block, EndGrain, {111, 0, 187}, {14, 242, 13});
		Camp.Add(EShape::Block, DarkTimber, {113, 0, 43}, {12, 237, 11});
		for (int32 Board = 0; Board < 11; ++Board)
		{
			const double Y = -109. + 21.8 * Board;
			const double Height = 167. + (Board * 7 % 13);
			Camp.Add(EShape::Block, Board % 3 == 0 ? EndGrain : Timber,
				{116, Y, 6 + Height / 2.}, {10, 20, Height}, {0, 0, Board % 2 == 0 ? 1. : -1.});
		}
		Camp.Along(EShape::Block, DarkTimber, {108, -100, 156}, {108, 101, 35}, 9, 10);
		Camp.Bounds.Add({FVector(115, 0, 92), FVector(10, 121, 86), true});
		Camp.Bounds.Add({FVector(-113, 0, 220), FVector(11, 124, 31), false});
	}

	void MakeChest(FCampGeometry& Camp, bool bCache)
	{
		const FVector Scale = bCache ? FVector(.80, .68, .75) : FVector::OneVector;
		const uint32 Wood = bCache ? 0x575A51 : Timber;
		const uint32 Trim = bCache ? ClothTeal : EndGrain;
		auto Add = [&Camp, &Scale](EShape Shape, uint32 Color, const FVector& Center, const FVector& Size,
			const FRotator& Rotation = FRotator::ZeroRotator)
		{
			Camp.Add(Shape, Color, Center * Scale, Size * Scale, Rotation);
		};
		for (double Y : {-43., 43.})
		{
			Add(EShape::Block, DarkTimber, {0, Y, 8}, {74, 16, 16});
		}
		Add(EShape::Block, DarkTimber, {0, 0, 32}, {74, 104, 45});
		for (double Z : {24., 39.})
		{
			Add(EShape::Block, Wood, {-37, 0, Z}, {5, 101, 13});
		}
		Add(EShape::Block, Iron, {0, 0, 52}, {81, 108, 8});
		Add(EShape::Block, Wood, {0, 0, 61}, {85, 110, 17});
		Add(EShape::Block, Wood, {0, 0, 72}, {73, 104, 14});
		Add(EShape::Block, Trim, {0, 0, 78}, {52, 102, 8});
		Add(EShape::Block, Trim, {-43, 0, 62}, {4, 101, 5});
		for (double Y : {-42., 42.})
		{
			Add(EShape::Block, Iron, {0, Y, 80}, {57, 10, 6});
			Add(EShape::Block, Iron, {-35, Y, 73}, {20, 11, 7}, {-28, 0, 0});
			Add(EShape::Block, Iron, {35, Y, 73}, {20, 11, 7}, {28, 0, 0});
			Add(EShape::Block, Iron, {-40, Y, 34}, {7, 12, 37});
			Add(EShape::Block, Iron, {39, Y, 34}, {7, 12, 37});
			for (double Z : {22., 41., 60.})
			{
				Add(EShape::Round, Brass, {-44, Y, Z}, {4, 5, 5});
			}
		}
		Add(EShape::Block, Brass, {-46, 0, 51}, {8, 22, 25});
		Add(EShape::Block, Iron, {-51, 0, 51}, {4, 10, 11}, {0, 0, 45});
		if (bCache)
		{
			Add(EShape::Block, Canvas, {-17, 14, 84}, {22, 20, 3}, {0, -12, 0});
			Add(EShape::Block, ClothTeal, {-17, 14, 86}, {13, 4, 2}, {0, -12, 0});
		}
		Camp.Bounds.Add({FVector(-3, 0, 43) * Scale, FVector(49, 55, 44) * Scale, !bCache});
		// Match the workshop's forgiving third-person aim height, with no extra pawn collision.
		Camp.Bounds.Add({FVector(0, 0, 94), FVector(44, 48, 46), false});
	}

	void MakeFire(FCampGeometry& Camp)
	{
		Camp.Add(EShape::Cylinder, DarkStone, {0, 0, 3}, {105, 105, 8});
		Camp.Add(EShape::Round, 0x3A2927, {0, 0, 10}, {80, 80, 17});
		for (int32 Index = 0; Index < 9; ++Index)
		{
			const double Angle = Index * 2. * UE_PI / 9.;
			const double Degrees = FMath::RadiansToDegrees(Angle);
			const double Height = 15. + (Index * 5 % 9);
			Camp.Add(EShape::Block, Index % 3 == 0 ? DarkStone : Stone,
				{43 * FMath::Cos(Angle), 43 * FMath::Sin(Angle), 5 + Height / 2.},
				{21, 29, Height}, {Index % 2 == 0 ? 4. : -9., Degrees, 8});
		}
		for (double Side : {-1., 1.})
		{
			const FVector Start(-28, Side * 22, 15);
			const FVector End(26, Side * -21, 22);
			Camp.Along(EShape::Cylinder, DarkTimber, Start, End, 12, 12);
			Camp.Along(EShape::Cylinder, EndGrain, Start, FMath::Lerp(Start, End, .035), 9, 9);
			Camp.Along(EShape::Block, Flame, FMath::Lerp(Start, End, .22) + FVector(0, 0, 5),
				FMath::Lerp(Start, End, .76) + FVector(0, 0, 5), 6, 4, true);
		}
		Camp.Along(EShape::Cone, Flame, {0, 0, 16}, {-7, 3, 65}, 32, 29, true);
		Camp.Along(EShape::Cone, 0xFFA039, {-9, -10, 17}, {-18, -8, 49}, 23, 18, true);
		Camp.Along(EShape::Cone, 0xFFB84B, {6, 7, 19}, {19, 10, 52}, 21, 21, true);
		Camp.Along(EShape::Cone, 0xFFCF6E, {-11, 1, 22}, {-10, 4, 45}, 14, 13, true);
		Camp.Bounds.Add({FVector(0, 0, 17), FVector(47, 47, 17), true});
		Camp.Bounds.Add({FVector(0, 0, 85), FVector(38, 40, 55), false});
	}

	void MakeAnchor(FCampGeometry& Camp, bool bFieldAnchor)
	{
		constexpr uint32 Basalt = 0x33474A;
		constexpr uint32 BasaltFace = 0x536963;
		constexpr uint32 DeepTeal = 0x236D69;
		const uint32 Base = bFieldAnchor ? Stone : DarkStone;
		Camp.Add(EShape::Block, Base, {0, 0, 7}, {102, 104, 16}, {0, 9, 0});
		Camp.Add(EShape::Block, Stone, {-3, 1, 15}, {85, 87, 14}, {0, -6, 0});
		if (!bFieldAnchor)
		{
			for (double Side : {-1., 1.})
			{
				Camp.Add(EShape::Block, Iron, {-7, Side * 36, 18}, {69, 10, 13});
				Camp.Add(EShape::Round, Brass, {-33, Side * 36, 25}, {7, 7, 4});
			}
			Camp.Add(EShape::Block, Brass, {-39, 0, 19}, {9, 20, 8});
		}
		Camp.Add(EShape::Block, Basalt, {6, 0, 64}, {56, 53, 90}, {5, 6, -8});
		Camp.Add(EShape::Block, BasaltFace, {3, -4, 114}, {44, 44, 33}, {4, 14, 7});
		Camp.Along(EShape::Cone, Basalt, {3, -5, 117}, {11, -16, 158}, 47, 39);
		Camp.Add(EShape::Block, BasaltFace, {-5, -29, 44}, {37, 33, 56}, {-16, -12, -19});
		Camp.Along(EShape::Cone, BasaltFace, {-5, -31, 53}, {-17, -42, 85}, 30, 24);
		Camp.Add(EShape::Block, Basalt, {13, 31, 46}, {32, 32, 56}, {12, 13, 13});
		Camp.Along(EShape::Cone, BasaltFace, {15, 33, 65}, {25, 41, 102}, 25, 24);
		Camp.Add(EShape::Block, Stone, {-27, 26, 27}, {23, 26, 24}, {-12, 28, 21});
		Camp.Add(EShape::Block, BasaltFace, {-20, -28, 22}, {21, 28, 14}, {2, -24, -7});

		// The carved seam stays visible on the dormant field stone.
		const FVector Fracture[] = {{-22, 12, 31}, {-25, -5, 58}, {-25, 10, 81},
			{-22, -13, 102}, {-22, -1, 127}};
		for (int32 Index = 1; Index < UE_ARRAY_COUNT(Fracture); ++Index)
		{
			const FVector& Start = Fracture[Index - 1];
			const FVector& End = Fracture[Index];
			const FVector FaceOffset(-3, 0, 0);
			Camp.Along(EShape::Block, DeepTeal, Start, End, 9, 10);
			Camp.Along(EShape::Block, Crystal, Start + FaceOffset, End + FaceOffset, 3.5, 5, true);
		}
		Camp.Along(EShape::Block, Crystal, {-25, 10, 81}, {-22, 25, 70}, 3.5, 4, true);
		Camp.Along(EShape::Cone, Crystal, {-29, -16, 39}, {-43, -19, 59}, 11, 10, true);
		Camp.Along(EShape::Cone, Crystal, {-28, 20, 33}, {-40, 32, 51}, 10, 10, true);
		Camp.Bounds.Add({FVector(0, 0, 29), FVector(40, 45, 29), true});
		Camp.Bounds.Add({FVector(1, -3, 105), FVector(32, 33, 53), true});
	}
}

AFFCampPiece::AFFCampPiece()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("GroundOrigin")));

	AccentLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("AccentLight"));
	AccentLight->SetupAttachment(RootComponent);
	AccentLight->SetMobility(EComponentMobility::Movable);
	AccentLight->SetCastShadows(false);
	AccentLight->SetVisibility(false);

	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Block(TEXT("/Game/LevelPrototyping/Meshes/SM_ChamferCube.SM_ChamferCube"));
	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Round(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Surface(
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Glow(TEXT("/Game/Variant_Combat/Materials/M_Lava.M_Lava"));
	Shapes = {Block.Object, Round.Object, Cylinder.Object, Cone.Object};
	SurfaceMaterial = Surface.Object;
	GlowMaterial = Glow.Object;
}

void AFFCampPiece::Configure(EFFPiece Kind, bool bPreview, bool bValid)
{
	const bool bKindChanged = PieceKind != Kind;
	const bool bRebuild = bKindChanged || bIsPreview != bPreview;
	const bool bTintChanged = bValidPreview != bValid;
	PieceKind = Kind;
	bIsPreview = bPreview;
	bValidPreview = bValid;
	if (bKindChanged)
	{
		bIsActive = Kind != EFFPiece::FieldAnchor;
	}
	if (bRebuild)
	{
		RebuildPresentation();
	}
	else if (bIsPreview && bTintChanged)
	{
		UpdatePreviewTint();
	}
}

void AFFCampPiece::SetActive(bool bActive)
{
	bIsActive = bActive;
	for (UPrimitiveComponent* Part : ActiveParts)
	{
		Part->SetVisibility(bIsActive || bIsPreview);
	}
	const bool bHasLight = PieceKind == EFFPiece::Fire
		|| PieceKind == EFFPiece::Anchor || PieceKind == EFFPiece::FieldAnchor;
	AccentLight->SetVisibility(bHasLight && bIsActive && !bIsPreview);
}

EFFInteractionResult AFFCampPiece::TryInteract(AFFPlayerState& Player)
{
	return !bIsPreview && OnUse.IsBound() ? OnUse.Execute(Player, *this) : EFFInteractionResult::InvalidState;
}

void AFFCampPiece::RebuildPresentation()
{
	for (UPrimitiveComponent* Part : Parts)
	{
		Part->DestroyComponent();
	}
	Parts.Reset();
	ActiveParts.Reset();
	Materials.Reset();

	FCampGeometry Camp;
	switch (PieceKind)
	{
	case EFFPiece::Foundation: MakeFoundation(Camp); break;
	case EFFPiece::Shelter:     MakeShelter(Camp); break;
	case EFFPiece::Chest:       MakeChest(Camp, false); break;
	case EFFPiece::Fire:        MakeFire(Camp); break;
	case EFFPiece::Anchor:      MakeAnchor(Camp, false); break;
	case EFFPiece::FieldAnchor: MakeAnchor(Camp, true); break;
	case EFFPiece::Cache:       MakeChest(Camp, true); break;
	default:                    break;
	}

	const EObjectFlags Flags = RF_Transient | RF_DuplicateTransient | RF_TextExportTransient;
	auto RegisterPart = [this](UPrimitiveComponent& Part)
	{
		Part.SetupAttachment(RootComponent);
		Part.SetGenerateOverlapEvents(false);
		Part.SetCanEverAffectNavigation(false);
		Parts.Add(&Part);
		Part.RegisterComponent();
	};
	if (!bIsPreview)
	{
		for (const FCampBounds& Bounds : Camp.Bounds)
		{
			UBoxComponent* Box = NewObject<UBoxComponent>(this, NAME_None, Flags);
			Box->InitBoxExtent(Bounds.HalfExtent);
			Box->SetRelativeLocation(Bounds.Center);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			Box->SetCollisionResponseToChannel(ECC_Pawn, Bounds.bBlocksPawn ? ECR_Block : ECR_Ignore);
			Box->CanCharacterStepUpOn = ECB_No;
			RegisterPart(*Box);
		}
	}

	auto RegisterVisual = [&RegisterPart, this](UStaticMeshComponent& Part, UStaticMesh* Mesh,
		UMaterialInterface* Material, bool bGlow)
	{
		Part.SetStaticMesh(Mesh);
		Part.SetMaterial(0, Material);
		Part.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part.SetCastShadow(!bIsPreview && !bGlow);
		if (bGlow)
		{
			ActiveParts.Add(&Part);
			Part.SetVisibility(bIsActive || bIsPreview);
		}
		RegisterPart(Part);
	};
	for (const FCampBatch& Batch : Camp.Batches)
	{
		UStaticMesh* Mesh = Shapes[static_cast<int32>(Batch.Shape)];
		if (!Mesh)
		{
			continue;
		}
		const FBox Bounds = Mesh->GetBoundingBox();
		if (Bounds.GetSize().GetMin() <= UE_SMALL_NUMBER)
		{
			continue;
		}
		const bool bGlow = Batch.bGlow && !bIsPreview && GlowMaterial;
		const uint32 MaterialKey = Batch.Color | (bGlow ? GlowFlag : 0u);
		TObjectPtr<UMaterialInstanceDynamic>& Material = Materials.FindOrAdd(MaterialKey);
		if (!Material)
		{
			Material = UMaterialInstanceDynamic::Create(bGlow ? GlowMaterial.Get() : SurfaceMaterial.Get(), this);
			if (Material && bGlow)
			{
				Material->SetScalarParameterValue(EmissiveParameter, 3.5f);
			}
		}
		auto MeshTransform = [&Bounds](const FTransform& Instance)
		{
			const FVector Scale = Instance.GetScale3D() / Bounds.GetSize();
			const FVector Origin = Instance.GetLocation() - Instance.GetRotation().RotateVector(Bounds.GetCenter() * Scale);
			return FTransform(Instance.GetRotation(), Origin, Scale);
		};
		// Lava has no instanced static mesh shader permutation.
		if (bGlow)
		{
			for (const FTransform& Instance : Batch.Instances)
			{
				UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this, NAME_None, Flags);
				Part->SetRelativeTransform(MeshTransform(Instance));
				RegisterVisual(*Part, Mesh, Material.Get(), Batch.bGlow);
			}
			continue;
		}
		UInstancedStaticMeshComponent* Part = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, Flags);
		TArray<FTransform> Instances;
		Instances.Reserve(Batch.Instances.Num());
		for (const FTransform& Instance : Batch.Instances)
		{
			Instances.Add(MeshTransform(Instance));
		}
		RegisterVisual(*Part, Mesh, Material.Get(), Batch.bGlow);
		Part->AddInstances(Instances, false);
	}
	UpdatePreviewTint();

	const bool bFire = PieceKind == EFFPiece::Fire;
	AccentLight->SetRelativeLocation(bFire ? FVector(-9, 0, 62) : FVector(-31, 0, 98));
	AccentLight->SetLightColor(bFire ? FLinearColor(1.f, .31f, .10f) : FLinearColor(.04f, 1.f, .76f));
	AccentLight->SetIntensity(bFire ? 1680.f : 1230.f);
	AccentLight->SetAttenuationRadius(bFire ? 265.f : 233.f);
	SetActive(bIsActive);
}

void AFFCampPiece::UpdatePreviewTint()
{
	const FLinearColor Tint = bValidPreview
		? FLinearColor::FromSRGBColor(FColor(94, 229, 180))
		: FLinearColor::FromSRGBColor(FColor(250, 88, 73));
	for (const auto& Entry : Materials)
	{
		if (!Entry.Value)
		{
			continue;
		}
		const uint32 RGB = Entry.Key;
		FLinearColor Color = FLinearColor::FromSRGBColor(FColor(uint8(RGB >> 16), uint8(RGB >> 8), uint8(RGB)));
		if (bIsPreview)
		{
			// Keep the shaped surfaces distinct while the status color dominates the piece.
			Color = Tint * FMath::Lerp(.60f, 1.14f, Color.GetLuminance()) + Color * .11f;
			Color.A = 1.f;
		}
		Entry.Value->SetVectorParameterValue(ColorParameter, Color);
	}
}
