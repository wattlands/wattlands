// 121.4: what the villages add to the road: streets, the fields' crops and tractor, ponds' mill, wires of the power line
#include "WLRoad.h"

#include "WLFields.h"
#include "WLHouseRow.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
	constexpr float TractorTurnCm = 400.f;     // radius of its turn at the end of the plot
	constexpr float TractorSpeedCm = 194.f;    // 7 km/h
	constexpr float MillWheelTurnS = 14.f;
	constexpr float MillWheelRadiusCm = 250.f; // make_village_models.py, mill_wheel
}

bool AWLRoad::SitePoint(const FWLPathSite& Site, FVector& Out) const
{
	const USplineComponent* Path = PathOf(Site.Branch);
	if (!Path)
	{
		return false;
	}
	const float D = Site.Fraction * Path->GetSplineLength();
	Out = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
		+ Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * Site.OffsetM * 100.f;
	return true;
}

bool AWLRoad::InStreetZone(float DistanceCm) const
{
	const float At = DistanceCm / Spline->GetSplineLength();
	return StreetZones.ContainsByPredicate([At](const FWLStreetZone& Zone) { return Zone.Branch < 0 && At >= Zone.StartFraction && At <= Zone.EndFraction; });
}

void AWLRoad::AddStreets()
{
	for (const FWLStreetZone& Zone : StreetZones)
	{
		const USplineComponent* Path = PathOf(Zone.Branch);
		if (!Path || !Zone.Street || !Zone.Yard || Zone.EndFraction <= Zone.StartFraction)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL streets: zone %.3f-%.3f of path %d left out"), Zone.StartFraction, Zone.EndFraction, Zone.Branch);
			continue;
		}
		// Over the asphalt with its lines, like the soft ground
		AddRibbon(RoadWidthM, 0.02f, 0.015f, Zone.Street, 20.f, false, 0.f, Zone.StartFraction, Zone.EndFraction, Path);
		for (const float Side : { -1.f, 1.f })
		{
			// Only the outer edge frays, by the width of this ribbon (Across 1 on the right, 0 on the left)
			UMaterialInstanceDynamic* Yard = UMaterialInstanceDynamic::Create(Zone.Yard, this);
			Yard->SetScalarParameterValue(TEXT("ShoulderWidthM"), 3.f);
			Yard->SetScalarParameterValue(TEXT("EdgeSide"), Side);
			AddRibbon(3.f, 0.15f, -0.05f, Yard, 20.f, false, Side * (RoadWidthM * 0.5f + 1.55f), Zone.StartFraction, Zone.EndFraction, Path);
		}
	}
}

bool AWLRoad::NearHouse(const FVector2D& Location, float MarginCm) const
{
	// ponytail: all houses for every piece (some 400), a grid if a world ever has thousands
	for (const FHouseSpot& House : HouseSpots)
	{
		if (FVector2D::DistSquared(Location, House.Middle) < FMath::Square(House.Half.Size() + MarginCm)
			&& WLHouseRow::Distance(Location, House.Middle, House.Axis, House.Half) < MarginCm)
		{
			return true;
		}
	}
	return false;
}

void AWLRoad::FindLawnSpots()
{
	LawnSpots.Reset();
	if (!bFields)
	{
		return;
	}
	LawnSpots.Append(Clearings);
	for (const FOasis& Pond : OasisSpots)
	{
		LawnSpots.Add(FVector(Pond.Center, Pond.RadiusCm + Pond.RimCm));
	}
	// The places on the side paths are where their rows of houses stand
	for (const FWLScatterLayer& Layer : ScatterLayers)
	{
		const USplineComponent* Path = Layer.bClosedRow && Layer.OnlyBranch >= 0 ? PathOf(Layer.OnlyBranch) : nullptr;
		const float Length = Path ? Path->GetSplineLength() : 0.f;
		for (float D = Layer.StartFraction * Length; D < Layer.EndFraction * Length; D += 2500.f)
		{
			LawnSpots.Add(FVector(FVector2D(Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)), 4500.f));
		}
	}
}

bool AWLRoad::OnField(const FVector2D& Location) const
{
	const WLFields::FPlot Plot = WLFields::At(Location);
	return Plot.Bare(true) && LawnAt(FindNearest(Location), Location) < 0.5f;
}

