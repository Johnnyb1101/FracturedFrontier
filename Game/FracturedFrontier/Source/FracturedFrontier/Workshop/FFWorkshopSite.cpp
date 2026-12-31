#include "Workshop/FFWorkshopSite.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	enum class EShape : uint8 { Chamfer, Round, Cylinder, Cone };
	enum class EPresence : uint8 { Always, Available, Unavailable };
	constexpr int32 LastSiteId = 7;
	const FName ColorParameter(TEXT("Color"));
	const FName EmissiveParameter(TEXT("Emissive"));

	// The colors are authored in sRGB for the outpost's warm daylight.
	constexpr uint32 Earth = 0x565445;
	constexpr uint32 Sandstone = 0x9D8564;
	constexpr uint32 Iron = 0x414F58;
	constexpr uint32 IronEdge = 0x718891;
	constexpr uint32 Brass = 0xCE9A51;
	constexpr uint32 Wood = 0x805136;
	constexpr uint32 DarkWood = 0x583927;
	constexpr uint32 HotCoal = 0xFF561E;

	struct FShapeBatch
	{
		EShape Shape;
		uint32 Color;
		EPresence Presence;
		bool bEmissive;
		TArray<FTransform> Instances;
	};

	struct FSiteGeometry
	{
		TArray<FShapeBatch> Batches;

		void Add(EShape Shape, uint32 Color, const FVector& Center, const FVector& Size,
			const FRotator& Rotation = FRotator::ZeroRotator, EPresence Presence = EPresence::Always,
			bool bEmissive = false)
		{
			FShapeBatch* Batch = Batches.FindByPredicate([=](const FShapeBatch& Candidate)
			{
				return Candidate.Shape == Shape && Candidate.Color == Color && Candidate.Presence == Presence
					&& Candidate.bEmissive == bEmissive;
			});
			if (!Batch)
			{
				Batch = &Batches.Add_GetRef({Shape, Color, Presence, bEmissive, {}});
			}
			// Keep the dimensions in centimeters until the source mesh bounds are known.
			Batch->Instances.Emplace(Rotation, Center, Size);
		}

		void Along(EShape Shape, uint32 Color, const FVector& Start, const FVector& End,
			double Width, double Depth, EPresence Presence = EPresence::Always)
		{
			const FVector Axis = End - Start;
			const FRotator Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Axis.GetSafeNormal()).Rotator();
			Add(Shape, Color, (Start + End) / 2., FVector(Width, Depth, Axis.Length()), Rotation, Presence);
		}
	};

	void MakePad(FSiteGeometry& Site, double Depth, double Width)
	{
		Site.Add(EShape::Chamfer, Earth, {0, 0, 3}, {Depth, Width, 8});
		Site.Add(EShape::Chamfer, Sandstone, {0, 0, 7}, {Depth - 8, Width - 8, 7});
	}

	void MakeOutcrop(FSiteGeometry& Site, bool bAlternate)
	{
		constexpr uint32 Slate = 0x435450;
		constexpr uint32 Greystone = 0x66716B;
		constexpr uint32 Oxide = 0xAB603B;
		constexpr uint32 Patina = 0x238585;
		constexpr uint32 Crystal = 0x35B9B0;
		constexpr uint32 CrystalFace = 0x8BE0CD;
		constexpr EPresence Available = EPresence::Available;
		const double Side = bAlternate ? -1. : 1.;
		MakePad(Site, 127, 125);
		Site.Add(EShape::Chamfer, Slate, {6, 0, 31}, {86, 98, 51}, {-6, 16 * Side, 9 * Side});
		Site.Add(EShape::Chamfer, Greystone, {-25, 24 * Side, 34}, {58, 55, 43}, {16, 35 * Side, -16});
		Site.Add(EShape::Chamfer, Slate, {-13, -37 * Side, 21}, {57, 38, 33}, {12, -24, 13});
		Site.Add(EShape::Chamfer, Oxide, {-36, 1, 38}, {43, 31, 18}, {-54, -27 * Side, 10});
		Site.Add(EShape::Chamfer, Oxide, {33, 29 * Side, 40}, {32, 40, 21}, {43, -25, 7});
		Site.Add(EShape::Chamfer, Greystone, {-42, -32 * Side, 14}, {27, 21, 12}, {0, 26, 7});

		struct FCrystal
		{
			FVector Root;
			FVector Tip;
			double Width;
		};
		const FCrystal Crystals[] = {
			{{9, -7 * Side, 30}, {4, -13 * Side, 111}, 29},
			{{12, 11 * Side, 33}, {21, 39 * Side, 91}, 23},
			{{-16, 8 * Side, 36}, {-39, 21 * Side, 83}, 20},
			{{-21, -13 * Side, 27}, {-27, -36 * Side, 66}, 15},
			{{31, -18 * Side, 35}, {45, -34 * Side, 71}, 17},
		};
		for (const FCrystal& Shard : Crystals)
		{
			const FVector Shoulder = FMath::Lerp(Shard.Root, Shard.Tip, .76);
			Site.Along(EShape::Chamfer, Patina, Shard.Root, Shoulder, Shard.Width, Shard.Width * .72, Available);
			Site.Along(EShape::Chamfer, Crystal, Shard.Root + FVector(-4, 0, 8), Shoulder + FVector(-4, 0, 3),
				Shard.Width * .73, Shard.Width * .68, Available);
			Site.Along(EShape::Cone, CrystalFace, Shoulder, Shard.Tip, Shard.Width * .76, Shard.Width * .76, Available);
		}
	}

	void MakeTimberStack(FSiteGeometry& Site, bool bAlternate)
	{
		constexpr uint32 Bark = 0x6E4030;
		constexpr uint32 BarkRidge = 0xAB6B3E;
		constexpr uint32 EndGrain = 0xE5B16A;
		constexpr uint32 GrowthRing = 0xB47841;
		constexpr EPresence Available = EPresence::Available;
		const FRotator EndFacing(-90., 0., 0.);
		MakePad(Site, 129, 122);
		for (double Y : {-40., 40.})
		{
			Site.Add(EShape::Chamfer, DarkWood, {0, Y, 17}, {115, 13, 17});
			Site.Along(EShape::Chamfer, Wood, {-38, Y, 18}, {-38, Y * 1.23, 62}, 11, 11);
			Site.Along(EShape::Chamfer, Wood, {35, Y, 18}, {35, Y * 1.22, 62}, 11, 11);
			Site.Add(EShape::Chamfer, Iron, {-38, Y * 1.23, 58}, {13, 13, 9});
			Site.Add(EShape::Chamfer, Iron, {35, Y * 1.22, 58}, {13, 13, 9});
		}
		Site.Add(EShape::Chamfer, Wood, {-38, 0, 24}, {15, 96, 15});
		Site.Add(EShape::Chamfer, Wood, {35, 0, 24}, {15, 96, 15});

		const FVector Logs[] = {{-3, -26, 40}, {3, 1, 40}, {-6, 26, 41}, {5, -16, 62}, {-7, 14, 62}, {3, 0, 83}};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Logs); ++Index)
		{
			FVector Center = Logs[Index];
			Center.X *= bAlternate ? -1. : 1.;
			const double Radius = Index == 5 ? 12. : 14.;
			const double HalfLength = (Index % 3 == 0) ? 47. : 51.;
			Site.Add(EShape::Cylinder, Bark, Center, {2 * Radius, 2 * Radius, 2 * HalfLength}, EndFacing, Available);
			for (double End : {-1., 1.})
			{
				const FVector Cut = Center + FVector(End * HalfLength, 0, 0);
				Site.Add(EShape::Cylinder, EndGrain, Cut, {1.74 * Radius, 1.74 * Radius, 1.8}, EndFacing, Available);
				Site.Add(EShape::Cylinder, GrowthRing, Cut + FVector(End, 1.4, .7),
					{1.13 * Radius, 1.13 * Radius, 1.5}, EndFacing, Available);
				Site.Add(EShape::Cylinder, EndGrain, Cut + FVector(End * 2, 1.4, .7),
					{.87 * Radius, .87 * Radius, 1.5}, EndFacing, Available);
			}
			Site.Add(EShape::Chamfer, BarkRidge, Center + FVector(0, Radius * .65, Radius * .74),
				{HalfLength * 1.75, 3.6, 3.4}, {0, 0, -41}, Available);
		}
	}

	void MakeHerbs(FSiteGeometry& Site, bool bAlternate)
	{
		constexpr uint32 Soil = 0x51382A;
		constexpr uint32 Stem = 0x477039;
		constexpr uint32 Leaf = 0x52983E;
		constexpr uint32 YoungLeaf = 0xA1BB42;
		constexpr uint32 Petal = 0xAE72C0;
		constexpr uint32 PetalTip = 0xE5B0DF;
		constexpr uint32 Pollen = 0xF4CB62;
		constexpr EPresence Available = EPresence::Available;
		const double Side = bAlternate ? -1. : 1.;
		Site.Add(EShape::Cylinder, Earth, {0, 0, 4}, {122, 122, 9});
		Site.Add(EShape::Cylinder, Sandstone, {0, 0, 10}, {115, 115, 8});
		Site.Add(EShape::Round, Soil, {0, 0, 15}, {96, 96, 16});
		for (int32 Stone = 0; Stone < 8; ++Stone)
		{
			const double Angle = Stone * UE_PI / 4.;
			Site.Add(EShape::Chamfer, Sandstone, {48 * FMath::Cos(Angle), 48 * FMath::Sin(Angle), 16},
				{17, 25, 11}, {0, FMath::RadiansToDegrees(Angle), 0});
		}

		const FVector Roots[] = {{-20, 15 * Side, 19}, {2, -16 * Side, 21}, {22, 25 * Side, 19}};
		const FVector Blooms[] = {{-28, 27 * Side, 70}, {8, -24 * Side, 101}, {31, 31 * Side, 84}};
		for (int32 Plant = 0; Plant < UE_ARRAY_COUNT(Roots); ++Plant)
		{
			const FVector& Root = Roots[Plant];
			const FVector& Bloom = Blooms[Plant];
			Site.Along(EShape::Cylinder, Stem, Root, Bloom - FVector(0, 0, 3), 5, 5, Available);
			Site.Along(EShape::Cylinder, Stem, Root, Root + FVector(3, 1, 11), 4, 4, EPresence::Unavailable);
			for (int32 LeafIndex = 0; LeafIndex < 4; ++LeafIndex)
			{
				const double Angle = LeafIndex * 1.77 + Plant * 2.10;
				const FVector Joint = FMath::Lerp(Root, Bloom, .21 + LeafIndex * .13);
				const FVector Spread(30 * FMath::Cos(Angle), 30 * FMath::Sin(Angle), 10);
				Site.Along(EShape::Round, Leaf, Joint, Joint + Spread, 13, 8, Available);
				Site.Along(EShape::Round, YoungLeaf, Joint + FVector(0, 0, 2.6), Joint + Spread * .91 + FVector(0, 0, 3),
					5, 5, Available);
			}
			for (int32 PetalIndex = 0; PetalIndex < 5; ++PetalIndex)
			{
				const double Degrees = PetalIndex * 72. + Plant * 19.;
				const double Angle = FMath::DegreesToRadians(Degrees);
				const FVector Lobe = Bloom + FVector(10 * FMath::Cos(Angle), 10 * FMath::Sin(Angle), 1);
				Site.Add(EShape::Round, Petal, Lobe, {19, 13, 9}, {13, Degrees, 0}, Available);
				Site.Add(EShape::Round, PetalTip, Lobe + FVector(0, 0, 3.5), {14, 9, 4}, {13, Degrees, 0}, Available);
			}
			Site.Add(EShape::Round, Pollen, Bloom + FVector(0, 0, 4), {13, 13, 9}, FRotator::ZeroRotator, Available);
		}
	}

	void MakeEmberChest(FSiteGeometry& Site)
	{
		constexpr uint32 Lacquer = 0x745447;
		constexpr uint32 Trim = 0xB16E3D;
		constexpr EPresence Available = EPresence::Available;
		MakePad(Site, 115, 128);
		Site.Add(EShape::Chamfer, Iron, {0, 0, 18}, {75, 103, 22});
		Site.Add(EShape::Chamfer, DarkWood, {0, 0, 37}, {71, 99, 41});
		Site.Add(EShape::Chamfer, Lacquer, {0, 0, 59}, {77, 103, 23});
		Site.Add(EShape::Chamfer, Lacquer, {0, 0, 69}, {59, 96, 17});
		Site.Add(EShape::Chamfer, Iron, {0, 0, 52}, {80, 106, 8});
		Site.Add(EShape::Chamfer, Trim, {-40, 0, 58}, {4, 91, 3.5});
		for (double Y : {-47., 47.})
		{
			Site.Add(EShape::Chamfer, Iron, {0, Y, 72}, {65, 9, 12});
			Site.Add(EShape::Chamfer, Iron, {-33, Y, 65}, {15, 9, 15}, {27, 0, 0});
			Site.Add(EShape::Chamfer, Iron, {33, Y, 65}, {15, 9, 15}, {-27, 0, 0});
			Site.Add(EShape::Chamfer, Iron, {-37, Y, 35}, {8, 10, 32});
			Site.Add(EShape::Chamfer, Iron, {36, Y, 35}, {8, 10, 32});
			for (double Z : {22., 43., 62.})
			{
				Site.Add(EShape::Round, Brass, {-42, Y, Z}, {4.5, 5.5, 5.5});
			}
		}
		Site.Add(EShape::Chamfer, Lacquer, {-36, 0, 34}, {6, 85, 23});
		Site.Add(EShape::Chamfer, Brass, {-42, 0, 53}, {8, 23, 29});
		Site.Add(EShape::Chamfer, Iron, {-47, 0, 53}, {5, 16, 16}, {0, 0, 45});
		Site.Add(EShape::Chamfer, HotCoal, {-50, 0, 54}, {6, 10, 10}, {0, 0, 45}, Available, true);
		Site.Add(EShape::Chamfer, HotCoal, {-41, 0, 52}, {3, 65, 2.2}, FRotator::ZeroRotator, Available, true);
	}

	void MakeForge(FSiteGeometry& Site)
	{
		constexpr uint32 Soot = 0x35363A;
		constexpr uint32 RefractoryBrick = 0x8A5D4D;
		constexpr uint32 PaleWood = 0xA6754C;
		MakePad(Site, 128, 222);
		for (double X : {-39., 39.})
		{
			for (double Y : {-89., 89.})
			{
				Site.Add(EShape::Chamfer, DarkWood, {X, Y, 46}, {16, 16, 72});
				Site.Add(EShape::Chamfer, Iron, {X, Y, 17}, {20, 20, 17});
				Site.Add(EShape::Round, Brass, {X - 8.5, Y, 66}, {4, 9, 9});
			}
			Site.Add(EShape::Chamfer, Wood, {X, 0, 67}, {15, 184, 17});
			Site.Add(EShape::Chamfer, DarkWood, {X, 0, 29}, {13, 184, 11});
		}
		Site.Add(EShape::Chamfer, Wood, {0, 0, 32}, {86, 176, 8});
		for (int32 Board = 0; Board < 4; ++Board)
		{
			Site.Add(EShape::Chamfer, Board % 2 == 0 ? PaleWood : Wood,
				{-42. + 28. * Board, 0, 80}, {27.5, 204, 12});
		}

		// Anvil with a steel face and a single tapered horn.
		Site.Add(EShape::Chamfer, Iron, {-6, -53, 90}, {44, 58, 9});
		Site.Add(EShape::Chamfer, Iron, {-6, -53, 105}, {29, 32, 24}, {0, 7, 0});
		Site.Add(EShape::Chamfer, IronEdge, {-6, -56, 117}, {42, 58, 13});
		Site.Along(EShape::Cone, IronEdge, {-6, -79, 116}, {-6, -104, 122}, 29, 13);
		Site.Along(EShape::Cylinder, PaleWood, {-48, -16, 88}, {-12, -31, 89}, 6, 6);
		Site.Add(EShape::Chamfer, Iron, {-11, -31, 92}, {15, 23, 12}, {0, -24, 0});

		// The fire bed stays low enough for the anvil silhouette to read behind it.
		Site.Add(EShape::Chamfer, Soot, {9, 53, 92}, {78, 68, 17});
		Site.Add(EShape::Chamfer, RefractoryBrick, {-29, 53, 103}, {13, 72, 17});
		Site.Add(EShape::Chamfer, RefractoryBrick, {44, 53, 109}, {15, 72, 29});
		for (double Y : {19., 87.})
		{
			Site.Add(EShape::Chamfer, RefractoryBrick, {8, Y, 105}, {67, 12, 20});
			Site.Add(EShape::Chamfer, Iron, {8, Y, 115}, {69, 15, 6});
		}
		Site.Add(EShape::Chamfer, Iron, {44, 53, 125}, {19, 72, 7});
		Site.Add(EShape::Chamfer, HotCoal, {8, 52, 100}, {64, 56, 7},
			FRotator::ZeroRotator, EPresence::Available, true);
		for (int32 Coal = 0; Coal < 9; ++Coal)
		{
			const double X = -11. + 18. * (Coal / 3);
			const double Y = 32. + 18. * (Coal % 3) + 3. * (Coal / 3);
			Site.Add(EShape::Chamfer, Soot, {X, Y, 106}, {15, 14, 14}, {Coal * 13., Coal * 39., Coal * 8.});
			Site.Add(EShape::Chamfer, HotCoal, {X - 2., Y, 110}, {10, 8, 9}, {15, Coal * 39., 18},
				EPresence::Available, true);
		}
	}
}

