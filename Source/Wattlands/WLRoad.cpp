#include "WLRoad.h"
#include "Algo/BinarySearch.h"
#include "Components/SplineComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "WLDetail.h"
#include "WLLife.h"
#include "WLPowerUp.h"
#include "WLSoftGround.h"
#include "Landscape.h"
#include "LandscapeDataAccess.h"
#include "UObject/ConstructorHelpers.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"

// Stream under the bridge: bed is flat at bridge height, so only as far as the terrain next to the road is flat
static constexpr float StreamHalfCm = 2500.f;
// Terrain next to the road far enough below the asphalt that the 2 m grid does not poke through the shoulder (-4 cm)
static constexpr float GroundBelowRoadCm = 15.f;

AWLRoad::AWLRoad()
{
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	Spline->SetMobility(EComponentMobility::Static); // road pieces are static and depend on it
	RootComponent = Spline;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Game/Materials/M_Color.M_Color"));
	CubeMesh = Cube.Object;
	BaseMaterial = Material.Object;
	PrimaryActorTick.bCanEverTick = true; // birds, flags and cars (WLRoadLife.cpp)
}

FLinearColor FWLSegmentDef::Color() const
{
	switch (Kind)
	{
	case EWLSegmentKind::Climb:
		return FLinearColor(0.85f, 0.1f, 0.1f);
	case EWLSegmentKind::Lap:
		return FLinearColor(1.f, 0.35f, 0.f);
	default:
		return FLinearColor(0.1f, 0.8f, 0.25f);
	}
}

void AWLRoad::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Build();
}

void AWLRoad::SetGroundBlend(bool bOn)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	static TWeakObjectPtr<UMaterialParameterCollection> Collection;
	static bool bSearched = false;
	if (!Collection.IsValid() && !bSearched)
	{
		bSearched = true;
		Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_RVT.MPC_RVT"));
	}
	if (UMaterialParameterCollection* Found = Collection.Get())
	{
		UKismetMaterialLibrary::SetScalarParameterValue(World, Found, TEXT("Blend"), bOn ? 1.f : 0.f);
		UE_LOG(LogTemp, Display, TEXT("WL ground blend: %s"), bOn ? TEXT("on") : TEXT("off"));
	}
}

void AWLRoad::BeginPlay()
{
	Super::BeginPlay();
	// Generated components are transient, so rebuild them in game (the seed makes it deterministic)
	Build();
}

void AWLRoad::Build()
{
	// Everything except the spline is generated and rebuilt. Via GetComponents, so that copies too
	// (e.g. on start in the editor) do not keep old parts.
	// Discard pointers to the moving ones first, the components will be destroyed right away
	Birds.Reset();
	Flags.Reset();
	Cars.Reset();
	Animals.Reset();
	OrbitShips.Reset(); // 26.6 same: PoseStationMoving runs in Tick even when no station is built
	DeckRovers.Reset(); // 27.3 same: a rover pointer must not outlive its components
	// 46.2: the crowd's places and the pool of animated figures are rebuilt with the rest
	Spectators.Reset();
	CrowdPlaces.Reset();
	CrowdPool.Reset();
	CrowdShown.Reset();
	CrowdFadeIn.Reset();
	CrowdMeshes.Reset();
	CrowdLoops.Reset();
	PackMaterials.Reset();
	CrowdSlotMaterials.Reset();
	CrowdClock = 0.f;
	CrowdWalkTime.Reset();
	CrowdReachCm = 0.f;
	// 53.2: a rebuilt road starts its counters over, so the first line cannot mix in the old ride
	CrowdSwaps = 0;
	CrowdRetakes = 0;
	CrowdTakenAt.Reset();
	CrowdSwapLogAt = 0.0;
	TInlineComponentArray<USceneComponent*> Old(this);
	for (USceneComponent* Comp : Old)
	{
		if (Comp != Spline)
		{
			Comp->DestroyComponent();
		}
	}

	BuildSpline();
	BuildSamples();
	BuildBranches(); // needs Samples for the terrain height
	// 94.3: the props' ground blend samples the runtime virtual textures of the landscape. The station has no
	// landscape and no volumes, their samples would fall back to black and darken the deck — switch it off
	SetGroundBlend(!bStation);

	BuildNetwork();
	FindOasisSpots(); // the basins flatten TerrainHeight, so before the landscape bake and the scatter
	if (!CubeMesh || !BaseMaterial)
	{
		return;
	}

	// 60.2: an out-and-back course builds road, markings and furnishings on the way out only. The way back
	// rides the same asphalt, so a second ribbon and a second shoulder would only z-fight with the first.
	// BuildSpline sets the fraction: it is 1 for every other course.
	AddRibbon(RoadWidthM, 0.2f, 0.f, RoadMaterial ? RoadMaterial.Get() : ColorMaterial(RoadColor), 20.f, false);
	UMaterialInterface* LineMaterial = ColorMaterial(FLinearColor(0.8f, 0.8f, 0.8f), 0.6f);
	if (bCenterLine)
	{
		AddRibbon(0.15f, 0.02f, 0.01f, LineMaterial, 6.f, true);
	}
	if (bEdgeLines)
	{
		AddRibbon(0.12f, 0.02f, 0.01f, LineMaterial, 20.f, false, RoadWidthM * 0.5f - 0.3f);
		AddRibbon(0.12f, 0.02f, 0.01f, LineMaterial, 20.f, false, -(RoadWidthM * 0.5f - 0.3f));
	}
	// 98.9: one shoulder material for every side path run (ShoulderMaterial makes a material instance per call)
	UMaterialInterface* BranchShoulder = BranchSplines.IsEmpty() || bBranchTrail ? nullptr : ShoulderMaterial();
	for (const TObjectPtr<USplineComponent>& Branch : BranchSplines)
	{
		if (bBranchTrail)
		{
			// At the junction mouth it lies just below the asphalt: the road edge cuts the path off cleanly
			AddRibbon(TrailWidthM, 0.3f, 0.f, TrailMaterial ? TrailMaterial.Get() : ColorMaterial(FLinearColor(0.2f, 0.14f, 0.08f)),
				10.f, false, 0.f, 0.f, 1.f, Branch);
			continue;
		}
		AddRibbon(RoadWidthM, 0.2f, 0.f, RoadMaterial ? RoadMaterial.Get() : ColorMaterial(RoadColor), 20.f, false, 0.f, 0.f, 1.f, Branch);
		// 51.4: the same shoulder as the lap. Without it the 20 cm asphalt slab stood on the flattened verge
		// with an open side face, which is the floating edge seen where the roads meet. It is left out where
		// the lap is: there its asphalt is the ground, and a shoulder ribbon laid over it read as a light band
		// crossing the road — the "road hovering over the other" at the junction.
		{
			const float BranchLength = Branch->GetSplineLength();
			// keep the shoulder clear of the lap's asphalt: half the lap's width, plus the shoulder's 2 m, plus half the lap's width again
			const float OpenFrom = RoadWidthM * 50.f + 200.f + RoadWidthM * 50.f;
			float RunFrom = -1.f;
			for (float D = 0.f; D <= BranchLength + 200.f; D += 200.f)
			{
				const float At = FMath::Min(D, BranchLength);
				// the last step is beyond the end, which closes a run still open there
				const bool bOpen = At < BranchLength - 1.f
					&& FindNearest(FVector2D(Branch->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local))).Distance > OpenFrom;
				if (bOpen && RunFrom < 0.f)
				{
					RunFrom = At;
				}
				else if (!bOpen && RunFrom >= 0.f)
				{
					if (At - RunFrom > 300.f)
					{
						AddRibbon(RoadWidthM + 4.f, 0.15f, -0.08f, BranchShoulder, 20.f, false, 0.f,
							RunFrom / BranchLength, At / BranchLength, Branch);
					}
					RunFrom = -1.f;
				}
			}
		}
		if (bCenterLine)
		{
			// No center line inside the junction area: otherwise the marking runs across the node
			const float PathLength = Branch->GetSplineLength();
			TArray<FVector2D> Cuts; // start and end of the area per junction as a fraction of the road
			for (const FWLBranchCrossing& Crossing : BranchCrossings)
			{
				if (!BranchSplines.IsValidIndex(Crossing.BranchA) || !BranchSplines.IsValidIndex(Crossing.BranchB))
				{
					continue;
				}
				const bool bFirst = BranchSplines[Crossing.BranchA] == Branch;
				const bool bSecond = BranchSplines[Crossing.BranchB] == Branch;
				if (!bFirst && !bSecond)
				{
					continue;
				}
				const float At = Branch->GetDistanceAlongSplineAtSplinePoint(bFirst ? Crossing.PointA : Crossing.PointB);
				// Skip the center line until behind the crosswalk (junction area plus 5.5 m; the stripe lies 1.5 to 4.5 m before it)
				const float Edge = JunctionHalfCm(Crossing) + 550.f;
				Cuts.Add(FVector2D(FMath::Clamp((At - Edge) / PathLength, 0.f, 1.f),
					FMath::Clamp((At + Edge) / PathLength, 0.f, 1.f)));
			}
			Cuts.Sort([](const FVector2D& L, const FVector2D& R) { return L.X < R.X; });
			float From = 0.f;
			for (const FVector2D& Cut : Cuts)
			{
				AddRibbon(0.15f, 0.02f, 0.01f, LineMaterial, 6.f, true, 0.f, From, Cut.X, Branch);
				From = FMath::Max(From, Cut.Y);
			}
			AddRibbon(0.15f, 0.02f, 0.01f, LineMaterial, 6.f, true, 0.f, From, 1.f, Branch);
		}
	}
	// Junctions: one asphalt area over the seam, otherwise two ribbons flicker at the same height. The length follows
	// the junction angle, otherwise at a shallow angle the outer corners of the overlap stay without an area
	for (const FWLBranchCrossing& Crossing : BranchCrossings)
	{
		if (!BranchSplines.IsValidIndex(Crossing.BranchA))
		{
			continue;
		}
		const USplineComponent* Path = BranchSplines[Crossing.BranchA];
		const float PathLength = Path->GetSplineLength();
		const float Across = Path->GetDistanceAlongSplineAtSplinePoint(Crossing.PointA);
		const float Half = JunctionHalfCm(Crossing);
		AddRibbon(RoadWidthM, 0.02f, 0.005f, RoadMaterial ? RoadMaterial.Get() : ColorMaterial(RoadColor), 20.f, false, 0.f,
			FMath::Max(0.f, (Across - Half) / PathLength), FMath::Min(1.f, (Across + Half) / PathLength), Path);
	}
	// 87.4: before the furniture, which puts the scanned manhole covers among the structures
	Structures.Reset();
	AddStartGate();
	AddSegmentGates();
	AddPowerUpGates();
	BuildRoadFurniture();
	AddJunctionFurniture();
	KeepOut.Reset();
	SoftKeepOut.Reset();
	SoftKeepOut.Append(Clearings); // 75.3: no tree or boulder in a herd, but its meadow keeps the grass
	if (bRuins && RuinMesh)
	{
		AddRuins();
	}
	if (WaterfallRock && RiverWidthM > 0.f)
	{
		AddWaterfall();
	}
	if (bOases)
	{
		AddOases();
	}
	if (CrossStreets > 0)
	{
		AddCrossStreets();
	}
	if (PlazaFraction >= 0.f)
	{
		AddPlaza();
	}
	if (HarborFraction >= 0.f)
	{
		AddHarbor();
	}
	if (!CoastX.IsEmpty())
	{
		AddSeaBoats();
	}
	if (RailEndFraction > RailStartFraction)
	{
		AddElevatedRail();
	}
	if (bStation)
	{
		// 26.1 Nothing that grows or walks lives inside the station: deck, hull and machines instead
		AddStation();
	}
	else
	{
		AddSpectators();
		AddRaceBanners();
		AddBirds();
		// Demo: -wlnocars empties the road (the free-riding clip turns round in the middle and drove
		// through the cross traffic otherwise); people, birds and animals stay
		if (!FParse::Param(FCommandLine::Get(), TEXT("wlnocars")))
		{
			AddCrossTraffic();
			AddParkedCars();
		}
		AddAnimals();
		AddAds();
		AddSigns();
		AddTrafficSigns();
		AddDecals();
	}
	if (bNeonWorld)
	{
		AddNeon();
	}
	PoseLife(nullptr);

	if (RiverWidthM > 0.f)
	{
		// Water level 40 cm below the road in the sunken river bed; thin ribbon that casts no shadow on the bed
		AddRibbon(RiverWidthM + 2.f, 0.04f, -0.4f, WaterSurface(), 20.f, false, RiverOffsetM, RiverStartFraction, RiverEndFraction);
	}
	if (!CoastX.IsEmpty())
	{
		// Sea: 40 km area with top edge at Z = 0, the land covers it. Without shadow on the bed.
		AddBox(FVector(0.f, 0.f, -2.f), FRotator::ZeroRotator, FVector(40000.f, 40000.f, 0.04f), WaterSurface(true))->SetCastShadow(false);
	}

	Scatter();
	AddWallArt();
}

// 60.2: on an out and back course the way back is the same road, so everything that places itself by distance
// has to stop at the summit. A centimetre short of the seam: at exactly the summit distance the spline answers
// with the descent's tangent, which would flip the last piece and its lateral offset onto the other side
float AWLRoad::GeometryEndCm(float Length) const
{
	return GeometryEndFraction < 1.f ? FMath::Max(0.f, Length * GeometryEndFraction - 1.f) : Length;
}

// Distance d and Length - d are one place on an out and back lap; fold both onto the way out
float AWLRoad::MirrorToAscent(float DistanceCm) const
{
	if (!bShapeIsOutAndBack || !Spline)
	{
		return DistanceCm;
	}
	return FMath::Min(DistanceCm, Spline->GetSplineLength() - DistanceCm);
}

TArray<FVector> AWLRoad::ShapeSpline(const TArray<FVector>& Points, bool bOutAndBack)
{
	TArray<FVector> Out;
	if (Points.Num() < 2)
	{
		return Out;
	}
	Out.Reserve(bOutAndBack ? Points.Num() * 2 - 2 : Points.Num());
	Out.Append(Points);
	if (bOutAndBack)
	{
		// Back down the same road: the summit and the start are not repeated, so the last point lies one
		// segment away from the first and the network's closing edge runs that last piece home.
		for (int32 i = Points.Num() - 2; i >= 1; --i)
		{
			Out.Add(Points[i]);
		}
	}
	return Out;
}

void AWLRoad::BuildSpline()
{
	const float LengthCm = LengthKm * 100000.f;
	const float Radius = LengthCm / UE_TWO_PI;
	const int32 NumPoints = FMath::Max(16, FMath::RoundToInt(LengthKm * 10.f)); // one point per 100 m

	FRandomStream Rng(Seed);
	const FVector2D CurveNoiseOffset(Rng.FRandRange(0.f, 1000.f), Rng.FRandRange(0.f, 1000.f));
	const FVector2D HillNoiseOffset(Rng.FRandRange(0.f, 1000.f), Rng.FRandRange(0.f, 1000.f));

	// Points on a circle: noise sampled over (cos, sin) is automatically periodic,
	// so the start and end of the lap join seamlessly.
	Spline->ClearSplinePoints(false);
	PassProfile.Reset();
	GeometryEndFraction = 1.f;
	TArray<FVector> Shaped = ShapeSpline(ShapePoints, bShapeIsOutAndBack);
	if (Shaped.Num() < 3 && !ShapePoints.IsEmpty())
	{
		// One segment is no course: the network needs three nodes, and without it the lap has zero length.
		// Build the seeded loop instead of a world nobody can ride
		UE_LOG(LogTemp, Warning, TEXT("WL road shape: %d point(s) are no course, building the seeded loop"), ShapePoints.Num());
		Shaped.Reset();
	}
	if (!Shaped.IsEmpty())
	{
		// 60.2: the way back of an out and back course is the same road. Only the way out gets geometry, so
		// the second ribbon would only z-fight with the first. Nothing else may be shaped like that.
		GeometryEndFraction = bShapeIsOutAndBack ? FMath::Clamp(ShapeRoadHalf, 0.1f, 1.f) : 1.f;
		for (const FVector& Point : Shaped)
		{
			Spline->AddSplinePoint(Point, ESplineCoordinateSpace::Local, false);
		}
	}
	else if (bPassRoad)
	{
		BuildPass();
	}
	else if (!BuildStationSpline())
	{
		for (int32 i = 0; i < NumPoints; ++i)
		{
			const float Angle = UE_TWO_PI * i / NumPoints;
			const FVector2D OnCircle(FMath::Cos(Angle), FMath::Sin(Angle));
			const FVector2D Direction = OnCircle;
			const float R = Radius * (1.f + Curviness * FMath::PerlinNoise2D(OnCircle * 1.2f + CurveNoiseOffset));
			const float Z = HillHeightM * 50.f * FMath::PerlinNoise2D(OnCircle * (HillFrequency / UE_TWO_PI * 2.f) + HillNoiseOffset);
			Spline->AddSplinePoint(FVector(Direction.X * R * FMath::Clamp(LoopAspect, 0.1f, 1.f), Direction.Y * R, Z), ESplineCoordinateSpace::Local, false);
		}
	}
	// Sea at Z = 0: raise the course (and terrain) until the lowest point lies SeaClearanceM above it
	TerrainLift = 0.f;
	if (SeaClearanceM > 0.f)
	{
		float MinZ = TNumericLimits<float>::Max();
		for (int32 i = 0; i < Spline->GetNumberOfSplinePoints(); ++i)
		{
			MinZ = FMath::Min(MinZ, Spline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local).Z);
		}
		TerrainLift = SeaClearanceM * 100.f - MinZ;
		for (int32 i = 0; i < Spline->GetNumberOfSplinePoints(); ++i)
		{
			Spline->SetLocationAtSplinePoint(i, Spline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local) + FVector(0.f, 0.f, TerrainLift),
				ESplineCoordinateSpace::Local, false);
		}
	}
	// Closed loop for every course: ShapeSpline leaves the start out, and the closing segment runs that
	// last piece of road home, so the network's last edge has a length like all the others
	Spline->SetClosedLoop(true, false);
	// 70.6: a shaped course is a Douglas-Peucker point list, so the spacing between neighbours jumps from about
	// 2 m to 70 m, and up to 300 m on the straights. UE's auto tangent is (Next - Prev) / 2 over uniform keys,
	// which gives a point beside a long segment a tangent as long as that segment: the curve swings past its
	// short neighbour, loops back, and the 6.5 m ribbon folds into an unmarked asphalt plate at the hairpins
	// (Sella, km 2.6). A tangent longer than the shorter of its two segments is cut back to that length, so the
	// curve stays inside the corner. On evenly spaced points |Next - Prev| / 2 never exceeds the segment, so
	// those courses keep exactly the tangent auto tangents build.
	if (!Shaped.IsEmpty())
	{
		const int32 Count = Spline->GetNumberOfSplinePoints();
		for (int32 i = 0; i < Count; ++i)
		{
			const FVector Here = Spline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local);
			const FVector Prev = Spline->GetLocationAtSplinePoint((i + Count - 1) % Count, ESplineCoordinateSpace::Local);
			const FVector Next = Spline->GetLocationAtSplinePoint((i + 1) % Count, ESplineCoordinateSpace::Local);
			const float Short = FMath::Min(FVector::Dist(Prev, Here), FVector::Dist(Here, Next));
			FVector Tangent = (Next - Prev) * 0.5f;
			// Coinciding neighbours have no direction to cut along; their seam gets its tangent further down
			if (Short > KINDA_SMALL_NUMBER && Tangent.SizeSquared() > Short * Short)
			{
				Tangent = Tangent.GetSafeNormal() * Short;
			}
			Spline->SetTangentsAtSplinePoint(i, Tangent, Tangent, ESplineCoordinateSpace::Local, false);
		}
	}
	Spline->UpdateSpline();

	if (Shaped.Num() >= 4 && bShapeIsOutAndBack)
	{
		// On an out and back course the start and the point below the summit have the same place as neighbour
		// on both sides. UE's auto tangent is Next - Prev, which is zero there, and a ribbon or a gate built
		// from it has no direction. Both seams get the direction the rider takes instead.
		const int32 Last = Shaped.Num() - 1;
		const int32 Summit = ShapePoints.Num() - 1;
		Spline->SetTangentsAtSplinePoint(0,
			(Shaped[0] - Shaped[Last]).GetSafeNormal(), (Shaped[1] - Shaped[0]).GetSafeNormal(),
			ESplineCoordinateSpace::Local, false);
		Spline->SetTangentsAtSplinePoint(Summit,
			(Shaped[Summit] - Shaped[Summit - 1]).GetSafeNormal(), (Shaped[Summit + 1] - Shaped[Summit]).GetSafeNormal(),
			ESplineCoordinateSpace::Local, false);
		Spline->UpdateSpline();
	}

	// Stream crossing the road: center and direction (across the road) for bed and bridge
	if (bRiverCrossing)
	{
		const float At = MirrorToAscent(RiverCrossingFraction * Spline->GetSplineLength());
		CrossingCenter = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		CrossingDir = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal();
	}
	else
	{
		CrossingCenter = FVector::ZeroVector;
		CrossingDir = FVector::ZeroVector;
	}
}

// Pass road around a mountain in the middle (origin). It is built downhill from the summit: legs run back and forth
// in the sector [Gap, Gap + Sector], the radius grows by Drift per meter, at the sector edges a hairpin turns around.
// The ascent is this chain backwards, the descent its mirror image (Y mirrored). Over the summit an arc connects,
// at the bottom a valley road on the foot radius. The terrain gets the same radius-height profile, so the road lies
// on the slope between the legs instead of on a step.
void AWLRoad::BuildPass()
{
	constexpr float FlankSlope = 0.6f;   // slope of the mountain
	constexpr float SectorDeg = 30.f;    // width of the switchback flank
	constexpr float GapDeg = 12.f;       // distance of the flank to the mirror axis (room for the hairpins of both sides)
	constexpr float TopRadiusCm = 15000.f;
	constexpr float HairpinCm = 1200.f;  // hairpin radius
	constexpr float StepCm = 200.f;
	const float Grade = FMath::Max(PassGradePct, 1.f) / 100.f; // 0 would never descend: endless loop
	const float Drift = Grade / FlankSlope;
	const float A0 = FMath::DegreesToRadians(GapDeg);
	const float A1 = A0 + FMath::DegreesToRadians(SectorDeg);
	const float TotalDrop = FMath::Max(PassHeightM, 50.f) * 100.f;

	// Downhill from the summit, Z = descent from the summit
	TArray<FVector> Down;
	float R = TopRadiusCm, Phi = A0, Drop = 0.f, Dir = 1.f;
	int32 Hairpins = 0;
	Down.Add(FVector(R * FMath::Cos(Phi), R * FMath::Sin(Phi), 0.f));
	while (Drop < TotalDrop)
	{
		const float Edge = Dir > 0.f ? A1 : A0;
		while ((Phi - Edge) * Dir < 0.f && Drop < TotalDrop)
		{
			Phi += Dir * StepCm / R;
			R += Drift * StepCm;
			Drop += Grade * StepCm;
			Down.Add(FVector(R * FMath::Cos(Phi), R * FMath::Sin(Phi), Drop));
		}
		if (Drop >= TotalDrop)
		{
			break;
		}
		// Hairpin: semicircle outward, the next leg lies 2 hairpin radii further down the slope
		const FVector2D Out(FMath::Cos(Phi), FMath::Sin(Phi));
		const FVector2D Ahead = FVector2D(-Out.Y, Out.X) * Dir;
		const FVector2D Center = FVector2D(Down.Last()) + Out * HairpinCm;
		const int32 N = FMath::CeilToInt(UE_PI * HairpinCm / StepCm);
		for (int32 k = 1; k <= N; ++k)
		{
			const float Theta = UE_PI * k / N;
			const FVector2D P = Center + (-Out * FMath::Cos(Theta) + Ahead * FMath::Sin(Theta)) * HairpinCm;
			Drop += Grade * UE_PI * HairpinCm / N;
			Down.Add(FVector(P, Drop));
		}
		R = FVector2D(Down.Last()).Size();
		Phi = FMath::Atan2(Down.Last().Y, Down.Last().X);
		Dir = -Dir;
		++Hairpins;
	}
	const float Top = Drop; // foot lies at Z = 0
	for (const FVector& P : Down)
	{
		PassProfile.Add(FVector2D(FVector2D(P).Size(), Top - P.Z));
	}
	PassProfile.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });

	// Loop: ascent, summit arc, descent, valley road. The valley road runs in the direction of the first ascent leg
	// (-Dir) from the foot of the descent to the foot of the ascent: around the front briefly, otherwise behind the mountain.
	TArray<FVector> Ring;
	for (int32 i = Down.Num() - 1; i >= 0; --i)
	{
		Ring.Add(FVector(Down[i].X, Down[i].Y, Top - Down[i].Z));
	}
	auto Arc = [&](float Radius, float From, float Sweep, float Z)
	{
		const int32 N = FMath::Max(1, FMath::CeilToInt(FMath::Abs(Sweep) * Radius / StepCm));
		for (int32 k = 1; k < N; ++k)
		{
			const float A = From + Sweep * k / N;
			Ring.Add(FVector(Radius * FMath::Cos(A), Radius * FMath::Sin(A), Z));
		}
	};
	Arc(TopRadiusCm, A0, -2.f * A0, Top);
	for (const FVector& P : Down)
	{
		Ring.Add(FVector(P.X, -P.Y, Top - P.Z));
	}
	const float FootAngle = FMath::Atan2(Down.Last().Y, Down.Last().X);
	// ponytail: whether the valley road runs in front (short) or behind the mountain (over 10 km) depends on the number
	// of legs, i.e. on height and grade. 960 m / 8 % gives the front; otherwise the log warns, lengthening would mean changing the pass height.
	const float Valley = -Dir > 0.f ? 2.f * FootAngle : -(UE_TWO_PI - 2.f * FootAngle);
	if (Dir > 0.f)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL pass: valley road runs around behind the mountain (change height/grade for the short way in front)"));
	}
	Arc(FVector2D(Down.Last()).Size(), -FootAngle, Valley, 0.f);

	// Evenly every 5 m: auto tangents overshoot at unequal spacing, and the hairpins need dense points
	constexpr float SpacingCm = 500.f;
	TArray<float> Cumulative{ 0.f };
	for (int32 i = 1; i <= Ring.Num(); ++i)
	{
		Cumulative.Add(Cumulative.Last() + FVector::Dist2D(Ring[i - 1], Ring[i % Ring.Num()]));
	}
	const int32 NumPoints = FMath::RoundToInt(Cumulative.Last() / SpacingCm);
	int32 Seg = 0;
	for (int32 i = 0; i < NumPoints; ++i)
	{
		const float D = Cumulative.Last() * i / NumPoints;
		while (Cumulative[Seg + 1] < D)
		{
			++Seg;
		}
		const float T = (D - Cumulative[Seg]) / FMath::Max(Cumulative[Seg + 1] - Cumulative[Seg], 1.f);
		Spline->AddSplinePoint(FMath::Lerp(Ring[Seg], Ring[(Seg + 1) % Ring.Num()], T), ESplineCoordinateSpace::Local, false);
	}
	UE_LOG(LogTemp, Display, TEXT("WL pass: %d hairpins per side, foot at %.0f m radius, valley road %.1f km, lap %.1f km"),
		Hairpins, FVector2D(Down.Last()).Size() / 100.f, FMath::Abs(Valley) * FVector2D(Down.Last()).Size() / 100000.f, Cumulative.Last() / 100000.f);
}

