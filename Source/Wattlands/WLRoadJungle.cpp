// 119: what only the Jungle has: pyramid, stone bridges, waterfall, cave, natural river bank, lianas in the crowns, leaves on
// the road, single pieces beside the lap, parrots and butterflies. The models come from Scripts/make_jungle_models.py and are
// loaded by path (/Game/Jungle is always cooked); one that is missing is left out
#include "WLRoad.h"
#include "WLAnimals.h"
#include "WLCanopy.h"
#include "WLDayNight.h"
#include "WLProfile.h"
#include "WLWeather.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace
{
	UStaticMesh* JungleMesh(const TCHAR* Name)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Jungle/%s/StaticMeshes/%s.%s"), Name, Name, Name));
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL jungle: model %s missing (Scripts/make_jungle_models.py, import_assets.py)"), Name);
		}
		return Mesh;
	}

	// Length of the bridge model along X, from the road side end
	constexpr float BridgeModelM = 29.5f;
}

UStaticMesh* AWLRoad::WildProp(const TCHAR* Name) const
{
	const TObjectPtr<UStaticMesh>* Mesh = WildProps.FindByPredicate([Name](const UStaticMesh* M) { return M && M->GetName().StartsWith(Name); });
	return Mesh ? Mesh->Get() : nullptr;
}

bool AWLRoad::OnRiverSide(float DistanceCm, float Side) const
{
	const float Length = Spline->GetSplineLength();
	return RiverWidthM > 0.f && Side * RiverOffsetM > 0.f
		&& DistanceCm >= RiverStartFraction * Length && DistanceCm <= RiverEndFraction * Length;
}

float AWLRoad::RiverHalfCm(float DistanceCm, float SideSign) const
{
	const float Half = RiverWidthM * 50.f;
	if (!bNaturalBank)
	{
		return Half;
	}
	// The straight bank comes back within 25 m of the ends (waterfall and its bridge included) and of the pyramid's bridge
	const float Length = Spline->GetSplineLength();
	const float FromEnds = FMath::Min(DistanceCm - RiverStartFraction * Length, RiverEndFraction * Length - 700.f - DistanceCm);
	const float FromBridge = bRuins ? FMath::Abs(DistanceCm - RuinsFraction * Length) : 2500.f;
	return WLRiverBankCm(DistanceCm, SideSign, Half, FMath::SmoothStep(0.f, 2500.f, FMath::Min(FromEnds, FromBridge)));
}

float AWLRoad::MudAt(const FVector2D& Location, const FNearest& Near) const
{
	const float Length = Spline->GetSplineLength();
	if (Near.Along < RiverStartFraction * Length || Near.Along > RiverEndFraction * Length)
	{
		return 0.f;
	}
	// From the bed to 2.5 m up the bank, gone 2 m further on; the noise frays the border
	const float Out = Near.Signed - RiverOffsetM * 100.f;
	const float Behind = FMath::Abs(Out) - RiverHalfCm(Near.Along, Out > 0.f ? 1.f : -1.f) + 80.f * FMath::PerlinNoise2D(Location / 500.f);
	return 1.f - FMath::SmoothStep(250.f, 450.f, Behind);
}

void AWLRoad::FindPyramidSite()
{
	PyramidSite.Reset();
	if (!bRuins || bNetworkMode)
	{
		return;
	}
	const float D = RuinsFraction * Spline->GetSplineLength();
	const FVector Road = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	// Behind the far end of its bridge (AddRiverBridge); without a river at the usual distance from the road
	const float FrontM = IsInRiver(D, RiverOffsetM * 100.f, 0.f) ? RiverOffsetM + RiverWidthM * 0.5f + 8.f : RoadWidthM * 0.5f + 6.f;
	PyramidSite = Road + Right * (FrontM * 100.f + PyramidPadCm) + FVector(0.f, 0.f, 50.f);
}