AFFWorkshopSite::AFFWorkshopSite()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("GroundOrigin")));

	AimBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("AimBounds"));
	AimBounds->SetupAttachment(RootComponent);
	AimBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	AimBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	AimBounds->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	AimBounds->SetGenerateOverlapEvents(false);
	AimBounds->SetCanEverAffectNavigation(false);

	PawnBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("PawnBounds"));
	PawnBounds->SetupAttachment(RootComponent);
	PawnBounds->SetCollisionObjectType(ECC_WorldStatic);
	PawnBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PawnBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	PawnBounds->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	PawnBounds->CanCharacterStepUpOn = ECB_No;
	PawnBounds->SetGenerateOverlapEvents(false);

	HearthLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("HearthLight"));
	HearthLight->SetupAttachment(RootComponent);
	HearthLight->SetMobility(EComponentMobility::Movable);
	HearthLight->SetIntensity(1100.f);
	HearthLight->SetAttenuationRadius(155.f);
	HearthLight->SetLightColor(FLinearColor(1.f, .22f, .04f));
	HearthLight->SetCastShadows(false);
	HearthLight->SetVisibility(false);

	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Chamfer(TEXT("/Game/LevelPrototyping/Meshes/SM_ChamferCube.SM_ChamferCube"));
	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Round(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static const ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Lava(TEXT("/Game/Variant_Combat/Materials/M_Lava.M_Lava"));
	Shapes = {Chamfer.Object, Round.Object, Cylinder.Object, Cone.Object};
	SurfaceMaterial = Material.Object;
	CoalMaterial = Lava.Object;
}

