#include "WLRoad.h"
#include "WLLook.h"
#include "HAL/IConsoleManager.h"
#include "Algo/BinarySearch.h"
#include "Algo/MinElement.h"
#include "Algo/MaxElement.h"
#include "Algo/Reverse.h"
#include "WLParallel.h"
#include "Components/SplineComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "WLDetail.h"
#include "WLHouseRow.h"
#include "WLLife.h"
#include "WLNeon.h"
#include "WLPowerUp.h"
#include "WLSettings.h"
#include "WLRelief.h"
#include "WLSoftGround.h"
#include "WLCanopy.h"
#include "WLDesert.h"
#include "WLTransit.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeInfo.h"
#include "LandscapeDataAccess.h"
#include "LandscapeLayerInfoObject.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#if WITH_EDITOR
#include "LandscapeEdit.h" // FLandscapeEditDataInterface; game builds do not have this header's Foliage include
#endif
#include "UObject/ConstructorHelpers.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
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
	// 106.17: in the game the level load runs OnConstruction and BeginPlay Builds the road deterministically
	// again; the scatter alone takes about 75 s per build on Coast. The game builds once (BeginPlay, which runs
	// before GameMode::StartPlay spawns the rider); the editor world keeps the construction build for the
	// preview and the map build step. Tests spawn the road without BeginPlay and call Build() themselves.
	const UWorld* World = GetWorld();
	if (World && World->IsGameWorld())
	{
		return;
	}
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
	if (IConsoleVariable* Edge = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite.MaxPixelsPerEdge")))
	{
		Edge->Set(WLLook::NanitePixels(GetWorld()->GetMapName()), ECVF_SetByCode); // every world, or the last one's value stays
	}
	// Generated components are transient, so rebuild them in game (the seed makes it deterministic)
	Build();
}

void AWLRoad::Build()
{
	// Everything except the spline is generated and rebuilt. Via GetComponents, so that copies too
	// (e.g. on start in the editor) do not keep old parts.
	// Discard pointers to the moving ones first, the components will be destroyed right away
	Birds.Reset();
	Sailing.Reset();
	Flags.Reset();
	Cars.Reset();
	CarLights[0] = CarLights[1] = nullptr; // 117.2
	Animals.Reset();
	RailCars.Reset(); // 113.4
	SceneSpots.Reset(); // 117.3
	Airship = nullptr; // 117.4
	NeonHumSpots.Reset();
	NeonBarSpots.Reset();
	OrbitShips.Reset(); // 26.6 same: PoseStationMoving runs in Tick even when no station is built
	DeckRovers.Reset(); // 27.3 same: a rover pointer must not outlive its components
	StationDrift.Reset(); // 124
	StationDrones.Reset();
	StationShip = nullptr;
	StationDockStart = -1.f;
	bStationDocked = false;
	bStationDockArmed = true;
	// 46.2: the crowd's places and the pool of animated figures are rebuilt with the rest
	Spectators.Reset();
	CrowdPlaces.Reset();
	CrowdPool.Reset();
	CrowdPhones.Reset();
	CrowdShown.Reset();
	CrowdFadeIn.Reset();
	CrowdMeshes.Reset();
	CrowdHeights.Reset();
	CrowdLoops.Reset();
	PackMaterials.Reset();
	CrowdSlotMaterials.Reset();
	FringeMaterials.Reset(); // 106.3: the fringe MIDs belong to this build
	GroundScatterComponents.Reset(); // 106.18: the pointers belong to this build
	WearComponents.Reset();
	HeightVertexCache.Reset(); // 122: heights of the build before, Scatter makes a new one
	ResetMeadow();
	WheelRotor = nullptr; // 113.4
	WheelCabins = nullptr;
	LampHeads.Reset(); // 113.4: LightLamps fills it (Scatter, AddHarborQuay), the lights are gone with the components
	LampColors.Reset();
	LampPool.Reset();
	LampSlots = {};
	FireLights.Reset(); // 119.2
	FireCandela.Reset();
	CamelBodies = nullptr; // 123.4
	Camels.Reset();
	CamelTracks.Reset();
	CamelPlaces.Reset();
	TumbleBodies.Reset();
	VergeFlocks.Reset(); // 119.4: their components are gone too
	FlockBodies = FlockWings = nullptr;
	Butterflies.Reset();
	JunctionSpots.Reset();
	CrowdClock = 0.f;
	CrowdWalkTime.Reset();
	CrowdReachCm = CrowdReachGoalCm = 0.f;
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

	// 104.3: with a network file the edge splines replace the lap and its side paths
	bNetworkMode = !NetworkJson.IsEmpty();
	HarborSpots.Reset(); // 104.12: a switch back to a lap must not keep digging the network basins
	if (bNetworkMode)
	{
		BuildNetworkSplines();
	}
	else
	{
		BuildSpline();
	}
	BuildSamples();
	FindTerraces(); // 120.1: TerrainHeight reads them
	PrepareRelief(); // 122
	FindPyramidSite(); // 119.2: its clearing is part of TerrainHeight
	FindFlatPlaces(); // 123.1: the same
	if (!bNetworkMode)
	{
		BuildBranches(); // needs Samples for the terrain height
	}
	// 94.3: the props' ground blend samples the runtime virtual textures of the landscape. The station has no
	// landscape and no volumes, their samples would fall back to black and darken the deck — switch it off
	SetGroundBlend(!bStation);

	BuildNetwork();
	BuildShoreIndex(); // 106.17: after the network data, before the terrain queries of the scatter
	JunctionSpots = WLJunctionSpots(Network); // 106.3: the mouths where the asphalt edge fringe has to stop
	BuildRoadIndex();
	BuildLandField();
	FindOasisSpots(); // the basins flatten TerrainHeight, so before the landscape bake and the scatter
	FindLawnSpots(); // 121.2
	if (!CubeMesh || !BaseMaterial)
	{
		return;
	}

	// 60.2: an out-and-back course builds road, markings and furnishings on the way out only. The way back
	// rides the same asphalt, so a second ribbon and a second shoulder would only z-fight with the first.
	// BuildSpline sets the fraction: it is 1 for every other course.
	AddAsphalt(nullptr, RoadMaterial ? RoadMaterial.Get() : ColorMaterial(RoadColor));
	UMaterialInterface* LineMaterial = ColorMaterial(FLinearColor(0.8f, 0.8f, 0.8f), 0.6f);
	const float LineCullM = NetworkCullM(400.f); // 125.1
	if (bCenterLine)
	{
		AddRibbon(0.15f, 0.02f, 0.01f, LineMaterial, 6.f, true, 0.f, 0.f, 1.f, nullptr, LineCullM);
	}
	if (bEdgeLines && !UsesLinedRoad())
	{
		// 112.1: 0.5 m inside the asphalt edge, clear of the frayed verge (AddEdgeFringe); at 0.3 m it ran through grass
		AddRibbon(0.12f, 0.02f, 0.01f, LineMaterial, 20.f, false, RoadWidthM * 0.5f - 0.5f);
		AddRibbon(0.12f, 0.02f, 0.01f, LineMaterial, 20.f, false, -(RoadWidthM * 0.5f - 0.5f));
	}
	// 98.9: one shoulder material for every side path run (ShoulderMaterial makes a material instance per call)
	UMaterialInterface* BranchShoulder = BranchSplines.IsEmpty() || bBranchTrail ? nullptr : ShoulderMaterial();
	// 105.10: the tracks of the sand island — a sand ribbon without shoulder and centre line
	UMaterialInterface* SandTrack = nullptr;
	// 119.2: M_Trail dissolves into the ground at its edges; the fade needs the width of the ribbon (shoulder_edge)
	UMaterialInterface* TrailSurface = nullptr;
	if (bBranchTrail && !BranchSplines.IsEmpty())
	{
		TrailSurface = ColorMaterial(FLinearColor(0.2f, 0.14f, 0.08f));
		if (TrailMaterial)
		{
			UMaterialInstanceDynamic* Trail = UMaterialInstanceDynamic::Create(TrailMaterial, this);
			Trail->SetScalarParameterValue(TEXT("ShoulderWidthM"), TrailWidthM);
			Trail->SetScalarParameterValue(TEXT("EdgeWobbleM"), 0.5f);
			Trail->SetScalarParameterValue(TEXT("EdgeFadeM"), 0.6f);
			TrailSurface = Trail;
		}
	}
	for (int32 b = 0; b < BranchSplines.Num(); ++b)
	{
		USplineComponent* Branch = BranchSplines[b];
		if (IsSandEdge(b + 1))
		{
			if (!SandTrack)
			{
				// the island's own sand (setup_materials.py), so the track does not read as a darker band
				SandTrack = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Track_Sand_Coast"));
				SandTrack = SandTrack ? SandTrack : ColorMaterial(FLinearColor(0.75f, 0.7f, 0.62f));
			}
			// the full 20 cm slab: the ground under a road lies below its surface, a thinner one would float; its
			// side faces carry the same sand
			AddRibbon(RoadWidthM, 0.2f, 0.f, SandTrack, 20.f, false, 0.f, 0.f, 1.f, Branch, NetworkCullM(4000.f));
			continue;
		}
		if (bBranchTrail)
		{
			// At the junction mouth it lies just below the asphalt: the road edge cuts the path off cleanly
			AddRibbon(TrailWidthM, 0.3f, 0.f, TrailSurface,
				10.f, false, 0.f, 0.f, 1.f, Branch);
			continue;
		}
		UMaterialInterface* PathMaterial = RoadMaterial ? RoadMaterial.Get() : ColorMaterial(RoadColor);
		if (IsSnowBranch(b)) // 118.2
		{
			UMaterialInterface* Snow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Trail_Snow.M_Trail_Snow"));
			PathMaterial = Snow ? Snow : ColorMaterial(FLinearColor(0.75f, 0.8f, 0.88f));
		}
		AddAsphalt(Branch, PathMaterial);
		// 51.4: the same shoulder as the lap. Without it the 20 cm asphalt slab stood on the flattened verge
		// with an open side face, which is the floating edge seen where the roads meet. It is left out where
		// the lap is: there its asphalt is the ground, and a shoulder ribbon laid over it read as a light band
		// crossing the road — the "road hovering over the other" at the junction.
		{
			const float BranchLength = Branch->GetSplineLength();
			// keep the shoulder clear of the lap's asphalt: half the lap's width, plus the shoulder's 2 m, plus half the lap's width again
			const float OpenFrom = RoadWidthM * 50.f + 200.f + RoadWidthM * 50.f;
			// 106.22: the walk steps over the bridge deck's water runs as well, so a run ends at the abutment
			// and does not lay the ground shoulder and the frayed verge out over the water beside the deck
			const int32 EdgeIndex = bNetworkMode ? b + 1 : INDEX_NONE; // Spline is network edge 0
			TArray<float> Steps;
			for (float D = 0.f; D < BranchLength; D += 200.f)
			{
				Steps.Add(D);
			}
			Steps.Add(BranchLength);
			if (EdgeIndex != INDEX_NONE && NetworkEdgeBridge.IsValidIndex(EdgeIndex) && !NetworkEdgeBridge[EdgeIndex].IsEmpty()
				&& NetworkEdgeWaterCm.IsValidIndex(EdgeIndex))
			{
				for (const FVector2D& Run : NetworkEdgeWaterCm[EdgeIndex])
				{
					for (const float BoundaryCm : { WLWaterRunCm(Run.X), WLWaterRunCm(Run.Y) })
					{
						if (BoundaryCm > 0.f && BoundaryCm < BranchLength)
						{
							Steps.Add(BoundaryCm);
						}
					}
				}
				Steps.Sort();
			}
			float RunFrom = -1.f;
			for (const float At : Steps)
			{
				// the last step is the end, which closes a run still open there
				// 106.3: measured against the lap alone; FindNearest also finds this very path in a network and
				// answered 0, which left the network's side paths without their shoulder. Near a node where another
				// road meets, the shoulder and the fringe stop as well (the mouth of the crossing road)
				const FVector AtPoint = Branch->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
				const bool bOpen = At < BranchLength - 1.f && DistanceToLapCm(FVector2D(AtPoint)) > OpenFrom
					&& !NearJunction(AtPoint, RoadWidthM * 50.f + 250.f) && !OnBridgeDeck(EdgeIndex, At);
				if (bOpen && RunFrom < 0.f)
				{
					RunFrom = At;
				}
				else if (!bOpen && RunFrom >= 0.f)
				{
					if (At - RunFrom > 300.f)
					{
						AddRibbon(RoadWidthM + 4.f, 0.15f, -0.08f, BranchShoulder, 20.f, false, 0.f,
							RunFrom / BranchLength, At / BranchLength, Branch, NetworkCullM(1500.f));
						AddEdgeFringe(Branch, RunFrom / BranchLength, At / BranchLength);
						for (const float Side : { -1.f, 1.f })
						{
							if (bEdgeLines && bBranchEdgeLines) // 121.1
							{
								AddRibbon(0.12f, 0.02f, 0.01f, LineMaterial, 20.f, false, Side * (RoadWidthM * 0.5f - 0.5f),
									RunFrom / BranchLength, At / BranchLength, Branch);
							}
						}
					}
					RunFrom = -1.f;
				}
			}
		}
		if (bCenterLine && !IsSnowBranch(b))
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
				AddRibbon(0.15f, 0.02f, 0.01f, LineMaterial, 6.f, true, 0.f, From, Cut.X, Branch, LineCullM);
				From = FMath::Max(From, Cut.Y);
			}
			AddRibbon(0.15f, 0.02f, 0.01f, LineMaterial, 6.f, true, 0.f, From, 1.f, Branch, LineCullM);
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
	MeadowKeepOut.Reset();
	TransitSpots.Reset();
	BusStopCm.Reset();
	SoftKeepOut.Append(Clearings); // 75.3: no tree or boulder in a herd, but its meadow keeps the grass
	StructureMaterials.Reset();
	RiverRockSpots.Reset();
	if (PyramidSite.IsSet())
	{
		AddPyramid(); // 119.2
	}
	if (WaterfallRock && RiverWidthM > 0.f)
	{
		AddWaterfall();
	}
	AddRiverRocks(); // after the bridges: no stone between their piers
	AddLapPieces(); // 119.2: before life and scatter, which keep out of their circles
	if (!OasisSpots.IsEmpty() || bOases)
	{
		AddOases();
	}
	AddSaltPan(); // 123.1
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
	if (!CoastX.IsEmpty() || !LandField.IsEmpty())
	{
		AddSeaBoats();
	}
	if (RailEndFraction > RailStartFraction)
	{
		AddElevatedRail();
	}
	AddMill(); // 121.4
	AddCableCabins(); // 122
	AddCityLandmarks(); // 113.4: before life and scatter, which keep out of its circles
	if (bStation)
	{
		// 26.1 Nothing that grows or walks lives inside the station: deck, hull and machines instead
		AddStation();
	}
	else
	{
		AddBusStops();
		AddSpectators();
		AddRaceBanners();
		AddBirds();
		// Demo: -wlnocars empties the road (the free-riding clip turns round in the middle and drove
		// through the cross traffic otherwise); people, birds and animals stay
		if (!FParse::Param(FCommandLine::Get(), TEXT("wlnocars")))
		{
			AddCrossTraffic();
			AddParkedCars();
			AddTownCars(); // 125.5
		}
		AddAnimals();
		AddAds();
		AddSigns();
		AddTrafficSigns();
		AddDecals();
		AddLeafLitter(); // 119.1
		AddSandDrifts(); // 123.4
		AddFires();
		AddTumbleweeds();
	}
	if (bNeonWorld)
	{
		AddNeon();
	}
	PoseLife(nullptr);

	if (RiverWidthM > 0.f)
	{
		// Water level 40 cm below the road in the sunken river bed; thin ribbon that casts no shadow on the bed
		// 117.3: a canal lies 10 cm lower, between its quays. 119.2: a natural bank reaches up to 3 m further out; the ground
		// covers the rest of the ribbon, as at the ponds
		AddRibbon(RiverWidthM + (bNaturalBank ? 8.f : 2.f), 0.04f, bCanal ? -0.5f : -0.4f,
			WaterSurface(bCanal ? EWater::Dock : EWater::River), 20.f, false, RiverOffsetM, RiverStartFraction, RiverEndFraction);
		if (bCanal)
		{
			AddCanal();
		}
	}
	if (!CoastX.IsEmpty() || !LandField.IsEmpty())
	{
		// Sea: top edge at Z = 0, the land covers it. Without shadow on the bed. 104.7: a network's sea
		// reaches as far as the land field, otherwise the rim of a 40 x 40 km map would show dry ground
		const bool bNetwork = !LandField.IsEmpty();
		const float SizeCm = bNetwork
			? FMath::Max(LandDimX, LandDimY) * LandCellCm + 2.f * LandCellCm : 40000.f;
		const FVector Centre = bNetwork
			? FVector(LandOrigin.X + LandDimX * LandCellCm * 0.5f, LandOrigin.Y + LandDimY * LandCellCm * 0.5f, 0.f)
			: FVector::ZeroVector;
		// 106.17: the sea plate stays out of the Lumen scene and the distance field. As a 40 km cube in the
		// surface cache and the global SDF, reflection rays hit the water itself and, with screen traces on,
		// the sea showed a flat cyan block (the hit sampled the frame's own water colour)
		// 109.1: a plane with the same scale on all axes, not a flat cube. The GPU scene packs the three scales with one
		// shared exponent (15 bits): 4 cm beside this width became 0, the surface normal was lost with it, and the sea
		// had neither waves nor sun on it, with a black band where the foam should be.
		// The 1 m plane times SizeCm is 100 maps wide on purpose: the water has to reach the horizon.
		// 109.4: that wide, the corners lie where one float step is 16 cm, and with the camera's jitter the water's height
		// jumped by centimetres from frame to frame. The beach falls 1 to 2 cm per metre: waterline and surf juddered by
		// metres. So a second plate as wide as the map carries the water one sees up close, and the wide one lies half a
		// metre below it, out of reach of its own jumps
		for (const bool bFar : { false, true })
		{
			if (bFar && !bNetwork)
			{
				break; // 40 km already, precise enough and far enough for the lap worlds
			}
			UStaticMeshComponent* Sea = AddBox(Centre - FVector(0.f, 0.f, bFar ? 50.f : 0.f), FRotator::ZeroRotator,
				FVector(bNetwork && !bFar ? SizeCm * 0.01f : SizeCm), WaterSurface(EWater::Sea));
			Sea->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
			Sea->SetCastShadow(false);
			Sea->SetAffectDistanceFieldLighting(false);
			Sea->SetAffectDynamicIndirectLighting(false);
		}
	}

	if (bNetworkMode)
	{
		AddNetworkHarbors(); // first: the bridge piers stand on the ground the basins leave
		AddNetworkBridges();
		AddNetworkLandmarks();
		AddNetworkSaltPans(); // 125.4
		AddNetworkPromenades();
		AddNetworkTowns(); // 125.4: before the beach life and the signs, which keep clear of it
		AddNetworkBeachLife(); // 105.7: after the harbours, whose basins it keeps out of
		AddNetworkParapets();
		AddNetworkFurniture(); // 104.9b: kilometre stones, junction signs and ad boards along every edge
	}
	Scatter();
	AddFieldLife(); // 121.4: on the filled height cache, clear of the houses
	AddWallArt();
	AddLampLights(); // 113.4: after the scatter, which places the lamps, and the signs on the walls (117.2)
	BuildShade(); // 126.3: everything stands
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
	PassHairpins.Reset();
	ClimbTop.Reset();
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
		// 113.5: the climb hill lifts the points only; X and Y, and with them the plan view of the curve, stay
		if (ClimbHeightM > 0.f)
		{
			const int32 Top = FMath::RoundToInt(ClimbTopFraction * NumPoints) % NumPoints;
			ClimbTop = FVector2D(Spline->GetLocationAtSplinePoint(Top, ESplineCoordinateSpace::Local));
			for (int32 i = 0; i < NumPoints; ++i)
			{
				const FVector Point = Spline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local);
				Spline->SetLocationAtSplinePoint(i, Point + FVector(0.f, 0.f, ClimbCm(FVector2D(Point))), ESplineCoordinateSpace::Local, false);
			}
			UE_LOG(LogTemp, Display, TEXT("WL climb: hill of %.0f m, radius %.0f m, top at point %d of %d"), ClimbHeightM, ClimbRadiusM, Top, NumPoints);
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
		// 120.1: the apex, for signs and walls. In riding order the ascent runs this chain backwards and the descent
		// mirrors it, so on both sides the bend turns to Dir; FWLHairpin counts the other way round (WLHairpinTurn)
		FWLHairpin& Bend = PassHairpins.AddDefaulted_GetRef();
		Bend.At = FVector(Center + Ahead * HairpinCm, Drop + Grade * UE_PI * HairpinCm * 0.5f);
		Bend.Side = Dir > 0.f ? -1 : 1;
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
	// 120.1: found from the summit down; in lap order the ascent comes first, 1 is the lowest bend of either side
	for (int32 i = 0; i < Hairpins; ++i)
	{
		FWLHairpin& Bend = PassHairpins[i];
		Bend.At.Z = Top - Bend.At.Z;
		Bend.Number = Hairpins - i;
		Bend.Of = Hairpins;
	}
	const TArray<FWLHairpin> DownBends = PassHairpins;
	Algo::Reverse(PassHairpins);
	for (FWLHairpin Bend : DownBends)
	{
		Bend.At.Y = -Bend.At.Y;
		PassHairpins.Add(Bend);
	}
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

float AWLRoad::ClimbCm(const FVector2D& Location) const
{
	return ClimbTop.IsSet() ? WLClimbHillCm(FVector2D::Distance(Location, *ClimbTop), ClimbHeightM * 100.f, ClimbRadiusM * 100.f) : 0.f;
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
			if (!bNetworkMode && !CoastX.IsEmpty())
			{
				// 118.2: over the water a low causeway, the ground 1 m above it, instead of the lake bed. The corridor in
				// TerrainHeight raises the landscape under it; on land the ground is at least that high
				P.Z = FMath::Max(P.Z, 100.f + GroundBelowRoadCm + 2.f);
			}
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
	// 103.1: points that keep their height when the grade is capped: the flat junction areas of the crossings
	TArray<TArray<bool>> Pinned;
	Pinned.SetNum(Clouds.Num());
	for (int32 b = 0; b < Clouds.Num(); ++b)
	{
		Pinned[b].Init(false, Clouds[b].Num());
	}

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
			for (int32 i = 0; i < Cloud.Num(); ++i)
			{
				Pinned[b][i] = BestKeep[i] <= 0.f;
			}
		}
	}

	// 103.1: cap the grade. The ends and the crossings of the lap lie on the lap's asphalt and keep its height,
	// like the crossing areas above. Where a path comes within 8 m of itself (the Hinterland ring crosses its
	// connector) the two passes share one centre height: the terrain corridor follows only the nearer one. A forest trail follows the ground (no corridor under it) and stays as it is.
	if (BranchMaxGradePct > 0.f && !bBranchTrail)
	{
		for (int32 b = 0; b < Clouds.Num(); ++b)
		{
			for (int32 i = 0; i < Clouds[b].Num(); ++i)
			{
				Pinned[b][i] = Pinned[b][i] || FindNearest(FVector2D(Clouds[b][i])).Distance <= RoadWidthM * 50.f;
			}
			// ponytail: the spline through the 10 m points overshoots where the grade changes. With the auto tangents
			// (Z[i+1] - Z[i-1]) / 2 and every step within the grade, a cubic piece peaks at 1.5 times its chord's
			// grade, worst from a valley straight into a crest (both tangents flat; Desert measured 15.5 % between
			// points aimed at 12.75 %). So the points aim at 2/3 of the cap; spline tangents set per piece could give
			// that margin back. The link reaches 8 m at least: two passes crossing at a right angle between their
			// 10 m samples leave the nearest pair up to 7.1 m apart
			if (const int32 Conflicts = WLLimitGrade(Clouds[b], Pinned[b], BranchMaxGradePct / 150.f,
				FMath::Max(RoadWidthM * 100.f, 800.f)))
			{
				UE_LOG(LogTemp, Warning, TEXT("WL road branches: side path %d: %d point(s) between junctions too far apart in height for %.0f %%"),
					b + 1, Conflicts, BranchMaxGradePct);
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

bool AWLRoad::OnBranchRoad(const FVector& Location, float RadiusCm) const
{
	// The samples leave out the last 10 m at each end, hence the margin of the rough test
	if (WLBranchNearest(BranchSamples, BranchSampleRanges, FVector2D(Location)).Distance > RadiusCm + 1500.f)
	{
		return false;
	}
	const FVector World = GetActorTransform().TransformPosition(Location);
	for (const USplineComponent* Branch : BranchSplines)
	{
		// 10 cm of slack: a piece set at exactly this distance beside its own path stays
		if (Branch && FVector::Dist2D(World, Branch->FindLocationClosestToWorldLocation(World, ESplineCoordinateSpace::World)) < RadiusCm - 10.f)
		{
			return true;
		}
	}
	return false;
}

bool AWLRoad::LoadNetworkFile(FWLNetworkData& Out)
{
	FString Path = NetworkJson;
	if (FPaths::IsRelative(Path))
	{
		Path = FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), Path);
	}
	FPaths::CollapseRelativeDirectories(Path);
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		UE_LOG(LogTemp, Error, TEXT("WL road network: cannot read %s"), *Path);
		return false;
	}
	FString Error;
	if (!ParseNetworkJson(Json, Out, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("WL road network: %s: %s"), *Path, *Error);
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("WL road network: %s: %d edges, %d routes, %d nodes, %d places"),
		*Path, Out.Edges.Num(), Out.Routes.Num(), Out.Nodes.Num(), Out.Places.Num());
	return true;
}

void AWLRoad::BuildNetworkSplines()
{
	BranchSplines.Reset();
	BranchRouteNames.Reset();
	BranchNodeIndices.Reset();
	// Build() is idempotent for every world: samples and crossings of a previous lap must not survive a switch
	BranchSamples.Reset();
	BranchSampleRanges.Reset();
	BranchCrossings.Reset();
	NetworkEdgeIds.Reset();
	NetworkEdgeBridge.Reset();
	NetworkEdgeWaterCm.Reset();
	NetworkData = FWLNetworkData();
	if (!LoadNetworkFile(NetworkData) || NetworkData.Edges.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("WL road network: no network in %s, building the lap instead"), *NetworkJson);
		bNetworkMode = false;
		NetworkData = FWLNetworkData();
		BuildSpline();
		return;
	}
	// Spline is the first edge; every further edge is its own spline, like the side paths, so the ribbons,
	// the scatter and the signs walk them the same way.
	// ponytail: only the ribbons follow every edge so far. Terrain corridor, scatter, signs and life still read
	// Samples of edge 0; 104.4 extends FindNearest/TerrainHeight over all edges, 104.9 the decor along them
	Spline->ClearSplinePoints(false);
	Spline->SetClosedLoop(false, false);
	float TotalCm = 0.f;
	for (int32 i = 0; i < NetworkData.Edges.Num(); ++i)
	{
		const FWLNetworkEdgeDef& Edge = NetworkData.Edges[i];
		USplineComponent* S = Spline;
		if (i > 0)
		{
			S = NewObject<USplineComponent>(this, NAME_None, RF_Transient);
			S->SetupAttachment(RootComponent);
			S->RegisterComponent();
			S->ClearSplinePoints(false);
			BranchSplines.Add(S);
		}
		for (const FVector& Point : Edge.Points)
		{
			S->AddSplinePoint(Point, ESplineCoordinateSpace::Local, false);
		}
		S->SetClosedLoop(false, false);
		S->UpdateSpline();
		TotalCm += S->GetSplineLength();
		NetworkEdgeIds.Add(Edge.Id);
		NetworkEdgeBridge.Add(Edge.Bridge);
		NetworkEdgeWaterCm.Add(Edge.Water);
	}
	GeometryEndFraction = 1.f;
	TerrainLift = 0.f; // the heights come with the points
	UE_LOG(LogTemp, Display, TEXT("WL road network: %d edge splines over %.1f km"),
		NetworkData.Edges.Num(), TotalCm / 100000.f);
}

void AWLRoad::BuildNetworkFromJson()
{
	Network = FWLRoadNetwork();
	DefaultRoute.Reset();
	RouteTable = LeadInTable = LapTable = FWLRouteTable(); // 122
	EdgePaths.Reset();
	BranchEdgeStarts.Reset();
	BranchCrossingNodes.Reset();
	NetworkFirstEdge.Reset();
	TMap<FString, int32> NodeIndex;
	auto NodeOf = [this, &NodeIndex](const FString& Id)
	{
		if (const int32* Found = NodeIndex.Find(Id))
		{
			return *Found;
		}
		const FVector* Location = NetworkData.Nodes.Find(Id);
		const int32 Index = Network.AddNode(Location ? *Location : FVector::ZeroVector);
		NodeIndex.Add(Id, Index);
		return Index;
	};
	TArray<USplineComponent*> Splines;
	Splines.Add(Spline);
	for (const TObjectPtr<USplineComponent>& Branch : BranchSplines)
	{
		Splines.Add(Branch);
	}
	for (int32 i = 0; i < NetworkData.Edges.Num() && i < Splines.Num(); ++i)
	{
		const FWLNetworkEdgeDef& Def = NetworkData.Edges[i];
		USplineComponent* S = Splines[i];
		const float LengthCm = S->GetSplineLength();
		const int32 From = NodeOf(Def.FromNode);
		const int32 To = NodeOf(Def.ToNode);
		// Each edge is one connection both ways: a route picks the direction, the bike rides the spline
		// forwards or backwards (EdgePaths.bReverse)
		NetworkFirstEdge.Add(Network.Edges.Num());
		Network.AddEdge(From, To, LengthCm / 100.f);
		// 105.10: the sand tracks ride as sand (rolling resistance, grip, tyre marks)
		const WLPhysics::ESurface Surface = Def.Surface == TEXT("sand") ? WLPhysics::ESurface::Sand : WLPhysics::ESurface::Asphalt;
		EdgePaths.Add({ S, 0.f, LengthCm, RoadWidthM, Surface });
		Network.AddEdge(To, From, LengthCm / 100.f);
		EdgePaths.Add({ S, 0.f, LengthCm, RoadWidthM, Surface, true });
	}
	check(EdgePaths.Num() == 2 * NetworkData.Edges.Num());
	for (int32 i = 0; i < NetworkFirstEdge.Num(); ++i)
	{
		check(NetworkFirstEdge[i] == 2 * i); // BuildNetworkSegments reads the data edge as network edge / 2
	}
	FString Error;
	if (!Network.Validate(Error, true))
	{
		UE_LOG(LogTemp, Error, TEXT("WL road network: %s"), *Error);
	}
	// Routes straight from the file; the direction of each edge is what the design rode
	Routes.Reset();
	for (const FWLNetworkRouteDef& Def : NetworkData.Routes)
	{
		FWLRoute Route;
		Route.Name = Def.Name;
		Route.bPointToPoint = Def.Kind == TEXT("open");
		Route.Revision = Def.Revision;
		for (const FWLNetworkRouteEdge& RouteEdge : Def.Edges)
		{
			const int32 EdgeIndex = NetworkEdgeIds.IndexOfByKey(RouteEdge.Id);
			if (EdgeIndex == INDEX_NONE || !NetworkFirstEdge.IsValidIndex(EdgeIndex))
			{
				continue;
			}
			Route.Lap.Add(NetworkFirstEdge[EdgeIndex] + (RouteEdge.bReverse ? 1 : 0));
		}
		if (Route.Lap.IsEmpty())
		{
			continue;
		}
		// The edges have to join up, and the file's start and end node have to be where the route begins and
		// ends; a wrong reverse flag would otherwise build a route that jumps across the map
		int32 At = INDEX_NONE;
		bool bContinuous = true;
		for (int32 k = 0; k < Route.Lap.Num(); ++k)
		{
			const FWLRoadEdge& Edge = Network.Edges[Route.Lap[k]];
			if (k == 0)
			{
				At = Edge.From;
			}
			else if (Edge.From != At)
			{
				bContinuous = false;
				break;
			}
			At = Edge.To;
		}
		const int32* StartNode = NodeIndex.Find(Def.StartNode);
		const int32* EndNode = NodeIndex.Find(Def.EndNode);
		const bool bEndsRight = StartNode && EndNode && Network.Edges[Route.Lap[0]].From == *StartNode
			&& Network.Edges[Route.Lap.Last()].To == *EndNode;
		if (!bContinuous || !bEndsRight)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL road network: route %s does not follow its edges, left out"), *Def.Name);
			continue;
		}
		Route.LengthM = Network.RouteLengthM(Route.Lap);
		Route.ElevationM = ElevationGainM(Route.Lap);
		Routes.Add(Route);
	}
	// ponytail: the free ride chains the forward edge of every road in file order, so it is no continuous walk;
	// 104.5 lets the rider pick from all arms at a junction, then the chain can be the road order
	FWLRoute Explore;
	Explore.Name = TEXT("Erkunden");
	Explore.bFree = true;
	for (int32 i = 0; i < NetworkFirstEdge.Num(); ++i)
	{
		Explore.Lap.Add(NetworkFirstEdge[i]);
	}
	Explore.LengthM = Network.RouteLengthM(Explore.Lap);
	Explore.ElevationM = ElevationGainM(Explore.Lap);
	Routes.Add(Explore);
	NetworkSegments = NetworkData.Segments;
	ActiveRoute = 0;
	SetActiveRoute(0);
	UE_LOG(LogTemp, Display, TEXT("WL road network: %d nodes, %d edges (both ways), %d routes"),
		Network.Nodes.Num(), Network.Edges.Num(), Routes.Num());
	for (const FWLRoute& Route : Routes)
	{
		UE_LOG(LogTemp, Display, TEXT("WL routes: %s, %.1f km, %.0f Hm%s"),
			*Route.Name, Route.LengthM / 1000.f, Route.ElevationM, Route.bPointToPoint ? TEXT(", point to point") : TEXT(""));
	}
}

void AWLRoad::BuildNetwork()
{
	if (bNetworkMode)
	{
		BuildNetworkFromJson();
		return;
	}
	Network = FWLRoadNetwork();
	DefaultRoute.Reset();
	RouteTable = LeadInTable = LapTable = FWLRouteTable(); // 122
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
				bBranchTrail ? WLPhysics::ESurface::Gravel
				: IsSnowBranch(b) ? WLPhysics::ESurface::Snow : WLPhysics::ESurface::Asphalt });
		}
	}
	FString Error;
	if (!Network.Validate(Error))
	{
		UE_LOG(LogTemp, Error, TEXT("WL road network: %s"), *Error);
	}
	UE_LOG(LogTemp, Display, TEXT("WL road network: %d nodes, %d edges, %d side path(s), %d crossing(s), route %.1f km"),
		Network.Nodes.Num(), Network.Edges.Num(), BranchSplines.Num(), BranchCrossings.Num(), Network.RouteLengthM(DefaultRoute) / 1000.f);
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
		RouteTable = LeadInTable = LapTable = FWLRouteTable();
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
	const auto EdgeCm = [this](int32 Edge) { return GetEdgeLengthCm(Edge); }; // 122
	RouteTable.Build(Network, DefaultRoute, EdgeCm);
	LeadInTable.Build(Network, LeadInRoute, EdgeCm);
	LapTable.Build(Network, Routes[0].Lap, EdgeCm);
	if (bNetworkMode)
	{
		BuildNetworkSegments(); // the marks sit at edge metres, relative to this route
	}
}