float AWLRoad::PassHeight(float RadiusCm) const
{
	if (PassProfile.IsEmpty())
	{
		return 0.f;
	}
	const int32 i = Algo::LowerBoundBy(PassProfile, RadiusCm, [](const FVector2D& P) { return P.X; });
	if (i <= 0 || i >= PassProfile.Num())
	{
		return PassProfile[FMath::Clamp(i, 0, PassProfile.Num() - 1)].Y;
	}
	const FVector2D& A = PassProfile[i - 1];
	const FVector2D& B = PassProfile[i];
	return FMath::Lerp(A.Y, B.Y, (RadiusCm - A.X) / FMath::Max(B.X - A.X, 1.0));
}

void AWLRoad::BuildBranches()
{
	BranchSplines.Reset();
	BranchRouteNames.Reset();
	BranchNodeIndices.Reset();
	BranchSamples.Reset();
	BranchSampleRanges.Reset();
	BranchCrossings.Reset();
	const int32 Num = Spline->GetNumberOfSplinePoints();
	if (!bBranch || Num < 8)
	{
		return;
	}
	// Lists: one side path per entry (missing values from the end of the list); without lists the single side path from the individual values
	const int32 Count = FMath::Max(FMath::Max(FMath::Max(BranchStartFractions.Num(), BranchEndFractions.Num()),
		FMath::Max(BranchBulgesM.Num(), BranchLoopRadiiM.Num())), 1); // BranchNames is metadata: a name alone must not create a side path
	auto Pick = [](const TArray<float>& List, int32 Index, float Fallback)
	{
		return List.IsEmpty() ? Fallback : List[FMath::Min(Index, List.Num() - 1)];
	};
	// Collect all points first: a crossing needs both roads before splines can be made from them
	TArray<TArray<FVector>> Clouds;
	TArray<FIntPoint> Ends;
	TArray<FString> CloudNames;
	for (int32 b = 0; b < FMath::Max(Count, 1); ++b)
	{
		const int32 From = FMath::Clamp(FMath::RoundToInt(Pick(BranchStartFractions, b, BranchStartFraction) * Num), 0, Num - 1);
		const int32 To = FMath::Clamp(FMath::RoundToInt(Pick(BranchEndFractions, b, BranchEndFraction) * Num), 0, Num - 1);
		const float BulgeM = Pick(BranchBulgesM, b, BranchBulgeM);
		if (To - From < 2)
		{
			continue;
		}

		// Quadratic Bézier between two nodes of the lap, deflected outward. A negative deflection bends
		// inward so that two roads in the city can cross. The arc's midpoint lies at half the
		// deflection, hence the doubled distance to the control point.
		const FVector PA = Spline->GetLocationAtSplinePoint(From, ESplineCoordinateSpace::Local);
		const FVector PB = Spline->GetLocationAtSplinePoint(To, ESplineCoordinateSpace::Local);
		const FVector Mid = (PA + PB) * 0.5f;
		const FVector2D Out2D = FVector2D(Mid).GetSafeNormal();
		const FVector Control = Mid + FVector(Out2D.X, Out2D.Y, 0.f) * (BulgeM * 200.f);

		TArray<FVector>& Cloud = Clouds.AddDefaulted_GetRef();
		Ends.Add(FIntPoint(From, To));
		CloudNames.Add(BranchNames.IsValidIndex(b) ? BranchNames[b] : FString());
		// Dense points: otherwise the height no longer follows the terrain between two points (forest trail every 10 m, sits flush)
		// 51.4: 10 m for every side path, not 50 m. With 50 m the height was constant across the junction mouth, so
		// the path crossed over the lap 20 cm high instead of coming down onto it.
		// ponytail: at most 256 points for a detour (ring: 512 plus connectors). A side path that long gets
		// segments over 18 m: the crossing gate below scales with the segment length, but the height no longer
		// follows the terrain closely between two points and the path can sink in.
		const float PointSpacingCm = 1000.f;
		TArray<FVector2D> Line;
		const float LoopRadiusM = BranchLoopRadiiM.IsValidIndex(b) ? BranchLoopRadiiM[b] : 0.f; // unlike the other lists, a missing entry means "no ring"
		if (LoopRadiusM > 0.f)
		{
			// Lollipop: a connector out to a ring elsewhere, once around it, a connector back onto the lap
			Line = WLLoopBranchLine(FVector2D(PA), FVector2D(PB), BulgeM, LoopRadiusM, PointSpacingCm);
		}
		else
		{
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(FVector::Dist2D(PA, PB) / PointSpacingCm), 8, 256);
			for (int32 i = 0; i <= Steps; ++i)
			{
				const float T = float(i) / Steps;
				const FVector P = PA * FMath::Square(1.f - T) + Control * (2.f * (1.f - T) * T) + PB * FMath::Square(T);
				Line.Add(FVector2D(P));
			}
		}
		// Distance to the lap per point, once: the crossing search below needs it as a cheap gate, and the
		// point loop needs it for the height blend anyway.
		TArray<FNearest> Nears;
		Nears.SetNum(Line.Num());
		for (int32 i = 0; i < Line.Num(); ++i)
		{
			Nears[i] = FindNearest(Line[i]);
		}
		for (int32 i = 0; i < Line.Num(); ++i)
		{
			if (!bBranchTrail && i > 0)
			{
				// 51.4: a side path can cross the lap in the middle of its run, not only at its two ends. Its own
				// points can all be sampled outside the lap's corridor, so the ribbon bridged over the lap at
				// natural ground level — the floating road where a village path crosses the loop.
				// Insert the crossing itself at the lap's corridor height (2 cm above the lap asphalt) so the path
				// dips onto the lap instead of flying over it.
				// Gate: a point of the segment is at most half the segment from its nearer end, so the segment is
				// at least min(distance at its ends) − half its length from the nearest lap sample. The lap
				// polyline lies at most 1 m from those samples (they are 2 m apart), so beyond that margin the
				// segment cannot reach it. Without the gate every segment tested every lap sample.
				const float SegLen = FVector2D::Distance(Line[i - 1], Line[i]);
				const float MinNear = FMath::Min(Nears[i - 1].Distance, Nears[i].Distance);
				if (MinNear <= SegLen * 0.5f + 100.f)
				{
					const FVector2D SegA = Line[i - 1];
					const FVector2D SegB = Line[i];
					for (int32 j = 0; j < Samples.Num(); ++j)
					{
						float T = 0.f, U = 0.f;
						if (WLSegmentsCross(SegA, SegB, FVector2D(Samples[j]),
							FVector2D(Samples[(j + 1) % Samples.Num()]), T, U) && T > 0.05f && T < 0.95f)
						{
							const FVector2D Cross = FMath::Lerp(SegA, SegB, T);
							// the lap's corridor is RoadZ - GroundBelowRoadCm, the path lies 2 cm above the asphalt
							Cloud.Add(FVector(Cross.X, Cross.Y, FindNearest(Cross).RoadZ + 2.f));
						}
					}
				}
			}
			FVector P(Line[i].X, Line[i].Y, 0.f);
			// The side path follows the terrain, and the terrain is flattened into a corridor around it
			// (TerrainHeight, 51.4) — so read the height without the side paths' own corridor.
			// 51.4: a constant 2 cm above the lap, not the old ramp up to 25 cm farther out: the ramp lifted
			// the asphalt off the flattened corridor and at the junction the side path floated over the ground.
			const float Ground = TerrainHeight(FVector2D(P), false);
			const FNearest& Near = Nears[i];
			const float Away = Near.Distance;
			P.Z = Ground + GroundBelowRoadCm + 2.f;
			if (bBranchTrail)
			{
				P.Z = Ground + FMath::Lerp(GroundBelowRoadCm - 6.f, 4.f, FMath::SmoothStep(RoadWidthM * 50.f, RoadWidthM * 50.f + 800.f, Away));
			}
			else
			{
				// 51.4: on the last 40 m the side path takes the lap's height, so it settles onto the junction
				// over a ramp instead of hovering over the lap where the two roads run side by side.
				P.Z = FMath::Lerp(P.Z, Near.RoadZ + 2.f, 1.f - FMath::SmoothStep(0.f, 4000.f, Away));
			}
			Cloud.Add(P);
		}
	}

	// Find crossings: first check all pairs, then insert. Inserting during the search would shift the
	// indices of the points not yet checked.
	// ponytail: at most one intersection per road pair, the one with the smallest segment parameter; if two
	// arcs meet twice, the second intersection stays without a node
	TArray<FWLBranchCrossing> Found;
	for (int32 a = 0; a < Clouds.Num(); ++a)
	{
		for (int32 b2 = a + 1; b2 < Clouds.Num(); ++b2)
		{
			const TArray<FVector>& A = Clouds[a];
			const TArray<FVector>& B = Clouds[b2];
			float BestT = 2.f, BestU = 0.f;
			int32 BestA = INDEX_NONE, BestB = INDEX_NONE;
			// The ends lie on the main road (there the side path crosses the lap), search only inside
			for (int32 i = 1; i + 2 < A.Num(); ++i)
			{
				for (int32 j = 1; j + 2 < B.Num(); ++j)
				{
					float T = 0.f, U = 0.f;
					if (WLSegmentsCross(FVector2D(A[i]), FVector2D(A[i + 1]), FVector2D(B[j]), FVector2D(B[j + 1]), T, U)
						&& T > 0.f && T < 1.f && U > 0.f && U < 1.f && T < BestT)
					{
						BestT = T;
						BestU = U;
						BestA = i;
						BestB = j;
					}
				}
			}
			if (BestA == INDEX_NONE)
			{
				continue;
			}
			// At least 20 cm distance to the support point (float resolves only ~0.5 cm at 48 km coordinates): otherwise
			// inserting creates a duplicate point and an edge without length
			const float LenA = FVector::Dist2D(A[BestA], A[BestA + 1]);
			const float LenB = FVector::Dist2D(B[BestB], B[BestB + 1]);
			if (BestT * LenA < 20.f || (1.f - BestT) * LenA < 20.f || BestU * LenB < 20.f || (1.f - BestU) * LenB < 20.f)
			{
				continue;
			}
			// One spot for both roads, height averaged: otherwise one lies above the other and the network would have two nodes
			FWLBranchCrossing Crossing;
			Crossing.BranchA = a;
			Crossing.PointA = BestA + 1;
			Crossing.BranchB = b2;
			Crossing.PointB = BestB + 1;
			Crossing.Location = FMath::Lerp(A[BestA], A[BestA + 1], BestT);
			Crossing.Location.Z = (FMath::Lerp(A[BestA].Z, A[BestA + 1].Z, BestT)
				+ FMath::Lerp(B[BestB].Z, B[BestB + 1].Z, BestU)) * 0.5f;
			Found.Add(Crossing);
		}
	}

	// Insert per road in ascending point index: every insertion before shifts the following points by one,
	// hence index + number of crossings inserted before
	for (int32 Cloud = 0; Cloud < Clouds.Num(); ++Cloud)
	{
		TArray<int32> Mine;
		for (int32 c = 0; c < Found.Num(); ++c)
		{
			if (Found[c].BranchA == Cloud || Found[c].BranchB == Cloud)
			{
				Mine.Add(c);
			}
		}
		auto PointOf = [&Found, Cloud](int32 Index)
		{
			return Found[Index].BranchA == Cloud ? Found[Index].PointA : Found[Index].PointB;
		};
		Mine.Sort([&Found, &Clouds, Cloud, &PointOf](int32 L, int32 R)
		{
			if (PointOf(L) != PointOf(R))
			{
				return PointOf(L) < PointOf(R);
			}
			// Two crossings in the same segment: insert by distance from the segment start, otherwise the road zigzags
			auto Along = [&Found, &Clouds, Cloud](int32 Index)
			{
				const FWLBranchCrossing& Crossing = Found[Index];
				const int32 Point = Crossing.BranchA == Cloud ? Crossing.PointA : Crossing.PointB;
				const FVector Start = Clouds[Cloud][Point - 1];
				return FVector2D(Crossing.Location.X - Start.X, Crossing.Location.Y - Start.Y).SizeSquared();
			};
			return Along(L) < Along(R);
		});
		for (int32 k = 0; k < Mine.Num(); ++k)
		{
			FWLBranchCrossing& Crossing = Found[Mine[k]];
			const bool bFirst = Crossing.BranchA == Cloud;
			const int32 Index = (bFirst ? Crossing.PointA : Crossing.PointB) + k;
			Clouds[Cloud].Insert(Crossing.Location, Index);
			(bFirst ? Crossing.PointA : Crossing.PointB) = Index;
		}
	}
	BranchCrossings = Found;

	// 51.4: both roads of a crossing share the crossing height across the junction area and ramp back to
	// their own height beyond it. Only the crossing point itself had the averaged height before; the 8 m
	// ribbons around it kept following each road's terrain, so the higher one hung over the lower with an
	// open side face — the floating edge seen where two village roads meet.
	if (!Found.IsEmpty())
	{
		constexpr float RampCm = 1200.f;
		auto CloudTangent = [&Clouds](int32 Branch, int32 Index)
		{
			const TArray<FVector>& Cloud = Clouds[Branch];
			const int32 Before = FMath::Clamp(Index - 1, 0, Cloud.Num() - 1);
			const int32 After = FMath::Clamp(Index + 1, 0, Cloud.Num() - 1);
			return (FVector2D(Cloud[After]) - FVector2D(Cloud[Before])).GetSafeNormal();
		};
		for (int32 b = 0; b < Clouds.Num(); ++b)
		{
			TArray<FVector>& Cloud = Clouds[b];
			TArray<float> Along; // arc length (cm) from the first point, for the distance to a crossing
			TArray<float> OriginalZ; // height before any levelling, so a crossing never builds on another's result
			Along.SetNum(Cloud.Num());
			OriginalZ.SetNum(Cloud.Num());
			for (int32 i = 1; i < Cloud.Num(); ++i)
			{
				Along[i] = Along[i - 1] + FVector2D::Distance(FVector2D(Cloud[i - 1]), FVector2D(Cloud[i]));
			}
			for (int32 i = 0; i < Cloud.Num(); ++i)
			{
				OriginalZ[i] = Cloud[i].Z;
			}
			// 51.4: a point takes the height of the crossing that claims it strongest. Writing every crossing in
			// turn made the result order-dependent: a later crossing's ramp pulled an already level point of an
			// earlier one back off its shared height, so the two roads no longer met flush there. On a tie the
			// nearer crossing wins, so each junction point keeps its own crossing's height even where two flat
			// junction areas overlap.
			TArray<float> BestKeep;
			TArray<float> BestDist;
			BestKeep.Init(1.f, Cloud.Num());
			BestDist.Init(TNumericLimits<float>::Max(), Cloud.Num());
			for (const FWLBranchCrossing& Crossing : Found)
			{
				const bool bFirst = Crossing.BranchA == b;
				if (!bFirst && Crossing.BranchB != b)
				{
					continue;
				}
				const int32 At = bFirst ? Crossing.PointA : Crossing.PointB;
				if (!Cloud.IsValidIndex(At))
				{
					continue;
				}
				// Same length as the junction patch (AddJunctionFurniture): the flat area covers the whole
				// overlap, even at a shallow junction angle
				float Sign = 1.f;
				const float Half = WLJunctionEdge(CloudTangent(Crossing.BranchA, Crossing.PointA),
					CloudTangent(Crossing.BranchB, Crossing.PointB), RoadWidthM * 50.f, 2500.f, Sign);
				for (int32 i = 0; i < Cloud.Num(); ++i)
				{
					const float Dist = FMath::Abs(Along[i] - Along[At]);
					const float Keep = WLBranchLevelKeep(Dist, Half, RampCm);
					if (Keep < BestKeep[i] || (Keep == BestKeep[i] && Dist < BestDist[i]))
					{
						BestKeep[i] = Keep;
						BestDist[i] = Dist;
						Cloud[i].Z = FMath::Lerp(Crossing.Location.Z, OriginalZ[i], Keep);
					}
				}
			}
		}
	}

	for (int32 b = 0; b < Clouds.Num(); ++b)
	{
		USplineComponent* Branch = NewObject<USplineComponent>(this, NAME_None, RF_Transient);
		Branch->SetupAttachment(RootComponent);
		Branch->RegisterComponent();
		Branch->ClearSplinePoints(false); // otherwise an extra stretch hangs from the origin to the first point in front
		for (const FVector& P : Clouds[b])
		{
			Branch->AddSplinePoint(P, ESplineCoordinateSpace::Local, false);
		}
		Branch->SetClosedLoop(false, false);
		Branch->UpdateSpline();
		BranchSplines.Add(Branch);
		BranchRouteNames.Add(CloudNames[b]);
		BranchNodeIndices.Add(Ends[b]);

		// One point every 10 m so that decor near the side path is skipped. Without the end points: they lie on
		// the center line of the main road and would otherwise also open the sidewalk opposite the junction mouth.
		const float Length = Branch->GetSplineLength();
		const int32 NumSamples = FMath::Max(2, FMath::CeilToInt(Length / 1000.f));
		const int32 FirstSample = BranchSamples.Num();
		for (int32 i = 1; i < NumSamples; ++i)
		{
			BranchSamples.Add(Branch->GetLocationAtDistanceAlongSpline(Length * i / NumSamples, ESplineCoordinateSpace::Local));
		}
		BranchSampleRanges.Add(FIntPoint(FirstSample, BranchSamples.Num() - FirstSample));
	}
}

void AWLRoad::BuildNetwork()
{
	Network = FWLRoadNetwork();
	DefaultRoute.Reset();
	EdgePaths.Reset();
	BranchEdgeStarts.Reset();
	BranchCrossingNodes.Reset();
	const int32 Num = Spline->GetNumberOfSplinePoints();
	// From 3 points a loop forms; with 2 both edges would be the same connection
	if (Num < 3)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	TArray<int32> NodeOfPoint; // spline point -> network node; the side paths attach to these nodes
	NodeOfPoint.Reserve(Num);
	for (int32 i = 0; i < Num; ++i)
	{
		NodeOfPoint.Add(Network.AddNode(Spline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local)));
	}
	for (int32 i = 0; i < Num; ++i)
	{
		const int32 Next = (i + 1) % Num;
		const float Start = Spline->GetDistanceAlongSplineAtSplinePoint(i);
		const float End = Next == 0 ? Length : Spline->GetDistanceAlongSplineAtSplinePoint(Next);
		DefaultRoute.Add(Network.AddEdge(i, Next, (End - Start) / 100.f));
		EdgePaths.Add({ Spline, Start, End, RoadWidthM });
	}
	// Crossing points are the same network node in both roads: there one can turn onto the other road
	TMap<FIntPoint, int32> JunctionNodes;
	for (const FWLBranchCrossing& Crossing : BranchCrossings)
	{
		if (!BranchSplines.IsValidIndex(Crossing.BranchA) || !BranchSplines.IsValidIndex(Crossing.BranchB))
		{
			BranchCrossingNodes.Add(INDEX_NONE);
			continue;
		}
		const int32 Node = Network.AddNode(Crossing.Location);
		BranchCrossingNodes.Add(Node);
		JunctionNodes.Add(FIntPoint(Crossing.BranchA, Crossing.PointA), Node);
		JunctionNodes.Add(FIntPoint(Crossing.BranchB, Crossing.PointB), Node);
		UE_LOG(LogTemp, Display, TEXT("WL crossing: side path %d at %.2f km meets side path %d"),
			Crossing.BranchA + 1,
			BranchSplines[Crossing.BranchA]->GetDistanceAlongSplineAtSplinePoint(Crossing.PointA) / 100000.f,
			Crossing.BranchB + 1);
	}
	for (int32 b = 0; b < BranchSplines.Num(); ++b)
	{
		USplineComponent* Branch = BranchSplines[b];
		BranchEdgeStarts.Add(Network.Edges.Num()); // parallel to BranchSplines, also for an empty side path
		const int32 Count = Branch->GetNumberOfSplinePoints();
		if (Count < 2)
		{
			continue;
		}
		// First and last point are nodes of the main lap, in between new nodes (shared at crossings)
		TArray<int32> Nodes;
		Nodes.SetNum(Count);
		Nodes[0] = NodeOfPoint[BranchNodeIndices[b].X];
		Nodes[Count - 1] = NodeOfPoint[BranchNodeIndices[b].Y];
		for (int32 i = 1; i < Count - 1; ++i)
		{
			const int32* Junction = JunctionNodes.Find(FIntPoint(b, i));
			Nodes[i] = Junction ? *Junction
				: Network.AddNode(Branch->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local));
		}
		for (int32 i = 0; i < Count - 1; ++i)
		{
			const float Start = Branch->GetDistanceAlongSplineAtSplinePoint(i);
			const float End = Branch->GetDistanceAlongSplineAtSplinePoint(i + 1);
			Network.AddEdge(Nodes[i], Nodes[i + 1], (End - Start) / 100.f);
			EdgePaths.Add({ Branch, Start, End, bBranchTrail ? TrailWidthM : RoadWidthM,
				bBranchTrail ? WLPhysics::ESurface::Gravel : WLPhysics::ESurface::Asphalt });
		}
	}
	FString Error;
	if (!Network.Validate(Error))
	{
		UE_LOG(LogTemp, Error, TEXT("WL road network: %s"), *Error);
	}
	UE_LOG(LogTemp, Display, TEXT("WL road network: %d nodes, %d edges, %d side path(s), %d crossing(s), route %.1f km"),
		Network.Nodes.Num(), Network.Edges.Num(), BranchSplines.Num(), BranchCrossings.Num(), GetRouteLengthM() / 1000.f);
	BuildRoutes();
}