// 119.2: stepped pyramid (34 m wide, nine tiers, stairs on all four sides, shrine on top) on its level clearing, plants on
// the treads, two bowls of fire that burn at night beside the stairs that look at the road
void AWLRoad::AddPyramid()
{
	const float D = RuinsFraction * Spline->GetSplineLength();
	const bool bBridge = AddRiverBridge(D) > 0.f;
	UStaticMesh* Pyramid = JungleMesh(TEXT("pyramid"));
	if (!Pyramid)
	{
		return;
	}
	const FVector Site = PyramidSite.GetValue();
	const FVector ToRoad = (Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) - Site).GetSafeNormal2D();
	const FRotator Rot(0.f, ToRoad.Rotation().Yaw, 0.f); // +X looks at the road
	auto At = [&](float X, float Y, float Z) { return Site + Rot.RotateVector(FVector(X, Y, Z) * 100.f); };
	Structures.FindOrAdd(Pyramid).Add(FTransform(Rot, Site));
	KeepOut.Add(FVector(Site.X, Site.Y, PyramidPadCm));

	// Tier i (0 below) is 1.72 m high, its tread 1.4 m deep; the stairs with their ramps take the middle 3.5 m to each side
	FRandomStream Rng(Seed * 13 + 5);
	int32 Plants = 0;
	for (int32 i = 0; i < 12; ++i)
	{
		static const TCHAR* const Names[] = { TEXT("shrub_02"), TEXT("fern_02"), TEXT("anthurium") };
		const int32 Tier = Rng.RandRange(0, 7);
		const float Half = 17.f - 1.4f * Tier;
		const float Beside = Rng.FRandRange(4.2f, Half - 1.5f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
		const FVector Local = FRotator(0.f, i < 5 ? 0.f : 90.f * Rng.RandRange(0, 3), 0.f).RotateVector(FVector(Half - 0.8f, Beside, 0.f));
		const float Yaw = Rng.FRandRange(0.f, 360.f), Scale = Rng.FRandRange(0.9f, 1.5f);
		if (UStaticMesh* Plant = Half - 1.5f > 4.2f ? WildProp(Names[i % 3]) : nullptr)
		{
			Structures.FindOrAdd(Plant).Add(FTransform(FRotator(0.f, Yaw, 0.f), At(Local.X, Local.Y, 1.72f * (Tier + 1) - 0.05f), FVector(Scale)));
			++Plants;
		}
	}
	if (UStaticMesh* Bowl = JungleMesh(TEXT("fire_bowl")))
	{
		for (const float Side : { -1.f, 1.f })
		{
			Structures.FindOrAdd(Bowl).Add(FTransform(Rot, At(20.f, 4.6f * Side, 0.f)));
			UPointLightComponent* Fire = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
			Fire->SetMobility(EComponentMobility::Movable);
			Fire->SetIntensityUnits(ELightUnits::Candelas);
			Fire->SetIntensity(0.f);
			Fire->SetAttenuationRadius(2500.f);
			Fire->SetLightColor(FLinearColor(1.f, 0.32f, 0.08f)); // orange-red
			Fire->SetCastShadows(false);
			Fire->SetVisibility(false);
			Fire->SetupAttachment(RootComponent);
			Fire->RegisterComponent();
			Fire->SetRelativeLocation(At(20.f, 4.6f * Side, 2.f));
			FireLights.Add(Fire);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL pyramid at %.2f km, %d plants, %d fires%s"), D / 100000.f, Plants, FireLights.Num(),
		bBridge ? TEXT(", bridge over the river") : TEXT(""));
}

// Stone bridge over the river where it runs past the road at DistanceCm: three arches, deck 1.3 m above the roadway (water
// 40 cm below it). 43.2: the pyramid uses it over the river, the waterfall's stands 7 m in front of its rock wall.
float AWLRoad::AddRiverBridge(float DistanceCm)
{
	UStaticMesh* Mesh = RiverWidthM > 0.f && IsInRiver(DistanceCm, RiverOffsetM * 100.f, 0.f) ? JungleMesh(TEXT("stone_bridge")) : nullptr;
	if (!Mesh)
	{
		return 0.f;
	}
	const FVector Road = Spline->GetLocationAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local);
	const FRotator Rot(0.f, Spline->GetRightVectorAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local).GetSafeNormal2D().Rotation().Yaw, 0.f);
	const float Start = RoadWidthM * 0.5f + 2.f;
	const float End = RiverOffsetM + RiverWidthM * 0.5f + 4.f;
	auto At = [&](float X) { return Road + Rot.RotateVector(FVector(X * 100.f, 0.f, 0.f)); };
	Structures.FindOrAdd(Mesh).Add(FTransform(Rot, At(Start), FVector((End - Start) / BridgeModelM, 1.f, 1.f)));
	for (float X = Start; X <= End; X += 3.f)
	{
		KeepOut.Add(FVector(At(X).X, At(X).Y, 250.f)); // no plants on the deck
	}
	UE_LOG(LogTemp, Display, TEXT("WL stone bridge over the river at %.2f km"), DistanceCm / 100000.f);
	return End + 4.f;
}

