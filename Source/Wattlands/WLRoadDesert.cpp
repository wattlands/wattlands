// 123: what only the Desert has: level places, red soil, salt pan, plants of the oases, caravans, tumbleweeds, camp fires and
// sand on the asphalt. The models come from Scripts/make_desert_models.py and are loaded by path (/Game/Desert is always
// cooked); one that is missing is left out
#include "WLRoad.h"
#include "WLAnimals.h"
#include "WLDesert.h"
#include "WLLife.h"
#include "WLSoftGround.h"
#include "Components/DecalComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	UStaticMesh* DesertMesh(const TCHAR* Name)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Desert/Models/%s/StaticMeshes/%s.%s"), Name, Name, Name));
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL desert: model %s missing (Scripts/make_desert_models.py, import_assets.py)"), Name);
		}
		return Mesh;
	}

	constexpr double CamelStepCm = 500.0;  // spacing of the points of a track
	constexpr double CamelGapCm = 550.0;   // from camel to camel
	constexpr float CamelPaceCm = 120.f;   // per second
	constexpr float CamelStrideCm = 193.f; // one swing of the legs to and fro: 26 degrees on 1.1 m of leg (M_Creature), so no hoof slides
}

float AWLRoad::FFlatPlace::Mask(const FVector2D& Location) const
{
	const FVector2D Rel = Location - Center;
	// Cheap way out first: every terrain query asks every place
	const double Reach = HalfCm.GetMax() * (1.0 + RimCm / HalfCm.GetMin());
	if (Rel.SizeSquared() > Reach * Reach)
	{
		return 0.f;
	}
	return WLDesert::FlatMask(FVector2D(FVector2D::DotProduct(Rel, Along), FVector2D::CrossProduct(Along, Rel)), HalfCm, RimCm);
}

void AWLRoad::FindFlatPlaces()
{
	FlatPlaces.Reset();
	if (bNetworkMode || !Spline)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	for (const FWLFlatSpot& Spot : FlatSpots)
	{
		const float D = FMath::Frac(Spot.Fraction) * Length;
		const FVector Road = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector2D Right(Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D());
		FFlatPlace& Place = FlatPlaces.AddDefaulted_GetRef();
		Place.Center = FVector2D(Road) + Right * Spot.OffsetM * 100.f;
		Place.Along = FVector2D(Right.Y, -Right.X);
		Place.HalfCm = FVector2D(FMath::Max(Spot.HalfAlongM, 1.f), FMath::Max(Spot.HalfAcrossM, 1.f)) * 100.f;
		Place.RimCm = Spot.RimM * 100.f;
		Place.LevelCm = Road.Z + Spot.LevelM * 100.f;
		Place.bSaltPan = Spot.bSaltPan;
	}
}

float AWLRoad::DuneCrest(const FVector2D& Location) const
{
	const FVector2D Q = Location / (DuneScaleM * 100.f) + NoiseOffset * 0.37f;
	return 1.f - FMath::Abs(FMath::PerlinNoise2D(Q));
}

float AWLRoad::SoilAt(const FVector2D& Location) const
{
	const float Length = Spline->GetSplineLength();
	float Pan = 0.f;
	for (const FFlatPlace& Place : FlatPlaces)
	{
		Pan = Place.bSaltPan ? FMath::Max(Pan, Place.Mask(Location)) : Pan;
	}
	float Bank = 1e6f;
	for (const FOasis& Oasis : OasisSpots)
	{
		const FVector2D Out = Location - Oasis.Center;
		Bank = FMath::Min(Bank, static_cast<float>(Out.Size()) - WLPondShoreCm(Oasis.RadiusCm, FMath::Atan2(Out.Y, Out.X), Oasis.Phase()));
	}
	return WLDesert::SoilWeight(FMath::Square(DuneCrest(Location)),
		WLDesert::SoilFactor(SoilSections, FindNearest(Location).Along / Length, Length), Pan, Bank);
}