// Routes are sequences of network edges. The lap is the default route; the side path yields a second lap
// with the piece of the lap up to the branch as a feeder. "Erkunden" runs the lap as the base route and counts all paths.
void AWLRoad::BuildRoutes()
{
	const int32 Previous = ActiveRoute;
	Routes.Reset();
	if (DefaultRoute.IsEmpty())
	{
		ActiveRoute = 0;
		LeadInRoute.Reset();
		return;
	}
	FWLRoute Ring;
	Ring.Name = TEXT("Runde");
	Ring.Lap = DefaultRoute;
	Routes.Add(Ring);

	// From 25 km a second lap as its own course is worthwhile: the city then reaches over 50 km
	if (Network.RouteLengthM(DefaultRoute) >= 25000.f)
	{
		FWLRoute Long = Ring;
		Long.Name = TEXT("Große Runde");
		Long.Laps = 2;
		Routes.Add(Long);
	}

	// Side paths as the start of a course: from where on the lap they begin, and their own name
	auto BranchName = [&](int32 b)
	{
		return BranchRouteNames.IsValidIndex(b) && !BranchRouteNames[b].IsEmpty() ? BranchRouteNames[b]
			: (BranchSplines.Num() == 1 ? TEXT("Nebenweg-Runde") : FString::Printf(TEXT("Nebenweg %d"), b + 1));
	};
	// Side paths as places a tour can visit, with the nodes the way search needs
	struct FWLSidePath
	{
		FString Name;
		int32 FromPoint = 0; // lap spline point where it leaves the lap
		int32 StartNode = 0;
		int32 MidNode = 0;
		int32 EndNode = 0;
	};
	TArray<FWLSidePath> SidePaths;
	for (int32 b = 0; b < FMath::Min(BranchSplines.Num(), BranchNodeIndices.Num()); ++b)
	{
		const int32 From = BranchNodeIndices[b].X;
		const int32 To = BranchNodeIndices[b].Y;
		if (To - From < 2 || !BranchEdgeStarts.IsValidIndex(b))
		{
			continue;
		}
		const FString Name = BranchName(b);
		FWLRoute Detour;
		Detour.Name = Name;
		for (int32 i = 0; i < From; ++i)
		{
			Detour.LeadIn.Add(DefaultRoute[i]);
		}
		// The edges of a side path follow behind the main edges in BuildNetwork, in travel direction
		const int32 First = BranchEdgeStarts[b];
		const int32 Last = BranchEdgeStarts.IsValidIndex(b + 1) ? BranchEdgeStarts[b + 1] : Network.Edges.Num();
		if (Last <= First)
		{
			continue;
		}
		for (int32 i = First; i < Last; ++i)
		{
			Detour.Lap.Add(i);
		}
		for (int32 i = To; i < DefaultRoute.Num(); ++i)
		{
			Detour.Lap.Add(DefaultRoute[i]);
		}
		for (int32 i = 0; i < From; ++i)
		{
			Detour.Lap.Add(DefaultRoute[i]);
		}
		Routes.Add(Detour);
		// One-way course to the place (17.3): up to the branch and on to its middle, where the ride ends.
		// The middle edge is the one that leaves the place, so the finish gate is the node before it.
		const int32 MidEdge = FMath::Max((First + Last) / 2, First + 1);
		FWLRoute ToPlace;
		ToPlace.Name = FString::Printf(TEXT("Ziel %s"), *Name);
		ToPlace.LeadIn = Detour.LeadIn;
		ToPlace.bPointToPoint = true;
		for (int32 i = First; i < MidEdge; ++i)
		{
			ToPlace.Lap.Add(i);
		}
		Routes.Add(ToPlace);
		// The branch start and end are nodes of its first and last edge, not spline point indices (both coincide
		// today). The middle node holds the way search on the side path: round the lap would be the shorter way.
		FWLSidePath SidePath;
		SidePath.Name = Name;
		SidePath.FromPoint = From;
		SidePath.StartNode = Network.Edges[First].From;
		SidePath.MidNode = Network.Edges[(First + Last) / 2].From;
		SidePath.EndNode = Network.Edges[Last - 1].To;
		SidePaths.Add(SidePath);
	}

	// Two side paths one after the other: to the first place, round it, on to the second and back to the start.
	// The waypoints are the branch nodes; the way between them is searched in the network. Only neighbours along
	// the lap are paired, otherwise every map would get a route for every combination.
	TArray<FWLSidePath> Sorted = SidePaths;
	Sorted.Sort([](const FWLSidePath& X, const FWLSidePath& Y) { return X.StartNode < Y.StartNode; });
	for (int32 i = 0; i + 1 < Sorted.Num(); ++i)
	{
		const FWLSidePath& A = Sorted[i];
		const FWLSidePath& B = Sorted[i + 1];
		FWLRoute Tour;
		Tour.Name = FString::Printf(TEXT("%s und %s"), *A.Name, *B.Name);
		// The way from B's end back to A's start runs past A's start when the two overlap on the lap. The bike
		// picks its next edge by node, so it would ride into A again and again instead of finishing the tour.
		if (B.StartNode < A.EndNode)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL route %s: side paths overlap on the lap, no tour"), *Tour.Name);
			continue;
		}
		// Lead-in as with the side path itself: the piece of the lap up to the first branch
		for (int32 j = 0; j < A.FromPoint; ++j)
		{
			Tour.LeadIn.Add(DefaultRoute[j]);
		}
		const TArray<int32> Waypoints{ A.StartNode, A.MidNode, A.EndNode, B.StartNode, B.MidNode, B.EndNode,
			A.StartNode };
		FString Error;
		if (!Network.ComposeWaypointRoute(Waypoints, Tour.Lap, Error))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL route %s: %s"), *Tour.Name, *Error);
			continue;
		}
		// A node may start only one edge of the route: the bike looks its next edge up by node
		bool bFollowable = Network.IsClosedWalk(Tour.Lap);
		TSet<int32> UsedFrom;
		for (const int32 Edge : Tour.Lap)
		{
			const int32 FromNode = Network.Edges[Edge].From;
			bFollowable = bFollowable && !UsedFrom.Contains(FromNode);
			UsedFrom.Add(FromNode);
		}
		if (bFollowable)
		{
			Routes.Add(Tour);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("WL route %s: not a rideable lap"), *Tour.Name);
		}
	}

	// Crossings: at a shared node one crosses onto the other side path and the lap becomes a loop.
	// Both directions each yield a course, with the ends of the two side paths at the lap as entry and exit.
	auto AddCrossingRoute = [&](int32 In, int32 Out, int32 Junction)
	{
		if (!BranchNodeIndices.IsValidIndex(In) || !BranchNodeIndices.IsValidIndex(Out)
			|| !BranchEdgeStarts.IsValidIndex(In) || !BranchEdgeStarts.IsValidIndex(Out))
		{
			return;
		}
		const int32 InFirst = BranchEdgeStarts[In];
		const int32 InLast = BranchEdgeStarts.IsValidIndex(In + 1) ? BranchEdgeStarts[In + 1] : Network.Edges.Num();
		const int32 OutFirst = BranchEdgeStarts[Out];
		const int32 OutLast = BranchEdgeStarts.IsValidIndex(Out + 1) ? BranchEdgeStarts[Out + 1] : Network.Edges.Num();
		int32 InEdge = INDEX_NONE;
		for (int32 e = InFirst; e < InLast && InEdge == INDEX_NONE; ++e)
		{
			InEdge = Network.Edges[e].From == Junction ? e : INDEX_NONE;
		}
		int32 OutEdge = INDEX_NONE;
		for (int32 e = OutFirst; e < OutLast && OutEdge == INDEX_NONE; ++e)
		{
			OutEdge = Network.Edges[e].From == Junction ? e : INDEX_NONE;
		}
		if (InEdge == INDEX_NONE || OutEdge == INDEX_NONE)
		{
			return;
		}
		TArray<int32> InEdges;
		TArray<int32> OutEdges;
		for (int32 e = InFirst; e < InEdge; ++e)
		{
			InEdges.Add(e);
		}
		for (int32 e = OutEdge; e < OutLast; ++e)
		{
			OutEdges.Add(e);
		}
		FWLRoute Loop;
		Loop.Name = FString::Printf(TEXT("Schleife %d+%d"), In + 1, Out + 1);
		for (int32 i = 0; i < BranchNodeIndices[In].X && i < DefaultRoute.Num(); ++i)
		{
			Loop.LeadIn.Add(DefaultRoute[i]);
		}
		// ComposeCrossingLap checks the edge sequence; if it does not fit, the loop does not even make it into the list
		if (Network.ComposeCrossingLap(DefaultRoute, BranchNodeIndices[In].X, BranchNodeIndices[Out].Y, InEdges, OutEdges,
			Loop.Lap))
		{
			Routes.Add(Loop);
		}
	};
	for (int32 c = 0; c < BranchCrossings.Num() && c < BranchCrossingNodes.Num(); ++c)
	{
		const FWLBranchCrossing& Crossing = BranchCrossings[c];
		if (BranchCrossingNodes[c] == INDEX_NONE)
		{
			continue;
		}
		AddCrossingRoute(Crossing.BranchA, Crossing.BranchB, BranchCrossingNodes[c]);
		AddCrossingRoute(Crossing.BranchB, Crossing.BranchA, BranchCrossingNodes[c]);
	}

	if (!BranchSplines.IsEmpty() && BranchNodeIndices[0].Y > 0)
	{
		// Explore: the lap as the base route, free choice at the branch; counts all paths.
		// ponytail: in today's network (lap plus side paths from it) the route logic suffices for this; crossings
		// off the lap would need their own choice of exit
		FWLRoute Free;
		Free.Name = TEXT("Erkunden");
		Free.Lap = Ring.Lap;
		Free.bFree = true;
		Routes.Add(Free);
	}
	TArray<int32> AllEdges;
	for (int32 i = 0; i < Network.Edges.Num(); ++i)
	{
		AllEdges.Add(i);
	}

	// A rebuild (detail change) must not reset the running route
	SetActiveRoute(Routes.IsValidIndex(Previous) ? Previous : 0);

	FString Line;
	for (FWLRoute& Route : Routes)
	{
		const TArray<int32>& Counted = Route.bFree ? AllEdges : Route.Lap;
		Route.LengthM = Network.RouteLengthM(Counted) * Route.Laps;
		Route.ElevationM = ElevationGainM(Counted) * Route.Laps;
		const FString LapText = Route.Laps > 1 ? FString::Printf(TEXT(", %d laps"), Route.Laps) : FString();
		Line += FString::Printf(TEXT("%s%s %.1f km/%.0f m elev, feeder %.1f km%s"), Line.IsEmpty() ? TEXT("") : TEXT("; "),
			*Route.Name, Route.LengthM / 1000.f, Route.ElevationM, Network.RouteLengthM(Route.LeadIn) / 1000.f, *LapText);
	}
	UE_LOG(LogTemp, Display, TEXT("WL routes: %s"), *Line);
}

void AWLRoad::SetActiveRoute(int32 Index)
{
	if (!Routes.IsValidIndex(Index))
	{
		return;
	}
	ActiveRoute = Index;
	DefaultRoute = Routes[Index].Lap;
	LeadInRoute = Routes[Index].LeadIn;
}

float AWLRoad::ElevationGainM(const TArray<int32>& Edges) const
{
	float Gain = 0.f;
	for (const int32 Edge : Edges)
	{
		if (!EdgePaths.IsValidIndex(Edge) || !EdgePaths[Edge].Spline)
		{
			continue;
		}
		const FWLRoadEdgePath& Path = EdgePaths[Edge];
		const int32 Steps = FMath::Max(1, FMath::CeilToInt((Path.EndCm - Path.StartCm) / 1000.f));
		float LastZ = Path.Spline->GetLocationAtDistanceAlongSpline(Path.StartCm, ESplineCoordinateSpace::Local).Z;
		for (int32 i = 1; i <= Steps; ++i)
		{
			const float Z = Path.Spline->GetLocationAtDistanceAlongSpline(
				FMath::Lerp(Path.StartCm, Path.EndCm, float(i) / Steps), ESplineCoordinateSpace::Local).Z;
			Gain += FMath::Max(Z - LastZ, 0.f);
			LastZ = Z;
		}
	}
	return Gain / 100.f;
}

float AWLRoad::GetEdgeLengthCm(int32 Index) const
{
	return EdgePaths.IsValidIndex(Index) ? EdgePaths[Index].EndCm - EdgePaths[Index].StartCm : 0.f;
}

// 23.9: the zones are drawn as ribbons over the main spline, so the surface comes from the same fraction
WLPhysics::ESurface AWLRoad::SurfaceAt(int32 Edge, float EdgeDistanceCm, const FString& MapName) const
{
	if (!EdgePaths.IsValidIndex(Edge))
	{
		return WLPhysics::ESurface::Asphalt;
	}
	const FWLRoadEdgePath& Path = EdgePaths[Edge];
	const float Length = Spline ? Spline->GetSplineLength() : 0.f;
	if (Length <= 0.f || Path.Spline != Spline.Get())
	{
		return Path.Surface; // side path: its own ground
	}
	return WLSoftGround::SurfaceAt(MapName, Path.Surface, (Path.StartCm + EdgeDistanceCm) / Length);
}

float AWLRoad::GetBranchSide(int32 IncomingEdge, int32 BranchEdge) const
{
	if (!EdgePaths.IsValidIndex(IncomingEdge) || !EdgePaths.IsValidIndex(BranchEdge))
	{
		return 1.f;
	}
	const FWLRoadEdgePath& In = EdgePaths[IncomingEdge];
	const FWLRoadEdgePath& Branch = EdgePaths[BranchEdge];
	if (!In.Spline || !Branch.Spline)
	{
		return 1.f;
	}
	const FVector Right = In.Spline->GetRightVectorAtDistanceAlongSpline(In.EndCm, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	const FVector Dir = Branch.Spline->GetTangentAtDistanceAlongSpline(Branch.StartCm, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	return FVector::DotProduct(Dir, Right) >= 0.f ? 1.f : -1.f;
}

void AWLRoad::LocateOnDefaultRoute(float RouteCm, int32& OutEdge, float& OutAlongCm) const
{
	LocateOnRoute(DefaultRoute, RouteCm, OutEdge, OutAlongCm);
}

void AWLRoad::LocateOnLap(float LapCm, int32& OutEdge, float& OutAlongCm) const
{
	LocateOnRoute(Routes.IsValidIndex(0) ? Routes[0].Lap : DefaultRoute, LapCm, OutEdge, OutAlongCm);
}

void AWLRoad::LocateOnCourse(float CourseCm, int32& OutEdge, float& OutAlongCm) const
{
	// The course starts on the lead-in; only a lap course wraps at its end, a point-to-point course stops there
	CourseCm = FMath::Max(CourseCm, 0.f);
	const float LeadCm = GetLeadInLengthM() * 100.f;
	if (CourseCm < LeadCm)
	{
		LocateOnRoute(LeadInRoute, CourseCm, OutEdge, OutAlongCm);
		return;
	}
	float LapCm = CourseCm - LeadCm;
	if (Routes.IsValidIndex(ActiveRoute) && Routes[ActiveRoute].bPointToPoint)
	{
		LapCm = FMath::Clamp(LapCm, 0.f, FMath::Max(GetRouteLengthM() * 100.f - 1.f, 0.f));
	}
	LocateOnRoute(DefaultRoute, LapCm, OutEdge, OutAlongCm);
}

void AWLRoad::LocateOnRoute(const TArray<int32>& Route, float RouteCm, int32& OutEdge, float& OutAlongCm) const
{
	OutEdge = INDEX_NONE;
	OutAlongCm = 0.f;
	const float Total = Network.RouteLengthM(Route) * 100.f;
	if (Total <= 0.f)
	{
		return;
	}
	RouteCm = FMath::Fmod(FMath::Fmod(RouteCm, Total) + Total, Total);
	for (const int32 Edge : Route)
	{
		const float EdgeLength = GetEdgeLengthCm(Edge);
		if (RouteCm <= EdgeLength)
		{
			OutEdge = Edge;
			OutAlongCm = RouteCm;
			return;
		}
		RouteCm -= EdgeLength;
	}
}

bool AWLRoad::NearBranch(const FVector& Location, float RadiusCm, int32 ExcludeBranch, float ExcludeRadiusCm) const
{
	const FVector2D P(Location);
	for (int32 b = 0; b < BranchSampleRanges.Num(); ++b)
	{
		// The road the decor is placed along only matters here where it crosses itself (the ring gate)
		const float Radius = b == ExcludeBranch ? ExcludeRadiusCm : RadiusCm;
		if (Radius <= 0.f)
		{
			continue;
		}
		const FIntPoint Range = BranchSampleRanges[b];
		for (int32 i = Range.X; i < Range.X + Range.Y; ++i)
		{
			if (FVector2D::DistSquared(P, FVector2D(BranchSamples[i])) < Radius * Radius)
			{
				return true;
			}
		}
	}
	return false;
}

UStaticMeshComponent* AWLRoad::AddBox(const FVector& Location, const FRotator& Rotation, const FVector& SizeM, const FLinearColor& Color)
{
	return AddBox(Location, Rotation, SizeM, ColorMaterial(Color));
}

UStaticMeshComponent* AWLRoad::AddBox(const FVector& Location, const FRotator& Rotation, const FVector& SizeM, UMaterialInterface* Material)
{
	UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Box->SetStaticMesh(CubeMesh);
	Box->SetMaterial(0, Material);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetupAttachment(RootComponent);
	Box->SetRelativeLocationAndRotation(Location, Rotation);
	Box->SetRelativeScale3D(SizeM); // the cube is 1 m in size
	if (SizeM.GetMax() < 3.f)
	{
		Box->SetCullDistance(25000.f); // posts, drains, patches: no longer visible from 250 m
	}
	Box->RegisterComponent();
	return Box;
}

UInstancedStaticMeshComponent* AWLRoad::AddCubeLayer(UMaterialInterface* Material, float CullMeters)
{
	if (!CubeMesh || !Material)
	{
		return nullptr;
	}
	UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	Comp->SetStaticMesh(CubeMesh);
	Comp->SetMaterial(0, Material);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetCastShadow(true);
	Comp->SetCullDistances(0, int32(CullMeters * 100.f));
	Comp->SetupAttachment(RootComponent);
	Comp->RegisterComponent();
	return Comp;
}

bool AWLRoad::AddManhole(float DistanceCm)
{
	if (!DrainMesh || IsInBridge(DistanceCm))
	{
		return false;
	}
	const FRotator Along = Spline->GetRotationAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local);
	const FRotator Lie(Along.Pitch, Along.Yaw, 0.f);
	const FVector At = Spline->GetLocationAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local)
		+ Spline->GetRightVectorAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local) * RoadWidthM * 25.f
		+ Lie.RotateVector(FVector(0.f, 0.f, 0.5f - DrainMesh->GetBoundingBox().Max.Z));
	Structures.FindOrAdd(DrainMesh).Add(FTransform(Lie, At));
	return true;
}

void AWLRoad::AddRoadMarkings(float EndCm)
{
	if (bStation)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const FString MapName = GetWorld() ? GetWorld()->GetMapName() : FString();
	auto OnAsphalt = [&](float D)
	{
		return D >= 0.f && D < EndCm && !IsInBridge(D)
			&& WLSoftGround::SurfaceAt(MapName, WLPhysics::ESurface::Asphalt, D / Length) == WLPhysics::ESurface::Asphalt;
	};
	int32 Teeth = 0, Bikes = 0, Words = 0;

	// Paint: thin cubes whose top face draws the shape (M_RoadPaint, Shape 0 triangle, 1 bike); one instanced
	// component per shape. Top 8 mm above the surface, like the seam
	if (UMaterialInterface* Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_RoadPaint.M_RoadPaint")))
	{
		auto PaintLayer = [&](float Shape)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Paint, this);
			Material->SetScalarParameterValue(TEXT("Shape"), Shape);
			UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(CubeMesh);
			Comp->SetMaterial(0, Material);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetCullDistances(0, 20000);
			Comp->SetupAttachment(RootComponent);
			Comp->RegisterComponent();
			return Comp;
		};

		// Give-way teeth across the lane that leads from a paved side path onto the lap, where the path has just
		// left the lap's asphalt: the first step along the path whose centre lies a full road width plus 1 m off
		// the lap. An estimate from the joining angle put them on the shared asphalt of shallow forks
		if (!bBranchTrail && !BranchSplines.IsEmpty())
		{
			UInstancedStaticMeshComponent* TeethLayer = PaintLayer(0.f);
			for (int32 b = 0; b < BranchSplines.Num(); ++b)
			{
				const USplineComponent* Path = BranchSplines[b];
				const float PathLength = Path->GetSplineLength();
				for (const bool bStart : { true, false })
				{
					float S = -1.f;
					for (float Out = 300.f; Out < FMath::Min(8000.f, PathLength * 0.5f); Out += 100.f)
					{
						const float Try = bStart ? Out : PathLength - Out;
						const FVector At = Path->GetLocationAtDistanceAlongSpline(Try, ESplineCoordinateSpace::World);
						if (FVector::Dist2D(At, Spline->FindLocationClosestToWorldLocation(At, ESplineCoordinateSpace::World))
							>= RoadWidthM * 100.f + 100.f)
						{
							S = Try;
							break;
						}
					}
					if (S < 0.f)
					{
						continue;
					}
					const FQuat Frame = Path->GetQuaternionAtDistanceAlongSpline(S, ESplineCoordinateSpace::Local);
					const FVector Center = Path->GetLocationAtDistanceAlongSpline(S, ESplineCoordinateSpace::Local);
					// Traffic towards the lap: against the path's direction at its start (its left lane), with it at
					// its end (right lane); the apex points at the drivers coming out
					const float Lane = bStart ? -1.f : 1.f;
					// The cube's top face has U along its X and V along its Y; the apex (V = 0) turned towards them
					const FQuat Turn(FVector::UpVector, bStart ? HALF_PI : -HALF_PI);
					for (float Across = 45.f; Across + 22.f < RoadWidthM * 50.f - 20.f; Across += 60.f)
					{
						TeethLayer->AddInstance(FTransform(Frame * Turn, Center + Frame.RotateVector(FVector(0.f, Lane * Across, 0.6f)),
							FVector(0.45f, 0.6f, 0.004f))); // turned: X is the base across the lane, Y the length
						++Teeth;
					}
				}
			}
		}

		// Bike pictograms in the middle of the right lane in the city (the kerb side is parked full), every
		// 150-300 m; not at a cross street, not on a manhole cover (the city lays one every 60 m from 20 m on, in
		// the same line) and not within 15 m of a side path's mouth, whose asphalt lies 2 cm over the lap there
		if (bSidewalks)
		{
			TArray<float> Mouths;
			for (const FIntPoint& Ends : BranchNodeIndices)
			{
				for (const int32 Point : { Ends.X, Ends.Y })
				{
					if (Point >= 0 && Point < Spline->GetNumberOfSplinePoints())
					{
						Mouths.Add(Spline->GetDistanceAlongSplineAtSplinePoint(Point));
					}
				}
			}
			UInstancedStaticMeshComponent* BikeLayer = PaintLayer(1.f);
			FRandomStream Rng(Seed * 227 + 43);
			for (float D = Rng.FRandRange(3000.f, 15000.f); D < EndCm; D += Rng.FRandRange(15000.f, 30000.f))
			{
				const float ToCover = FMath::Abs(FMath::Fmod(D - 2000.f + 3000.f, 6000.f) - 3000.f);
				const bool bOnCover = DrainMesh && ToCover < 150.f;
				const bool bAtMouth = Mouths.ContainsByPredicate([D](float Mouth) { return FMath::Abs(D - Mouth) < 1500.f; });
				if (!OnAsphalt(D) || IsAtCrossStreet(D, 1500.f) || bOnCover || bAtMouth)
				{
					continue;
				}
				const FQuat Frame = Spline->GetQuaternionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
				const FVector Center = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
				// Turned a quarter so the bike stands upright for the rider coming up: wheels left and right, its
				// top away from him; 1.2 m wide, stretched to 2 m along the road
				BikeLayer->AddInstance(FTransform(Frame * FQuat(FVector::UpVector, HALF_PI),
					Center + Frame.RotateVector(FVector(0.f, RoadWidthM * 25.f, 0.6f)), FVector(1.2f, 2.f, 0.004f)));
				++Bikes;
			}
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("WL road markings: M_RoadPaint missing, no give-way teeth or bike pictograms"));
	}

	// Chalk on the climbs: the distance to the top at 1 km and 500 m, cheers every 150-300 m between. Laid flat,
	// the letters' top away from the rider, so they read upright on the way up
	// ponytail: the engine's default text material is unlit and stays white at night; a lit chalk material if it glares
	static const TCHAR* const Cheers[] = { TEXT("ALLEZ"), TEXT("HOP HOP"), TEXT("VAI"), TEXT("GO GO"), TEXT("ALLEZ ALLEZ") };
	FRandomStream Rng(Seed * 229 + 47);
	auto Chalk = [&](float D, const FString& Word, float Lateral)
	{
		if (!OnAsphalt(D))
		{
			return;
		}
		const FQuat Frame = Spline->GetQuaternionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
		Text->SetText(FText::FromString(Word));
		Text->SetWorldSize(90.f);
		// The word stays on the asphalt: "ALLEZ ALLEZ" is some 5 m wide and would hang over the verge at the side
		const float Room = FMath::Max(0.f, RoadWidthM * 50.f - 30.f - Text->GetTextLocalSize().Y * 0.5f);
		Lateral = FMath::Clamp(Lateral, -Room, Room);
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextCenter);
		Text->SetTextRenderColor(FColor(235, 235, 225));
		Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Text->SetCastShadow(false);
		Text->SetCullDistance(15000.f);
		Text->SetupAttachment(RootComponent);
		// The text faces its local +X and reads along +Y: face up, read across the road from left to right
		const FMatrix Axes = FRotationMatrix::MakeFromXZ(Frame.GetUpVector(), Frame.GetForwardVector());
		Text->SetRelativeLocationAndRotation(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Frame.RotateVector(FVector(0.f, Lateral, 1.2f)), Axes.Rotator());
		// Stretched 2.5 times along the road like real road lettering, which the flat view squashes otherwise
		Text->SetRelativeScale3D(FVector(1.f, 1.f, 2.5f));
		Text->RegisterComponent();
		++Words;
	};
	for (const FWLSegmentDef& Segment : Segments)
	{
		if (Segment.Kind != EWLSegmentKind::Climb || Segment.EndFraction <= Segment.StartFraction)
		{
			continue;
		}
		const float From = Segment.StartFraction * Length;
		const float Top = Segment.EndFraction * Length;
		const float Lane = RoadWidthM * 25.f; // middle of the right lane
		if (Top - 100000.f > From)
		{
			Chalk(Top - 100000.f, TEXT("1 KM"), Lane);
		}
		if (Top - 50000.f > From)
		{
			Chalk(Top - 50000.f, TEXT("500 M"), Lane);
		}
		for (float D = From + Rng.FRandRange(5000.f, 15000.f); D < Top - 6000.f; D += Rng.FRandRange(15000.f, 30000.f))
		{
			const FString Word = Cheers[Rng.RandRange(0, UE_ARRAY_COUNT(Cheers) - 1)];
			const float Lateral = Rng.FRandRange(-1.f, 1.f) * RoadWidthM * 25.f;
			// Not on top of a distance mark
			if (FMath::Abs(D - (Top - 100000.f)) > 4000.f && FMath::Abs(D - (Top - 50000.f)) > 4000.f)
			{
				Chalk(D, Word, Lateral);
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL road markings: %d give-way teeth, %d bike pictogram(s), %d chalk word(s)"), Teeth, Bikes, Words);
}

void AWLRoad::AddStartGate()
{
	const FVector Start = Spline->GetLocationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local);
	const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local);
	const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local);
	const float HalfSpan = (RoadWidthM * 0.5f + 1.f) * 100.f;
	for (const float Side : { -1.f, 1.f })
	{
		AddBox(Start + Right * HalfSpan * Side + FVector(0.f, 0.f, 300.f), Rot, FVector(0.8f, 0.8f, 6.f), GateColor);
	}
	AddBox(Start + FVector(0.f, 0.f, 600.f), Rot, FVector(0.6f, RoadWidthM + 2.8f, 1.6f), GateColor);
	AddBox(Start + FVector(0.f, 0.f, 600.f), Rot, FVector(0.7f, RoadWidthM, 0.5f), FLinearColor(0.9f, 0.9f, 0.9f));
}

void AWLRoad::AddSegmentGates()
{
	const float LapCm = GetLapLengthCm();
	if (LapCm <= 0.f)
	{
		return;
	}
	for (const FWLSegmentDef& Segment : Segments)
	{
		// The lap begins and ends at the start gate; separate arches exist only for sprint and KOM
		if (Segment.Kind == EWLSegmentKind::Lap || Segment.EndFraction <= Segment.StartFraction)
		{
			continue;
		}
		for (const float Fraction : { Segment.StartFraction, Segment.EndFraction })
		{
			// 60.2: on an out and back lap the second half is the same road from the other side; an arch there
			// would stand inside the one at 1 - Fraction and cross it
			if (Fraction > 0.001f && Fraction < 0.999f && Fraction <= GeometryEndFraction)
			{
				AddLapGate(Fraction * LapCm, Segment.Color());
			}
		}
	}
}