// 119.2: a rock wall about 40 m wide across the end of the river in front of its hill (WaterfallHillM), three falls over it,
// spray at the foot. Fwd points back to the arriving rider: they see it from the front
void AWLRoad::AddWaterfall()
{
	const float D = RiverEndFraction * Spline->GetSplineLength();
	// 43.2: the old stone bridge crosses the river 7 m before the wall, so the road leads past the falls with the bridge in front
	AddRiverBridge(D - 700.f);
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
	const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	const FVector Road = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FVector Water = Road + Right * RiverOffsetM * 100.f - FVector(0.f, 0.f, 40.f);
	const FBoxSphereBounds Bounds = WaterfallRock->GetBounds();
	const float Scale = (RiverWidthM + 6.f) * 50.f / FMath::Max(Bounds.BoxExtent.X, 1.f); // rock 3 m wider than the river on each side
	const FVector Scale3(Scale, Scale, Scale * 0.6f); // flatter: otherwise a 20 m high block stands at the river
	// The scanned face of all three rocks is +Y, their depth lies behind the pivot; +X is then the rider's right
	const float FaceYaw = Fwd.Rotation().Yaw - 90.f;
	const FRotator Rot(0.f, FaceYaw, 0.f);
	FVector Location = Water - Fwd * Bounds.BoxExtent.Y * Scale - Rot.RotateVector(Bounds.Origin * FVector(1.f, 1.f, 0.f)) * Scale;
	Location.Z = Water.Z - 200.f - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale3.Z; // bottom edge 2 m under water
	Structures.FindOrAdd(WaterfallRock).Add(FTransform(Rot, Location, Scale3));
	const FVector RockCenter = Water - Fwd * Bounds.BoxExtent.Y * Scale;
	KeepOut.Add(FVector(RockCenter.X, RockCenter.Y, FVector2D(Bounds.BoxExtent).Size() * Scale + 300.f));

	// The wings of the wall and the lower steps beside the main fall: metres to the right of the road, behind the front of
	// the wall, sunk into the ground, and the turn
	struct FRock { const TCHAR* Name; float RightM, BehindM, DownM, Scale, Turn; };
	static const FRock Rocks[] = {
		{ TEXT("rock_face_01"), 20.f, 2.f, 2.4f, 3.4f, -8.f }, { TEXT("rock_face_01"), 36.f, 1.5f, 2.f, 3.4f, 12.f },
		{ TEXT("rock_face_01"), 45.f, 0.f, 2.8f, 3.4f, 20.f },
		{ TEXT("rock_face_02"), 20.f, 0.8f, 5.f, 4.f, 6.f }, { TEXT("rock_face_02"), 35.2f, 1.f, 6.f, 4.f, -10.f },
		{ TEXT("boulder_01"), 19.5f, -3.f, 1.7f, 2.5f, 40.f }, { TEXT("boulder_01"), 28.f, -2.6f, 1.9f, 2.5f, 160.f } };
	for (const FRock& Rock : Rocks)
	{
		if (UStaticMesh* Mesh = WildProp(Rock.Name))
		{
			const FVector Spot = Road + Right * Rock.RightM * 100.f - Fwd * Rock.BehindM * 100.f - FVector(0.f, 0.f, Rock.DownM * 100.f);
			Structures.FindOrAdd(Mesh).Add(FTransform(FRotator(0.f, FaceYaw + Rock.Turn, 0.f), Spot, FVector(Rock.Scale)));
			KeepOut.Add(FVector(Spot.X, Spot.Y, Rock.Scale * 200.f));
		}
	}
	// Wet rock on every piece of these meshes in this world (component override; other worlds use the same assets)
	struct FWet { UStaticMesh* Mesh; const TCHAR* Material; };
	for (const FWet& Wet : { FWet{ WaterfallRock, TEXT("/Game/Materials/MI_Mountainside_Wet.MI_Mountainside_Wet") },
		FWet{ WildProp(TEXT("rock_face_01")), TEXT("/Game/Materials/MI_Rock_Wet_01.MI_Rock_Wet_01") },
		FWet{ WildProp(TEXT("rock_face_02")), TEXT("/Game/Materials/MI_Rock_Wet_02.MI_Rock_Wet_02") } })
	{
		UMaterialInterface* Material = Wet.Mesh ? LoadObject<UMaterialInterface>(nullptr, Wet.Material) : nullptr;
		if (Material)
		{
			StructureMaterials.Add(Wet.Mesh, Material);
		}
	}

	UStaticMesh* Sheet = JungleMesh(TEXT("waterfall_sheet"));
	if (Sheet && WaterfallMaterial)
	{
		// Its foot in the water, its lip in the rock behind it
		UStaticMeshComponent* Fall = AddBox(Water + Fwd * 60.f - FVector(0.f, 0.f, 20.f), Rot, FVector(1.f), WaterfallMaterial);
		Fall->SetStaticMesh(Sheet);
		Fall->SetCastShadow(false);
		Fall->SetCullDistance(60000.f);
	}
	// The white water at the foot: bow wave and wake of a stone 3.3 m thick in the river's shader (AddRiverRocks goes on)
	RiverRockSpots.Add(FVector(D - 400.f, 0.f, 330.f));
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* Mist = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WaterMist.M_WaterMist"));
	if (Plane && Mist)
	{
		const FRotator Upright = FRotationMatrix::MakeFromZX(Fwd, Right).Rotator(); // the plane's face to the rider
		for (const FVector2D& Spot : { FVector2D(-3.5f, 1.2f), FVector2D(3.f, 1.6f), FVector2D(-0.5f, 2.4f), FVector2D(-2.5f, 3.6f), FVector2D(2.f, 4.4f) })
		{
			UStaticMeshComponent* Spray = AddBox(Water + Right * Spot.X * 100.f + Fwd * Spot.Y * 100.f + FVector(0.f, 0.f, 110.f), Upright,
				FVector(5.f, 3.f, 1.f), Mist);
			Spray->SetStaticMesh(Plane);
			Spray->SetCastShadow(false);
			Spray->SetCullDistance(20000.f);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL waterfall at %.2f km, %.0f m high"), D / 100000.f, Bounds.BoxExtent.Z * 0.02f * Scale3.Z - 2.f);
}

void AWLRoad::AddLapPieces()
{
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds();
	int32 Placed = 0;
	for (const FWLLapPiece& Piece : LapPieces)
	{
		if (!Piece.Mesh)
		{
			continue;
		}
		const float D = Piece.Fraction * Length;
		const FVector Road = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		FVector Spot = Road + Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * Piece.OffsetM * 100.f;
		Spot.Z = Piece.Anchor == EWLPieceAnchor::Ground ? LandscapeHeight(FVector2D(Spot), TerrainB)
			: Road.Z - (Piece.Anchor == EWLPieceAnchor::Water ? 40.f : 0.f);
		const FRotator Along(0.f, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw, 0.f);
		Spot += Along.RotateVector(Piece.ShiftM * 100.f);
		FRotator Rot = Piece.Rotation;
		Rot.Yaw += Along.Yaw;
		Structures.FindOrAdd(Piece.Mesh).Add(FTransform(Rot, Spot, Piece.Scale));
		if (Piece.KeepOutM > 0.f)
		{
			KeepOut.Add(FVector(Spot.X, Spot.Y, Piece.KeepOutM * 100.f));
		}
		++Placed;
	}
	if (Placed > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("WL pieces: %d"), Placed);
	}
}

// 119.1: wet leaves in small drifts on the outer 1.2 m of the asphalt and on the verge. 82.4 took the falling leaves away,
// because they looked like dirt in the air; these lie
void AWLRoad::AddLeafLitter()
{
	UStaticMesh* Leaf = bCanopyLitter ? JungleMesh(TEXT("leaf")) : nullptr;
	if (!Leaf)
	{
		return;
	}
	TArray<UHierarchicalInstancedStaticMeshComponent*> Colors;
	TArray<TArray<FTransform>> Leaves;
	for (const FLinearColor& Color : { FLinearColor(0.10f, 0.055f, 0.03f), FLinearColor(0.07f, 0.05f, 0.03f), FLinearColor(0.05f, 0.07f, 0.03f) })
	{
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Leaf);
		Comp->SetMaterial(0, ColorMaterial(Color, 0.35f));
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->SetCullDistances(4500, 6000);
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		Colors.Add(Comp);
		Leaves.AddDefaulted();
	}
	const float Length = Spline->GetSplineLength();
	const float Half = RoadWidthM * 50.f;
	FRandomStream Rng(Seed * 53 + 19);
	int32 Count = 0;
	for (const float Side : { -1.f, 1.f })
	{
		for (float D = 1000.f; D < GeometryEndCm(Length) - 1000.f; D += Rng.FRandRange(1500.f, 7500.f)) // about 6,000 leaves on 8.4 km
		{
			const float Middle = Half + Rng.FRandRange(-90.f, 40.f);
			for (int32 k = Rng.RandRange(8, 25); k > 0; --k)
			{
				const float At = D + Rng.FRandRange(-220.f, 220.f);
				const float Out = FMath::Clamp(Middle + Rng.FRandRange(-45.f, 45.f), Half - 120.f, Half + 90.f);
				const FRotator Lie(Rng.FRandRange(-8.f, 8.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-8.f, 8.f));
				const float Scale = Rng.FRandRange(0.8f, 1.6f);
				const int32 Color = Rng.RandRange(0, 2);
				if (IsInTunnel(At) || IsInBridge(At) || (!BranchSamples.IsEmpty() && NearBranch(Spline->GetLocationAtDistanceAlongSpline(At,
					ESplineCoordinateSpace::Local), Half)))
				{
					continue;
				}
				const FQuat Road = Spline->GetQuaternionAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
				// 1 cm over the asphalt (its frayed border lies 4 mm up), over the shoulder 8 cm lower
				const FVector Spot = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local)
					+ Road.RotateVector(FVector(0.f, Side * Out, Out < Half ? 1.f : -7.f));
				Leaves[Color].Add(FTransform(Road * Lie.Quaternion(), Spot, FVector(Scale)));
				++Count;
			}
		}
	}
	for (int32 i = 0; i < Colors.Num(); ++i)
	{
		Colors[i]->AddInstances(Leaves[i], false);
	}
	UE_LOG(LogTemp, Display, TEXT("WL leaf litter: %d leaves"), Count);
}