// 123.1: palms in groups of three to five, reeds at the waterline, grass and palm bushes behind them
void AWLRoad::AddOasisPlants(const FOasis& Oasis, FRandomStream& Rng, int32& Trees)
{
	const auto Shore = [&](float Angle) { return WLPondShoreCm(Oasis.RadiusCm, Angle, Oasis.Phase()); };
	const auto At = [&](float Angle, float Radius) { return Oasis.Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius; };
	const float Clear = RoadWidthM * 50.f + 400.f; // no trunk and no bush nearer to the middle of a road
	const auto Stand = [&](UStaticMesh* Mesh, const FVector2D& Spot, float Yaw, float Scale)
	{
		if (!Mesh || FindNearest(Spot).Distance < Clear)
		{
			return false;
		}
		Structures.FindOrAdd(Mesh).Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Spot, TerrainHeight(Spot) - 3.f), FVector(Scale)));
		return true;
	};
	const int32 Groups = FMath::Max(1, FMath::RoundToInt(Oasis.Trees / 4.f));
	int32 Palms = 0;
	for (int32 g = 0; g < Groups && !OasisTrees.IsEmpty(); ++g)
	{
		const float Angle = UE_TWO_PI * (g + Rng.FRandRange(-0.3f, 0.3f)) / Groups;
		const FVector2D Middle = At(Angle, Shore(Angle) + Rng.FRandRange(300.f, 1100.f));
		const int32 Count = Rng.RandRange(3, 5);
		const float First = Rng.FRandRange(0.f, UE_TWO_PI);
		for (int32 t = 0; t < Count; ++t)
		{
			const float Turn = First + UE_TWO_PI * t / Count;
			const float Out = Rng.FRandRange(180.f, 450.f), Yaw = Rng.FRandRange(0.f, 360.f), Scale = Rng.FRandRange(0.8f, 1.2f);
			const FVector2D Spot = Middle + FVector2D(FMath::Cos(Turn), FMath::Sin(Turn)) * Out;
			const FVector2D Rel = Spot - Oasis.Center;
			if (Rel.Size() > Shore(FMath::Atan2(Rel.Y, Rel.X)) + 60.f && Stand(OasisTrees[(g + t) % OasisTrees.Num()], Spot, Yaw, Scale))
			{
				++Palms;
			}
		}
	}
	int32 Bushes = 0;
	for (int32 i = Rng.RandRange(12, 16); i > 0 && !OasisBushes.IsEmpty(); --i)
	{
		const float Angle = Rng.FRandRange(0.f, UE_TWO_PI), Out = Rng.FRandRange(250.f, 900.f), Yaw = Rng.FRandRange(0.f, 360.f), Scale = Rng.FRandRange(0.7f, 1.1f);
		Bushes += Stand(OasisBushes[i % OasisBushes.Num()], At(Angle, Shore(Angle) + Out), Yaw, Scale);
	}
	const auto Low = [&](const TArray<TObjectPtr<UStaticMesh>>& Meshes, int32 Num, float From, float To, float MinScale, float MaxScale)
	{
		TMap<UStaticMesh*, TArray<FTransform>> Places;
		for (int32 i = 0; i < Num && !Meshes.IsEmpty(); ++i)
		{
			const float Angle = Rng.FRandRange(0.f, UE_TWO_PI), Out = Rng.FRandRange(From, To), Yaw = Rng.FRandRange(0.f, 360.f), Scale = Rng.FRandRange(MinScale, MaxScale);
			const FVector2D Spot = At(Angle, Shore(Angle) + Out);
			if (UStaticMesh* Mesh = Meshes[i % Meshes.Num()])
			{
				Places.FindOrAdd(Mesh).Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Spot, TerrainHeight(Spot) - 2.f), FVector(Scale)));
			}
		}
		for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Places)
		{
			UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Pair.Key);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCullDistances(9000, 14000);
			Comp->SetWorldPositionOffsetDisableDistance(4000);
			Comp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
			Comp->SetAffectDistanceFieldLighting(false);
			Comp->SetupAttachment(RootComponent);
			Comp->RegisterComponent();
			Comp->AddInstances(Pair.Value, false);
		}
	};
	Low(PondPlants, 140, -30.f, 150.f, 0.9f, 1.5f);
	Low(OasisGrass, 90, 150.f, 800.f, 0.8f, 1.3f);
	Trees += Palms;
	UE_LOG(LogTemp, Display, TEXT("WL oasis %s: %d palms, %d bushes, %d reeds and %d tufts of grass"), *Oasis.Name, Palms, Bushes,
		PondPlants.IsEmpty() ? 0 : 140, OasisGrass.IsEmpty() ? 0 : 90);
}