void AWLRoad::AddLapGate(float LapCm, const FLinearColor& Color)
{
	int32 Edge;
	float Along;
	LocateOnLap(LapCm, Edge, Along);
	if (!EdgePaths.IsValidIndex(Edge) || !EdgePaths[Edge].Spline)
	{
		return;
	}
	const FWLRoadEdgePath& Path = EdgePaths[Edge];
	const float D = Path.StartCm + Along;
	const FVector At = Path.Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FVector Right = Path.Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FRotator Rot = Path.Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	for (const float Side : { -1.f, 1.f })
	{
		AddBox(At + Right * (RoadWidthM * 0.5f + 1.f) * 100.f * Side + FVector(0.f, 0.f, 300.f), Rot, FVector(0.8f, 0.8f, 6.f), Color);
	}
	AddBox(At + FVector(0.f, 0.f, 600.f), Rot, FVector(0.6f, RoadWidthM + 2.8f, 1.6f), Color);
	AddBox(At + FVector(0.f, 0.f, 600.f), Rot, FVector(0.7f, RoadWidthM, 0.5f), FLinearColor(0.95f, 0.95f, 0.95f));
}

void AWLRoad::AddPowerUpGates()
{
	const float LapCm = GetLapLengthCm();
	if (LapCm <= 0.f)
	{
		return;
	}
	const TArray<float>& Fractions = WLPowerUp::GateFractions();
	for (int32 i = 0; i < Fractions.Num(); ++i)
	{
		// 60.2: on an out and back lap 0.6 and 0.8 stand where 0.4 and 0.2 do, mirrored and in another colour
		if (Fractions[i] <= GeometryEndFraction)
		{
			AddLapGate(Fractions[i] * LapCm, WLPowerUp::Color(WLPowerUp::ForGate(i)));
		}
	}
}

UMaterialInterface* AWLRoad::ShoulderMaterial()
{
	// 43.4: a shoulder is ground, not paint. Each world takes the texture of its verge (setup_materials.py);
	// the city's shoulder lies under the sidewalk and the station keeps the deck plating, so they have none
	// and fall back to the plain gravel color.
	struct FShoulder { const TCHAR* Map; const TCHAR* Material; };
	static const FShoulder Shoulders[] = {
		{ TEXT("Desert"), TEXT("/Game/Materials/M_Shoulder_Sand") },
		{ TEXT("Ice"), TEXT("/Game/Materials/M_Shoulder_Snow") },
		{ TEXT("Villages"), TEXT("/Game/Materials/M_Shoulder_Grass") },
		{ TEXT("Coast"), TEXT("/Game/Materials/M_Shoulder_Coast") },
		{ TEXT("Alps"), TEXT("/Game/Materials/M_Shoulder_Alps") },
		{ TEXT("Stelvio"), TEXT("/Game/Materials/M_Shoulder_Alps") },
		{ TEXT("Sella"), TEXT("/Game/Materials/M_Shoulder_Sella") },
		{ TEXT("Jungle"), TEXT("/Game/Materials/M_Shoulder_Jungle") },
	};
	const FString MapName = GetWorld() ? GetWorld()->GetMapName() : FString();
	for (const FShoulder& Shoulder : Shoulders)
	{
		if (!MapName.Contains(Shoulder.Map))
		{
			continue;
		}
		if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, Shoulder.Material))
		{
			// 98.9: the material fades the ribbon's outer edge out by metres from the edge, measured in the cube's
			// UV across the ribbon; it needs the width both AddRibbon calls build (road plus 2 m on each side).
			// ponytail: fade and wobble stay the material's defaults; a per-world value once a world asks for one
			UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Material, this);
			Instance->SetScalarParameterValue(TEXT("ShoulderWidthM"), RoadWidthM + 4.f);
			return Instance;
		}
		// A missing material would leave a colored band, which looks like a bug. Say so.
		UE_LOG(LogTemp, Warning, TEXT("WL road: shoulder material %s missing, using a plain color"), Shoulder.Material);
		break;
	}
	return ColorMaterial(FLinearColor(0.15f, 0.12f, 0.08f), 0.95f);
}

UMaterialInterface* AWLRoad::TintedRoadMaterial(float Tint)
{
	// M_Road has a tint color over the asphalt texture; a MID only tints, the texture remains
	if (!RoadMaterial)
	{
		return ColorMaterial(RoadColor * (Tint / 0.42f)); // 0.42 = default tint of M_Road (setup_materials.py)
	}
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(RoadMaterial, this);
	Material->SetVectorParameterValue(TEXT("Tint"), FLinearColor(Tint, Tint, Tint));
	return Material;
}

UMaterialInterface* AWLRoad::WaterSurface(bool bSea)
{
	// ponytail: sea color fixed to the Mediterranean, parameters only once a second world with a sea should look different
	const FLinearColor SeaScattering(0.01f, 0.05f, 0.07f);
	if (!WaterMaterial)
	{
		return ColorMaterial(bSea ? SeaScattering * 3.f : RiverColor, 0.05f);
	}
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(WaterMaterial, this);
	if (bSea)
	{
		// Clear and deep blue (turquoise at the beach, uniform from ~20 m depth: the landscape ground shows coarse triangles there),
		// long waves with drift, wider foam edge at the beach
		Material->SetVectorParameterValue(TEXT("Scattering"), SeaScattering);
		Material->SetVectorParameterValue(TEXT("Absorption"), FLinearColor(0.5f, 0.15f, 0.09f));
		Material->SetVectorParameterValue(TEXT("Flow"), FLinearColor(-0.4f, 0.1f, 0.f));
		Material->SetScalarParameterValue(TEXT("WaveScale"), 2.f);
		Material->SetScalarParameterValue(TEXT("FoamDepthM"), 0.8f);
		return Material;
	}
	// River and stream: short, flat waves
	Material->SetVectorParameterValue(TEXT("Scattering"), RiverColor);
	Material->SetVectorParameterValue(TEXT("Absorption"), RiverAbsorption);
	Material->SetScalarParameterValue(TEXT("WaveScale"), 0.3f);
	Material->SetScalarParameterValue(TEXT("WaveStrength"), 0.6f);
	return Material;
}

bool AWLRoad::IsInCrossing(const FVector& Location, float HalfSize) const
{
	if (!bRiverCrossing)
	{
		return false;
	}
	const FVector2D Rel = FVector2D(Location) - FVector2D(CrossingCenter);
	const FVector2D Dir = FVector2D(CrossingDir);
	const float Across = FMath::Abs(FVector2D::DotProduct(Rel, FVector2D(-Dir.Y, Dir.X)));
	return Across < RiverCrossingWidthM * 50.f + HalfSize && FMath::Abs(FVector2D::DotProduct(Rel, Dir)) < StreamHalfCm + 1500.f;
}

bool AWLRoad::IsInBridge(float DistanceCm, float MarginCm) const
{
	// 60.2: the way back passes the bridge at Length - d, so both distances fold onto the way up
	return bRiverCrossing
		&& FMath::Abs(MirrorToAscent(DistanceCm) - MirrorToAscent(RiverCrossingFraction * Spline->GetSplineLength()))
			< BridgeHalfCm() + MarginCm;
}

bool AWLRoad::NeedsGuardRail(float DistanceCm, float Side) const
{
	// At the river and wherever the terrain 40 m to the side of the road is more than 2 m lower
	const float Length = Spline->GetSplineLength();
	const FVector P = Spline->GetLocationAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local);
	const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local) * Side;
	const bool bRiverSide = RiverWidthM > 0.f && Side * RiverOffsetM > 0.f
		&& DistanceCm >= RiverStartFraction * Length && DistanceCm <= RiverEndFraction * Length;
	// An oasis basin is a wide, shallow bowl, not a drop: a rail there would hide the water from the road
	const FVector2D Sample(P + Right * (RoadWidthM * 0.5f + 40.f) * 100.f);
	for (const FOasis& Oasis : OasisSpots)
	{
		if (FVector2D::DistSquared(Sample, Oasis.Center) < FMath::Square(Oasis.RadiusCm))
		{
			return false;
		}
	}
	bool bDrops = bRiverSide || P.Z - TerrainHeight(Sample) > 200.f;
	// 60.6: on a pass with hairpins the ground 40 m to the side falls away on both sides of the road, because
	// the shelf of the next switchback lies below — the mountain side got a rail as well. The inside of a
	// tight turn wraps round the spur below the leg above, where a rail would stand against the slope, so the
	// turn tells which side keeps its rail (WLGuardRailOnSide). The winding is summed in 5 m steps: on a
	// hairpin the road comes back on itself, and one cross of the two ends alone flips its sign there
	if (bDrops && ShapePoints.Num() >= 3)
	{
		const FVector Ahead = Spline->GetDirectionAtDistanceAlongSpline(
			FMath::Min(DistanceCm + 2500.f, Length), ESplineCoordinateSpace::Local);
		const FVector Behind = Spline->GetDirectionAtDistanceAlongSpline(
			FMath::Max(DistanceCm - 2500.f, 0.f), ESplineCoordinateSpace::Local);
		float Winding = 0.f;
		for (float D = DistanceCm - 2500.f; D < DistanceCm + 2500.f; D += 500.f)
		{
			const FVector From = Spline->GetDirectionAtDistanceAlongSpline(
				FMath::Clamp(D, 0.f, Length), ESplineCoordinateSpace::Local);
			const FVector To = Spline->GetDirectionAtDistanceAlongSpline(
				FMath::Clamp(D + 500.f, 0.f, Length), ESplineCoordinateSpace::Local);
			Winding += FVector::CrossProduct(From, To).Z;
		}
		bDrops = WLGuardRailOnSide(FVector::DotProduct(Behind, Ahead), Winding, Side);
	}
	return bDrops
		&& !IsInTunnel(DistanceCm) && !IsInBridge(DistanceCm) && !InPordoiWorks(DistanceCm)
		&& !NearBranch(P + Right * (RoadWidthM * 0.5f + 0.9f) * 100.f, RoadWidthM * 50.f + 500.f);
}

bool AWLRoad::IsInTunnel(float DistanceCm) const
{
	return bTunnel
		&& FMath::Abs(MirrorToAscent(DistanceCm) - MirrorToAscent(TunnelFraction * Spline->GetSplineLength()))
			< TunnelLengthM * 50.f + 1000.f;
}

void AWLRoad::AddGuardRail(float StartFraction, float EndFraction, float Side)
{
	const float Length = Spline->GetSplineLength();
	const float Lateral = Side * (RoadWidthM * 0.5f + 0.9f);
	UMaterialInterface* Steel = ColorMaterial(FLinearColor(0.55f, 0.56f, 0.58f), 0.5f);
	AddRibbon(0.08f, 0.3f, 0.75f, Steel, 10.f, false, Lateral, StartFraction, EndFraction);
	UInstancedStaticMeshComponent* Posts = AddCubeLayer(Steel, 250.f); // 92.9: one component, not one per post
	for (float D = StartFraction * Length; D < EndFraction * Length; D += 800.f)
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		if (Posts)
		{
			Posts->AddInstance(FTransform(Rot, P + R * Lateral * 100.f + FVector(0.f, 0.f, 35.f),
				FVector(0.09f, 0.09f, 0.8f)));
		}
	}
}

void AWLRoad::AddBridge()
{
	const float Length = Spline->GetSplineLength();
	// 60.2: on an out and back course the bridge stands where the rider crosses the stream, on the way up
	const float Center = MirrorToAscent(RiverCrossingFraction * Length);
	const float Half = BridgeHalfCm();
	const float F0 = (Center - Half) / Length, F1 = (Center + Half) / Length;
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.45f, 0.44f, 0.41f));
	UMaterialInterface* Steel = ColorMaterial(FLinearColor(0.55f, 0.56f, 0.58f), 0.5f);
	for (const float Side : { -1.f, 1.f })
	{
		// Beam directly under the roadway (bottom edge -0.2 m) up to just above the water, railing above it
		AddRibbon(0.5f, 0.8f, -0.2f, Concrete, 10.f, false, Side * (RoadWidthM * 0.5f + 0.2f), F0, F1);
		AddRibbon(0.08f, 0.12f, 1.05f, Steel, 10.f, false, Side * (RoadWidthM * 0.5f + 0.45f), F0, F1);
		for (float D = Center - Half; D <= Center + Half; D += 300.f)
		{
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			AddBox(P + R * Side * (RoadWidthM * 0.5f + 0.45f) * 100.f + FVector(0.f, 0.f, 50.f),
				Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local), FVector(0.09f, 0.09f, 1.f), Steel);
		}
	}
	for (const float At : { Center - Half, Center + Half })
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			AddBox(P + R * Side * (RoadWidthM * 0.5f + 0.45f) * 100.f + FVector(0.f, 0.f, -110.f), Rot,
				FVector(1.f, 1.6f, 1.8f), Concrete); // top edge under the roadway
		}
	}

	// Watercourse: straight run across the road, water 1.2 m below the roadway. Behind the bed it drops 4 m
	// over 10 m and thus ends below the terrain, no matter whether the bank there is higher or lower.
	USplineComponent* Stream = NewObject<USplineComponent>(this, NAME_None, RF_Transient);
	Stream->SetMobility(EComponentMobility::Movable);
	Stream->SetupAttachment(RootComponent);
	Stream->RegisterComponent();
	Stream->ClearSplinePoints(false);
	const FVector Dir = CrossingDir * StreamHalfCm;
	const FVector Out = CrossingDir * 1000.f - FVector(0.f, 0.f, 400.f);
	const FVector Back = -CrossingDir * 1000.f - FVector(0.f, 0.f, 400.f);
	for (const FVector& P : { CrossingCenter - Dir + Back, CrossingCenter - Dir, CrossingCenter + Dir, CrossingCenter + Dir + Out })
	{
		Stream->AddSplinePoint(P, ESplineCoordinateSpace::Local, false);
	}
	for (int32 i = 0; i < Stream->GetNumberOfSplinePoints(); ++i)
	{
		Stream->SetSplinePointType(i, ESplinePointType::Linear, false); // no overshoot across the bed
	}
	Stream->UpdateSpline();
	AddRibbon(RiverCrossingWidthM, 0.04f, -1.2f, WaterSurface(), 10.f, false, 0.f, 0.f, 1.f, Stream);
	Stream->DestroyComponent();
}

void AWLRoad::AddRuins()
{
	const float D = RuinsFraction * Spline->GetSplineLength();
	const FVector Road = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FRotator Rot = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D().Rotation();
	TArray<FTransform>& Blocks = Structures.FindOrAdd(RuinMesh);
	FRandomStream Rng(Seed * 13 + 5);
	// X in m away from the road center, Y along the road
	auto At = [&](float X, float Y) { return Road + Rot.RotateVector(FVector(X, Y, 0.f) * 100.f); };
	auto Ground = [&](float X, float Y) { return TerrainHeight(FVector2D(At(X, Y))); };
	// Cuboid with bottom edge BottomZ (cm), size in m
	auto Block = [&](float X, float Y, float BottomZ, const FVector& SizeM, float Yaw = 0.f)
	{
		Blocks.Add(FTransform(FRotator(0.f, Rot.Yaw + Yaw, 0.f), At(X, Y) * FVector(1.f, 1.f, 0.f) + FVector(0.f, 0.f, BottomZ + SizeM.Z * 50.f), SizeM));
	};
	auto Keep = [&](float X, float Y, float RadiusM) { const FVector P = At(X, Y); KeepOut.Add(FVector(P.X, P.Y, RadiusM * 100.f)); };

	// Old stone bridge over the river; without a river there the temple keeps its usual distance to the road
	const float BridgeEnd = AddRiverBridge(D, RuinMesh);
	const float Front = BridgeEnd > 0.f ? BridgeEnd : RoadWidthM * 0.5f + 6.f;

	// Stepped pyramid (24 m base, 5 steps of 2.4 m each, shrine on top), starting 1 m below the lowest terrain point
	// so that nothing floats on the slope. Stairs on the road side. Center 20 m behind Front: the scattered
	// blocks too (up to 20 m around the center) stay behind the bridge or the road edge.
	// ponytail: ruin made of textured cuboids instead of modeled ruin assets (no CC0 kit found); replace
	// once one is available (Fab/Megascans after a decision on the Epic account)
	const float Center = Front + 20.f;
	float Base = Ground(Center, 0.f);
	for (const float Dx : { -12.f, 12.f })
	{
		for (const float Dy : { -12.f, 12.f })
		{
			Base = FMath::Min(Base, Ground(Center + Dx, Dy));
		}
	}
	Base -= 100.f;
	for (int32 i = 0; i < 5; ++i)
	{
		const float Size = 24.f - 4.f * i;
		Block(Center, 0.f, Base + i * 240.f, FVector(Size, Size, 2.4f));
	}
	Block(Center, 0.f, Base + 1200.f, FVector(6.f, 6.f, 3.5f));
	for (int32 k = 0; k < 24; ++k) // steps of 50 cm each from 13 m before the center to 3 m before it, each reaching down to the ground
	{
		const float X0 = Center - 13.f + k * (10.f / 24.f);
		Block((X0 + Center - 3.f) * 0.5f, 0.f, Base, FVector(Center - 3.f - X0, 5.f, (k + 1) * 0.5f));
	}
	// Column stumps in two rows next to the pyramid, remains of walls behind it, scattered blocks
	for (const float Side : { -1.f, 1.f })
	{
		for (float X = Center - 10.f; X <= Center + 10.f; X += 5.f)
		{
			Block(X, Side * 16.f, Ground(X, Side * 16.f) - 50.f, FVector(1.1f, 1.1f, Rng.FRandRange(1.5f, 4.5f)));
		}
	}
	for (const float Y : { -9.f, 0.f, 9.f })
	{
		Block(Center + 17.f, Y, Ground(Center + 17.f, Y) - 50.f, FVector(1.f, 6.f, Rng.FRandRange(1.f, 2.5f)));
	}
	for (int32 i = 0; i < 10; ++i)
	{
		const float Angle = Rng.FRandRange(0.f, UE_TWO_PI);
		const float R = Rng.FRandRange(14.f, 20.f);
		const float X = Center + R * FMath::Cos(Angle), Y = R * FMath::Sin(Angle);
		const float Size = Rng.FRandRange(0.8f, 1.5f);
		Block(X, Y, Ground(X, Y) - Size * 30.f, FVector(Size, Size * 1.4f, Size), Rng.FRandRange(0.f, 90.f));
	}
	Keep(Center, 0.f, 25.f);
	UE_LOG(LogTemp, Display, TEXT("WL ruins at %.1f km, %d stones%s"), D / 100000.f, Blocks.Num(), BridgeEnd > 0.f ? TEXT(", bridge over the river") : TEXT(""));
}

// Stone bridge over the river where it runs past the road at DistanceCm: deck 1.3 m above the roadway (water 40 cm
// below it), parapets, abutments at both ends and piers from the bed (1.5 m below the road or a deeper bank) up to
// under the deck. 43.2: the temple uses it over the river, the waterfall one stands 7 m in front of its rock wall.
float AWLRoad::AddRiverBridge(float DistanceCm, UStaticMesh* Mesh)
{
	if (!Mesh || RiverWidthM <= 0.f || !IsInRiver(DistanceCm, RiverOffsetM * 100.f, 0.f))
	{
		return 0.f;
	}
	const FVector Road = Spline->GetLocationAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local);
	const FRotator Rot = Spline->GetRightVectorAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local).GetSafeNormal2D().Rotation();
	TArray<FTransform>& Blocks = Structures.FindOrAdd(Mesh);
	// X in m away from the road center, Y along the road
	auto At = [&](float X, float Y) { return Road + Rot.RotateVector(FVector(X, Y, 0.f) * 100.f); };
	auto Ground = [&](float X, float Y) { return TerrainHeight(FVector2D(At(X, Y))); };
	auto Block = [&](float X, float Y, float BottomZ, const FVector& SizeM)
	{
		Blocks.Add(FTransform(FRotator(0.f, Rot.Yaw, 0.f), At(X, Y) * FVector(1.f, 1.f, 0.f) + FVector(0.f, 0.f, BottomZ + SizeM.Z * 50.f), SizeM));
	};
	const float Start = RoadWidthM * 0.5f + 2.f;
	const float End = RiverOffsetM + RiverWidthM * 0.5f + 4.f;
	const float Mid = (Start + End) * 0.5f;
	const float DeckBottom = Road.Z + 70.f;
	Block(Mid, 0.f, DeckBottom, FVector(End - Start, 2.6f, 0.6f));
	for (const float Side : { -1.f, 1.f })
	{
		Block(Mid, Side * 1.15f, DeckBottom + 60.f, FVector(End - Start, 0.3f, 0.5f));
	}
	for (const float X : { Start + 0.75f, End - 0.75f })
	{
		const float Bottom = FMath::Min(Ground(X, 0.f) - 50.f, DeckBottom - 10.f); // high bank: never a negative height
		Block(X, 0.f, Bottom, FVector(1.5f, 2.6f, (DeckBottom - Bottom) / 100.f));
	}
	for (float X = Start + 4.f; X < End - 2.f; X += 5.f)
	{
		const float Bottom = FMath::Min(FMath::Min(Road.Z - 300.f, Ground(X, 0.f) - 50.f), DeckBottom - 10.f);
		Block(X, 0.f, Bottom, FVector(1.2f, 1.8f, (DeckBottom - Bottom) / 100.f));
	}
	for (float X = Start; X <= End; X += 3.f)
	{
		KeepOut.Add(FVector(At(X, 0.f).X, At(X, 0.f).Y, 250.f)); // no plants on the deck
	}
	UE_LOG(LogTemp, Display, TEXT("WL stone bridge over the river at %.2f km"), DistanceCm / 100000.f);
	return End + 4.f;
}

// Desert oases (23.3): a pond and a ring of trees in a flat basin a little way off the road. The spots are
// searched before the landscape is baked, because TerrainHeight flattens the basin around them; side paths
// are already fixed by then, so the search keeps clear of them.
void AWLRoad::FindOasisSpots()
{
	OasisSpots.Reset();
	if (!bOases || OasisTrees.IsEmpty() || !Spline)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	for (int32 i = 0; i < OasisCount; ++i)
	{
		// Spread over the lap, alternating sides; a bridge, tunnel or side path there moves the oasis on
		float D = Length * (0.14f + 0.62f * i / FMath::Max(OasisCount - 1, 1));
		const float Side = i % 2 == 0 ? -1.f : 1.f;
		// Far enough out that the tree ring stays off the shoulder, still with the basin reaching the road
		const float OffsetCm = 5000.f + 600.f * i;
		FOasis Oasis;
		bool bPlaced = false;
		float Tested = D;
		for (int32 Try = 0; Try < 8; ++Try)
		{
			D = FMath::Fmod(D, Length);
			Tested = D;
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			Oasis.Center = FVector2D(P + Right * Side * OffsetCm);
			Oasis.RadiusCm = 6000.f;
			// Deep enough that the water shows over the shoulder from the road instead of hiding behind it
			Oasis.FlatCm = P.Z - 250.f;
			// The side path keeps its height from before the flattening, so it would hang over the basin
			if (!IsInTunnel(D) && !IsInBridge(D, 1500.f) && !NearBranch(FVector(Oasis.Center, 0.f), Oasis.RadiusCm + 3000.f))
			{
				bPlaced = true;
				break;
			}
			D += 2500.f;
		}
		if (!bPlaced)
		{
			// 92.9: the last candidate was refused too; taking it anyway flattened terrain under a bridge
			// or across a side path and put palms there
			UE_LOG(LogTemp, Warning, TEXT("WL oasis skipped at %.2f km: no clear spot"), Tested / 100000.f);
			continue;
		}
		OasisSpots.Add(Oasis);
		UE_LOG(LogTemp, Display, TEXT("WL oasis at %.2f km, %.0f m beside the road"), D / 100000.f, OffsetCm / 100.f);
	}
}

void AWLRoad::AddOases()
{
	FRandomStream Rng(Seed * 17 + 3);
	int32 Ponds = 0, Trees = 0;
	for (const FOasis& Oasis : OasisSpots)
	{
		// Water 15 cm above the flat ground: a slab in the same plane would flicker with the landscape, and
		// the raised surface still catches the sky from the road
		const float PondM = Oasis.RadiusCm / 100.f * 0.7f;
		AddBox(FVector(Oasis.Center, Oasis.FlatCm + 15.f), FRotator::ZeroRotator, FVector(PondM, PondM, 0.04f),
			WaterSurface())->SetCastShadow(false);
		++Ponds;
		// The slab is square, its corners reach Sqrt(2) times the half width; the palms stand outside that
		const float RingCm = PondM * 0.5f * FMath::Sqrt(2.f) * 100.f;
		const int32 Count = 5 + Rng.RandRange(0, 3);
		for (int32 t = 0; t < Count; ++t)
		{
			UStaticMesh* Tree = OasisTrees[t % OasisTrees.Num()];
			if (!Tree)
			{
				continue;
			}
			// Palms on the rim of the water, not out in the sand
			const float Angle = UE_TWO_PI * (t + Rng.FRand() * 0.6f) / Count;
			const float Radius = RingCm * (1.03f + Rng.FRand() * 0.2f);
			// Separate draws: the order of two calls inside one full expression is unspecified
			const float Yaw = Rng.FRand() * 360.f;
			const float Scale = 0.9f + Rng.FRand() * 0.5f;
			const FVector2D Spot = Oasis.Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
			Structures.FindOrAdd(Tree).Add(FTransform(FRotator(0.f, Yaw, 0.f),
				FVector(Spot.X, Spot.Y, TerrainHeight(Spot)), FVector(Scale)));
			++Trees;
		}
		// Nothing else in the pond: boulders and scrub would float on the water
		KeepOut.Add(FVector(Oasis.Center.X, Oasis.Center.Y, Oasis.RadiusCm * 0.8f));
	}
	UE_LOG(LogTemp, Display, TEXT("WL oases: %d ponds, %d trees"), Ponds, Trees);
}