// 119.1: two dark beams on posts, at the few places where the ground beside the road falls away
void AWLRoad::AddTimberRail(float StartFraction, float EndFraction, float Side)
{
	const float Length = Spline->GetSplineLength();
	const float Lateral = Side * (RoadWidthM * 0.5f + 0.9f);
	UMaterialInterface* Wood = ColorMaterial(FLinearColor(0.10f, 0.065f, 0.04f), 0.85f);
	for (const float Top : { 0.45f, 0.78f })
	{
		AddRibbon(0.1f, 0.16f, Top, Wood, 10.f, false, Lateral, StartFraction, EndFraction);
	}
	UInstancedStaticMeshComponent* Posts = AddCubeLayer(Wood, 250.f);
	for (float D = StartFraction * Length; Posts && D < EndFraction * Length; D += 400.f)
	{
		Posts->AddInstance(FTransform(Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local),
			Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
				+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) * Lateral * 100.f + FVector(0.f, 0.f, 25.f),
			FVector(0.14f, 0.14f, 1.3f)));
	}
}

// 119.2: the inside of the tunnel as a cave of rock rings, rocks round the portals, boulders and shrubs on the roof (there is
// no terrain above the tube), lianas in front of the portals and few, warm lamps. Free profile: 4.1 m to each side, 4.8 m high
void AWLRoad::AddCave(float Center, float Half)
{
	auto Point = [this](float D) { return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local); };
	FRandomStream Rng(Seed * 47 + 3);
	UStaticMesh* Ring = JungleMesh(TEXT("cave_ring"));
	int32 Rings = 0;
	for (float D = Center - Half + 200.f; Ring && D <= Center + Half - 100.f; D += 400.f, ++Rings)
	{
		const FVector Chord = Point(D + 200.f) - Point(D - 200.f);
		FRotator Rot = Chord.Rotation();
		if (Rings % 2) // the ring is the same from both ends, turned it repeats only every 8 m
		{
			Rot = FRotator(-Rot.Pitch, Rot.Yaw + 180.f, 0.f);
		}
		Structures.FindOrAdd(Ring).Add(FTransform(Rot, (Point(D + 200.f) + Point(D - 200.f)) * 0.5f));
	}
	UStaticMesh* Face = WildProp(TEXT("rock_face_01"));
	UStaticMesh* Lintel = WildProp(TEXT("mountainside"));
	for (const float End : { -1.f, 1.f })
	{
		const float D = Center + End * Half;
		const FVector P = Point(D);
		const FVector Out = Spline->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * End;
		const FVector Right = FVector::CrossProduct(FVector::UpVector, -Out); // of the rider who looks at the portal
		const float Yaw = Out.Rotation().Yaw - 90.f;
		if (Face)
		{
			// rock_face_01 reaches 2.1 m to -X and 2.8 m to +X of its pivot: both keep 4.5 m from the middle of the road
			for (const float Offset : { -1190.f, 1010.f })
			{
				Structures.FindOrAdd(Face).Add(FTransform(FRotator(0.f, Yaw + (Offset > 0.f ? 6.f : -6.f), 0.f),
					P + Right * Offset - FVector(0.f, 0.f, 100.f), FVector(2.6f)));
			}
		}
		if (Lintel)
		{
			Structures.FindOrAdd(Lintel).Add(FTransform(FRotator(0.f, Yaw, 0.f), P + FVector(0.f, 0.f, 600.f), FVector(0.9f)));
		}
		if (LianaMesh)
		{
			const float LengthCm = LianaMesh->GetBounds().BoxExtent.Z * 2.f;
			for (int32 k = 0; k < 6; ++k)
			{
				const float Top = Rng.FRandRange(720.f, 900.f);
				Structures.FindOrAdd(LianaMesh).Add(FTransform(FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f),
					P + Out * Rng.FRandRange(130.f, 190.f) + Right * (-350.f + 140.f * k + Rng.FRandRange(-40.f, 40.f)) + FVector(0.f, 0.f, Top),
					FVector(1.f, 1.f, (Top - 460.f) / LengthCm)));
			}
		}
	}
	for (float D = Center - Half + 200.f; D < Center + Half; D += 600.f)
	{
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		for (const TCHAR* Name : { TEXT("boulder_01"), TEXT("shrub_02") })
		{
			const float Across = Rng.FRandRange(-350.f, 350.f), Yaw = Rng.FRandRange(0.f, 360.f), Scale = Rng.FRandRange(2.2f, 3.2f);
			if (UStaticMesh* Mesh = WildProp(Name))
			{
				Structures.FindOrAdd(Mesh).Add(FTransform(FRotator(0.f, Yaw, 0.f), Point(D) + Right * Across + FVector(0.f, 0.f, 600.f), FVector(Scale)));
			}
		}
	}
	for (float D = Center - Half + 1300.f; D < Center + Half; D += 2700.f)
	{
		UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetupAttachment(RootComponent);
		Lamp->RegisterComponent();
		Lamp->SetRelativeLocation(Point(D) + FVector(0.f, 0.f, 460.f));
		Lamp->SetIntensity(900.f);
		Lamp->SetAttenuationRadius(1500.f);
		Lamp->SetLightColor(FLinearColor(1.f, 0.7f, 0.5f));
	}
	UE_LOG(LogTemp, Display, TEXT("WL cave: %d rings"), Rings);
}