void AWLRoad::AddPowerWires(const TMap<UStaticMesh*, TArray<FTransform>>& Placed)
{
	// In riding order, whatever mesh each pole has
	TArray<TPair<float, FTransform>> Poles;
	for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Placed)
	{
		if (Pair.Key && Pair.Key->GetName().StartsWith(TEXT("pole_")))
		{
			for (const FTransform& Pole : Pair.Value)
			{
				Poles.Emplace(FindNearest(FVector2D(Pole.GetLocation())).Along, Pole);
			}
		}
	}
	Poles.Sort([](const TPair<float, FTransform>& A, const TPair<float, FTransform>& B) { return A.Key < B.Key; });
	constexpr int32 Links = 4;
	constexpr float SagCm = 60.f;
	TArray<FTransform> Wires;
	int32 Spans = 0;
	for (int32 i = 1; i < Poles.Num(); ++i)
	{
		const FTransform& From = Poles[i - 1].Value;
		const FTransform& To = Poles[i].Value;
		const float Gap = FVector::Dist2D(From.GetLocation(), To.GetLocation());
		if (Gap < 3000.f || Gap > 5000.f)
		{
			continue; // the end of a line, or a pole was left out
		}
		++Spans;
		for (const float Arm : { -50.f, 0.f, 50.f })
		{
			const FVector Head(Arm, 0.f, 585.f); // the insulators of pole_crossarm_merged, in cm of the model
			const FVector A = From.TransformPosition(Head), B = To.TransformPosition(Head);
			const auto At = [&](int32 Link)
			{
				const float T = static_cast<float>(Link) / Links;
				return FVector(FMath::Lerp(A, B, T) - FVector(0.f, 0.f, SagCm * 4.f * T * (1.f - T)));
			};
			for (int32 Link = 0; Link < Links; ++Link)
			{
				const FVector P = At(Link), Q = At(Link + 1);
				Wires.Add(FTransform((Q - P).Rotation(), (P + Q) * 0.5f, FVector((Q - P).Size() * 0.01f, 0.015f, 0.015f)));
			}
		}
	}
	if (UInstancedStaticMeshComponent* Comp = Wires.IsEmpty() ? nullptr : AddCubeLayer(ColorMaterial(FLinearColor(0.02f, 0.02f, 0.02f), 0.7f), 200.f))
	{
		Comp->SetCastShadow(false);
		Comp->AddInstances(Wires, false);
	}
	UE_LOG(LogTemp, Display, TEXT("WL power line: %d poles, %d spans"), Poles.Num(), Spans);
}