// 123.1: a sheet of cracked salt 4 cm over the level place, its edge frays in the material (M_Salt_Pan)
void AWLRoad::AddSaltPan()
{
	for (const FFlatPlace& Place : FlatPlaces)
	{
		if (!Place.bSaltPan)
		{
			continue;
		}
		UMaterialInterface* Salt = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Salt_Pan.M_Salt_Pan"));
		UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		if (!Salt || !Plane)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL salt pan: M_Salt_Pan missing (run Scripts/setup_materials.py), none built"));
			return;
		}
		const FVector2D SizeM = Place.HalfCm * 2.12 / 100.0;
		UStaticMeshComponent* Pan = AddBox(FVector(Place.Center, Place.LevelCm + 4.f),
			FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(Place.Along.Y, Place.Along.X)), 0.f), FVector(SizeM.X, SizeM.Y, 1.f), Salt);
		Pan->SetStaticMesh(Plane);
		Pan->SetCastShadow(false);
		Pan->SetAffectDistanceFieldLighting(false);
		// Three circles along the ellipse keep the scatter off it
		const float Across = Place.HalfCm.Y * 0.955f;
		for (const float Way : { -1.f, 0.f, 1.f })
		{
			const FVector2D Spot = Place.Center + Place.Along * Way * FMath::Max(Place.HalfCm.X - Across, 0.0);
			KeepOut.Add(FVector(Spot, Across));
		}
		UE_LOG(LogTemp, Display, TEXT("WL salt pan: %.0f x %.0f m"), SizeM.X / 1.06, SizeM.Y / 1.06);
	}
}

// 123.4: one light per fire, burning at night only (UpdateLampLights)
void AWLRoad::AddFires()
{
	if (FireSites.IsEmpty())
	{
		return;
	}
	const FBox2D TerrainB = LandscapeBounds();
	for (const FWLPathSite& Site : FireSites)
	{
		FVector At;
		if (!SitePoint(Site, At))
		{
			continue;
		}
		UPointLightComponent* Fire = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		Fire->SetMobility(EComponentMobility::Movable);
		Fire->SetIntensityUnits(ELightUnits::Candelas);
		Fire->SetIntensity(0.f);
		Fire->SetAttenuationRadius(1200.f);
		Fire->SetLightColor(FLinearColor(1.f, 0.42f, 0.2f)); // embers, no yellow
		Fire->SetCastShadows(false);
		Fire->SetVisibility(false);
		Fire->SetupAttachment(RootComponent);
		Fire->RegisterComponent();
		Fire->SetRelativeLocation(FVector(At.X, At.Y, LandscapeHeight(FVector2D(At), TerrainB) + 60.f));
		FireLights.Add(Fire);
		FireCandela.SetNumZeroed(FireLights.Num());
		FireCandela.Last() = 120.f;
	}
	UE_LOG(LogTemp, Display, TEXT("WL fires: %d"), FireLights.Num());
}

// 123.4: sand blown onto the edge of the asphalt, more from the left, where the wind comes from. Only a picture: the
// physics stays asphalt
void AWLRoad::AddSandDrifts()
{
	if (SandDriftPerKm <= 0.f)
	{
		return;
	}
	UMaterialInterface* Sand = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SandDrift.M_SandDrift"));
	if (!Sand)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL sand drifts: M_SandDrift missing (run Scripts/setup_materials.py), none placed"));
		return;
	}
	const float Length = Spline->GetSplineLength();
	const FString Map = GetWorld() ? GetWorld()->GetMapName() : FString();
	FRandomStream Rng(Seed * 37 + 43);
	const int32 Num = FMath::RoundToInt(SandDriftPerKm * Length / 100000.f);
	int32 Count = 0;
	for (int32 i = 0; i < Num; ++i)
	{
		const float D = (i + Rng.FRand()) / Num * Length;
		const float Side = Rng.FRand() < 0.7f ? -1.f : 1.f;
		const float LongM = Rng.FRandRange(1.5f, 6.f), InM = Rng.FRandRange(0.5f, 2.f);
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		if (IsInBridge(D) || IsInTunnel(D) || NearGate(D, 1000.f) || NearJunction(P, 3000.f) || NearBranch(P, RoadWidthM * 100.f)
			|| (D > CanyonStartFraction * Length && D < CanyonEndFraction * Length)
			|| WLPhysics::IsSoft(WLSoftGround::SurfaceAt(Map, WLPhysics::ESurface::Asphalt, D / Length)))
		{
			continue;
		}
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		UDecalComponent* Decal = NewObject<UDecalComponent>(this, NAME_None, RF_Transient);
		Decal->SetDecalMaterial(Sand);
		// Half extents: 8 cm deep; from InM inside the edge to 30 cm outside it
		Decal->DecalSize = FVector(8.f, (InM + 0.3f) * 50.f, LongM * 50.f);
		Decal->FadeScreenSize = 0.01f;
		Decal->SetCanEverAffectNavigation(false);
		Decal->SetupAttachment(RootComponent);
		Decal->RegisterComponent();
		// Local +X looks down, +Z along the road (U of the material), +Y out to the verge (V = 1 there) on both sides;
		// turned with the road, or on the climb the ends would leave the 8 cm
		const FQuat Turn = Spline->GetQuaternionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			* FRotator(0.f, Side < 0.f ? 180.f : 0.f, 0.f).Quaternion() * FRotator(-90.f, 0.f, 0.f).Quaternion();
		Decal->SetRelativeLocationAndRotation(P + Right * Side * (RoadWidthM * 50.f + 15.f - InM * 50.f), Turn);
		++Count;
	}
	UE_LOG(LogTemp, Display, TEXT("WL sand drifts: %d"), Count);
}