void AWLRoad::HangLianas(const TArray<FOverhang>& Trees, TArray<FTransform>& Out) const
{
	const FBox2D TerrainB = LandscapeBounds();
	const float LengthCm = LianaMesh->GetBounds().BoxExtent.Z * 2.f;
	FRandomStream Rng(Seed * 41 + 7);
	for (const FOverhang& Tree : Trees)
	{
		const bool bDense = Tree.Fraction >= LianaSection.X && Tree.Fraction <= LianaSection.Y;
		for (int32 k = bDense ? Rng.RandRange(2, 3) : Rng.RandRange(0, 1); k > 0; --k)
		{
			// On the road side of the crown
			const float Turn = FMath::DegreesToRadians(Rng.FRandRange(-70.f, 70.f));
			const float Radius = Rng.FRandRange(100.f, 190.f) * Tree.Scale;
			const float Yaw = Rng.FRandRange(0.f, 360.f);
			const FVector2D Dir(Tree.Inward.X * FMath::Cos(Turn) - Tree.Inward.Y * FMath::Sin(Turn),
				Tree.Inward.X * FMath::Sin(Turn) + Tree.Inward.Y * FMath::Cos(Turn));
			const FVector2D Spot = FVector2D(Tree.At) + Dir * Radius;
			const float Top = Tree.At.Z + WLCanopy::LianaTopCm(Tree.Scale);
			const FNearest Near = FindNearest(Spot);
			const bool bOverRoad = Near.Distance < RoadWidthM * 50.f + 50.f;
			const float Drop = WLCanopy::HangScale(Top, bOverRoad ? Near.RoadZ : LandscapeHeight(Spot, TerrainB), bOverRoad, LengthCm);
			if (Drop > 0.f)
			{
				Out.Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Spot, Top), FVector(1.f, 1.f, Drop)));
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL lianas: %d in %d crowns"), Out.Num(), Trees.Num());
}