void AWLRoad::BuildNetworkSegments()
{
	Segments.Reset();
	if (!Routes.IsValidIndex(ActiveRoute) || Routes[ActiveRoute].bFree || NetworkEdgeIds.IsEmpty())
	{
		return;
	}
	const TArray<int32>& Route = Routes[ActiveRoute].Lap;
	const float LengthCm = FMath::Max(GetActiveRouteLengthCm(), 1.f);
	// Each data edge owns two network edges (forward, backward), so its id is the list index divided by two
	auto DataEdgeOf = [this](int32 NetworkEdge) -> const FString*
	{
		const int32 Index = NetworkEdge / 2;
		return NetworkEdgeIds.IsValidIndex(Index) ? &NetworkEdgeIds[Index] : nullptr;
	};
	for (const FWLNetworkSegmentDef& Def : NetworkSegments)
	{
		float Before = 0.f;
		bool bPlaced = false;
		for (const int32 Edge : Route)
		{
			const FString* Id = DataEdgeOf(Edge);
			if (bPlaced && Id && *Id == Def.Edge)
			{
				// ponytail: the second pass over the same edge stays unmarked; place it per pass if a route
				// ever needs the mark twice (today no mark lies on a twice-ridden edge)
				UE_LOG(LogTemp, Display, TEXT("WL network segments: %s lies on %s twice, marked once"),
					*Def.Name, *Def.Edge);
			}
			if (!bPlaced && Id && *Id == Def.Edge)
			{
				const float EdgeLength = GetEdgeLengthCm(Edge);
				const float FromCm = FMath::Clamp(Def.FromM * 100.f, 0.f, EdgeLength);
				const float ToCm = FMath::Clamp(Def.ToM * 100.f, FromCm, EdgeLength);
				FWLSegmentDef Segment;
				Segment.Name = Def.Name;
				Segment.Kind = Def.Kind == TEXT("climb") ? EWLSegmentKind::Climb : EWLSegmentKind::Sprint;
				Segment.Revision = Def.Revision;
				Segment.StartFraction = (Before + FromCm) / LengthCm;
				Segment.EndFraction = (Before + ToCm) / LengthCm;
				// A reverse twin rides the edge from its far end: the data's metres are along the data edge
				if (EdgePaths.IsValidIndex(Edge) && EdgePaths[Edge].bReverse)
				{
					Segment.StartFraction = (Before + EdgeLength - ToCm) / LengthCm;
					Segment.EndFraction = (Before + EdgeLength - FromCm) / LengthCm;
				}
				Segments.Add(Segment);
				bPlaced = true;
			}
			Before += GetEdgeLengthCm(Edge);
		}
	}
	if (NetworkSegments.Num() > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("WL network segments: %d of %d marks on %s"),
			Segments.Num(), NetworkSegments.Num(), *Routes[ActiveRoute].Name);
	}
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
		const float PathCm = Path.LengthCm();
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(PathCm / 1000.f));
		float LastZ = Path.Spline->GetLocationAtDistanceAlongSpline(Path.SplineCm(0.f), ESplineCoordinateSpace::Local).Z;
		for (int32 i = 1; i <= Steps; ++i)
		{
			const float Z = Path.Spline->GetLocationAtDistanceAlongSpline(
				Path.SplineCm(PathCm * i / Steps), ESplineCoordinateSpace::Local).Z;
			Gain += FMath::Max(Z - LastZ, 0.f);
			LastZ = Z;
		}
	}
	return Gain / 100.f;
}

float AWLRoad::GetEdgeLengthCm(int32 Index) const
{
	return EdgePaths.IsValidIndex(Index) ? EdgePaths[Index].LengthCm() : 0.f;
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
	RouteTable.Locate(RouteCm, OutEdge, OutAlongCm);
}

void AWLRoad::LocateOnLap(float LapCm, int32& OutEdge, float& OutAlongCm) const
{
	LapTable.Locate(LapCm, OutEdge, OutAlongCm);
}

void AWLRoad::LocateOnCourse(float CourseCm, int32& OutEdge, float& OutAlongCm) const
{
	// The course starts on the lead-in; only a lap course wraps at its end, a point-to-point course stops there
	CourseCm = FMath::Max(CourseCm, 0.f);
	const float LeadCm = GetLeadInLengthM() * 100.f;
	if (CourseCm < LeadCm)
	{
		LeadInTable.Locate(CourseCm, OutEdge, OutAlongCm);
		return;
	}
	float LapCm = CourseCm - LeadCm;
	if (Routes.IsValidIndex(ActiveRoute) && Routes[ActiveRoute].bPointToPoint)
	{
		LapCm = FMath::Clamp(LapCm, 0.f, FMath::Max(GetRouteLengthM() * 100.f - 1.f, 0.f));
	}
	RouteTable.Locate(LapCm, OutEdge, OutAlongCm);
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
			&& WLSoftGround::SurfaceAt(MapName, WLPhysics::ESurface::Asphalt, D / Length) == WLPhysics::ESurface::Asphalt && !InStreetZone(D);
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
				if (IsSandEdge(b + 1) || IsSnowBranch(b))
				{
					continue; // 105.10: no paint on a sand track, 118.2: nor on snow
				}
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
	if (bStation && AddStationPortal())
	{
		return; // 124
	}
	AddArch(Spline->GetLocationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local),
		Spline->GetRightVectorAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local),
		Spline->GetRotationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local), GateColor, WLSettings::T(TEXT("Start / Ziel")));
}

void AWLRoad::AddArch(const FVector& At, const FVector& Right, const FRotator& Rot, const FLinearColor& Color, const FString& Words,
	const FString& Back)
{
	for (const float Side : { -1.f, 1.f })
	{
		AddBox(At + Right * (RoadWidthM * 0.5f + 1.f) * 100.f * Side + FVector(0.f, 0.f, 300.f), Rot, FVector(0.8f, 0.8f, 6.f), Color);
	}
	AddBox(At + FVector(0.f, 0.f, 600.f), Rot, FVector(0.6f, RoadWidthM + 2.8f, 1.6f), Color);
	// 113.7: a dark plate, because the engine's text is unlit: white on dark reads by day and at night
	AddBox(At + FVector(0.f, 0.f, 600.f), Rot, FVector(0.7f, RoadWidthM, 1.1f), FLinearColor(0.02f, 0.025f, 0.03f));
	WriteSign(At + FVector(0.f, 0.f, 600.f), Rot, 37.f, RoadWidthM * 100.f - 60.f, 100.f, Words, Back.IsEmpty() ? Words : Back);
}

void AWLRoad::WriteSign(const FVector& At, const FRotator& Rot, float OutCm, float RoomCm, float SizeCm, const FString& Words, const FString& Back)
{
	// ponytail: written once when the world is built; a change of the language shows with the next world
	for (const float Face : { -1.f, 1.f }) // towards the rider and for the way back
	{
		UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
		Text->ComponentTags.Add(TEXT("Arch"));
		Text->SetText(FText::FromString(Face < 0.f ? Words : Back));
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextCenter);
		Text->SetTextRenderColor(FColor(235, 238, 240));
		Text->SetWorldSize(SizeCm);
		const float Wide = Text->GetTextLocalSize().Y;
		if (Wide > RoomCm)
		{
			Text->SetWorldSize(SizeCm * RoomCm / Wide);
		}
		Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Text->SetCastShadow(false);
		Text->SetCullDistance(30000.f);
		Text->SetupAttachment(RootComponent);
		Text->SetRelativeLocationAndRotation(At + Rot.RotateVector(FVector(Face * OutCm, 0.f, 0.f)),
			(Rot.Quaternion() * FQuat(FVector::UpVector, Face > 0.f ? 0.f : PI)).Rotator());
		Text->RegisterComponent();
	}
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
		for (const bool bEnd : { false, true })
		{
			const float Fraction = bEnd ? Segment.EndFraction : Segment.StartFraction;
			// 60.2: on an out and back lap the second half is the same road from the other side; an arch there
			// would stand inside the one at 1 - Fraction and cross it
			if (Fraction > 0.001f && Fraction < 0.999f && Fraction <= GeometryEndFraction)
			{
				// A network's arches stand for every route, and some ride the segment the other way round: the name alone.
				// On the way back of an out and back lap neither start nor finish is meant
				AddLapGate(Fraction * LapCm, Segment.Color(), bNetworkMode ? Segment.Name :
					bEnd ? WLSettings::Format(TEXT("Ziel {0}"), { Segment.Name }) : WLSettings::Format(TEXT("Start {0}"), { Segment.Name }), GeometryEndFraction < 1.f ? Segment.Name : FString());
			}
		}
	}
}

void AWLRoad::AddLapGate(float LapCm, const FLinearColor& Color, const FString& Words, const FString& Back)
{
	int32 Edge;
	float Along;
	LocateOnLap(LapCm, Edge, Along);
	if (!EdgePaths.IsValidIndex(Edge) || !EdgePaths[Edge].Spline)
	{
		return;
	}
	const FWLRoadEdgePath& Path = EdgePaths[Edge];
	const float D = Path.SplineCm(Along);
	const FVector At = Path.Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FVector Right = Path.Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FRotator Rot = Path.Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	AddArch(At, Right, Rot, Color, Words, Back);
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
			// The rider coming back takes the mirrored gate's power-up under the same arch
			AddLapGate(Fractions[i] * LapCm, WLPowerUp::Color(WLPowerUp::ForGate(i)), WLSettings::T(WLPowerUp::Name(WLPowerUp::ForGate(i))),
				GeometryEndFraction < 1.f ? WLSettings::T(WLPowerUp::Name(WLPowerUp::ForGate(Fractions.Num() - 1 - i))) : TEXT(""));
		}
	}
}

UMaterialInterface* AWLRoad::ShoulderMaterial(float WidthM, float WobbleM, float FadeM, float Side)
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
			// 106.3: a wider, wavier dissolve than the material's defaults (0.6 / 0.8 m): the verge edge read as a
			// ruled line next to the asphalt, and since both now lie at the same height it is the only border left
			UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Material, this);
			Instance->SetScalarParameterValue(TEXT("ShoulderWidthM"), WidthM > 0.f ? WidthM : RoadWidthM + 4.f);
			Instance->SetScalarParameterValue(TEXT("EdgeWobbleM"), WobbleM > 0.f ? WobbleM : 1.1f);
			Instance->SetScalarParameterValue(TEXT("EdgeFadeM"), FadeM > 0.f ? FadeM : 1.5f);
			Instance->SetScalarParameterValue(TEXT("EdgeSide"), Side);
			return Instance;
		}
		// A missing material would leave a colored band, which looks like a bug. Say so.
		UE_LOG(LogTemp, Warning, TEXT("WL road: shoulder material %s missing, using a plain color"), Shoulder.Material);
		break;
	}
	return ColorMaterial(FLinearColor(0.15f, 0.12f, 0.08f), 0.95f);
}

// 106.3: the lap's own samples only (WLSampleDistanceCm), not the network index over every edge
float AWLRoad::DistanceToLapCm(const FVector2D& Location) const
{
	return WLSampleDistanceCm(Samples, Location);
}

bool AWLRoad::NearJunction(const FVector& Location, float RadiusCm) const
{
	const float Radius2 = FMath::Square(RadiusCm);
	const FVector2D At(Location);
	for (const FVector& Spot : JunctionSpots)
	{
		if (FVector2D::DistSquared(At, FVector2D(Spot)) < Radius2)
		{
			return true;
		}
	}
	return false;
}

// 106.3: the verge reaches over the tarmac. One 0.42 m band of the shoulder texture per side lies on the asphalt,
// solid at the edge, dissolving inward in a wobbling, dithered seam — the ribbon's own cut was a straight,
// hard line. The side faces of the ribbon are masked away by the material, so nothing floats above the verge.
void AWLRoad::AddEdgeFringe(const USplineComponent* Path, float FromFraction, float ToFraction, float Side)
{
	// 112.1: stays off the white edge line, whose outer edge lies 0.44 m in. The band was 0.9 m wide and the line
	// 0.3 m in, so verge lay on both sides of the line
	constexpr float WidthM = 0.42f;
	const float Centre = RoadWidthM * 0.5f - WidthM * 0.5f; // the band ends exactly on the asphalt edge
	// 123.1: the side face of the asphalt slab, 8 cm high over the verge, drew a black line along the sand. A step of sand
	// half way up hides it. Only the Desert, whose sand is an opaque material as well
	UMaterialInterface* Skirt = GetWorld() && GetWorld()->GetMapName().Contains(TEXT("Desert"))
		? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Trail_Sand.M_Trail_Sand")) : nullptr;
	for (const float Band : { 1.f, -1.f })
	{
		if (Skirt && (Side == 0.f || Side == Band))
		{
			// 5 cm thick on purpose: thicker ribbons cast a shadow (AddRibbon)
			AddRibbon(0.25f, 0.05f, -0.04f, Skirt, 40.f, false, Band * (RoadWidthM * 0.5f + 0.125f), FromFraction, ToFraction, Path);
		}
	}
	for (const float Band : { 1.f, -1.f })
	{
		if (Side != 0.f && Side != Band)
		{
			continue;
		}
		const int32 Index = Band > 0.f ? 0 : 1;
		FringeMaterials.SetNum(2);
		if (!FringeMaterials[Index])
		{
			// The fade belongs to the band's outer long side: -Band puts the solid part at the asphalt edge
			// (Across 1 on the right-hand band, Across 0 on the left) and the dissolve toward the road centre.
			// The first version passed Band and had it backwards: solid on the road, frayed toward the verge.
			FringeMaterials[Index] = ShoulderMaterial(WidthM, 0.17f, 0.25f, -Band);
		}
		UMaterialInterface* Material = FringeMaterials[Index];
		// City, Neon and the station have no verge texture; their shoulder is a plain brown fallback, which as a
		// band on the tarmac would read as paint. Only the masked (dithered) verge makes a fringe
		if (!Material || Material->GetBlendMode() != BLEND_Masked)
		{
			return;
		}
		AddRibbon(WidthM, 0.02f, 0.004f, Material, 20.f, false, Band * Centre, FromFraction, ToFraction, Path, NetworkCullM(400.f));
	}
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

UMaterialInterface* AWLRoad::WaterSurface(EWater Kind)
{
	const bool bSea = Kind == EWater::Sea || Kind == EWater::Dock; // the dock starts from the sea's values
	// ponytail: sea color fixed to the island coast, parameters only once a second world with a sea should look different.
	// 105.3: Caribbean turquoise over the sandy shallows of 105.2 — more blue-green scattering, the red still absorbed
	// fast, so 1-4 m of water over white sand glows turquoise and the deep water stays blue
	// 105.11: less green scattered and more green absorbed than the first turquoise, so the deep water turns azure.
	// 105.12: halfway back — the 105.11 values (0.02, 0.11, 0.2, green absorption 0.12) read navy from the drone
	const FLinearColor SeaScattering(0.025f, 0.15f, 0.22f);
	if (!WaterMaterial)
	{
		return ColorMaterial(bSea ? SeaScattering * 3.f : RiverColor, 0.05f);
	}
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(WaterMaterial, this);
	// 109.1: the colours are meant per metre, but the engine takes them per centimetre: the sea was opaque after 5 cm,
	// a coat of paint without a ground and without a gradient from the beach to the deep. 109.3: river and pond too
	constexpr float PerMetre = 0.01f;
	if (bSea)
	{
		// 104.22: turquoise in the shallows instead of navy, a wider foam edge at the beach and a longer swell
		Material->SetVectorParameterValue(TEXT("Scattering"), SeaScattering * PerMetre);
		Material->SetVectorParameterValue(TEXT("Absorption"), FLinearColor(0.45f, 0.09f, 0.03f) * PerMetre);
		Material->SetVectorParameterValue(TEXT("Flow"), FLinearColor(-0.4f, 0.1f, 0.f));
		Material->SetVectorParameterValue(TEXT("FoamColor"), FLinearColor(1.f, 1.f, 1.f, 1.f)); // 105.11: pure white foam
		// 104.27: a smooth sea again instead of a blurred mirror — the roughness of 0.25 was there to hide the
		// blocky Lumen reflection, and it also swallowed the sun glint the reference photos live on
		// 105.11: 0.15 and steeper waves — at 0.10 the bridge rails and palms mirrored as ghosts in the sea.
		// 106.17: water reflections use SSR (r.Water.SingleLayer.Reflection=3 in DefaultEngine.ini); Lumen
		// reflected the sea plate itself (a flat cyan block) or the bridge deck as a blocky pale slab.
		// 0.30 blurs the SSR railing ghost at the bridges into a soft sheen, the sea still reads glossy
		Material->SetScalarParameterValue(TEXT("BaseRoughness"), 0.3f);
		// 109.1: 0.25 = 2 % reflection from straight above, as real water; the default 0.5 is 4 % and the low sun glared
		Material->SetScalarParameterValue(TEXT("Specular"), 0.25f);
		Material->SetScalarParameterValue(TEXT("Swell"), 1.f);
		Material->SetScalarParameterValue(TEXT("WaveStrength"), 1.4f);
		Material->SetScalarParameterValue(TEXT("WaveScale"), 2.6f); // wavelengths in metres: longer swell than the river default
		// 105.3: on the 1.2 % shallows 0.5 m of depth is a 40 m band; the 1.0 of the cliff coast was 80 m of foam
		// 105.11: 1.0 — the foam curve is cubic since then, a solid surf line over the first ~20 m and lace behind it
		Material->SetScalarParameterValue(TEXT("FoamDepthM"), 1.f);
		if (Kind == EWater::Dock) // 113.2: dark, calm dock water; the turquoise of the island read as a pool
		{
			Material->SetVectorParameterValue(TEXT("Scattering"), FLinearColor(0.00008f, 0.00028f, 0.00034f)); // per cm
			Material->SetVectorParameterValue(TEXT("Absorption"), FLinearColor(0.006f, 0.0024f, 0.002f));
			Material->SetScalarParameterValue(TEXT("Swell"), 0.f); // 109.1: no ocean swell between quay walls
			Material->SetScalarParameterValue(TEXT("WaveStrength"), 0.5f);
			Material->SetScalarParameterValue(TEXT("WaveScale"), 0.6f);
			Material->SetScalarParameterValue(TEXT("FoamDepthM"), 0.001f);
		}
		return Material;
	}
	Material->SetScalarParameterValue(TEXT("Specular"), 0.25f);
	Material->SetScalarParameterValue(TEXT("WaveScale"), 0.3f);
	if (Kind == EWater::Pond || Kind == EWater::Oasis)
	{
		// 109.3: clear and nearly still, a breath of wind in the mirror; no foam at the bank
		Material->SetVectorParameterValue(TEXT("Scattering"), FLinearColor(0.018f, 0.07f, 0.065f) * PerMetre);
		Material->SetVectorParameterValue(TEXT("Absorption"), FLinearColor(0.9f, 0.22f, 0.2f) * PerMetre);
		Material->SetScalarParameterValue(TEXT("WaveStrength"), 0.12f);
		// The screen-space reflection has holes behind trunks and riders, hard-edged in a perfect mirror
		Material->SetScalarParameterValue(TEXT("BaseRoughness"), 0.2f);
		Material->SetScalarParameterValue(TEXT("FoamDepthM"), 0.001f);
		if (Kind == EWater::Oasis) // 123.1: muddy green, dark in the middle; the clear pond read as a pool in the sand
		{
			Material->SetVectorParameterValue(TEXT("Scattering"), FLinearColor(0.030f, 0.045f, 0.032f) * PerMetre);
			Material->SetVectorParameterValue(TEXT("Absorption"), FLinearColor(0.70f, 0.35f, 0.55f) * PerMetre);
		}
		return Material;
	}
	// River and stream: a current along the ribbon with fine ripples, foam only in flecks at banks and stones (109.3)
	Material->SetVectorParameterValue(TEXT("Scattering"), RiverColor * PerMetre);
	Material->SetVectorParameterValue(TEXT("Absorption"), RiverAbsorption * PerMetre);
	Material->SetScalarParameterValue(TEXT("WaveStrength"), 0.6f);
	Material->SetScalarParameterValue(TEXT("FoamDepthM"), 0.3f);
	Material->SetScalarParameterValue(TEXT("Current"), 0.9f);
	Material->SetScalarParameterValue(TEXT("BaseRoughness"), 0.15f); // the ripples below a pixel; a mirror broke into blotches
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

bool AWLRoad::OnBridgeDeck(int32 EdgeIndex, float DistanceCm) const
{
	// 106.22: 104.29 bridge edges are deck only over their water runs (an empty list is all deck, as in
	// AddNetworkBridges); their shoulder and fringe ribbons would lay grass and the frayed verge out over the
	// water beside the deck
	if (!bNetworkMode || !NetworkEdgeBridge.IsValidIndex(EdgeIndex) || NetworkEdgeBridge[EdgeIndex].IsEmpty())
	{
		return false;
	}
	const TArray<FVector2D>* Runs = NetworkEdgeWaterCm.IsValidIndex(EdgeIndex) ? &NetworkEdgeWaterCm[EdgeIndex] : nullptr;
	return !Runs || Runs->IsEmpty() || WLOnBridgeWater(*Runs, DistanceCm);
}

bool AWLRoad::NeedsGuardRail(float DistanceCm, float Side) const
{
	// At the river and wherever the ground beside the road really drops (WLRailNeeded), except inside a place
	const float Length = Spline->GetSplineLength();
	const FVector P = Spline->GetLocationAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local);
	const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local) * Side;
	const bool bRiverSide = OnRiverSide(DistanceCm, Side);
	if (bRiverSide && !bRiverRail)
	{
		return false; // 119.1: the bed is 1.5 m deep and flat, no drop that needs a rail
	}
	// An oasis basin is a wide, shallow bowl, not a drop: a rail there would hide the water from the road
	const FVector2D Basin(P + Right * (RoadWidthM * 0.5f + 40.f) * 100.f);
	for (const FOasis& Oasis : OasisSpots)
	{
		if (FVector2D::DistSquared(Basin, Oasis.Center) < FMath::Square(Oasis.RadiusCm))
		{
			return false;
		}
	}
	// 112.2: the mean over 80 m of road; on a single point every bump on a slope near the limit cut the rail. A clear
	// drop at the point itself always counts (WLRailDropCm)
	const bool bPlace = IsInPlace(DistanceCm);
	float Mean = 0.f, Here = 0.f;
	for (int32 k = -2; k <= 2 && !bRiverSide && !bPlace; ++k)
	{
		const float D = FMath::Clamp(DistanceCm + k * 2000.f, 0.f, Length);
		const FVector At = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Out = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Side;
		const float Drop = At.Z - TerrainHeight(FVector2D(At + Out * (RoadWidthM * 0.5f + 20.f) * 100.f));
		Mean += Drop / 5.f;
		Here = k == 0 ? Drop : Here;
	}
	bool bDrops = bRiverSide || WLRailNeeded(WLRailDropCm(Mean, Here), bPlace);
	// 60.6: on a pass with hairpins the ground to the side falls away on both sides of the road, because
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
	// 122: the old part of a pass has stone parapets, steel only above a real drop
	if (bDrops && StoneEdgeFromFraction >= 0.f && Here < 1200.f && MirrorToAscent(DistanceCm) >= StoneEdgeFromFraction * Length)
	{
		return false;
	}
	return bDrops
		&& !IsInTunnel(DistanceCm) && !IsInBridge(DistanceCm) && !InPordoiWorks(DistanceCm)
		&& !NearBranch(P + Right * (RoadWidthM * 0.5f + 0.9f) * 100.f, RoadWidthM * 50.f + 500.f);
}

bool AWLRoad::IsInPlace(float DistanceCm) const
{
	const float At = DistanceCm / Spline->GetSplineLength();
	return ManholeSections.ContainsByPredicate([At](const FVector2D& Section) { return At >= Section.X && At <= Section.Y; });
}

bool AWLRoad::IsInTunnel(float DistanceCm) const
{
	return bTunnel
		&& FMath::Abs(MirrorToAscent(DistanceCm) - MirrorToAscent(TunnelFraction * Spline->GetSplineLength()))
			< TunnelLengthM * 50.f + 1000.f;
}

void AWLRoad::AddGuardRail(float StartFraction, float EndFraction, float Side, TArray<FTransform>* Pieces)
{
	if (bTimberRail) // 119.1
	{
		AddTimberRail(StartFraction, EndFraction, Side);
		return;
	}
	const float Length = Spline->GetSplineLength();
	const float Lateral = Side * (RoadWidthM * 0.5f + 0.9f);
	if (Pieces)
	{
		// 120.1: chords of about 4 m, each piece stretched to its own, so they meet end to end in a bend. The front of the
		// model is -Y here (+Y in Blender): along the road it looks left, so the rail on the left side runs backwards
		const float From = StartFraction * Length, Run = (EndFraction - StartFraction) * Length;
		const int32 Count = FMath::Max(1, FMath::RoundToInt32(Run / 400.f));
		auto Edge = [&](int32 i)
		{
			const float D = From + Run * i / Count;
			return FVector(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
				+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Lateral * 100.f);
		};
		FVector A = Edge(0);
		for (int32 i = 1; i <= Count; ++i)
		{
			const FVector B = Edge(i);
			const FVector Chord = Side > 0.f ? B - A : A - B;
			Pieces->Add(FTransform(Chord.Rotation(), (A + B) * 0.5f, FVector(Chord.Size() / 400.f, 1.f, 1.f)));
			A = B;
		}
		return;
	}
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
	AddRibbon(RiverCrossingWidthM, 0.04f, -1.2f, WaterSurface(EWater::River), 10.f, false, 0.f, 0.f, 1.f, Stream);
	Stream->DestroyComponent();
}

void AWLRoad::PrepareRelief()
{
	Pads.Reset();
	PadBounds = FBox2D(ForceInit);
	ReliefDelta.Reset();
	RoadBed = FWLRoadBed();
	const bool bRecorded = ShapePoints.Num() >= 3 && !bNetworkMode;
	if (bRecorded)
	{
		RoadBed.SetRoad(BuiltRoad(), LandscapeBounds().Min, LandscapeQuadM * 100.0);
	}
	if (ReliefColumns > 1 && ShapePoints.Num() >= 3)
	{
		for (int32 i = 0; i < Samples.Num(); i += 100) // the walk of FindNearest
		{
			ReliefDelta.Add(Samples[i].Z - WLRelief::HeightCm(ReliefDm, ReliefColumns, ReliefOriginM, ReliefStepM, FVector2D(Samples[i])));
		}
		UE_LOG(LogTemp, Display, TEXT("WL relief: %d x %d points of %.0f m, road %.1f to %.1f m above it"), ReliefColumns,
			ReliefDm.Num() / ReliefColumns, ReliefStepM, *Algo::MinElement(ReliefDelta) * 0.01f, *Algo::MaxElement(ReliefDelta) * 0.01f);
	}
	// The heights first, while TerrainHeight knows no pad yet
	TArray<FWLLevelPad> Found = LevelPads;
	for (FWLLevelPad& Pad : Found)
	{
		if (Pad.bGroundHeight)
		{
			Pad.At.Z = TerrainHeight(FVector2D(Pad.At), false);
		}
		PadBounds += FBox2D(FVector2D(Pad.At), FVector2D(Pad.At)).ExpandBy((Pad.HalfM.Size() + Pad.EdgeM) * 100.0);
	}
	Pads = MoveTemp(Found);
	if (!Pads.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("WL level pads: %d"), Pads.Num());
	}
	if (bRecorded)
	{
		// Last, when the slope beside the road is known. 10 cm more than the asphalt, or the 2 m chords of the samples
		// leave a sliver of it out in a hairpin
		FWLRoadBed Bed = RoadBed;
		Bed.Hold(RoadWidthM * 50.0 + 10.0, GroundBelowRoadCm);
		Bed.Hold((RoadWidthM * 0.5 + FlatWidthM) * 100.0, GroundBelowRoadCm);
		const bool bAll = !ReliefDelta.IsEmpty();
		TArray<FIntPoint> Keys;
		Bed.Points.GenerateKeyArray(Keys);
		TArray<float> Open; // the ground without the bed, only where it is asked for
		Open.Init(TNumericLimits<float>::Max(), Keys.Num());
		ParallelFor(Keys.Num(), [&](int32 i)
		{
			// A square beside a climbing road lies lower than the road at its upper end: the ground must not come through it
			const FVector2D At = Bed.Location(Keys[i]);
			if (!bAll || (PadBounds.bIsValid && PadBounds.IsInside(At) && Pads.ContainsByPredicate([&At](const FWLLevelPad& Pad)
				{ return WLRelief::PadMask(At, FVector2D(Pad.At), Pad.YawDeg, Pad.HalfM * 100.0, Pad.EdgeM * 100.f) > 0.f; })))
			{
				Open[i] = OpenTerrainHeight(At, false);
			}
		});
		for (int32 i = 0; i < Keys.Num(); ++i)
		{
			float& Point = Bed.Points[Keys[i]];
			if (bAll)
			{
				Point = FMath::Min(Point, Open[i]);
			}
			// Without a relief the slope only comes over the road in a few bends: the ground stays except there
			else if (Open[i] <= Point + 10.f)
			{
				Bed.Points.Remove(Keys[i]);
			}
		}
		RoadBed = MoveTemp(Bed);
		UE_LOG(LogTemp, Display, TEXT("WL road bed: %d grid points of the landscape held by the road"), RoadBed.Points.Num());
	}
}

TArray<FVector> AWLRoad::BuiltRoad() const
{
	const int32 Num = FMath::Clamp(FMath::CeilToInt32(GeometryEndFraction * Samples.Num()), 0, Samples.Num());
	TArray<FVector> Road(Samples.GetData(), Num);
	if (Num > 0)
	{
		Road.Add(Samples[Num % Samples.Num()]); // the summit, or the start again on a closed lap
	}
	return Road;
}