void AWLRoad::AddWaterfall()
{
	// Rock face across the end of the river, in front of it the water falls onto the surface (40 cm below the road).
	// Fwd points back to the arriving rider: they see the waterfall from the front.
	const float D = RiverEndFraction * Spline->GetSplineLength();
	// 43.2: the old stone bridge crosses the river 7 m before the wall, so the road leads past the waterfall with
	// the bridge in front of it. The bridge needs the world's ruin mesh; without one the falls stands alone.
	AddRiverBridge(D - 700.f, RuinMesh);
	// A clearing between road and river around bridge and falls: the tree wall would hide both. The points sit at
	// 12 m and the scatter also keeps the mesh reach free, so the open bank is about 15 m wide and 45 m long.
	// Soft: ground cover stays there, otherwise the bank reads as mown lawn right at the card's main feature
	for (const float Along : { D - 4500.f, D - 3000.f, D - 1500.f, D })
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(Along, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(Along, ESplineCoordinateSpace::Local).GetSafeNormal2D() * 1200.f;
		SoftKeepOut.Add(FVector(P.X, P.Y, 600.f));
	}
	const FVector Fwd = -Spline->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	const FVector Water = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
		+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * RiverOffsetM * 100.f
		- FVector(0.f, 0.f, 40.f);
	const FBoxSphereBounds Bounds = WaterfallRock->GetBounds();
	const float Scale = (RiverWidthM + 6.f) * 50.f / FMath::Max(Bounds.BoxExtent.X, 1.f); // rock 3 m wider than the river on each side
	const FVector Scale3(Scale, Scale, Scale * 0.6f); // flatter: otherwise a 20 m high block stands at the river
	const float Height = Bounds.BoxExtent.Z * 2.f * Scale3.Z;
	// ponytail: orientation of the rock mesh (wall faces +Y, back side flat) assumed fixed; different mesh -> adjust rotation
	const FRotator Rot(0.f, Fwd.Rotation().Yaw - 90.f, 0.f);
	FVector Location = Water - Fwd * Bounds.BoxExtent.Y * Scale - Rot.RotateVector(Bounds.Origin * FVector(1.f, 1.f, 0.f)) * Scale;
	Location.Z = Water.Z - 200.f - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale3.Z; // bottom edge 2 m under water
	Structures.FindOrAdd(WaterfallRock).Add(FTransform(Rot, Location, Scale3));
	const FVector RockCenter = Water - Fwd * Bounds.BoxExtent.Y * Scale;
	KeepOut.Add(FVector(RockCenter.X, RockCenter.Y, FVector2D(Bounds.BoxExtent).Size() * Scale + 300.f));
	const float Visible = Height - 200.f; // without the 2 m under water
	if (WaterfallMaterial)
	{
		const float Fall = Visible * 0.85f;
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(WaterfallMaterial, this);
		Material->SetScalarParameterValue(TEXT("WidthM"), RiverWidthM * 0.5f); // streaks in meters over the surface
		Material->SetScalarParameterValue(TEXT("HeightM"), Fall / 100.f);
		AddBox(Water - Fwd * 50.f + FVector(0.f, 0.f, Fall * 0.5f), Fwd.Rotation(), FVector(0.1f, RiverWidthM * 0.5f, Fall / 100.f), Material)
			->SetCastShadow(false);
	}
	UE_LOG(LogTemp, Display, TEXT("WL waterfall at %.2f km, %.0f m high"), D / 100000.f, Visible / 100.f);
}

float AWLRoad::CrossStreetCm(int32 Index) const
{
	return (Index + 0.5f) / CrossStreets * CrossStreetsEndFraction * Spline->GetSplineLength();
}

bool AWLRoad::IsAtCrossStreet(float DistanceCm, float MarginCm) const
{
	for (int32 i = 0; i < CrossStreets; ++i)
	{
		if (FMath::Abs(DistanceCm - CrossStreetCm(i)) < RoadWidthM * 35.f + MarginCm)
		{
			return true;
		}
	}
	return false;
}

float AWLRoad::JunctionHalfCm(const FWLBranchCrossing& Crossing) const
{
	const float Half = RoadWidthM * 50.f;
	if (!BranchSplines.IsValidIndex(Crossing.BranchA) || !BranchSplines.IsValidIndex(Crossing.BranchB))
	{
		return Half;
	}
	// Farthest corner of the overlap along road A; exactly half the width at a right angle, correspondingly
	// further at a shallow angle. Capped above: below about 30° the area covers neither corners nor crosswalks (the
	// city crosses itself at around 44°). ponytail: the limit suffices for today's junctions
	const FVector2D TA = FVector2D(BranchSplines[Crossing.BranchA]->GetTangentAtSplinePoint(Crossing.PointA,
		ESplineCoordinateSpace::Local).GetSafeNormal2D());
	const FVector2D TB = FVector2D(BranchSplines[Crossing.BranchB]->GetTangentAtSplinePoint(Crossing.PointB,
		ESplineCoordinateSpace::Local).GetSafeNormal2D());
	float Sign = 1.f;
	return WLJunctionEdge(TA, TB, Half, 2500.f, Sign);
}

void AWLRoad::AddJunctionFurniture()
{
	// Junction in the cityscape: crosswalks on all four approaches, curb at the road edges, traffic lights at the
	// four corners. ponytail: square corners instead of a quarter circle, traffic lights without switching (as with the cross streets)
	if (BranchCrossings.IsEmpty())
	{
		return;
	}
	const float Half = RoadWidthM * 50.f;
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.8f, 0.8f, 0.8f), 0.6f);
	UMaterialInterface* Pole = ColorMaterial(FLinearColor(0.05f, 0.05f, 0.05f), 0.5f);
	UMaterialInterface* Kerb = ColorMaterial(FLinearColor(0.55f, 0.55f, 0.52f), 0.85f);
	UMaterialInterface* const Lamps[] = { ColorMaterial(FLinearColor(1.f, 0.03f, 0.02f), 0.3f),
		ColorMaterial(FLinearColor(1.f, 0.55f, 0.f), 0.3f), ColorMaterial(FLinearColor(0.05f, 1.f, 0.15f), 0.3f) };
	for (const FWLBranchCrossing& Crossing : BranchCrossings)
	{
		if (!BranchSplines.IsValidIndex(Crossing.BranchA) || !BranchSplines.IsValidIndex(Crossing.BranchB))
		{
			continue;
		}
		const float Edge = JunctionHalfCm(Crossing);
		const USplineComponent* First = BranchSplines[Crossing.BranchA];
		const float AtA = First->GetDistanceAlongSplineAtSplinePoint(Crossing.PointA);
		const float LengthA = First->GetSplineLength();
		const FVector Center = First->GetLocationAtSplinePoint(Crossing.PointA, ESplineCoordinateSpace::Local);
		const FVector Forward = First->GetTangentAtSplinePoint(Crossing.PointA, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector Right = First->GetRightVectorAtSplinePoint(Crossing.PointA, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Flat(0.f, First->GetRotationAtSplinePoint(Crossing.PointA, ESplineCoordinateSpace::Local).Yaw, 0.f);
		for (int32 Lane = 0; Lane < 2; ++Lane)
		{
			const bool bFirst = Lane == 0;
			const USplineComponent* Path = BranchSplines[bFirst ? Crossing.BranchA : Crossing.BranchB];
			const float At = Path->GetDistanceAlongSplineAtSplinePoint(bFirst ? Crossing.PointA : Crossing.PointB);
			const float Length = Path->GetSplineLength();
			// Crosswalk 3 m before the area and curb at the edges, both on both approaches
			for (const float Way : { -1.f, 1.f })
			{
				const float ZebraAt = At + Way * (Edge + 300.f);
				if (ZebraAt < 200.f || ZebraAt > Length - 200.f)
				{
					continue;
				}
				const FVector P = Path->GetLocationAtDistanceAlongSpline(ZebraAt, ESplineCoordinateSpace::Local);
				const FVector Across = Path->GetRightVectorAtDistanceAlongSpline(ZebraAt, ESplineCoordinateSpace::Local).GetSafeNormal2D();
				const FRotator ZebraRot = Path->GetRotationAtDistanceAlongSpline(ZebraAt, ESplineCoordinateSpace::Local);
				const int32 Stripes = FMath::FloorToInt(RoadWidthM) - 1; // 50 cm wide, 1 m grid, centered
				for (int32 k = 0; k < Stripes; ++k)
				{
					AddBox(P + Across * (k - (Stripes - 1) * 0.5f) * 100.f + FVector(0.f, 0.f, 2.f), ZebraRot,
						FVector(3.f, 0.5f, 0.02f), White);
				}
				const float KerbAt = ZebraAt + Way * 900.f;
				if (KerbAt < 1000.f || KerbAt > Length - 1000.f) // 9 m half curb length plus room to the spline end
				{
					continue;
				}
				for (const float Lat : { -1.f, 1.f })
				{
					const FVector K = Path->GetLocationAtDistanceAlongSpline(KerbAt, ESplineCoordinateSpace::Local)
						+ Path->GetRightVectorAtDistanceAlongSpline(KerbAt, ESplineCoordinateSpace::Local).GetSafeNormal2D()
						* Lat * (Half + 15.f);
					// The curb stands next to the asphalt; the ground there is natural terrain, not the roadway height.
					// So let it reach below the terrain, otherwise it hangs in the air on the cross slope.
					const float Top = K.Z + 10.f;
					const float Bottom = FMath::Min(K.Z - 30.f, TerrainHeight(FVector2D(K.X, K.Y)) - 20.f);
					AddBox(FVector(K.X, K.Y, (Top + Bottom) * 0.5f),
						Path->GetRotationAtDistanceAlongSpline(KerbAt, ESplineCoordinateSpace::Local),
						FVector(18.f, 0.3f, (Top - Bottom) / 100.f), Kerb);
				}
			}
		}
		// Traffic lights at the four corners of the overlap: mast, housing, red/yellow/green per corner. The corners are a
		// parallelogram; the sign of the junction angle says which side road B takes.
		// ponytail: heads straight (no quarter circle), all four aligned only along road A
		const FVector2D TB = FVector2D(BranchSplines[Crossing.BranchB]->GetTangentAtSplinePoint(Crossing.PointB,
			ESplineCoordinateSpace::Local).GetSafeNormal2D());
		float Sign = 1.f;
		WLJunctionEdge(FVector2D(Forward), TB, Half, 2500.f, Sign);
		FVector2D Corners[4];
		WLJunctionCorners(Half, Edge, Sign, Corners);
		for (const FVector2D& C : Corners)
		{
			const FVector2D Out = C.GetSafeNormal(); // outward from the junction point so that no mast stands in the asphalt
			const FVector Base = Center + Forward * (C.X + Out.X * 150.f) + Right * (C.Y + Out.Y * 150.f);
			// Height at its own spot instead of at the junction point, otherwise the masts float on the slope
			const float Z = First->GetLocationAtDistanceAlongSpline(FMath::Clamp(AtA + C.X, 0.f, LengthA - 1.f),
				ESplineCoordinateSpace::Local).Z;
			AddBox(FVector(Base.X, Base.Y, Z + 160.f), Flat, FVector(0.15f, 0.15f, 4.4f), Pole); // base 60 cm in the ground
			AddBox(FVector(Base.X, Base.Y, Z + 330.f), Flat, FVector(0.3f, 0.35f, 1.f), Pole);
			for (int32 k = 0; k < 3; ++k)
			{
				AddBox(FVector(Base.X, Base.Y, Z + 360.f - k * 30.f), Flat, FVector(0.36f, 0.2f, 0.2f), Lamps[k]);
			}
		}
	}
}

void AWLRoad::AddCrossStreets()
{
	// Cross street: 0.7 x as wide as the road, 60 m to each side, top edge 1 cm below the asphalt.
	// Crosswalks before and behind the junction, traffic lights at the four corners; no houses there.
	// ponytail: visual only, the cross streets are not drivable (no network node); traffic lights without switching
	const float Half = RoadWidthM * 35.f;
	UMaterialInterface* Asphalt = RoadMaterial ? RoadMaterial.Get() : ColorMaterial(RoadColor);
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.8f, 0.8f, 0.8f), 0.6f);
	UMaterialInterface* Pole = ColorMaterial(FLinearColor(0.05f, 0.05f, 0.05f), 0.5f);
	UMaterialInterface* const Lamps[] = { ColorMaterial(FLinearColor(1.f, 0.03f, 0.02f), 0.3f),
		ColorMaterial(FLinearColor(1.f, 0.55f, 0.f), 0.3f), ColorMaterial(FLinearColor(0.05f, 1.f, 0.15f), 0.3f) };
	UMaterialInterface* Paving = ColorMaterial(FLinearColor(0.38f, 0.37f, 0.35f), 0.9f); // as the main sidewalks
	for (int32 i = 0; i < CrossStreets; ++i)
	{
		const float D = CrossStreetCm(i);
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		// Take the road grade along (tilt around the transverse axis), otherwise a step at the junction mouth
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FRotator Flat(0.f, Rot.Yaw, 0.f);
		for (const float Side : { -1.f, 1.f })
		{
			AddBox(P + Right * Side * (RoadWidthM * 50.f + 3000.f) - FVector(0.f, 0.f, 11.f), Rot, FVector(Half / 50.f, 60.f, 0.2f), Asphalt);
			// 23.6: a 2 m sidewalk on both edges of the cross street, slabs 11 cm above the asphalt like the main
			// ones; they start behind the main sidewalk (2.3 m), coplanar slabs would flicker
			if (bSidewalks)
			{
				for (const float Edge : { -1.f, 1.f })
				{
					const float Z = Spline->GetLocationAtDistanceAlongSpline(D + Edge * (Half + 100.f), ESplineCoordinateSpace::Local).Z;
					FVector Center = P + Right * Side * (RoadWidthM * 50.f + 3120.f) + Rot.RotateVector(FVector(Edge * (Half + 100.f), 0.f, 0.f));
					Center.Z = Z - 4.f;
					AddBox(Center, Flat, FVector(2.f, 57.6f, 0.3f), Paving);
				}
			}
			for (float Out = RoadWidthM * 50.f + 100.f; Out < RoadWidthM * 50.f + 6000.f; Out += 800.f)
			{
				const FVector K = P + Right * Side * Out;
				KeepOut.Add(FVector(K.X, K.Y, Half + 400.f));
			}
			// Crosswalk across the road, 3 m before or behind the junction mouth
			const float At = D + Side * (Half + 300.f);
			const FVector Z = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
			const FVector ZRight = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
			const FRotator ZRot = Spline->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
			const int32 Stripes = FMath::FloorToInt(RoadWidthM) - 1; // 50 cm wide, 1 m grid, centered
			for (int32 k = 0; k < Stripes; ++k)
			{
				AddBox(Z + ZRight * (k - (Stripes - 1) * 0.5f) * 100.f + FVector(0.f, 0.f, 1.f), ZRot, FVector(3.f, 0.5f, 0.02f), White);
			}
			// Traffic lights at the corners: mast, housing, red/yellow/green facing both sides
			for (const float Lateral : { -1.f, 1.f })
			{
				const float LightAt = D + Side * (Half + 150.f);
				const FVector Base = Spline->GetLocationAtDistanceAlongSpline(LightAt, ESplineCoordinateSpace::Local)
					+ Spline->GetRightVectorAtDistanceAlongSpline(LightAt, ESplineCoordinateSpace::Local) * Lateral * (RoadWidthM * 50.f + 80.f);
				AddBox(Base + FVector(0.f, 0.f, 200.f), Flat, FVector(0.15f, 0.15f, 4.f), Pole);
				AddBox(Base + FVector(0.f, 0.f, 330.f), Flat, FVector(0.3f, 0.35f, 1.f), Pole);
				for (int32 k = 0; k < 3; ++k)
				{
					AddBox(Base + FVector(0.f, 0.f, 360.f - k * 30.f), Flat, FVector(0.36f, 0.2f, 0.2f), Lamps[k]);
				}
			}
		}
	}
}

void AWLRoad::AddPlaza()
{
	// Paved square (50 x 50 m) on the left behind the sidewalk, fountain in the middle, benches in a circle
	const float D = PlazaFraction * Spline->GetSplineLength();
	const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	const float Yaw = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw;
	FVector Center = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) - Right * (RoadWidthM * 50.f + 2800.f);
	Center.Z = TerrainHeight(FVector2D(Center)) + 5.f; // top edge just above the terrain (FlatWidthM must cover the square)
	UMaterialInterface* Stone = ColorMaterial(FLinearColor(0.42f, 0.4f, 0.37f), 0.85f);
	const FRotator Rot(0.f, Yaw, 0.f);
	AddBox(Center - FVector(0.f, 0.f, 25.f), Rot, FVector(50.f, 50.f, 0.5f), ColorMaterial(FLinearColor(0.3f, 0.29f, 0.27f), 0.9f));
	for (int32 k = 0; k < 4; ++k) // basin edge 8 x 8 m
	{
		const FRotator Edge(0.f, Yaw + 90.f * k, 0.f);
		AddBox(Center + Edge.RotateVector(FVector(375.f, 0.f, 30.f)), Edge, FVector(0.5f, 8.f, 0.6f), Stone);
	}
	AddBox(Center + FVector(0.f, 0.f, 40.f), Rot, FVector(7.f, 7.f, 0.04f), WaterSurface())->SetCastShadow(false);
	if (PlazaStatue)
	{
		// 87.4: a 1.2 m pedestal in the basin and the statue on it, half as large again as its 1.7 m scan
		AddBox(Center + FVector(0.f, 0.f, 60.f), Rot, FVector(1.f, 1.f, 1.2f), Stone);
		const float Scale = 1.5f;
		const FBox Figure = PlazaStatue->GetBoundingBox();
		const FVector At = Center + FVector(0.f, 0.f, 120.f - Figure.Min.Z * Scale)
			- Rot.RotateVector(FVector(Figure.GetCenter().X, Figure.GetCenter().Y, 0.f)) * Scale;
		Structures.FindOrAdd(PlazaStatue).Add(FTransform(Rot, At, FVector(Scale)));
	}
	else
	{
		AddBox(Center + FVector(0.f, 0.f, 150.f), Rot, FVector(1.f, 1.f, 3.f), Stone);
	}
	for (int32 k = 0; k < PlazaProps.Num() * 4; ++k)
	{
		UStaticMesh* Prop = PlazaProps[k % PlazaProps.Num()];
		const float Angle = Yaw + 360.f * k / (PlazaProps.Num() * 4);
		const FBoxSphereBounds Bounds = Prop->GetBounds();
		FVector Location = Center + FRotator(0.f, Angle, 0.f).RotateVector(FVector(1200.f, 0.f, 0.f));
		Location.Z = Center.Z - (Bounds.Origin.Z - Bounds.BoxExtent.Z);
		// Bench length lies on the mesh Y axis (as with the ship): yaw = angle places it tangentially
		Structures.FindOrAdd(Prop).Add(FTransform(FRotator(0.f, Angle, 0.f), Location));
	}
	KeepOut.Add(FVector(Center.X, Center.Y, 3600.f)); // half the diagonal of the square
}

void AWLRoad::AddHarbor()
{
	// Basin (terrain 6 m below the road, TerrainHeight) with water 1.5 m below the road, quay walls on all four sides,
	// bollards at the edge, ships along the road. Walls 2 landscape grid cells thick and centered on the mask edge,
	// otherwise the slope shows between the grid points as a trench next to the wall.
	// ponytail: closed basin without an exit; HarborFraction no closer than 50 m to start/finish (no seam handling)
	const float Length = Spline->GetSplineLength();
	const float D = HarborFraction * Length;
	const float F0 = (D - HarborHalfCm) / Length, F1 = (D + HarborHalfCm) / Length;
	const float Near = HarborNearCm() / 100.f, Far = HarborFarCm() / 100.f;
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.4f, 0.39f, 0.36f), 0.9f);
	AddRibbon(Far - Near, 0.04f, -1.5f, WaterSurface(true), 10.f, false, (Near + Far) * 0.5f, F0, F1);
	const float Wall = LandscapeQuadM * 2.f;
	for (const float Lateral : { Near, Far })
	{
		AddRibbon(Wall, 6.5f, 0.1f, Concrete, 10.f, false, Lateral, F0, F1);
	}
	for (const float At : { D - HarborHalfCm, D + HarborHalfCm })
	{
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local) + Right * (Near + Far) * 50.f;
		AddBox(P - FVector(0.f, 0.f, 315.f), FRotator(0.f, Right.Rotation().Yaw - 90.f, 0.f), FVector(Wall, Far - Near + Wall, 6.5f), Concrete);
	}
	UMaterialInterface* Iron = ColorMaterial(FLinearColor(0.04f, 0.04f, 0.04f), 0.5f);
	for (int32 k = -4; k <= 4; ++k) // bollards every 11 m at the water edge of the road-side wall
	{
		const float At = D + k * 1100.f;
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D() * (Near + Wall * 0.5f - 0.3f) * 100.f;
		AddBox(P + FVector(0.f, 0.f, 40.f), FRotator::ZeroRotator, FVector(0.35f, 0.35f, 0.6f), Iron);
	}
	// HarborBoats are the parts of a ship (hull, rigging, sails): all with the same transformation
	FBox Ship(ForceInit);
	for (const UStaticMesh* Part : HarborBoats)
	{
		Ship += Part->GetBoundingBox();
	}
	for (int32 k = 0; k < 2 && Ship.IsValid; ++k)
	{
		const float At = D + (k ? 2200.f : -2200.f);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		FVector Location = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local) + Right * (Near + 12.f + 18.f * k) * 100.f;
		// Ship along the road, keel 2.5 m under the water
		const FRotator Rot(0.f, Right.Rotation().Yaw - 180.f, 0.f);
		Location -= Rot.RotateVector(Ship.GetCenter() * FVector(1.f, 1.f, 0.f));
		Location.Z += -150.f - 250.f - Ship.Min.Z;
		for (UStaticMesh* Part : HarborBoats)
		{
			Structures.FindOrAdd(Part).Add(FTransform(Rot, Location));
		}
	}
	for (float At = D - HarborHalfCm; At <= D + HarborHalfCm; At += 1000.f)
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D() * (Near + Far) * 50.f;
		KeepOut.Add(FVector(P.X, P.Y, (Far - Near) * 50.f + 1000.f));
	}
}

void AWLRoad::AddElevatedRail()
{
	// Elevated railway: concrete track bed (7 m wide, top edge 8 m above the road) over the left half of the carriageway, two tracks,
	// supports with cross beam every 25 m on the left sidewalk, a standing train from the middle of the section.
	// ponytail: ends at both ends above a support in the air, no ramps or stations
	const float Length = Spline->GetSplineLength();
	const float Lateral = -(RoadWidthM * 0.5f - 1.5f);
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.5f, 0.49f, 0.46f), 0.85f);
	UMaterialInterface* Steel = ColorMaterial(FLinearColor(0.35f, 0.33f, 0.3f), 0.4f);
	AddRibbon(7.f, 1.2f, 8.f, Concrete, 20.f, false, Lateral, RailStartFraction, RailEndFraction);
	for (const float Track : { -1.5f, 1.5f })
	{
		for (const float Rail : { -0.72f, 0.72f })
		{
			AddRibbon(0.08f, 0.15f, 8.15f, Steel, 20.f, false, Lateral + Track + Rail, RailStartFraction, RailEndFraction);
		}
	}
	const float PostLateral = -(RoadWidthM * 0.5f + 1.2f) * 100.f;
	// Supports at most 25 m apart, the outer ones exactly at the track bed ends
	const float RailStart = RailStartFraction * Length, Span = (RailEndFraction - RailStartFraction) * Length;
	const int32 Posts = FMath::CeilToInt(Span / 2500.f);
	for (int32 k = 0; k <= Posts; ++k)
	{
		const float D = RailStart + FMath::Clamp(Span * k / Posts, 50.f, Span - 50.f); // 50 cm inside the track bed
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		AddBox(P + Right * PostLateral + FVector(0.f, 0.f, 340.f), Rot, FVector(1.f, 1.f, 6.8f), Concrete);
		AddBox(P + Right * Lateral * 100.f + FVector(0.f, 0.f, 640.f), Rot, FVector(1.f, 8.f, 0.8f), Concrete);
	}
	// Trees and street lamps on the left sidewalk not through the track bed
	for (float D = RailStartFraction * Length; D < RailEndFraction * Length; D += 1000.f)
	{
		const FVector K = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * PostLateral;
		KeepOut.Add(FVector(K.X, K.Y, 500.f));
	}
	UMaterialInterface* const Wagons[] = { ColorMaterial(FLinearColor(0.7f, 0.08f, 0.05f), 0.4f), ColorMaterial(FLinearColor(0.8f, 0.8f, 0.78f), 0.4f) };
	const float Mid = (RailStartFraction + RailEndFraction) * 0.5f * Length;
	for (int32 k = 0; k < 3; ++k)
	{
		const float D = Mid + k * 1500.f;
		AddBox(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * (Lateral - 1.5f) * 100.f + FVector(0.f, 0.f, 990.f),
			Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local), FVector(14.f, 2.8f, 3.5f), Wagons[k % 2]);
	}
}

void AWLRoad::AddTunnel()
{
	const float Length = Spline->GetSplineLength();
	// 60.2: on an out and back course the tunnel stands where the rider enters it, on the way up
	const float Center = MirrorToAscent(TunnelFraction * Length);
	const float Half = TunnelLengthM * 50.f;
	const float F0 = (Center - Half) / Length, F1 = (Center + Half) / Length;
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.33f, 0.33f, 0.31f));

	// Walls and ceiling; the roadway remains the road itself
	for (const float Side : { -1.f, 1.f })
	{
		AddRibbon(0.6f, 5.5f, 5.5f, Concrete, 20.f, false, Side * (RoadWidthM * 0.5f + 1.2f), F0, F1);
	}
	// Ceiling bottom at 5.1 m: overlaps the wall (top edge 5.5 m), otherwise a gap remains
	AddRibbon(RoadWidthM + 3.f, 0.6f, 5.7f, Concrete, 20.f, false, 0.f, F0, F1);

	for (const float At : { Center - Half, Center + Half })
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			AddBox(P + R * Side * (RoadWidthM * 0.5f + 1.2f) * 100.f + FVector(0.f, 0.f, 325.f), Rot,
				FVector(1.f, 1.2f, 6.5f), Concrete);
		}
		AddBox(P + FVector(0.f, 0.f, 625.f), Rot, FVector(1.f, RoadWidthM + 3.6f, 1.2f), Concrete);
	}

	// Lamps, otherwise the box is black inside
	for (float D = Center - Half + 1000.f; D < Center + Half; D += 2000.f)
	{
		UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetupAttachment(RootComponent);
		Lamp->RegisterComponent();
		Lamp->SetRelativeLocation(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) + FVector(0.f, 0.f, 480.f)); // under the ceiling (5.1 m)
		Lamp->SetIntensity(1200.f);
		Lamp->SetAttenuationRadius(1200.f);
		Lamp->SetLightColor(FLinearColor(1.f, 0.85f, 0.6f));
	}
}