// 119.4: what flies up or flutters around the rider in the Jungle
void AWLRoad::AddFlutter()
{
	auto MakeLayer = [this](UStaticMesh* Mesh, int32 Count, float CullCm)
	{
		UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetCullDistances(0, int32(CullCm));
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		for (int32 i = 0; i < Count; ++i)
		{
			Comp->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector)); // posed in TickFlutter
		}
		return Comp;
	};
	UStaticMesh* Body = JungleMesh(TEXT("macaw_body"));
	UStaticMesh* Wing = JungleMesh(TEXT("macaw_wing"));
	if (Body && Wing)
	{
		const float Length = Spline->GetSplineLength();
		for (const float Fraction : { 0.17f, 0.31f, 0.58f, 0.88f })
		{
			const float D = Fraction * Length;
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FVector Away = -Right; // on the left: the river runs on the right
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) + Away * (RoadWidthM * 50.f + 130.f);
			VergeFlocks.Add({ P, FVector(Right.Y, -Right.X, 0.f), Away });
			KeepOut.Add(FVector(P.X, P.Y, 200.f)); // no fern over them
		}
		FlockBodies = MakeLayer(Body, VergeFlocks.Num() * 8, 25000.f);
		FlockWings = MakeLayer(Wing, VergeFlocks.Num() * 16, 25000.f);
		UMaterialInterface* Green = ColorMaterial(FLinearColor(0.04f, 0.2f, 0.03f), 0.7f);
		for (UInstancedStaticMeshComponent* Comp : { FlockBodies.Get(), FlockWings.Get() })
		{
			for (const FName& Slot : Comp->GetMaterialSlotNames())
			{
				if (Slot != TEXT("Beak"))
				{
					Comp->SetMaterialByName(Slot, Green);
				}
			}
		}
	}
	if (UStaticMesh* Fly = JungleMesh(TEXT("butterfly_wing")))
	{
		for (const FLinearColor& Color : { FLinearColor(0.03f, 0.16f, 0.55f), FLinearColor(0.7f, 0.7f, 0.68f), FLinearColor(0.75f, 0.12f, 0.02f) })
		{
			UInstancedStaticMeshComponent* Comp = MakeLayer(Fly, 10, 6000.f); // five of each colour
			Comp->SetMaterial(0, ColorMaterial(Color, 0.6f));
			Comp->SetCastShadow(false);
			Butterflies.Add(Comp);
		}
	}
}