void AWLRoad::AddSupportWalls(UMaterialInterface* Stone)
{
	// Where two legs run closer together than the grid of the landscape is wide, the ground follows the lower one and the
	// upper one would hang in the air. A wall under the outer edge of its shoulder (AddAsphalt's ribbon is 4 m wider than the
	// asphalt; rails and roadside walls stand on it), down into the ground. 5 cm further in than the roadside walls, or
	// their faces would flicker. The nearest asphalt of another leg is 3.3 m away, across the inside of a hairpin 2.5 m
	const float OutM = RoadWidthM * 0.5f + 1.95f;
	// The shoulder ends 23 cm below the asphalt, so 40 cm show. Without a relief only where the bed took the ground away:
	// the shallow dips of that ground are its old look
	const bool bAll = !ReliefDelta.IsEmpty();
	const float AirCm = bAll ? 40.f : FWLRoadGround::DeepCm;
	TArray<FLandscapeCell> Cells;
	Cells.SetNum(1024);
	const auto Held = [this](const FVector2D& At) { float Z; return RoadBed.Height(At, [](const FVector2D&) { return 0.f; }, Z); };
	const TArray<FVector> Road = BuiltRoad();
	const FBox2D Bounds = LandscapeBounds();
	const float Length = Spline->GetSplineLength();
	int32 Walls = 0;
	float WallCm = 0.f, Deepest = 0.f;
	for (const float Side : { -1.f, 1.f })
	{
		int32 First = INDEX_NONE, Last = INDEX_NONE;
		float Deep = 0.f;
		for (int32 i = 0; i <= Road.Num(); ++i)
		{
			float Air = 0.f;
			if (i < Road.Num())
			{
				const FVector2D Right = FVector2D(SampleRights[i % Samples.Num()]).GetSafeNormal() * Side;
				const FVector2D Foot = FVector2D(Road[i]) + Right * OutM * 100.f;
				if (bAll || Held(Foot) || Held(FVector2D(Road[i]) + Right * RoadWidthM * 50.f))
				{
					Air = static_cast<float>(Road[i].Z) - LandscapeHeight(Foot, Bounds, Cells.GetData(), Cells.Num());
				}
			}
			if (Air > AirCm)
			{
				First = First == INDEX_NONE ? i : First;
				Last = i;
				Deep = FMath::Max(Deep, Air);
			}
			else if (First != INDEX_NONE && (i - Last > 3 || i == Road.Num())) // gaps up to 6 m stay closed
			{
				const float From = FMath::Max((First - 1) * SampleStep, 0.f), To = FMath::Min((Last + 1) * SampleStep, Length);
				AddRibbon(0.45f, Deep / 100.f + 0.5f, -0.1f, Stone, 4.f, false, Side * OutM, From / Length, To / Length);
				++Walls;
				WallCm += To - From;
				Deepest = FMath::Max(Deepest, Deep);
				First = INDEX_NONE;
				Deep = 0.f;
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL support walls: %d over %.0f m, up to %.1f m high"), Walls, WallCm / 100.f, Deepest / 100.f);
}

void AWLRoad::FindTerraces()
{
	TerraceSpots.Reset();
	if (Terraces.IsEmpty())
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	for (const FVector& Terrace : Terraces)
	{
		const float D = FMath::Frac(Terrace.X) * Length;
		const FVector Road = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		FTerrace& Spot = TerraceSpots.AddDefaulted_GetRef();
		Spot.Center = FVector2D(Road
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * Terrace.Y * 100.f);
		Spot.RadiusCm = Terrace.Z * 100.f;
		// At most 9 m below the road: from further down the verge hides a farm up to its ridge
		Spot.FlatCm = FMath::Max(PassHeight(Spot.Center.Size()) + TerrainLift, static_cast<float>(Road.Z) - 900.f);
	}
	UE_LOG(LogTemp, Display, TEXT("WL terraces: %d"), TerraceSpots.Num());
}

// Desert oases (23.3): a pond and a ring of trees in a flat basin a little way off the road. The spots are
// searched before the landscape is baked, because TerrainHeight flattens the basin around them; side paths
// are already fixed by then, so the search keeps clear of them.
void AWLRoad::FindOasisSpots()
{
	OasisSpots.Reset();
	if (Spline && !PondSites.IsEmpty())
	{
		for (const FWLPathSite& Site : PondSites) // 121.4
		{
			FVector At;
			FOasis Pond;
			Pond.RadiusCm = Site.RadiusM * 100.f;
			Pond.RimCm = 1500.f;
			const bool bPath = SitePoint(Site, At);
			Pond.Center = FVector2D(At);
			Pond.FlatCm = At.Z - 100.f;
			// 550: half a road and what stands beside it. The side paths have their height from before the flattening
			const float Reach = Pond.RadiusCm + Pond.RimCm + 550.f;
			if (!bPath || NearBranch(At, Reach) || FindNearest(Pond.Center).Distance < Reach)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL pond skipped at %.3f of path %d: no clear spot"), Site.Fraction, Site.Branch);
				continue;
			}
			OasisSpots.Add(Pond);
		}
		UE_LOG(LogTemp, Display, TEXT("WL ponds: %d"), OasisSpots.Num());
		return;
	}
	if (Spline && !OasisSites.IsEmpty()) // 123.1
	{
		for (const FWLPathSite& Site : OasisSites)
		{
			FVector At;
			if (!SitePoint(Site, At))
			{
				continue;
			}
			FOasis Oasis;
			Oasis.Center = FVector2D(At);
			Oasis.RadiusCm = Site.RadiusM * 100.f;
			Oasis.FlatCm = At.Z - Site.DropM * 100.f;
			Oasis.BlendCm = Site.BlendM * 100.f;
			Oasis.Trees = Site.Trees;
			Oasis.Name = Site.Name;
			const float D = Site.Fraction * PathOf(Site.Branch)->GetSplineLength();
			if ((Site.Branch < 0 && (IsInTunnel(D) || IsInBridge(D, 1500.f))) || NearBranch(FVector(Oasis.Center, 0.f), Oasis.RadiusCm + 3000.f))
			{
				UE_LOG(LogTemp, Warning, TEXT("WL oasis %s skipped at %.3f: no clear spot"), *Site.Name, Site.Fraction);
				continue;
			}
			OasisSpots.Add(Oasis);
			UE_LOG(LogTemp, Display, TEXT("WL oasis %s at %.2f km, %.0f m beside the road"), *Site.Name, D / 100000.f, FMath::Abs(Site.OffsetM));
		}
		return;
	}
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
	const bool bVillage = !PondSites.IsEmpty(); // 121.4
	for (const FOasis& Oasis : OasisSpots)
	{
		// 109.3: the water lies in a hollow of the basin (TerrainHeight), so the bank draws its outline and the slab
		// ends under the sand. It was a square on flat ground before
		const float SizeM = Oasis.RadiusCm / 100.f * 0.92f;
		AddBox(FVector(Oasis.Center, Oasis.FlatCm - WLPondWaterCm - 2.f), FRotator::ZeroRotator, FVector(SizeM, SizeM, 0.04f),
			WaterSurface(OasisSites.IsEmpty() || bVillage ? EWater::Pond : EWater::Oasis))->SetCastShadow(false);
		++Ponds;
		if (bVillage)
		{
			const auto Around = [&](const TArray<TObjectPtr<UStaticMesh>>& Meshes, int32 Num, float OutCm, float SpreadCm, float Scale, const float* WaterZ)
			{
				for (int32 i = 0; i < Num && !Meshes.IsEmpty(); ++i)
				{
					const float Angle = UE_TWO_PI * (i + Rng.FRandRange(-0.35f, 0.35f)) / Num;
					const float Radius = WLPondShoreCm(Oasis.RadiusCm, Angle, Oasis.Phase()) + OutCm + Rng.FRandRange(-SpreadCm, SpreadCm);
					const float Yaw = Rng.FRandRange(0.f, 360.f), Size = Scale * Rng.FRandRange(0.85f, 1.2f);
					const FVector2D Spot = Oasis.Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
					if (UStaticMesh* Mesh = Meshes[i % Meshes.Num()])
					{
						Structures.FindOrAdd(Mesh).Add(FTransform(FRotator(0.f, Yaw, 0.f),
							FVector(Spot, WaterZ ? *WaterZ : TerrainHeight(Spot) - 3.f), FVector(WaterZ ? 1.f : Size)));
					}
				}
			};
			const float WaterZ = Oasis.FlatCm - WLPondWaterCm;
			Around(OasisTrees, 3, 260.f, 60.f, 1.6f, nullptr);
			Around(PondPlants, 26, 0.f, 70.f, 1.3f, nullptr);
			Around(PondBirds, 5, -550.f, 250.f, 1.f, &WaterZ);
			Trees += 3;
			KeepOut.Add(FVector(Oasis.Center, Oasis.RadiusCm * 0.5f));
			continue;
		}
		if (!OasisSites.IsEmpty()) // 123.1
		{
			FRandomStream Plants(Seed * 17 + 5 + Ponds * 101);
			AddOasisPlants(Oasis, Plants, Trees);
			KeepOut.Add(FVector(Oasis.Center, Oasis.RadiusCm * 0.5f + 400.f));
			continue;
		}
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
			const float Radius = WLPondShoreCm(Oasis.RadiusCm, Angle, Oasis.Phase()) + 350.f + Rng.FRand() * 600.f;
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

void AWLRoad::AddRiverRocks()
{
	if (RiverWidthM <= 0.f || RiverRocks.IsEmpty() || bNetworkMode)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const float From = RiverStartFraction * Length + WLRiverRockGapCm;
	// 119.2: the foot of the waterfall is the first entry, its white water comes from the same shader
	const float To = (RiverRockSpots.IsEmpty() ? FMath::Min(RiverEndFraction * Length, GeometryEndCm(Length)) : float(RiverRockSpots[0].X))
		- WLRiverRockGapCm;
	FRandomStream Rng(Seed * 23 + 11);
	// From the waterfall downstream: the first stone lies in its clearing, where the road sees the river best
	for (float D = To; D > From; D -= WLRiverRockGapCm + Rng.FRand() * 5000.f)
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector Ahead = Spline->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const float Across = (Rng.FRand() - 0.5f) * (RiverWidthM * 100.f - 700.f); // off the shallow banks
		// One big stone, two small ones in its lee
		for (int32 k = 0; k < 3; ++k)
		{
			UStaticMesh* Mesh = RiverRocks[Rng.RandRange(0, RiverRocks.Num() - 1)];
			const float RadiusCm = k == 0 ? Rng.FRandRange(80.f, 140.f) : Rng.FRandRange(30.f, 55.f);
			const float TopCm = k == 0 ? Rng.FRandRange(35.f, 75.f) : Rng.FRandRange(5.f, 20.f); // above the water
			const float Back = k == 0 ? 0.f : Rng.FRandRange(100.f, 260.f);
			const float Beside = k == 0 ? 0.f : (k == 1 ? 1.f : -1.f) * Rng.FRandRange(60.f, 150.f);
			const float Yaw = Rng.FRand() * 360.f;
			const FVector Spot = P + Right * (RiverOffsetM * 100.f + Across + Beside) - Ahead * Back;
			const bool bAtBridge = KeepOut.ContainsByPredicate([&Spot](const FVector& Keep)
				{ return FVector2D::Distance(FVector2D(Keep), FVector2D(Spot)) < Keep.Z + 400.f; });
			if (!Mesh || bAtBridge)
			{
				if (k == 0)
				{
					break;
				}
				continue;
			}
			// Real width at the water, tall enough to stand on the bed (1.1 m below the water) and 20 cm in it
			const FBoxSphereBounds Bounds = Mesh->GetBounds();
			const float Scale = RadiusCm / FMath::Max(FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y), 1.f);
			const float ScaleZ = FMath::Max(Scale, (TopCm + 130.f) / FMath::Max(Bounds.BoxExtent.Z * 2.f, 1.f));
			const float Z = P.Z - 40.f + TopCm - (Bounds.Origin.Z + Bounds.BoxExtent.Z) * ScaleZ;
			// Some scans stand beside their pivot: the middle of the stone belongs on the spot, the white water is drawn round it
			const FRotator Rot(0.f, Yaw, 0.f);
			const FVector Pivot = Rot.RotateVector(FVector(Bounds.Origin.X, Bounds.Origin.Y, 0.f)) * Scale;
			Structures.FindOrAdd(Mesh).Add(FTransform(Rot, FVector(Spot.X - Pivot.X, Spot.Y - Pivot.Y, Z), FVector(Scale, Scale, ScaleZ)));
			if (k == 0)
			{
				RiverRockSpots.Add(FVector(D, Across, RadiusCm * 0.8f)); // narrower at the water than its bounding box
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL river: %d stones with white water"), RiverRockSpots.Num());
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

bool AWLRoad::HasSidewalk(float D, float Side) const
{
	if (!bSidewalks)
	{
		return false;
	}
	// Open at the junction mouth of a side path, otherwise one would ride over the curb
	// Only on the side the side path branches off to: shallow branches lie close to the center line at first
	const FVector2D Center(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
	const FVector2D Right(Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
	const FVector2D Walk = Center + Right * Side * (RoadWidthM * 0.5f + 1.3f) * 100.f;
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
	UInstancedStaticMeshComponent* Zebra = AddCubeLayer(ColorMaterial(FLinearColor(0.8f, 0.8f, 0.8f), 0.6f), 0.f);
	UMaterialInterface* Kerb = ColorMaterial(FLinearColor(0.55f, 0.55f, 0.52f), 0.85f);
	TArray<FTransform> Lights;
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
					Zebra->AddInstance(FTransform(ZebraRot, P + Across * (k - (Stripes - 1) * 0.5f) * 100.f + FVector(0.f, 0.f, 2.f),
						FVector(3.f, 0.5f, 0.02f)));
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
		// Traffic lights at the four corners of the overlap. The corners are a parallelogram; the sign of the
		// junction angle says which side road B takes.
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
			Lights.Add(FTransform(Flat, FVector(Base.X, Base.Y, Z)));
		}
	}
	AddTrafficLights(Lights, -60.f, 380.f, false); // mast 60 cm in the ground; both roads are ridden, so no red
}

void AWLRoad::AddTrafficLights(const TArray<FTransform>& Feet, float MastLowCm, float MastHighCm, bool bSideRed)
{
	// 113.1: the lit lamp glows (M_Neon), the two others are as dark as the housing; before, all three were painted
	// alike. Mast without a cull distance, head and lamps gone at 250 m, as the single boxes had it (AddBox)
	UMaterialInterface* Black = ColorMaterial(FLinearColor(0.05f, 0.05f, 0.05f), 0.5f);
	UMaterialInterface* Neon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Neon"));
	auto LampLayer = [&](const FLinearColor& Color)
	{
		UMaterialInterface* Paint = nullptr;
		if (Neon)
		{
			UMaterialInstanceDynamic* Glow = UMaterialInstanceDynamic::Create(Neon, this);
			Glow->SetVectorParameterValue(TEXT("Tint"), Color);
			Paint = Glow;
		}
		return AddCubeLayer(Paint ? Paint : ColorMaterial(Color, 0.3f), 250.f);
	};
	UInstancedStaticMeshComponent* Masts = AddCubeLayer(Black, 0.f);
	UInstancedStaticMeshComponent* Heads = AddCubeLayer(Black, 250.f);
	// Bluish like a real one: a glowing pure green turns yellowish in the tone mapping
	UInstancedStaticMeshComponent* Green = LampLayer(FLinearColor(0.f, 0.8f, 0.3f));
	UInstancedStaticMeshComponent* Red = bSideRed ? LampLayer(FLinearColor(0.9f, 0.02f, 0.01f)) : nullptr;
	for (const FTransform& Foot : Feet)
	{
		auto Add = [&Foot](UInstancedStaticMeshComponent* Layer, const FVector& At, const FVector& SizeM)
		{
			Layer->AddInstance(FTransform(Foot.GetRotation(), Foot.TransformPosition(At), SizeM));
		};
		Add(Masts, FVector(0.f, 0.f, (MastLowCm + MastHighCm) * 0.5f), FVector(0.15f, 0.15f, (MastHighCm - MastLowCm) * 0.01f));
		Add(Heads, FVector(0.f, 0.f, 330.f), FVector(0.3f, 0.35f, 1.f));
		// Lamps 1 cm proud of the head along the road, so both riding directions see them: red, amber, green
		for (int32 k = 0; k < 3; ++k)
		{
			Add(k == 2 ? Green : Heads, FVector(0.f, 0.f, 360.f - k * 30.f), FVector(0.32f, 0.2f, 0.2f));
		}
		if (Red)
		{
			// Only on the face away from the road (+Y of the foot): the side street drives towards it, the rider sees none
			Add(Red, FVector(0.f, 13.5f, 360.f), FVector(0.2f, 0.1f, 0.2f));
		}
	}
}

void AWLRoad::AddCrossStreets()
{
	// Cross street: 0.7 x as wide as the road, 60 m to each side, top edge 1 cm below the asphalt.
	// Crosswalks before and behind the junction, traffic lights at the four corners; no houses there.
	// ponytail: visual only, the cross streets are not drivable (no network node); traffic lights without switching
	const float Half = RoadWidthM * 35.f;
	// 113.1: one instanced component per material instead of one component per box (520 on the City lap)
	UInstancedStaticMeshComponent* Asphalt = AddCubeLayer(RoadMaterial ? RoadMaterial.Get() : ColorMaterial(RoadColor), 0.f);
	UInstancedStaticMeshComponent* Zebra = AddCubeLayer(ColorMaterial(FLinearColor(0.8f, 0.8f, 0.8f), 0.6f), 0.f);
	UInstancedStaticMeshComponent* Paving = bSidewalks
		? AddCubeLayer(SidewalkMaterial ? SidewalkMaterial.Get() : ColorMaterial(FLinearColor(0.38f, 0.37f, 0.35f), 0.9f), 0.f)
		: nullptr; // as the main sidewalks
	TArray<FTransform> Lights;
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
			Asphalt->AddInstance(FTransform(Rot, P + Right * Side * (RoadWidthM * 50.f + 3000.f) - FVector(0.f, 0.f, 11.f),
				FVector(Half / 50.f, 60.f, 0.2f)));
			// 23.6: a 2 m sidewalk on both edges of the cross street, slabs 11 cm above the asphalt like the main
			// ones; they start behind the main sidewalk (2.3 m), coplanar slabs would flicker
			if (Paving)
			{
				for (const float Edge : { -1.f, 1.f })
				{
					const float Z = Spline->GetLocationAtDistanceAlongSpline(D + Edge * (Half + 100.f), ESplineCoordinateSpace::Local).Z;
					FVector Center = P + Right * Side * (RoadWidthM * 50.f + 3120.f) + Rot.RotateVector(FVector(Edge * (Half + 100.f), 0.f, 0.f));
					Center.Z = Z - 4.f;
					Paving->AddInstance(FTransform(Flat, Center, FVector(2.f, 57.6f, 0.3f)));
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
				Zebra->AddInstance(FTransform(ZRot, Z + ZRight * (k - (Stripes - 1) * 0.5f) * 100.f + FVector(0.f, 0.f, 1.f),
					FVector(3.f, 0.5f, 0.02f)));
			}
			// Traffic lights at the corners: green along the road, red towards the side street
			for (const float Lateral : { -1.f, 1.f })
			{
				const float LightAt = D + Side * (Half + 150.f);
				const FVector Base = Spline->GetLocationAtDistanceAlongSpline(LightAt, ESplineCoordinateSpace::Local)
					+ Spline->GetRightVectorAtDistanceAlongSpline(LightAt, ESplineCoordinateSpace::Local) * Lateral * (RoadWidthM * 50.f + 80.f);
				Lights.Add(FTransform(FRotator(0.f, Flat.Yaw + (Lateral < 0.f ? 180.f : 0.f), 0.f), Base)); // +Y away from the road
			}
		}
	}
	AddTrafficLights(Lights, 0.f, 400.f, true);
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
	AddBox(Center - FVector(0.f, 0.f, 25.f), Rot, FVector(50.f, 50.f, 0.5f),
		SidewalkMaterial ? SidewalkMaterial.Get() : ColorMaterial(FLinearColor(0.3f, 0.29f, 0.27f), 0.9f)); // 113.2: slabs
	for (int32 k = 0; k < 4; ++k) // basin edge 8 x 8 m
	{
		const FRotator Edge(0.f, Yaw + 90.f * k, 0.f);
		AddBox(Center + Edge.RotateVector(FVector(375.f, 0.f, 30.f)), Edge, FVector(0.5f, 8.f, 0.6f), Stone);
	}
	AddBox(Center + FVector(0.f, 0.f, 40.f), Rot, FVector(7.f, 7.f, 0.04f), WaterSurface(EWater::Pond))->SetCastShadow(false);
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
		// The long side lies on the circle (113.2: the bench is long on X, it used to point at the fountain)
		const float Turn = Bounds.BoxExtent.X > Bounds.BoxExtent.Y ? 90.f : 0.f;
		Structures.FindOrAdd(Prop).Add(FTransform(FRotator(0.f, Angle + Turn, 0.f), Location));
	}
	KeepOut.Add(FVector(Center.X, Center.Y, 3600.f)); // half the diagonal of the square
}

void AWLRoad::AddHarbor()
{
	// Basin (terrain 6 m below the road, TerrainHeight) with water 1.5 m below the road, quay walls on all four sides,
	// ships along the road, promenade and containers in AddHarborQuay. Walls 2 landscape grid cells thick and centered on the mask edge,
	// otherwise the slope shows between the grid points as a trench next to the wall.
	// ponytail: closed basin without an exit; HarborFraction no closer than 50 m to start/finish (no seam handling)
	const float Length = Spline->GetSplineLength();
	const float D = HarborFraction * Length;
	const float F0 = (D - HarborHalfCm) / Length, F1 = (D + HarborHalfCm) / Length;
	const float Near = HarborNearCm() / 100.f, Far = HarborFarCm() / 100.f;
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.4f, 0.39f, 0.36f), 0.9f);
	AddRibbon(Far - Near, 0.04f, -1.5f, WaterSurface(EWater::Dock), 10.f, false, (Near + Far) * 0.5f, F0, F1);
	const float Wall = LandscapeQuadM * 2.f;
	for (const float Lateral : { Near, Far })
	{
		AddRibbon(Wall, 6.5f, 0.f, Concrete, 10.f, false, Lateral, F0, F1); // 113.2: paving lies on top, see below
	}
	for (const float At : { D - HarborHalfCm, D + HarborHalfCm })
	{
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local) + Right * (Near + Far) * 50.f;
		AddBox(P - FVector(0.f, 0.f, 325.f), FRotator(0.f, Right.Rotation().Yaw - 90.f, 0.f), FVector(Wall, Far - Near + Wall, 6.5f), Concrete);
	}
	AddHarborQuay(D, Near + Wall * 0.5f, Far - Wall * 0.5f, HarborHalfCm / 100.f - Wall * 0.5f, Wall);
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
		FVector Location = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local) + Right * (k ? Far - Wall * 0.5f - 4.f : Near + Wall * 0.5f + 4.f) * 100.f;
		// 113.2: one moored at the promenade, one across the basin. The model's 23 m lie on its X axis: with the old half
		// turn both lay across the road, the first one through the quay wall
		const FRotator Rot(0.f, Right.Rotation().Yaw - 90.f, 0.f);
		Location -= Rot.RotateVector(Ship.GetCenter() * FVector(1.f, 1.f, 0.f));
		Location.Z -= 150.f; // the model's waterline is its z 0 (105.8)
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
	// 113.2: proof in the log of every run that the basin (half diagonal, a lower bound) keeps clear
	const FVector2D Middle(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
		+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * (Near + Far) * 50.f);
	double SidePathCm = TNumericLimits<double>::Max();
	for (const FVector& Sample : BranchSamples)
	{
		SidePathCm = FMath::Min(SidePathCm, FVector2D::Distance(Middle, FVector2D(Sample)));
	}
	UE_LOG(LogTemp, Display, TEXT("WL harbor: at %.2f km, %s, %s"), D / 100000.f,
		bTunnel ? *FString::Printf(TEXT("%.0f m to the tunnel"), (FMath::Abs(HarborFraction - TunnelFraction) * Length - HarborHalfCm) / 100.f - TunnelLengthM * 0.5f) : TEXT("no tunnel"),
		BranchSamples.IsEmpty() ? TEXT("no side path")
			: *FString::Printf(TEXT("%.0f m to the nearest side path"), SidePathCm / 100.f - FVector2D(HarborHalfCm / 100.f, (Far - Near) * 0.5f).Size()));
}

void AWLRoad::AddCanal()
{
	// 117.3: paved quays over both banks of the river bed. The banks lie on the landscape grid, so the near quay reaches from
	// the sidewalk to 2 m into the bed, the far one as far out; a slab two grid cells thick covers each end (as AddHarbor)
	const float Length = Spline->GetSplineLength();
	const float From = RiverStartFraction * Length, To = RiverEndFraction * Length;
	const float Wall = LandscapeQuadM * 200.f;
	const float F0 = FMath::Max(0.f, From - Wall * 0.5f) / Length, F1 = FMath::Min(Length, To + Wall * 0.5f) / Length;
	const float Walk = RoadWidthM * 0.5f + (bSidewalks ? 2.3f : 0.f);
	const float Edge = RiverOffsetM - RiverWidthM * 0.5f + 2.f, FarEdge = RiverOffsetM + RiverWidthM * 0.5f - 2.f;
	const float Quay = Edge - Walk;
	UMaterialInterface* Paving = SidewalkMaterial ? SidewalkMaterial.Get() : ColorMaterial(FLinearColor(0.38f, 0.37f, 0.35f), 0.9f);
	AddRibbon(Quay, 2.f, 0.11f, Paving, 20.f, false, (Walk + Edge) * 0.5f, F0, F1);
	AddRibbon(Quay, 2.f, 0.11f, Paving, 20.f, false, FarEdge + Quay * 0.5f, F0, F1);

	// Railing along the road's side and across both ends
	UMaterialInterface* Steel = ColorMaterial(FLinearColor(0.07f, 0.07f, 0.09f), 0.4f);
	UInstancedStaticMeshComponent* Posts = AddCubeLayer(Steel, 150.f);
	const float RailM = Edge - 0.3f;
	auto At = [&](float D, float RightM)
	{
		return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * RightM * 100.f;
	};
	auto Yaw = [&](float D) { return FRotator(0.f, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw, 0.f); };
	const float Rail0 = From + Wall * 0.5f - 30.f, Rail1 = To - Wall * 0.5f + 30.f;
	for (float D = Rail0; D <= Rail1; D += 200.f)
	{
		Posts->AddInstance(FTransform(Yaw(D), At(D, RailM) + FVector(0.f, 0.f, 58.f), FVector(0.05f, 0.05f, 0.96f)));
	}
	for (const float Top : { 0.57f, 1.07f })
	{
		AddRibbon(0.05f, 0.05f, Top, Steel, 20.f, false, RailM, Rail0 / Length, Rail1 / Length);
	}
	for (const bool bEnd : { false, true })
	{
		const float D = bEnd ? To : From, RailCm = bEnd ? Rail1 : Rail0;
		// 1 cm under the quays, which it touches
		AddBox(At(D, RiverOffsetM) - FVector(0.f, 0.f, 140.f), Yaw(D), FVector(Wall * 0.01f, FarEdge - Edge + 0.2f, 3.f), Paving);
		for (float M = RailM; M <= FarEdge + 0.3f; M += 2.f)
		{
			Posts->AddInstance(FTransform(Yaw(RailCm), At(RailCm, M) + FVector(0.f, 0.f, 58.f), FVector(0.05f, 0.05f, 0.96f)));
		}
		for (const float Z : { 54.5f, 104.5f })
		{
			AddBox(At(RailCm, RiverOffsetM) + FVector(0.f, 0.f, Z), Yaw(RailCm), FVector(0.05f, FarEdge - RailM + 0.3f, 0.05f), Steel);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL canal: km %.2f to %.2f, water %.1f m wide, quay %.1f to %.1f m"), From / 100000.f, To / 100000.f,
		FarEdge - Edge, Walk, Edge);
}

void AWLRoad::LightLamps(UInstancedStaticMeshComponent* Comp, const TArray<FTransform>& Lamps)
{
	const UStaticMesh* Mesh = Comp->GetStaticMesh();
	if (!bLampLights || !Mesh || !Mesh->GetName().StartsWith(TEXT("street_lamp")))
	{
		return;
	}
	// The panes hide the bulb (every imported material is opaque), so they glow themselves. Only here: the
	// lamps of the other worlds keep the look of the import
	if (UMaterialInterface* Pane = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_LampPane.MI_LampPane"),
		nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		for (const FName& Slot : Comp->GetMaterialSlotNames())
		{
			if (Slot.ToString().EndsWith(TEXT("_glass")))
			{
				Comp->SetMaterialByName(Slot, Pane);
			}
		}
	}
	const FVector Head = WLStreetLights::Head(Mesh->GetBounds());
	for (const FTransform& Lamp : Lamps)
	{
		const FVector At = Lamp.TransformPosition(Head);
		// 125.5: in a network the nearest road is any of its edges, not the first one
		const FNearest Near = FindNearest(FVector2D(At));
		const FVector Road = bNetworkMode ? FVector(Near.Point, At.Z) : Spline->GetLocationAtDistanceAlongSpline(Near.Along, ESplineCoordinateSpace::Local);
		LampHeads.Add(At + (Road - At).GetSafeNormal2D() * WLStreetLights::RoadwardsCm);
		LampColors.Add(WLStreetLights::Color);
	}
}

// 113.2: the waterfront round the basin. EdgeM and FarEdgeM are the two long quay edges (m to the right of the road),
// HalfM half the length of the water, WallM the depth of the quays. Everything stands on slabs level with the sidewalk.
void AWLRoad::AddHarborQuay(float D, float EdgeM, float FarEdgeM, float HalfM, float WallM)
{
	const float Length = Spline->GetSplineLength();
	constexpr float Quay = 11.f; // top of the slabs above the road (cm), as the sidewalk
	const float Walk = RoadWidthM * 0.5f + 2.3f; // outer edge of the sidewalk
	// U metres along the road from the middle of the basin, V metres to the right of the road, Z cm above the road
	auto Place = [&](float U, float V, float Z, float Roll = 0.f)
	{
		const float At = D + U * 100.f;
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		return FTransform(FRotator(0.f, Right.Rotation().Yaw - 90.f, Roll),
			Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local) + Right * V * 100.f + FVector(0.f, 0.f, Z));
	};
	TMap<UMaterialInterface*, TArray<FTransform>> Cubes;
	auto Cube = [&](UMaterialInterface* Material, float U, float V, float Z, const FVector& SizeM, float Roll = 0.f)
	{
		FTransform& Part = Cubes.FindOrAdd(Material).Add_GetRef(Place(U, V, Z, Roll));
		Part.SetScale3D(SizeM);
	};
	// The parts of a model from HarborProps; without it the piece is left out. In components of their own, not in
	// Structures: there they would join the street lamps of the scatter, and check_placement.py would probe the dug
	// ground 6 m below the quay
	TMap<UStaticMesh*, TArray<FTransform>> Props;
	auto Prop = [&](const TCHAR* Name, const FTransform& At)
	{
		for (UStaticMesh* Mesh : HarborProps)
		{
			if (Mesh && Mesh->GetName().StartsWith(Name))
			{
				Props.FindOrAdd(Mesh).Add(At);
			}
		}
	};

	UMaterialInterface* Slabs = SidewalkMaterial ? SidewalkMaterial.Get() : ColorMaterial(FLinearColor(0.24f, 0.24f, 0.235f), 0.9f);
	UMaterialInterface* Coping = ColorMaterial(FLinearColor(0.42f, 0.42f, 0.41f), 0.85f);
	auto Fraction = [&](float U) { return (D + U * 100.f) / Length; };
	const float End = HalfM + WallM + 5.f; // the promenade runs 5 m past the basin's end walks
	AddRibbon(EdgeM - Walk, 0.3f, Quay / 100.f, Slabs, 20.f, false, (Walk + EdgeM) * 0.5f, Fraction(-End), Fraction(End));
	AddRibbon(WallM, 0.3f, Quay / 100.f, Slabs, 20.f, false, FarEdgeM + WallM * 0.5f, Fraction(-HalfM), Fraction(HalfM));
	for (const float V : { EdgeM - 0.15f, FarEdgeM + 0.15f })
	{
		AddRibbon(0.5f, 0.4f, 0.2f, Coping, 20.f, false, V, Fraction(-HalfM), Fraction(HalfM)); // hides the seam of slab and wall
	}
	const float Across = FarEdgeM - EdgeM;
	UMaterialInterface* Iron = ColorMaterial(FLinearColor(0.04f, 0.04f, 0.04f), 0.5f);
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.75f, 0.76f, 0.77f), 0.5f);
	for (const float Side : { -1.f, 1.f })
	{
		// 1 cm over the long quays: the road bends, so the corners overlap by a hand's breadth
		Cube(Slabs, Side * (HalfM + WallM * 0.5f), (EdgeM + FarEdgeM + WallM) * 0.5f, Quay + 1.f - 15.f, FVector(WallM, Across + WallM, 0.3f));
		Cube(Coping, Side * (HalfM + 0.15f), (EdgeM + FarEdgeM) * 0.5f, 0.f, FVector(0.5f, Across, 0.4f));
		for (const float Z : { 45.f, 75.f, 105.f })
		{
			Cube(White, Side * (HalfM + 1.f), (EdgeM + FarEdgeM) * 0.5f, Quay + Z, FVector(0.05f, Across, 0.05f));
		}
		for (float V = EdgeM; V <= FarEdgeM; V += 2.5f)
		{
			Cube(White, Side * (HalfM + 1.f), V, Quay + 53.f, FVector(0.07f, 0.07f, 1.06f));
		}
	}

	// Promenade: railing a metre back from the edge, bollards on the water side of it, lamps and benches behind
	const float RailV = EdgeM - 1.f;
	for (float U = -HalfM - 1.f; U <= HalfM + 1.f; U += 2.f)
	{
		Cube(White, U, RailV, Quay + 53.f, FVector(0.07f, 0.07f, 1.06f));
		for (const float Z : { 45.f, 75.f, 105.f })
		{
			if (U + 2.f <= HalfM + 1.f)
			{
				Cube(White, U + 1.f, RailV, Quay + Z, FVector(2.f, 0.05f, 0.05f));
			}
		}
	}
	for (int32 k = -4; k <= 4; ++k)
	{
		Cube(Iron, k * 10.f, EdgeM - 0.15f, 45.f, FVector(0.3f, 0.3f, 0.5f));
	}
	for (int32 k = -3; k <= 3; ++k)
	{
		Prop(TEXT("street_lamp_01"), Place(k * 15.f, EdgeM - 1.8f, Quay));
		if (k < 3)
		{
			Prop(TEXT("modular_street_seating"), Place(k * 15.f + 7.5f, EdgeM - 3.1f, Quay));
		}
		if (k % 2 == 0)
		{
			Prop(TEXT("lifebuoy"), Place(k * 15.f + 2.f, RailV - 0.13f, Quay + 72.f));
		}
	}
	// Crates waiting for the ship: a stack of three layers at the start of the quay
	for (int32 Level = 0; Level < 3; ++Level)
	{
		for (int32 i = 0; i < (4 - Level) * 2; ++i)
		{
			Prop(TEXT("wooden_crate_01"), Place(-HalfM - 4.f + (i / 2 + Level * 0.5f) * 0.9f, EdgeM - 3.f + (i % 2) * 0.46f, Quay + Level * 34.f));
		}
	}

	// Café beside the end walk, where it does not stand before the ships: a white kiosk with a hatch and a striped awning to the
	// road, tables under parasols, planters towards the sidewalk
	UMaterialInterface* Petrol = ColorMaterial(FLinearColor(0.f, 0.107f, 0.138f), 0.6f);
	UMaterialInterface* Dark = ColorMaterial(FLinearColor(0.02f, 0.025f, 0.03f), 0.15f);
	UMaterialInterface* Stucco = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Wall_Coast.M_Stone_Wall_Coast"));
	const float CafeU = HalfM + 7.f, CafeV = EdgeM - 3.4f, Front = CafeV - 1.8f;
	Cube(Stucco ? Stucco : White, CafeU, CafeV, Quay + 145.f, FVector(6.f, 3.6f, 2.9f));
	Cube(Petrol, CafeU, CafeV, Quay + 302.f, FVector(6.6f, 4.2f, 0.25f));
	Cube(Dark, CafeU, Front, Quay + 165.f, FVector(4.2f, 0.06f, 1.1f));
	Cube(White, CafeU, Front - 0.2f, Quay + 107.f, FVector(4.4f, 0.4f, 0.06f));
	Cube(Dark, CafeU - 3.f, CafeV + 0.4f, Quay + 105.f, FVector(0.06f, 0.9f, 2.1f));
	for (int32 i = 0; i < 10; ++i)
	{
		Cube(i % 2 ? White : Petrol, CafeU + (i - 4.5f) * 0.5f, Front - 0.7f, Quay + 250.f, FVector(0.5f, 1.5f, 0.05f), -20.f); // falls towards the road
	}
	for (int32 i = 0; i < 4; ++i)
	{
		const float U = CafeU + (i - 1.5f) * 3.2f, V = Front - 2.8f;
		Prop(TEXT("outdoor_table_chair_set_01"), Place(U, V, Quay));
		Prop(TEXT("planter_box_02"), Place(U, V - 1.8f, Quay));
		Cube(Iron, U, V, Quay + 120.f, FVector(0.05f, 0.05f, 2.4f));
		Cube(i % 2 ? White : Petrol, U, V, Quay + 240.f, FVector(2.4f, 2.4f, 0.06f));
		Cube(i % 2 ? White : Petrol, U, V, Quay + 247.f, FVector(1.3f, 1.3f, 0.08f));
	}

	// Containers on the far quay, 6.1 x 2.44 x 2.6 m, two rows. ponytail: own cubes with ribs on the side towards the road,
	// 50 m away; a model once the basin can be seen from behind. Knob: the two rows of heights
	UMaterialInterface* Paints[] = { Petrol, ColorMaterial(FLinearColor(0.2f, 0.04f, 0.025f), 0.7f), ColorMaterial(FLinearColor(0.35f, 0.36f, 0.37f), 0.7f),
		ColorMaterial(FLinearColor(0.02f, 0.045f, 0.12f), 0.7f), ColorMaterial(FLinearColor(0.035f, 0.1f, 0.06f), 0.7f) };
	constexpr int32 Stacks = 13;
	constexpr int32 Heights[2][Stacks] = { { 1, 2, 0, 1, 1, 2, 0, 0, 2, 1, 1, 0, 2 }, { 2, 3, 2, 1, 3, 2, 2, 0, 3, 2, 3, 1, 2 } };
	for (int32 Row = 0; Row < 2; ++Row)
	{
		for (int32 i = 0; i < Stacks; ++i)
		{
			for (int32 Level = 0; Level < Heights[Row][i]; ++Level)
			{
				UMaterialInterface* Paint = Paints[(i * 3 + Level * 2 + Row) % UE_ARRAY_COUNT(Paints)];
				const float U = (i - Stacks / 2) * 6.5f, V = FarEdgeM + 3.2f + Row * 2.7f, Z = Quay + 130.f + Level * 260.f;
				Cube(Paint, U, V, Z, FVector(6.06f, 2.44f, 2.58f));
				for (int32 Rib = -4; Rib <= 4 && (Row == 0 || Level >= Heights[0][i]); ++Rib) // none behind the front row
				{
					Cube(Paint, U + Rib * 0.66f, V - 1.25f, Z, FVector(0.3f, 0.06f, 2.3f));
				}
			}
		}
	}

	int32 Count = 0;
	for (const TPair<UMaterialInterface*, TArray<FTransform>>& Pair : Cubes)
	{
		if (UInstancedStaticMeshComponent* Layer = AddCubeLayer(Pair.Key, 600.f))
		{
			Layer->AddInstances(Pair.Value, false);
			Count += Pair.Value.Num();
		}
	}
	for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Props)
	{
		UInstancedStaticMeshComponent* Pieces = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Pieces->SetStaticMesh(Pair.Key);
		Pieces->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Pieces->SetCullDistances(0, 60000);
		Pieces->SetupAttachment(RootComponent);
		Pieces->RegisterComponent();
		Pieces->AddInstances(Pair.Value, false);
		LightLamps(Pieces, Pair.Value);
	}
	UE_LOG(LogTemp, Display, TEXT("WL harbor quay: %d cubes in %d components, %d prop meshes"), Count, Cubes.Num(), Props.Num());
}