void AFFWorkshopSite::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildPresentation();
}

void AFFWorkshopSite::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	// Level loads and PIE copies need their transient parts even without a construction rerun.
	RebuildPresentation();
}

void AFFWorkshopSite::RebuildPresentation()
{
	if (BuiltSiteId == SiteId && BuiltAvailableMesh.Get() == AvailableMesh.Get()
		&& BuiltUnavailableMesh.Get() == UnavailableMesh.Get() && !Visuals.IsEmpty() && IsValid(Visuals[0]))
	{
		return;
	}
	for (UStaticMeshComponent* Part : Visuals)
	{
		if (IsValid(Part))
		{
			Part->DestroyComponent();
		}
	}
	Visuals.Reset();
	AvailableVisuals.Reset();
	UnavailableVisuals.Reset();
	BuiltSiteId = SiteId;
	BuiltAvailableMesh = AvailableMesh.Get();
	BuiltUnavailableMesh = UnavailableMesh.Get();

	FSiteGeometry Site;
	FVector AimHalfExtent(55, 56, 67);
	FVector PawnHalfExtent(40, 42, 29);
	if (SiteId == 0 || SiteId == 1)
	{
		MakeOutcrop(Site, SiteId == 1);
	}
	else if (SiteId == 2 || SiteId == 3)
	{
		MakeTimberStack(Site, SiteId == 3);
		PawnHalfExtent = FVector(50, 42, 36);
	}
	else if (SiteId == 4 || SiteId == 5)
	{
		MakeHerbs(Site, SiteId == 5);
	}
	else if (SiteId == 6)
	{
		MakeEmberChest(Site);
		AimHalfExtent = FVector(44, 56, 67);
		PawnHalfExtent = FVector(40, 50, 38);
		HearthLight->SetRelativeLocation(FVector(-56, 0, 70));
	}
	else if (SiteId == LastSiteId)
	{
		MakeForge(Site);
		AimHalfExtent = FVector(57, 110, 67);
		PawnHalfExtent = FVector(48, 95, 43);
		HearthLight->SetRelativeLocation(FVector(6, 52, 126));
	}
	AimBounds->SetBoxExtent(AimHalfExtent);
	AimBounds->SetRelativeLocation(FVector(0, 0, AimHalfExtent.Z + 5));
	AimBounds->SetCollisionEnabled(Site.Batches.IsEmpty() ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
	PawnBounds->SetBoxExtent(PawnHalfExtent);
	PawnBounds->SetRelativeLocation(FVector(0, 0, PawnHalfExtent.Z));
	PawnBounds->SetCollisionEnabled((SiteId == 4 || SiteId == 5 || Site.Batches.IsEmpty())
		? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);

	const EObjectFlags PartFlags = RF_Transient | RF_DuplicateTransient | RF_TextExportTransient;
	auto RegisterPart = [this](UStaticMeshComponent& Part, UStaticMesh* Shape, UMaterialInterface* Material, EPresence Presence)
	{
		Part.CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Part.SetupAttachment(RootComponent);
		Part.SetStaticMesh(Shape);
		if (Material)
		{
			Part.SetMaterial(0, Material);
		}
		Part.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part.SetGenerateOverlapEvents(false);
		Part.SetCanEverAffectNavigation(false);
		Visuals.Add(&Part);
		if (Presence == EPresence::Available)
		{
			AvailableVisuals.Add(&Part);
		}
		else if (Presence == EPresence::Unavailable)
		{
			UnavailableVisuals.Add(&Part);
		}
		Part.RegisterComponent();
	};

	if (AvailableMesh && UnavailableMesh && !Site.Batches.IsEmpty())
	{
		RegisterPart(*NewObject<UStaticMeshComponent>(this, NAME_None, PartFlags),
			AvailableMesh.Get(), nullptr, EPresence::Available);
		RegisterPart(*NewObject<UStaticMeshComponent>(this, NAME_None, PartFlags),
			UnavailableMesh.Get(), nullptr, EPresence::Unavailable);
		SetAvailable(bAvailable);
		return;
	}

	TMap<uint32, UMaterialInstanceDynamic*> Materials;
	for (const FShapeBatch& Batch : Site.Batches)
	{
		UStaticMesh* Shape = Shapes[static_cast<int32>(Batch.Shape)];
		if (!Shape)
		{
			continue;
		}
		const FBox MeshBounds = Shape->GetBoundingBox();
		if (MeshBounds.GetSize().GetMin() <= UE_SMALL_NUMBER)
		{
			continue;
		}
		const uint32 MaterialKey = Batch.Color | (Batch.bEmissive ? 0x01000000u : 0u);
		UMaterialInstanceDynamic*& Material = Materials.FindOrAdd(MaterialKey);
		if (!Material)
		{
			Material = UMaterialInstanceDynamic::Create(Batch.bEmissive && CoalMaterial ? CoalMaterial : SurfaceMaterial, this);
			if (Material)
			{
				const uint32 RGB = Batch.Color;
				const FColor Color(uint8(RGB >> 16), uint8(RGB >> 8), uint8(RGB));
				Material->SetVectorParameterValue(ColorParameter, FLinearColor::FromSRGBColor(Color));
				if (Batch.bEmissive)
				{
					Material->SetScalarParameterValue(EmissiveParameter, 3.2f);
				}
			}
		}

		auto MeshTransform = [&MeshBounds](const FTransform& Instance)
		{
			const FVector Scale = Instance.GetScale3D() / MeshBounds.GetSize();
			const FVector Origin = Instance.GetLocation() - Instance.GetRotation().RotateVector(MeshBounds.GetCenter() * Scale);
			return FTransform(Instance.GetRotation(), Origin, Scale);
		};
		// The existing lava material has no instanced mesh shader permutation.
		if (Batch.bEmissive)
		{
			for (const FTransform& Instance : Batch.Instances)
			{
				UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this, NAME_None, PartFlags);
				Part->SetRelativeTransform(MeshTransform(Instance));
				Part->SetCastShadow(false);
				RegisterPart(*Part, Shape, Material, Batch.Presence);
			}
			continue;
		}
		UInstancedStaticMeshComponent* Part = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, PartFlags);
		TArray<FTransform> Instances;
		Instances.Reserve(Batch.Instances.Num());
		for (const FTransform& Instance : Batch.Instances)
		{
			Instances.Add(MeshTransform(Instance));
		}
		RegisterPart(*Part, Shape, Material, Batch.Presence);
		Part->AddInstances(Instances, false);
	}
	SetAvailable(bAvailable);
}

void AFFWorkshopSite::SetTargetable(bool bTargetable)
{
	// The generous interaction target must not obstruct sword traces across low plants.
	AimBounds->SetCollisionEnabled(bTargetable ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
}

void AFFWorkshopSite::SetAvailable(bool bInAvailable)
{
	bAvailable = bInAvailable;
	for (UStaticMeshComponent* Part : AvailableVisuals)
	{
		Part->SetVisibility(bAvailable);
	}
	for (UStaticMeshComponent* Part : UnavailableVisuals)
	{
		Part->SetVisibility(!bAvailable);
	}
	HearthLight->SetVisibility(bAvailable && (SiteId == 6 || SiteId == LastSiteId));
}

EFFInteractionResult AFFWorkshopSite::TryInteract(AFFPlayerState& Player)
{
	if (SiteId < 0 || SiteId > LastSiteId)
	{
		return EFFInteractionResult::InvalidTarget;
	}
	return OnUse.IsBound() ? OnUse.Execute(Player, *this) : EFFInteractionResult::InvalidState;
}