void AWLRoad::TickFlutter(const FVector& Player, const FVector& Forward, float DeltaSeconds)
{
	auto Pose = [](UInstancedStaticMeshComponent* Comp, const TArray<FTransform>& At)
	{
		// the batch update moves instances but not the bounds
		Comp->BatchUpdateInstancesTransforms(0, At, false, false, true);
		Comp->UpdateBounds();
		Comp->MarkRenderTransformDirty();
	};
	const auto Hidden = FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	if (FlockBodies && FlockWings)
	{
		bool bMoves = false;
		for (FFlock& Flock : VergeFlocks)
		{
			const float Away = FVector::Dist2D(Flock.At, Player);
			if (Flock.T < 0.f && Away < WLAnimals::FlushNearCm)
			{
				Flock.T = 0.f;
			}
			else if (Flock.T > WLAnimals::FlushSeconds && Away > WLAnimals::FlushBackCm)
			{
				Flock.T = -1.f;
			}
			else if (Flock.T >= 0.f)
			{
				Flock.T += DeltaSeconds;
			}
			bMoves |= Away < WLAnimals::FlushBackCm; // further away nobody sees them
		}
		if (bMoves)
		{
			TArray<FTransform> Bodies, Wings;
			for (const FFlock& Flock : VergeFlocks)
			{
				for (int32 k = 0; k < 8; ++k)
				{
					const bool bGone = Flock.T > WLAnimals::FlushSeconds;
					const float T = FMath::Max(Flock.T - 0.08f * k, 0.f); // one after the other
					const bool bFlies = Flock.T >= 0.08f * k && Flock.T >= 0.f;
					const FVector2D Way = WLAnimals::Flush(T);
					const FVector At = Flock.At + Flock.Forward * ((k % 4 - 1.5f) * 90.f + Way.X * 0.03f * (k - 3.5f))
						+ Flock.Away * ((k / 4) * 70.f + Way.X) + FVector(0.f, 0.f, 12.f + Way.Y + (bFlies ? 25.f * FMath::Sin(LifeTime * 3.f + k) : 0.f));
					const FQuat Facing = FRotator(bFlies ? 25.f : 35.f, Flock.Away.Rotation().Yaw + (bFlies ? 0.f : 47.f * k), 0.f).Quaternion();
					const float Beat = bFlies ? 10.f + 50.f * FMath::Sin(LifeTime * 26.f + k) : -75.f;
					constexpr float Size = 0.45f;
					Bodies.Add(bGone ? Hidden : FTransform(Facing, At, FVector(Size)));
					for (const float Side : { 1.f, -1.f })
					{
						const FQuat Turn = Facing * WLAnimals::WingTurn(Side, Beat);
						Wings.Add(bGone ? Hidden : FTransform(Turn, At + Facing.RotateVector(FVector(4.f, 5.f * Side, 4.f) * Size), FVector(Size)));
					}
				}
			}
			Pose(FlockBodies, Bodies);
			Pose(FlockWings, Wings);
		}
	}
	// By day and in dry weather only
	const bool bOut = WLDayNight::CurrentNight() < 0.3f && WLWeather::Wetness(WLWeather::EffectiveMode(UWLProfile::Get().Weather)) <= 0.f;
	const FVector Base = Player + Forward.GetSafeNormal2D() * 700.f;
	int32 Index = 0;
	for (UInstancedStaticMeshComponent* Comp : Butterflies)
	{
		Comp->SetVisibility(bOut);
		TArray<FTransform> Wings;
		for (int32 k = 0; bOut && k < Comp->GetInstanceCount() / 2; ++k, ++Index)
		{
			const FVector Seed3(FMath::Frac(Index * 0.618034), FMath::Frac(Index * 0.754878 + 0.31), FMath::Frac(Index * 0.569840 + 0.17));
			const FVector At = WLAnimals::Butterfly(Seed3, LifeTime, Base);
			const FQuat Facing = FRotator(15.f, 360.f * Seed3.Z, 0.f).Quaternion();
			const float Beat = 20.f + 55.f * FMath::Sin(LifeTime * 50.f + Index); // 8 Hz
			for (const float Side : { 1.f, -1.f })
			{
				Wings.Add(FTransform(Facing * WLAnimals::WingTurn(Side, Beat), At));
			}
		}
		if (bOut)
		{
			Pose(Comp, Wings);
		}
	}
}
