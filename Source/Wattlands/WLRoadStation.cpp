// 26.1 Space station (the former board-game world): a deck ring in space. No landscape, no roadside
// furniture: deck plates carry the road, a hull hangs below with a glowing window band, and parapets keep
// the rider on the deck. 26.4 adds the rideable ramp tower: the lap leaves the ring, climbs a helix next to
// it and comes back down on a second one.

#include "WLRoad.h"
#include "WLSettings.h"
#include "WLStation.h"

#include "AnimationRuntime.h"
#include "Animation/AnimationAsset.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/SkeletalMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"

namespace
{
	// Plates every 5 m with a joint of 4 cm (124: 20 cm read as black steps across the deck). The deck's top face
	// lies 12 cm below the asphalt, so the road and its walkway stand out by a visible edge
	constexpr float PlateStepM = 5.f;
	constexpr float PlateGapM = 0.04f;
	constexpr float PlateThicknessM = 1.6f;
	constexpr float DeckTopCm = -12.f;
	constexpr float HullWallM = 1.f;
	constexpr float ParapetHeightM = 1.1f;
	constexpr float ParapetThickM = 0.4f;
	// Deck width either side of the asphalt on the level viewing deck at the top of the ramp tower
	constexpr float TopDeckM = 12.f;
	// The deck narrows from ring width to the bridge width over this distance before a ramp starts
	constexpr float TaperM = 30.f;
	// One kind of station part: a mesh, a material and all its instances in a single HISM, so each kind
	// costs one draw call instead of one component per plate
	struct FStationPart
	{
		TArray<FTransform> Instances;
		UMaterialInterface* Material = nullptr;
		bool bShadow = true;
		TArray<float> Along; // 124: custom data 0 of every instance, its place on the lap in m; empty = none
		float CullCm = 0.f;
	};

	// 124: own models of Scripts/make_station_models.py, real size; null when they were not built
	UStaticMesh* StationModel(const TCHAR* Name)
	{
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Space/Models/%s/StaticMeshes/%s.%s"), Name, Name, Name));
	}

	UHierarchicalInstancedStaticMeshComponent* MakePart(AActor* Owner, UStaticMesh* Mesh, const FStationPart& Part,
		USceneComponent* Root)
	{
		if (!Mesh || Part.Instances.IsEmpty())
		{
			return nullptr;
		}
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Mesh);
		if (Part.Material)
		{
			Comp->SetMaterial(0, Part.Material); // imported kit meshes keep their own material
		}
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(Part.bShadow);
		if (Part.CullCm > 0.f)
		{
			Comp->SetCullDistances(Part.CullCm * 0.8f, Part.CullCm);
		}
		Comp->SetupAttachment(Root);
		// 87.6 (87.8): instances added after RegisterComponent keep zero bounds and stay invisible
		if (Part.Along.Num() == Part.Instances.Num())
		{
			Comp->SetNumCustomDataFloats(1);
		}
		Comp->AddInstances(Part.Instances, false);
		for (int32 i = 0; i < Part.Along.Num() && Comp->NumCustomDataFloats > 0; ++i)
		{
			Comp->SetCustomDataValue(i, 0, Part.Along[i]);
		}
		Comp->RegisterComponent();
		return Comp;
	}
}

// 26.4 The lap of the station: ring, spur out, helix up, half turn over the top, helix down, spur back.
// Both helices spin the same way, so the road climbs and descends without a kink, and the half turn at the
// top grows the radius from the inner to the outer helix while staying level.
bool AWLRoad::BuildStationSpline()
{
	// Every build counts its own spline points: stale spans of the lap a previous build left behind would
	// turn arbitrary stretches of the ring into bridges
	StationDivePoints.Reset();
	if (!bStation || StationRampHeightM <= 0.f || !Spline)
	{
		// Flat ring: the generic circle in BuildSpline() is the lap, and the decor still needs its radius.
		// A previous tower build must not leave its ring end or radius behind
		StationRingEndPoint = 0;
		StationTopStartPoint = 0;
		StationTopEndPoint = 0;
		StationRingLengthCm = 0.f;
		StationTowerCm = FVector::ZeroVector;
		StationRingRadiusCm = LengthKm * 100000.f / UE_TWO_PI;
		return false;
	}
	const float TargetCm = LengthKm * 100000.f;
	const float HeightCm = StationRampHeightM * 100.f;
	const float UpCm = StationRampRadiusUpM * 100.f;
	const float DownCm = StationRampRadiusDownM * 100.f;
	// Whole turns only: a fraction would end the helix at an angle that does not meet the spur
	const int32 Turns = FMath::Max(1, FMath::RoundToInt(StationRampTurns));
	const float HelixUpCm = UE_TWO_PI * UpCm * Turns;
	const float HelixDownCm = UE_TWO_PI * DownCm * Turns;
	const float TopCm = UE_PI * (UpCm + DownCm) * 0.5f; // half turn from the inner to the outer helix
	const float GapCm = StationRampGapM * 100.f;
	// The ring opens by this angle on both sides of the tower, so the spurs leave and re-enter tangentially
	constexpr float HalfGapRad = 0.16f;

	auto RingPoint = [](float R, float Angle)
	{
		return FVector2D(R * FMath::Cos(Angle), R * FMath::Sin(Angle));
	};

	// Ring radius from the length that is left after tower and bridges; the bridges grow with the ring, so
	// a few iterations settle it. 27.1: the dives add several kilometres of path on top of that, so the lap
	// comes out longer than LengthKm — the value is the scale the station is built to, not its lap length
	float RingR = TargetCm / UE_TWO_PI;
	FVector2D Tower = FVector2D::ZeroVector;
	for (int32 i = 0; i < 4; ++i)
	{
		Tower = FVector2D(RingR + GapCm, 0.f);
		const float Entry = FVector2D::Distance(RingPoint(RingR, -HalfGapRad), Tower + FVector2D(-UpCm, 0.f));
		const float Exit = FVector2D::Distance(Tower + FVector2D(DownCm, 0.f), RingPoint(RingR, HalfGapRad));
		RingR = (TargetCm - HelixUpCm - HelixDownCm - TopCm - Entry - Exit) / (UE_TWO_PI - 2.f * HalfGapRad);
	}
	// A ramp that eats more than the lap would turn the ring radius negative and the ring inside out
	RingR = FMath::Max(RingR, 10000.f);
	Tower = FVector2D(RingR + GapCm, 0.f);

	auto Add = [this](const FVector2D& P, float Z)
	{
		Spline->AddSplinePoint(FVector(P.X, P.Y, Z), ESplineCoordinateSpace::Local, false);
	};

	// Cubic Hermite from a point with a tangent to another: keeps the curvature continuous where the spur
	// meets ring and helix. The height follows a smoothstep as well, so a spur that climbs leaves both ends
	// without a grade break. BumpCm bows the spur sideways by that much at its middle, without touching the
	// direction at either end: a sin square has a flat top and no slope at 0 and 1
	auto EmitSpur = [&](const FVector2D& From, const FVector2D& FromTangent, const FVector2D& To,
		const FVector2D& ToTangent, float Z0, float Z1, bool bSkipFirst, bool bSkipLast, float BumpCm = 0.f)
	{
		const float Distance = FVector2D::Distance(From, To);
		const FVector2D C1 = From + FromTangent.GetSafeNormal() * Distance / 3.f;
		const FVector2D C2 = To - ToTangent.GetSafeNormal() * Distance / 3.f;
		const FVector2D Side = FVector2D(-(To - From).Y, (To - From).X).GetSafeNormal();
		const int32 Steps = FMath::Max(6, FMath::RoundToInt(Distance / 2000.f)); // one point per 20 m
		for (int32 i = bSkipFirst ? 1 : 0; i < (bSkipLast ? Steps : Steps + 1); ++i)
		{
			const float T = float(i) / Steps;
			const float U = 1.f - T;
			Add(U * U * U * From + 3.f * U * U * T * C1 + 3.f * U * T * T * C2 + T * T * T * To
					+ Side * (BumpCm * FMath::Square(FMath::Sin(UE_PI * T))),
				FMath::Lerp(Z0, Z1, T * T * (3.f - 2.f * T)));
		}
	};

	auto EmitStraight = [&](const FVector2D& From, const FVector2D& To, float Z0, float Z1)
	{
		const int32 Steps = FMath::Max(2, FMath::RoundToInt(FVector2D::Distance(From, To) / 2000.f));
		for (int32 i = 1; i <= Steps; ++i)
		{
			const float T = float(i) / Steps;
			Add(FMath::Lerp(From, To, T), FMath::Lerp(Z0, Z1, T * T * (3.f - 2.f * T)));
		}
	};

	auto EmitArc = [&](const FVector2D& Centre, float Radius, float Angle0, float AngleSpan, float Z0, float Z1)
	{
		const int32 Steps = FMath::Max(8, FMath::RoundToInt(Radius * FMath::Abs(AngleSpan) / 1500.f));
		for (int32 i = 1; i <= Steps; ++i)
		{
			const float T = float(i) / Steps;
			const float Angle = Angle0 + AngleSpan * T;
			Add(Centre + Radius * FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)),
				FMath::Lerp(Z0, Z1, T * T * (3.f - 2.f * T)));
		}
	};

	// 27.1 The lap is not a ring. It follows an irregular outline that wanders between 0.71 and 1.24 times the
	// ring radius, and it leaves that outline StationDives times to dive towards the middle of the station,
	// tear round a loop down there and climb back out. Every dive is a teardrop: it leaves its crossing point
	// X along the leg X-T1, goes round a circle for 180 + 2 beta degrees and comes back through the very same
	// X, so it crosses its own exit leg at an angle of 2 beta and passes it Rise higher up
	constexpr float LoopHeightCm = 1200.f;
	constexpr float DiveTurnRad = 0.3f; // how far round the outline the crossing point of a dive lies
	const float RingSpan = UE_TWO_PI - 2.f * HalfGapRad;
	const int32 Dives = FMath::Max(1, StationDives);
	const float DiveCm = FMath::Max(10000.f, StationDiveRadiusM * 100.f);
	// No two dives alike: a fixed pseudo-random number per dive and property keeps the lap from turning into a
	// rosette, while staying byte-identical on every run. The dives differ in spacing along the outline, in how
	// deep they reach, in the size of the loop at the bottom, in which way the loop turns and in how high the
	// upper pass flies over the lower one
	auto Noise = [](int32 Index, int32 Salt)
	{
		return FMath::Frac(FMath::Sin((Index * 4 + Salt) * 12.9898f) * 43758.5453f);
	};
	// The outline: four harmonics of unrelated periods, none of them tight enough to bend the deck into a
	// hairpin. The two-lobed one stretches the whole lap into an egg, so the dives are not spread over a circle
	// and the lap cannot be mistaken for a rosette. The outline carries on smoothly wherever a dive leaves it,
	// so the lap has no straight runs at all. Towards the ramp opening it fades back to the plain ring radius:
	// the ramps are solved for a ring point, and an outline that bulges out there would leave the spur to the
	// tower no room to reach the helix head-on
	auto OutlineR = [&](float Angle)
	{
		const float Raw = 1.f + 0.16f * FMath::Sin(2.f * Angle + 1.2f) + 0.09f * FMath::Sin(3.f * Angle + 0.7f)
			+ 0.06f * FMath::Sin(5.f * Angle + 2.1f) + 0.03f * FMath::Sin(8.f * Angle + 4.3f);
		const float GapRad = FMath::Abs(FMath::FindDeltaAngleRadians(0.f, Angle));
		const float Open = FMath::Clamp((GapRad - HalfGapRad) / 0.5f, 0.f, 1.f);
		return RingR * FMath::Lerp(1.f, Raw, Open * Open * (3.f - 2.f * Open));
	};
	auto OutlineAt = [&](float Angle) { return RingPoint(OutlineR(Angle), Angle); };
	auto OutlineTangent = [&](float Angle)
	{
		constexpr float H = 0.002f;
		return (OutlineAt(Angle + H) - OutlineAt(Angle - H)).GetSafeNormal();
	};
	auto EmitOutline = [&](float FromAngle, float ToAngle)
	{
		const int32 Steps = FMath::Max(2, FMath::RoundToInt(OutlineR(ToAngle) * (ToAngle - FromAngle) / 2000.f));
		for (int32 i = 1; i <= Steps; ++i)
		{
			Add(OutlineAt(FMath::Lerp(FromAngle, ToAngle, float(i) / Steps)), 0.f);
		}
	};
	TArray<float> ThA, Weight;
	float WeightSum = 0.f;
	for (int32 k = 0; k < Dives; ++k)
	{
		Weight.Add(0.6f + 0.8f * Noise(k, 0));
		WeightSum += Weight.Last();
	}
	float Acc = HalfGapRad;
	for (int32 k = 0; k <= Dives; ++k)
	{
		ThA.Add(Acc);
		if (k < Dives)
		{
			Acc += RingSpan * Weight[k] / WeightSum;
		}
	}
	Add(OutlineAt(HalfGapRad), 0.f); // where the incoming spur hands over to the lap
	for (int32 k = 0; k < Dives; ++k)
	{
		// The dive takes this share of the space between two dives; the outline fills the rest
		const float DiveShare = 0.35f + 0.25f * Noise(k, 11);
		const float DiveEnd = FMath::Lerp(ThA[k], ThA[k + 1], DiveShare);
		// The crossing point X lies ReachCm from the centre. DiveSpan is what the dive has for its two legs and
		// the loop between them: Reach minus a random Bottom, so no loop crawls all the way to the middle. The
		// ratio of legs to loop radius then fixes the angle at which the dive crosses itself
		const FVector2D A = OutlineAt(ThA[k]);
		const float Reach = DiveCm * (0.55f + 0.7f * Noise(k, 4));
		const float Bottom = Reach * (0.1f + 0.3f * Noise(k, 1));
		const float DiveSpan = FMath::Max(13000.f, Reach - Bottom);
		const float TanB = 0.55f + 0.35f * Noise(k, 2);
		const float Leg = DiveSpan / (1.f + TanB);
		const float Rad = DiveSpan - Leg;
		const float Rise = LoopHeightCm * (0.5f + 1.6f * Noise(k, 3));
		const float Turn = DiveTurnRad * (0.6f + 0.9f * Noise(k, 5));
		const float Side = Noise(k, 6) < 0.5f ? -1.f : 1.f; // which way the loop bulges
		const float EntryBump = (0.2f + Noise(k, 7)) * 5000.f * (Noise(k, 8) < 0.5f ? -1.f : 1.f);
		const float ExitBump = (0.2f + Noise(k, 9)) * 5000.f * (Noise(k, 10) < 0.5f ? -1.f : 1.f);
		const FVector2D B = OutlineAt(DiveEnd);
		const FVector2D X = RingPoint(Reach, ThA[k] + Turn);
		const FVector2D V = (X - A).GetSafeNormal();
		const FVector2D T1 = X + V * Leg;
		const FVector2D M = T1 + FVector2D(-V.Y, V.X) * (Rad * Side);
		const FVector2D T2 = X + (T1 - X).GetRotated(FMath::RadiansToDegrees(2.f * FMath::Atan2(Rad, Leg) * Side));
		const float Angle1 = FMath::Atan2(T1.Y - M.Y, T1.X - M.X);
		float Sweep = FMath::FindDeltaAngleRadians(Angle1, FMath::Atan2(T2.Y - M.Y, T2.X - M.X));
		// The loop turns the way it bulges: round the circle the long way in the direction the rider travels,
		// not always counter-clockwise. The other way round is the same arc backwards and leaves T1 against
		// the entry leg
		if (Side * Sweep <= 0.f)
		{
			Sweep += Side * UE_TWO_PI;
		}
		// The dive leaves the outline with a swerve and comes back with another, so the way down and up are
		// not two long drawn arcs
		const int32 DiveFirst = Spline->GetNumberOfSplinePoints(); // the first point of the dive's entry spur
		EmitSpur(A, OutlineTangent(ThA[k]), X, V, 0.f, 0.f, true, false, EntryBump);
		EmitStraight(X, T1, 0.f, Rise * 0.2f);
		EmitArc(M, Rad, Angle1, Sweep, Rise * 0.2f, Rise);
		// The second pass ends exactly over the first one, at the height of the loop
		EmitStraight(T2, X, Rise, Rise);
		EmitSpur(X, (X - T2).GetSafeNormal(), B, OutlineTangent(DiveEnd), Rise, 0.f, true, false, ExitBump);
		StationDivePoints.Add(FIntPoint(DiveFirst, Spline->GetNumberOfSplinePoints() - 1));
		EmitOutline(DiveEnd, ThA[k + 1]);
		UE_LOG(LogTemp, Display,
			TEXT("WL station dive %d: crossing %.0f m from the centre, loop radius %.0f m, crossing angle ")
			TEXT("%.0f deg, upper pass %.0f m, bottom %.0f m from the centre"),
			k + 1, Reach / 100.f, Rad / 100.f, FMath::RadiansToDegrees(2.f * FMath::Atan2(Rad, Leg)), Rise / 100.f,
			(M.Length() - Rad) / 100.f); // how close the circle at the bottom comes to the centre
	}
	// The last ring point, not the next free index: the spur that follows skips its first point, so the index
	// after the ring already lies 22 m up the ramp
	StationRingEndPoint = Spline->GetNumberOfSplinePoints() - 1;

	auto EmitHelix = [&](float Radius, float Angle0, float AngleSpan, float Z0, float Z1, bool bSkipFirst)
	{
		const int32 Steps = FMath::Max(8, FMath::RoundToInt(Radius * FMath::Abs(AngleSpan) / 2000.f));
		for (int32 i = bSkipFirst ? 1 : 0; i <= Steps; ++i)
		{
			const float T = float(i) / Steps;
			const float Angle = Angle0 + AngleSpan * T;
			Add(Tower + Radius * FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)), FMath::Lerp(Z0, Z1, T));
		}
	};

	EmitSpur(OutlineAt(-HalfGapRad), OutlineTangent(-HalfGapRad), Tower + FVector2D(-UpCm, 0.f),
		FVector2D(0.f, -1.f), 0.f, 0.f, true, false);
	EmitHelix(UpCm, UE_PI, UE_TWO_PI * Turns, 0.f, HeightCm, true);

	// Top: a level half turn around the tower that widens from the inner to the outer helix
	StationTopStartPoint = Spline->GetNumberOfSplinePoints();
	const int32 TopSteps = FMath::Max(8, FMath::RoundToInt(TopCm / 2000.f));
	for (int32 i = 1; i <= TopSteps; ++i)
	{
		const float T = float(i) / TopSteps;
		const float Angle = UE_PI + UE_PI * T;
		const float Radius = FMath::Lerp(UpCm, DownCm, T);
		Add(Tower + Radius * FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)), HeightCm);
	}
	StationTopEndPoint = Spline->GetNumberOfSplinePoints() - 1;

	EmitHelix(DownCm, UE_TWO_PI, UE_TWO_PI * Turns, HeightCm, 0.f, true);
	EmitSpur(Tower + FVector2D(DownCm, 0.f), FVector2D(0.f, 1.f), OutlineAt(HalfGapRad),
		OutlineTangent(HalfGapRad), 0.f, 0.f, true, true);

	UE_LOG(LogTemp, Display,
		TEXT("WL station ramp: ring radius %.0f m, helix up %.0f m at r %.0f, down %.0f m at r %.0f, top %.1f m, ")
		TEXT("ring ends at %.0f m, top turn %.0f to %.0f m"),
		RingR / 100.f, HelixUpCm / 100.f, UpCm / 100.f, HelixDownCm / 100.f, DownCm / 100.f, HeightCm / 100.f,
		Spline->GetDistanceAlongSplineAtSplinePoint(StationRingEndPoint) / 100.f,
		Spline->GetDistanceAlongSplineAtSplinePoint(StationTopStartPoint) / 100.f,
		Spline->GetDistanceAlongSplineAtSplinePoint(StationTopEndPoint) / 100.f);
	StationRingRadiusCm = RingR;
	StationTowerCm = FVector(Tower, 0.f);
	return true;
}