void AWLRoad::AddGallery()
{
	if (GalleryLengthM <= 0.f || !Spline)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const float Start = MirrorToAscent(GalleryFraction * Length);
	const float OpenEnd = Start + GalleryLengthM * 100.f;
	const float ClosedEnd = FMath::Min(OpenEnd + UnderpassLengthM * 100.f, Length);
	const float F0 = Start / Length, F1 = OpenEnd / Length, F2 = ClosedEnd / Length;
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.33f, 0.33f, 0.31f));

	// The hill side carries the wall, the valley side stays open on pillars. Measured 30 m to each side at
	// the middle of the open part, so the gallery follows the slope it is cut into
	const float Mid = (Start + OpenEnd) * 0.5f;
	const FVector MidP = Spline->GetLocationAtDistanceAlongSpline(Mid, ESplineCoordinateSpace::Local);
	const FVector MidR = Spline->GetRightVectorAtDistanceAlongSpline(Mid, ESplineCoordinateSpace::Local);
	const float Valley = WLParapetSide(TerrainHeight(FVector2D(MidP - MidR * 3000.f)),
		TerrainHeight(FVector2D(MidP + MidR * 3000.f)));
	const float Hill = -Valley;
	const float WallLateral = Hill * (RoadWidthM * 0.5f + 1.2f);
	// 1.05 puts the 0.9 m pillar's outer face at half width + 1.5 m, the edge of the roof and of the wall
	const float PillarLateral = Valley * (RoadWidthM * 0.5f + 1.05f);

	// Roof over the open gallery and the underpass; the hill wall closes the open part, the underpass gets
	// one on both sides (AddTunnel's dimensions, so the two read as the same concrete)
	AddRibbon(RoadWidthM + 3.f, 0.6f, 5.7f, Concrete, 20.f, false, 0.f, F0, F2);
	AddRibbon(0.6f, 5.5f, 5.5f, Concrete, 20.f, false, WallLateral, F0, F1);
	for (const float Side : { -1.f, 1.f })
	{
		AddRibbon(0.6f, 5.5f, 5.5f, Concrete, 20.f, false, Side * (RoadWidthM * 0.5f + 1.2f), F1, F2);
	}
	// The open side: a pillar every 6 m
	for (float D = OpenEnd - 300.f; D > Start; D -= 600.f)
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		AddBox(P + R * PillarLateral * 100.f + FVector(0.f, 0.f, 275.f),
			Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local),
			FVector(0.9f, 0.9f, 5.5f), Concrete);
	}
	// The concrete portals: at the mouth and at the far end of the underpass
	for (const float At : { Start, ClosedEnd })
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			AddBox(P + R * Side * (RoadWidthM * 0.5f + 1.5f) * 100.f + FVector(0.f, 0.f, 350.f), Rot,
				FVector(1.2f, 1.2f, 7.f), Concrete);
		}
		// Beam at 5.4-6.6 m: its underside overlaps the roof (5.1-5.7 m) instead of leaving a slit
		AddBox(P + FVector(0.f, 0.f, 600.f), Rot, FVector(1.2f, RoadWidthM + 4.2f, 1.2f), Concrete);
	}
	// A lamp in the underpass, otherwise its 20 m are black inside
	UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
	Lamp->SetMobility(EComponentMobility::Movable);
	Lamp->SetupAttachment(RootComponent);
	Lamp->RegisterComponent();
	Lamp->SetRelativeLocation(Spline->GetLocationAtDistanceAlongSpline((OpenEnd + ClosedEnd) * 0.5f,
		ESplineCoordinateSpace::Local) + FVector(0.f, 0.f, 480.f));
	Lamp->SetIntensity(1200.f);
	Lamp->SetAttenuationRadius(1200.f);
	Lamp->SetLightColor(FLinearColor(1.f, 0.85f, 0.6f));

	// The valley side of the gallery carries the concrete parapet with the red-white band, on the side of
	// the pillars — pinned, so the band cannot end up inside the wall
	AddParapet(F0, F1, Valley);
}

void AWLRoad::AddOverpass()
{
	if (OverpassFraction <= 0.f || !Spline)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const float At = MirrorToAscent(OverpassFraction * Length);
	const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
	const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
	const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.45f, 0.44f, 0.41f));
	UMaterialInterface* Asphalt = ColorMaterial(FLinearColor(0.16f, 0.16f, 0.17f), 0.3f);

	// Deck across the road, 5.3 m of clearance over the asphalt, its own carriageway and rails on top
	AddBox(P + FVector(0.f, 0.f, 590.f), Rot, FVector(10.f, 30.f, 1.2f), Concrete);
	AddBox(P + FVector(0.f, 0.f, 660.f), Rot, FVector(8.f, 30.f, 0.2f), Asphalt);
	// The rails run along the two long sides of that carriageway, 30 m across and 0.4 m thick along the
	// road: laid across the deck ends they would wall the bridge's own traffic in. They stand on the deck
	// top (6.5 m), not on the inset asphalt (6.7 m), which would leave a slit of sky at the deck edge
	const FVector Forward = FRotationMatrix(Rot).GetUnitAxis(EAxis::X);
	for (const float Side : { -1.f, 1.f })
	{
		AddBox(P + Forward * Side * 450.f + FVector(0.f, 0.f, 710.f), Rot, FVector(0.4f, 30.f, 1.2f), Concrete);
		// Piers 8 m off the centre, outside the carriageway, down to the ground beside the road
		const FVector Foot = P + R * Side * 800.f;
		const float Top = P.Z + 530.f;
		const float Height = FMath::Max(Top - TerrainHeight(FVector2D(Foot)), 200.f);
		AddBox(FVector(Foot.X, Foot.Y, Top - Height * 0.5f), Rot, FVector(2.f, 2.f, Height / 100.f), Concrete);
		// Abutment under the deck end, so 15 m of deck do not hang in the air where the ground is high
		const FVector End = P + R * Side * 1400.f;
		const float Ground = TerrainHeight(FVector2D(End));
		if (Top - Ground > 50.f)
		{
			AddBox(FVector(End.X, End.Y, (Top + Ground) * 0.5f), Rot,
				FVector(10.f, 3.f, (Top - Ground) / 100.f), Concrete);
		}
	}
}

void AWLRoad::AddParapet(float FromFraction, float ToFraction, float ForcedSide)
{
	if (ToFraction <= FromFraction || !Spline)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const float From = FMath::Clamp(FromFraction, 0.f, 1.f) * Length;
	const float To = FMath::Clamp(ToFraction, 0.f, 1.f) * Length;
	if (To - From < 500.f)
	{
		return;
	}
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.45f, 0.44f, 0.41f));
	UMaterialInterface* Red = ColorMaterial(FLinearColor(0.72f, 0.09f, 0.07f));
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.92f, 0.92f, 0.9f));
	const float RailLateral = RoadWidthM * 0.5f + 0.9f;
	int32 Runs = 0;
	// 92.9: the band blocks are instances of two components (one per colour), not one movable component each
	UInstancedStaticMeshComponent* RedBlocks = AddCubeLayer(Red, 250.f);
	UInstancedStaticMeshComponent* WhiteBlocks = AddCubeLayer(White, 250.f);

	// The band runs along the road face in 1 m blocks, red then white: the face a rider sees, and the one
	// a mountain road keeps this paint on
	auto AddRun = [&](float RunFrom, float RunTo, float Side)
	{
		if (RunTo - RunFrom < 500.f)
		{
			return;
		}
		++Runs;
		AddRibbon(0.45f, 1.f, 1.f, Concrete, 10.f, false, Side * RailLateral, RunFrom / Length, RunTo / Length);
		int32 Block = 0;
		for (float D = RunFrom + 50.f; D + 50.f < RunTo; D += 100.f, ++Block)
		{
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			if (UInstancedStaticMeshComponent* Layer = WLBandRed(Block) ? RedBlocks : WhiteBlocks)
			{
				Layer->AddInstance(FTransform(Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local),
					P + R * Side * (RailLateral - 0.26f) * 100.f + FVector(0.f, 0.f, 75.f),
					FVector(1.f, 0.06f, 0.3f)));
			}
		}
	};

	// A pinned side (the gallery's open part, where the wall already names the other side) needs no sampling
	if (ForcedSide != 0.f)
	{
		AddRun(From, To, ForcedSide);
		UE_LOG(LogTemp, Display, TEXT("WL parapet: %.1f-%.1f km, pinned to side %.0f"), From / 100000.f,
			To / 100000.f, ForcedSide);
		return;
	}

	// The parapet follows the valley side, which changes hands at the switchbacks: runs of equal side,
	// sampled every 10 m 30 m out to each side, where the slope outweighs the 4 m hills. A metre of
	// hysteresis keeps a noisy cross-section from flipping the side and the parapet from jumping over
	// the road; the run that is open at the end closes after the loop
	float RunFrom = From;
	float RunSide = 0.f;
	for (float D = From; D < To; D += 1000.f)
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector R = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const float Left = TerrainHeight(FVector2D(P - R * 3000.f));
		const float Right = TerrainHeight(FVector2D(P + R * 3000.f));
		const float Side = RunSide != 0.f && FMath::Abs(Left - Right) < 100.f
			? RunSide
			: WLParapetSide(Left, Right);
		if (RunSide == 0.f)
		{
			RunSide = Side;
		}
		else if (Side != RunSide)
		{
			AddRun(RunFrom, D, RunSide);
			RunFrom = D;
			RunSide = Side;
		}
	}
	if (RunSide != 0.f)
	{
		AddRun(RunFrom, To, RunSide);
	}
	UE_LOG(LogTemp, Display, TEXT("WL parapet: %.1f-%.1f km in %d run(s)"), From / 100000.f, To / 100000.f,
		Runs);
}

bool AWLRoad::InPordoiWorks(float DistanceCm) const
{
	if (!Spline)
	{
		return false;
	}
	// The builders place gallery and bridge at the mirrored distance (AddGallery, AddOverpass), so the
	// query folds the same way; on a loop the mirror is the identity and the span stays what it says. The
	// parapet is built at its raw fractions (AddParapet), so its clause stays raw as well
	const float Length = Spline->GetSplineLength();
	const float At = MirrorToAscent(DistanceCm);
	const float GalleryAt = MirrorToAscent(GalleryFraction * Length);
	const float GalleryEnd = GalleryAt + (GalleryLengthM + UnderpassLengthM) * 100.f;
	const bool bGallery = GalleryLengthM > 0.f
		&& At >= GalleryAt - 500.f && At <= GalleryEnd + 500.f;
	const bool bBridge = OverpassFraction > 0.f
		&& FMath::Abs(At - MirrorToAscent(OverpassFraction * Length)) < 1500.f;
	const bool bParapet = ParapetEndFraction > ParapetStartFraction
		&& At >= ParapetStartFraction * Length - 500.f && At <= ParapetEndFraction * Length + 500.f;
	return bGallery || bBridge || bParapet;
}

float AWLRoad::PordoiClearanceCm(float DistanceCm) const
{
	if (!InPordoiWorks(DistanceCm))
	{
		return 0.f;
	}
	// The deck reaches 15 m to each side, piers and abutments stand inside that; along the gallery the
	// portal frames reach half the road width plus 2.1 m and set the width for roof and walls too, the
	// parapet stays a little past the kerb
	const float Length = Spline->GetSplineLength();
	const float At = MirrorToAscent(DistanceCm);
	const float GalleryAt = MirrorToAscent(GalleryFraction * Length);
	const float GalleryEnd = GalleryAt + (GalleryLengthM + UnderpassLengthM) * 100.f;
	if (OverpassFraction > 0.f && FMath::Abs(At - MirrorToAscent(OverpassFraction * Length)) < 600.f)
	{
		return 1550.f;
	}
	const bool bGallery = GalleryLengthM > 0.f && At >= GalleryAt && At <= GalleryEnd;
	return RoadWidthM * 50.f + (bGallery ? 220.f : 120.f);
}

void AWLRoad::BuildRoadFurniture()
{
	const float Length = Spline->GetSplineLength();
	// 60.2: on an out and back course the furniture stops where the road does; Length stays the denominator of
	// every fraction, so the fractions keep meaning what they say
	const float End = GeometryEndCm(Length);
	// Calls Add(From, To) for every contiguous section in which Keep holds (grid StepCm)
	auto ForEachRun = [End](float StepCm, TFunctionRef<bool(float)> Keep, TFunctionRef<void(float, float)> Add)
	{
		float Start = -1.f;
		for (float D = 0.f;; D += StepCm)
		{
			const float At = FMath::Min(D, End);
			const bool bKeep = At < End && Keep(At);
			if (bKeep && Start < 0.f)
			{
				Start = At;
			}
			else if (!bKeep && Start >= 0.f)
			{
				Add(Start, At);
				Start = -1.f;
			}
			if (At >= End)
			{
				break;
			}
		}
	};
	auto SidePoint = [this](float D, float Side, float LateralM)
	{
		return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Side * LateralM * 100.f;
	};

	// 23.9 soft ground: a 1.5 cm layer over the asphalt and its markings where sand, snow, grass or ice (23.4)
	// covers the lap. The same zones decide the surface for physics (SurfaceAt), so the tire tracks begin at the ribbon.
	for (const FWLSoftZone& Zone : WLSoftGround::Zones(GetWorld() ? GetWorld()->GetMapName() : FString()))
	{
		UMaterialInterface* Soft = LoadObject<UMaterialInterface>(nullptr, Zone.Material);
		if (!Soft)
		{
			// Without the material the stretch still exists for the physics; a plain color keeps it visible
			UE_LOG(LogTemp, Warning, TEXT("WL soft ground: %s missing, using a plain color"), Zone.Material);
			const FLinearColor Color = Zone.Surface == WLPhysics::ESurface::Sand ? FLinearColor(0.72f, 0.6f, 0.4f)
				: Zone.Surface == WLPhysics::ESurface::Snow ? FLinearColor(0.85f, 0.88f, 0.92f)
				: Zone.Surface == WLPhysics::ESurface::Ice ? FLinearColor(0.6f, 0.78f, 0.95f)
				: FLinearColor(0.35f, 0.45f, 0.2f);
			Soft = ColorMaterial(Color, 0.95f);
		}
		AddRibbon(RoadWidthM, 0.02f, 0.015f, Soft, 20.f, false, 0.f, Zone.From, Zone.To);

		// 23.4: cracks in the ice sheet, thin dark slivers at random spots of the stretch, mostly across the
		// road. Each one is a box of its own, 5 to 22 m apart: about 35 on the Ice lap, culled from 250 m.
		if (Zone.Surface == WLPhysics::ESurface::Ice)
		{
			UMaterialInterface* Crack = ColorMaterial(FLinearColor(0.05f, 0.09f, 0.13f), 0.5f);
			FRandomStream Rng(Seed * 197 + 23);
			// 3 m off both ends of the stretch, so a slit never reaches over the bare asphalt
			for (float D = Zone.From * Length + Rng.FRandRange(300.f, 1200.f); D < FMath::Min(Zone.To * Length, End) - 300.f; D += Rng.FRandRange(500.f, 2200.f))
			{
				const float SizeAcross = Rng.FRandRange(1.f, 5.f);  // the long axis lies across the road
				const float SizeAlong = Rng.FRandRange(0.04f, 0.12f);
				// Both ends stay 40 cm inside the road edge, otherwise a long slit hangs over the shoulder
				const float Lateral = Rng.FRandRange(-1.f, 1.f) * FMath::Max(0.f, RoadWidthM * 0.5f - 0.4f - SizeAcross * 0.5f);
				// Turned about the road's own up axis: a world-yaw turn would keep the slit level and lift
				// one end off the ice on a slope
				const FQuat Turn(FVector::UpVector, FMath::DegreesToRadians(Rng.FRandRange(-40.f, 40.f)));
				const FRotator Rot = (Spline->GetQuaternionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Turn).Rotator();
				AddBox(SidePoint(D, 1.f, Lateral) + FVector(0.f, 0.f, 1.62f), Rot, FVector(SizeAlong, SizeAcross, 0.004f), Crack)
					->SetCullDistance(25000.f); // AddBox only culls boxes under 3 m
			}
		}
	}

	// Shoulder: ground on both sides, 8 cm below the asphalt; not on the bridge (would stand above the water).
	// In the station the shoulder is the walkway beside the track, so it gets the deck plating.
	UMaterialInterface* Shoulder = bStation && StationDeckMaterial ? StationDeckMaterial.Get() : ShoulderMaterial();
	ForEachRun(100.f, [this](float D) { return !IsInBridge(D, 0.f); },
		[&](float From, float To) { AddRibbon(RoadWidthM + 4.f, 0.15f, -0.08f, Shoulder, 20.f, false, 0.f, From / Length, To / Length); });

	// Wear: two more heavily driven tracks and patched spots; only from detail level High, visible from up close
	if (WLDetail::Get() >= 2)
	{
		UMaterialInterface* Worn = TintedRoadMaterial(0.48f);
		AddRibbon(0.7f, 0.02f, 0.004f, Worn, 40.f, false, RoadWidthM * 0.22f);
		AddRibbon(0.7f, 0.02f, 0.004f, Worn, 40.f, false, -RoadWidthM * 0.22f);
		// 91.3: the paver's joint, a thin darker seam 45 cm beside the centre line where two passes of the
		// asphalt meet. 8 mm proud and in 20 m pieces like the asphalt ribbon: in 40 m pieces at 5 mm it sank
		// under the road on every crest, where the longer chord bends differently. 6 cm at tint 0.18. Not on the
		// station's deck track, which was never paved
		if (!bStation)
		{
			AddRibbon(0.06f, 0.02f, 0.008f, TintedRoadMaterial(0.18f), 20.f, false, 0.45f);
		}
		if (RoadMaterial)
		{
			UMaterialInterface* const Patches[] = { TintedRoadMaterial(0.33f), TintedRoadMaterial(0.4f), TintedRoadMaterial(0.5f) };
			FRandomStream Rng(Seed * 131 + 17);
			for (float D = Rng.FRandRange(5000.f, 15000.f); D < End; D += Rng.FRandRange(9000.f, 18000.f))
			{
				// Draw random values one by one: the order of function arguments is not fixed in C++
				const float Lateral = Rng.FRandRange(-1.f, 1.f);
				const float SizeX = Rng.FRandRange(1.2f, 2.6f);
				const float SizeY = Rng.FRandRange(0.8f, 1.6f);
				UMaterialInterface* Patch = Patches[Rng.RandRange(0, 2)];
				// 23.4: a patch is bare asphalt. Its 2 cm top would poke 5 mm through the 1.5 cm soft-ground
				// ribbon, so on sand, snow, grass and ice there is no patch (the whole lap, no soft ground: none).
				// Drawn after the random values, so the patches of the hard stretches stay where they were
				if (WLSoftGround::SurfaceAt(GetWorld() ? GetWorld()->GetMapName() : FString(),
					WLPhysics::ESurface::Asphalt, D / Length) != WLPhysics::ESurface::Asphalt)
				{
					continue;
				}
				AddBox(SidePoint(D, Lateral, RoadWidthM * 0.5f - 2.f) + FVector(0.f, 0.f, 1.f),
					Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local), FVector(SizeX, SizeY, 0.02f), Patch);
			}
		}

		// 91.2: sealed cracks, black bitumen strips with a slight sheen (glossier, they mirror the sky and read
		// light). Each one is a chain of 3 to 5 links whose direction wanders, mostly across or slanted, now and
		// then lengthwise near the edge. Thousands per lap, so they are instances of one component, not a box each.
		// A plain ISM on purpose: scatter layers are the HISMs of the road, and code and tests that walk them by
		// mesh (the cube) would count the strips as a layer. Own random stream: the patches keep their places.
		if (!bStation)
		{
			UInstancedStaticMeshComponent* Cracks = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Cracks->SetStaticMesh(CubeMesh);
			Cracks->SetMaterial(0, ColorMaterial(FLinearColor(0.005f, 0.005f, 0.005f), 0.45f));
			Cracks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Cracks->SetCastShadow(false);
			Cracks->SetCullDistances(0, 15000); // a 5-10 cm strip is gone in the asphalt grain long before 150 m
			Cracks->SetupAttachment(RootComponent);
			Cracks->RegisterComponent();
			const FString MapName = GetWorld() ? GetWorld()->GetMapName() : FString();
			const float HalfCm = RoadWidthM * 50.f - 30.f;
			FRandomStream Rng(Seed * 211 + 31);
			TArray<FTransform> Strips;
			for (float D = Rng.FRandRange(500.f, 2000.f); D < End; D += Rng.FRandRange(1200.f, 4000.f))
			{
				const bool bLengthwise = Rng.FRand() < 0.2f;
				float Heading = bLengthwise ? Rng.FRandRange(-10.f, 10.f) : 90.f + Rng.FRandRange(-35.f, 35.f);
				FVector2D At(0.f, bLengthwise ? (Rng.FRand() < 0.5f ? -1.f : 1.f) * Rng.FRandRange(0.5f, 1.f) * HalfCm
					: Rng.FRandRange(-0.6f, 0.6f) * HalfCm);
				const int32 Links = Rng.RandRange(3, 5);
				for (int32 i = 0; i < Links; ++i)
				{
					Heading += Rng.FRandRange(-25.f, 25.f);
					const float LinkCm = Rng.FRandRange(40.f, 120.f);
					const float WidthM = Rng.FRandRange(0.05f, 0.1f); // the poured strip, wider than the crack under it
					const FVector2D Dir(FMath::Cos(FMath::DegreesToRadians(Heading)), FMath::Sin(FMath::DegreesToRadians(Heading)));
					const FVector2D Mid = At + Dir * LinkCm * 0.5f;
					At += Dir * LinkCm;
					// The chain stops at the road edge, at the end of the geometry (out-and-back courses) and where
					// the asphalt ends: on sand, snow, grass, ice it lies under the soft-ground ribbon, on the bridge
					// there is none. Checked per link, a lengthwise chain reaches up to 6 m past its start.
					const float LinkD = D + Mid.X;
					if (FMath::Abs(At.Y) > HalfCm || LinkD < 0.f || LinkD >= End || IsInBridge(LinkD)
						|| WLSoftGround::SurfaceAt(MapName, WLPhysics::ESurface::Asphalt, LinkD / Length) != WLPhysics::ESurface::Asphalt)
					{
						break;
					}
					// Each link takes the road frame at its own distance: one frame for the whole chain drifted off
					// the road in hairpins (x²/2R) and floated over crests or sank into dips.
					// 4 mm thick, top 1 cm above the asphalt: over the worn tracks (4 mm), level with the paint, under
					// the patches (2 cm). Lower, the strips vanished in the depth precision of the road ribbon.
					const FQuat Frame = Spline->GetQuaternionAtDistanceAlongSpline(LinkD, ESplineCoordinateSpace::Local);
					const FVector Center = Spline->GetLocationAtDistanceAlongSpline(LinkD, ESplineCoordinateSpace::Local);
					Strips.Add(FTransform(Frame * FQuat(FVector::UpVector, FMath::DegreesToRadians(Heading)),
						Center + Frame.RotateVector(FVector(0.f, Mid.Y, 0.8f)), FVector(LinkCm / 100.f, WidthM, 0.004f)));
				}
			}
			Cracks->AddInstances(Strips, false);
			UE_LOG(LogTemp, Display, TEXT("WL road wear: %d sealed crack link(s)"), Strips.Num());
		}
	}

	if (bSidewalks)
	{
		UMaterialInterface* Paving = bStation && StationDeckMaterial ? StationDeckMaterial.Get()
			: ColorMaterial(FLinearColor(0.38f, 0.37f, 0.35f), 0.9f);
		UMaterialInterface* Curb = ColorMaterial(FLinearColor(0.6f, 0.6f, 0.58f), 0.8f);
		for (const float Side : { -1.f, 1.f })
		{
			// Open at the junction mouth of a side path, otherwise one would ride over the curb
			// Only on the side the side path branches off to: shallow branches lie close to the center line at first
			auto Keep = [&](float D)
			{
				const FVector2D Walk(SidePoint(D, Side, RoadWidthM * 0.5f + 1.3f));
				const FVector2D Center(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
				const FVector2D Right(Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
				const float Radius = RoadWidthM * 50.f + 400.f;
				for (const FVector& Sample : BranchSamples)
				{
					if (FVector2D::DistSquared(Walk, FVector2D(Sample)) < Radius * Radius
						&& Side * FVector2D::DotProduct(FVector2D(Sample) - Center, Right) > 0.f)
					{
						return false;
					}
				}
				// 23.6: close to the cross street, where its own sidewalk begins; the 50 cm keep the run (which ends
				// at its first rejected sample) from reaching into the cross street's lane
				return !IsAtCrossStreet(D, 50.f);
			};
			ForEachRun(50.f, Keep, // fine grid: otherwise gaps at cross streets sit up to 2 m off
				[&](float From, float To)
				{
					AddRibbon(0.3f, 0.35f, 0.14f, Curb, 20.f, false, Side * (RoadWidthM * 0.5f + 0.15f), From / Length, To / Length);
					AddRibbon(2.f, 0.3f, 0.11f, Paving, 20.f, false, Side * (RoadWidthM * 0.5f + 1.3f), From / Length, To / Length);
				});
		}
		// Drains at the right road edge; 87.4: with a scanned cover they are manholes in the middle of the right lane
		// (AddManhole); none in a crossing, where another surface lies over the asphalt
		UMaterialInterface* Grate = ColorMaterial(FLinearColor(0.03f, 0.03f, 0.03f));
		for (float D = 2000.f; D < End; D += 6000.f)
		{
			if (DrainMesh)
			{
				if (!IsAtCrossStreet(D, 100.f))
				{
					AddManhole(D);
				}
				continue;
			}
			AddBox(SidePoint(D, 1.f, RoadWidthM * 0.5f - 0.45f) + FVector(0.f, 0.f, 1.f),
				Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local), FVector(0.55f, 0.35f, 0.02f), Grate);
		}
	}
	else if (DrainMesh)
	{
		// 91.3: on a road without sidewalks the covers lie only where a place is (ManholeSections, the villages),
		// further apart than in the city, only on bare asphalt and not where a side path joins: 15 m either side of
		// its mouth (the side path's asphalt lies over the lap there; its decor samples skip the mouth itself), and
		// NearBranch for a path that runs close beside the lap at a shallow angle
		TArray<float> Mouths;
		for (const FIntPoint& Ends : BranchNodeIndices)
		{
			for (const int32 Point : { Ends.X, Ends.Y })
			{
				if (Point >= 0 && Point < Spline->GetNumberOfSplinePoints())
				{
					Mouths.Add(Spline->GetDistanceAlongSplineAtSplinePoint(Point));
				}
			}
		}
		const FString MapName = GetWorld() ? GetWorld()->GetMapName() : FString();
		FRandomStream Rng(Seed * 223 + 41);
		int32 Covers = 0;
		for (const FVector2D& Section : ManholeSections)
		{
			for (float D = Section.X * Length + Rng.FRandRange(1000.f, 6000.f); D < FMath::Min(Section.Y * Length, End);
				D += Rng.FRandRange(6000.f, 12000.f))
			{
				const bool bAtMouth = Mouths.ContainsByPredicate([D](float Mouth) { return FMath::Abs(D - Mouth) < 1500.f; });
				if (!bAtMouth && !NearBranch(SidePoint(D, 1.f, RoadWidthM * 0.25f), RoadWidthM * 50.f + 300.f)
					&& WLSoftGround::SurfaceAt(MapName, WLPhysics::ESurface::Asphalt, D / Length) == WLPhysics::ESurface::Asphalt)
				{
					Covers += AddManhole(D) ? 1 : 0;
				}
			}
		}
		UE_LOG(LogTemp, Display, TEXT("WL road furniture: %d manhole cover(s) in %d place(s)"), Covers, ManholeSections.Num());
	}
	AddRoadMarkings(End);

	int32 Rails = 0;
	float RailCm = 0.f;
	TArray<FVector2D> RailRuns[2]; // per side (0 left, 1 right) From/To of every rail: the stone walls keep clear of them
	if (bGuardRails)
	{
		// Guard rail at the river and wherever the terrain 40 m to the side of the road is more than 2 m lower
		for (const float Side : { -1.f, 1.f })
		{
			ForEachRun(1000.f,
				[&](float D) { return NeedsGuardRail(D, Side); },
				[&](float From, float To)
				{
					if (To - From > 1000.f)
					{
						AddGuardRail(From / Length, To / Length, Side);
						RailRuns[Side < 0.f ? 0 : 1].Add(FVector2D(From, To));
						++Rails;
						RailCm += To - From; // 60.6: the section count says nothing, a split run counts twice
					}
				});
		}
	}

	int32 Walls[5] = { 0, 0, 0, 0, 0 }; // dry stone, low, mid, high, parapet
	float WallCm[5] = { 0.f, 0.f, 0.f, 0.f, 0.f };
	if (bRoadsideWalls)
	{
		// 71.2 Sella: stone walls along the roadside, the way the Dolomite passes carry them. The ground beside a
		// shaped course is a blend of the road height and the slope that falls away at 35 %, so it rises where a
		// switchback's spur lies above and falls where the next shelf lies below. At 20 m to the side that shows:
		// right beside the road it is still the flattened verge. A rise becomes a retaining wall at the foot of the
		// slope in one of three heights (dry stone for the low ones), a drop without a guard rail a stone parapet.
		// The walls stand at the outer edge of the verge and reach 1.5 m into the ground, so no foot floats
		UMaterialInterface* Ashlar = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Wall"));
		UMaterialInterface* Dry = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Wall_Dry"));
		if (!Ashlar || !Dry)
		{
			// A wall without its stone material would be the plain color of a missing texture, which looks like a bug
			UE_LOG(LogTemp, Warning, TEXT("WL road: stone wall material missing, no roadside walls"));
		}
		else
		{
			for (const float Side : { -1.f, 1.f })
			{
				const bool bWrap = End >= Length - 1.f; // the ring closes, so the window may run over the seam
				// The rise or drop 20 m to the side, once every 5 m along the road: the average over 150 m takes seven
				// of these, so sampling per wall step cost seven terrain queries for one value
				const int32 Steps = FMath::Max(1, FMath::CeilToInt32(End / 500.f));
				TArray<float> GroundAt;
				GroundAt.SetNumUninitialized(Steps + 1);
				for (int32 I = 0; I <= Steps; ++I)
				{
					const float At = FMath::Min(I * 500.f, End);
					GroundAt[I] = (TerrainHeight(FVector2D(SidePoint(At, Side, 20.f))) -
						Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).Z) / 100.f;
				}
				auto WallKind = [&](float D) -> int32
				{
					if (IsInTunnel(D) || IsInBridge(D, 300.f) || InPordoiWorks(D))
					{
						return -1;
					}
					for (const FVector2D& Run : RailRuns[Side < 0.f ? 0 : 1])
					{
						if (D >= Run.X && D <= Run.Y)
						{
							return -1; // the steel rail takes the edge here
						}
					}
					// Averaged over 150 m: a single sample jumps with every bump of the terrain and broke the wall into
					// 10 m stubs of alternating heights
					const int32 Center = FMath::RoundToInt32(D / 500.f);
					float Ground = 0.f;
					for (int32 K = -15; K <= 15; K += 5)
					{
						int32 I = Center + K;
						if (bWrap)
						{
							I = ((I % (Steps + 1)) + Steps + 1) % (Steps + 1);
						}
						else
						{
							I = FMath::Clamp(I, 0, Steps);
						}
						Ground += GroundAt[I];
					}
					Ground /= 7.f;
					return WLWallKind(Ground);
				};
				int32 Open = -1;
				float OpenCm = 0.f;
				auto Close = [&](float ToCm)
				{
					// Under 8 m is a gap between two walls, not a wall; the pieces of the ribbon need room to turn
					if (Open >= 0 && ToCm - OpenCm >= 800.f)
					{
						AddRibbon(0.45f, WLWallHeightM(Open) + 1.5f, WLWallHeightM(Open), Open == 0 ? Dry : Ashlar, 20.f, false,
							Side * (RoadWidthM * 0.5f + 2.f), OpenCm / Length, ToCm / Length);
						++Walls[Open];
						WallCm[Open] += ToCm - OpenCm;
					}
					Open = -1;
				};
				for (float D = 0.f;; D += 500.f)
				{
					const float At = FMath::Min(D, End);
					const int32 Kind = At < End ? WallKind(At) : -1;
					if (Kind != Open)
					{
						Close(At);
						Open = Kind;
						OpenCm = At;
					}
					if (At >= End)
					{
						break;
					}
				}
			}
			UE_LOG(LogTemp, Display, TEXT("WL road walls: dry stone %d over %.1f km, low %d over %.1f km, mid %d over "
				"%.1f km, high %d over %.1f km, parapet %d over %.1f km"),
				Walls[0], WallCm[0] / 100000.f, Walls[1], WallCm[1] / 100000.f, Walls[2], WallCm[2] / 100000.f,
				Walls[3], WallCm[3] / 100000.f, Walls[4], WallCm[4] / 100000.f);
		}
	}

	if (bRiverCrossing)
	{
		AddBridge();
	}
	if (bTunnel)
	{
		AddTunnel();
	}
	if (GalleryLengthM > 0.f)
	{
		AddGallery();
	}
	if (OverpassFraction > 0.f)
	{
		AddOverpass();
	}
	AddParapet(ParapetStartFraction, ParapetEndFraction);

	FString Extra;
	if (bRiverCrossing)
	{
		Extra += FString::Printf(TEXT(", bridge at %.1f km"), RiverCrossingFraction * Length / 100000.f);
	}
	if (bTunnel)
	{
		Extra += FString::Printf(TEXT(", tunnel at %.1f km"), TunnelFraction * Length / 100000.f);
	}
	if (GalleryLengthM > 0.f)
	{
		Extra += FString::Printf(TEXT(", gallery at %.1f km with %.0f m underpass"),
			GalleryFraction * Length / 100000.f, UnderpassLengthM);
	}
	if (OverpassFraction > 0.f)
	{
		Extra += FString::Printf(TEXT(", bridge over the road at %.1f km"),
			OverpassFraction * Length / 100000.f);
	}
	if (ParapetEndFraction > ParapetStartFraction)
	{
		Extra += FString::Printf(TEXT(", concrete parapet %.1f-%.1f km"),
			ParapetStartFraction * Length / 100000.f, ParapetEndFraction * Length / 100000.f);
	}
	UE_LOG(LogTemp, Display, TEXT("WL road build: shoulder, %s, %d guard rail section(s) over %.1f km%s"),
		bSidewalks ? TEXT("sidewalk and drains") : TEXT("no sidewalk"), Rails, RailCm / 100000.f, *Extra);
}