// 104.12: one harbour per network place of kind town, harbour or village. The basin is dug to -6 m and a
// channel carries the water out to the sea (the roads run hundreds of metres inland), both at sea level.
// The quay wall holds the land back; a marina gets finger piers with masts, the others ships at the quay,
// a fishing village small boats.
void AWLRoad::AddNetworkHarbors()
{
	HarborSpots.Reset();
	if (!bNetworkMode || NetworkData.Places.IsEmpty())
	{
		return;
	}
	TArray<USplineComponent*> Splines;
	Splines.Add(Spline);
	for (const TObjectPtr<USplineComponent>& Branch : BranchSplines)
	{
		Splines.Add(Branch);
	}
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.4f, 0.39f, 0.36f), 0.9f);
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.9f, 0.9f, 0.88f), 0.5f);
	UMaterialInterface* Planks = ColorMaterial(FLinearColor(0.3f, 0.25f, 0.2f), 0.85f);
	const float Wall = LandscapeQuadM * 2.f;
	int32 Built = 0;
	for (const FWLNetworkPlaceDef& Place : NetworkData.Places)
	{
		if (Place.Kind != TEXT("town") && Place.Kind != TEXT("harbour") && Place.Kind != TEXT("village"))
		{
			continue;
		}
		// 106.17: at a junction several edges meet at the place's node; the nearest sample lies on one of them
		// and the basin can reach across the other road — at Marina Serena its quay wall cut through the
		// Lagunen-Lasso. Take the nearest sample whose basin footprint is clear of every road.
		struct FHarborCandidate { USplineComponent* Path; float D; float Dist2; };
		TArray<FHarborCandidate> Candidates;
		float Best = TNumericLimits<float>::Max();
		for (USplineComponent* S : Splines)
		{
			if (!S)
			{
				continue;
			}
			const float L = S->GetSplineLength();
			for (float D = 0.f; D <= L; D += 2000.f)
			{
				const float Dist = FVector2D::DistSquared(
					FVector2D(S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)), FVector2D(Place.Location));
				Best = FMath::Min(Best, Dist);
				Candidates.Add({ S, D, Dist });
			}
		}
		if (Candidates.IsEmpty())
		{
			continue;
		}
		const float Limit2 = FMath::Square(FMath::Sqrt(Best) + 20000.f); // near the place: within 200 m of the nearest sample
		Candidates.RemoveAllSwap([Limit2](const FHarborCandidate& C) { return C.Dist2 > Limit2; });
		Candidates.Sort([](const FHarborCandidate& A, const FHarborCandidate& B) { return A.Dist2 < B.Dist2; });
		// the whole basin footprint: 104 m along the road (±56 m with the 8 m end walls), from the front
		// face of the quay wall (half its thickness, one landscape quad, in front of the quay line, which
		// lies 10 m beside the road) out to the far end 60 m away
		auto Clear = [this](const FVector& At, const FVector& Along, const FVector& Out)
		{
			const float Near = (RoadWidthM * 0.5f + 10.f) * 100.f;
			const float QuayHalf = LandscapeQuadM * 100.f;
			const float RoadClear = RoadWidthM * 50.f + 250.f;
			// 106.17: 3 m steps out to the basin rim (3 m beyond the 60 m basin and the end walls at ±56 m); the
			// 2.5 m margin over the half road covers the half diagonal of a grid step, so no road can slip
			// between two samples and touch the basin
			for (float U = -5700.f; U <= 5700.f; U += 300.f)
			{
				for (float V = Near - QuayHalf; V <= Near + 6300.f; V += 300.f)
				{
					const FVector2D Point = FVector2D(At) + FVector2D(Along) * U + FVector2D(Out) * V;
					if (FindNearest(Point).Distance < RoadClear)
					{
						return false;
					}
				}
			}
			return true;
		};
		bool bFound = false;
		FVector P = FVector::ZeroVector;
		FVector R = FVector::ZeroVector;
		FVector T = FVector::ZeroVector;
		float ReachCm = 0.f;
		for (const FHarborCandidate& Candidate : Candidates)
		{
			const FVector CandidateP = Candidate.Path->GetLocationAtDistanceAlongSpline(Candidate.D, ESplineCoordinateSpace::Local);
			if (CandidateP.Z > 6000.f)
			{
				continue; // a village high in the hills (Borgo Serra at 260 m) has no harbour
			}
			const FVector Right = Candidate.Path->GetRightVectorAtDistanceAlongSpline(Candidate.D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			// The basin lies on the sea side: the side with the shorter way to the water
			const float Side = LandDistanceCm(FVector2D(CandidateP + Right * 2000.f)) <= LandDistanceCm(FVector2D(CandidateP - Right * 2000.f))
				? 1.f : -1.f;
			const FVector CandidateR = Right * Side;
			const FVector CandidateT = Candidate.Path->GetDirectionAtDistanceAlongSpline(Candidate.D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			if (!Clear(CandidateP, CandidateT, CandidateR))
			{
				continue;
			}
			// How far the sea lies along R; without water in reach the place gets no harbour
			float Reach = 0.f;
			for (float Step = 2000.f; Step < 300000.f; Step += 2000.f)
			{
				if (CoastDistance(FVector2D(CandidateP) + FVector2D(CandidateR) * Step) > 0.f)
				{
					Reach = Step;
					break;
				}
			}
			if (Reach <= 0.f)
			{
				continue;
			}
			bFound = true;
			P = CandidateP;
			R = CandidateR;
			T = CandidateT;
			ReachCm = Reach;
			break;
		}
		if (!bFound)
		{
			UE_LOG(LogTemp, Display, TEXT("WL network harbors: no clear basin for %s, skipped"), *Place.Name);
			continue;
		}
		const FRotator Rot(0.f, T.Rotation().Yaw, 0.f);
		const float Near = (RoadWidthM * 0.5f + 10.f) * 100.f;
		const float Far = Near + 6000.f;
		const float Width = (Far - Near) / 100.f; // 60 m from the quay out to the basin end
		const float Height = P.Z + 605.f;         // quay wall from the basin floor (-6 m) to the slabs of the quay (125.1: level with the road, was 1 m over it)
		const float WallZ = Height * 0.5f - 600.f;
		const FVector Centre = P + R * (Near + Far) * 0.5f;
		FWLHarborSpot& Spot = HarborSpots.AddDefaulted_GetRef();
		Spot.Centre = Centre;
		Spot.Rot = Rot;
		Spot.Half = FVector2D(5200.f, (Far - Near) * 0.5f);
		Spot.bMarina = Place.Kind == TEXT("harbour");
		const float ChannelLen = ReachCm + 2000.f - Far; // from the basin end past the shore
		Spot.ChannelCentre = FVector2D(Centre) + FVector2D(R) * ((Far - Near) * 0.5f + ChannelLen * 0.5f);
		Spot.ChannelHalf = FVector2D(2000.f, ChannelLen * 0.5f);
		// Quay wall along the road and at both ends of the basin; the far side opens into the channel. The
		// water is the sea plane below Z 0, so the basin needs no surface of its own
		const FVector Quay = P + R * Near;
		AddBox(FVector(Quay.X, Quay.Y, WallZ), Rot, FVector(104.f, Wall, Height / 100.f), Concrete);
		for (const float U : { -52.f, 52.f })
		{
			const FVector End = Centre + T * (U * 100.f);
			AddBox(FVector(End.X, End.Y, WallZ), Rot, FVector(Wall, Width, Height / 100.f), Concrete);
		}
		const float EdgeCm = Near + Wall * 50.f; // the water begins behind the wall
		AddNetworkQuay(P, T, R, EdgeCm, Far - EdgeCm); // 125.1
		if (Spot.bMarina)
		{
			// Finger piers from the quay, a gangway down to each; 125.1: real boats at their berths instead of boxes with masts
			TArray<FVector> Berths;
			for (const float U : { -30.f, 0.f, 30.f })
			{
				const FVector Pier = P + T * (U * 100.f) + R * (EdgeCm + 1200.f);
				AddBox(FVector(Pier.X, Pier.Y, 30.f), Rot, FVector(2.f, 24.f, 0.4f), Planks);
				const FVector High(P + T * (U * 100.f) + R * (EdgeCm - 20.f) + FVector(0.f, 0.f, 8.f)), Low2D(P + T * (U * 100.f) + R * (EdgeCm + 1000.f));
				const FVector Low(Low2D.X, Low2D.Y, 52.f);
				AddBox((High + Low) * 0.5f, (Low - High).Rotation(), FVector(FVector::Distance(High, Low) / 100.f, 1.2f, 0.08f), White);
				for (const float V : { 1150.f, 1750.f, 2350.f })
				{
					for (const float Side : { -1.f, 1.f })
					{
						const FVector Berth = P + T * (U * 100.f) + R * (EdgeCm + V);
						Berths.Add(FVector(Berth.X, Berth.Y, Side));
					}
				}
			}
			MoorBoats(Berths, Rot.Yaw);
		}
		else
		{
			// Ships at the quay: two for the harbour towns, three small boats for the fishing village
			const bool bFishing = Place.Kind == TEXT("village") && !HarborFishingBoats.IsEmpty();
			const TArray<TObjectPtr<UStaticMesh>>& Parts = bFishing ? HarborFishingBoats : HarborBoats;
			FBox Ship(ForceInit);
			for (const UStaticMesh* Part : Parts)
			{
				if (Part)
				{
					Ship += Part->GetBoundingBox();
				}
			}
			const int32 Count = bFishing ? 3 : 2;
			for (int32 k = 0; k < Count && Ship.IsValid; ++k)
			{
				const float Lateral = bFishing ? 9.f + 11.f * k : 12.f + 18.f * k;
				const float AlongK = Count == 2 ? (k ? 2200.f : -2200.f) : (k - 1) * 2400.f;
				const FVector Berth = P + T * AlongK + R * (Near + Lateral * 100.f);
				const FRotator ShipRot(0.f, (R * -1.f).Rotation().Yaw, 0.f); // bow towards the road
				// 105.8: every ship model carries its waterline at z 0 (AddSeaBoats)
				FVector Location(Berth.X, Berth.Y, 0.f);
				Location -= ShipRot.RotateVector(Ship.GetCenter() * FVector(1.f, 1.f, 0.f));
				for (UStaticMesh* Part : Parts)
				{
					if (Part)
					{
						Structures.FindOrAdd(Part).Add(FTransform(ShipRot, Location));
					}
				}
			}
		}
		++Built;
	}
	UE_LOG(LogTemp, Display, TEXT("WL network harbors: %d"), Built);
}

// 104.13: two lighthouses (Faro and Capo Sud), from cubes; the salt pans are AddNetworkSaltPans (125.4).
// The tower stands on the shore: from the place seawards until 15 m of land remain.
void AWLRoad::AddNetworkLandmarks()
{
	if (!bNetworkMode)
	{
		return;
	}
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.93f, 0.93f, 0.9f), 0.7f);
	UMaterialInterface* Red = ColorMaterial(FLinearColor(0.66f, 0.12f, 0.08f), 0.65f);
	UMaterialInterface* Stone = ColorMaterial(FLinearColor(0.5f, 0.48f, 0.44f), 0.9f);
	UMaterialInterface* Glass = ColorMaterial(FLinearColor(0.8f, 0.9f, 0.95f), 0.2f); // 105.6: pale, not yellow
	UMaterialInterface* Dark = ColorMaterial(FLinearColor(0.08f, 0.08f, 0.1f), 0.5f);
	// 3 km cull: the lantern and the roof tip are under 3 m and would otherwise be cut at 250 m while the
	// tower itself stays (the lighthouses stand 400-800 m from the road)
	UInstancedStaticMeshComponent* CubeLayers[] = { AddCubeLayer(Stone, 3000.f), AddCubeLayer(White, 3000.f),
		AddCubeLayer(Red, 3000.f), AddCubeLayer(Glass, 3000.f), AddCubeLayer(Dark, 3000.f) };
	auto Cube = [](UInstancedStaticMeshComponent* Layer, const FVector& Where, const FRotator& Rot, const FVector& Size)
	{
		Layer->AddInstance(FTransform(Rot, Where, Size));
	};
	auto At2 = [](const FVector2D& P2, float Z) { return FVector(P2.X, P2.Y, Z); };
	int32 Lighthouses = 0;
	for (const FWLNetworkPlaceDef& Place : NetworkData.Places)
	{
		if (Place.Kind != TEXT("lighthouse") && Place.Name != TEXT("Capo Sud"))
		{
			continue;
		}
		FVector2D Dir(1.f, 0.f);
		float Best = TNumericLimits<float>::Max();
		for (const FVector2D Candidate : { FVector2D(1.f, 0.f), FVector2D(-1.f, 0.f), FVector2D(0.f, 1.f), FVector2D(0.f, -1.f) })
		{
			float Step = 0.f;
			for (; Step < 250000.f; Step += 1000.f)
			{
				if (LandDistanceCm(FVector2D(Place.Location) + Candidate * Step) < 1500.f)
				{
					break;
				}
			}
			if (Step < Best)
			{
				Best = Step;
				Dir = Candidate;
			}
		}
		if (Best > 250000.f)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL lighthouse %s: no shore within 2.5 km"), *Place.Name);
			continue;
		}
		const FVector2D Spot = FVector2D(Place.Location) + Dir * FMath::Min(Best, 200000.f);
		const float Ground = TerrainHeight(Spot);
		const FRotator Rot(0.f, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)), 0.f);
		// 105.6: the Fab lighthouse at both capes (20 m, red and white, its own gallery and door) when build_maps hands it in, on
		// a wider plinth; the keeper's house stays. The scatter keeps 15 m clear round the tower
		if (LighthouseMesh)
		{
			Cube(CubeLayers[0], At2(Spot, Ground + 50.f), Rot, FVector(8.f, 8.f, 1.f));
			// The model's doors face its ±Y: turned a quarter, one faces the keeper's house and the road
			Structures.FindOrAdd(LighthouseMesh).Add(FTransform(FRotator(0.f, Rot.Yaw + 90.f, 0.f), At2(Spot, Ground + 100.f)));
			KeepOut.Add(FVector(Spot.X, Spot.Y, 1500.f));
		}
		else
		{
			// Plinth, three tapering stages, gallery, lantern and a red roof; a keeper's house behind
			Cube(CubeLayers[0], At2(Spot, Ground + 50.f), Rot, FVector(6.f, 6.f, 1.f));
			float Z = Ground + 100.f;
			for (const float Width : { 4.8f, 3.9f, 3.1f })
			{
				Cube(CubeLayers[1], At2(Spot, Z + 250.f), Rot, FVector(Width, Width, 5.f));
				Z += 500.f;
			}
			Cube(CubeLayers[4], At2(Spot, Z + 15.f), Rot, FVector(4.4f, 4.4f, 0.3f)); // gallery
			Z += 30.f;
			Cube(CubeLayers[3], At2(Spot, Z + 120.f), Rot, FVector(2.4f, 2.4f, 2.4f)); // lantern
			Z += 240.f;
			Cube(CubeLayers[2], At2(Spot, Z + 40.f), Rot, FVector(3.f, 3.f, 0.8f));
			Z += 80.f;
			Cube(CubeLayers[2], At2(Spot, Z + 30.f), Rot, FVector(2.f, 2.f, 0.6f));
			Z += 60.f;
			Cube(CubeLayers[2], At2(Spot, Z + 25.f), Rot, FVector(1.f, 1.f, 0.5f));
			// Door towards the road
			Cube(CubeLayers[4], At2(Spot, Ground + 210.f) - FVector(Dir.X, Dir.Y, 0.f) * 250.f, Rot, FVector(0.3f, 1.4f, 2.2f));
		}
		// The keeper's house 12 m behind the tower, on the ground under it
		const FVector2D HouseSpot = Spot - Dir * 1200.f;
		const FVector House = At2(HouseSpot, TerrainHeight(HouseSpot));
		if (LighthouseHouseMesh)
		{
			// 106.18: a real coast house; its front faces the model's -Y, so this turn points the door at the road
			Structures.FindOrAdd(LighthouseHouseMesh).Add(FTransform(FRotator(0.f, Rot.Yaw - 90.f, 0.f), House));
		}
		else
		{
			Cube(CubeLayers[1], House + FVector(0.f, 0.f, 175.f), Rot, FVector(8.f, 6.f, 3.5f));
			Cube(CubeLayers[2], House + FVector(0.f, 0.f, 380.f), Rot, FVector(8.6f, 6.6f, 0.6f));
		}
		++Lighthouses;
	}
	UE_LOG(LogTemp, Display, TEXT("WL network landmarks: %d lighthouses"), Lighthouses);
}

// 105.7: the beach life of the holiday coast — a lido every 300 m of sand (WLBeachProps): rows of parasols in one
// colour per lido like the Italian stabilimenti, loungers, a lifeguard tower, a volleyball net and a beach hut,
// all built from cubes on the dry sand between the wash and the dune. The sand island keeps its wild beach
// ponytail: cubes in nine instanced layers, parasols and loungers culled at 500 m, towers and huts at 1.5 km; real
// meshes if the parasols have to read round from close up.
void AWLRoad::AddNetworkBeachLife()
{
	if (!bNetworkMode || LandField.IsEmpty())
	{
		return;
	}
	TArray<FWLBeachProp> Props;
	int32 Clusters = 0;
	CollectBeachProps(Props, Clusters);
	TMap<UStaticMesh*, TArray<FTransform>> Models; // 125.1: rack and driftwood
	TArray<FTransform> Surfboards[4];              // per canopy colour
	// White, teal, coral and navy canopies; no yellow (user)
	const FLinearColor Canopies[] = { FLinearColor(0.93f, 0.93f, 0.9f), FLinearColor(0.05f, 0.5f, 0.55f),
		FLinearColor(0.85f, 0.32f, 0.26f), FLinearColor(0.07f, 0.14f, 0.38f) };
	UInstancedStaticMeshComponent* Canopy[4];
	for (int32 k = 0; k < 4; ++k)
	{
		Canopy[k] = AddCubeLayer(ColorMaterial(Canopies[k], 0.8f), 500.f);
	}
	UInstancedStaticMeshComponent* White = AddCubeLayer(ColorMaterial(FLinearColor(0.93f, 0.93f, 0.9f), 0.7f), 500.f);
	UInstancedStaticMeshComponent* Wood = AddCubeLayer(ColorMaterial(FLinearColor(0.42f, 0.28f, 0.17f), 0.85f), 1500.f);
	UInstancedStaticMeshComponent* Red = AddCubeLayer(ColorMaterial(FLinearColor(0.66f, 0.12f, 0.08f), 0.65f), 1500.f);
	UInstancedStaticMeshComponent* Hut = AddCubeLayer(ColorMaterial(FLinearColor(0.9f, 0.92f, 0.94f), 0.8f), 1500.f);
	UInstancedStaticMeshComponent* Dark = AddCubeLayer(ColorMaterial(FLinearColor(0.08f, 0.08f, 0.1f), 0.5f), 1500.f);
	if (!White || !Wood || !Red || !Hut || !Dark || !Canopy[0] || !Canopy[1] || !Canopy[2] || !Canopy[3])
	{
		return;
	}
	// Clear of the road, its shoulder and the lido promenade railing (6.9 m), and of the few KeepOut spots;
	// the harbour basins and channels keep themselves clear, their dug floor lies below the 5 cm of the dry test
	const float Verge = RoadWidthM * 50.f + 800.f;
	auto Clear = [&](const FVector2D& P, float R)
	{
		return FindNearest(P).Distance > Verge + R && !KeepOut.ContainsByPredicate(
			[&](const FVector& K) { return FVector2D::Distance(P, FVector2D(K.X, K.Y)) < K.Z + R; });
	};
	auto Cube = [](UInstancedStaticMeshComponent* Layer, const FVector2D& P, float Yaw, float Z, const FVector& Size,
		float Pitch = 0.f)
	{
		Layer->AddInstance(FTransform(FRotator(Pitch, Yaw, 0.f), FVector(P.X, P.Y, Z), Size));
	};
	int32 Count[static_cast<int32>(EWLBeachProp::Num)] = {};
	TSet<int32> Built;
	for (const FWLBeachProp& Prop : Props)
	{
		const FVector2D& P = Prop.LocationCm;
		const FVector2D S = Prop.SeaDir;
		const FVector2D Side(-S.Y, S.X);
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(S.Y, S.X)); // local X towards the sea
		const float G = TerrainHeight(P);
		// On the dry sand: above the wash, below the top of MI_Ground_Coast's sand (2.1 m)
		if (G < 5.f || G > 210.f)
		{
			continue;
		}
		UInstancedStaticMeshComponent* Colour = Canopy[Prop.Cluster % 4];
		switch (Prop.Kind)
		{
		case EWLBeachProp::Parasol: // pole sunk 20 cm, an octagonal canopy at 2.25 m (two squares turned by 45 degrees)
			if (!Clear(P, 150.f))
			{
				continue;
			}
			Cube(White, P, Yaw, G + 102.5f, FVector(0.05f, 0.05f, 2.45f));
			Cube(Colour, P, Yaw, G + 225.f, FVector(2.f, 2.f, 0.08f));
			Cube(Colour, P, Yaw + 45.f, G + 225.f, FVector(2.f, 2.f, 0.08f));
			Cube(Colour, P, Yaw + 22.5f, G + 236.f, FVector(1.1f, 1.1f, 0.14f));
			break;
		case EWLBeachProp::Lounger: // the foot towards the sea, the back raised 35 degrees on the land end
			if (!Clear(P, 120.f))
			{
				continue;
			}
			Cube(White, P, Yaw, G + 10.f, FVector(1.9f, 0.65f, 0.12f));
			Cube(White, P - S * 85.f, Yaw, G + 45.f, FVector(0.6f, 0.65f, 0.06f), -35.f);
			break;
		case EWLBeachProp::Tower: // four legs, a platform, a white cabin with a red band and roof, a ladder inland
			if (!Clear(P, 200.f))
			{
				continue;
			}
			for (const FVector2D Leg : { FVector2D(70.f, 70.f), FVector2D(70.f, -70.f), FVector2D(-70.f, 70.f), FVector2D(-70.f, -70.f) })
			{
				Cube(Wood, P + S * Leg.X + Side * Leg.Y, Yaw, G + 90.f, FVector(0.15f, 0.15f, 2.2f));
			}
			Cube(Hut, P, Yaw, G + 200.f, FVector(1.9f, 1.9f, 0.12f));
			Cube(Hut, P, Yaw, G + 272.f, FVector(1.4f, 1.4f, 1.3f));
			Cube(Red, P, Yaw, G + 300.f, FVector(1.44f, 1.44f, 0.25f));
			Cube(Red, P, Yaw, G + 345.f, FVector(1.9f, 1.9f, 0.12f));
			Cube(Wood, P - S * 150.f, Yaw, G + 100.f, FVector(2.3f, 0.6f, 0.08f), 60.f);
			break;
		case EWLBeachProp::Volley: // two poles 9 m apart along the shore, the net at 1.7-2.5 m
			if (!Clear(P, 900.f))
			{
				continue;
			}
			for (const float Sgn : { -1.f, 1.f })
			{
				Cube(Dark, P + Side * 450.f * Sgn, Yaw, G + 115.f, FVector(0.1f, 0.1f, 2.7f));
			}
			Cube(White, P, Yaw + 90.f, G + 210.f, FVector(9.f, 0.03f, 0.8f));
			break;
		case EWLBeachProp::Hut: // a white kiosk with a wooden roof and counter and a dark hatch to the sea
			if (!Clear(P, 400.f))
			{
				continue;
			}
			Cube(Hut, P, Yaw, G + 120.f, FVector(3.f, 4.f, 2.8f));
			Cube(Wood, P, Yaw, G + 272.f, FVector(3.8f, 4.8f, 0.25f));
			Cube(Dark, P + S * 151.f, Yaw, G + 170.f, FVector(0.05f, 3.f, 0.9f));
			Cube(Wood, P + S * 175.f, Yaw, G + 50.f, FVector(0.5f, 3.6f, 1.1f));
			break;
		case EWLBeachProp::Rack: // 125.1
		case EWLBeachProp::Driftwood:
			if (!Clear(P, 250.f))
			{
				continue;
			}
			AddPropParts(Models, Prop.Kind == EWLBeachProp::Rack ? TEXT("surf_rack") : TEXT("dead_tree_trunk"),
				FTransform(FRotator(0.f, Yaw + Prop.Turn, 0.f), FVector(P.X, P.Y, G - (Prop.Kind == EWLBeachProp::Rack ? 3.f : 12.f)),
				FVector(Prop.Kind == EWLBeachProp::Rack ? 1.f : 0.6f + 0.05f * (Prop.Cluster % 9))));
			break;
		case EWLBeachProp::Board: // standing in the rack, or flat on the sand with a turn
			if (!Clear(P, 150.f))
			{
				continue;
			}
			Surfboards[Prop.Colour % 4].Add(Prop.Turn == 0.f
				? FTransform(FRotator(-76.f, Yaw + 180.f, 0.f), FVector(P.X, P.Y, G + 106.f))
				: FTransform(FRotator(0.f, Yaw + Prop.Turn, 0.f), FVector(P.X, P.Y, G + 2.f)));
			break;
		default:
			break;
		}
		++Count[static_cast<int32>(Prop.Kind)];
		Built.Add(Prop.Cluster);
	}
	AddPropLayers(Models, 800.f);
	for (int32 k = 0; k < 4; ++k)
	{
		UStaticMesh* Board = Surfboards[k].IsEmpty() ? nullptr : WildProp(TEXT("surfboard"));
		UInstancedStaticMeshComponent* Boards = Board ? AddCubeLayer(ColorMaterial(Canopies[k], 0.35f), 500.f) : nullptr;
		if (Boards)
		{
			Boards->SetStaticMesh(Board);
			for (int32 Slot = 0; Slot < Board->GetStaticMaterials().Num(); ++Slot)
			{
				Boards->SetMaterial(Slot, ColorMaterial(Canopies[k], 0.35f));
			}
			Boards->AddInstances(Surfboards[k], false);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL beach life: %d of %d lidos, %d parasols, %d loungers, %d towers, %d nets, %d huts, %d surf racks, %d boards"),
		Built.Num(), Clusters, Count[0], Count[1], Count[3], Count[4], Count[2], Count[5], Count[6]);
}

// 104.14: a promenade along the lido edge (the beach and marina stretch): a paved walk on the sea side of
// the road with a railing, lamps and benches come from a scatter zone on the same edge
float AWLRoad::SeaSideOf(const USplineComponent* S) const
{
	const float L = S->GetSplineLength();
	const FVector Mid = S->GetLocationAtDistanceAlongSpline(0.5f * L, ESplineCoordinateSpace::Local);
	const FVector R = S->GetRightVectorAtDistanceAlongSpline(0.5f * L, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	const float LandPlus = LandDistanceCm(FVector2D(Mid + R * 2000.f));
	const float LandMinus = LandDistanceCm(FVector2D(Mid - R * 2000.f));
	if (LandPlus < -1e5f && LandMinus < -1e5f)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL promenade: no land field, the sea side stays the right one"));
	}
	return LandPlus <= LandMinus ? 1.f : -1.f;
}

void AWLRoad::AddNetworkPromenades()
{
	if (!bNetworkMode)
	{
		return;
	}
	const int32 Index = NetworkEdgeIds.IndexOfByKey(TEXT("lido"));
	if (Index < 0 || Index > BranchSplines.Num())
	{
		return;
	}
	USplineComponent* S = Index == 0 ? Spline.Get() : BranchSplines[Index - 1].Get();
	if (!S)
	{
		return;
	}
	const float L = S->GetSplineLength();
	const float Side = SeaSideOf(S);
	// The walk stops short of both junctions: at the lido's ends the ponte and laguna carriageways pass
	const float Margin = 3500.f;
	const float F0 = Margin / L, F1 = 1.f - Margin / L;
	const float Inner = RoadWidthM * 0.5f + 1.7f;
	const float Outer = RoadWidthM * 0.5f + 3.4f;
	// 105.11: stone slabs instead of a flat light strip. 105.13: pale seaworn tiles; the Dolomite cobbles read dark
	UMaterialInterface* Paving = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Slabs_Coast"));
	if (!Paving)
	{
		Paving = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Slabs"));
	}
	if (!Paving)
	{
		Paving = ColorMaterial(FLinearColor(0.72f, 0.68f, 0.6f), 0.85f);
	}
	// 105.13: white-painted railing, as on Mediterranean promenades, instead of mid-grey steel
	UMaterialInterface* Rail = ColorMaterial(FLinearColor(0.82f, 0.83f, 0.84f), 0.5f);
	// 25 cm thick, its bottom 17 cm down: the shoulder ribbon (8 cm down) hides the seam under the inner edge
	AddRibbon(3.f, 0.25f, 0.08f, Paving, 20.f, false, Side * Inner, F0, F1, S);
	for (float D = Margin; D < L - Margin; D += 150.f)
	{
		const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Side * Inner * 100.f;
		MeadowKeepOut.Add(FVector(P.X, P.Y, 190.f)); // 107.3: no grass through the slabs
	}
	// Railing at the outer edge: two rails and posts every 3 m
	for (const float RailZ : { 1.f, 0.55f })
	{
		AddRibbon(0.06f, 0.08f, RailZ, Rail, 20.f, false, Side * Outer, F0, F1, S);
	}
	UInstancedStaticMeshComponent* Posts = AddCubeLayer(Rail, 500.f);
	if (!Posts)
	{
		return;
	}
	for (float D = Margin; D < L - Margin; D += 300.f)
	{
		const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * Side * Outer * 100.f;
		Posts->AddInstance(FTransform(S->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local),
			P + FVector(0.f, 0.f, 55.f), FVector(0.07f, 0.07f, 1.1f)));
	}
	UE_LOG(LogTemp, Display, TEXT("WL promenade: %.1f km along the lido edge"), L / 100000.f);
}