// 124: the frame over the start line in place of the gate of the other worlds
bool AWLRoad::AddStationPortal()
{
	FStationPart Portal;
	const FRotator Along = Spline->GetRotationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local);
	Portal.Instances.Add(FTransform(FRotator(0.f, Along.Yaw, 0.f),
		Spline->GetLocationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local) + FVector(0.f, 0.f, DeckTopCm)));
	if (!MakePart(this, StationModel(TEXT("start_portal")), Portal, RootComponent))
	{
		return false;
	}
	// 113.7: between the light bars of the sign block (make_station_models.py start_portal: faces at 0.9 m, free from 6.9 to 7.7 m)
	const FTransform& Gate = Portal.Instances[0];
	const FString Words = WLSettings::T(TEXT("Start / Ziel"));
	WriteSign(Gate.GetLocation() + FVector(0.f, 0.f, 730.f), Gate.Rotator(), 93.f, 520.f, 65.f, Words, Words);
	return true;
}

void AWLRoad::AddStation()
{
	const float Length = Spline->GetSplineLength();
	const float HalfRoadCm = RoadWidthM * 50.f;

	UMaterialInterface* Plating = StationDeckMaterial ? StationDeckMaterial.Get()
		: ColorMaterial(FLinearColor(0.06f, 0.07f, 0.09f), 0.5f);
	UMaterialInterface* Glow = StationGlowMaterial ? StationGlowMaterial.Get()
		: ColorMaterial(FLinearColor(0.2f, 0.75f, 1.f), 0.3f);
	UMaterialInterface* Glass = StationGlassMaterial ? StationGlassMaterial.Get()
		: LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glass.M_Glass"));

	FStationPart Deck;
	Deck.Material = Plating;
	FStationPart Hull; // hull walls of the ring
	Hull.Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_StationHull.M_StationHull")); // 124
	if (!Hull.Material)
	{
		Hull.Material = Plating;
	}
	FStationPart Parapet; // both deck edges, on the ring and on the ramps
	Parapet.Material = Plating;
	FStationPart EdgeLight; // glowing strip on top of both parapets, the deck reads as a lit runway
	EdgeLight.Material = Glow;
	EdgeLight.bShadow = false;
	FStationPart GlassFloor; // 26.2 see-through sections of the outer deck
	GlassFloor.Material = Glass;
	GlassFloor.bShadow = false;
	FStationPart Frame; // steel beams under and between the glass panes
	Frame.Material = Plating;

	// One plate every PlateStepM; the step is the lap length divided by a whole number, so the last plate
	// meets the first without a seam
	const int32 Steps = FMath::Max(1, FMath::RoundToInt(Length / (PlateStepM * 100.f)));
	const float StepCm = Length / Steps;
	// The ring ends where the ramp bridge starts; everything after it is bridge or tower
	const float RingCm = StationRingEndPoint > 0 && StationRingEndPoint < Spline->GetNumberOfSplinePoints()
		? Spline->GetDistanceAlongSplineAtSplinePoint(StationRingEndPoint) : Length;
	// The level top turn, from its first to its last spline point. Its pitch is no criterion: the auto
	// tangents at both junctions are nearly level too, so the first plates of the helices would widen into
	// 12 m slabs hanging off the ramp
	const int32 NumPoints = Spline->GetNumberOfSplinePoints();
	const bool bTopTurn = StationTopEndPoint > StationTopStartPoint && StationTopEndPoint < NumPoints;
	const float TopStartCm = bTopTurn ? Spline->GetDistanceAlongSplineAtSplinePoint(StationTopStartPoint) : Length;
	const float TopEndCm = bTopTurn ? Spline->GetDistanceAlongSplineAtSplinePoint(StationTopEndPoint) : Length;
	// 27.1 The dives into the middle are bridges: 0 inside one, growing outwards. The deck tapers into the
	// bridge width there, and the bridge carries no hull, so it can fly over the deck of the ring below it
	TArray<FVector2D> DiveSpansCm;
	for (const FIntPoint& Span : StationDivePoints)
	{
		if (Span.Y > Span.X && Span.Y < NumPoints)
		{
			DiveSpansCm.Emplace(Spline->GetDistanceAlongSplineAtSplinePoint(Span.X),
				Spline->GetDistanceAlongSplineAtSplinePoint(Span.Y));
		}
	}
	auto DiveEdgeCm = [&](float D)
	{
		float Edge = Length;
		for (const FVector2D& Dive : DiveSpansCm)
		{
			Edge = FMath::Min(Edge, FMath::Max(FMath::Max(Dive.X - D, D - Dive.Y), 0.f));
		}
		return Edge;
	};
	// 27.1 Between the dives and their 30 m tapers the deck stays at full width. Glass arcs and decor place
	// themselves as a share of these stretches, so neither ends up on a bridge. The lap ends in the same taper
	StationWideSpansCm.Reset();
	StationWideCm = 0.f;
	float WideEnd = 0.f;
	for (const FVector2D& Dive : DiveSpansCm)
	{
		if (Dive.X - TaperM * 100.f > WideEnd)
		{
			StationWideSpansCm.Emplace(WideEnd, Dive.X - TaperM * 100.f);
		}
		WideEnd = FMath::Max(WideEnd, Dive.Y + TaperM * 100.f);
	}
	if (WideEnd < RingCm - TaperM * 100.f)
	{
		StationWideSpansCm.Emplace(WideEnd, RingCm - TaperM * 100.f);
	}
	for (const FVector2D& Span : StationWideSpansCm)
	{
		StationWideCm += Span.Y - Span.X;
	}
	// Which share of the full-width deck lies before D. Off that deck a bridge still reads as plain deck here;
	// the glass gate below is what keeps the glass off it
	auto WideShare = [&](float D)
	{
		if (StationWideCm <= 0.f)
		{
			return 1.f;
		}
		float Wide = 0.f;
		for (const FVector2D& Span : StationWideSpansCm)
		{
			Wide += FMath::Clamp(FMath::Min(D, Span.Y) - Span.X, 0.f, Span.Y - Span.X);
		}
		return Wide / StationWideCm;
	};
	// Deck width outside (X) and inside (Y) the asphalt in cm. Ring: wide deck, hull below, and it narrows to the
	// bridge width where a ramp or a dive leaves it. Ramps: a narrow bridge, no hull, otherwise the hull of one turn
	// would hang into the turn below
	auto RingEdgeCm = [&](float D) { return FMath::Min(FMath::Min(D, Length - D), FMath::Min(RingCm - D, DiveEdgeCm(D))); };
	auto Widths = [&](float D)
	{
		if (D >= RingCm)
		{
			return FVector2D((D > TopStartCm && D < TopEndCm ? TopDeckM : StationRampDeckM) * 100.f);
		}
		const float EdgeM = RingEdgeCm(D) / 100.f;
		return FVector2D(WLStation::DeckWidthM(EdgeM, StationRampDeckM, StationDeckOuterM, TaperM),
			WLStation::DeckWidthM(EdgeM, StationRampDeckM, StationDeckInnerM, TaperM)) * 100.f;
	};
	int32 Bulkheads = 0, Ribs = 0;
	bool bHullBefore = false; // 124: a bulkhead closes the hull where it begins and ends
	bool bLounge = false; // the lounge belongs on one plate of the viewing deck, not on every one
	for (int32 i = 0; i < Steps; ++i)
	{
		// The ring turns at a radius of about a kilometre, so 5 m plates fan apart by less than half a metre
		// at its outer edge. The helices have 30 and 46 m: there 5 m plates would leave metre-wide wedges
		// between them, so the bridge and the top turn are built from eight times as many, shorter plates.
		// 27.1 The narrow dive bridges get twice as many, the loops at their bottoms are only 66 to 97 m
		const float StepMidCm = (i + 0.5f) * StepCm;
		// 124: in a taper the deck widens by 90 cm per metre, there eight keep its steps small
		const float StepEdgeCm = RingEdgeCm(StepMidCm);
		const int32 Sub = StepMidCm >= RingCm || (StepEdgeCm > 0.f && StepEdgeCm < TaperM * 100.f) ? 8 : StepEdgeCm <= 0.f ? 2 : 1;
		for (int32 s = 0; s < Sub; ++s)
		{
			const float SubCm = StepCm / Sub;
			const float D = i * StepCm + (s + 0.5f) * SubCm;
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FRotator At = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			// The plate lies in the road's plane: on the ramp it tilts with the slope instead of stepping
			const FRotator Rot(At.Pitch, At.Yaw, 0.f);
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			// The lap runs counter-clockwise, so +Right points at the ring centre: the wide deck lies outward,
			// every piece there is placed with a negative lateral offset
			const float Top = P.Z + DeckTopCm;
			const bool bOnRing = D < RingCm;
			const bool bOnTop = bOnRing ? false : D > TopStartCm && D < TopEndCm;
			const FVector2D Wide = Widths(D);
			const float OuterCm = Wide.X;
			const float InnerCm = Wide.Y;

			auto At2 = [&](float LateralCm, float CenterZ) { return FVector(P.X, P.Y, CenterZ) + Right * LateralCm; };
			auto Plate = [&](TArray<FTransform>& Into, float LateralCm, float WidthM, float CenterZ, float HeightM,
				float LengthM)
			{
				Into.Add(FTransform(Rot, At2(LateralCm, CenterZ), FVector(LengthM, WidthM, HeightM)));
			};

			// A straight box on a curve meets its neighbour only at its own radius: further out it leaves a gap,
			// further in it overlaps. Every piece therefore takes the chord between the two cross-sections of
			// its own lateral offset, measured on the spline itself: a radius estimated from the yaw rate is off
			// by metres where the curve starts or kinks. The wide deck is laid in lanes on top of that, 2 m ones
			// on the viewing deck (24 m wide over a turn of 30 to 46 m) and 5 m ones on the ring
			const float Half = SubCm * 0.5f;
			const float SectionA = FMath::Max(0.f, D - Half);
			const float SectionB = FMath::Min(Length, D + Half);
			const FVector FromP = Spline->GetLocationAtDistanceAlongSpline(SectionA, ESplineCoordinateSpace::Local);
			const FVector FromR = Spline->GetRightVectorAtDistanceAlongSpline(SectionA, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FVector ToP = Spline->GetLocationAtDistanceAlongSpline(SectionB, ESplineCoordinateSpace::Local);
			const FVector ToR = Spline->GetRightVectorAtDistanceAlongSpline(SectionB, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			auto ChordL = [&](float LateralCm)
			{
				return FMath::Max(5.f, FVector::Dist2D(ToP + ToR * LateralCm, FromP + FromR * LateralCm)
					- PlateGapM * 100.f) / 100.f;
			};
			// 124: what runs along the deck edge goes from cross-section to cross-section with shared end points, so
			// it has no gap in a taper or on a slope. LatA/LatB at the two sections, UpCm over the road
			// Only a taper changes the width; elsewhere (the viewing deck widens in one step) both ends take the middle's
			const bool bTaper = bOnRing; // the width is continuous there, and a taper may begin inside a piece
			const FVector2D WideA = bTaper ? Widths(FMath::Min(SectionA, RingCm - 1.f)) : Wide;
			const FVector2D WideB = bTaper ? Widths(FMath::Min(SectionB, RingCm - 1.f)) : Wide;
			auto EdgeBox = [&](TArray<FTransform>& Into, float LatA, float LatB, float UpCm, float HeightM, float ThickM)
			{
				const FVector A = FromP + FromR * LatA;
				const FVector B = ToP + ToR * LatB;
				const FRotator Along = (B - A).Rotation();
				Into.Add(FTransform(FRotator(Along.Pitch, Along.Yaw, 0.f), (A + B) * 0.5f + FVector(0.f, 0.f, UpCm),
					FVector(FVector::Dist(A, B) / 100.f + 0.02f, ThickM, HeightM)));
			};
			// The same on both edges of the deck, InsetCm inside them
			auto BothEdges = [&](TArray<FTransform>& Into, float InsetCm, float UpCm, float HeightM, float ThickM)
			{
				EdgeBox(Into, -(HalfRoadCm + WideA.X - InsetCm), -(HalfRoadCm + WideB.X - InsetCm), UpCm, HeightM, ThickM);
				EdgeBox(Into, HalfRoadCm + WideA.Y - InsetCm, HalfRoadCm + WideB.Y - InsetCm, UpCm, HeightM, ThickM);
			};
			auto DeckStrip = [&](TArray<FTransform>& Into, float LatFromCm, float LatToCm, float CenterZ,
				float HeightM, float LaneWidthCm)
			{
				const float WideCm = LatToCm - LatFromCm;
				const int32 Lanes = FMath::Max(1, FMath::CeilToInt(WideCm / LaneWidthCm));
				for (int32 j = 0; j < Lanes; ++j)
				{
					const float LaneCm = WideCm / Lanes;
					const float Lat = LatFromCm + (j + 0.5f) * LaneCm;
					Plate(Into, Lat, LaneCm / 100.f, CenterZ, HeightM, ChordL(Lat));
				}
			};

			// 26.4 Lounge on the viewing deck: three walls and a band of light, open towards the road, so the
			// rider looks from the top of the tower across the ring
			if (bOnTop && !bLounge)
			{
				bLounge = true;
				// Walls at half height 2 m: a 4 m tall box standing on the deck, 6 m outward of the asphalt
				const float OutCm = HalfRoadCm + 600.f;
				Parapet.Instances.Add(FTransform(Rot, At2(-OutCm, Top + 200.f), FVector(14.f, 0.5f, 4.f)));
				for (const float Side : { -1.f, 1.f })
				{
					Parapet.Instances.Add(FTransform(Rot, At2(-(HalfRoadCm + 300.f), Top + 200.f)
						+ Rot.Vector() * (Side * 725.f), FVector(0.5f, 6.f, 4.f)));
				}
				// The light band sits in the road-facing face of the wall, half of it inside the wall: flush
				// with wall top or wall ends its faces would z-fight with theirs
				EdgeLight.Instances.Add(FTransform(Rot, At2(-(OutCm - 25.f), Top + 340.f), FVector(13.6f, 0.2f, 0.4f)));
			}

			// Deck outside and inside the asphalt (the road and its walkway lie on top). 26.2: three arcs of the
			// outer deck are glass over the void; a steel strip next to the asphalt carries walkway and parapet.
			// 27.1 Only on the full-width deck: a dive bridge is 2.5 m wide, there is no deck to glaze and the
			// steel strip alone would hang over its edge
			constexpr float GlassSolidM = 6.f;
			const float DeckEdgeCm = FMath::Min(FMath::Min(D, RingCm - D), DiveEdgeCm(D));
			const bool bGlass = bOnRing && DeckEdgeCm >= TaperM * 100.f && WLStation::OnGlassDeck(WideShare(D));
			if (bGlass)
			{
				const float SolidCm = GlassSolidM * 100.f;
				// The pane starts past the frame strip's 40 cm, otherwise the two up-facing tops z-fight
				const float PaneCm = OuterCm - SolidCm - ParapetThickM * 50.f - 40.f;
				Plate(Deck.Instances, -(HalfRoadCm + SolidCm * 0.5f), GlassSolidM, Top - PlateThicknessM * 50.f, PlateThicknessM,
					ChordL(-(HalfRoadCm + SolidCm * 0.5f)));
				if (PaneCm > 0.f)
				{
					const float PaneFrom = HalfRoadCm + SolidCm + 40.f;
					const float PaneCentre = PaneFrom + PaneCm * 0.5f;
					// The glass is laid in 6 m lanes as well, each cut to its own radius: one piece would leave
					// a 38 cm slit of void at its outer edge every 5 m
					const int32 Panes = FMath::Max(1, FMath::CeilToInt(PaneCm / 600.f));
					const float PaneW = PaneCm / Panes;
					for (int32 p = 0; p < Panes; ++p)
					{
						const float Lat = -(PaneFrom + (p + 0.5f) * PaneW);
						// Full step length, no gap: the panes form one continuous glass floor between the beams
						GlassFloor.Instances.Add(FTransform(Rot, At2(Lat, Top - 10.f),
							FVector(ChordL(Lat) + PlateGapM, PaneW / 100.f, 0.2f)));
					}
					// A beam across the glass every other plate, and a frame beam along its inner edge
					if (i % 2 == 0)
					{
						Frame.Instances.Add(FTransform(Rot, At2(-PaneCentre, Top - 40.f), FVector(0.9f, PaneCm / 100.f, 0.7f)));
					}
					Plate(Frame.Instances, -(HalfRoadCm + SolidCm + 20.f), 0.4f, Top - 25.f, 0.5f,
						ChordL(-(HalfRoadCm + SolidCm + 20.f)));
				}
			}
			else
			{
				DeckStrip(Deck.Instances, -(HalfRoadCm + FMath::Max(WideA.X, WideB.X)), -HalfRoadCm, Top - PlateThicknessM * 50.f,
					PlateThicknessM, bOnTop ? 200.f : 500.f);
			}
			DeckStrip(Deck.Instances, HalfRoadCm, HalfRoadCm + FMath::Max(WideA.Y, WideB.Y), Top - PlateThicknessM * 50.f, PlateThicknessM,
				bOnTop ? 200.f : 500.f);

			const bool bHull = bOnRing && OuterCm > StationDeckOuterM * 50.f;
			// Its top lies 10 cm under the deck, otherwise the two up-facing faces would z-fight along the edge, and its
			// wall is inset 10 cm: flush side faces would z-fight for the height of the deck slab
			constexpr float HullInsetCm = 10.f;
			const float HullUpCm = DeckTopCm - StationHullDepthM * 50.f - 10.f;
			if (bHull)
			{
				// Hull below the outer and the inner edge, so the ring has a body when seen from the far side
				BothEdges(Hull.Instances, HullWallM * 50.f + HullInsetCm, HullUpCm, StationHullDepthM, HullWallM);
				// 124: relief on both walls, seen from across the ring: two pipes, a rib every 20 m, an airlock every
				// 100 m. The windows are part of the material
				for (const float DownCm : { 400.f, 1500.f })
				{
					BothEdges(Hull.Instances, HullInsetCm - 40.f, DeckTopCm - DownCm, 0.8f, 0.8f);
				}
				auto Every = [&](float EveryCm) { return FMath::FloorToInt(SectionA / EveryCm) != FMath::FloorToInt(SectionB / EveryCm); };
				for (const float Lat : { -(HalfRoadCm + OuterCm), HalfRoadCm + InnerCm })
				{
					const float Out = FMath::Sign(Lat);
					if (Every(2000.f))
					{
						Plate(Hull.Instances, Lat - Out * HullInsetCm, 1.f, P.Z + HullUpCm - 5.f, StationHullDepthM - 0.1f, 1.2f);
						++Ribs;
					}
					if (Every(10000.f))
					{
						Plate(Hull.Instances, Lat + Out * 100.f, 3.f, Top - 1000.f, 6.f, 8.f);
					}
				}
			}
			if (bHull != bHullBefore)
			{
				const FVector2D Ends = WideA; // both cases stand at the first cross-section of this piece
				Hull.Instances.Add(FTransform(FRotator(0.f, At.Yaw, 0.f), FromP + FromR * ((Ends.Y - Ends.X) * 0.5f) + FVector(0.f, 0.f, HullUpCm),
					FVector(HullWallM, (2.f * HalfRoadCm + Ends.X + Ends.Y - 2.f * HullInsetCm) / 100.f, StationHullDepthM)));
				++Bulkheads;
			}
			bHullBefore = bHull;
			while (Hull.Along.Num() < Hull.Instances.Num())
			{
				Hull.Along.Add(D / 100.f);
			}

			// Parapets on both edges of the deck; the rider looks over them into the void
			BothEdges(Parapet.Instances, ParapetThickM * 50.f, DeckTopCm + ParapetHeightM * 50.f, ParapetHeightM, ParapetThickM);
			BothEdges(EdgeLight.Instances, ParapetThickM * 50.f, DeckTopCm + ParapetHeightM * 100.f + 11.f, 0.22f, ParapetThickM * 0.8f);
		}
	}

	MakePart(this, CubeMesh, Deck, RootComponent);
	MakePart(this, CubeMesh, Hull, RootComponent);
	MakePart(this, CubeMesh, Parapet, RootComponent);
	MakePart(this, CubeMesh, EdgeLight, RootComponent);
	MakePart(this, CubeMesh, GlassFloor, RootComponent);
	MakePart(this, CubeMesh, Frame, RootComponent);

	UE_LOG(LogTemp, Display,
		TEXT("WL station: %d deck plates, %d hull parts, %d hull ribs, %d glass panes, %d bulkheads (%.0f m deck, %.0f m void side)"),
		Deck.Instances.Num(), Hull.Instances.Num(), Ribs, GlassFloor.Instances.Num(),
		Bulkheads, StationDeckOuterM, StationDeckInnerM);

	StationRingLengthCm = RingCm;
	StationDivesCm = DiveSpansCm;
	AddStationDives(Plating);
	AddStationTower(Plating, Glow);
	AddStationDecor(Plating, Glow);
}

// 124: what stands along the 9 km without a wide deck: rings round the first dive, a glass tube with plants round the
// second, floating freight beside the third, and arrows of light on the road before each of them and before the ramp
void AWLRoad::AddStationDives(UMaterialInterface* Plating)
{
	StationDrift.Reset();
	const float Length = Spline->GetSplineLength();
	auto At = [this](float D) { return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local); };
	auto RightAt = [this](float D) { return Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D(); };
	auto RotAt = [this](float D) { return Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local); };
	const int32 Points = FMath::Max(1, FMath::RoundToInt(Length / 500.f));
	const float SampleCm = Length / Points;
	TArray<FVector> Lap;
	for (int32 i = 0; i < Points; ++i)
	{
		Lap.Add(At(i * SampleCm));
	}
	int32 RingCount = 0, Skipped = 0, Tubes = 0, PlantCount = 0;

	// Dive 1: rings of 13 m radius every 25 m, their middle 2 m over the deck. The passes of the dive cross 17 m apart, there
	// a ring would stand in the other road
	if (StationDivesCm.Num() > 0)
	{
		FStationPart Frames[2];
		const FVector2D Dive = StationDivesCm[0];
		int32 Slot = 0;
		for (float D = Dive.X + 2500.f; D < Dive.Y; D += 2500.f, ++Slot)
		{
			if (!WLStation::IsClear(Lap, SampleCm, At(D), D, 15000.f, 2200.f, 3000.f))
			{
				++Skipped;
				continue;
			}
			Frames[Slot % 4 == 3].Instances.Add(FTransform(FRotator(0.f, RotAt(D).Yaw, 0.f), At(D) + FVector(0.f, 0.f, 200.f + DeckTopCm)));
			++RingCount;
		}
		MakePart(this, StationModel(TEXT("ring_frame")), Frames[0], RootComponent);
		MakePart(this, StationModel(TEXT("ring_frame_wide")), Frames[1], RootComponent);
	}

	// Dive 2: a glass tube of 10 m radius with a rib over every joint. Its passes cross 25 m apart, so it fits everywhere.
	// Outside is the void, so the plants grow inside, in troughs along the outer side of both parapets
	if (StationDivesCm.Num() > 1)
	{
		const FVector2D Dive = StationDivesCm[1];
		FStationPart GlassPart, Ribs, Troughs;
		GlassPart.bShadow = false;
		Troughs.Material = Plating;
		const int32 Num = FMath::Max(1, FMath::RoundToInt((Dive.Y - Dive.X) / 500.f));
		const float Step = (Dive.Y - Dive.X) / Num;
		const FVector Up(0.f, 0.f, 200.f + DeckTopCm);
		for (int32 i = 0; i <= Num; ++i)
		{
			const float D = Dive.X + i * Step;
			const FRotator Lie(RotAt(D).Pitch, RotAt(D).Yaw, 0.f);
			Ribs.Instances.Add(FTransform(Lie, At(D) + Up));
			if (i == Num)
			{
				break;
			}
			const float Mid = D + Step * 0.5f;
			if (!WLStation::IsClear(Lap, SampleCm, At(Mid), Mid, 15000.f, 2000.f, 2100.f))
			{
				++Skipped;
				continue;
			}
			// The chord at the outer side of the bend, or the pieces open there
			float Chord = 0.f;
			for (const float Side : { -1.f, 1.f })
			{
				const FVector A = At(D) + RightAt(D) * (Side * 1000.f), B = At(D + Step) + RightAt(D + Step) * (Side * 1000.f);
				Chord = FMath::Max(Chord, FVector::Dist(A, B));
				const FVector C = At(D) + RightAt(D) * (Side * 830.f), E = At(D + Step) + RightAt(D + Step) * (Side * 830.f);
				Troughs.Instances.Add(FTransform((E - C).Rotation(), (C + E) * 0.5f + FVector(0.f, 0.f, 10.f + DeckTopCm),
					FVector(FVector::Dist(C, E) / 100.f + 0.02f, 1.2f, 0.8f)));
			}
			GlassPart.Instances.Add(FTransform(FRotator(RotAt(Mid).Pitch, RotAt(Mid).Yaw, 0.f), (At(D) + At(D + Step)) * 0.5f + Up, FVector(Chord / 500.f, 1.f, 1.f)));
			++Tubes;
		}
		MakePart(this, StationModel(TEXT("tube_glass")), GlassPart, RootComponent);
		MakePart(this, StationModel(TEXT("tube_rib")), Ribs, RootComponent);
		MakePart(this, CubeMesh, Troughs, RootComponent);

#define WL_PLANT(Set, Name) TEXT("/Game/PolyHaven/Models/" Set "/StaticMeshes/" Name "." Name)
		const TCHAR* const Plants[] = {
			WL_PLANT("fern_02", "fern_02_a"), WL_PLANT("fern_02", "fern_02_c"), WL_PLANT("fern_02", "fern_02_d"),
			WL_PLANT("calathea_orbifolia_01", "calathea_orbifolia_01_a"), WL_PLANT("calathea_orbifolia_01", "calathea_orbifolia_01_c"),
			WL_PLANT("calathea_orbifolia_01", "calathea_orbifolia_01_e"),
			WL_PLANT("anthurium_botany_01", "anthurium_botany_01_a"), WL_PLANT("anthurium_botany_01", "anthurium_botany_01_c") };
#undef WL_PLANT
		FStationPart Beds[UE_ARRAY_COUNT(Plants)];
		FRandomStream Rng(Seed * 307 + 11);
		for (float D = Dive.X + 200.f; D < Dive.Y; D += 250.f)
		{
			for (const float Side : { -1.f, 1.f })
			{
				const int32 Kind = Rng.RandRange(0, UE_ARRAY_COUNT(Plants) - 1);
				const float Yaw = Rng.FRandRange(0.f, 360.f), Size = Rng.FRandRange(1.2f, 2.2f);
				const float Lateral = Rng.FRandRange(805.f, 850.f);
				Beds[Kind].Instances.Add(FTransform(FRotator(0.f, Yaw, 0.f), At(D) + RightAt(D) * (Side * Lateral) + FVector(0.f, 0.f, 48.f + DeckTopCm), FVector(Size)));
				++PlantCount;
			}
		}
		for (int32 Kind = 0; Kind < UE_ARRAY_COUNT(Plants); ++Kind)
		{
			Beds[Kind].bShadow = false;
			Beds[Kind].CullCm = 12000.f;
			MakePart(this, LoadObject<UStaticMesh>(nullptr, Plants[Kind]), Beds[Kind], RootComponent);
		}
	}

	// Dive 3: no gravity beside the open bridge. PoseStationMoving moves the pieces, so plain instances without a tree
	if (StationDivesCm.Num() > 2)
	{
		const FVector2D Dive = StationDivesCm[2];
		struct FKind
		{
			UStaticMesh* Mesh;
			UMaterialInterface* Material;
			int32 Count;
			FVector2D SizeCm; // longest side; 0 = real size
			float CullCm;
		};
		const FKind Kinds[] = {
			{ StationModel(TEXT("cargo_container")), nullptr, 14, FVector2D::ZeroVector, 0.f },
			{ LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Quaternius/SciFi/Prop_Crate3/StaticMeshes/Prop_Crate3.Prop_Crate3")), nullptr, 30, FVector2D(60.0, 100.0), 25000.f },
			{ LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
				LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glass.M_Glass")), 28, FVector2D(10.0, 35.0), 15000.f },
			{ StationModel(TEXT("drink_bottle")), nullptr, 14, FVector2D(25.0, 50.0), 15000.f },
		};
		FRandomStream Rng(Seed * 311 + 13);
		for (const FKind& Kind : Kinds)
		{
			if (!Kind.Mesh)
			{
				continue;
			}
			const bool bFar = Kind.CullCm <= 0.f;
			UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Kind.Mesh);
			if (Kind.Material)
			{
				Comp->SetMaterial(0, Kind.Material);
			}
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			if (!bFar)
			{
				Comp->SetCullDistances(Kind.CullCm * 0.8f, Kind.CullCm);
			}
			Comp->SetupAttachment(RootComponent);
			const float Longest = 2.f * FMath::Max(Kind.Mesh->GetBounds().BoxExtent.GetMax(), 1.0);
			int32 Placed = 0;
			for (int32 Try = 0; Try < Kind.Count * 4 && Placed < Kind.Count; ++Try)
			{
				// The far ones spread evenly, the small ones by chance
				const float Share = bFar ? (Placed + Rng.FRandRange(0.2f, 0.8f)) / Kind.Count : Rng.FRandRange(0.02f, 0.98f);
				const float D = FMath::Lerp(Dive.X, Dive.Y, Share);
				const float Side = Rng.FRand() < 0.5f ? -1.f : 1.f;
				const float Lateral = bFar ? Rng.FRandRange(2500.f, 6000.f) : Rng.FRandRange(870.f, 1600.f);
				const float Height = bFar ? Rng.FRandRange(-1200.f, 1400.f) : Rng.FRandRange(50.f, 600.f);
				const float Scale = bFar ? 1.f : Rng.FRandRange(Kind.SizeCm.X, Kind.SizeCm.Y) / Longest;
				const FVector Home(0.f, Side * Lateral, Height);
				const FTransform Frame(FRotator(0.f, RotAt(D).Yaw, 0.f), At(D));
				if (!WLStation::IsClear(Lap, SampleCm, Frame.TransformPosition(Home), D, 0.f, bFar ? 1800.f : 780.f, bFar ? 1500.f : 700.f))
				{
					continue;
				}
				StationDrift.Add({ Comp, Placed, StationDrift.Num() + 1, Frame, Home, Scale, bFar });
				Comp->AddInstance(FTransform(FQuat::Identity, Frame.TransformPosition(Home), FVector(Scale)));
				++Placed;
			}
			Comp->RegisterComponent();
		}
	}

	// Two bars every 8 m, 8 mm over the road; M_Chevron runs a light over them, away from the rider (TickStation)
	FStationPart Chevrons;
	Chevrons.Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Chevron.M_Chevron"));
	Chevrons.bShadow = false;
	Chevrons.CullCm = 30000.f;
	auto Arrows = [&](float FromCm)
	{
		for (float D = FromCm; D < FromCm + 10000.f; D += 800.f)
		{
			const FQuat Frame = Spline->GetQuaternionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			for (const float Side : { -1.f, 1.f })
			{
				const FQuat Bar = Frame * FQuat(FVector::UpVector, FMath::DegreesToRadians(Side * 38.f));
				Chevrons.Instances.Add(FTransform(Bar, At(D) + FVector(0.f, 0.f, 0.6f) + Bar.RotateVector(FVector(0.f, Side * 130.f, 0.f)), FVector(0.35f, 2.6f, 0.004f)));
				Chevrons.Along.Add(D / 100.f);
			}
		}
	};
	if (Chevrons.Material)
	{
		Arrows(2000.f); // the first dive begins at the start line
		for (int32 i = 1; i < StationDivesCm.Num(); ++i)
		{
			Arrows(StationDivesCm[i].X - 12000.f);
		}
		if (StationRingLengthCm < Length)
		{
			Arrows(StationRingLengthCm - 12000.f);
		}
		MakePart(this, CubeMesh, Chevrons, RootComponent);
	}
	UE_LOG(LogTemp, Display, TEXT("WL station dives: %d ring frames (%d skipped at crossings), %d tube segments, %d plants, %d drifting, %d chevrons"),
		RingCount, Skipped, Tubes, PlantCount, StationDrift.Num(), Chevrons.Instances.Num() / 2);
}

// 124: the shaft inside the ramp tower with three lifts on its outside. Without a bridge to the road: it would cut the helix
void AWLRoad::AddStationTower(UMaterialInterface* Plating, UMaterialInterface* Glow)
{
	for (TObjectPtr<UStaticMeshComponent>& Cabin : StationCabins)
	{
		Cabin = nullptr;
	}
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (StationTowerCm.IsZero() || !Cylinder)
	{
		return;
	}
	auto Add = [this](UStaticMesh* Mesh, UMaterialInterface* Material, const FTransform& At, USceneComponent* Parent)
	{
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Mesh);
		Comp->SetMaterial(0, Material);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetupAttachment(Parent);
		Comp->RegisterComponent();
		Comp->SetRelativeTransform(At);
		return Comp;
	};
	// Radius 8 m from -24 to 50 m; the viewing deck begins 13 m from the middle
	UMaterialInterface* Wall = Plating;
	if (UMaterialInterface* Hull = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_StationHull.M_StationHull")))
	{
		UMaterialInstanceDynamic* Round = UMaterialInstanceDynamic::Create(Hull, this);
		Round->SetScalarParameterValue(TEXT("RoundM"), 17.f * 88.f / 29.f); // 17 whole windows round the shaft, 51.6 of 50.3 m
		Wall = Round;
	}
	Add(Cylinder, Wall, FTransform(FQuat::Identity, StationTowerCm + FVector(0.f, 0.f, 1300.f), FVector(16.f, 16.f, 74.f)), RootComponent);
	FStationPart Collars, Lines;
	Collars.Material = Plating;
	Lines.Material = Glow;
	Lines.bShadow = false;
	for (int32 i = 0; i < 7; ++i)
	{
		Collars.Instances.Add(FTransform(FQuat::Identity, StationTowerCm + FVector(0.f, 0.f, -2000.f + i * 1100.f), FVector(19.f, 19.f, 0.8f)));
	}
	Collars.Instances.Add(FTransform(FQuat::Identity, StationTowerCm + FVector(0.f, 0.f, 5700.f), FVector(0.5f, 0.5f, 14.f))); // antenna
	for (int32 i = 0; i < 6; ++i)
	{
		const FRotator Turn(0.f, i * 60.f, 0.f);
		Lines.Instances.Add(FTransform(Turn, StationTowerCm + Turn.Vector() * 960.f + FVector(0.f, 0.f, 1300.f), FVector(0.2f, 0.2f, 74.f)));
	}
	Lines.Instances.Add(FTransform(FQuat::Identity, StationTowerCm + FVector(0.f, 0.f, 6430.f), FVector(0.7f)));
	MakePart(this, Cylinder, Collars, RootComponent);
	MakePart(this, CubeMesh, Lines, RootComponent);
	for (int32 i = 0; i < UE_ARRAY_COUNT(StationCabins); ++i)
	{
		const FRotator Turn(0.f, 30.f + i * 120.f, 0.f); // between the lines of light
		StationCabins[i] = Add(CubeMesh, Plating, FTransform(Turn, StationTowerCm + Turn.Vector() * 1080.f, FVector(2.4f, 2.4f, 3.f)), RootComponent);
		// The lit window on the outer face, in shares of the cabin
		Add(CubeMesh, Glow, FTransform(FQuat::Identity, FVector(50.f, 0.f, 8.f), FVector(0.03f, 0.75f, 0.35f)), StationCabins[i])->SetCastShadow(false);
	}
}

void AWLRoad::TickStation(float LapPositionCm)
{
	if (!bStation || LapPositionCm < 0.f)
	{
		return;
	}
	static TWeakObjectPtr<UMaterialParameterCollection> Station;
	static bool bSearched = false; // once: missing content must not cost a search per frame
	if (!Station.IsValid() && !bSearched)
	{
		Station = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Station.MPC_Station"));
		bSearched = !Station.IsValid();
	}
	if (Station.IsValid())
	{
		// Twice his way: the light runs away from the rider at his own speed and stands when he stands
		UKismetMaterialLibrary::SetScalarParameterValue(this, Station.Get(), TEXT("Run"), 2.f * LapPositionCm / 100.f);
	}
}

// 26.5/26.6 What makes the station a place: fusion reactors along the deck with lasers into space, a hangar
// with parked ships and droids, freight on the inner deck, and ships that circle the station.
void AWLRoad::AddStationDecor(UMaterialInterface* Plating, UMaterialInterface* Glow)
{
	const float HalfRoadCm = RoadWidthM * 50.f;
	const float RingCm = StationRingLengthCm > 0.f ? StationRingLengthCm : Spline->GetSplineLength();
	UMaterialInterface* Plasma = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Plasma.M_Plasma"));
	UMaterialInterface* Hull = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Hull.M_Hull"));
	OrbitShips.Reset();
	DeckRovers.Reset();
	StationReactors.Reset();

	// A point on the lap with its lateral and tangent direction; everything on the ring places itself from it
	struct FPlace
	{
		FVector P;
		FVector Right;   // +Right points towards the ring centre, the deck and the hangar lie there
		FVector Tangent;
		float Yaw = 0.f;
	};
	// 27.1 A dive is a narrow bridge over the void: a reactor, a hangar or a lorry cannot stand there. Every
	// fraction below is a share of the full-width deck (StationWideSpansCm), spread over the whole lap instead
	// of a single point, so nothing stands on a bridge and no two pieces land on the same spot
	auto Place = [this, RingCm](float Fraction)
	{
		const float D = StationWideSpansCm.IsEmpty() ? RingCm * FMath::Clamp(Fraction, 0.f, 1.f)
			: WLStation::SpanDistance(Fraction, StationWideSpansCm);
		FPlace Out;
		Out.P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		Out.Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		Out.Tangent = Spline->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		Out.Yaw = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw;
		return Out;
	};

	// A lamp without shadows. Point lights, not directional ones: WLDayNight takes the brightest priority as the sun
	auto AddLamp = [this](const FVector& Loc, const FLinearColor& Color, float Candelas, float RadiusCm, float DrawCm = 0.f)
	{
		UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetIntensityUnits(ELightUnits::Candelas);
		Lamp->SetIntensity(Candelas);
		Lamp->SetAttenuationRadius(RadiusCm);
		Lamp->SetLightColor(Color);
		Lamp->SetCastShadows(false);
		Lamp->MaxDrawDistance = DrawCm;
		Lamp->MaxDistanceFadeRange = 8000.f;
		Lamp->SetupAttachment(RootComponent);
		Lamp->RegisterComponent();
		Lamp->SetRelativeLocation(Loc);
	};

	// 26.5 Fusion reactors on the outer edge of the deck: four pillars around a pulsing plasma core, two magnet
	// coils, and a laser that leaves the cap straight up into space
	constexpr float ReactorHeightM = 34.f;
	constexpr float BeamLengthM = 600.f;
	FStationPart Shell;
	Shell.Material = Plating;
	FStationPart Core;
	Core.Material = Plasma ? Plasma : Glow;
	Core.bShadow = false;
	FStationPart Beams;
	Beams.Material = Glow;
	Beams.bShadow = false;

	// 87.6 a kit column stands on each reactor corner; its own material replaces the box pillars
	UStaticMesh* ColumnMesh = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Quaternius/SciFi/Column_Large_Straight/StaticMeshes/Column_Large_Straight.Column_Large_Straight"));
	const float ColumnScale = ColumnMesh && ColumnMesh->GetBounds().BoxExtent.Z > 1.f
		? ReactorHeightM * 100.f / (2.f * ColumnMesh->GetBounds().BoxExtent.Z) : 1.f;
	const float ColumnFoot = ColumnMesh ? -(ColumnMesh->GetBounds().Origin.Z - ColumnMesh->GetBounds().BoxExtent.Z) * ColumnScale : 0.f;

	FStationPart Columns;
	for (const float Fraction : WLStation::ReactorShares)
	{
		const FPlace Spot = Place(Fraction);
		FVector Base = Spot.P - Spot.Right * (HalfRoadCm + (StationDeckOuterM - 9.f) * 100.f);
		Base.Z += DeckTopCm;
		const FRotator Rot(0.f, Spot.Yaw, 0.f);
		auto Box = [&](FStationPart& Part, float Along, float Out, float Up, const FVector& Size)
		{
			Part.Instances.Add(FTransform(Rot,
				Base + Spot.Tangent * (Along * 100.f) + Spot.Right * (Out * 100.f) + FVector(0.f, 0.f, Up * 100.f), Size));
		};
		Box(Shell, 0.f, 0.f, 1.f, FVector(14, 14, 2)); // base slab, clear of the parapet 34 m out
		for (const float Along : { -5.5f, 5.5f })
		{
			for (const float Out : { -5.5f, 5.5f })
			{
				if (ColumnMesh)
				{
					Columns.Instances.Add(FTransform(Rot,
						Base + Spot.Tangent * (Along * 100.f) + Spot.Right * (Out * 100.f) + FVector(0.f, 0.f, ColumnFoot),
						FVector(ColumnScale)));
				}
				else
				{
					Box(Shell, Along, Out, ReactorHeightM * 0.5f, FVector(3, 3, ReactorHeightM)); // pillars
				}
			}
		}
		// The core is seven plasma segments with a glowing containment ring above each of the first six: one
		// 28 m slab reads as a lit wall, the rings make it a tower against the black of space and keep the
		// emitter on top clear
		for (int32 Seg = 0; Seg < 7; ++Seg)
		{
			Box(Core, 0.f, 0.f, 3.8f + Seg * 4.4f, FVector(5.2f, 5.2f, 3.6f));
			if (Seg < 6)
			{
				Box(Beams, 0.f, 0.f, 6.f + Seg * 4.4f, FVector(6.4f, 6.4f, 0.5f));
			}
		}
		for (const float Up : { 12.f, 24.f })
		{
			Box(Shell, 0.f, 6.6f, Up, FVector(16, 3, 2.4)); // magnet coils around the core
			Box(Shell, 0.f, -6.6f, Up, FVector(16, 3, 2.4));
			Box(Shell, 6.6f, 0.f, Up, FVector(3, 16, 2.4));
			Box(Shell, -6.6f, 0.f, Up, FVector(3, 16, 2.4));
		}
		Box(Shell, 0.f, 0.f, ReactorHeightM - 0.5f, FVector(14, 14, 2)); // cap
		Box(Beams, 0.f, 0.f, ReactorHeightM - 1.5f, FVector(8, 8, 1.0)); // emitter on the cap
		Box(Beams, 0.f, 0.f, ReactorHeightM + BeamLengthM * 0.5f, FVector(2.2, 2.2, BeamLengthM));
		// 124: the plasma lights the deck on the road side of the pillars
		AddLamp(Base + Spot.Right * 900.f + FVector(0.f, 0.f, 900.f), FLinearColor(0.35f, 0.65f, 1.f), 1500.f, 6000.f, 45000.f);
		StationReactors.Add(Base + FVector(0.f, 0.f, ReactorHeightM * 50.f));
	}
	MakePart(this, ColumnMesh, Columns, RootComponent);

	// 26.6 Hangar on a platform off the inner edge of the deck, its gate open towards the deck
	constexpr float HangarWidthM = 46.f;
	constexpr float HangarDepthM = 34.f;
	constexpr float HangarHeightM = 15.f;
	const FPlace Dock = Place(WLStation::HangarShare);
	const float EdgeCm = HalfRoadCm + StationDeckInnerM * 100.f; // the narrow side is inward
	FVector DockBase = Dock.P + Dock.Right * (EdgeCm + HangarDepthM * 50.f);
	DockBase.Z = Dock.P.Z + DeckTopCm;
	const FRotator DockRot(0.f, Dock.Yaw, 0.f);
	FStationPart DockParts;
	DockParts.Material = Plating;
	FStationPart DockGlow;
	DockGlow.Material = Glow;
	DockGlow.bShadow = false;
	auto DockBox = [&](FStationPart& Part, float Along, float Out, float Up, const FVector& Size)
	{
		Part.Instances.Add(FTransform(DockRot,
			DockBase + Dock.Tangent * (Along * 100.f) + Dock.Right * (Out * 100.f) + FVector(0.f, 0.f, Up * 100.f), Size));
	};
	DockBox(DockParts, 0.f, 0.f, -0.8f, FVector(HangarWidthM, HangarDepthM, 1.6)); // platform, top at deck level
	DockBox(DockParts, 0.f, HangarDepthM * 0.5f, HangarHeightM * 0.5f, FVector(HangarWidthM, 1.4, HangarHeightM));
	DockBox(DockParts, HangarWidthM * 0.5f, 0.f, HangarHeightM * 0.5f, FVector(1.4, HangarDepthM, HangarHeightM));
	DockBox(DockParts, -HangarWidthM * 0.5f, 0.f, HangarHeightM * 0.5f, FVector(1.4, HangarDepthM, HangarHeightM));
	// No roof: the rider has to see the parked ships from the deck

	// Pillars down from the platform corners, past the hull of the deck
	for (const float Along : { -1.f, 1.f })
	{
		for (const float Out : { -1.f, 1.f })
		{
			DockBox(DockParts, Along * (HangarWidthM * 0.5f - 2.f), Out * (HangarDepthM * 0.5f - 2.f), -10.f,
				FVector(2.2, 2.2, 18));
		}
	}
	// Glowing gate frame around the open side
	DockBox(DockGlow, HangarWidthM * 0.5f, -HangarDepthM * 0.5f, HangarHeightM * 0.5f, FVector(1, 1, HangarHeightM));
	DockBox(DockGlow, -HangarWidthM * 0.5f, -HangarDepthM * 0.5f, HangarHeightM * 0.5f, FVector(1, 1, HangarHeightM));
	DockBox(DockGlow, 0.f, -HangarDepthM * 0.5f, HangarHeightM - 1.f, FVector(HangarWidthM, 1, 1));
	// Lit wall tops and floor strips inside, so the hangar reads as a building from the deck
	DockBox(DockGlow, 0.f, HangarDepthM * 0.5f, HangarHeightM + 0.3f, FVector(HangarWidthM, 1.2, 0.6));
	for (const float Along : { -1.f, 1.f })
	{
		DockBox(DockGlow, Along * HangarWidthM * 0.5f, 0.f, HangarHeightM + 0.3f, FVector(1.2, HangarDepthM, 0.6));
		DockBox(DockGlow, Along * (HangarWidthM * 0.5f - 6.f), 0.f, 0.03f, FVector(1.2, HangarDepthM - 4.f, 0.08)); // 124: flush, a ship parks over it
	}

	MakePart(this, CubeMesh, Shell, RootComponent);
	MakePart(this, CubeMesh, Core, RootComponent);
	MakePart(this, CubeMesh, Beams, RootComponent);
	MakePart(this, CubeMesh, DockParts, RootComponent);
	MakePart(this, CubeMesh, DockGlow, RootComponent);

	// Imported kit mesh at a target length, its lowest point on Loc.Z; keeps the mesh's own material
	auto KitParts = [this](const TCHAR* Path, float LengthM, TConstArrayView<FVector4> LocYaws)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path);
		if (!Mesh)
		{
			return;
		}
		const FBoxSphereBounds Bounds = Mesh->GetBounds();
		const float Longest = 2.f * FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y);
		const float Scale = Longest > 1.f ? LengthM * 100.f / Longest : 1.f;
		FStationPart Part;
		for (const FVector4& At : LocYaws)
		{
			Part.Instances.Add(FTransform(FRotator(0.f, At.W, 0.f),
				FVector(At.X, At.Y, At.Z - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale), FVector(Scale)));
		}
		MakePart(this, Mesh, Part, RootComponent);
	};
	auto KitPart = [&KitParts](const TCHAR* Path, float LengthM, const FVector& Loc, float Yaw)
	{
		KitParts(Path, LengthM, { FVector4(Loc, Yaw) });
	};
	// 124: one of our own models, real size
	auto OwnPart = [this](const TCHAR* Name, const FVector& Loc, float Yaw)
	{
		FStationPart Part;
		Part.Instances.Add(FTransform(FRotator(0.f, Yaw, 0.f), Loc));
		return MakePart(this, StationModel(Name), Part, RootComponent) != nullptr;
	};
	// 87.6 the metal-plate wall lines the three inside faces of the hangar at the kit's own 4 x 1 m panel:
	// 11 x 15 on the back wall, 8 x 15 on each side. One HISM for all of them
	UStaticMesh* PanelMesh = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Quaternius/SciFi/ShortWall_MetalPlates_Straight/StaticMeshes/ShortWall_MetalPlates_Straight.ShortWall_MetalPlates_Straight"));
	if (PanelMesh)
	{
		const FBoxSphereBounds PB = PanelMesh->GetBounds();
		const float PanelScale = PB.BoxExtent.Y > 1.f ? 400.f / (2.f * PB.BoxExtent.Y) : 1.f;
		const float PanelLength = 2.f * PB.BoxExtent.Y * PanelScale; // 4 m along the wall
		const float PanelHeight = 2.f * PB.BoxExtent.Z * PanelScale; // 1 m, so the rows stack without a gap
		FStationPart Panels;
		// Start is the plane the panels show, not the instance pivot: the kit exports the wall 2 m behind the
		// pivot (local X = Origin.X), so every instance moves by that offset or sits inside the cube wall
		auto PanelWall = [&](const FVector& Start, const FVector& Run, int32 Count, float Yaw)
		{
			const FRotator WallRot(0.f, Yaw, 0.f);
			const FVector Pivot = Start - WallRot.Vector() * (PB.Origin.X * PanelScale);
			for (int32 Col = 0; Col < Count; ++Col)
			{
				for (int32 Row = 0; Row < 15; ++Row)
				{
					// Start is the first panel's edge: the mesh is centred in Y, so its middle sits half a panel in
					Panels.Instances.Add(FTransform(WallRot,
						Pivot + Run * ((Col + 0.5f) * PanelLength) + FVector(0.f, 0.f, Row * PanelHeight),
						FVector(PanelScale)));
				}
			}
		};
		// back wall (inner face at out +16.3 m) and the two side walls (inner faces at along +-22.3 m)
		PanelWall(DockBase + Dock.Right * 1630.f - Dock.Tangent * 2200.f, Dock.Tangent, 11, Dock.Yaw - 90.f);
		PanelWall(DockBase - Dock.Tangent * 2230.f - Dock.Right * 1600.f, Dock.Right, 8, Dock.Yaw);
		PanelWall(DockBase + Dock.Tangent * 2230.f - Dock.Right * 1600.f, Dock.Right, 8, Dock.Yaw + 180.f);
		MakePart(this, PanelMesh, Panels, RootComponent);
	}
	StationPad = DockBase + Dock.Tangent * 300.f + FVector(0.f, 0.f, 6.f);
	OwnPart(TEXT("landing_pad"), DockBase + Dock.Tangent * 300.f, Dock.Yaw); // 124
	const FVector DockIn = -Dock.Right * (HangarDepthM * 30.f); // a third of the way into the hangar
	KitPart(TEXT("/Game/SpaceKit/Spaceship-Jqfed124pQ/StaticMeshes/Spaceship-Jqfed124pQ.Spaceship-Jqfed124pQ"),
		12.f, DockBase + DockIn - Dock.Tangent * 1350.f, Dock.Yaw);
	// 124: the second ship is out when the lap begins; TickStationDock lets it land and leave
	StationDockIn = Dock.Right;
	StationDockYaw = Dock.Yaw + 20.f;
	if (UStaticMesh* Ship = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/SpaceKit/Spaceship-VSxUAFhzbA/StaticMeshes/Spaceship-VSxUAFhzbA.Spaceship-VSxUAFhzbA")))
	{
		const FBoxSphereBounds Bounds = Ship->GetBounds();
		const float Scale = 1200.f / (2.f * FMath::Max3(Bounds.BoxExtent.X, Bounds.BoxExtent.Y, 1.0));
		StationShipLiftCm = -(Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale;
		StationShip = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		StationShip->SetStaticMesh(Ship);
		if (Hull)
		{
			StationShip->SetMaterial(0, Hull);
		}
		StationShip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		StationShip->SetCastShadow(false);
		StationShip->SetupAttachment(RootComponent);
		StationShip->RegisterComponent();
		StationShip->SetRelativeScale3D(FVector(Scale));
		StationShip->SetVisibility(false);
	}
	// 87.6 freight crates from the kit along the side wall, so the hangar reads as a loading bay. The row
	// stays inside the 23 m half width of the 46 m platform, off the landing pad
	for (int32 Crate = 0; Crate < 4; ++Crate)
	{
		KitPart(TEXT("/Game/Quaternius/SciFi/Prop_Crate3/StaticMeshes/Prop_Crate3.Prop_Crate3"), 2.f,
			DockBase + Dock.Tangent * (1200.f + Crate * 260.f) + Dock.Right * 1000.f, Dock.Yaw + Crate * 18.f);
	}
	// Equipment on the platform beside the hangar
	const FVector Yard = DockBase + Dock.Right * (HangarDepthM * 50.f - 300.f);
	KitPart(TEXT("/Game/SpaceKit/Solar_Panel_Structure/StaticMeshes/Solar_Panel_Structure.Solar_Panel_Structure"),
		6.f, Yard - Dock.Tangent * 1600.f, Dock.Yaw);
	KitPart(TEXT("/Game/SpaceKit/Roof_Antenna/StaticMeshes/Roof_Antenna.Roof_Antenna"),
		4.f, Yard + Dock.Tangent * 1600.f, Dock.Yaw + 90.f);

	// 26.6 Outposts on the outer deck: a dome as a viewing cupola, house pods, plants, a solar array and a
	// radar, so the deck reads as a place and not as a road in space. Their fractions stay off the glass arcs
	// and off the reactors and the hangar dock
	struct FKitDecor
	{
		const TCHAR* Path;
		float SizeM;
		float Share;
		float OutCm;
		float AlongCm;
		float Yaw;
	};
	const FKitDecor Decor[] = {
		{ TEXT("/Game/SpaceKit/House_Open/StaticMeshes/House_Open.House_Open"), 5.f, 0.26f, 2500.f, 2100.f, 90.f },
		{ TEXT("/Game/SpaceKit/Tree_Spiral/StaticMeshes/Tree_Spiral.Tree_Spiral"), 1.6f, // 124: 3 m high, no yellow plant
			 0.26f, 1000.f, -1200.f, 0.f },
		{ TEXT("/Game/SpaceKit/Plant/StaticMeshes/Plant.Plant"), 2.f, 0.26f, 1100.f, 900.f, 30.f },
		{ TEXT("/Game/SpaceKit/Solar_Panel_Structure/StaticMeshes/Solar_Panel_Structure.Solar_Panel_Structure"), 4.5f, 0.26f, 2100.f, -2300.f, 0.f },
		{ TEXT("/Game/SpaceKit/House_Pod/StaticMeshes/House_Cylinder.House_Cylinder"), 5.f, 0.65f, 2300.f, 0.f, 20.f },
		{ TEXT("/Game/SpaceKit/Solar_Panel_Ground/StaticMeshes/Solar_Panel_Ground.Solar_Panel_Ground"), 1.6f, 0.65f, 900.f, -1500.f, 0.f },
		{ TEXT("/Game/SpaceKit/Plant-VwXvoIpCHP/StaticMeshes/Plant-VwXvoIpCHP.Plant-VwXvoIpCHP"), 3.f, 0.65f, 1000.f, 1500.f, 0.f },
		{ TEXT("/Game/SpaceKit/Roof_Radar/StaticMeshes/Roof_Radar.Roof_Radar"), 3.f, 0.65f, 2400.f, 1400.f, 45.f },
		// 124: a base with a corridor to its house, 60 m after the start
		{ TEXT("/Game/SpaceKit/Base_Large/StaticMeshes/Base_Large.Base_Large"), 9.f, 0.02f, 2100.f, 0.f, 0.f },
		{ TEXT("/Game/SpaceKit/Connector/StaticMeshes/Connector.Connector"), 4.f, 0.02f, 2100.f, 630.f, 0.f },
		{ TEXT("/Game/SpaceKit/House_Long/StaticMeshes/House_Long.House_Long"), 7.f, 0.02f, 2100.f, 1170.f, 90.f },
		{ TEXT("/Game/SpaceKit/Roof_Radar/StaticMeshes/Roof_Radar.Roof_Radar"), 3.f, 0.02f, 2600.f, -900.f, 0.f },
		// 87.5 regolith from the surface below, scanned moon rocks set out between the pods like a rock garden
		// (moon_rock_01 ships its LODs as nodes, so its mesh is moon_rock_01_LOD0; the others are named after the file)
#define WL_MOON_ROCK(N) TEXT("/Game/PolyHaven/Models/moon_rock_0" #N "/StaticMeshes/moon_rock_0" #N ".moon_rock_0" #N)
		{ WL_MOON_ROCK(3), 1.6f, 0.02f, 1400.f, -600.f, 60.f },
		{ WL_MOON_ROCK(3), 1.8f, 0.26f, 1300.f, 400.f, 0.f },
		{ WL_MOON_ROCK(5), 1.0f, 0.26f, 1500.f, -500.f, 70.f },
		{ TEXT("/Game/PolyHaven/Models/moon_rock_01/StaticMeshes/moon_rock_01_LOD0.moon_rock_01_LOD0"), 2.4f, 0.26f, 3000.f, -1700.f, 140.f },
		{ WL_MOON_ROCK(4), 2.0f, 0.65f, 1500.f, 600.f, 30.f },
		{ WL_MOON_ROCK(6), 1.2f, 0.65f, 1800.f, -700.f, 200.f },
		{ WL_MOON_ROCK(7), 0.8f, 0.65f, 1200.f, 300.f, 110.f },
		{ WL_MOON_ROCK(2), 1.5f, 0.65f, 2600.f, -2200.f, 260.f },
#undef WL_MOON_ROCK
	};
	for (const FKitDecor& Item : Decor)
	{
		const FPlace Spot = Place(Item.Share);
		KitPart(Item.Path, Item.SizeM,
			Spot.P - Spot.Right * Item.OutCm + Spot.Tangent * Item.AlongCm + FVector(0.f, 0.f, DeckTopCm),
			Spot.Yaw + Item.Yaw);
	}

	// 124: the garden under the dome of the second outpost, 14 m across and 23 m out, in violet light
	{
		const FPlace Spot = Place(WLStation::OutpostShares[1]);
		const FVector Garden = Spot.P - Spot.Right * 2300.f + FVector(0.f, 0.f, DeckTopCm);
		if (OwnPart(TEXT("garden_dome"), Garden, Spot.Yaw))
		{
			auto Ring = [&](int32 Count, float RadiusCm, float TurnDeg)
			{
				TArray<FVector4> Out;
				for (int32 i = 0; i < Count; ++i)
				{
					const float Deg = TurnDeg + 360.f * i / Count;
					Out.Emplace(Garden + FRotator(0.f, Deg, 0.f).Vector() * RadiusCm + FVector(0.f, 0.f, 35.f), Deg * 1.7f);
				}
				return Out;
			};
			// The size is the width: the two trees grow 5 m and 4 m high, the light hangs between them
			KitParts(TEXT("/Game/SpaceKit/Tree_Floating/StaticMeshes/Tree_Floating.Tree_Floating"), 2.27f, Ring(1, 130.f, 40.f));
			KitParts(TEXT("/Game/SpaceKit/Tree_Spiral/StaticMeshes/Tree_Spiral.Tree_Spiral"), 2.1f, Ring(1, 200.f, 200.f));
			KitParts(TEXT("/Game/SpaceKit/Bush/StaticMeshes/Bush.Bush"), 1.2f, Ring(4, 360.f, 15.f));
			KitParts(TEXT("/Game/SpaceKit/Grass-Db4UVcNWnF/StaticMeshes/Grass-Db4UVcNWnF.Grass-Db4UVcNWnF"), 0.8f, Ring(8, 440.f, 37.f)); // the green one
			AddLamp(Garden + FVector(0.f, 0.f, 420.f), FLinearColor(0.65f, 0.25f, 1.f), 700.f, 2500.f, 40000.f);
		}
		else
		{
			KitPart(TEXT("/Game/SpaceKit/Geodesic_Dome/StaticMeshes/Geodesic_Dome.Geodesic_Dome"), 14.f, Garden, Spot.Yaw);
		}
	}

	// 26.8 Freight on the inner deck: a tractor, its trailer and a beacon that pulses with the plasma
	// material. Parked rather than driving — the inner strip is 14 m wide and the rider passes at 36 km/h,
	// so a lorry would be gone from the frame in a second
	FStationPart Freight;
	Freight.Material = Plating;
	FStationPart Beacon;
	Beacon.Material = Plasma ? Plasma : Glow;
	Beacon.bShadow = false;
	int32 LorryCount = 0;
	for (const float Share : WLStation::LorryShares)
	{
		++LorryCount;
		const FPlace Bay = Place(Share);
		const FVector Base = Bay.P + Bay.Right * 1150.f + FVector(0.f, 0.f, DeckTopCm);
		if (OwnPart(TEXT("cargo_truck"), Base, Bay.Yaw)) // 124
		{
			continue;
		}
		const FRotator Rot(0.f, Bay.Yaw, 0.f);
		auto LorryBox = [&](FStationPart& Part, float Along, float Out, float Up, const FVector& Size)
		{
			Part.Instances.Add(FTransform(Rot,
				Base + Bay.Tangent * (Along * 100.f) + Bay.Right * (Out * 100.f) + FVector(0.f, 0.f, Up * 100.f), Size));
		};
		LorryBox(Freight, 0.f, 0.f, 1.8f, FVector(10, 2.5, 2.8)); // trailer
		LorryBox(Freight, -7.2f, 0.f, 1.6f, FVector(3.6, 2.4, 2.6)); // tractor, ahead of it
		// Without light a parked lorry is a black box against the deck: a lit roof edge and a beacon read.
		// The strip is 9.6 m long, not 10: as long as the trailer, its end faces would be coplanar with the
		// trailer's and z-fight where both sit inside the same 10 cm band
		LorryBox(Beacon, 0.f, 0.f, 3.25f, FVector(9.6f, 2.6f, 0.3f));
		LorryBox(Beacon, -7.2f, 0.f, 3.1f, FVector(0.6, 0.6, 0.4)); // beacon on the cab roof
	}
	MakePart(this, CubeMesh, Freight, RootComponent);
	MakePart(this, CubeMesh, Beacon, RootComponent);

	// A lamp under the hangar top: the interior sees no star light, and the parked ships have to show. Bright enough to
	// read them, not bright enough to blow the floor out
	AddLamp(DockBase + FVector(0.f, 0.f, HangarHeightM * 50.f), FLinearColor(0.6f, 0.82f, 1.f), 1100.f, 9000.f);

	// No robots from the kit. The mech meshes carry the node's 68 x 100 scale and come out without a usable
	// pose: unanimated they sprawl on the deck, and their clips are keyed in armature space, which throws the
	// skin out to kilometres (bounds 28 km against the 4 m the mesh should measure)

	// 87.6 the droids are Quaternius' Animated Robot: Scripts/make_robot_model.py joins the pack's rigid
	// parts into one skinned mesh, the Idle loop plays from a different phase each. The pack's armature carries
	// the same 100x root transform as the animals: at the 0.01 scale the animated feet hang 1.97 m below the
	// actor, so the actor stands that far up and the droid is 4 m tall like the boxes it replaces
	USkeletalMesh* RobotMesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Quaternius/Robot/RobotJoined/SkeletalMeshes/RobotJoined.RobotJoined"));
	UAnimationAsset* RobotIdle = LoadObject<UAnimationAsset>(nullptr,
		TEXT("/Game/Quaternius/Robot/RobotJoined/SkeletalMeshes/RobotJoinedRobotArmature_Robot_Idle.RobotJoinedRobotArmature_Robot_Idle"));
	UMaterialInterface* DroidPaint = ColorMaterial(FLinearColor(0.30f, 0.34f, 0.40f), 0.5f); // 124: the pack's body is yellow
	struct FDroidSpot
	{
		FVector Base;
		FVector Forward;
		float Phase;
		int32 Kind = 0; // 0 droid; 124: astronaut, 1 waves, 2 floats on a line
	};
	const FPlace Crew = Place(WLStation::OutpostShares[1]);
	const FPlace Base = Place(WLStation::OutpostShares[0]);
	// 124: they float 4 m above the parapet, 41 m out, between the deck and the freighter
	auto Floating = [&](float Share)
	{
		const FPlace Spot = Place(Share);
		return FDroidSpot{ Spot.P - Spot.Right * 4100.f + FVector(0.f, 0.f, DeckTopCm + 510.f), Spot.Right, Share * 40.f, 2 };
	};
	const FDroidSpot Droids[] = {
		// In the gate corners: 3 m inside the platform edge and 20 m along, past the wings of the two parked ships
		// at 11 m with 6 m half span
		{ DockBase - Dock.Right * 1400.f + Dock.Tangent * 2000.f, -Dock.Right, 0.f },
		{ DockBase - Dock.Right * 1400.f - Dock.Tangent * 2000.f, -Dock.Right, 1.1f },
		{ Crew.P - Crew.Right * 1450.f + Crew.Tangent * 1000.f + FVector(0.f, 0.f, DeckTopCm), Crew.Right, 2.2f },
		{ Crew.P - Crew.Right * 1450.f - Crew.Tangent * 1000.f + FVector(0.f, 0.f, DeckTopCm), Crew.Right, 3.1f },
		{ Base.P - Base.Right * 2100.f - Base.Tangent * 700.f + FVector(0.f, 0.f, DeckTopCm), Base.Right, 0.5f, 1 },
		Floating(0.385f), Floating(0.40f),
	};
	for (const TWeakObjectPtr<AActor>& Old : StationDroids)
	{
		if (Old.IsValid())
		{
			Old->Destroy();
		}
	}
	StationDroids.Reset();
	int32 DroidCount = 0, CrewCount = 0;
	// 124: the kit's astronaut is a flamingo in a space suit, so none of them comes closer than 20 m
	USkeletalMesh* CrewMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/SpaceKit/Astronaut/SkeletalMeshes/FernandoTheFlamingo.FernandoTheFlamingo"));
	UAnimationAsset* const CrewClips[] = {
		LoadObject<UAnimationAsset>(nullptr, TEXT("/Game/SpaceKit/Astronaut/SkeletalMeshes/AstronautCharacterArmature_Wave.AstronautCharacterArmature_Wave")),
		LoadObject<UAnimationAsset>(nullptr, TEXT("/Game/SpaceKit/Astronaut/SkeletalMeshes/AstronautCharacterArmature_Idle.AstronautCharacterArmature_Idle")) };
	FStationPart Lines;
	Lines.Material = ColorMaterial(FLinearColor(0.8f, 0.82f, 0.85f), 0.6f);
	Lines.bShadow = false;
	// 87.6 Only in the game: Build() also runs in the editor while a map is built, and an actor spawned there
	// is saved into the map — four more droids with every rebuild, stacked on the same spots. The editor map
	// gets its droids when BeginPlay builds again
	if (GetWorld() && GetWorld()->IsGameWorld())
	{
		for (const FDroidSpot& Spot : Droids)
		{
			USkeletalMesh* const Body = Spot.Kind == 0 ? RobotMesh : CrewMesh;
			UAnimationAsset* const Clip = Spot.Kind == 0 ? RobotIdle : CrewClips[Spot.Kind - 1];
			if (!Body || !Clip)
			{
				continue;
			}
			const FRotator Rot(0.f, Spot.Forward.Rotation().Yaw, 0.f);
			FActorSpawnParameters SpawnParams;
			SpawnParams.Owner = this;
			SpawnParams.ObjectFlags |= RF_Transient; // never saved along with a map
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ASkeletalMeshActor* Droid = GetWorld()->SpawnActor<ASkeletalMeshActor>(
				ASkeletalMeshActor::StaticClass(), Spot.Base + FVector(0.f, 0.f, Spot.Kind == 0 ? 197.f : 0.f), Rot, SpawnParams);
			if (!Droid)
			{
				continue;
			}
			Droid->SetActorScale3D(FVector(0.01f));
			USkeletalMeshComponent* Comp = Droid->GetSkeletalMeshComponent();
			Comp->SetSkeletalMesh(Body);
			if (Spot.Kind == 0)
			{
				Comp->SetMaterialByName(TEXT("Main"), DroidPaint);
			}
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Comp->OverrideAnimationData(Clip, true, true, Spot.Phase, 1.f);
			if (Spot.Kind != 0)
			{
				// 124: like the robot he carries a root transform of 100x, so his size is measured on the posed bones:
				// 1.65 m from the lowest to the highest for a figure of 1.9 m
				Comp->TickAnimation(0.f, false);
				Comp->RefreshBoneTransforms();
				auto Span = [](const TArray<FTransform>& Bones, float& Low, float& High)
				{
					Low = MAX_flt;
					High = -MAX_flt;
					for (const FTransform& Bone : Bones)
					{
						Low = FMath::Min(Low, Bone.GetLocation().Z);
						High = FMath::Max(High, Bone.GetLocation().Z);
					}
				};
				float Low, High, RefLow, RefHigh;
				Span(Comp->GetComponentSpaceTransforms(), Low, High);
				// The bounds are those of the bind pose, whose root may have another scale than that of the clip
				TArray<FTransform> Bind;
				FAnimationRuntime::FillUpComponentSpaceTransforms(Body->GetRefSkeleton(), Body->GetRefSkeleton().GetRefBonePose(), Bind);
				Span(Bind, RefLow, RefHigh);
				const float Scale = High - Low > 1.f ? 165.f / (High - Low) : 0.f;
				Droid->SetActorScale3D(FVector(Scale));
				Droid->SetActorLocation(Droid->GetActorLocation() - FVector(0.f, 0.f, Low * Scale));
				Comp->SetBoundsScale(RefHigh - RefLow > 1.f ? (High - Low) / (RefHigh - RefLow) : 1.f);
				Comp->UpdateBounds();
				const float SizeM = Comp->Bounds.BoxExtent.GetMax() * 2.f / 100.f;
				UE_LOG(LogTemp, Display, TEXT("WL station crew: bones %.0f units (bind pose %.0f), scale %.4f, bounds %.1f m at %.2f km"), High - Low, RefHigh - RefLow, Scale, SizeM,
					Spline->GetDistanceAlongSplineAtLocation(GetActorTransform().TransformPosition(Spot.Base), ESplineCoordinateSpace::World) / 100000.f);
				if (Scale <= 0.f || SizeM > 5.f)
				{
					UE_LOG(LogTemp, Warning, TEXT("WL station crew: the astronaut does not come out at human size, left out"));
					Droid->Destroy();
					continue;
				}
				if (Spot.Kind == 2)
				{
					// The line from his belt down to the parapet, 34.8 m out
					const FVector Belt = Spot.Base + FVector(0.f, 0.f, 95.f);
					const FVector Rail = Spot.Base + Spot.Forward * 620.f - FVector(0.f, 0.f, 380.f);
					Lines.Instances.Add(FTransform((Rail - Belt).Rotation(), (Rail + Belt) * 0.5f, FVector(FVector::Dist(Rail, Belt) / 100.f, 0.015f, 0.015f)));
				}
				++CrewCount;
				StationDroids.Add(Droid);
				continue;
			}
			StationDroids.Add(Droid);
			++DroidCount;
		}
	}

	MakePart(this, CubeMesh, Lines, RootComponent);

	// 124: a freighter of 160 m lies at the outer deck, its middle 56 m out. The airlock's sill (5.85 m over the spine) is
	// level with our deck, so the ship stays below the parapet and the planet above it
	{
		const FPlace Berth = Place(WLStation::FreighterShare);
		const FVector Deck = Berth.P + FVector(0.f, 0.f, DeckTopCm);
		if (OwnPart(TEXT("freighter"), Deck - Berth.Right * 5600.f - FVector(0.f, 0.f, 585.f), Berth.Yaw))
		{
			const FRotator Rot(0.f, Berth.Yaw, 0.f);
			FStationPart Way, Edges;
			Way.Material = Plating;
			Edges.Material = Glow;
			Edges.bShadow = false;
			Way.Instances.Add(FTransform(Rot, Deck - Berth.Right * 3950.f - FVector(0.f, 0.f, 20.f), FVector(3.f, 9.f, 0.4f)));
			for (const float Side : { -1.f, 1.f })
			{
				Edges.Instances.Add(FTransform(Rot, Deck - Berth.Right * 3950.f + Berth.Tangent * (Side * 145.f) + FVector(0.f, 0.f, 4.f), FVector(0.1f, 9.f, 0.08f)));
			}
			MakePart(this, CubeMesh, Way, RootComponent);
			MakePart(this, CubeMesh, Edges, RootComponent);
		}
	}

	// 124: repair drones, two on every dive and two on the spurs of the tower, over the light of the inner parapet
	if (UStaticMesh* DroneMesh = StationModel(TEXT("repair_drone")))
	{
		TArray<float> Middles;
		for (const FVector2D& Dive : StationDivesCm)
		{
			Middles.Add(FMath::Lerp(Dive.X, Dive.Y, 0.3f));
			Middles.Add(FMath::Lerp(Dive.X, Dive.Y, 0.7f));
		}
		if (StationRingEndPoint > 0)
		{
			Middles.Add(RingCm + 11000.f);
			Middles.Add(Spline->GetSplineLength() - 11000.f);
		}
		UMaterialInterface* Neon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Neon.M_Neon"));
		for (int32 i = 0; i < Middles.Num(); ++i)
		{
			UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(DroneMesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetCullDistance(20000.f);
			Comp->SetupAttachment(RootComponent);
			Comp->RegisterComponent();
			UMaterialInstanceDynamic* Spark = Neon && Comp->GetMaterialIndex(TEXT("WL_neon")) != INDEX_NONE ? UMaterialInstanceDynamic::Create(Neon, this) : nullptr;
			if (Spark)
			{
				Comp->SetMaterialByName(TEXT("WL_neon"), Spark);
			}
			StationDrones.Add({ Comp, Spark, Middles[i] - 10000.f, (i % 2 ? 1.f : -1.f) * (HalfRoadCm + StationRampDeckM * 100.f - ParapetThickM * 50.f), i * 17.f });
		}
	}

	// 26.6 Ships circling the station; PoseStationMoving moves them along their orbits every tick
	struct FShipSpec
	{
		const TCHAR* Path;
		float LengthM;
		float RadiusCm;
		float HeightCm;
		float SpeedRad;
		float Phase;
	};
	// They circle the same way as the lap, so a faster craft pulls ahead of the rider and stays in sight. The
	// orbits run outside the whole station: the outline reaches 1.14 R at its widest, 1150 m with its 30 m deck,
	// and the ramp tower further out still — the helix below it covers a circle of 1287 m. The innermost orbit
	// keeps 19 m to that and 157 m to the deck edge, which also clears the reactors and their lasers. No dive
	// reaches out there. The camera shows only a shallow band of sky above the horizon, so the heights stay at
	// or below 15 m: a hull 15 m up and 400 m ahead sits at 2 degrees, while 22 m already reaches the top edge
	// of the frame
	const float OrbitCm = StationRingRadiusCm * 1.28f;
	const FShipSpec Ships[] = {
		{ TEXT("/Game/SpaceKit/Spaceship/StaticMeshes/Spaceship.Spaceship"),
			24.f, OrbitCm + 8000.f, 800.f, 0.014f, 0.55f },
		{ TEXT("/Game/SpaceKit/Spaceship-u105mYHLHU/StaticMeshes/Spaceship-u105mYHLHU.Spaceship-u105mYHLHU"),
			16.f, OrbitCm + 7000.f, 900.f, 0.011f, 2.2f },
		{ TEXT("/Game/SpaceKit/Spaceship-VSxUAFhzbA/StaticMeshes/Spaceship-VSxUAFhzbA.Spaceship-VSxUAFhzbA"),
			20.f, OrbitCm + 9000.f, 1000.f, 0.008f, 4.4f },
		// Two more: a shuttle low over the deck edge, and a freighter far out
		{ TEXT("/Game/SpaceKit/Spaceship-Jqfed124pQ/StaticMeshes/Spaceship-Jqfed124pQ.Spaceship-Jqfed124pQ"),
			11.f, OrbitCm + 6000.f, 500.f, 0.024f, 1.35f },
		{ TEXT("/Game/SpaceKit/Spaceship/StaticMeshes/Spaceship.Spaceship"),
			38.f, OrbitCm + 34000.f, 1500.f, 0.004f, 3.1f },
	};
	for (const FShipSpec& Spec : Ships)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Spec.Path);
		if (!Mesh)
		{
			continue;
		}
		const FBoxSphereBounds Bounds = Mesh->GetBounds();
		const float Longest = 2.f * FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y);
		const float Scale = Longest > 1.f ? Spec.LengthM * 100.f / Longest : 1.f;
		// One component per ship, not a HISM instance: only three of them, and the pose is a plain move
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Mesh);
		if (Hull)
		{
			Comp->SetMaterial(0, Hull); // unlit: a lit craft shows only its black side against the stars
		}
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		Comp->SetRelativeScale3D(FVector(Scale));
		OrbitShips.Add({ Comp, Spec.RadiusCm, Spec.HeightCm, Spec.SpeedRad, Spec.Phase });
	}

	// 27.3 Rovers on the inner deck: the stretch between the outposts reads as a place where work goes on, not
	// as an empty road in space. Each one patrols the full-width stretch between two dives, so it never drives
	// out onto a 2.5 m bridge with nothing beside the asphalt
	struct FRoverSpec
	{
		int32 Model;
		float LengthM;
		float OutCm;     // lateral offset from the centreline, + towards the ring centre
		float SpeedCm;
		float PhaseCm;   // where on its stretch it starts
	};
	// The kit ships each rover as a body and four wheels, all in one frame: set them to the same transform and
	// the vehicle assembles itself, no wheel offsets to guess
	const TCHAR* const RoverModels[][5] = {
		{ TEXT("/Game/SpaceKit/Rover/StaticMeshes/Rover_1.Rover_1"),
			TEXT("/Game/SpaceKit/Rover/StaticMeshes/Wheel_1_002.Wheel_1_002"),
			TEXT("/Game/SpaceKit/Rover/StaticMeshes/Wheel_4_001.Wheel_4_001"),
			TEXT("/Game/SpaceKit/Rover/StaticMeshes/Wheel_4_002.Wheel_4_002"),
			TEXT("/Game/SpaceKit/Rover/StaticMeshes/Wheel_5.Wheel_5") },
		{ TEXT("/Game/SpaceKit/Round_Rover/StaticMeshes/Rover_Round.Rover_Round"),
			TEXT("/Game/SpaceKit/Round_Rover/StaticMeshes/Wheel_1.Wheel_1"),
			TEXT("/Game/SpaceKit/Round_Rover/StaticMeshes/Wheel_2.Wheel_2"),
			TEXT("/Game/SpaceKit/Round_Rover/StaticMeshes/Wheel_3.Wheel_3"),
			TEXT("/Game/SpaceKit/Round_Rover/StaticMeshes/Wheel_4.Wheel_4") },
	};
	// The parked lorries stand 11.5 m out on the same side (10.25 to 12.75 m) and the parapet's inner face is
	// at 17.6 m. With their wheels the two models are 4.0 m and 2.1 m across, so the offsets below pass a
	// Rover_1 0.25 m from the lorry on either side and leave 0.6 m to the parapet
	const FRoverSpec Rovers[] = {
		{ 0, 4.5f, 800.f, 640.f, 0.f },
		{ 0, 4.5f, 1500.f, 520.f, 30000.f },
		{ 0, 4.5f, 1500.f, 560.f, 60000.f },
		{ 1, 3.2f, 1600.f, 700.f, 10000.f },
		{ 1, 3.2f, 800.f, 480.f, 80000.f },
		{ 0, 4.5f, 800.f, 600.f, 40000.f },
	};
	// The slot, not a counter of the ones that loaded: a missing model must not move the others onto
	// the same stretch and offset
	for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(Rovers); ++Slot)
	{
		const FRoverSpec& Spec = Rovers[Slot];
		UStaticMesh* Parts[UE_ARRAY_COUNT(RoverModels[0])] = {};
		FBox Union(ForceInit);
		for (int32 Part = 0; Part < UE_ARRAY_COUNT(Parts); ++Part)
		{
			Parts[Part] = LoadObject<UStaticMesh>(nullptr, RoverModels[Spec.Model][Part]);
			if (!Parts[Part])
			{
				break;
			}
			Union += Parts[Part]->GetBounds().GetBox();
		}
		if (!Parts[UE_ARRAY_COUNT(Parts) - 1] || StationWideSpansCm.IsEmpty())
		{
			continue;
		}
		// The meshes hang off their pivot at odd offsets — the round body sits nearly 9 m ahead of it — so
		// scale, lift and placement all come from the whole model's box, not from the pivot
		const FVector Size = Union.GetSize();
		const FVector Center = Union.GetCenter();
		const float Scale = Spec.LengthM * 100.f / FMath::Max(Size.X, Size.Y);
		// The two kit models do not share a forward axis: Rover_1 is modelled along Y, the round one along
		// X. Turn the long side onto the track, or the rover drives across the road instead of along it
		const float YawOffsetDeg = Size.Y > Size.X ? 90.f : 0.f;
		UStaticMeshComponent* Body = nullptr;
		for (UStaticMesh* Part : Parts)
		{
			UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Part);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			// The wheels hang off the body, so posing the body moves the whole vehicle and they inherit
			// its scale; setting the scale on them as well would square it
			Comp->SetupAttachment(Body ? Body : RootComponent);
			Comp->RegisterComponent();
			if (!Body)
			{
				Comp->SetRelativeScale3D(FVector(Scale));
				Body = Comp;
			}
		}
		// Two rovers per stretch, so the ring is busy wherever the rider comes past
		DeckRovers.Add({ Body, Slot % StationWideSpansCm.Num(), Spec.PhaseCm, Spec.SpeedCm, Spec.OutCm,
			float(-Union.Min.Z * Scale), Spec.LengthM * 50.f, YawOffsetDeg, FVector2D(Center.X, Center.Y) * Scale });
	}

	UE_LOG(LogTemp, Display, TEXT("WL station decor: %d reactors with lasers, %d hangar parts, %d deck outposts, "
		"%d ships on orbits, %d cargo lorries, %d droids, %d astronauts, %d drones, %d rovers"),
		(int32)UE_ARRAY_COUNT(WLStation::ReactorShares), DockParts.Instances.Num() + DockGlow.Instances.Num(), (int32)UE_ARRAY_COUNT(Decor),
		OrbitShips.Num(), LorryCount, DroidCount, CrewCount, StationDrones.Num(), DeckRovers.Num());
	UE_LOG(LogTemp, Display, TEXT("WL station deck: %.0f m full width in %d spans, lap %.0f m"),
		StationWideCm / 100.f, StationWideSpansCm.Num(), Spline ? Spline->GetSplineLength() / 100.f : 0.f);
	for (const FVector2D& Span : StationWideSpansCm)
	{
		UE_LOG(LogTemp, Display, TEXT("WL station wide deck: %.0f to %.0f m"), Span.X / 100.f, Span.Y / 100.f);
	}
}