bool AWLRoad::IsInRiver(float Distance, float Offset, float HalfSize) const
{
	const float Length = Spline->GetSplineLength();
	return RiverWidthM > 0.f
		&& Distance >= RiverStartFraction * Length && Distance <= RiverEndFraction * Length
		&& FMath::Abs(Offset - RiverOffsetM * 100.f) < RiverWidthM * 50.f + HalfSize;
}

UMaterialInterface* AWLRoad::ColorMaterial(const FLinearColor& Color, float Roughness)
{
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
	Material->SetScalarParameterValue(TEXT("RoughnessFactor"), Roughness);
	return Material;
}

void AWLRoad::AddRibbon(float WidthM, float ThicknessM, float TopOffsetM, UMaterialInterface* Material, float SegmentM, bool bDashed,
	float LateralOffsetM, float StartFraction, float EndFraction, const USplineComponent* Path)
{
	const USplineComponent* PathSpline = Path ? Path : Spline.Get();
	if (!PathSpline)
	{
		return;
	}
	const float Length = PathSpline->GetSplineLength();
	const int32 NumSegments = FMath::Max(1, FMath::CeilToInt(Length / (SegmentM * 100.f)));
	const float Step = Length / NumSegments;
	auto Heading = [PathSpline](float D) { return PathSpline->GetTangentAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D(); };
	// Offset along the tilted cross-section axis, not perpendicular: with thick ribbons
	// a perpendicular offset would push the top side forward on a slope (across the road).
	const FVector2D Offset(0.f, (TopOffsetM - ThicknessM * 0.5f) * 100.f);
	const FVector2D Scale(WidthM, ThicknessM); // cube cross-section is 1 m

	const float From = StartFraction * Length;
	// 60.2: an out and back course ends its geometry at the summit; a ribbon on a path of its own runs whole
	const float To = Path ? EndFraction * Length : FMath::Min(EndFraction * Length, GeometryEndCm(Length));
	int32 i = 0;
	for (float Start = 0.f; Start < Length - 1.f; ++i)
	{
		// Tight curves (hairpins) in shorter pieces, otherwise the spline meshes kink: at most 14° per piece, at least 1 m
		float End = Length - (Start + Step) < 100.f ? Length : Start + Step; // no remainder under 1 m at the seam
		if (End <= From || Start >= To)
		{
			Start = End; // outside the partial span: nothing to build, and nothing to subdivide
			continue;
		}
		while (End - Start > 200.f && FVector::DotProduct(Heading(Start), Heading(End)) < 0.97f)
		{
			End = Start + (End - Start) * 0.5f;
		}
		// Clipped to [From, To] instead of skipped: partial spans (tunnel, bridge) end exactly at their portals
		const float D0 = FMath::Max(Start, From);
		const float D1 = FMath::Min(End, To);
		Start = End;
		if ((bDashed && i % 2) || D1 - D0 < 1.f)
		{
			continue;
		}
		const float SegmentStep = D1 - D0;

		USplineMeshComponent* Segment = NewObject<USplineMeshComponent>(this, NAME_None, RF_Transient);
		Segment->SetStaticMesh(CubeMesh);
		Segment->SetMaterial(0, Material);
		Segment->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		// Markings and tracks cast no visible shadow. 98.9: neither does a masked ribbon (the shoulder): it lies 7 cm over the
		// ground with its side faces masked away, so its shadow would only be dither speckles in a low sun
		Segment->SetCastShadow(ThicknessM > 0.05f && !(Material && Material->GetBlendMode() == BLEND_Masked));
		const FVector Side0 = PathSpline->GetRightVectorAtDistanceAlongSpline(D0, ESplineCoordinateSpace::Local) * LateralOffsetM * 100.f;
		const FVector Side1 = PathSpline->GetRightVectorAtDistanceAlongSpline(D1, ESplineCoordinateSpace::Local) * LateralOffsetM * 100.f;
		Segment->SetStartAndEnd(
			PathSpline->GetLocationAtDistanceAlongSpline(D0, ESplineCoordinateSpace::Local) + Side0,
			PathSpline->GetTangentAtDistanceAlongSpline(D0, ESplineCoordinateSpace::Local).GetSafeNormal() * SegmentStep,
			PathSpline->GetLocationAtDistanceAlongSpline(D1, ESplineCoordinateSpace::Local) + Side1,
			PathSpline->GetTangentAtDistanceAlongSpline(D1, ESplineCoordinateSpace::Local).GetSafeNormal() * SegmentStep,
			false);
		Segment->SetStartScale(Scale, false);
		Segment->SetEndScale(Scale, false);
		Segment->SetStartOffset(Offset, false);
		Segment->SetEndOffset(Offset, false);
		Segment->SetupAttachment(RootComponent);
		Segment->RegisterComponent();
	}
}

void AWLRoad::BuildSamples()
{
	const float Length = Spline->GetSplineLength();
	const int32 Num = FMath::Max(8, FMath::CeilToInt(Length / 200.f)); // every 2 m
	SampleStep = Length / Num;
	Samples.SetNum(Num);
	SampleRights.SetNum(Num);
	for (int32 i = 0; i < Num; ++i)
	{
		Samples[i] = Spline->GetLocationAtDistanceAlongSpline(i * SampleStep, ESplineCoordinateSpace::Local);
		SampleRights[i] = Spline->GetRightVectorAtDistanceAlongSpline(i * SampleStep, ESplineCoordinateSpace::Local);
	}
	FRandomStream Rng(Seed * 31 + 7);
	NoiseOffset = FVector2D(Rng.FRandRange(0.f, 1000.f), Rng.FRandRange(0.f, 1000.f));
	BuildCoast();
}

void AWLRoad::BuildCoast()
{
	// Waterline = outer edge of the lap in +X as a cone: every road point pushes it forward up to its height, laterally
	// it recedes 1:2. Thus the road stays on land everywhere, and the sea flows around the ends of the lap as a cape.
	CoastX.Reset();
	if (SeaClearanceM <= 0.f)
	{
		return;
	}
	FBox2D Bounds(ForceInit);
	for (const FVector& S : Samples)
	{
		Bounds += FVector2D(S);
	}
	const float Margin = TerrainMarginM * 100.f + 100000.f; // landscape plus 1 km
	CoastY0 = Bounds.Min.Y - Margin;
	CoastX.Init(TNumericLimits<float>::Lowest(), FMath::CeilToInt((Bounds.GetSize().Y + 2.f * Margin) / 1000.f) + 2);
	for (int32 i = 0; i < CoastX.Num(); ++i)
	{
		const float Y = CoastY0 + i * 1000.f;
		for (const FVector& S : Samples)
		{
			CoastX[i] = FMath::Max(CoastX[i], S.X - 0.5f * FMath::Abs(S.Y - Y));
		}
	}
}

float AWLRoad::CoastDistance(const FVector2D& Location) const
{
	const float F = FMath::Clamp((Location.Y - CoastY0) / 1000.f, 0.f, CoastX.Num() - 1.001f);
	const int32 i = FMath::FloorToInt(F);
	// Headlands: waterline 0 to 30 m further out than the minimum distance
	const float Headland = 3000.f * (0.5f + 0.5f * FMath::PerlinNoise1D(Location.Y / 40000.f + NoiseOffset.X));
	// At least the transition to the road: the 1:2 cone shortens the distance across the waterline to 1/1.12,
	// the 10 m grid at the cone tips by up to 2.5 m
	const float Offset = FMath::Max(CoastOffsetM * 100.f, (RoadWidthM * 0.5f + FlatWidthM + BlendWidthM) * 112.f + 250.f);
	return Location.X - FMath::Lerp(CoastX[i], CoastX[i + 1], F - i) - Offset - Headland;
}

AWLRoad::FNearest AWLRoad::FindNearest(const FVector2D& Location) const
{
	// Search coarsely every 50 m, then finely around each coarse hit that is at most 50 m farther away than the best.
	// Exact even in hairpins: the true nearest point lies at most 25 m (along) next to a coarse point,
	// so that one is at most 25 m farther away than the best coarse one.
	constexpr int32 Coarse = 25;
	const int32 Num = Samples.Num();
	float BestCoarse = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Num; i += Coarse)
	{
		BestCoarse = FMath::Min(BestCoarse, FVector2D::DistSquared(Location, FVector2D(Samples[i])));
	}
	const float Limit = FMath::Square(FMath::Sqrt(BestCoarse) + 5000.f);
	int32 Best = 0;
	float BestDist = TNumericLimits<float>::Max();
	for (int32 Center = 0; Center < Num; Center += Coarse)
	{
		if (FVector2D::DistSquared(Location, FVector2D(Samples[Center])) > Limit)
		{
			continue;
		}
		for (int32 k = -Coarse; k <= Coarse; ++k)
		{
			const int32 i = (Center + k + Num) % Num; // the lap is closed
			const float D = FVector2D::DistSquared(Location, FVector2D(Samples[i]));
			if (D < BestDist)
			{
				BestDist = D;
				Best = i;
			}
		}
	}
	FNearest Result;
	Result.Distance = FMath::Sqrt(BestDist);
	Result.RoadZ = Samples[Best].Z;
	// 60.3: the terrain beside a shaped course must not jump where the nearest sample changes from one
	// switchback to the next, and the raw nearest height does exactly that (measured: 100 m steps at the
	// borders between two legs). A distance-weighted mean over the whole course, taken every 200 m, is
	// continuous, so the ground keeps its slope. Every other world skips the pass and keeps the jump
	if (ShapePoints.Num() >= 3)
	{
		double SumW = 0.0;
		double SumH = 0.0;
		for (int32 i = 0; i < Num; i += Coarse * 4)
		{
			const double D2 = FVector2D::DistSquared(Location, FVector2D(Samples[i]));
			// 1 / (d² + (50 m)²)²: half weight at 50 m, about a three-hundredth at 200 m, so the far end of
			// a 50 km course adds nothing to a valley floor
			const double W = 1.0 / FMath::Square(D2 + 25000000.0);
			SumW += W;
			SumH += W * Samples[i].Z;
		}
		Result.SmoothZ = static_cast<float>(SumH / SumW);
	}
	else
	{
		Result.SmoothZ = Result.RoadZ;
	}
	Result.Signed = FVector2D::DotProduct(Location - FVector2D(Samples[Best]), FVector2D(SampleRights[Best]).GetSafeNormal());
	Result.Along = Best * SampleStep;
	return Result;
}

float AWLRoad::TerrainHeight(const FVector2D& Location, bool bBranches) const
{
	if (Samples.IsEmpty())
	{
		return 0.f;
	}
	const FNearest Near = FindNearest(Location);

	// Natural terrain: two octaves of hills, mountains farther away
	const FVector2D P = Location / (HillScaleM * 100.f) + NoiseOffset;
	float Natural = HillAmplitudeM * 100.f * (FMath::PerlinNoise2D(P) + 0.5f * FMath::PerlinNoise2D(P * 2.1f + 17.f));
	if (MountainHeightM > 0.f)
	{
		const float Grow = FMath::SmoothStep(MountainStartM * 100.f, (MountainStartM + 900.f) * 100.f, Near.Distance);
		const float Ridges = 0.6f + 0.4f * FMath::PerlinNoise2D(Location / 120000.f + NoiseOffset * 1.7f);
		Natural += MountainHeightM * 100.f * Grow * Ridges;
	}
	// Dunes (23.3): ridged noise gives long crests instead of the round hills above. Squared, so the
	// troughs stay wide and the crests narrow.
	if (DuneHeightM > 0.f)
	{
		const FVector2D Q = Location / (DuneScaleM * 100.f) + NoiseOffset * 0.37f;
		const float Crest = 1.f - FMath::Abs(FMath::PerlinNoise2D(Q));
		Natural += DuneHeightM * 100.f * Crest * Crest;
	}
	// Lift and pass first: Oasis.FlatCm is an absolute height from the spline, so the basin has to be
	// flattened towards it after the world offsets are in
	Natural += PassHeight(Location.Size()) + TerrainLift;
	// Oases (23.3): flat basin, otherwise the pond would cut into a dune
	for (const FOasis& Oasis : OasisSpots)
	{
		const float Flat = 1.f - FMath::SmoothStep(Oasis.RadiusCm, Oasis.RadiusCm + 3000.f,
			static_cast<float>(FVector2D::Distance(Location, Oasis.Center)));
		Natural = FMath::Lerp(Natural, Oasis.FlatCm, Flat);
	}

	// Coast: beach in sections (up to 30 m at 3 %, gentler slope beyond) or cliff (56°, steeper the 2 m grid jags); under water
	// flat sand bottom or steep drop, at most 30 m deep. Only the natural terrain, the road stays.
	if (!CoastX.IsEmpty())
	{
		const float Cliff = FMath::SmoothStep(-0.15f, 0.15f, FMath::PerlinNoise1D(Location.Y / 90000.f + NoiseOffset.Y));
		const float D = CoastDistance(Location);
		const float Beach = FMath::Max(3000.f * (1.f - Cliff), 300.f); // even under cliffs a flat 3 m fringe at the water
		const float Inland = FMath::Max(-D, 0.f);
		const float Shore = FMath::Min(Inland, Beach) * 0.03f + FMath::Max(Inland - Beach, 0.f) * FMath::Lerp(0.35f, 1.5f, Cliff)
			- FMath::Min(FMath::Max(D, 0.f) * FMath::Lerp(0.05f, 1.f, Cliff), 3000.f);
		// Inland at least 1 m above the sea, otherwise the hollows of the hills would fill up
		Natural = FMath::Min(FMath::Max(Natural, 100.f), Shore);
	}

	// Flat next to the road at road height, then a soft transition into the terrain
	const float Edge = (RoadWidthM * 0.5f + FlatWidthM) * 100.f;
	// 60.3: a shaped course climbs a real pass, and the ground under it is no plate at sea level. The slope
	// beside the road takes the smoothed height of the road and falls away at 35 %, so every hairpin keeps
	// its shelf; the noise keeps it from looking like a ruled surface
	if (ShapePoints.Num() >= 3)
	{
		const float Beyond = FMath::Max(Near.Distance - Edge, 0.f) / 100.f;
		// 60.6: the coarse octave alone is 300 m long and reads as a ruled surface over the first metres
		// beside the road; the second one is four times shorter at half the amplitude, so the embankment
		// has bumps instead of a straight edge
		const float Bumps = FMath::PerlinNoise2D(P) + 0.5f * FMath::PerlinNoise2D(P * 4.f + 19.f);
		Natural = Near.SmoothZ - FMath::Min(Beyond * 35.f, 30000.f) + HillAmplitudeM * 100.f * Bumps;
	}
	const float Blend = FMath::SmoothStep(Edge, Edge + BlendWidthM * 100.f, Near.Distance);
	float Z = FMath::Lerp(Near.RoadZ - GroundBelowRoadCm, Natural, Blend);

	// 51.4: the side paths get the same flat corridor, otherwise they keep a 15 to 40 cm gap over bumpy
	// ground and at the junction look like they float in and out of the other road. A forest trail follows
	// the ground by design, so it stays out. The corridor stops at the lap's own corridor (WLBranchCorridorZ),
	// where the side path itself lies 2 cm above the lap's asphalt; in the lap's blend band it holds where the
	// side path is nearer than the lap (98.8, WLBranchCorridorBlend).
	if (bBranches && !bBranchTrail && !BranchSamples.IsEmpty())
	{
		const FWLBranchNear Branch = WLBranchNearest(BranchSamples, BranchSampleRanges, Location);
		const float BranchBlend = FMath::SmoothStep(Edge, Edge + BlendWidthM * 100.f, Branch.Distance);
		Z = WLBranchCorridorZ(Z, WLBranchCorridorBlend(Blend, Near.Distance, Branch.Distance, RoadWidthM * 50.f, Edge),
			Branch.RoadZ - GroundBelowRoadCm, BranchBlend);
	}

	// River bed 1.5 m deep with shallow banks
	if (RiverWidthM > 0.f)
	{
		const float Length = Spline->GetSplineLength();
		if (Near.Along >= RiverStartFraction * Length && Near.Along <= RiverEndFraction * Length)
		{
			const float FromCenter = FMath::Abs(Near.Signed - RiverOffsetM * 100.f);
			const float Half = RiverWidthM * 50.f;
			Z = FMath::Lerp(Near.RoadZ - 150.f, Z, FMath::SmoothStep(Half - 200.f, Half + 50.f, FromCenter));
		}
	}

	// Harbor basin: bottom 6 m below the road, only inside the quay walls
	if (HarborFraction >= 0.f && FMath::Abs(Near.Along - HarborFraction * Spline->GetSplineLength()) < HarborHalfCm
		&& Near.Signed > HarborNearCm() && Near.Signed < HarborFarCm())
	{
		Z = FMath::Min(Z, Near.RoadZ - 600.f);
	}

	// Tunnel: steep slopes on both sides of the tube, the road runs in the cutting.
	// ponytail: no terrain above the ceiling, a heightfield would otherwise fill the tube; that would need landscape holes
	if (bTunnel)
	{
		const float Length = Spline->GetSplineLength();
		const float AlongMask = 1.f - FMath::SmoothStep(TunnelLengthM * 50.f, TunnelLengthM * 50.f + 4000.f,
			FMath::Abs(MirrorToAscent(Near.Along) - MirrorToAscent(TunnelFraction * Length)));
		// Slope from 1.8 m next to the wall, after 100 m it fades back into the terrain (side path, lap interior)
		const float SideMask = FMath::SmoothStep((RoadWidthM * 0.5f + 1.8f) * 100.f, (RoadWidthM * 0.5f + 12.f) * 100.f,
			FMath::Abs(Near.Signed)) * (1.f - FMath::SmoothStep(10000.f, 15000.f, FMath::Abs(Near.Signed)));
		Z = FMath::Lerp(Z, FMath::Max(Z, Near.RoadZ + 1400.f), AlongMask * SideMask); // unchanged outside the mask
	}

	// Stream across the road: straight bed 2 m deep with shallow banks, fades into the terrain after 25 m
	if (bRiverCrossing)
	{
		const FVector2D Rel = Location - FVector2D(CrossingCenter);
		const FVector2D Dir = FVector2D(CrossingDir);
		const FVector2D Perp(-Dir.Y, Dir.X);
		const float Across = FMath::Abs(FVector2D::DotProduct(Rel, Perp));   // distance along the road
		const float Along = FMath::Abs(FVector2D::DotProduct(Rel, Dir));    // lateral, length of the stream
		const float Half = RiverCrossingWidthM * 50.f;
		const float AcrossMask = 1.f - FMath::SmoothStep(Half - 600.f, Half + 300.f, Across);
		const float AlongMask = 1.f - FMath::SmoothStep(StreamHalfCm, StreamHalfCm + 1500.f, Along);
		Z = FMath::Lerp(CrossingCenter.Z - 200.f, Z, 1.f - AcrossMask * AlongMask);
	}
	return Z;
}