// 104.26: the stone parapet the reference coastal roads carry between the lane and the drop. Every network edge
// is walked on its sea side, probing 20 m out: within 60 m of the sea a cliff section walls it (105.1/105.11; a
// probe already at sea also by the drop), further inland a drop of more than 3 m. Pale since 105.11,
// whitewashed since 105.13 (M_Stone_Wall_Coast on white_stucco, falling back to M_Stone_Wall_Dry). The walls of
// BuildRoadFurniture only exist on edge 0, and its steel guard rail loses against this: a stone parapet is what
// a coastal road has
void AWLRoad::AddNetworkParapets()
{
	if (!bNetworkMode || !bRoadsideWalls || NetworkEdgeIds.IsEmpty() || LandField.IsEmpty())
	{
		return;
	}
	// 105.11: pale wall on the holiday coast; the mossy dry wall read as a dark band beside the sea.
	// 105.13: whitewashed stucco, as the sandstone texture stayed brown under any tint
	UMaterialInterface* Dry = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Wall_Coast"));
	if (!Dry)
	{
		Dry = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Wall_Dry"));
	}
	if (!Dry)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL road: stone wall material missing, no coastal parapet"));
		return;
	}
	const float Offset = RoadWidthM * 0.5f + 1.6f; // outer verge, clear of the shoulder
	const float TopM = 0.7f;                       // 105.11: knee-to-waist high, the sea shows over it
	int32 Runs = 0;
	float WallCm = 0.f;
	for (int32 Index = 0; Index < NetworkEdgeIds.Num(); ++Index)
	{
		if (Index > BranchSplines.Num())
		{
			continue;
		}
		USplineComponent* S = Index == 0 ? Spline.Get() : BranchSplines[Index - 1].Get();
		const bool bBridge = NetworkEdgeBridge.IsValidIndex(Index) && !NetworkEdgeBridge[Index].IsEmpty();
		// The lido carries the paved promenade with its own railing; a stone wall would stand on the paving
		// 105.10: nor along the sand tracks of the dunes
		if (!S || bBridge || NetworkEdgeIds[Index] == TEXT("lido") || IsSandEdge(Index))
		{
			continue;
		}
		const float L = S->GetSplineLength();
		if (L < 2000.f)
		{
			continue;
		}
		// The sea side once per edge: a side that flipped with every bay would cut the wall into stubs
		const FVector R0 = S->GetRightVectorAtDistanceAlongSpline(0.5f * L, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector Mid = S->GetLocationAtDistanceAlongSpline(0.5f * L, ESplineCoordinateSpace::Local);
		const float Side = LandDistanceCm(FVector2D(Mid - R0 * 1500.f)) <= LandDistanceCm(FVector2D(Mid + R0 * 1500.f))
			? -1.f : 1.f;
		bool bOpen = false;
		float FromCm = 0.f;
		auto Close = [&](float ToCm)
		{
			if (bOpen && ToCm - FromCm >= 6000.f)
			{
				AddRibbon(0.45f, TopM + 1.5f, TopM, Dry, 20.f, false, Side * Offset, FromCm / L, ToCm / L, S);
				++Runs;
				WallCm += ToCm - FromCm;
			}
			bOpen = false;
		};
		for (float D = 0.f;; D += 500.f)
		{
			const float At = FMath::Min(D, L);
			bool bKeep = false;
			if (At < L)
			{
				const FVector P = S->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
				const FVector R = S->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D();
				const FVector2D Beside(P + R * Side * 2000.f);
				// the drop of a shelf, or the sea within 60 m — a cliff-top road runs that close behind its edge;
				// 20 m out, because the corridor blend still holds the ground near the road at road height.
				// 105.1: only on a cliff coast; since every coastal road runs 60 m from its beach the rule walled
				// 72 km of beach road instead of the 17 km of cliff road
				// (the drop of a shelf still walls an inland road). 105.11: near the sea only the cliff decides — the
				// drop rule also fired where a beach road's ground falls to the sand and walled the lido roads
				const float Land = LandDistanceCm(Beside);
				// 125.1: none before a harbour, it hid the boats
				const bool bHarbour = HarborSpots.ContainsByPredicate([&P](const FWLHarborSpot& Spot)
				{
					const FVector Rel = Spot.Rot.UnrotateVector(P - Spot.Centre);
					return FMath::Abs(Rel.X) < Spot.Half.X + 1500.f && FMath::Abs(Rel.Y) < Spot.Half.Y + 3000.f;
				});
				// A probe already at sea keeps the drop rule (a quay or a causeway above deep water)
				bKeep = !bHarbour && (Land < 6000.f
					? WLCliffSectionWeight(NetworkData.Beaches, Beside, FMath::Max(Land, 0.f)) > 0.5f
						|| (Land <= 0.f && TerrainHeight(Beside) < P.Z - 300.f)
					: TerrainHeight(Beside) < P.Z - 300.f);
			}
			if (bKeep && !bOpen)
			{
				bOpen = true;
				FromCm = At;
			}
			else if (!bKeep)
			{
				Close(At);
			}
			if (At >= L)
			{
				break;
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL coast parapets: %d runs over %.1f km"), Runs, WallCm / 100000.f);
}

// 113.4: from the end of the track to the middle of the standing train (buffer stop, 40 cm of air, half the train), and the top
// of the rails above the road (RAIL_TOP in make_transit_models.py)
static constexpr float RailEndGapCm = 250.f + WLTransit::HalfTrainCm;
static constexpr float RailTopCm = 834.f;

void AWLRoad::AddElevatedRail()
{
	// 113.4: elevated railway over the left half of the carriageway, built from the models of make_transit_models.py: steel
	// supports on the left sidewalk where the concrete ones stood, open girders with one track (from the road below, sky and
	// train show between the sleepers and over the near rail; the concrete bed hid both), a station and a train of three cars
	// that shuttles between the two buffer stops.
	// ponytail: one straight model per span, so the track has a kink of a degree or so at a support in a bend; spline meshes if it shows
	static const TCHAR* const Names[] = { TEXT("rail_support"), TEXT("rail_span"), TEXT("rail_buffer"), TEXT("rail_station"), TEXT("rail_car_end"), TEXT("rail_car_mid") };
	TArray<UStaticMesh*> Model;
	for (const TCHAR* Name : Names)
	{
		const TObjectPtr<UStaticMesh>* Found = RailMeshes.FindByPredicate([Name](const UStaticMesh* Mesh) { return Mesh && Mesh->GetName().StartsWith(Name); });
		if (!Found)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL elevated rail: %s missing, no railway (run Scripts/make_transit_models.py, import_assets.py, setup_materials.py and rebuild the map)"), Name);
			return;
		}
		Model.Add(*Found);
	}
	const float Length = Spline->GetSplineLength();
	const float PostLateral = -(RoadWidthM * 0.5f + 1.2f) * 100.f;
	const float TrackLateral = -(RoadWidthM * 0.5f - 2.5f) * 100.f;
	// Supports at most 25 m apart, the outer ones just inside the ends: the first one stands at the gate of the sprint, whose
	// post is 80 cm deep
	const float RailStart = RailStartFraction * Length, Span = (RailEndFraction - RailStartFraction) * Length;
	const int32 Posts = FMath::Max(2, FMath::CeilToInt(Span / 2500.f));
	TArray<FTransform> Supports;
	RailTrack.Reset();
	RailTrackCm.Reset();
	for (int32 k = 0; k <= Posts; ++k)
	{
		const float D = RailStart + FMath::Clamp(Span * k / Posts, 120.f, Span - 120.f);
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		RailTrack.Add(P + Right * TrackLateral);
		RailTrackCm.Add(k ? RailTrackCm.Last() + FVector::Dist(RailTrack[k - 1], RailTrack[k]) : 0.f);
		// None in the mouth of a side road or a cross street (117.3), the girders carry on over it
		if (!OnBranchRoad(P + Right * PostLateral, RoadWidthM * 50.f + 100.f) && !IsAtCrossStreet(D, 150.f))
		{
			Supports.Add(FTransform(FRotator(0.f, Right.Rotation().Yaw - 90.f, 0.f), P + Right * PostLateral));
		}
	}
	// Trees and street lamps on the left sidewalk not through the track bed
	for (float D = RailStartFraction * Length; D < RailEndFraction * Length; D += 1000.f)
	{
		const FVector K = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * PostLateral;
		KeepOut.Add(FVector(K.X, K.Y, 500.f));
	}

	// The spans reach from support to support, a little stretched; the train runs along the same chords (PoseTrain)
	TArray<FTransform> Spans;
	for (int32 k = 0; k < Posts; ++k)
	{
		const FVector Way = RailTrack[k + 1] - RailTrack[k];
		Spans.Add(FTransform(Way.Rotation(), RailTrack[k], FVector(Way.Size() / 2500.f, 1.f, 1.f)));
	}
	const FRotator Ends[] = { Spans[0].Rotator(), (RailTrack[Posts - 1] - RailTrack[Posts]).Rotation() };
	const TArray<FTransform> Buffers { FTransform(Ends[0], RailTrack[0]), FTransform(Ends[1], RailTrack[Posts]) };

	// Station where the track is straightest in the middle third, away from the side roads: the platform is one straight piece
	int32 At = Posts / 2;
	float Bend = TNumericLimits<float>::Max();
	for (int32 k = FMath::Max(1, Posts / 3); k <= FMath::Min(Posts - 1, Posts * 2 / 3); ++k)
	{
		const float Here = FVector::Dist(RailTrack[k], (RailTrack[k - 1] + RailTrack[k + 1]) * 0.5f);
		if (Here < Bend && !NearBranch(RailTrack[k], RoadWidthM * 50.f + 4500.f) && !NearGate(RailStart + Span * k / Posts, 3000.f)
			&& !IsAtCrossStreet(RailStart + Span * k / Posts, 4500.f)) // 117.3
		{
			Bend = Here;
			At = k;
		}
	}
	const FRotator Along = (RailTrack[At + 1] - RailTrack[At - 1]).Rotation();
	const FVector Left = FRotationMatrix(FRotator(0.f, Along.Yaw, 0.f)).GetUnitAxis(EAxis::Y) * -1.f;
	const float Aside = FMath::Min(Bend, 50.f); // the platform stays clear of the train on the outside of a bend as well
	const TArray<FTransform> Station { FTransform(Along, RailTrack[At] + Left * Aside) };
	RailStationCm = RailTrackCm[At];
	for (float U = -2400.f; U <= 2400.f; U += 400.f)
	{
		const FVector Spot = RailTrack[At] + Along.Vector() * U + Left * 600.f;
		KeepOut.Add(FVector(Spot.X, Spot.Y, 350.f));
		TransitSpots.Add(FVector(Spot.X, Spot.Y, 350.f));
	}

	// Plain instances: check_placement.py would look for the ground under a span
	auto Lay = [this](UStaticMesh* Mesh, const TArray<FTransform>& Places)
	{
		UInstancedStaticMeshComponent* Pieces = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Pieces->SetStaticMesh(Mesh);
		Pieces->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Pieces->SetupAttachment(RootComponent);
		Pieces->RegisterComponent();
		Pieces->AddInstances(Places, false);
	};
	Lay(Model[0], Supports);
	Lay(Model[1], Spans);
	Lay(Model[2], Buffers);
	Lay(Model[3], Station);
	for (int32 i = 0; i < 3; ++i)
	{
		UStaticMeshComponent* Car = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Car->SetStaticMesh(Model[i == 1 ? 5 : 4]);
		Car->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Car->SetupAttachment(RootComponent);
		Car->RegisterComponent();
		RailCars.Add(Car);
	}
	UE_LOG(LogTemp, Display, TEXT("WL elevated rail: %.2f to %.2f km, %d supports (%d left out on side roads), station at %.2f km (track %.0f cm off straight), train every %.0f s"),
		RailStart / 100000.f, (RailStart + Span) / 100000.f, Supports.Num(), Posts + 1 - Supports.Num(), (RailStart + Span * At / Posts) / 100000.f, Bend,
		2.f * (2.f * WLTransit::DwellS + WLTransit::RunS(RailStationCm - RailEndGapCm) + WLTransit::RunS(RailTrackCm.Last() - RailEndGapCm - RailStationCm)));
}

void AWLRoad::PoseTrain(const FVector* Player)
{
	if (RailCars.IsEmpty())
	{
		return;
	}
	const float Middle = WLTransit::TrainAt(LifeTime, RailEndGapCm, RailStationCm, RailTrackCm.Last() - RailEndGapCm);
	bTrainMoves = FMath::Abs(WLTransit::TrainAt(LifeTime + 0.1f, RailEndGapCm, RailStationCm, RailTrackCm.Last() - RailEndGapCm) - Middle) > 5.f; // 117.4
	auto TrackAt = [this](float Cm)
	{
		const int32 k = FMath::Clamp(Algo::UpperBound(RailTrackCm, Cm) - 1, 0, RailTrackCm.Num() - 2);
		return FMath::Lerp(RailTrack[k], RailTrack[k + 1], (Cm - RailTrackCm[k]) / (RailTrackCm[k + 1] - RailTrackCm[k]));
	};
	const bool bNear = !Player || FVector::DistSquared(TrackAt(Middle), *Player) < FMath::Square(100000.f);
	for (int32 i = 0; i < RailCars.Num(); ++i)
	{
		RailCars[i]->SetVisibility(bNear); // hidden instead of left standing where it was last seen
		if (bNear)
		{
			// On its two bogies, so a car cuts the bends as a real one does; the last car looks back
			const float Cm = Middle + (i - 1) * WLTransit::CarPitchCm;
			const FVector Back = TrackAt(Cm - WLTransit::BogieCm), Front = TrackAt(Cm + WLTransit::BogieCm);
			RailCars[i]->SetRelativeLocationAndRotation((Back + Front) * 0.5f + FVector(0.f, 0.f, RailTopCm),
				(i == 0 ? Back - Front : Front - Back).Rotation());
		}
	}
}

// 113.3: before the crowd, the boards and the cars, which keep clear of the stops (NearTransit)
void AWLRoad::AddBusStops()
{
	if (!BusStopMesh || !bSidewalks)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const float LateralCm = (RoadWidthM * 0.5f + 3.2f) * 100.f; // the 1.6 m slab begins 10 cm behind the sidewalk
	auto SpotAt = [&](float D)
	{
		return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * LateralCm + FVector(0.f, 0.f, 11.f);
	};
	BusStopCm = WLTransit::BusStops(Length, BusStopEveryM * 100.f, [&](float D)
	{
		const FVector Spot = SpotAt(D);
		return IsInBridge(D, 500.f) || IsInTunnel(D) || IsAtCrossStreet(D, 1200.f) || NearGate(D, 1500.f) || NeedsGuardRail(D, 1.f)
			|| (bRaceCourse && WLCrowd::InFinish(D, Length)) || IsInCrossing(Spot, 500.f) || NearBranch(Spot, RoadWidthM * 50.f + 1000.f)
			|| (HarborFraction >= 0.f && FMath::Abs(D - HarborFraction * Length) < HarborHalfCm + 2500.f)
			|| TerrainHeight(FVector2D(Spot)) < Spot.Z - 60.f
			// The roadworks: a closed row of barriers a metre behind the kerb over a part of the lap
			|| ScatterLayers.ContainsByPredicate([&](const FWLScatterLayer& Layer) { return Layer.bRun && Layer.MinOffsetM < 2.f
				&& D > Layer.StartFraction * Length - 500.f && D < Layer.EndFraction * Length + 500.f; });
	});
	TArray<FTransform> Places;
	TArray<FString> Km;
	for (const float D : BusStopCm)
	{
		const FVector Spot = SpotAt(D);
		Places.Add(FTransform(FRotator(0.f, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw, 0.f), Spot));
		KeepOut.Add(FVector(Spot.X, Spot.Y, 300.f));
		TransitSpots.Add(FVector(Spot.X, Spot.Y, 300.f));
		Km.Add(FString::Printf(TEXT("%.2f"), D / 100000.f));
	}
	UInstancedStaticMeshComponent* Stops = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	Stops->SetStaticMesh(BusStopMesh);
	Stops->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Stops->SetCullDistances(0, 40000);
	Stops->SetupAttachment(RootComponent);
	Stops->RegisterComponent();
	Stops->AddInstances(Places, false);
	UE_LOG(LogTemp, Display, TEXT("WL bus stops: %d at km %s"), Places.Num(), *FString::Join(Km, TEXT(", ")));
}

bool AWLRoad::NearTransit(const FVector& Spot, float MarginCm) const
{
	return TransitSpots.ContainsByPredicate([&](const FVector& T) { return FVector2D::Distance(FVector2D(T), FVector2D(Spot)) < T.Z + MarginCm; });
}

// 113.4: the numbers of make_landmarks.py, whose selftest compares them
static constexpr float WheelRadiusCm = 2700.f;
static constexpr float WheelHubCm = 3200.f;
static constexpr int32 WheelGondolas = 20;
static constexpr float WheelTurnS = 240.f; // one turn in four minutes: a cabin moves 0.7 m/s

// 113.4: one landmark per district to find one's way by. Tower and water tower are plain structures, the wheel has
// components of its own because it turns
void AWLRoad::AddCityLandmarks()
{
	if (bNetworkMode || LandmarkMeshes.IsEmpty())
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	auto Find = [&](const TCHAR* Name) -> UStaticMesh*
	{
		const TObjectPtr<UStaticMesh>* Mesh = LandmarkMeshes.FindByPredicate([&](const UStaticMesh* M) { return M && M->GetName() == Name; });
		return Mesh ? Mesh->Get() : nullptr;
	};
	// The spot at road height, X along the road, Y to the right; Turn in degrees
	auto Spot = [&](const FVector2D& Site, float Turn)
	{
		const float D = Site.X * Length;
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		return FTransform(FRotator(0.f, Right.Rotation().Yaw - 90.f + Turn, 0.f),
			Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) + Right * Site.Y * 100.f);
	};
	auto Keep = [&](const FTransform& At, float X, float Y, float RadiusM)
	{
		const FVector P = At.TransformPosition(FVector(X, Y, 0.f) * 100.f);
		KeepOut.Add(FVector(P.X, P.Y, RadiusM * 100.f));
	};
	// Proof in the log of every run, as for the harbour. ReachM: half the footprint
	auto Report = [&](const TCHAR* Name, const FTransform& At, const FVector2D& Site, float ReachM)
	{
		const FVector2D P(At.GetLocation());
		double SideCm = TNumericLimits<double>::Max();
		for (const FVector& Sample : BranchSamples)
		{
			SideCm = FMath::Min(SideCm, FVector2D::Distance(P, FVector2D(Sample)));
		}
		auto Along = [&](float Fraction, float HalfM) { return FMath::Abs(Site.X - Fraction) * Length / 100.f - HalfM - ReachM; };
		UE_LOG(LogTemp, Display, TEXT("WL landmark %s: at %.2f km, %.0f m from the road edge, %.0f m to the nearest side path, %.0f m to the harbour, %.0f m to the tunnel"),
			Name, Site.X * Length / 100000.f, FindNearest(P).Distance / 100.f - RoadWidthM * 0.5f - ReachM,
			BranchSamples.IsEmpty() ? -1.f : float(SideCm / 100.f - RoadWidthM * 0.5f - ReachM),
			HarborFraction >= 0.f ? Along(HarborFraction, HarborHalfCm / 100.f) : -1.f, bTunnel ? Along(TunnelFraction, TunnelLengthM * 0.5f) : -1.f);
	};

	UStaticMesh* Walls = Find(TEXT("tower_crown"));
	UStaticMesh* Trim = Find(TEXT("landmark_tower_trim"));
	if (TowerSite.X >= 0.f && Walls && Trim)
	{
		// The walls are a cube-sized shape stretched like the glass towers: M_Facade takes the storeys from the scale
		const FVector TowerM(48.f, 48.f, 330.f);
		const FTransform At = Spot(TowerSite, 0.f);
		Structures.FindOrAdd(Trim).Add(At);
		Structures.FindOrAdd(Walls).Add(FTransform(At.GetRotation(), At.GetLocation() + FVector(0.f, 0.f, TowerM.Z * 50.f), TowerM));
		Keep(At, 0.f, 0.f, 37.f); // half the diagonal and an alley; the kerb with its lamps and spectators stays
		Report(TEXT("tower"), At, TowerSite, 29.f);
	}
	if (UStaticMesh* WaterTower = Find(TEXT("water_tower")); WaterTower && WaterTowerSite.X >= 0.f)
	{
		const FTransform At = Spot(WaterTowerSite, 0.f);
		Structures.FindOrAdd(WaterTower).Add(At);
		Keep(At, 0.f, 0.f, 9.f);
		Report(TEXT("water tower"), At, WaterTowerSite, 5.3f);
	}

	UStaticMesh* Stand = Find(TEXT("wheel_stand"));
	UStaticMesh* Rotor = Find(TEXT("wheel_rotor"));
	UStaticMesh* Cabin = Find(TEXT("wheel_gondola"));
	if (WheelSite.X < 0.f || !Stand || !Rotor || !Cabin)
	{
		return;
	}
	const FTransform At = Spot(WheelSite, 55.f); // half turned to the road: a wide ellipse on the way there, not a line
	const FTransform Flat = Spot(WheelSite, 0.f);
	auto OnPaving = [&](FVector Offset) { return At.TransformPosition(Offset); };
	constexpr float Paving = 11.f; // as the sidewalk
	UMaterialInterface* Slabs = SidewalkMaterial ? SidewalkMaterial.Get() : ColorMaterial(FLinearColor(0.24f, 0.24f, 0.235f), 0.9f);
	AddBox(OnPaving(FVector(0.f, 0.f, Paving - 40.f)), At.Rotator(), FVector(34.f, 20.f, 0.8f), Slabs);
	// The way there from the sidewalk, 1 cm lower: it runs under the square
	const float From = FMath::Sign(WheelSite.Y) * (RoadWidthM * 0.5f + 2.3f) - WheelSite.Y; // outer edge of the sidewalk
	AddBox(Flat.TransformPosition(FVector(0.f, From * 50.f, Paving - 41.f)), Flat.Rotator(), FVector(5.f, FMath::Abs(From), 0.8f), Slabs);
	for (float Y = 0.f; Y < FMath::Abs(From) - 4.f; Y += 4.f)
	{
		Keep(Flat, 0.f, FMath::Sign(From) * Y, 3.f);
	}
	const FVector Mouth = Flat.TransformPosition(FVector(0.f, (From + FMath::Sign(WheelSite.Y)) * 100.f, 0.f)); // boards and crowd read no KeepOut
	TransitSpots.Add(FVector(Mouth.X, Mouth.Y, 300.f));
	Keep(At, 0.f, 0.f, 17.f);
	for (const float X : { -22.f, 22.f })
	{
		Keep(At, X, 0.f, 8.f); // no tree under the lowest cabins at the sides
	}

	auto Dress = [&](UStaticMeshComponent* Part, UStaticMesh* Mesh)
	{
		Part->SetStaticMesh(Mesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetupAttachment(RootComponent);
	};
	UStaticMeshComponent* Frame = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Dress(Frame, Stand);
	Frame->SetRelativeLocationAndRotation(OnPaving(FVector(0.f, 0.f, Paving)), At.GetRotation());
	Frame->RegisterComponent();
	WheelFacing = At.GetRotation();
	WheelHub = OnPaving(FVector(0.f, 0.f, Paving + WheelHubCm));
	WheelRotor = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Dress(WheelRotor, Rotor);
	WheelRotor->SetRelativeLocationAndRotation(WheelHub, WheelFacing);
	WheelRotor->RegisterComponent();
	// Not in Structures: the cabins hang in the air and move
	WheelCabins = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	Dress(WheelCabins, Cabin);
	WheelCabins->RegisterComponent();
	for (int32 i = 0; i < WheelGondolas; ++i)
	{
		WheelCabins->AddInstance(FTransform::Identity);
	}
	PoseWheel(nullptr);
	Report(TEXT("wheel"), At, WheelSite, 24.f);
}

void AWLRoad::PoseWheel(const FVector* Player)
{
	// Beyond 1.5 km it stands still: nobody sees 0.7 m/s from there, and its shadow stays cached
	if (!WheelRotor || !WheelCabins || (Player && FVector::DistSquared(WheelHub, *Player) > FMath::Square(150000.f)))
	{
		return;
	}
	const FQuat Turned = WheelFacing * FQuat(FVector::YAxisVector, FMath::Fmod(LifeTime / WheelTurnS, 1.f) * UE_TWO_PI);
	WheelRotor->SetRelativeRotation(Turned);
	TArray<FTransform> Cabins;
	for (int32 i = 0; i < WheelGondolas; ++i)
	{
		const float Angle = UE_TWO_PI * i / WheelGondolas;
		// Hung on the rotor's own axles, but upright
		Cabins.Emplace(WheelFacing, WheelHub + Turned.RotateVector(FVector(FMath::Cos(Angle), 0.f, FMath::Sin(Angle)) * WheelRadiusCm));
	}
	WheelCabins->BatchUpdateInstancesTransforms(0, Cabins, false, false, false);
}

// 122: two cables of a lift line, six cabins on each, 2.5 m/s, the second cable runs back
void AWLRoad::AddCableCabins()
{
	LiftCabins = nullptr;
	if (!CabinMesh || CableLines.IsEmpty())
	{
		return;
	}
	LiftCabins = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	LiftCabins->SetStaticMesh(CabinMesh);
	LiftCabins->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LiftCabins->SetCullDistances(0, 150000);
	LiftCabins->SetupAttachment(RootComponent);
	LiftCabins->RegisterComponent();
	for (int32 i = 0; i < CableLines.Num() * WLCableCabins; ++i)
	{
		LiftCabins->AddInstance(FTransform::Identity);
	}
	PoseCabins(nullptr);
	UE_LOG(LogTemp, Display, TEXT("WL lift cabins: %d on %d cables"), LiftCabins->GetInstanceCount(), CableLines.Num());
}

void AWLRoad::PoseCabins(const FVector* Player)
{
	if (!LiftCabins)
	{
		return;
	}
	bool bPosed = false;
	for (int32 Line = 0; Line < CableLines.Num(); ++Line)
	{
		const TArray<FVector>& Points = CableLines[Line].Points;
		if (Points.Num() < 2 || (Player && FVector::DistSquared(Points[0], *Player) > FMath::Square(150000.f)))
		{
			continue; // as PoseWheel
		}
		TArray<FTransform> Cabins;
		for (int32 i = 0; i < WLCableCabins; ++i)
		{
			Cabins.Add(WLCableCabin(Points, LifeTime * 250.f, static_cast<float>(i) / WLCableCabins));
		}
		LiftCabins->BatchUpdateInstancesTransforms(Line * WLCableCabins, Cabins, false, false, false);
		bPosed = true;
	}
	if (bPosed)
	{
		LiftCabins->MarkRenderTransformDirty();
	}
}

void AWLRoad::AddTunnel()
{
	const float Length = Spline->GetSplineLength();
	// 60.2: on an out and back course the tunnel stands where the rider enters it, on the way up
	const float Center = MirrorToAscent(TunnelFraction * Length);
	const float Half = TunnelLengthM * 50.f;
	const float F0 = (Center - Half) / Length, F1 = (Center + Half) / Length;
	// 117.3: in Neon dark and smooth, the rings of AddNeon mirror in it
	UMaterialInterface* Concrete = bNeonWorld ? ColorMaterial(FLinearColor(0.05f, 0.05f, 0.07f), 0.35f) : ColorMaterial(FLinearColor(0.33f, 0.33f, 0.31f));

	// Walls and ceiling; the roadway remains the road itself
	for (const float Side : { -1.f, 1.f })
	{
		AddRibbon(0.6f, 5.5f, 5.5f, Concrete, 20.f, false, Side * (RoadWidthM * 0.5f + 1.2f), F0, F1);
	}
	// Ceiling bottom at 5.1 m: overlaps the wall (top edge 5.5 m), otherwise a gap remains
	AddRibbon(RoadWidthM + 3.f, 0.6f, 5.7f, Concrete, 20.f, false, 0.f, F0, F1);
	if (bCaveTunnel)
	{
		AddCave(Center, Half); // 119.2: the plain walls stay behind the rock and keep the light out
		return;
	}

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
	int32 Lamps = 0;
	for (float D = Center - Half + (bNeonWorld ? 3000.f : 1000.f); D < Center + Half; D += bNeonWorld ? 6000.f : 2000.f)
	{
		UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetupAttachment(RootComponent);
		Lamp->RegisterComponent();
		Lamp->SetRelativeLocation(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) + FVector(0.f, 0.f, 480.f)); // under the ceiling (5.1 m)
		Lamp->SetIntensity(1200.f);
		Lamp->SetAttenuationRadius(1200.f);
		Lamp->SetLightColor(FLinearColor(1.f, 0.85f, 0.6f));
		if (bNeonWorld) // 117.3: violet and pink in turn, the rings do the rest
		{
			Lamp->SetLightColor(WLNeon::Palette[Lamps++ % 2 ? 0 : 3]);
			Lamp->SetAttenuationRadius(3000.f);
		}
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

	AddStreets(); // 121.4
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
		// road. 118.1: fine and few, since the photo of the ice brings its own white hairlines. Each one is a box
		// of its own, 20 to 80 m apart: about 9 per stretch of the Ice lap, culled from 250 m.
		if (Zone.Surface == WLPhysics::ESurface::Ice)
		{
			UMaterialInterface* Crack = ColorMaterial(FLinearColor(0.05f, 0.09f, 0.13f), 0.5f);
			FRandomStream Rng(Seed * 197 + 23);
			// 3 m off both ends of the stretch, so a slit never reaches over the bare asphalt
			for (float D = Zone.From * Length + Rng.FRandRange(300.f, 1200.f); D < FMath::Min(Zone.To * Length, End) - 300.f; D += Rng.FRandRange(2000.f, 8000.f))
			{
				const float SizeAcross = Rng.FRandRange(0.6f, 3.f);  // the long axis lies across the road
				const float SizeAlong = Rng.FRandRange(0.015f, 0.05f);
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
	// 106.3: the gap to the ground stays 7 cm — higher, the far more visible step under the shoulder's faded edge
	// showed as a dark band beside the road
	UMaterialInterface* Shoulder = bStation && StationDeckMaterial ? StationDeckMaterial.Get() : ShoulderMaterial();
	ForEachRun(100.f, [this](float D) { return !IsInBridge(D, 0.f) && !OnBridgeDeck(0, D); },
		[&](float From, float To) { AddRibbon(RoadWidthM + 4.f, 0.15f, -0.08f, Shoulder, 20.f, false, 0.f, From / Length, To / Length, nullptr, NetworkCullM(1500.f)); });
	// 106.3: the fringe along the lap edge, per side: not on the bridge deck, and not where another road's asphalt
	// meets the edge — there the band would lay grass over the mouth of that road. 106.22: the deck of a network
	// bridge is edge 0 too when it is marked as a bridge
	if (!bStation)
	{
		auto FringeKeep = [&](float D, float Side)
		{
			const FVector Point = SidePoint(D, Side, RoadWidthM * 0.5f + 2.f);
			return !IsInBridge(D, 0.f) && !OnBridgeDeck(0, D) && !NearJunction(Point, RoadWidthM * 50.f + 250.f);
		};
		for (const float Side : { 1.f, -1.f })
		{
			ForEachRun(100.f, [&](float D) { return FringeKeep(D, Side); },
				[&](float From, float To) { AddEdgeFringe(nullptr, From / Length, To / Length, Side); });
		}
	}

	// Wear: two more heavily driven tracks and patched spots; only from detail level High, visible from up close
	if (WLDetail::Get() >= 2)
	{
		AddRoadWear();
	}

	if (bSidewalks)
	{
		UMaterialInterface* Paving = bStation && StationDeckMaterial ? StationDeckMaterial.Get()
			: SidewalkMaterial ? SidewalkMaterial.Get() // 113.2: slabs
			: ColorMaterial(FLinearColor(0.38f, 0.37f, 0.35f), 0.9f);
		UMaterialInterface* Curb = bStation && StationDeckMaterial ? StationDeckMaterial.Get() // 124
			: ColorMaterial(FLinearColor(0.6f, 0.6f, 0.58f), 0.8f);
		for (const float Side : { -1.f, 1.f })
		{
			ForEachRun(50.f, [&](float D) { return HasSidewalk(D, Side); }, // fine grid: otherwise gaps at cross streets sit up to 2 m off
				[&](float From, float To)
				{
					AddRibbon(0.3f, 0.35f, 0.14f, Curb, 20.f, false, Side * (RoadWidthM * 0.5f + 0.15f), From / Length, To / Length);
					AddRibbon(2.f, 0.3f, 0.11f, Paving, 20.f, false, Side * (RoadWidthM * 0.5f + 1.3f), From / Length, To / Length);
					if (bStation && StationGlowMaterial) // 124: a line of light on the outer top edge of the kerb
					{
						AddRibbon(0.03f, 0.02f, 0.15f, StationGlowMaterial, 20.f, false, Side * (RoadWidthM * 0.5f + 0.285f), From / Length, To / Length);
					}
				});
		}
		// Drains at the right road edge; 87.4: with a scanned cover they are manholes in the middle of the right lane
		// (AddManhole); none in a crossing, where another surface lies over the asphalt
		UMaterialInterface* Grate = ColorMaterial(FLinearColor(0.03f, 0.03f, 0.03f));
		for (float D = 2000.f; D < End && !bStation; D += 6000.f) // 124: a deck in space has no drains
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
					&& WLSoftGround::SurfaceAt(MapName, WLPhysics::ESurface::Asphalt, D / Length) == WLPhysics::ESurface::Asphalt && !InStreetZone(D))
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
	if (bGuardRails && !bNetworkMode)
	{
		// 120.1: the W-beam of make_street_clutter.py; a content folder without it keeps ribbon and cube posts
		UStaticMesh* RailMesh = LoadObject<UStaticMesh>(nullptr,
			TEXT("/Game/City/Clutter/guard_rail/StaticMeshes/guard_rail.guard_rail"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UE_CLOG(!RailMesh, LogTemp, Warning, TEXT("WL guard rail: model missing, plain ribbon instead (Scripts/import_assets.py)"));
		TArray<FTransform> RailPieces;
		// Guard rail at the river and wherever the ground beside the road drops (NeedsGuardRail)
		for (const float Side : { -1.f, 1.f })
		{
			ForEachRun(1000.f,
				[&](float D) { return NeedsGuardRail(D, Side); },
				[&](float From, float To)
				{
					if (To - From > 1000.f)
					{
						AddGuardRail(From / Length, To / Length, Side, RailMesh ? &RailPieces : nullptr);
						RailRuns[Side < 0.f ? 0 : 1].Add(FVector2D(From, To));
						++Rails;
						RailCm += To - From; // 60.6: the section count says nothing, a split run counts twice
					}
				});
		}
		if (!RailPieces.IsEmpty())
		{
			UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(RailMesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCullDistances(0, 60000);
			Comp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
			Comp->SetupAttachment(RootComponent);
			Comp->AddInstances(RailPieces, false);
			Comp->RegisterComponent();
			UE_LOG(LogTemp, Display, TEXT("WL guard rail: %d pieces"), RailPieces.Num());
		}
	}

	int32 Walls[5] = { 0, 0, 0, 0, 0 }; // dry stone, low, mid, high, parapet
	float WallCm[5] = { 0.f, 0.f, 0.f, 0.f, 0.f };
	if (bRoadsideWalls && !bNetworkMode)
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
			// 120.1: with WallsNearBendsM only round the bends. There uphill and downhill swap sides, which the 150 m
			// window would average away, so it shrinks to 30 m
			const bool bNearBends = WallsNearBendsM > 0.f;
			TArray<float> Apexes;
			if (bNearBends || !ReliefDelta.IsEmpty())
			{
				for (const FWLHairpin& Bend : Bends())
				{
					Apexes.Add(MirrorToAscent(Spline->GetDistanceAlongSplineAtSplineInputKey(Spline->FindInputKeyClosestToWorldLocation(Bend.At))));
				}
			}
			const auto NearBend = [&](float D, float ReachM)
			{
				return Apexes.ContainsByPredicate([&](float Apex) { return FMath::Abs(D - Apex) <= ReachM * 100.f; });
			};
			const int32 WindowStep = bNearBends ? 1 : 5;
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
					// 122: nor in a place of a recorded course, where the wall would stand between the road and the doors
					if (IsInTunnel(D) || IsInBridge(D, 300.f) || InPordoiWorks(D) || (ShapePoints.Num() >= 3 && IsInPlace(D)))
					{
						return -1;
					}
					if (bNearBends && !NearBend(D, WallsNearBendsM))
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
					for (int32 K = -3 * WindowStep; K <= 3 * WindowStep; K += WindowStep)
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
					const int32 Kind = WLWallKind(Ground);
					// 122: on a real hillside one side rises nearly everywhere; the retaining walls stand at the bends only
					if (Kind >= 0 && Kind < 4 && !ReliefDelta.IsEmpty() && !NearBend(D, 60.f)
						&& WLRelief::Weight(ReliefDm.Num(), ReliefColumns, ReliefOriginM, ReliefStepM, ReliefFadeM, FVector2D(SidePoint(D, Side, 0.f))) > 0.5f)
					{
						return -1;
					}
					return Kind;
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
			if (!RoadBed.Points.IsEmpty())
			{
				AddSupportWalls(Ashlar);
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
		&& FMath::Abs(Offset - RiverOffsetM * 100.f) < (bNaturalBank ? RiverHalfCm(Distance, Offset > RiverOffsetM * 100.f ? 1.f : -1.f) + 100.f : RiverWidthM * 50.f) + HalfSize;
}

UMaterialInterface* AWLRoad::ColorMaterial(const FLinearColor& Color, float Roughness)
{
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
	Material->SetScalarParameterValue(TEXT("RoughnessFactor"), Roughness);
	return Material;
}

float AWLRoad::NetworkCullM(float Meters) const
{
	static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("wlnoribboncull")); // to measure what it gains
	return bNetworkMode && !bOff ? Meters : 0.f;
}

bool AWLRoad::UsesLinedRoad() const
{
	return bNetworkMode && LinedRoadMaterial != nullptr;
}

// 125.1: the asphalt of the lap (Path null) or of a branch. With LinedRoadMaterial a network road carries its edge
// lines and wheel tracks in the material; around a junction the plain asphalt stands, or the lines of one road would
// run across the other
void AWLRoad::AddAsphalt(const USplineComponent* Path, UMaterialInterface* Material)
{
	const float CullM = NetworkCullM(4000.f);
	if (!UsesLinedRoad())
	{
		AddRibbon(RoadWidthM, 0.2f, 0.f, Material, 20.f, false, 0.f, 0.f, 1.f, Path, CullM);
		return;
	}
	const USplineComponent* S = Path ? Path : Spline.Get();
	const float Length = S->GetSplineLength();
	auto IsLined = [&](float D)
	{
		return !NearJunction(S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local), RoadWidthM * 100.f + 250.f);
	};
	float From = 0.f;
	bool bLined = IsLined(0.f);
	for (float D = 200.f; From < Length; D += 200.f)
	{
		const bool bEnd = D >= Length;
		if (bEnd || IsLined(D) != bLined)
		{
			const float To = bEnd ? Length : D;
			AddRibbon(RoadWidthM, 0.2f, 0.f, bLined ? LinedRoadMaterial.Get() : Material, 20.f, false, 0.f, From / Length, To / Length, Path, CullM);
			From = To;
			bLined = !bLined;
		}
	}
}

void AWLRoad::AddRibbon(float WidthM, float ThicknessM, float TopOffsetM, UMaterialInterface* Material, float SegmentM, bool bDashed,
	float LateralOffsetM, float StartFraction, float EndFraction, const USplineComponent* Path, float CullM)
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
	auto Climb = [PathSpline](float D) { return PathSpline->GetTangentAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal().Z; };
	auto Height = [PathSpline](float D) { return static_cast<float>(PathSpline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Z); };
	// 127.1: the bike rides the line itself. At the ends of the Coast bridges the pieces lay up to 44 cm off it, so it dived
	// into the asphalt and then rode in the air. 2 cm (a dash of 6 m floated over 5) cost the Coast 3 % more pieces
	constexpr float MaxSagCm = 2.f;
	// Offset along the tilted cross-section axis, not perpendicular: with thick ribbons
	// a perpendicular offset would push the top side forward on a slope (across the road).
	const FVector2D Offset(0.f, (TopOffsetM - ThicknessM * 0.5f) * 100.f);
	const FVector2D Scale(WidthM, ThicknessM); // cube cross-section is 1 m

	const float From = StartFraction * Length;
	// 60.2: an out and back course ends its geometry at the summit; a ribbon on a path of its own runs whole
	const float To = Path ? EndFraction * Length : FMath::Min(EndFraction * Length, GeometryEndCm(Length));
	// 106.20: register the pieces of this ribbon in one batch; the context defers the scene insertion of all of
	// them to Process, which runs it in parallel instead of one scene call per piece (58k pieces on Coast)
	UWorld* const World = GetWorld();
	TUniquePtr<FRegisterComponentContext> Context;
	if (World)
	{
		Context = MakeUnique<FRegisterComponentContext>(World);
	}
	const bool bWater = Material && WaterMaterial && Material->GetBaseMaterial() == WaterMaterial->GetBaseMaterial();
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
		// 120: also over a crest: a piece is straight along its length, over a change of 8 % each way it lay 40 cm under the
		// ground. 5 % over 20 m are 12 cm, less than the 15 the ground keeps below the asphalt
		while (End - Start > 200.f && (FVector::DotProduct(Heading(Start), Heading(End)) < 0.97f
			|| FMath::Abs(Climb(Start) - Climb(End)) * (End - Start) > 0.05f * 2000.f
			|| WLChordSagCm(Height, Start, End) > MaxSagCm))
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
		if (CullM > 0.f)
		{
			Segment->SetCullDistance(CullM * 100.f); // 125.1
		}
		// 113.2: the slabs of the sidewalk need the same, so that their joints follow the kerb (PAVING_UV)
		if (bWater || (Material && (Material == SidewalkMaterial || Material == TownPaving)))
		{
			// 109.3: the ends of this piece in the world (metres), so the current in M_Water follows every bend: the
			// shader works out the way along the river from them (RIVER in setup_materials.py), index by index as there
			const FTransform& World3D = GetActorTransform();
			const FVector P0 = World3D.TransformPosition(PathSpline->GetLocationAtDistanceAlongSpline(D0, ESplineCoordinateSpace::Local) + Side0);
			const FVector P1 = World3D.TransformPosition(PathSpline->GetLocationAtDistanceAlongSpline(D1, ESplineCoordinateSpace::Local) + Side1);
			const FVector T0 = World3D.TransformVectorNoScale(Heading(D0)), T1 = World3D.TransformVectorNoScale(Heading(D1));
			Segment->SetCustomPrimitiveDataVector4(0, FVector4(P0.X, P0.Y, P1.X, P1.Y) / 100.f);
			Segment->SetCustomPrimitiveDataVector4(4, FVector4(T0.X, T0.Y, T1.X, T1.Y));
			// The wake lies downstream, towards the start of the road's river: the stones up to one wake ahead matter
			const FVector* Rock = Path ? nullptr : RiverRockSpots.FindByPredicate([D0, D1](const FVector& R)
				{ return R.X > D0 - WLRiverBowCm && R.X < D1 + WLRiverWakeCm; });
			Segment->SetCustomPrimitiveDataVector4(8, FVector4(D0, D1, Rock ? Rock->X : 0.f, Rock ? Rock->Y : 0.f) / 100.f);
			Segment->SetCustomPrimitiveDataFloat(12, Rock ? Rock->Z / 100.f : 0.f);
		}
		if (Context)
		{
			Segment->RegisterComponentWithWorld(World, Context.Get());
		}
		else
		{
			Segment->RegisterComponent();
		}
	}
	if (Context)
	{
		Context->Process();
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
	if (bNetworkMode)
	{
		if (SeaClearanceM > 0.f || CoastOffsetM != 50.f)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL road network: sea_clearance_m and coast_offset_m are ignored, the data carries the heights"));
		}
		return; // 104.7: the shore comes from the land outlines (BuildLandField)
	}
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
	// 104.7: the network's shore is the signed land distance, seaward positive like CoastX; an empty field
	// answers with open sea rather than falling through to a CoastX that a network never builds
	if (bNetworkMode)
	{
		return -LandDistanceCm(Location);
	}
	const float F = FMath::Clamp((Location.Y - CoastY0) / 1000.f, 0.f, CoastX.Num() - 1.001f);
	const int32 i = FMath::FloorToInt(F);
	// Headlands: waterline 0 to 30 m further out than the minimum distance
	const float Headland = 3000.f * (0.5f + 0.5f * FMath::PerlinNoise1D(Location.Y / 40000.f + NoiseOffset.X));
	// At least the transition to the road: the 1:2 cone shortens the distance across the waterline to 1/1.12,
	// the 10 m grid at the cone tips by up to 2.5 m
	const float Offset = FMath::Max(CoastOffsetM * 100.f, (RoadWidthM * 0.5f + FlatWidthM + BlendWidthM) * 112.f + 250.f);
	return Location.X - FMath::Lerp(CoastX[i], CoastX[i + 1], F - i) - Offset - Headland;
}

bool AWLRoad::IsSeaward(const FVector& Spot, const FVector& RoadAt) const
{
	return !bNetworkMode && !CoastX.IsEmpty() && CoastDistance(FVector2D(Spot)) > CoastDistance(FVector2D(RoadAt));
}

void AWLRoad::BuildRoadIndex()
{
	RoadGrid.Points.Reset();
	RoadGrid.Rights.Reset();
	RoadGrid.AlongCm.Reset();
	RoadGrid.BridgeFlags.Reset();
	RoadGrid.Cells.Reset();
	if (!bNetworkMode)
	{
		return; // the lap worlds keep their own exact search
	}
	TArray<USplineComponent*> Splines;
	Splines.Add(Spline);
	for (const TObjectPtr<USplineComponent>& Branch : BranchSplines)
	{
		Splines.Add(Branch);
	}
	// ponytail: every 2 m, like the lap's Samples; 101 000 points for 202 km cost about 7 MB and build at load
	// (editor and game). Coarser samples or building the index once per level if that starts to hurt
	for (int32 SplineIndex = 0; SplineIndex < Splines.Num(); ++SplineIndex)
	{
		USplineComponent* S = Splines[SplineIndex];
		if (!S)
		{
			continue;
		}
		// 104.10: a data edge marked "bridge" keeps its ground under it: only the deck spans the water
		const bool bBridge = NetworkEdgeBridge.IsValidIndex(SplineIndex) && !NetworkEdgeBridge[SplineIndex].IsEmpty();
		// 104.29: only the water runs of the edge are deck; the rest is road on the islands and shapes its ground
		const TArray<FVector2D>* WaterRuns = NetworkEdgeWaterCm.IsValidIndex(SplineIndex) ? &NetworkEdgeWaterCm[SplineIndex] : nullptr;
		auto OverWater = [WaterRuns](float AlongM)
		{
			if (!WaterRuns)
			{
				return false;
			}
			for (const FVector2D& Run : *WaterRuns)
			{
				if (AlongM >= Run.X && AlongM <= Run.Y)
				{
					return true;
				}
			}
			return false;
		};
		const float Length = S->GetSplineLength();
		const int32 Num = FMath::Max(2, FMath::CeilToInt(Length / 200.f));
		for (int32 i = 0; i < Num; ++i)
		{
			const float D = i == Num - 1 ? Length : Length * i / (Num - 1); // the last sample is the edge's end
			const int32 Index = RoadGrid.Points.Add(S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
			RoadGrid.Rights.Add(S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
			RoadGrid.AlongCm.Add(D);
			RoadGrid.BridgeFlags.Add(bBridge && OverWater(D / 100.f) ? 1 : 0);
			const FVector& P = RoadGrid.Points[Index];
			const FIntPoint Cell(FMath::FloorToInt(P.X / RoadGrid.CellCm), FMath::FloorToInt(P.Y / RoadGrid.CellCm));
			RoadGrid.Cells.FindOrAdd(Cell).Add(Index);
			RoadGrid.CellMin = FIntPoint(FMath::Min(RoadGrid.CellMin.X, Cell.X), FMath::Min(RoadGrid.CellMin.Y, Cell.Y));
			RoadGrid.CellMax = FIntPoint(FMath::Max(RoadGrid.CellMax.X, Cell.X), FMath::Max(RoadGrid.CellMax.Y, Cell.Y));
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL road index: %d samples, %d cells"), RoadGrid.Points.Num(), RoadGrid.Cells.Num());
}

void AWLRoad::BuildLandField()
{
	LandField.Reset();
	LandDimX = LandDimY = 0;
	if (!bNetworkMode || NetworkData.Land.IsEmpty())
	{
		return;
	}
	// Land outlines in cm, so the field and the queries share one unit
	TArray<TArray<FVector2D>> Polys;
	for (const FWLNetworkLandDef& Land : NetworkData.Land)
	{
		TArray<FVector2D>& Poly = Polys.AddDefaulted_GetRef();
		for (const FVector2D& P : Land.Points)
		{
			Poly.Add(P * 100.f);
		}
	}
	// An islet is a 16-gon, so inside and distance use the same outline as the coast
	for (const FWLNetworkIsletDef& Islet : NetworkData.Islets)
	{
		TArray<FVector2D>& Poly = Polys.AddDefaulted_GetRef();
		for (int32 i = 0; i < 16; ++i)
		{
			const float Angle = UE_TWO_PI * i / 16.f;
			Poly.Add(Islet.Centre * 100.f + FVector2D(FMath::Cos(Angle) * Islet.Rx, FMath::Sin(Angle) * Islet.Ry) * 100.f);
		}
	}
	auto Inside = [&Polys](const FVector2D& P)
	{
		for (const TArray<FVector2D>& Poly : Polys)
		{
			bool bHit = false;
			for (int32 i = 0, j = Poly.Num() - 1; i < Poly.Num(); j = i++)
			{
				if ((Poly[i].Y > P.Y) != (Poly[j].Y > P.Y)
					&& P.X < (Poly[j].X - Poly[i].X) * (P.Y - Poly[i].Y) / (Poly[j].Y - Poly[i].Y) + Poly[i].X)
				{
					bHit = !bHit;
				}
			}
			if (bHit)
			{
				return true;
			}
		}
		return false;
	};
	auto ToOutline = [&Polys](const FVector2D& P)
	{
		float Best = TNumericLimits<float>::Max();
		for (const TArray<FVector2D>& Poly : Polys)
		{
			for (int32 i = 0; i < Poly.Num(); ++i)
			{
				const FVector2D A = Poly[i];
				const FVector2D B = Poly[(i + 1) % Poly.Num()];
				const FVector2D AB = B - A;
				const float T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / FMath::Max(AB.SizeSquared(), 1.f), 0.f, 1.f);
				Best = FMath::Min(Best, static_cast<float>(FVector2D::Distance(P, A + AB * T)));
			}
		}
		return Best;
	};

	// The field has to hold every outline and the sea beyond it, or a query past its edge would read land
	FBox2D Bounds = LandscapeBounds();
	for (const FWLNetworkLandDef& Land : NetworkData.Land)
	{
		for (const FVector2D& P : Land.Points)
		{
			Bounds += P * 100.f;
		}
	}
	for (const FWLNetworkIsletDef& Islet : NetworkData.Islets)
	{
		const FVector2D C = Islet.Centre * 100.f;
		const FVector2D R(Islet.Rx, Islet.Ry);
		Bounds += C + R * 100.f;
		Bounds += C - R * 100.f;
	}
	Bounds = Bounds.ExpandBy(200000.f);
	LandOrigin = Bounds.Min - FVector2D(LandCellCm, LandCellCm);
	LandDimX = FMath::CeilToInt(Bounds.GetSize().X / LandCellCm) + 3;
	LandDimY = FMath::CeilToInt(Bounds.GetSize().Y / LandCellCm) + 3;
	LandField.SetNum(LandDimX * LandDimY);
	// ponytail: every cell against every outline edge, about 120 million distance tests for the coast, in parallel
	// at load on all cores (106.20: WLParallelFor, the task graph of the game only has four workers); a quadtree
	// over the outlines if the load time ever matters
	WLParallelFor(LandDimY, [this, &Inside, &ToOutline](int32 y)
	{
		for (int32 x = 0; x < LandDimX; ++x)
		{
			const FVector2D P = LandOrigin + FVector2D((x + 0.5f) * LandCellCm, (y + 0.5f) * LandCellCm);
			const float Distance = ToOutline(P);
			LandField[y * LandDimX + x] = Inside(P) ? Distance : -Distance;
		}
	});
	UE_LOG(LogTemp, Display, TEXT("WL land field: %d x %d cells over %.1f x %.1f km, %d outlines"),
		LandDimX, LandDimY, Bounds.GetSize().X / 100000.f, Bounds.GetSize().Y / 100000.f, Polys.Num());
}

float AWLRoad::LandDistanceCm(const FVector2D& Location) const
{
	if (LandField.IsEmpty() || LandDimX < 2 || LandDimY < 2)
	{
		return -1e9f;
	}
	const FVector2D Grid = (Location - LandOrigin) / LandCellCm - FVector2D(0.5f, 0.5f);
	if (Grid.X < -1.f || Grid.Y < -1.f || Grid.X > LandDimX || Grid.Y > LandDimY)
	{
		return -1e6f; // beyond the outlines: open sea
	}
	const float FX = FMath::Clamp(Grid.X, 0.f, static_cast<float>(LandDimX - 1));
	const float FY = FMath::Clamp(Grid.Y, 0.f, static_cast<float>(LandDimY - 1));
	const int32 X0 = FMath::Min(FMath::FloorToInt(FX), LandDimX - 1);
	const int32 Y0 = FMath::Min(FMath::FloorToInt(FY), LandDimY - 1);
	const int32 X1 = FMath::Min(X0 + 1, LandDimX - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, LandDimY - 1);
	const float TX = FX - X0;
	const float TY = FY - Y0;
	const float A = FMath::Lerp(LandField[Y0 * LandDimX + X0], LandField[Y0 * LandDimX + X1], TX);
	const float B = FMath::Lerp(LandField[Y1 * LandDimX + X0], LandField[Y1 * LandDimX + X1], TX);
	return FMath::Lerp(A, B, TY);
}

void AWLRoad::BuildShoreIndex()
{
	ShoreIndex = FWLShoreIndex();
	for (const FWLNetworkBeachDef& Beach : NetworkData.Beaches)
	{
		const bool bCliff = Beach.Kind == TEXT("cliff");
		const bool bNarrow = Beach.Kind == TEXT("shingle") || Beach.Kind == TEXT("lava");
		const float SectionWidth = bNarrow ? 3000.f : (bCliff ? 300.f : 9000.f);
		const float SectionCliff = bCliff ? 1.f : 0.f;
		for (int32 i = 0; i + 1 < Beach.Points.Num(); ++i)
		{
			FWLShoreSegment Segment;
			Segment.A = Beach.Points[i] * 100.f;
			Segment.B = Beach.Points[i + 1] * 100.f;
			Segment.WidthCm = SectionWidth;
			Segment.Cliff = SectionCliff;
			Segment.bCliff = bCliff;
			ShoreIndex.Segments.Add(Segment);
			ShoreIndex.bHasCliff = ShoreIndex.bHasCliff || bCliff;
			ShoreIndex.bHasBeach = ShoreIndex.bHasBeach || !bCliff;
			const FVector2D Lo = FVector2D::Min(Segment.A, Segment.B);
			const FVector2D Hi = FVector2D::Max(Segment.A, Segment.B);
			const FIntPoint MinCell(FMath::FloorToInt(Lo.X / ShoreIndex.CellCm), FMath::FloorToInt(Lo.Y / ShoreIndex.CellCm));
			const FIntPoint MaxCell(FMath::FloorToInt(Hi.X / ShoreIndex.CellCm), FMath::FloorToInt(Hi.Y / ShoreIndex.CellCm));
			ShoreIndex.MinCell = FIntPoint(FMath::Min(ShoreIndex.MinCell.X, MinCell.X), FMath::Min(ShoreIndex.MinCell.Y, MinCell.Y));
			ShoreIndex.MaxCell = FIntPoint(FMath::Max(ShoreIndex.MaxCell.X, MaxCell.X), FMath::Max(ShoreIndex.MaxCell.Y, MaxCell.Y));
		}
	}
	if (ShoreIndex.Segments.IsEmpty())
	{
		return;
	}
	// flat cell table in two passes: count the segments per cell, prefix-sum, then fill
	const int32 GridW = ShoreIndex.SizeX();
	const int32 GridH = ShoreIndex.SizeY();
	TArray<int32> Counts;
	Counts.SetNumZeroed(GridW * GridH);
	auto CellRange = [&](const FWLShoreSegment& Segment, FIntPoint& OutMin, FIntPoint& OutMax)
	{
		const FVector2D Lo = FVector2D::Min(Segment.A, Segment.B);
		const FVector2D Hi = FVector2D::Max(Segment.A, Segment.B);
		OutMin = FIntPoint(FMath::FloorToInt(Lo.X / ShoreIndex.CellCm), FMath::FloorToInt(Lo.Y / ShoreIndex.CellCm));
		OutMax = FIntPoint(FMath::FloorToInt(Hi.X / ShoreIndex.CellCm), FMath::FloorToInt(Hi.Y / ShoreIndex.CellCm));
	};
	for (const FWLShoreSegment& Segment : ShoreIndex.Segments)
	{
		FIntPoint MinCell, MaxCell;
		CellRange(Segment, MinCell, MaxCell);
		for (int32 Cy = MinCell.Y; Cy <= MaxCell.Y; ++Cy)
		{
			for (int32 Cx = MinCell.X; Cx <= MaxCell.X; ++Cx)
			{
				++Counts[(Cy - ShoreIndex.MinCell.Y) * GridW + (Cx - ShoreIndex.MinCell.X)];
			}
		}
	}
	ShoreIndex.CellStart.SetNumZeroed(GridW * GridH + 1);
	for (int32 i = 0; i < GridW * GridH; ++i)
	{
		ShoreIndex.CellStart[i + 1] = ShoreIndex.CellStart[i] + Counts[i];
	}
	ShoreIndex.CellSegments.SetNumUninitialized(ShoreIndex.CellStart.Last());
	TArray<int32> Fill = ShoreIndex.CellStart;
	for (int32 Index = 0; Index < ShoreIndex.Segments.Num(); ++Index)
	{
		FIntPoint MinCell, MaxCell;
		CellRange(ShoreIndex.Segments[Index], MinCell, MaxCell);
		for (int32 Cy = MinCell.Y; Cy <= MaxCell.Y; ++Cy)
		{
			for (int32 Cx = MinCell.X; Cx <= MaxCell.X; ++Cx)
			{
				ShoreIndex.CellSegments[Fill[(Cy - ShoreIndex.MinCell.Y) * GridW + (Cx - ShoreIndex.MinCell.X)]++] = Index;
			}
		}
	}
}

// 106.17: beach width and cliff weight in one look-up over the shore segment grid (the values the former
// BeachWidthCm and WLCliffSectionWeight walk gave). The nearest segment decides width and cliff of the beach
// profile; the nearest cliff and non-cliff segment distances feed the cliff weight. Ties keep the earlier
// segment, as the section walk did. The ring search stops as soon as nothing outside the rings can change
// the answer: the cliff lift is zero from 1.2 km from the nearest cliff section on, and its weight is 1
// when the nearest non-cliff section lies 120 m (12000 cm) farther.
void AWLRoad::ShoreAt(const FVector2D& Location, float InlandCm, bool bNeedCliffWeight, float& OutBeachCm,
	float& OutCliff, float& OutCliffness) const
{
	constexpr float NoiseCliff = 0.f;
	const float NoiseWidth = DefaultBeachCm;
	OutCliff = NoiseCliff;
	OutCliffness = 0.f;
	OutBeachCm = NoiseWidth;
	if (ShoreIndex.IsEmpty())
	{
		return;
	}
	float Best = TNumericLimits<float>::Max();
	int32 BestIndex = MAX_int32;
	float BestWidth = NoiseWidth;
	float BestCliff = NoiseCliff;
	float BestFade = 0.f;
	float CliffDist = TNumericLimits<float>::Max();
	float BeachDist = TNumericLimits<float>::Max();
	auto Visit = [&](int32 Index)
	{
		const FWLShoreSegment& Segment = ShoreIndex.Segments[Index];
		const FVector2D AB = Segment.B - Segment.A;
		const float Raw = FVector2D::DotProduct(Location - Segment.A, AB) / FMath::Max(AB.SizeSquared(), 1.f);
		const float Dist = static_cast<float>(FVector2D::Distance(Location, Segment.A + AB * FMath::Clamp(Raw, 0.f, 1.f)));
		if (Dist < Best || (Dist == Best && Index < BestIndex))
		{
			Best = Dist;
			BestIndex = Index;
			BestWidth = Segment.WidthCm;
			BestCliff = Segment.Cliff;
			// beyond the ends of the section the shore goes back to noise
			BestFade = (Raw <= 0.f || Raw >= 1.f) ? Dist : 0.f;
		}
		if (bNeedCliffWeight)
		{
			if (Segment.bCliff)
			{
				CliffDist = FMath::Min(CliffDist, Dist);
			}
			else
			{
				BeachDist = FMath::Min(BeachDist, Dist);
			}
		}
	};
	const float Cell = ShoreIndex.CellCm;
	const int32 GridW = ShoreIndex.SizeX();
	auto VisitCell = [&](int32 Cx, int32 Cy)
	{
		if (Cx < ShoreIndex.MinCell.X || Cx > ShoreIndex.MaxCell.X || Cy < ShoreIndex.MinCell.Y || Cy > ShoreIndex.MaxCell.Y)
		{
			return;
		}
		const int32 CellIndex = (Cy - ShoreIndex.MinCell.Y) * GridW + (Cx - ShoreIndex.MinCell.X);
		for (int32 k = ShoreIndex.CellStart[CellIndex]; k < ShoreIndex.CellStart[CellIndex + 1]; ++k)
		{
			Visit(ShoreIndex.CellSegments[k]);
		}
	};
	const FIntPoint Query(FMath::FloorToInt(Location.X / Cell), FMath::FloorToInt(Location.Y / Cell));
	for (int32 Ring = 0; ; ++Ring)
	{
		if (Ring == 0)
		{
			VisitCell(Query.X, Query.Y);
		}
		else
		{
			for (int32 dx = -Ring; dx <= Ring; ++dx)
			{
				VisitCell(Query.X + dx, Query.Y - Ring);
				VisitCell(Query.X + dx, Query.Y + Ring);
			}
			for (int32 dy = -Ring + 1; dy <= Ring - 1; ++dy)
			{
				VisitCell(Query.X - Ring, Query.Y + dy);
				VisitCell(Query.X + Ring, Query.Y + dy);
			}
		}
		// a segment outside the rings searched so far lies at least Ring * Cell away from the location
		const float Reach = Ring * Cell;
		bool bSettled = Best < Reach;
		if (bSettled && bNeedCliffWeight && ShoreIndex.bHasCliff)
		{
			if (CliffDist < Reach)
			{
				// nearest cliff section exact; the cliff weight saturates at 1 from 120 m difference
				bSettled = !ShoreIndex.bHasBeach || BeachDist < Reach || Reach - CliffDist >= 12000.f;
			}
			else
			{
				bSettled = Reach >= 120000.f; // no cliff section within 1.2 km: no lift
			}
		}
		const bool bAllSearched = Query.X - Ring <= ShoreIndex.MinCell.X && Query.X + Ring >= ShoreIndex.MaxCell.X
			&& Query.Y - Ring <= ShoreIndex.MinCell.Y && Query.Y + Ring >= ShoreIndex.MaxCell.Y;
		if (bSettled || bAllSearched)
		{
			break;
		}
	}
	if (Best >= TNumericLimits<float>::Max())
	{
		return;
	}
	const float Blend = BestFade > 0.f ? FMath::Clamp(BestFade / 3000.f, 0.f, 1.f) : 0.f;
	OutCliff = FMath::Lerp(BestCliff, NoiseCliff, Blend);
	OutBeachCm = FMath::Lerp(BestWidth, NoiseWidth, Blend);
	if (bNeedCliffWeight)
	{
		OutCliffness = WLCliffSectionFromDistances(CliffDist, BeachDist, InlandCm);
	}
}

AWLRoad::FNearest AWLRoad::FindNearestInGrid(const FVector2D& Location, bool bSkipBridge, float MaxCm) const
{
	FNearest Result;
	const FIntPoint Centre(FMath::FloorToInt(Location.X / RoadGrid.CellCm),
		FMath::FloorToInt(Location.Y / RoadGrid.CellCm));
	float BestDist = TNumericLimits<float>::Max();
	const float MaxDistSq = MaxCm * MaxCm;
	int32 Best = INDEX_NONE;
	auto Scan = [&](const FIntPoint& Key)
	{
		const TArray<int32>* Cell = RoadGrid.Cells.Find(Key);
		if (!Cell)
		{
			return;
		}
		for (const int32 i : *Cell)
		{
			if (bSkipBridge && RoadGrid.BridgeFlags.IsValidIndex(i) && RoadGrid.BridgeFlags[i])
			{
				continue;
			}
			const float D = FVector2D::DistSquared(Location, FVector2D(RoadGrid.Points[i]));
			if (D < BestDist && D <= MaxDistSq)
			{
				BestDist = D;
				Best = i;
			}
		}
	};
	// Start outside the empty rings around the roads: the ground probe on the map's rim would walk them all
	const int32 StartRing = FMath::Max(0, FMath::Max(
		FMath::Max(RoadGrid.CellMin.X - Centre.X, Centre.X - RoadGrid.CellMax.X),
		FMath::Max(RoadGrid.CellMin.Y - Centre.Y, Centre.Y - RoadGrid.CellMax.Y)));
	// Rings of cells around the query until no ring outside can hold a closer point. Only the ring's edge is
	// walked; once the ring outgrows the occupied cells, the rest is a scan over those (few) cells
	const int32 RingCap = FMath::Max(8, 2 * FMath::CeilToInt(FMath::Sqrt(static_cast<float>(RoadGrid.Cells.Num()))));
	for (int32 Ring = StartRing; Ring < 4000; ++Ring)
	{
		// Beyond the requested reach nothing can count: a bridge's ground probe asks only for a road whose
		// corridor still reaches (104.10), and that must not walk the whole map's cells
		if (Ring > 0 && (Ring - 1) * RoadGrid.CellCm > MaxCm)
		{
			break;
		}
		if (Ring > RingCap)
		{
			if (MaxCm == TNumericLimits<float>::Max())
			{
				for (const TPair<FIntPoint, TArray<int32>>& Cell : RoadGrid.Cells)
				{
					Scan(Cell.Key);
				}
			}
			break;
		}
		const int32 X0 = Centre.X - Ring, X1 = Centre.X + Ring;
		const int32 Y0 = Centre.Y - Ring, Y1 = Centre.Y + Ring;
		for (int32 X = X0; X <= X1; ++X)
		{
			Scan(FIntPoint(X, Y0));
			if (Y1 != Y0)
			{
				Scan(FIntPoint(X, Y1));
			}
		}
		for (int32 Y = Y0 + 1; Y <= Y1 - 1; ++Y)
		{
			Scan(FIntPoint(X0, Y));
			if (X1 != X0)
			{
				Scan(FIntPoint(X1, Y));
			}
		}
		if (Best != INDEX_NONE && BestDist <= FMath::Square(Ring * RoadGrid.CellCm))
		{
			break;
		}
	}
	if (Best == INDEX_NONE)
	{
		Result.Distance = TNumericLimits<float>::Max(); // nothing in reach: not "on the road"
		return Result;
	}
	Result.Distance = FMath::Sqrt(BestDist);
	Result.RoadZ = RoadGrid.Points[Best].Z;
	Result.SmoothZ = Result.RoadZ;
	Result.bBridge = RoadGrid.BridgeFlags.IsValidIndex(Best) && RoadGrid.BridgeFlags[Best] != 0;
	Result.Signed = FVector2D::DotProduct(Location - FVector2D(RoadGrid.Points[Best]),
		FVector2D(RoadGrid.Rights[Best]).GetSafeNormal());
	Result.Along = RoadGrid.AlongCm[Best];
	Result.Point = FVector2D(RoadGrid.Points[Best]);
	return Result;
}

AWLRoad::FNearest AWLRoad::FindNearest(const FVector2D& Location) const
{
	// 104.4: a network has many roads, so the grid answers; the lap worlds keep the exact search below
	if (bNetworkMode && !RoadGrid.IsEmpty())
	{
		return FindNearestInGrid(Location);
	}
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
		double SumDelta = 0.0;
		for (int32 i = 0; i < Num; i += Coarse * 4)
		{
			const double D2 = FVector2D::DistSquared(Location, FVector2D(Samples[i]));
			// 1 / (d² + (50 m)²)²: half weight at 50 m, about a three-hundredth at 200 m, so the far end of
			// a 50 km course adds nothing to a valley floor
			const double W = WLRelief::SampleWeight(D2);
			SumW += W;
			SumH += W * Samples[i].Z;
			SumDelta += ReliefDelta.IsEmpty() ? 0.0 : W * ReliefDelta[i / (Coarse * 4)];
		}
		Result.SmoothZ = static_cast<float>(SumH / SumW);
		Result.SmoothDelta = static_cast<float>(SumDelta / (SumW + WLRelief::FarWeight()));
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
	float Z = 0.f;
	return RoadBed.Height(Location, [this, bBranches](const FVector2D& Corner) { return OpenTerrainHeight(Corner, bBranches); }, Z)
		? Z : OpenTerrainHeight(Location, bBranches);
}

float AWLRoad::OpenTerrainHeight(const FVector2D& Location, bool bBranches) const
{
	if (Samples.IsEmpty())
	{
		return 0.f;
	}
	FNearest Near = FindNearest(Location);
	const FNearest RoadNear = Near; // the natural terrain keeps the distance to the bridge it spans
	// 104.10: under a bridge deck the shore keeps its seabed. The bridge samples are skipped, so the
	// corridor of the nearest plain road still applies wherever one is in reach (the abutments)
	if (bNetworkMode && Near.bBridge)
	{
		// Only a road whose corridor still reaches the point matters; farther out the ground is untouched anyway
		const float Reach = (RoadWidthM * 0.5f + FlatWidthM) * 100.f + BlendWidthM * 100.f;
		Near = FindNearestInGrid(Location, true, Reach);
	}

	// Natural terrain: two octaves of hills, mountains farther away
	const FVector2D P = Location / (HillScaleM * 100.f) + NoiseOffset;
	float Natural = HillAmplitudeM * 100.f * (FMath::PerlinNoise2D(P) + 0.5f * FMath::PerlinNoise2D(P * 2.1f + 17.f));
	if (MountainHeightM > 0.f)
	{
		const float Grow = FMath::SmoothStep(MountainStartM * 100.f, (MountainStartM + 900.f) * 100.f, RoadNear.Distance);
		const float Ridges = 0.6f + 0.4f * FMath::PerlinNoise2D(Location / 120000.f + NoiseOffset * 1.7f);
		Natural += MountainHeightM * 100.f * Grow * Ridges;
	}
	// Dunes (23.3): ridged noise gives long crests instead of the round hills above. Squared, so the
	// troughs stay wide and the crests narrow.
	if (DuneHeightM > 0.f)
	{
		const float Crest = DuneCrest(Location);
		Natural += DuneHeightM * 100.f * Crest * Crest - DuneBaseM * 100.f; // 123.1
	}
	// Lift and pass first: Oasis.FlatCm is an absolute height from the spline, so the basin has to be
	// flattened towards it after the world offsets are in
	Natural += PassHeight(Location.Size()) + TerrainLift;
	if (ClimbTop.IsSet())
	{
		Natural += ClimbCm(Location); // 113.5
	}
	if (SlopeWaveM > 0.f)
	{
		// 120.1: nothing inside the road corridor, full 30 m beside it
		const float CorridorCm = (RoadWidthM * 0.5f + FlatWidthM + BlendWidthM) * 100.f;
		Natural += SlopeWaveM * 100.f * FMath::PerlinNoise2D(Location / (SlopeWaveScaleM * 100.f) + NoiseOffset * 2.3f)
			* FMath::SmoothStep(CorridorCm, CorridorCm + 3000.f, RoadNear.Distance);
	}
	// 120.1: the shelves come after the bumps; the road corridor below still wins over them
	for (const FTerrace& Terrace : TerraceSpots)
	{
		Natural = FMath::Lerp(Natural, Terrace.FlatCm, 1.f - FMath::SmoothStep(Terrace.RadiusCm, Terrace.RadiusCm + 2600.f,
			static_cast<float>(FVector2D::Distance(Location, Terrace.Center))));
	}
	// Oases (23.3): flat basin, otherwise the pond would cut into a dune
	float BlendCm = BlendWidthM * 100.f; // 123.1: narrower inside an oasis and on a level place
	for (const FOasis& Oasis : OasisSpots)
	{
		const float Flat = 1.f - FMath::SmoothStep(Oasis.RadiusCm, Oasis.RadiusCm + Oasis.RimCm,
			static_cast<float>(FVector2D::Distance(Location, Oasis.Center)));
		Natural = FMath::Lerp(Natural, Oasis.FlatCm, Flat);
		if (Oasis.BlendCm > 0.f && Flat > 0.f)
		{
			BlendCm = FMath::Min(BlendCm, FMath::Lerp(BlendWidthM * 100.f, FMath::Min(BlendWidthM * 100.f, Oasis.BlendCm), Flat));
		}
		if (Flat >= 1.f) // 109.3: the hollow of the pond ends well inside the flat part
		{
			const FVector2D Out = FVector2D(Location) - Oasis.Center;
			const float Shore = WLPondShoreCm(Oasis.RadiusCm, FMath::Atan2(Out.Y, Out.X), Oasis.Phase());
			Natural -= WLPondBedCm(Shore - Out.Size());
		}
	}
	for (const FFlatPlace& Place : FlatPlaces) // 123.1
	{
		if (const float Mask = Place.Mask(Location); Mask > 0.f)
		{
			Natural = FMath::Lerp(Natural, Place.LevelCm, Mask);
			BlendCm = FMath::Min(BlendCm, FMath::Lerp(BlendWidthM * 100.f, FMath::Min(BlendWidthM * 100.f, 1500.f), Mask));
		}
	}

	// Coast: beach in sections or cliff (56°, steeper the 2 m grid jags); under water flat sand bottom or steep
	// drop, at most 30 m deep. 105.2: the network shore profile is WLShoreProfileCm (60/90 m sand at 2 %,
	// 30 m shingle and lava, 1.2 % shallows). Only the natural terrain, the road stays.
	// 104.7: a network takes the shore from its land outlines, the lap worlds from the cone in CoastX
	if (bNetworkMode && !LandField.IsEmpty())
	{
		const float D = LandDistanceCm(Location); // > 0 inland, < 0 at sea
		// Far from the shore nothing of the beach changes the ground: skip the per-section search in the bake.
		// 105.2: at sea only beyond 900 m — a sand bed (Cliff 0) reaches the 30 m cap 828 m out, so a nearer
		// cut would step the bed off a cliff section by up to 11 m
		float Cliff = 0.f;
		float Beach = DefaultBeachCm;
		float Cliffness = 0.f;
		// 104.25: where the shore is a cliff the land stands CliffLiftM above the sea, so the coastal road
		// runs on top of it; the shore profile below stays the caller's clamp. The section walk only runs
		// where the lift can reach: on land within 1.2 km of the water
		const bool bCliffWeight = D > 0.f && D <= 120000.f;
		if (bCliffWeight || !(D > 300000.f || D < -90000.f))
		{
			ShoreAt(Location, D, bCliffWeight, Beach, Cliff, Cliffness);
		}
		// 105.2: wide beaches and sandy shallows, see WLShoreProfileCm
		const float Shore = WLShoreProfileCm(D, Beach, Cliff);
		// 104.17: the ground follows the hill field the roads were designed from; the noise stays as relief.
		// Without it a road on 900 m stood on a 900 m wall of flat land. Only when the data carries hills —
		// a network without them keeps the natural relief it had before
		if (!NetworkData.Hills.IsEmpty())
		{
			// 105.2: the relief rises freely but dips by at most a few metres; with the land base at 5 m a full
			// dip dropped the hollows to the 1 m floor, where the beach sand paints them
			Natural = WLNetworkGroundCm(NetworkData.Hills, NetworkData.Flats, NetworkData.BaseM, Location, D,
					NetworkData.CliffLiftM * 100.f, Cliffness, NetworkData.CliffFadeM * 100.f)
				+ FMath::Max(Natural, 0.f) * 0.35f + FMath::Min(Natural, 0.f) * 0.08f;
		}
		Natural = FMath::Min(FMath::Max(Natural, 100.f), Shore);
	}
	else if (!CoastX.IsEmpty())
	{
		const float Cliff = FMath::SmoothStep(-0.15f, 0.15f, FMath::PerlinNoise1D(Location.Y / 90000.f + NoiseOffset.Y));
		const float D = CoastDistance(Location);
		const float Shore = WLLapShoreCm(FMath::Max(-D, 0.f), FMath::Max(D, 0.f), Cliff);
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
		if (!ReliefDelta.IsEmpty())
		{
			// 122: the real slope, moved onto the road near it; the noise only roughens the 20 m grid
			const float Real = WLRelief::HeightCm(ReliefDm, ReliefColumns, ReliefOriginM, ReliefStepM, Location) + Near.SmoothDelta
				+ HillAmplitudeM * 25.f * Bumps - WLRelief::SinkCm(Near.Distance * 0.01f, ReliefSinkFromM, ReliefSinkToM);
			Natural = FMath::Lerp(Natural, Real, WLRelief::Weight(ReliefDm.Num(), ReliefColumns, ReliefOriginM, ReliefStepM, ReliefFadeM, Location));
		}
	}
	const float Blend = FMath::SmoothStep(Edge, Edge + BlendCm, Near.Distance);
	const float Shelf = !ReliefDelta.IsEmpty() && Near.Distance > Edge && Blend < 1.f // 122: no jump between two legs
		? RoadBed.LegHeight(Location, Edge, Edge + BlendCm, Near.RoadZ) : Near.RoadZ;
	float Z = FMath::Lerp(Shelf - GroundBelowRoadCm, Natural, Blend);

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

	// 119.2: a forest trail lies in the ground: a corridor of 2.4 m to each side, gone at 7 m. Its own points are computed
	// without the corridor (bBranches = false), so the network stays as it is. The edges stood up to 1.1 m out of the slope
	if (bBranches && bBranchTrail && !bNetworkMode && !BranchSamples.IsEmpty())
	{
		const FWLBranchNear Trail = WLBranchNearest(BranchSamples, BranchSampleRanges, Location);
		if (Trail.Distance < 700.f)
		{
			Z = WLBranchCorridorZ(Z, WLBranchCorridorBlend(Blend, Near.Distance, Trail.Distance, RoadWidthM * 50.f, Edge),
				Trail.RoadZ - 8.f, FMath::SmoothStep(240.f, 700.f, Trail.Distance));
		}
	}

	// 119.2: the level clearing of the pyramid, before the river bed is cut; never over the road and its verge
	if (PyramidSite.IsSet())
	{
		const float Pad = (1.f - FMath::SmoothStep(PyramidPadCm, PyramidPadCm + 2500.f,
			float(FVector2D::Distance(Location, FVector2D(PyramidSite.GetValue()))))) * FMath::SmoothStep(Edge, Edge + 450.f, Near.Distance);
		Z = FMath::Lerp(Z, float(PyramidSite->Z), Pad);
	}

	// River bed 1.5 m deep with shallow banks. 104.4: Along/Signed are edge-local in a network, so the
	// edge-0 masks below stay off there until 104.7 places them per edge
	if (RiverWidthM > 0.f && !bNetworkMode)
	{
		const float Length = Spline->GetSplineLength();
		if (Near.Along >= RiverStartFraction * Length && Near.Along <= RiverEndFraction * Length)
		{
			const float FromCenter = FMath::Abs(Near.Signed - RiverOffsetM * 100.f);
			const float Half = RiverWidthM * 50.f;
			if (bNaturalBank)
			{
				// 119.2: a bank line of its own on both sides, 3 m of slope, and behind it ground 15 cm below the road, so
				// the wider ribbon of water never ends in the air. From 14 m behind the bank on the ground is the old one
				const float Bank = RiverHalfCm(Near.Along, Near.Signed > RiverOffsetM * 100.f ? 1.f : -1.f);
				const float Levee = 1.f - FMath::SmoothStep(Bank + 600.f, Bank + 1400.f, FromCenter);
				Z = FMath::Lerp(Z, FMath::Max(Z, Near.RoadZ - 15.f), Levee);
				Z = FMath::Lerp(Near.RoadZ - 150.f, Z, FMath::SmoothStep(Bank - 200.f, Bank + 100.f, FromCenter));
			}
			else
			{
				Z = FMath::Lerp(Near.RoadZ - 150.f, Z, FMath::SmoothStep(Half - 200.f, Half + 50.f, FromCenter));
			}
		}
		// 119.2: the hill the river falls from, right behind the rock wall (AddWaterfall), on its side of the road only
		if (WaterfallHillM > 0.f && WaterfallRock && Near.Signed > 0.f)
		{
			const float Behind = Near.Along - RiverEndFraction * Length;
			const float Mask = FMath::SmoothStep(100.f, 900.f, Behind) * (1.f - FMath::SmoothStep(6000.f, 12000.f, Behind))
				* FMath::SmoothStep(1300.f, 2100.f, Near.Signed) * (1.f - FMath::SmoothStep(6000.f, 12000.f, Near.Signed));
			if (Mask > 0.f)
			{
				Z = FMath::Lerp(Z, FMath::Max(Z, Near.RoadZ + WaterfallHillM * 100.f + 100.f * FMath::PerlinNoise2D(Location / 1500.f)), Mask);
			}
		}
	}

	// Harbor basin: bottom 6 m below the road, only inside the quay walls
	if (HarborFraction >= 0.f && !bNetworkMode && FMath::Abs(Near.Along - HarborFraction * Spline->GetSplineLength()) < HarborHalfCm
		&& Near.Signed > HarborNearCm() && Near.Signed < HarborFarCm())
	{
		Z = FMath::Min(Z, Near.RoadZ - 600.f);
	}
	// 104.12: a network harbour lies at sea level, the quay wall holds the land back: dig the basin to -6 m
	// and the channel that carries the water out to the sea, its banks over 40 m. The road wins where it runs
	// through a rectangle (a curving shore road can clip its corner)
	const float RoadCorridor = (RoadWidthM * 0.5f + FlatWidthM) * 100.f;
	for (const FWLHarborSpot& Harbor : HarborSpots)
	{
		if (Near.Distance < RoadCorridor)
		{
			continue;
		}
		const FVector2D AlongV(Harbor.Rot.RotateVector(FVector(1.f, 0.f, 0.f)));
		const FVector2D AcrossV(Harbor.Rot.RotateVector(FVector(0.f, 1.f, 0.f)));
		auto Dig = [&](const FVector2D& Middle, const FVector2D& HalfCm, float RimCm)
		{
			const FVector2D Rel = FVector2D(Location) - Middle;
			const float Over = FMath::Max(FMath::Max(FMath::Abs(FVector2D::DotProduct(Rel, AlongV)) - HalfCm.X,
				FMath::Abs(FVector2D::DotProduct(Rel, AcrossV)) - HalfCm.Y), 0.f);
			return 1.f - FMath::SmoothStep(0.f, RimCm, Over);
		};
		const float Mask = FMath::Max(Dig(FVector2D(Harbor.Centre), Harbor.Half, 300.f),
			Dig(Harbor.ChannelCentre, Harbor.ChannelHalf, 4000.f));
		if (Mask > 0.f)
		{
			Z = FMath::Lerp(Z, FMath::Min(Z, -600.f), Mask);
		}
	}

	// 122: level ground under houses and squares; nothing inside the road's corridor, full 3 m beside it
	if (!Pads.IsEmpty() && PadBounds.IsInside(Location))
	{
		const float OffRoad = FMath::SmoothStep(Edge, Edge + 300.f, Near.Distance);
		for (const FWLLevelPad& Pad : Pads)
		{
			if (FVector2D::DistSquared(Location, FVector2D(Pad.At)) < FMath::Square((Pad.HalfM.Size() + Pad.EdgeM) * 100.0))
			{
				Z = FMath::Lerp(Z, static_cast<float>(Pad.At.Z), OffRoad * WLRelief::PadMask(Location, FVector2D(Pad.At), Pad.YawDeg, Pad.HalfM * 100.0, Pad.EdgeM * 100.f));
			}
		}
	}

	// Tunnel: steep slopes on both sides of the tube, the road runs in the cutting.
	// ponytail: no terrain above the ceiling, a heightfield would otherwise fill the tube; that would need landscape holes
	if (bTunnel && bTunnelHill && !bNetworkMode)
	{
		const float Length = Spline->GetSplineLength();
		const float AlongMask = 1.f - FMath::SmoothStep(TunnelLengthM * 50.f, TunnelLengthM * 50.f + 4000.f,
			FMath::Abs(MirrorToAscent(Near.Along) - MirrorToAscent(TunnelFraction * Length)));
		// Slope from 1.8 m next to the wall, after 100 m it fades back into the terrain (side path, lap interior)
		const float SideMask = FMath::SmoothStep((RoadWidthM * 0.5f + 1.8f) * 100.f, (RoadWidthM * 0.5f + 12.f) * 100.f,
			FMath::Abs(Near.Signed)) * (1.f - FMath::SmoothStep(10000.f, 15000.f, FMath::Abs(Near.Signed)));
		Z = FMath::Lerp(Z, FMath::Max(Z, Near.RoadZ + 1400.f), AlongMask * SideMask); // unchanged outside the mask
	}

	// 123.1: canyon, the plateau climbs with the road
	if (CanyonEndFraction > CanyonStartFraction && !bNetworkMode)
	{
		const float Length = Spline->GetSplineLength();
		const float Mask = WLDesert::CanyonMask(Near.Along, CanyonStartFraction * Length, CanyonEndFraction * Length, Near.Signed, RoadWidthM * 50.f);
		if (Mask > 0.f)
		{
			Z = FMath::Lerp(Z, FMath::Max(Z, Near.RoadZ + CanyonHeightM * 100.f), Mask);
		}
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

#if WITH_EDITOR
// 104.14b: the landscape layer object for a beach kind, created on the first bake. The import dereferences a
// null layer info and crashes, and LayerName is read-only outside C++ (VisibleAnywhere, deprecated property).
static ULandscapeLayerInfoObject* WLBeachLayerInfo(const FName LayerName)
{
	const FString AssetName = FString(TEXT("LI_")) + LayerName.ToString();
	const FString PackageName = FString(TEXT("/Game/Materials/")) + AssetName;
	if (ULandscapeLayerInfoObject* Existing = LoadObject<ULandscapeLayerInfoObject>(nullptr,
		*(PackageName + TEXT(".") + AssetName)))
	{
		// 5.7 changed the default from weight blending to None; an asset from an older run keeps None
		if (Existing->GetBlendMethod() != ELandscapeTargetLayerBlendMethod::FinalWeightBlending)
		{
			Existing->SetBlendMethod(ELandscapeTargetLayerBlendMethod::FinalWeightBlending, false);
			Existing->GetOutermost()->MarkPackageDirty();
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			if (!UPackage::SavePackage(Existing->GetOutermost(), Existing,
				*FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()),
				SaveArgs))
			{
				UE_LOG(LogTemp, Warning, TEXT("WL beach layers: cannot save %s, the blend method stays old"), *AssetName);
			}
		}
		return Existing;
	}
	UPackage* Package = CreatePackage(*PackageName);
	ULandscapeLayerInfoObject* Info = NewObject<ULandscapeLayerInfoObject>(Package, *AssetName,
		RF_Public | RF_Standalone | RF_Transactional);
	Info->SetLayerName(LayerName, false);
	// A layer with blend method None is "no weight blending" in 5.7+: its weightmap is not part of the
	// merged results and the material sample reads nothing. Weight blending is what LandscapeLayerSample
	// expects.
	Info->SetBlendMethod(ELandscapeTargetLayerBlendMethod::FinalWeightBlending, false);
	FAssetRegistryModule::AssetCreated(Info);
	Package->MarkPackageDirty();
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, Info, *FPackageName::LongPackageNameToFilename(PackageName,
		FPackageName::GetAssetPackageExtension()), SaveArgs))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL beach layers: cannot save %s, the map will miss the layer"), *AssetName);
	}
	return Info;
}
#endif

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
	if (ShapePoints.Num() >= 3 && !bNetworkMode)
	{
		// 122: is the asphalt of a recorded course free, and does the ground carry it? Measured on the triangles that are baked
		const FWLRoadGround Ground = FWLRoadGround::Measure(BuiltRoad(), RoadWidthM * 50.0, [&](const FVector2D& At)
		{
			const FWLRoadBed::FTriangle Over = FWLRoadBed::Triangle(At, Bounds.Min, Quad);
			double Z = 0.0;
			for (int32 i = 0; i < 3; ++i)
			{
				Z += Over.Weight[i] * Heights[FMath::Clamp(Over.Corner[i].Y, 0, NY - 1) * NX + FMath::Clamp(Over.Corner[i].X, 0, NX - 1)];
			}
			return Z;
		});
		const FString Text = FString::Printf(TEXT("WL ground over road: %d of %d samples, worst %.0f cm at km %.2f"),
			Ground.Over, Ground.Num, Ground.WorstOverCm, Ground.WorstOverAtCm / 100000.f);
		if (Ground.Over > 0)
		{
			UE_LOG(LogTemp, Warning, TEXT("%s"), *Text);
		}
		else
		{
			UE_LOG(LogTemp, Display, TEXT("%s"), *Text);
		}
		UE_LOG(LogTemp, Display, TEXT("WL ground under road edge: %d of %d samples more than 1 m deep, worst %.0f cm at km %.2f"),
			Ground.Deep, Ground.EdgeNum, Ground.DeepestCm, Ground.DeepestAtCm / 100000.f);
	}
	// 104.14b: shingle and lava as landscape layers, one byte per landscape vertex. Import alone left every
	// component without a weightmap in the bake, so the weights are written below, after the import.
	FBox2D BeachBounds(ForceInit);
	for (const FWLNetworkBeachDef& Beach : NetworkData.Beaches)
	{
		for (const FVector2D& Point : Beach.Points)
		{
			BeachBounds += Point * 100.f;
		}
	}
	BeachBounds = BeachBounds.ExpandBy(18000.f); // fade 150 m + end fade 30 m
	TArray<uint8> ShingleWeights;
	TArray<uint8> LavaWeights;
	ShingleWeights.SetNumZeroed(NX * NY);
	LavaWeights.SetNumZeroed(NX * NY);
	// 105.10: the sand island carries the "Sand" layer over its whole outline (the material paints it sand at
	// any height, so its dunes and roads stay sand above the 2.1 m beach line)
	const FBox2D SandBounds = WLSandBounds(NetworkData.Land);
	TArray<uint8> SandWeights;
	const bool bMud = bNaturalBank && RiverWidthM > 0.f && !bNetworkMode; // 119.2: mud along the waterline
	if (SandBounds.bIsValid || bMud)
	{
		SandWeights.SetNumZeroed(NX * NY);
	}
	// 113.2: the park of the City, over the whole landscape: patches of lawn everywhere, none on the paved stretches
	TArray<uint8> LawnWeights;
	if (LawnSection.Y > LawnSection.X || bFields || bSoilLayer) // 123.1
	{
		LawnWeights.SetNumZeroed(NX * NY);
	}
	ParallelFor(NY, [&](int32 Y)
	{
		for (int32 X = 0; X < NX; ++X)
		{
			const FVector2D Point = Bounds.Min + FVector2D(X, Y) * Quad;
			if (!LawnWeights.IsEmpty())
			{
				LawnWeights[Y * NX + X] = static_cast<uint8>(FMath::RoundToInt((bSoilLayer ? SoilAt(Point) : LawnAt(FindNearest(Point), Point)) * 255.f));
			}
			if (SandBounds.bIsValid && SandBounds.IsInside(Point) && WLSandGroundAt(NetworkData.Land, Point))
			{
				SandWeights[Y * NX + X] = 255;
			}
			if (bMud)
			{
				SandWeights[Y * NX + X] = static_cast<uint8>(FMath::RoundToInt(MudAt(Point, FindNearest(Point)) * 255.f));
			}
			if (!BeachBounds.IsInside(Point))
			{
				continue; // far from every shore section, the zeroed weight stays
			}
			const FWLBeachWeights Weights = WLBeachWeightsAt(NetworkData.Beaches, Point);
			ShingleWeights[Y * NX + X] = static_cast<uint8>(FMath::RoundToInt(Weights.Shingle * 255.f));
			LavaWeights[Y * NX + X] = static_cast<uint8>(FMath::RoundToInt(Weights.Lava * 255.f));
		}
	});

	int32 ShingleNonZero = 0;
	int32 LavaNonZero = 0;
	for (const uint8 V : ShingleWeights) { ShingleNonZero += V > 0 ? 1 : 0; }
	for (const uint8 V : LavaWeights) { LavaNonZero += V > 0 ? 1 : 0; }
	int32 SandNonZero = 0;
	for (const uint8 V : SandWeights) { SandNonZero += V > 0 ? 1 : 0; }
	UE_LOG(LogTemp, Display, TEXT("WL beach layers: %d sections, %d shingle, %d lava and %d sand island vertices covered"),
		NetworkData.Beaches.Num(), ShingleNonZero, LavaNonZero, SandNonZero);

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
	TArray<FLandscapeImportLayerInfo> LayerInfos;
	FLandscapeImportLayerInfo ShingleLayer(TEXT("Shingle"));
	ShingleLayer.LayerInfo = WLBeachLayerInfo(TEXT("Shingle"));
	ShingleLayer.LayerData = MoveTemp(ShingleWeights);
	FLandscapeImportLayerInfo LavaLayer(TEXT("Lava"));
	LavaLayer.LayerInfo = WLBeachLayerInfo(TEXT("Lava"));
	LavaLayer.LayerData = MoveTemp(LavaWeights);
	LayerInfos.Add(MoveTemp(ShingleLayer));
	LayerInfos.Add(MoveTemp(LavaLayer));
	if (!SandWeights.IsEmpty())
	{
		FLandscapeImportLayerInfo SandLayer(TEXT("Sand"));
		SandLayer.LayerInfo = WLBeachLayerInfo(TEXT("Sand"));
		SandLayer.LayerData = MoveTemp(SandWeights);
		LayerInfos.Add(MoveTemp(SandLayer));
	}
	if (!LawnWeights.IsEmpty())
	{
		int32 Lawn = 0;
		for (const uint8 V : LawnWeights) { Lawn += V > 200 ? 1 : 0; }
		if (bSoilLayer)
		{
			int64 Soil = 0;
			for (const uint8 V : LawnWeights) { Soil += V; }
			UE_LOG(LogTemp, Display, TEXT("WL soil layer: %.0f %% red soil"), Soil / 2.55 / LawnWeights.Num());
		}
		else
		{
			UE_LOG(LogTemp, Display, TEXT("WL lawn layer: park %.3f-%.3f, %.2f km2 of closed lawn"),
				LawnSection.X, LawnSection.Y, Lawn * FMath::Square(LandscapeQuadM) / 1000000.f);
		}
		FLandscapeImportLayerInfo LawnLayer(TEXT("Lawn"));
		LawnLayer.LayerInfo = WLBeachLayerInfo(TEXT("Lawn"));
		LawnLayer.LayerData = MoveTemp(LawnWeights);
		LayerInfos.Add(MoveTemp(LawnLayer));
	}
	MaterialLayers.Add(FGuid(), MoveTemp(LayerInfos));
	NewLandscape->Import(FGuid::NewGuid(), 0, 0, QuadsX, QuadsY, NumSubsections, SubsectionQuads, HeightPerLayer, nullptr,
		MaterialLayers, ELandscapeImportAlphamapType::Additive, MakeArrayView<const FLandscapeLayer>({}));
	NewLandscape->CreateLandscapeInfo();
	// The scene proxy reads the component's final weightmaps, never an edit layer's, and the layer merge of
	// the editor does not run in a bake. So write straight into the final weightmaps: an invalid layer guid
	// makes FLandscapeEditDataInterface use the classic arrays the scene reads.
	// ponytail: only the final layer is written; if the beaches are ever painted through edit layers, write
	// with the edit-layer guid and run the merge instead.
	int32 LayeredComponents = 0;
	if (ULandscapeInfo* Info = NewLandscape->GetLandscapeInfo())
	{
		FLandscapeEditDataInterface Edit(Info, FGuid(), false);
		for (const FLandscapeImportLayerInfo& L : MaterialLayers[FGuid()])
		{
			if (!L.LayerInfo || L.LayerData.Num() == 0)
			{
				continue;
			}
			if (!NewLandscape->HasTargetLayer(L.LayerInfo->GetLayerName()))
			{
				NewLandscape->AddTargetLayer(L.LayerInfo->GetLayerName(), FLandscapeTargetLayerSettings(L.LayerInfo));
			}
			Edit.SetAlphaData(L.LayerInfo, 0, 0, QuadsX, QuadsY, L.LayerData.GetData(), 0,
				ELandscapeLayerPaintingRestriction::None);
		}
		// The weightmap textures need their usage entries, or the landscape asserts on load (FindChecked in
		// the usage map). InitializeLayersWeightmapUsage with no layer fills them from the final arrays.
		for (UActorComponent* C : NewLandscape->GetComponents())
		{
			if (ULandscapeComponent* LC = Cast<ULandscapeComponent>(C))
			{
				if (LC->GetWeightmapLayerAllocations().Num() > 0)
				{
					LC->InitializeLayersWeightmapUsage(FGuid());
					++LayeredComponents;
				}
			}
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("WL beach layers: no landscape info"));
	}
	Landscape = NewLandscape;
	UE_LOG(LogTemp, Display, TEXT("WL beach layers: %d components carry the weights"), LayeredComponents);
	UE_LOG(LogTemp, Display, TEXT("WL landscape %d x %d quads, z %.0f..%.0f m, scale z %.1f"), QuadsX, QuadsY, MinZ / 100.f, MaxZ / 100.f, ScaleZ);
#endif
}

FBox2D AWLRoad::LandscapeBounds() const
{
	FBox2D Bounds(ForceInit);
	// 104.4: a network's ground covers every road, not only the first edge
	const TArray<FVector>& Points = bNetworkMode && !RoadGrid.IsEmpty() ? RoadGrid.Points : Samples;
	for (const FVector& S : Points)
	{
		Bounds += FVector2D(S);
	}
	return Bounds.ExpandBy(TerrainMarginM * 100.f);
}

float AWLRoad::LandscapeCornerHeight(int32 Vx, int32 Vy, const FBox2D& Bounds) const
{
	const float Quad = LandscapeQuadM * 100.f;
	// the key packs two 14-bit grid coordinates; outside that range (negative or beyond 16384 cells) ask the
	// terrain directly rather than cache a wrong answer
	if (!HeightVertexCache || uint32(Vx) >= (1u << 14) || uint32(Vy) >= (1u << 14))
	{
		return TerrainHeight(Bounds.Min + FVector2D(Vx * Quad, Vy * Quad));
	}
	const uint64 Id = (uint64(uint32(Vx)) << 14) | uint64(uint32(Vy));
	const uint32 KeyHi = uint32(Id) + 1u; // 0 is an empty slot
	const uint32 Hash = (uint32(Vx) * 73856093u) ^ (uint32(Vy) * 19349663u);
	std::atomic<uint64_t>& Slot = HeightVertexCache[Hash & ((1u << 22) - 1u)];
	const uint64_t Old = Slot.load(std::memory_order_relaxed);
	union { uint32 U; float F; } Conv;
	if (uint32(Old >> 32) == KeyHi)
	{
		Conv.U = uint32(Old);
		return Conv.F;
	}
	Conv.F = TerrainHeight(Bounds.Min + FVector2D(Vx * Quad, Vy * Quad));
	Slot.store((uint64(KeyHi) << 32) | uint64(Conv.U), std::memory_order_relaxed);
	return Conv.F;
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
	FLandscapeCell* Cell = nullptr;
	if (NumCells == 1)
	{
		Cell = &Cells[0];
	}
	else
	{
		// 106.18: direct-mapped, NumCells a power of two. The linear scan over the cells ended in slot 0 on
		// every miss once the slots were filled, so the cache thrashed along the road
		const uint32 Hash = (uint32(Key.X) * 73856093u) ^ (uint32(Key.Y) * 19349663u);
		Cell = &Cells[Hash & uint32(NumCells - 1)];
	}
	if (Cell->Key != Key)
	{
		Cell->Key = Key;
		Cell->Loaded = 0;
	}
	const float U = FMath::Clamp(Grid.X - Key.X, 0.f, 1.f);
	const float V = FMath::Clamp(Grid.Y - Key.Y, 0.f, 1.f);
	// 106.18: the quad's split diagonal runs (0,0)-(1,1); a probe on the U >= V side never reads corner 2
	// and one on the other side never reads corner 1, so each corner is computed only when first needed
	const uint8 Need = U >= V ? uint8((1 << 0) | (1 << 1) | (1 << 3)) : uint8((1 << 0) | (1 << 2) | (1 << 3));
	if ((Cell->Loaded & Need) != Need)
	{
		static const FVector2D Offsets[4] = { FVector2D(0.f, 0.f), FVector2D(1.f, 0.f), FVector2D(0.f, 1.f), FVector2D(1.f, 1.f) };
		const FVector2D Corner = Bounds.Min + FVector2D(Key.X * Quad, Key.Y * Quad);
		for (int32 I = 0; I < 4; ++I)
		{
			const uint8 Bit = uint8(1 << I);
			if ((Need & Bit) && !(Cell->Loaded & Bit))
			{
				Cell->Corners[I] = HeightVertexCache
					? LandscapeCornerHeight(Key.X + int32(Offsets[I].X), Key.Y + int32(Offsets[I].Y), Bounds)
					: TerrainHeight(Corner + Offsets[I] * Quad);
				Cell->Loaded |= Bit;
			}
		}
	}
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

// 106.18: the road wear (worn tracks, the paver's joint, asphalt patches, sealed cracks) exists from detail
// level High on. It was a block of Build(); now it can be added and removed on a detail change without
// rebuilding the road. Tracks and patches use the road material, the cracks one ISM
void AWLRoad::AddRoadWear()
{
	if (bStation)
	{
		return; // 124: steel grating has no worn asphalt
	}
	const float Length = Spline->GetSplineLength();
	const float End = GeometryEndCm(Length);
	auto SidePoint = [this](float D, float Side, float LateralM)
	{
		return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Side * LateralM * 100.f;
	};
	TSet<USceneComponent*> Before;
	{
		TInlineComponentArray<USceneComponent*> Old(this);
		Before.Reserve(Old.Num());
		for (USceneComponent* Comp : Old)
		{
			Before.Add(Comp);
		}
	}
	if (!UsesLinedRoad()) // 125.1: that material has its own wheel tracks
	{
		UMaterialInterface* Worn = TintedRoadMaterial(0.48f);
		AddRibbon(0.7f, 0.02f, 0.004f, Worn, 40.f, false, RoadWidthM * 0.22f);
		AddRibbon(0.7f, 0.02f, 0.004f, Worn, 40.f, false, -RoadWidthM * 0.22f);
	}
	// 91.3: the paver's joint, a thin darker seam 45 cm beside the centre line where two passes of the
	// asphalt meet. 8 mm proud and in 20 m pieces like the asphalt ribbon: in 40 m pieces at 5 mm it sank
	// under the road on every crest, where the longer chord bends differently. 6 cm at tint 0.18
	AddRibbon(0.06f, 0.02f, 0.008f, TintedRoadMaterial(0.18f), 20.f, false, 0.45f);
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
				WLPhysics::ESurface::Asphalt, D / Length) != WLPhysics::ESurface::Asphalt || InStreetZone(D))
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
		const float HalfCm = RoadWidthM * 50.f - 60.f; // 112.1: inside the edge line, both lie 1 cm above the asphalt
		TArray<FTransform> Strips;
		// 125.1: on every road of a network, each with its own random numbers; the lap keeps its cracks
		for (int32 b = -1; b < (bNetworkMode ? BranchSplines.Num() : 0); ++b)
		{
			if (IsSandEdge(b + 1) || (b >= 0 && !BranchSplines[b]))
			{
				continue;
			}
			const USplineComponent* Path = b < 0 ? Spline.Get() : BranchSplines[b].Get();
			const float PathEnd = b < 0 ? End : Path->GetSplineLength();
			FRandomStream Rng(Seed * 211 + 31 + (b + 1) * 7919);
			for (float D = Rng.FRandRange(500.f, 2000.f); D < PathEnd; D += Rng.FRandRange(1200.f, 4000.f))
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
					if (FMath::Abs(At.Y) > HalfCm || LinkD < 0.f || LinkD >= PathEnd || (b < 0 ? IsInBridge(LinkD) : OnBridgeDeck(b + 1, LinkD))
						|| WLSoftGround::SurfaceAt(MapName, WLPhysics::ESurface::Asphalt, LinkD / Length) != WLPhysics::ESurface::Asphalt || InStreetZone(LinkD))
					{
						break;
					}
					// Each link takes the road frame at its own distance: one frame for the whole chain drifted off
					// the road in hairpins (x²/2R) and floated over crests or sank into dips.
					// 4 mm thick, top 1 cm above the asphalt: over the worn tracks (4 mm), level with the paint, under
					// the patches (2 cm). Lower, the strips vanished in the depth precision of the road ribbon.
					const FQuat Frame = Path->GetQuaternionAtDistanceAlongSpline(LinkD, ESplineCoordinateSpace::Local);
					const FVector Center = Path->GetLocationAtDistanceAlongSpline(LinkD, ESplineCoordinateSpace::Local);
					Strips.Add(FTransform(Frame * FQuat(FVector::UpVector, FMath::DegreesToRadians(Heading)),
						Center + Frame.RotateVector(FVector(0.f, Mid.Y, 0.8f)), FVector(LinkCm / 100.f, WidthM, 0.004f)));
				}
			}
		}
		Cracks->AddInstances(Strips, false);
		UE_LOG(LogTemp, Display, TEXT("WL road wear: %d sealed crack link(s)"), Strips.Num());
	}
	{
		TInlineComponentArray<USceneComponent*> Now(this);
		for (USceneComponent* Comp : Now)
		{
			if (!Before.Contains(Comp))
			{
				WearComponents.Add(Comp);
			}
		}
	}
}