// 124: 400 m before the hangar one flight begins: the ship lands on the first lap and leaves on the next. The flight is
// over before the rider passes the gate; a new one is armed when he is 600 m away
void AWLRoad::TickStationDock(const FVector& Player)
{
	if (!StationShip)
	{
		return;
	}
	const float Away = FVector::Dist(Player, StationPad);
	if (StationDockStart < 0.f)
	{
		if (bStationDockArmed && Away < 40000.f)
		{
			bStationDockArmed = false;
			StationDockStart = LifeTime;
			StationShip->SetVisibility(true);
			UE_LOG(LogTemp, Display, TEXT("WL station dock: the ship %s"), bStationDocked ? TEXT("leaves") : TEXT("lands"));
		}
		else
		{
			bStationDockArmed |= Away > 60000.f;
			return;
		}
	}
	const float T = FMath::Clamp((LifeTime - StationDockStart) / WLStation::DockFlightS, 0.f, 1.f);
	const WLStation::FDock Pose = WLStation::DockPose(bStationDocked ? 1.f - T : T, bStationDocked, StationDockIn,
		FVector(StationDockIn.Y, -StationDockIn.X, 0.f), StationDockYaw);
	StationShip->SetRelativeLocationAndRotation(StationPad + Pose.Offset + FVector(0.f, 0.f, StationShipLiftCm), FRotator(0.f, Pose.YawDeg, 0.f));
	if (T >= 1.f)
	{
		bStationDocked = !bStationDocked;
		StationDockStart = -1.f;
		StationShip->SetVisibility(bStationDocked);
	}
}