void AWLRoad::BakeLandscape()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (!World || Samples.IsEmpty())
	{
		return;
	}
	if (Landscape)
	{
		World->DestroyActor(Landscape);
		Landscape = nullptr;
	}
	if (bStation)
	{
		// 26.1 Outside the station there is nothing: the deck ring carries the road, the void shows the stars
		return;
	}

	const FBox2D Bounds = LandscapeBounds();

	// Landscape size in whole components: 2 x 2 sections of 63 quads
	constexpr int32 SubsectionQuads = 63;
	constexpr int32 NumSubsections = 2;
	constexpr int32 ComponentQuads = SubsectionQuads * NumSubsections;
	const float Quad = LandscapeQuadM * 100.f;
	const int32 QuadsX = FMath::CeilToInt(Bounds.GetSize().X / Quad / ComponentQuads) * ComponentQuads;
	const int32 QuadsY = FMath::CeilToInt(Bounds.GetSize().Y / Quad / ComponentQuads) * ComponentQuads;
	const int32 NX = QuadsX + 1;
	const int32 NY = QuadsY + 1;

	TArray<float> Heights;
	Heights.SetNumUninitialized(NX * NY);
	ParallelFor(NY, [&](int32 Y)
	{
		for (int32 X = 0; X < NX; ++X)
		{
			Heights[Y * NX + X] = TerrainHeight(Bounds.Min + FVector2D(X, Y) * Quad);
		}
	});

	// Heights as uint16 around the middle; ScaleZ so that the whole range fits in
	float MinZ = TNumericLimits<float>::Max();
	float MaxZ = TNumericLimits<float>::Lowest();
	for (const float Z : Heights)
	{
		MinZ = FMath::Min(MinZ, Z);
		MaxZ = FMath::Max(MaxZ, Z);
	}
	const float MidZ = (MinZ + MaxZ) * 0.5f;
	const float ScaleZ = FMath::Max(50.f, (MaxZ - MidZ) / 240.f); // 256 local units = the whole uint16 range
	TArray<uint16> HeightData;
	HeightData.SetNumUninitialized(NX * NY);
	for (int32 i = 0; i < Heights.Num(); ++i)
	{
		HeightData[i] = LandscapeDataAccess::GetTexHeight((Heights[i] - MidZ) / ScaleZ);
	}

	FActorSpawnParameters Params;
	Params.Name = TEXT("WLLandscape");
	Params.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
	// ponytail: rotation and scale of the road actor are ignored (build_maps places it at the origin)
	const FVector Location = GetActorLocation() + FVector(Bounds.Min, MidZ);
	ALandscape* NewLandscape = World->SpawnActor<ALandscape>(Location, FRotator::ZeroRotator, Params);
	NewLandscape->SetActorScale3D(FVector(Quad, Quad, ScaleZ));
	NewLandscape->LandscapeMaterial = LandscapeMaterial;

	TMap<FGuid, TArray<uint16>> HeightPerLayer;
	HeightPerLayer.Add(FGuid(), MoveTemp(HeightData));
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayers;
	MaterialLayers.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());
	NewLandscape->Import(FGuid::NewGuid(), 0, 0, QuadsX, QuadsY, NumSubsections, SubsectionQuads, HeightPerLayer, nullptr,
		MaterialLayers, ELandscapeImportAlphamapType::Additive, MakeArrayView<const FLandscapeLayer>({}));
	NewLandscape->CreateLandscapeInfo();
	Landscape = NewLandscape;
	UE_LOG(LogTemp, Display, TEXT("WL landscape %d x %d quads, z %.0f..%.0f m, scale z %.1f"), QuadsX, QuadsY, MinZ / 100.f, MaxZ / 100.f, ScaleZ);
#endif
}

FBox2D AWLRoad::LandscapeBounds() const
{
	FBox2D Bounds(ForceInit);
	for (const FVector& S : Samples)
	{
		Bounds += FVector2D(S);
	}
	return Bounds.ExpandBy(TerrainMarginM * 100.f);
}

float AWLRoad::LandscapeHeight(const FVector2D& Location, const FBox2D& Bounds, FLandscapeCell* Cells,
	int32 NumCells) const
{
	// The same grid BakeLandscape samples, and the same split of a quad into two triangles: the fixed
	// diagonal from corner (0,0) to (1,1), as the engine renders and collides every landscape quad. Do not
	// make the diagonal depend on the heights — the check that found this in the baked map could not tell
	// the two apart, and a split that follows the heights brings back the pieces hanging over the edge
	const float Quad = LandscapeQuadM * 100.f;
	const FVector2D Grid = (Location - Bounds.Min) / Quad;
	const FIntPoint Key(FMath::Max(0, FMath::FloorToInt(Grid.X)), FMath::Max(0, FMath::FloorToInt(Grid.Y)));
	FLandscapeCell Local;
	if (!Cells || NumCells <= 0)
	{
		Cells = &Local;
		NumCells = 1;
	}
	FLandscapeCell* Cell = &Cells[0];
	for (int32 I = 0; I < NumCells; ++I)
	{
		if (Cells[I].Key == Key)
		{
			Cell = &Cells[I];
			break;
		}
		if (Cells[I].Key.X < 0)
		{
			Cell = &Cells[I]; // unused: take it if no probe of this piece has read the cell yet
		}
	}
	if (Cell->Key != Key)
	{
		Cell->Key = Key;
		const FVector2D Corner = Bounds.Min + FVector2D(Key.X * Quad, Key.Y * Quad);
		Cell->Corners[0] = TerrainHeight(Corner);
		Cell->Corners[1] = TerrainHeight(Corner + FVector2D(Quad, 0.f));
		Cell->Corners[2] = TerrainHeight(Corner + FVector2D(0.f, Quad));
		Cell->Corners[3] = TerrainHeight(Corner + FVector2D(Quad, Quad));
	}
	const float U = FMath::Clamp(Grid.X - Key.X, 0.f, 1.f);
	const float V = FMath::Clamp(Grid.Y - Key.Y, 0.f, 1.f);
	const float H00 = Cell->Corners[0];
	const float H10 = Cell->Corners[1];
	const float H01 = Cell->Corners[2];
	const float H11 = Cell->Corners[3];
	if (U >= V)
	{
		return H00 + U * (H10 - H00) + V * (H11 - H10);
	}
	return H00 + V * (H01 - H00) + U * (H11 - H01);
}

void AWLRoad::Scatter()
{
	// Build() runs from OnConstruction and again from BeginPlay: the recorded walls must not pile up
	BuildingWalls.Reset();
	// Separate because the cull distance applies per component: a mesh that occurs in both kinds of
	// layers must not be shortened as a whole to ground cover view distance.
	TMap<UStaticMesh*, TArray<FTransform>> Instances;
	TMap<UStaticMesh*, TArray<FTransform>> GroundInstances;
	TMap<UStaticMesh*, UMaterialInterface*> LayerMaterial; // 23.4: what to put on the instances of that mesh
	const int32 Detail = WLDetail::Get();
	const int32 Life = WLLife::Get();
	const FBox2D TerrainB = LandscapeBounds(); // 81.1: the grid of the bake, once for all probes below

	// One pass along one road: the lap (Branch = INDEX_NONE) or a side path. With bScatterBranches the side
	// paths get their own trees and houses, so a place loop does not lie bare in the fields.
	auto ScatterAlong = [&](USplineComponent* Path, int32 Branch, const FWLScatterLayer& Layer, int32 LayerIndex, float Density,
		const FWLRoadsideZone* Zone)
	{
		const bool bMain = Branch == INDEX_NONE;
		const float Length = Path->GetSplineLength();
		// 60.2: on an out and back course the way back lies on the way out, so decorating it would put every
		// tree and house twice on the same spot — twice the instances for the same look
		const float End = bMain ? GeometryEndCm(Length) : Length;
		// 71.5: the zone's marks and the length of its fade at both ends; a zone shorter than two fades clamps
		// the fade so a ramp never runs past the mark it belongs to
		const float ZoneStart = Zone ? Zone->StartFraction * Length : 0.f;
		const float ZoneEnd = Zone ? Zone->EndFraction * Length : 0.f;
		const float Fade = Zone ? FMath::Min(Zone->FadeFraction * Length, 0.5f * (ZoneEnd - ZoneStart)) : 0.f;
		// Each side path gets its own stream, so the places do not repeat the same tree pattern
		FRandomStream Rng(Seed * 7919 + LayerIndex + (bMain ? 0 : 1000003 * (Branch + 1)));
		// 79.4: a row of aligned buildings is spaced by the largest piece of the layer, not by the piece just
		// placed: the step only applies to the next one, so a small house was followed by a large one standing
		// inside it. The 7-to-11 scale of the cube facades rarely showed it, the real houses of the villages did
		float AlignedGap = 0.f;
		if (Layer.bAlignToRoad && !Layer.bAlongRoad && !Layer.bRun)
		{
			for (UStaticMesh* Piece : Layer.Meshes)
			{
				if (Piece)
				{
					const FBoxSphereBounds B = Piece->GetBounds();
					// Pivot included, like Reach below: a mesh with a shifted origin reaches further than its extent
					AlignedGap = FMath::Max(AlignedGap,
						FMath::Max(FMath::Abs(B.Origin.X) + B.BoxExtent.X, FMath::Abs(B.Origin.Y) + B.BoxExtent.Y)
						* Layer.MaxScale);
				}
			}
			AlignedGap = AlignedGap * 2.f + 200.f;
		}
		for (const float Side : { -1.f, 1.f })
		{
			if (Layer.bOneSide && Side < 0.f)
			{
				continue; // 87.5: one row on the right (+Right vector) only
			}
			float Step = 0.f;
			for (float D = Rng.FRandRange(0.f, Layer.SpacingM * 100.f); D < End; D += Step)
			{
				// 78.1: a run of fence panels or barriers is laid piece by piece, so its step is fixed — the
				// liveliness factor and the 0.5-1.5 jitter would open gaps or overlap the pieces
				Step = Layer.bRun ? Layer.SpacingM * 100.f
					: Layer.SpacingM * 100.f * Rng.FRandRange(0.5f, 1.5f) / Density;
				UStaticMesh* Mesh = Layer.Meshes[Rng.RandRange(0, Layer.Meshes.Num() - 1)];
				if (!Mesh || D < Layer.StartFraction * Length || D > Layer.EndFraction * Length)
				{
					continue;
				}
				// 71.5: the zone's decor stands between its marks, ramping up before the start and down before
				// the end — at a shared mark the outgoing and the incoming zone cross-fade, so a tree line frays
				// into the scree instead of both stopping on one straight seam
				if (Zone)
				{
					const float KeepStart = Zone->bFadeIn ? ZoneStart - Fade : ZoneStart;
					if (D < KeepStart)
					{
						continue;
					}
					if (D > ZoneEnd)
					{
						break; // nothing of this zone lies further along
					}
					float Ramp = 1.f;
					if (Zone->bFadeIn && Fade > 0.f && D < ZoneStart)
					{
						Ramp = (D - KeepStart) / Fade;
					}
					else if (Zone->bFadeOut && Fade > 0.f && D > ZoneEnd - Fade)
					{
						Ramp = (ZoneEnd - D) / Fade;
					}
					if (Ramp < 1.f && Rng.FRand() > Ramp)
					{
						continue;
					}
				}
				const float Scale = Rng.FRandRange(Layer.MinScale, Layer.MaxScale);
				const float ScaleZ = Scale * Rng.FRandRange(Layer.HeightStretch.X, Layer.HeightStretch.Y);
				const FBoxSphereBounds Bounds = Mesh->GetBounds();
				const float HalfSize = FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y) * Scale;
				// Overhang including pivot offset: a mesh with a shifted origin would otherwise protrude into the road.
				// 78.1: a piece that lies along the road reaches towards it with its depth only, its length runs
				// along the kerb — measuring the length too would push cars and fence panels a metre extra out
				const float Depth = FMath::Abs(Bounds.Origin.Y) + Bounds.BoxExtent.Y;
				const float Reach = (Layer.bAlongRoad ? Depth
					: FMath::Max(FMath::Abs(Bounds.Origin.X) + Bounds.BoxExtent.X, Depth)) * Scale;
				if (AlignedGap > 0.f)
				{
					Step = FMath::Max(Step, AlignedGap); // buildings not inside each other
				}
				// Ground cover gets 1 m clearance to the asphalt, otherwise fronds hang over the roadway
				const float Clearance = Layer.bGroundCover ? 100.f : 0.f;
				const float Width = bBranchTrail ? TrailWidthM : RoadWidthM;
				const float Offset = Width * 50.f + Reach + Clearance + Rng.FRandRange(Layer.MinOffsetM, Layer.MaxOffsetM) * 100.f;
				// Tunnel, river and sidewalks only exist along the lap
				// No street furniture in the tunnel: a lamppost or hydrant would stand in the wall
				if (bMain && bTunnel && FMath::Abs(D - TunnelFraction * Length) < TunnelLengthM * 50.f
					&& Offset < (RoadWidthM * 0.5f + 2.4f) * 100.f)
				{
					continue;
				}
				// 74.4: the same for the Pordoi works, measured at the near edge of the piece: a fir grows
				// through the bridge deck, a stone through the parapet, a bush through the gallery wall
				if (bMain && Offset - Reach < PordoiClearanceCm(D))
				{
					continue;
				}
				if (bMain && Side > 0.f && IsInRiver(D, Offset, HalfSize))
				{
					continue;
				}

				FVector Location = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
					+ Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Offset * Side;
				// Side paths are roads of their own: skip decor there (500 cm for the 10 m grid of the points).
				// Along a side path itself only the asphalt of that road counts, so the gate where the ring
				// crosses its own approach stays free without culling the decor beside the path.
				if (NearBranch(Location, Width * 50.f + Reach + Clearance + 500.f, Branch, Width * 50.f))
				{
					continue;
				}
				// Another piece of the lap (neighboring leg of a hairpin) lies closer than the road itself.
				// Ground cover may grow in a soft clearing, but only low green: a 3-4 m fern hides the bridge deck
				const bool bTall = Bounds.BoxExtent.Z * 2.f * ScaleZ > 150.f;
				const float CentreRoadCm = FindNearest(FVector2D(Location)).Distance; // 76.3: the corner test below reuses it
				if (IsInCrossing(Location, Reach + Clearance) || CentreRoadCm < RoadWidthM * 50.f + Reach + Clearance
					|| KeepOut.ContainsByPredicate([&](const FVector& K) { return FVector2D::Distance(FVector2D(Location), FVector2D(K)) < K.Z + Reach; })
					|| (SoftKeepOut.ContainsByPredicate([&](const FVector& K) { return FVector2D::Distance(FVector2D(Location), FVector2D(K)) < K.Z + Reach; })
						&& (!Layer.bGroundCover || bTall)))
				{
					continue;
				}
				// 73.2: the sea test comes before the yaw is drawn, so the random sequence of a world with a
				// coast stays exactly as it was before the probe below changed
				const float CentreZ = TerrainHeight(FVector2D(Location));
				if (!CoastX.IsEmpty() && CentreZ < 150.f)
				{
					continue; // nothing into the sea or onto the beach (sand up to SnowStartM 1.5 m in MI_Ground_Coast)
				}
				// 73.3: the tree line. Above 1 900 m the slope carries rock and cushions, no wood — without
				// this the scan of the wood followed a crest that rises above the zone's scree and stood
				// against the sky. Like the sea test it comes before the yaw is drawn, so a world without a
				// limit keeps its random sequence exactly
				if ((Layer.MinHeightM > 0.f && CentreZ < Layer.MinHeightM * 100.f)
					|| (Layer.MaxHeightM > 0.f && CentreZ > Layer.MaxHeightM * 100.f))
				{
					continue;
				}
				const float RoadYaw = Path->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw;
				// 78.1: along the road exactly, so cars, barriers and fence panels form a line instead of a quarter turn pattern
				const float Yaw = Layer.bAlongRoad ? RoadYaw
					: Layer.bAlignToRoad ? RoadYaw + 90.f * Rng.RandRange(0, 3) : Rng.FRandRange(0.f, 360.f);
				// On a slope, place at the lowest point under the object so that nothing floats. 73.2: the
				// corners of the turned footprint are probed, pivot included — a square around the centre misses
				// the downhill end of a 12 m wall, which then hangs over the slope
				const float Turn = FMath::DegreesToRadians(Yaw);
				const float CosTurn = FMath::Cos(Turn), SinTurn = FMath::Sin(Turn);
				const FVector2D Pivot(Bounds.Origin.X * Scale, Bounds.Origin.Y * Scale);
				const FVector2D Half(Bounds.BoxExtent.X * Scale, Bounds.BoxExtent.Y * Scale);
				// 81.1: placed on the surface the baked landscape really has, not on TerrainHeight: the
				// landscape is a 4 m grid interpolated over its quads, and beside a cliff that lies metres
				// below the analytic height, so the piece would hang in the air
				const FVector2D Place(Location.X, Location.Y);
				// 81.1: the five probes of one piece land in one or two cells of the 4 m grid; the scratch
				// keeps their corner heights, so a cell is read once instead of once per probe
				FLandscapeCell Cells[5];
				float GroundZ = LandscapeHeight(Place, TerrainB, Cells, UE_ARRAY_COUNT(Cells));
				// 76.3: the test above measures the centre with the larger half side, but a turned piece reaches
				// further with its corner, and on the inside of a bend the road curves towards it — a boulder lay
				// over the edge line of the Sella at km 18.76. Only a piece whose turned corner can reach the
				// asphalt pays for the four extra lookups; skipping it after the yaw keeps the random sequence
				const float RoadHalf = RoadWidthM * 50.f;
				const bool bProbeCorners = CentreRoadCm < RoadHalf + Pivot.Size() + Half.Size();
				bool bOnRoad = false;
				for (const FVector2D& Corner : { FVector2D(Half.X, Half.Y), FVector2D(-Half.X, Half.Y), FVector2D(Half.X, -Half.Y), FVector2D(-Half.X, -Half.Y) })
				{
					const FVector2D CornerOff = Pivot + Corner;
					const FVector2D Turned(CornerOff.X * CosTurn - CornerOff.Y * SinTurn, CornerOff.X * SinTurn + CornerOff.Y * CosTurn);
					GroundZ = FMath::Min(GroundZ, LandscapeHeight(Place + Turned, TerrainB, Cells, UE_ARRAY_COUNT(Cells)));
					bOnRoad = bOnRoad || (bProbeCorners && FindNearest(Place + Turned).Distance < RoadHalf);
				}
				if (bOnRoad)
				{
					continue;
				}
				Location.Z = GroundZ - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * ScaleZ - 5.f; // bottom edge on the ground
				if (bMain && bSidewalks && Offset < (RoadWidthM * 0.5f + 2.3f) * 100.f)
				{
					Location.Z += 11.f + GroundBelowRoadCm; // stands on the slabs (11 cm above the asphalt)
				}

				(Layer.bGroundCover ? GroundInstances : Instances).FindOrAdd(Mesh)
					.Add(FTransform(FRotator(0.f, Yaw, 0.f), Location, FVector(Scale, Scale, ScaleZ)));
				// 95.3: remember the face that looks at the street, so the wall boards and graffiti can hang on
				// the wall the scatter really built (a fixed offset cannot meet fronts that stand 13–20.5 m out)
				// Aligned layers are the house rows; a tree can be 10 m tall and reach 6 m out as well, but it is
				// scattered with a random yaw and has no wall to hang a board on
				if (bMain && bRaceCourse && Layer.bAlignToRoad && !Layer.bGroundCover
					&& Bounds.BoxExtent.Z * 2.f * ScaleZ > 800.f && Reach > 400.f)
				{
					const FVector Right = Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
						.GetSafeNormal2D();
					const float NormalYaw = (Right * Side).Rotation().Yaw;
					// The face towards the street lies at the box's half extent along that normal, not at Reach: a
					// block turned with its long side to the road reaches 3 m less than its widest direction
					const float FaceTurn = FMath::DegreesToRadians(Yaw - NormalYaw);
					const float FaceHalf = FMath::Abs(Bounds.BoxExtent.X * FMath::Cos(FaceTurn))
						+ FMath::Abs(Bounds.BoxExtent.Y * FMath::Sin(FaceTurn));
					// Only the street front row: the works in the second row stand 47 m out, the skyline cubes at
					// 170 m and further — a board there would hang behind the houses or out in the fields
					if (Offset - FaceHalf * Scale <= 2000.f)
					{
						FWLBuildingWall& Wall = BuildingWalls.AddDefaulted_GetRef();
						Wall.Face = Location - Right * Side * FaceHalf * Scale;
						Wall.RoadYaw = RoadYaw;
						Wall.NormalYaw = NormalYaw;
					}
				}
				if (Layer.Material)
				{
					LayerMaterial.FindOrAdd(Mesh) = Layer.Material;
				}
			}
		}
	};

	for (int32 LayerIndex = 0; LayerIndex < ScatterLayers.Num(); ++LayerIndex)
	{
		const FWLScatterLayer& Layer = ScatterLayers[LayerIndex];
		if (Layer.Meshes.IsEmpty() || Layer.SpacingM <= 0.f)
		{
			continue;
		}
		// 23.5: liveliness thins or thickens the decor; buildings keep their spacing (street fronts stay closed)
		const float Density = (Layer.bGroundCover ? WLDetail::GroundCoverDensity(Detail) : 1.f)
			* (Layer.bAlignToRoad ? 1.f : WLLife::Factor(Life));
		ScatterAlong(Spline, INDEX_NONE, Layer, LayerIndex, Density, nullptr);
		if (bScatterBranches && Layer.bBranches)
		{
			for (int32 b = 0; b < BranchSplines.Num(); ++b)
			{
				ScatterAlong(BranchSplines[b], b, Layer, LayerIndex, Density, nullptr);
			}
		}
	}

	// 71.5: the zones of the lap, each with its own decor. Every zone is a stretch of the lap, so only the lap
	// carries them; the worlds that use zones (the Sella ring) have no side paths
	int32 SeedIndex = ScatterLayers.Num();
	for (int32 ZoneIndex = 0; ZoneIndex < RoadsideZones.Num(); ++ZoneIndex)
	{
		const FWLRoadsideZone& Zone = RoadsideZones[ZoneIndex];
		if (Zone.EndFraction <= Zone.StartFraction)
		{
			continue;
		}
		for (int32 LayerIndex = 0; LayerIndex < Zone.Layers.Num(); ++LayerIndex)
		{
			const FWLScatterLayer& Layer = Zone.Layers[LayerIndex];
			if (Layer.Meshes.IsEmpty() || Layer.SpacingM <= 0.f)
			{
				continue;
			}
			const float Density = (Layer.bGroundCover ? WLDetail::GroundCoverDensity(Detail) : 1.f)
				* (Layer.bAlignToRoad ? 1.f : WLLife::Factor(Life));
			// Own stream per zone and layer: the same seed would put the trees of every zone on the same steps
			ScatterAlong(Spline, INDEX_NONE, Layer, ++SeedIndex, Density, &Zone);
		}
	}

	auto MakeComponents = [this, Detail, &LayerMaterial](const TMap<UStaticMesh*, TArray<FTransform>>& Map, bool bGround)
	{
		for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Map)
		{
			UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Pair.Key);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			if (UMaterialInterface* const* Material = LayerMaterial.Find(Pair.Key))
			{
				Comp->SetMaterial(0, *Material);
			}
			const float CullM = bGround ? WLDetail::GroundCoverCullM(Detail) : 6000.f; // 6 km for background mountains
			Comp->SetCullDistances(CullM * 50.f, CullM * 100.f);
			Comp->SetupAttachment(RootComponent);
			Comp->RegisterComponent();
			// Per-instance scale for the material, e.g. so that facade windows do not grow with it
			Comp->SetNumCustomDataFloats(3);
			Comp->AddInstances(Pair.Value, false);
			for (int32 i = 0; i < Pair.Value.Num(); ++i)
			{
				const FVector S = Pair.Value[i].GetScale3D();
				Comp->SetCustomData(i, { float(S.X), float(S.Y), float(S.Z) });
			}
		}
	};
	for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Structures)
	{
		Instances.FindOrAdd(Pair.Key).Append(Pair.Value);
	}
	MakeComponents(Instances, false);
	MakeComponents(GroundInstances, true);
	// 73.1: the counts of what the scatter built, so a new layer can be weighed against the frame budget
	int32 InstanceCount = 0, GroundCount = 0;
	for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Instances)
	{
		InstanceCount += Pair.Value.Num();
	}
	for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : GroundInstances)
	{
		GroundCount += Pair.Value.Num();
	}
	UE_LOG(LogTemp, Display, TEXT("WL decor: %d meshes, %d instances, %d ground cover pieces"),
		Instances.Num() + GroundInstances.Num(), InstanceCount, GroundCount);
}