void AWLRoad::AddFieldLife()
{
	if (!bFields || !HeightVertexCache)
	{
		return;
	}
	using namespace WLFields;
	const FBox2D TerrainB = LandscapeBounds();
	const auto RoadCm = [this](const FVector2D& At)
	{
		return FMath::Min(FindNearest(At).Distance, BranchSamples.IsEmpty() ? TNumericLimits<float>::Max()
			: WLBranchNearest(BranchSamples, BranchSampleRanges, At).Distance);
	};
	const auto Free = [&](const FVector2D& At, float MarginCm)
	{
		const auto Hits = [&](const FVector& K) { return FVector2D::Distance(At, FVector2D(K)) < K.Z + MarginCm; };
		return LawnAt(FindNearest(At), At) < 0.2f && !NearHouse(At, MarginCm) && !KeepOut.ContainsByPredicate(Hits) && !SoftKeepOut.ContainsByPredicate(Hits);
	};
	// The plots beside the roads, each once, in riding order (lap, then side paths)
	TArray<FPlot> Plots;
	TSet<FIntPoint> Seen;
	for (int32 Branch = -1; Branch < BranchSplines.Num(); ++Branch)
	{
		const USplineComponent* Path = PathOf(Branch);
		for (float D = 0.f; D < Path->GetSplineLength(); D += 1500.f)
		{
			const FVector2D P(Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
			const FVector2D Right(Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D());
			for (const float Out : { -11000.f, -7000.f, -4500.f, -2000.f, 2000.f, 4500.f, 7000.f, 11000.f })
			{
				const FPlot Plot = At(P + Right * Out);
				const FIntPoint Key(FMath::RoundToInt32(Plot.Middle.X), FMath::RoundToInt32(Plot.Middle.Y));
				if (Plot.Kind != EKind::Meadow && !Seen.Contains(Key))
				{
					Seen.Add(Key);
					Plots.Add(Plot);
				}
			}
		}
	}

	// Every StepM metres along and across a plot, where it is not cut by the edge of its estate
	const auto Fill = [&](EKind Kind, UStaticMesh* Mesh, float StepM, float InsideM, float NearCm, float FarCm, int32 Cap, float CullM, bool bJitter)
	{
		TArray<TPair<float, FTransform>> Spots;
		FRandomStream Rng(Seed * 31 + 121 + static_cast<int32>(Kind));
		const float LowZ = Mesh ? Mesh->GetBounds().Origin.Z - Mesh->GetBounds().BoxExtent.Z : 0.f;
		for (const FPlot& Plot : Plots)
		{
			if (!Mesh || Plot.Kind != Kind)
			{
				continue;
			}
			const FVector2D Across(Plot.Along.Y, -Plot.Along.X);
			for (float V = -0.5f * (Plot.LengthM - StepM); V < 0.5f * Plot.LengthM; V += StepM)
			{
				for (float U = -0.5f * (Plot.WidthM - StepM); U < 0.5f * Plot.WidthM; U += StepM)
				{
					const float Du = bJitter ? Rng.FRandRange(-0.3f, 0.3f) * StepM : 0.f, Dv = bJitter ? Rng.FRandRange(-0.3f, 0.3f) * StepM : 0.f;
					const float Turn = bJitter ? Rng.FRandRange(0.f, 360.f) : 90.f * Rng.RandRange(0, 1) * 2.f;
					const FVector2D P = Plot.Middle + (Plot.Along * (V + Dv) + Across * (U + Du)) * 100.f;
					const FPlot Here = At(P);
					if (Here.EdgeM < InsideM || !Here.Middle.Equals(Plot.Middle, 100.0))
					{
						continue;
					}
					const float Road = RoadCm(P);
					if (Road < NearCm || Road > FarCm || !Free(P, StepM > 5.f ? 100.f : StepM * 60.f))
					{
						continue;
					}
					Spots.Emplace(Road, FTransform(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(Plot.Along.Y, Plot.Along.X)) + Turn, 0.f),
						FVector(P, LandscapeHeight(P, TerrainB) - LowZ - 4.f)));
				}
			}
		}
		Spots.StableSort([](const TPair<float, FTransform>& A, const TPair<float, FTransform>& B) { return A.Key < B.Key; });
		Spots.SetNum(FMath::Min(Spots.Num(), Cap));
		if (Spots.IsEmpty())
		{
			return 0;
		}
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCullDistances(CullM * 80.f, CullM * 100.f);
		Comp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
		Comp->SetupAttachment(RootComponent);
		TArray<FTransform> Placed;
		for (const TPair<float, FTransform>& Spot : Spots)
		{
			Placed.Add(Spot.Value);
		}
		Comp->AddInstances(Placed, false);
		Comp->RegisterComponent();
		return Placed.Num();
	};
	const int32 Maize = Fill(EKind::Maize, MaizeMesh, 3.f, 4.f, RoadWidthM * 50.f + 900.f, 6000.f, 5000, 350.f, false);
	const int32 Bales = Fill(EKind::Harvested, BaleMesh, 25.f, 3.f, RoadWidthM * 50.f + 900.f, 15000.f, 250, 600.f, true);

	// The first ploughed plot behind the first village that has room for the tractor's round
	const float Length = Spline->GetSplineLength();
	float TractorKm = -1.f;
	for (float D = 0.18f * Length; TractorMesh && D < 0.95f * Length && TractorKm < 0.f; D += 2000.f)
	{
		const FVector2D P(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
		const FVector2D Right(Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D());
		for (const float Out : { 5000.f, -5000.f, 8000.f, -8000.f, 11000.f, -11000.f })
		{
			const FPlot Plot = At(P + Right * Out);
			const float Middle = RoadCm(Plot.Middle), Run = Plot.LengthM * 100.f - 2.f * (500.f + TractorTurnCm);
			if (Plot.Kind != EKind::Ploughed || Plot.LengthM < 90.f || Middle < 4500.f || Middle > 12000.f)
			{
				continue;
			}
			bool bRoom = true;
			for (float S = 0.f; bRoom && S < 2.f * (Run + UE_PI * TractorTurnCm); S += 500.f)
			{
				const FRound Round = RoundAt(S, Run, TractorTurnCm);
				const FVector2D Q = Plot.Middle + Plot.Along * Round.Along + FVector2D(-Plot.Along.Y, Plot.Along.X) * Round.Across;
				const FPlot Here = At(Q);
				bRoom = Here.EdgeM > 3.f && Here.Middle.Equals(Plot.Middle, 100.0) && RoadCm(Q) > 1500.f && Free(Q, 200.f);
			}
			if (bRoom)
			{
				TractorMiddle = Plot.Middle;
				TractorAlong = Plot.Along;
				TractorRunCm = Run;
				TractorKm = D / 100000.f;
				break;
			}
		}
	}
	const auto Machine = [this](UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetCullDistance(60000.f);
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		return Comp;
	};
	if (TractorKm >= 0.f)
	{
		Tractor = Machine(TractorMesh);
		Plough = PloughMesh ? Machine(PloughMesh) : nullptr;
		PoseCountry(nullptr);
	}
	UE_LOG(LogTemp, Display, TEXT("WL field life: %d plots beside the roads, %d blocks of maize, %d bales, tractor at km %.1f"),
		Plots.Num(), Maize, Bales, TractorKm);
}