bool AWLRoad::AddCaravans()
{
	UStaticMesh* Mesh = Caravans.IsEmpty() ? nullptr : DesertMesh(TEXT("camel"));
	if (!Mesh)
	{
		return false;
	}
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds();
	const auto Ground = [&](const TArray<FVector2D>& Points)
	{
		TArray<FVector> Out;
		for (const FVector2D& P : Points)
		{
			Out.Add(FVector(P, LandscapeHeight(P, TerrainB)));
			KeepOut.Add(FVector(P, 350.f)); // no boulder on the track
		}
		return Out;
	};
	for (const FWLCaravan& Caravan : Caravans)
	{
		TArray<FVector2D> Road, Rights;
		for (float D = Caravan.StartFraction * Length; D < Caravan.EndFraction * Length; D += 500.f)
		{
			Road.Add(FVector2D(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)));
			Rights.Add(FVector2D(Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D()));
		}
		const TArray<FVector2D> Track = WLAnimals::Track(Road, Rights, Caravan.OffsetM * 100.0, 4500.0, CamelStepCm);
		if (Track.Num() < 3)
		{
			continue;
		}
		const int32 Index = CamelTracks.Add(Ground(Track));
		for (int32 k = WLLife::Count(Caravan.Camels, WLLife::Get()) - 1; k >= 0; --k)
		{
			Camels.Add({ Index, static_cast<float>(k * CamelGapCm), CamelPaceCm });
		}
	}
	// 94.11: -wlcamels=<km>: a standing group of four right beside that kilometre, for a close camera
	float DevKm = -1.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("wlcamels="), DevKm) && DevKm >= 0.f)
	{
		UE_LOG(LogTemp, Display, TEXT("WL animals: -wlcamels puts a caravan at %.2f km"), DevKm);
		TArray<FVector2D> Line;
		for (int32 k = 0; k < 8; ++k)
		{
			const float D = FMath::Clamp(DevKm * 100000.f + k * 500.f, 0.f, Length);
			Line.Add(FVector2D(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
				+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * (RoadWidthM * 50.f + 500.f)));
		}
		const int32 Index = CamelTracks.Add(Ground(Line));
		for (int32 k = 0; k < 4; ++k)
		{
			Camels.Add({ Index, 300.f + k * 450.f, 0.f });
		}
	}
	CamelBodies = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	CamelBodies->SetStaticMesh(Mesh);
	CamelBodies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CamelBodies->SetCullDistances(60000, 70000);
	// M_Creature: 3 = phase, 4 = swings per second. 0 to 2 stay the scale the scatter writes, so a camel it places stands still
	CamelBodies->SetNumCustomDataFloats(5);
	CamelBodies->SetupAttachment(RootComponent);
	CamelBodies->RegisterComponent();
	CamelPlaces.SetNum(Camels.Num());
	CamelBodies->AddInstances(CamelPlaces, false);
	for (int32 i = 0; i < Camels.Num(); ++i)
	{
		CamelBodies->SetCustomData(i, { 1.f, 1.f, 1.f, FMath::Frac(i * 0.37f), Camels[i].SpeedCm / CamelStrideCm });
	}
	UE_LOG(LogTemp, Display, TEXT("WL caravans: %d camels on %d tracks"), Camels.Num(), CamelTracks.Num());
	return true;
}