void AWLRoad::Scatter(bool bGroundOnly)
{
	// 106.18: bGroundOnly rebuilds only the ground cover layers: that is all the detail level changes (density
	// and view distance), the buildings and trees keep their components. A full scatter records the walls
	// again; the ground-only pass leaves them and the structures alone
	// 106.18: the scatter runs its jobs on all cores; the grid vertex heights of the 4 m landscape are
	// shared through a lock-free direct-mapped cache (4M slots, 32 MB), so a vertex is asked of
	// TerrainHeight once for all layers instead of once per job. The terrain does not change between two
	// scatters of the same build, so the ground-only pass reuses the filled cache
	if (!HeightVertexCache)
	{
		HeightVertexCache = MakeUnique<std::atomic<uint64_t>[]>(1u << 22);
		bGroundOnly = false; // without a cache there is nothing to rebuild from: do the full pass
	}
	if (!bGroundOnly)
	{
		// Build() runs again on every rebuild (BeginPlay, detail change, liveliness change): the recorded walls must not pile up
		BuildingWalls.Reset();
		GroundScatterComponents.Reset();
		HouseSpots.Reset();
		for (uint32 I = 0; I < (1u << 22); ++I)
		{
			HeightVertexCache[I].store(0, std::memory_order_relaxed);
		}
	}
	// Separate because the cull distance applies per component: a mesh that occurs in both kinds of
	// layers must not be shortened as a whole to ground cover view distance.
	TMap<UStaticMesh*, TArray<FTransform>> Instances;
	TMap<UStaticMesh*, TArray<FTransform>> GroundInstances;
	TMap<UStaticMesh*, UMaterialInterface*> LayerMaterial; // 23.4: what to put on the instances of that mesh
	const int32 Detail = WLDetail::Get();
	const int32 Life = WLLife::Get();
	const FBox2D TerrainB = LandscapeBounds(); // 81.1: the grid of the bake, once for all probes below
	// 106.18: the layers, paths and zones of the scatter are independent passes along the road. Each one
	// runs on its own in a worker with its own 64k cell cache of the 4 m landscape grid, and the results are
	// merged in job order, so the layout is exactly the sequential one
	struct FScatterOut
	{
		TMap<UStaticMesh*, TArray<FTransform>> Instances;
		TMap<UStaticMesh*, TArray<FTransform>> GroundInstances;
		TMap<UStaticMesh*, UMaterialInterface*> LayerMaterial;
		TArray<FWLBuildingWall> Walls;
		TArray<FOverhang> Overhangs; // 119.2
		TArray<FLandscapeCell> Cells;
	};
	struct FScatterJob
	{
		USplineComponent* Path;
		int32 Branch;
		const FWLScatterLayer* Layer;
		int32 LayerIndex;
		const FWLRoadsideZone* Zone;
		float Density;
	};
	TArray<FScatterJob> Jobs;
	std::atomic<int32> LeftOut{ 0 }; // 125.4

	// 105.10: the outline box of the sand islands, so the polygon test runs only near them
	FBox2D SandBox(ForceInit);
	for (const FWLNetworkLandDef& Land : NetworkData.Land)
	{
		for (const FVector2D& Point : Land.Points)
		{
			if (Land.bSand)
			{
				SandBox += Point * 100.f;
			}
		}
	}
	// One pass along one road: the lap (Branch = INDEX_NONE) or a side path. With bScatterBranches the side
	// paths get their own trees and houses, so a place loop does not lie bare in the fields.
	auto ScatterAlong = [&](USplineComponent* Path, int32 Branch, const FWLScatterLayer& Layer, int32 LayerIndex, float Density,
		const FWLRoadsideZone* Zone, FScatterOut& Out)
	{
		FLandscapeCell* const Cells = Out.Cells.GetData();
		const int32 NumCells = Out.Cells.Num();
		const bool bMain = Branch == INDEX_NONE;
		const float Length = Path->GetSplineLength();
		// 60.2: on an out and back course the way back lies on the way out, so decorating it would put every
		// tree and house twice on the same spot — twice the instances for the same look
		const float End = bMain ? GeometryEndCm(Length) : Length;
		// 119.2: the lap is as wide as the road; with forest trails it was measured with their 4 m, and every piece whose
		// reach touched the real asphalt was dropped afterwards: no crown ever stood at the edge
		const float Width = bBranchTrail && !bMain ? TrailWidthM : RoadWidthM;
		// 71.5: the zone's marks and the length of its fade at both ends; a zone shorter than two fades clamps
		// the fade so a ramp never runs past the mark it belongs to
		const float ZoneStart = Zone ? Zone->StartFraction * Length : 0.f;
		const float ZoneEnd = Zone ? Zone->EndFraction * Length : 0.f;
		const float Fade = Zone ? FMath::Min(Zone->FadeFraction * Length, 0.5f * (ZoneEnd - ZoneStart)) : 0.f;
		TArray<FVector2D, TInlineAllocator<4>> Owned; // 125.4: stretches of this road that belong to another zone (bOwnsRoadside), cm
		for (const FWLRoadsideZone& Other : RoadsideZones)
		{
			if (Other.bOwnsRoadside && &Other != Zone && bNetworkMode && NetworkEdgeIds.IndexOfByKey(Other.Edge) == Branch + 1)
			{
				Owned.Add(FVector2D(Other.StartFraction, Other.EndFraction) * Length);
			}
		}
		// Each side path gets its own stream, so the places do not repeat the same tree pattern
		FRandomStream Rng(Seed * 7919 + LayerIndex + (bMain ? 0 : 1000003 * (Branch + 1)));
		// 79.4: a row of aligned buildings is spaced by the largest piece of the layer, not by the piece just
		// placed: the step only applies to the next one, so a small house was followed by a large one standing
		// inside it. The 7-to-11 scale of the cube facades rarely showed it, the real houses of the villages did
		float AlignedGap = 0.f;
		if (Layer.bAlignToRoad && !Layer.bAlongRoad && !Layer.bRun && !Layer.bClosedRow)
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
			if (Layer.bLeftOnly && Side > 0.f)
			{
				continue; // 117.3
			}
			// 105.11: promenade furniture only on the walk's side (SeaSideOf, the same test as AddNetworkPromenades);
			// on the lawn opposite the tables and planters read as dark crates
			if (Layer.bSeaSide && bNetworkMode && Side != SeaSideOf(Path))
			{
				continue;
			}
			float Step = 0.f;
			// 113.2: closed row: where the free stretch begins and ends, which mesh stands there next. A house that does
			// not fit (any `continue` below) leaves RowEdge alone, the next mesh is tried there; after all of them the
			// row moves on by 2 m. So the smallest gap the houses of the layer allow remains at a side street
			const float RowEnd = FMath::Min(End, Layer.EndFraction * Length);
			float RowEdge = Layer.StartFraction * Length, RowNext = 0.f, RowScale = 1.f;
			int32 RowPick = 0, RowTry = 0;
			UStaticMesh* RowLast = nullptr;
			auto FrontAt = [&](float At) // the nominal front line of the row
			{
				return FVector2D(Path->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local)
					+ Path->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local)
					* Side * (Width * 50.f + Layer.MinOffsetM * 100.f));
			};
			for (float D = Layer.bClosedRow ? RowEdge : Rng.FRandRange(0.f, Layer.SpacingM * 100.f); D < End; D += Step)
			{
				// 78.1: a run of fence panels or barriers is laid piece by piece, so its step is fixed — the
				// liveliness factor and the 0.5-1.5 jitter would open gaps or overlap the pieces
				Step = Layer.bRun ? Layer.SpacingM * 100.f
					: Layer.SpacingM * 100.f * Rng.FRandRange(0.5f, 1.5f) / Density;
				UStaticMesh* Mesh = nullptr;
				if (Layer.bClosedRow)
				{
					Step = 0.f; // RowEdge carries the row, not D
					if (RowTry == Layer.Meshes.Num())
					{
						RowTry = 0;
						RowEdge += 200.f;
					}
					if (RowEdge >= RowEnd)
					{
						break;
					}
					if (RowTry == 0)
					{
						RowPick = Rng.RandRange(0, Layer.Meshes.Num() - 1);
						RowPick += Layer.Meshes[RowPick] == RowLast ? 1 : 0; // no twin next door
					}
					Mesh = Layer.Meshes[(RowPick + RowTry++) % Layer.Meshes.Num()];
					if (!Mesh)
					{
						continue;
					}
					// ponytail: the pivot lies in the middle of the front (make_city_buildings.py centres its blocks)
					RowScale = Rng.FRandRange(Layer.MinScale, Layer.MaxScale);
					const float HalfCm = Mesh->GetBounds().BoxExtent.X * RowScale;
					D = WLHouseRow::Ahead(FrontAt, RowEdge, HalfCm);
					RowNext = WLHouseRow::Ahead(FrontAt, D, FMath::Max(HalfCm + Layer.RowGapM * 100.f, 100.f));
					if (WLHouseRow::Ahead(FrontAt, D, HalfCm) > RowEnd || (bMain && (IsInTunnel(RowEdge) || IsInTunnel(RowNext))))
					{
						continue;
					}
				}
				else
				{
					Mesh = Layer.Meshes[Rng.RandRange(0, Layer.Meshes.Num() - 1)];
				}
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
				const float Scale = Layer.bClosedRow ? RowScale : Rng.FRandRange(Layer.MinScale, Layer.MaxScale);
				const float ScaleZ = Scale * Rng.FRandRange(Layer.HeightStretch.X, Layer.HeightStretch.Y);
				const FBoxSphereBounds Bounds = Mesh->GetBounds();
				const float Trunk = WLCanopy::TrunkCm(Scale); // 119.2: with bOverhang the crown may reach anywhere
				const float HalfSize = Layer.bOverhang ? Trunk : FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y) * Scale;
				// Overhang including pivot offset: a mesh with a shifted origin would otherwise protrude into the road.
				// 78.1: a piece that lies along the road reaches towards it with its depth only, its length runs
				// along the kerb — measuring the length too would push cars and fence panels a metre extra out
				// 121.4: a house with its pivot off its middle: only the part in front of the pivot counts. FrontYawDeg is 0 or 180
				const bool bFootprint = bHousesKeepOut && Layer.bClosedRow;
				const float FrontSign = FMath::Abs(Layer.FrontYawDeg) > 90.f ? -1.f : 1.f;
				const float Depth = bFootprint ? Bounds.BoxExtent.Y + FrontSign * Bounds.Origin.Y : FMath::Abs(Bounds.Origin.Y) + Bounds.BoxExtent.Y;
				const float FullReach = (Layer.bAlongRoad || Layer.bClosedRow ? Depth
					: FMath::Max(FMath::Abs(Bounds.Origin.X) + Bounds.BoxExtent.X, Depth)) * Scale;
				const float Reach = Layer.bOverhang ? Trunk : FullReach;
				if (AlignedGap > 0.f)
				{
					Step = FMath::Max(Step, AlignedGap); // buildings not inside each other
				}
				// Ground cover gets 1 m clearance to the asphalt, otherwise fronds hang over the roadway
				const float Clearance = Layer.bGroundCover ? 100.f : 0.f;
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
				// 119.2: no crown at the portals, the gates and the stream bridge, and none whose leaves hang too low
				if (Layer.bOverhang && (!WLCanopy::ClearsRoad(ScaleZ) || (bMain && (IsInTunnel(D - 1500.f) || IsInTunnel(D)
					|| IsInTunnel(D + 1500.f) || NearGate(D, 2500.f) || IsInBridge(D, 2500.f)))))
				{
					continue;
				}

				FVector Location = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
					+ Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Offset * Side;
				FHouseSpot House;
				if (bFootprint)
				{
					// The middle of the house, not its pivot, stands at its place in the row
					const FQuat Turn(FRotator(0.f, Path->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw
						+ (Side > 0.f ? 180.f : 0.f) + Layer.FrontYawDeg, 0.f));
					Location -= Turn.RotateVector(FVector(Bounds.Origin.X * Scale, 0.f, 0.f));
					House.Axis = FVector2D(Turn.GetAxisX());
					House.Middle = FVector2D(Location + Turn.RotateVector(FVector(Bounds.Origin.X, Bounds.Origin.Y, 0.f) * Scale));
					House.Half = FVector2D(Bounds.BoxExtent.X, Bounds.BoxExtent.Y) * Scale;
					if (HouseSpots.ContainsByPredicate([&](const FHouseSpot& Other)
						{ return WLHouseRow::Overlap(House.Middle, House.Axis, House.Half + 50.f, Other.Middle, Other.Axis, Other.Half); }))
					{
						continue;
					}
				}
				else if (!HouseSpots.IsEmpty() && NearHouse(FVector2D(Location), FMath::Min(Reach, 150.f)))
				{
					continue;
				}
				// 121.2: no tree, shrub or grass on ploughed soil or in a crop; fences and rows of trees stand where they are put
				if (bFields && !Layer.bClosedRow && !Layer.bRun && OnField(FVector2D(Location)))
				{
					continue;
				}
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
				// 118.2: sea side layers of a lap, and the views over the water; no random value is drawn before the skip
				const bool bClearView = bMain && bTall && !Layer.bSeaSide && WLInSections(ViewSections, D / Length);
				if (!bNetworkMode && !CoastX.IsEmpty() && (Layer.bSeaSide || bClearView)
					&& IsSeaward(Location, Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)) != Layer.bSeaSide)
				{
					continue;
				}
				// 119.2: the views of a lap without a coast, on its right side; no random value is drawn before the skip
				if (bMain && bTall && Side > 0.f && !bNetworkMode && CoastX.IsEmpty() && WLInSections(ViewSections, D / Length)
					&& (ViewDepthM <= 0.f || Offset < ViewDepthM * 100.f))
				{
					continue;
				}
				const float CentreRoadCm = FindNearest(FVector2D(Location)).Distance; // 76.3: the corner test below reuses it
				const FVector2D RowOut = !Layer.bClosedRow ? FVector2D::ZeroVector
					: FVector2D(Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)).GetSafeNormal() * Side;
				if (IsInCrossing(Location, Reach + Clearance) || CentreRoadCm < RoadWidthM * 50.f + Reach + Clearance
					|| KeepOut.ContainsByPredicate([&](const FVector& K)
						{
							if (Layer.bClosedRow) // 113.2: the footprint itself, not a circle round it
							{
								const FVector2D Rel = FVector2D(K) - (bFootprint ? House.Middle : FVector2D(Location));
								return WLHouseRow::Blocked(FVector2D(FVector2D::CrossProduct(Rel, RowOut), -FVector2D::DotProduct(Rel, RowOut)),
									K.Z, FVector2D(Bounds.BoxExtent.X, Bounds.BoxExtent.Y) * Scale);
							}
							return FVector2D::Distance(FVector2D(Location), FVector2D(K)) < K.Z + (Layer.KeepOutM > 0.f ? Layer.KeepOutM * 100.f : Layer.bOverhang ? Trunk + 150.f : Reach);
						})
					|| (SoftKeepOut.ContainsByPredicate([&](const FVector& K) { return FVector2D::Distance(FVector2D(Location), FVector2D(K)) < K.Z + FullReach; })
						&& (!Layer.bGroundCover || bTall)))
				{
					continue;
				}
				// 105.10: sand layers (the palm forest) only on a sand island, every other layer off it. Like the sea
				// test it comes before the yaw is drawn; a world without a sand island skips it entirely
				const bool bOnSandLand = SandBox.bIsValid && SandBox.IsInside(FVector2D(Location))
					&& WLSandGroundAt(NetworkData.Land, FVector2D(Location));
				if (bOnSandLand != Layer.bOnSand)
				{
					continue;
				}
				// 73.2: the sea test comes before the yaw is drawn, so the random sequence of a world with a
				// coast stays exactly as it was before the probe below changed
				const float CentreZ = TerrainHeight(FVector2D(Location));
				// nothing into the sea or onto the beach: sand up to SnowStartM 1.5 m in MI_Ground_Desert's coast
				// worlds; 105.4: MI_Ground_Coast paints sand up to 2.1 m, so the network coast stops there
				// 118.2: the sea side layer of a lap lies on the beach itself (floes pushed ashore)
				const float SandTopCm = !LandField.IsEmpty() ? 210.f : Layer.bSeaSide ? 20.f : 150.f;
				if ((!CoastX.IsEmpty() || !LandField.IsEmpty()) && CentreZ < SandTopCm
					&& (Layer.SandLimitM <= 0.f || Rng.FRand() * (SandTopCm - Layer.SandLimitM * 100.f) >= CentreZ - Layer.SandLimitM * 100.f)) // 125.4
				{
					continue;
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
				// 113.2: a house of a closed row turns its front (+Y) to the road
				// 119.2: a crown over the road turns its wide side to it
				const float Yaw = Layer.bAlongRoad ? RoadYaw + Layer.FrontYawDeg
					: Layer.bOverhang ? RoadYaw - 90.f * Side - WLCanopy::LeanYaw(Bounds.Origin) + Rng.FRandRange(-50.f, 50.f)
					: Layer.bClosedRow ? RoadYaw + (Side > 0.f ? 180.f : 0.f) + Layer.FrontYawDeg
					: Layer.bAlignToRoad ? RoadYaw + 90.f * Rng.RandRange(0, 3) : Rng.FRandRange(0.f, 360.f);
				// 125.4: after the last draw of the piece, so all others keep their places
				if (Offset < Width * 50.f + 10000.f && Owned.ContainsByPredicate([D](const FVector2D& Part) { return D > Part.X && D < Part.Y; }))
				{
					++LeftOut;
					continue;
				}
				// On a slope, place at the lowest point under the object so that nothing floats. 73.2: the
				// corners of the turned footprint are probed, pivot included — a square around the centre misses
				// the downhill end of a 12 m wall, which then hangs over the slope
				const float Turn = FMath::DegreesToRadians(Yaw);
				const float CosTurn = FMath::Cos(Turn), SinTurn = FMath::Sin(Turn);
				const FVector2D Pivot = Layer.bOverhang ? FVector2D::ZeroVector : FVector2D(Bounds.Origin.X * Scale, Bounds.Origin.Y * Scale);
				const FVector2D Half = Layer.bOverhang ? FVector2D(Trunk, Trunk) : FVector2D(Bounds.BoxExtent.X * Scale, Bounds.BoxExtent.Y * Scale);
				// 81.1: placed on the surface the baked landscape really has, not on TerrainHeight: the
				// landscape is a 4 m grid interpolated over its quads, and beside a cliff that lies metres
				// below the analytic height, so the piece would hang in the air
				const FVector2D Place(Location.X, Location.Y);
				// 81.1: the five probes of one piece land in one or two cells of the 4 m grid; the scratch
				// keeps their corner heights, so a cell is read once instead of once per probe
				float GroundZ = LandscapeHeight(Place, TerrainB, Cells, NumCells);
				// 76.3: the test above measures the centre with the larger half side, but a turned piece reaches
				// further with its corner, and on the inside of a bend the road curves towards it — a boulder lay
				// over the edge line of the Sella at km 18.76. Only a piece whose turned corner can reach the
				// asphalt pays for the four extra lookups; skipping it after the yaw keeps the random sequence
				// 113.2: a house of a closed row keeps its corners off the sidewalk as well (4 m), also off that of a side road
				const float RoadHalf = RoadWidthM * 50.f + (!Layer.bClosedRow ? 0.f : bSidewalks || !bHousesKeepOut ? 400.f : 100.f);
				const bool bProbeCorners = CentreRoadCm < RoadHalf + Pivot.Size() + Half.Size();
				bool bOnRoad = false;
				for (const FVector2D& Corner : { FVector2D(Half.X, Half.Y), FVector2D(-Half.X, Half.Y), FVector2D(Half.X, -Half.Y), FVector2D(-Half.X, -Half.Y) })
				{
					const FVector2D CornerOff = Pivot + Corner;
					const FVector2D Turned(CornerOff.X * CosTurn - CornerOff.Y * SinTurn, CornerOff.X * SinTurn + CornerOff.Y * CosTurn);
					GroundZ = FMath::Min(GroundZ, LandscapeHeight(Place + Turned, TerrainB, Cells, NumCells));
					bOnRoad = bOnRoad || (bProbeCorners && FindNearest(Place + Turned).Distance < RoadHalf)
						|| (Layer.bClosedRow && !bNetworkMode && OnBranchRoad(FVector(Place + Turned, Location.Z), RoadHalf));
				}
				// 107.4: FindNearest knows the lap alone, and NearBranch measures the path being dressed only at its
				// 10 m samples and without the size of the piece, so shrubs stood on the asphalt of the village side
				// routes. A network needs no second look: there FindNearest answers for every road
				if (bOnRoad || (!bNetworkMode && OnBranchRoad(Location, Width * 50.f + Reach + Clearance)))
				{
					continue;
				}
				Location.Z = GroundZ - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * ScaleZ - 5.f; // bottom edge on the ground
				if (bMain && bSidewalks && Offset < (RoadWidthM * 0.5f + 2.3f) * 100.f)
				{
					Location.Z += 11.f + GroundBelowRoadCm; // stands on the slabs (11 cm above the asphalt)
				}
				else if (bMain && bCanal && Side > 0.f && Offset < (RiverOffsetM - RiverWidthM * 0.5f + 2.f) * 100.f
					&& D >= RiverStartFraction * Length && D <= RiverEndFraction * Length)
				{
					// 117.3: on the quay slabs (AddCanal), whatever the 5 m grid of the landscape does at the bank
					Location.Z = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Z + 11.f
						- (Bounds.Origin.Z - Bounds.BoxExtent.Z) * ScaleZ;
				}
				float Pitch = 0.f;
				if (Layer.bFollowSlope) // 118.2
				{
					const FVector2D Ahead = FVector2D(CosTurn, SinTurn) * Half.X;
					const float Front = LandscapeHeight(Place + Ahead, TerrainB, Cells, NumCells);
					const float Back = LandscapeHeight(Place - Ahead, TerrainB, Cells, NumCells);
					Pitch = FMath::RadiansToDegrees(FMath::Atan2(Front - Back, 2.f * Half.X));
					Location.Z = 0.5f * (Front + Back);
				}

				(Layer.bGroundCover ? Out.GroundInstances : Out.Instances).FindOrAdd(Mesh)
					.Add(FTransform(FRotator(Pitch, Yaw, 0.f), Location, FVector(Scale, Scale, ScaleZ)));
				if (Layer.bOverhang && bMain)
				{
					Out.Overhangs.Add({ Location, FVector2D(Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
						.GetSafeNormal2D()) * -Side, Scale, D / Length }); // 119.2: for the lianas
				}
				if (Layer.bClosedRow) // 113.2: it stands, the next one begins at its end
				{
					if (bFootprint)
					{
						HouseSpots.Add(House); // these jobs run one after the other
					}
					RowEdge = RowNext;
					RowTry = 0;
					RowLast = Mesh;
				}
				// 95.3: remember the face that looks at the street, so the wall boards can hang on
				// the wall the scatter really built (a fixed offset cannot meet fronts that stand 13–20.5 m out)
				// Aligned layers are the house rows; a tree can be 10 m tall and reach 6 m out as well, but it is
				// scattered with a random yaw and has no wall to hang a board on
				// 117.3: in Neon only the closed rows and the towers along the canal: the other towers stand behind a podium
				if (bMain && (bRaceCourse || (bNeonWorld && (Layer.bClosedRow || Layer.bLeftOnly))) && Layer.bAlignToRoad && !Layer.bGroundCover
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
					// 113.2: a closed row is always the front row, the boulevard's stands 21 m out
					// 113.3: no board on a narrow front with shops or a fire escape: 5.5 m of board would hang in its landings
					const bool bNarrow = Layer.WallInsetM > 0.f && Bounds.BoxExtent.X * Scale < 700.f;
					if (!bNarrow && (Layer.bClosedRow || Offset - FaceHalf * Scale <= 2000.f))
					{
						FWLBuildingWall& Wall = Out.Walls.AddDefaulted_GetRef();
						Wall.Face = Location - Right * Side * (FaceHalf - Layer.WallInsetM * 100.f) * Scale;
						// 113.4: from the ground up. The towers have their pivot half way up: their boards hung at 35 to 100 m
						Wall.Face.Z += (Bounds.Origin.Z - Bounds.BoxExtent.Z) * ScaleZ;
						Wall.RoadYaw = RoadYaw;
						Wall.NormalYaw = NormalYaw;
					}
				}
				if (Layer.Material)
				{
					Out.LayerMaterial.FindOrAdd(Mesh) = Layer.Material;
				}
			}
		}
	};

	// 118.0: -wlskiplayers=0,1 leaves out these scatter layers of the map (by index), to measure what each one costs
	static const TSet<int32> SkippedLayers = []
	{
		FString List;
		FParse::Value(FCommandLine::Get(), TEXT("wlskiplayers="), List, false); // false: the commas belong to the value
		TArray<FString> Parts;
		List.ParseIntoArray(Parts, TEXT(","));
		TSet<int32> Out;
		for (const FString& Part : Parts)
		{
			Out.Add(FCString::Atoi(*Part));
		}
		if (!Out.IsEmpty())
		{
			UE_LOG(LogTemp, Display, TEXT("WL Dev: scatter layers left out: %s"), *List);
		}
		return Out;
	}();
	for (int32 LayerIndex = 0; LayerIndex < ScatterLayers.Num(); ++LayerIndex)
	{
		const FWLScatterLayer& Layer = ScatterLayers[LayerIndex];
		if (Layer.Meshes.IsEmpty() || Layer.SpacingM <= 0.f || SkippedLayers.Contains(LayerIndex))
		{
			continue;
		}
		// 23.5: liveliness thins or thickens the decor; buildings keep their spacing (street fronts stay closed)
		if (bGroundOnly && !Layer.bGroundCover)
		{
			continue;
		}
		const float Density = (Layer.bGroundCover ? WLDetail::GroundCoverDensity(Detail) * GroundCoverDensityScale : 1.f)
			* (Layer.bAlignToRoad ? 1.f : WLLife::Factor(Life));
		if (Layer.OnlyBranch >= 0) // 121.4
		{
			if (BranchSplines.IsValidIndex(Layer.OnlyBranch))
			{
				Jobs.Add({ BranchSplines[Layer.OnlyBranch], Layer.OnlyBranch, &Layer, LayerIndex, nullptr, Density });
			}
			continue;
		}
		if (!Layer.bBranchOnly) // 117.3
		{
			Jobs.Add({ Spline, INDEX_NONE, &Layer, LayerIndex, nullptr, Density });
		}
		if (bScatterBranches && Layer.bBranches)
		{
			for (int32 b = 0; b < BranchSplines.Num(); ++b)
			{
				Jobs.Add({ BranchSplines[b], b, &Layer, LayerIndex, nullptr, Density });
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
		// 104.13: a network zone names its data edge; without one it decorates the lap as before
		USplineComponent* ZonePath = Spline;
		int32 ZoneBranch = INDEX_NONE;
		if (bNetworkMode && !Zone.Edge.IsEmpty())
		{
			const int32 EdgeIndex = NetworkEdgeIds.IndexOfByKey(Zone.Edge);
			if (EdgeIndex < 0 || EdgeIndex > BranchSplines.Num())
			{
				UE_LOG(LogTemp, Warning, TEXT("WL scatter: zone on unknown edge %s"), *Zone.Edge);
				continue;
			}
			ZonePath = EdgeIndex == 0 ? Spline.Get() : BranchSplines[EdgeIndex - 1].Get();
			ZoneBranch = EdgeIndex == 0 ? INDEX_NONE : EdgeIndex - 1;
		}
		for (int32 LayerIndex = 0; LayerIndex < Zone.Layers.Num(); ++LayerIndex)
		{
			const FWLScatterLayer& Layer = Zone.Layers[LayerIndex];
			if (Layer.Meshes.IsEmpty() || Layer.SpacingM <= 0.f)
			{
				continue;
			}
			// Own stream per zone and layer: the same seed would put the trees of every zone on the same steps.
			// The counter advances for every layer, also in a ground-only pass, so the ground seeds stay the same
			const int32 ZoneSeed = ++SeedIndex;
			if (bGroundOnly && !Layer.bGroundCover)
			{
				continue;
			}
			const float Density = (Layer.bGroundCover ? WLDetail::GroundCoverDensity(Detail) * GroundCoverDensityScale : 1.f)
				* (Layer.bAlignToRoad ? 1.f : WLLife::Factor(Life));
			Jobs.Add({ ZonePath, ZoneBranch, &Layer, ZoneSeed, &Zone, Density });
		}
	}

	TArray<FScatterOut> Results;
	Results.SetNum(Jobs.Num());
	// 106.18: the task graph of the game has only four worker threads, so the jobs run on threads of their
	// own (WLParallelFor since 106.20: one worker per core, at most 16, the calling thread among them). The
	// jobs only read the road and place no UObjects, the components are made afterwards on the game thread
	const auto RunJob = [&](int32 JobIndex)
	{
		const FScatterJob& Job = Jobs[JobIndex];
		FScatterOut& Out = Results[JobIndex];
		Out.Cells.Init(FLandscapeCell(), 1 << 16);
		ScatterAlong(Job.Path, Job.Branch, *Job.Layer, Job.LayerIndex, Job.Density, Job.Zone, Out);
		Out.Cells.Empty(); // 64k cells are 1.8 MB per job; do not keep them until the merge
	};
	// 121.4: the rows of houses first and in turn: each reads the footprints of those before it, all other jobs read them all
	const auto IsRow = [&](int32 JobIndex) { return bHousesKeepOut && Jobs[JobIndex].Layer->bClosedRow; };
	int32 Rows = 0;
	for (int32 JobIndex = 0; JobIndex < Jobs.Num(); ++JobIndex)
	{
		if (IsRow(JobIndex))
		{
			RunJob(JobIndex);
			++Rows;
		}
	}
	if (Rows > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("WL houses: %d in %d rows"), HouseSpots.Num(), Rows);
	}
	WLParallelFor(Jobs.Num(), [&](int32 JobIndex)
	{
		if (!IsRow(JobIndex))
		{
			RunJob(JobIndex);
		}
	});
	if (LeftOut > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("WL scatter: %d pieces left out in towns"), LeftOut.load());
	}
	TArray<FOverhang> Overhangs; // 119.2
	for (FScatterOut& Out : Results)
	{
		for (TPair<UStaticMesh*, TArray<FTransform>>& Pair : Out.Instances)
		{
			Instances.FindOrAdd(Pair.Key).Append(MoveTemp(Pair.Value));
		}
		for (TPair<UStaticMesh*, TArray<FTransform>>& Pair : Out.GroundInstances)
		{
			GroundInstances.FindOrAdd(Pair.Key).Append(MoveTemp(Pair.Value));
		}
		for (const TPair<UStaticMesh*, UMaterialInterface*>& Pair : Out.LayerMaterial)
		{
			LayerMaterial.Add(Pair.Key, Pair.Value);
		}
		BuildingWalls.Append(MoveTemp(Out.Walls));
		Overhangs.Append(MoveTemp(Out.Overhangs));
		Out.Cells.Empty();
	}
	if (LianaMesh && !Overhangs.IsEmpty())
	{
		HangLianas(Overhangs, Instances.FindOrAdd(LianaMesh)); // 119.2
	}
	for (const TPair<TObjectPtr<UStaticMesh>, TObjectPtr<UMaterialInterface>>& Pair : StructureMaterials)
	{
		LayerMaterial.Add(Pair.Key, Pair.Value); // 119.2: wet rock
	}

	// 119.0: -wlhidescatter=<text>[,<text>] leaves out every mesh whose path contains one of the texts, the word "ground" all
	// ground cover: to measure what they cost
	static const TArray<FString> Hidden = []
	{
		FString List;
		TArray<FString> Parts;
		FParse::Value(FCommandLine::Get(), TEXT("wlhidescatter="), List, false); // false: the commas belong to the value
		List.ParseIntoArray(Parts, TEXT(","));
		if (!Parts.IsEmpty())
		{
			UE_LOG(LogTemp, Display, TEXT("WL Dev: scatter left out: %s"), *List);
		}
		return Parts;
	}();
	TMap<UStaticMesh*, float> LayerCull; // 125.4
	auto CollectCull = [&LayerCull](const FWLScatterLayer& Layer)
	{
		for (UStaticMesh* Mesh : Layer.Meshes)
		{
			if (Mesh && !Layer.bGroundCover)
			{
				const float* Before = LayerCull.Find(Mesh);
				LayerCull.Add(Mesh, FMath::Max(Before ? *Before : 0.f, Layer.CullM > 0.f ? Layer.CullM : 6000.f));
			}
		}
	};
	for (const FWLScatterLayer& Layer : ScatterLayers)
	{
		CollectCull(Layer);
	}
	for (const FWLRoadsideZone& Zone : RoadsideZones)
	{
		for (const FWLScatterLayer& Layer : Zone.Layers)
		{
			CollectCull(Layer);
		}
	}
	auto MakeComponents = [this, Detail, &LayerMaterial, &LayerCull](const TMap<UStaticMesh*, TArray<FTransform>>& Map, bool bGround, bool bLow = false)
	{
		for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Map)
		{
			if (Hidden.ContainsByPredicate([&](const FString& Text)
				{ return (bGround && Text == TEXT("ground")) || (Pair.Key && Pair.Key->GetPathName().Contains(Text)); }))
			{
				continue;
			}
			UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Pair.Key);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			if (UMaterialInterface* const* Material = LayerMaterial.Find(Pair.Key))
			{
				Comp->SetMaterial(0, *Material);
			}
			LightLamps(Comp, Pair.Value);
			const float CoverCullM = GroundCoverCullM > 0.f ? FMath::Min(WLDetail::GroundCoverCullM(Detail), GroundCoverCullM)
				: WLDetail::GroundCoverCullM(Detail);
			const float* OwnCullM = LayerCull.Find(Pair.Key);
			const float CullM = bGround ? CoverCullM : OwnCullM ? *OwnCullM : 6000.f; // 6 km for background mountains
			Comp->SetCullDistances(CullM * 50.f, CullM * 100.f);
			// 107.3: plants sway (M_Foliage) only near the camera, and their cached shadows stay as they are
			Comp->SetWorldPositionOffsetDisableDistance(4000);
			Comp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
			if (bGround && bCheapGroundCover) // 119.1
			{
				Comp->SetAffectDynamicIndirectLighting(false);
				Comp->SetAffectDistanceFieldLighting(false);
				Comp->SetCastShadow(!bLow);
			}
			Comp->SetupAttachment(RootComponent);
			Comp->RegisterComponent();
			if (bGround)
			{
				GroundScatterComponents.Add(Comp);
			}
			// Per-instance scale for the material, e.g. so that facade windows do not grow with it. Ground cover
			// (M_Foliage and its variants) reads no custom data: skipping the 3 million SetCustomData calls of
			// the ground cover pieces saves their instance-data marking during the load
			if (!bGround)
			{
				Comp->SetNumCustomDataFloats(3);
			}
			Comp->AddInstances(Pair.Value, false);
			if (!bGround)
			{
				for (int32 i = 0; i < Pair.Value.Num(); ++i)
				{
					const FVector S = Pair.Value[i].GetScale3D();
					Comp->SetCustomData(i, { float(S.X), float(S.Y), float(S.Z) });
				}
			}
		}
	};
	if (!bGroundOnly)
	{
		for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Structures)
		{
			Instances.FindOrAdd(Pair.Key).Append(Pair.Value);
		}
		MakeComponents(Instances, false);
		if (bPowerWires)
		{
			AddPowerWires(Instances); // 121.4
		}
	}
	if (bCheapGroundCover)
	{
		// 119.1: the low pieces in components of their own, without a shadow. The tall ones would seem to float without it
		TMap<UStaticMesh*, TArray<FTransform>> Low, Tall;
		for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : GroundInstances)
		{
			const float HeightCm = Pair.Key->GetBounds().BoxExtent.Z * 2.f;
			for (const FTransform& At : Pair.Value)
			{
				(HeightCm * At.GetScale3D().Z > 120.f ? Tall : Low).FindOrAdd(Pair.Key).Add(At);
			}
		}
		MakeComponents(Low, true, true);
		MakeComponents(Tall, true);
	}
	else
	{
		MakeComponents(GroundInstances, true);
	}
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
	if (bGroundOnly)
	{
		UE_LOG(LogTemp, Display, TEXT("WL decor ground: %d meshes, %d ground cover pieces"), GroundInstances.Num(), GroundCount);
	}
	else
	{
		UE_LOG(LogTemp, Display, TEXT("WL decor: %d meshes, %d instances, %d ground cover pieces"),
			Instances.Num() + GroundInstances.Num(), InstanceCount, GroundCount);
	}
}

// 106.18: a detail level change: the wear ribbons exist from level High, the ground cover changes its
// density and view distance. Everything else the scatter builds is independent of the level
void AWLRoad::RebuildDetail()
{
	if (!Spline)
	{
		return;
	}
	// The wear ribbons are hidden rather than destroyed: destroying its 20k spline mesh components took 3.8 s
	const bool bWantWear = WLDetail::Get() >= 2;
	if (bWantWear && WearComponents.IsEmpty())
	{
		AddRoadWear();
	}
	else if (!WearComponents.IsEmpty())
	{
		for (USceneComponent* Comp : WearComponents)
		{
			if (Comp)
			{
				Comp->SetVisibility(bWantWear);
			}
		}
	}
	for (UHierarchicalInstancedStaticMeshComponent* Comp : GroundScatterComponents)
	{
		if (Comp)
		{
			Comp->DestroyComponent();
		}
	}
	GroundScatterComponents.Reset();
	ResetMeadow(); // its radius follows the level
	Scatter(true);
}