void AWLRoad::AddMill()
{
	MillWheel = nullptr;
	Tractor = Plough = nullptr; // of the build before; AddFieldLife comes last
	FVector At;
	if (!MillWheelMesh || !SitePoint(MillSite, At))
	{
		return;
	}
	float WaterZ = At.Z - 100.f;
	float Best = TNumericLimits<float>::Max();
	for (const FOasis& Pond : OasisSpots)
	{
		const float Away = FVector2D::Distance(Pond.Center, FVector2D(At));
		if (Away < Best)
		{
			Best = Away;
			WaterZ = Pond.FlatCm - WLPondWaterCm;
		}
	}
	const USplineComponent* Path = PathOf(MillSite.Branch);
	// As the mill house beside it (place_village): -Y looks at the road
	MillYaw = Path->GetRotationAtDistanceAlongSpline(MillSite.Fraction * Path->GetSplineLength(), ESplineCoordinateSpace::Local).Yaw
		+ (MillSite.OffsetM < 0.f ? 180.f : 0.f);
	const FRotator Facing(0.f, MillYaw, 0.f);
	const FVector Axle(At.X, At.Y, WaterZ + MillWheelRadiusCm - 30.f);
	MillWheel = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	MillWheel->SetStaticMesh(MillWheelMesh);
	MillWheel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MillWheel->SetMobility(EComponentMobility::Movable);
	MillWheel->SetupAttachment(RootComponent);
	MillWheel->SetRelativeLocationAndRotation(Axle, Facing);
	MillWheel->RegisterComponent();
	// The water in the launder, which ends over the top of the wheel (make_village_models.py)
	AddBox(Axle + Facing.RotateVector(FVector(-400.f, 0.f, MillWheelRadiusCm + 34.f)), Facing, FVector(8.f, 0.62f, 0.04f),
		WaterSurface(EWater::River))->SetCastShadow(false);
	UE_LOG(LogTemp, Display, TEXT("WL mill: wheel on path %d at %.3f"), MillSite.Branch, MillSite.Fraction);
}

void AWLRoad::PoseCountry(const FVector* Player)
{
	if (MillWheel && (!Player || FVector::DistSquared(MillWheel->GetRelativeLocation(), *Player) < FMath::Square(40000.f)))
	{
		MillWheel->SetRelativeRotation(FQuat(FRotator(0.f, MillYaw, 0.f))
			* FQuat(FVector::YAxisVector, FMath::Fmod(LifeTime / MillWheelTurnS, 1.f) * UE_TWO_PI));
	}
	if (!Tractor || !HeightVertexCache || (Player && FVector2D::DistSquared(TractorMiddle, FVector2D(*Player)) > FMath::Square(60000.f)))
	{
		return;
	}
	const FBox2D TerrainB = LandscapeBounds();
	const auto Pose = [&](UStaticMeshComponent* Machine, float DistanceCm)
	{
		const WLFields::FRound Round = WLFields::RoundAt(DistanceCm, TractorRunCm, TractorTurnCm);
		const FVector2D At = TractorMiddle + TractorAlong * Round.Along + FVector2D(-TractorAlong.Y, TractorAlong.X) * Round.Across;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(TractorAlong.Y, TractorAlong.X)) + Round.YawDeg;
		const FVector2D Ahead = FVector2D(FRotator(0.f, Yaw, 0.f).Vector()) * 120.f;
		const float Front = LandscapeHeight(At + Ahead, TerrainB), Back = LandscapeHeight(At - Ahead, TerrainB);
		Machine->SetRelativeLocationAndRotation(FVector(At, (Front + Back) * 0.5f - 4.f),
			FRotator(FMath::RadiansToDegrees(FMath::Atan2(Front - Back, 240.f)), Yaw, 0.f));
	};
	const float Driven = LifeTime * TractorSpeedCm;
	Pose(Tractor, Driven);
	if (Plough)
	{
		Pose(Plough, Driven + 2.f * (TractorRunCm + UE_PI * TractorTurnCm) - 280.f);
	}
}