// 26.6 Circle every ship on its orbit; the angle follows the station clock, so the ships keep their spacing
void AWLRoad::PoseStationMoving(const FVector& Player)
{
	if (!bStation)
	{
		return;
	}
	// 124: everything floats by the clock, so a piece out of reach needs no pose and is right again when it comes near.
	// Beyond the cull distance of the small ones nobody sees the stop
	for (const FWLDrift& Item : StationDrift)
	{
		if (!Item.Comp || FVector::DistSquared(Item.Frame.GetLocation(), Player) > FMath::Square(Item.bFar ? 60000.f : 26000.f))
		{
			continue;
		}
		const WLStation::FDrift Drift = WLStation::DriftPose(Item.Seed, LifeTime, Item.Home, Item.Frame.InverseTransformPosition(Player), Item.bFar ? 0.3f : 1.f);
		Item.Comp->UpdateInstanceTransform(Item.Index, FTransform(Item.Frame.GetRotation() * Drift.Spin,
			Item.Frame.TransformPosition(Item.Home + Drift.Offset), FVector(Item.Scale)), false, false, true);
	}
	TickStationDock(Player);
	for (const FWLDrone& Drone : StationDrones)
	{
		bool bWorks, bBack;
		const float Time = LifeTime + Drone.Phase;
		const float D = Drone.FromCm + WLStation::Patrol(WLStation::DroneWayCm(Time, bWorks), 20000.f, bBack);
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		if (FVector::DistSquared(P, Player) > FMath::Square(30000.f))
		{
			continue;
		}
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const float Yaw = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw;
		// 0.8 m over the light on the parapet; while it welds it dips its arm onto it
		const float Up = DeckTopCm + ParapetHeightM * 100.f + 22.f + (bWorks ? 45.f : 80.f) + 4.f * FMath::Sin(LifeTime * 2.f + Drone.Phase);
		Drone.Mesh->SetRelativeLocationAndRotation(P + Right * Drone.RightCm + FVector(0.f, 0.f, Up), FRotator(bWorks ? 0.f : -8.f, Yaw + (bBack ? 180.f : 0.f), 0.f));
		if (Drone.Spark)
		{
			const float Flicker = FMath::Frac(FMath::Abs(FMath::Sin(FMath::Floor(Time * 18.f) * 12.9898f)) * 43758.5453f);
			Drone.Spark->SetScalarParameterValue(TEXT("Glow"), bWorks ? (Flicker > 0.45f ? 40.f : 0.5f) : 2.f);
		}
	}
	for (int32 i = 0; i < UE_ARRAY_COUNT(StationCabins); ++i)
	{
		if (UStaticMeshComponent* Cabin = StationCabins[i])
		{
			FVector At = Cabin->GetRelativeLocation();
			At.Z = StationTowerCm.Z + WLStation::CabinZ(LifeTime, i);
			Cabin->SetRelativeLocation(At);
		}
	}
	for (const FWLShip& Ship : OrbitShips)
	{
		const float Angle = Ship.Phase + LifeTime * Ship.SpeedRad;
		const float Yaw = FMath::RadiansToDegrees(Angle) + 90.f; // nose along the orbit, same way as the lap
		// 26.11 They ride a swell of +-1.5 m on a 16 s period, one phase each, and bank 10 degrees into the orbit:
		// sliding along a fixed height on rails reads as dead geometry, not as flight. The orbits stay clear of
		// the station, but every hull hangs below its pivot — 5.8 m for the tall second craft, 1.2 m for the
		// shuttle — so the heights leave room for that at the trough
		const FVector Location(Ship.RadiusCm * FMath::Cos(Angle), Ship.RadiusCm * FMath::Sin(Angle),
			Ship.HeightCm + 150.f * FMath::Sin(LifeTime * 0.4f + Ship.Phase));
		const FRotator Pose(0.f, Yaw, 10.f);
		// Relative, not world: the orbit is built around the road actor, which can sit anywhere in the map
		Ship.Mesh->SetRelativeLocationAndRotation(Location, Pose);
	}
	// 27.3 The rovers patrol their stretch: out to its end and back again. The facing flips in one step at
	// the ends, so they never reverse
	for (const FWLRover& Rover : DeckRovers)
	{
		if (!Rover.Mesh || !StationWideSpansCm.IsValidIndex(Rover.Span))
		{
			continue;
		}
		const FVector2D& Span = StationWideSpansCm[Rover.Span];
		// D places the middle of the body; half a length short of each end keeps the nose off the 30 m taper,
		// where the deck narrows and the parapet would meet it
		const float LengthCm = FMath::Max(Span.Y - Span.X - 2.f * Rover.HalfLengthCm, 100.f);
		const float Cycle = FMath::Fmod(Rover.PhaseCm + Rover.SpeedCm * LifeTime, 2.f * LengthCm);
		const bool bBack = Cycle > LengthCm;
		const float D = Span.X + Rover.HalfLengthCm + (bBack ? 2.f * LengthCm - Cycle : Cycle);
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const float Yaw = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw;
		const FRotator Pose(0.f, Yaw + Rover.YawOffsetDeg + (bBack ? 180.f : 0.f), 0.f);
		// Subtract the pivot-to-centre offset in the posed frame, so the body stays on the patrol point and
		// does not swing round it when the direction flips
		Rover.Mesh->SetRelativeLocationAndRotation(
			P + Right * Rover.OutCm + FVector(0.f, 0.f, DeckTopCm + Rover.LiftCm) -
				Pose.RotateVector(FVector(Rover.CenterCm.X, Rover.CenterCm.Y, 0.f)),
			Pose);
	}
}