void AWLRoad::AddTumbleweeds()
{
	UStaticMesh* Mesh = Tumbleweeds > 0 ? DesertMesh(TEXT("tumbleweed")) : nullptr;
	if (!Mesh)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds();
	const float Reach = RoadWidthM * 50.f + 3000.f;
	FRandomStream Rng(Seed * 41 + 29);
	for (int32 i = 0; i < Tumbleweeds; ++i)
	{
		// Over 0.02 to 0.45 and 0.62 to 1.0: not on the climb and in the canyon
		float At = 0.02f + 0.81f * (i + Rng.FRandRange(0.2f, 0.8f)) / Tumbleweeds;
		At += At > 0.45f ? 0.17f : 0.f;
		const float D = At * Length;
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		if (NearBranch(P, Reach))
		{
			continue;
		}
		const FVector2D Right(Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D());
		FTumbleweed& Weed = TumbleBodies.AddDefaulted_GetRef();
		const double With = FVector2D::DotProduct(Right, FVector2D(1.0, 0.8)) < 0.0 ? -1.0 : 1.0; // the wind of the flags (WindYaw)
		Weed.From = FVector2D(P) - Right * With * Reach;
		Weed.To = FVector2D(P) + Right * With * Reach;
		Weed.Seed = Rng.FRand();
		for (int32 k = 0; k < WLAnimals::GroundSamples; ++k)
		{
			const FVector2D Spot = FMath::Lerp(Weed.From, Weed.To, double(k) / (WLAnimals::GroundSamples - 1));
			const float Land = LandscapeHeight(Spot, TerrainB);
			Weed.Ground.Add(FVector2D::Distance(Spot, FVector2D(P)) < RoadWidthM * 50.f + 200.f ? FMath::Max(Land, static_cast<float>(P.Z)) : Land);
		}
		Weed.Body = AddBox(P, FRotator::ZeroRotator, FVector::OneVector, static_cast<UMaterialInterface*>(nullptr));
		Weed.Body->EmptyOverrideMaterials();
		Weed.Body->SetStaticMesh(Mesh);
	}
	UE_LOG(LogTemp, Display, TEXT("WL tumbleweeds: %d"), TumbleBodies.Num());
}

void AWLRoad::PoseDesert(const FVector* Player)
{
	if (CamelBodies)
	{
		bool bNear = !Player;
		for (int32 i = 0; i < Camels.Num(); ++i)
		{
			const FCamel& Camel = Camels[i];
			const TArray<FVector>& Track = CamelTracks[Camel.Track];
			const double D = Camel.StartCm + LifeTime * Camel.SpeedCm;
			const FVector At = WLAnimals::OnTrack(Track, D, CamelStepCm);
			const FVector Way = WLAnimals::OnTrack(Track, D + 200.0, CamelStepCm) - WLAnimals::OnTrack(Track, D - 200.0, CamelStepCm);
			CamelPlaces[i] = FTransform(Way.Rotation(), At);
			bNear = bNear || FVector::DistSquared(At, *Player) < FMath::Square(75000.0);
		}
		if (bNear)
		{
			CamelBodies->BatchUpdateInstancesTransforms(0, CamelPlaces, false, false, false); // no new render state per frame
		}
	}
	for (const FTumbleweed& Weed : TumbleBodies)
	{
		if (Player && FVector2D::DistSquared((Weed.From + Weed.To) * 0.5, FVector2D(*Player)) > FMath::Square(28000.0))
		{
			continue;
		}
		const double Line = FVector2D::Distance(Weed.From, Weed.To);
		const FVector2D Pass = WLAnimals::Tumble(LifeTime, Weed.Seed, Line);
		Weed.Body->SetVisibility(Pass.Y > 0.0);
		const double Gone = Pass.X * Line;
		const float Z = WLAnimals::GroundAt(Weed.Ground, Pass.X, true) + 38.f * Pass.Y + 25.f * FMath::Abs(FMath::Sin(Gone / 90.0));
		const FVector2D Way = (Weed.To - Weed.From).GetSafeNormal();
		// It rolls about the axis across its way: the radius is 40 cm
		Weed.Body->SetRelativeLocationAndRotation(FVector(FMath::Lerp(Weed.From, Weed.To, Pass.X), Z), FQuat(FVector(-Way.Y, Way.X, 0.0), Gone / 40.0));
		Weed.Body->SetRelativeScale3D(FVector(FMath::Max(Pass.Y, 0.01)));
	}
}
