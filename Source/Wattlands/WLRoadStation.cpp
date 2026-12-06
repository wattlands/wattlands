// 26.1 Space station (the former board-game world): a deck ring in space. No landscape, no roadside
// furniture: deck plates carry the road, a hull hangs below with a glowing window band, and parapets keep
// the rider on the deck. 26.4 adds the rideable ramp tower: the lap leaves the ring, climbs a helix next to
// it and comes back down on a second one.

#include "WLRoad.h"

#include "Animation/AnimationAsset.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/SkeletalMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"

namespace
{
	// Plates every 5 m with a 20 cm gap: on the ramp tower (30 m radius) a 10 m plate would sag 42 cm at its
	// ends, 5 m sag only 10 cm, which the gap hides. The deck's top face lies 12 cm below the asphalt, so
	// the road and its walkway stand out by a visible edge
	constexpr float PlateStepM = 5.f;
	constexpr float PlateGapM = 0.2f;
	constexpr float PlateThicknessM = 1.6f;
	constexpr float DeckTopCm = -12.f;
	// Hull wall thickness and the height of its window band below the deck
	constexpr float HullWallM = 1.f;
	constexpr float WindowBandBelowCm = 700.f;
	constexpr float ParapetHeightM = 1.1f;
	constexpr float ParapetThickM = 0.4f;
	// Deck width either side of the asphalt on the level viewing deck at the top of the ramp tower
	constexpr float TopDeckM = 12.f;
	// The deck narrows from ring width to the bridge width over this distance before a ramp starts
	constexpr float TaperM = 30.f;
	// Glass arcs of the outer deck (26.2) as fractions of the full-width stretches between the dives: about a
	// third of that deck, some 1 km of the 3 km the three dives leave free. The glass and the decor plan place
	// themselves in the same unit, so an arc and the piece meant to stay off it cannot drift apart
	constexpr float GlassArcs[][2] = { { 0.05f, 0.16f }, { 0.44f, 0.55f }, { 0.81f, 0.91f } };

	bool OnGlassDeck(float WideFraction)
	{
		for (const auto& Arc : GlassArcs)
		{
			if (WideFraction > Arc[0] && WideFraction < Arc[1])
			{
				return true;
			}
		}
		return false;
	}

	// One kind of station part: a mesh, a material and all its instances in a single HISM, so each kind
	// costs one draw call instead of one component per plate
	struct FStationPart
	{
		TArray<FTransform> Instances;
		UMaterialInterface* Material = nullptr;
		bool bShadow = true;
	};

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
		Comp->SetupAttachment(Root);
		// 87.6 (87.8): instances added after RegisterComponent keep zero bounds and stay invisible
		Comp->AddInstances(Part.Instances, false);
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
	Hull.Material = Plating;
	FStationPart Parapet; // both deck edges, on the ring and on the ramps
	Parapet.Material = Plating;
	FStationPart Windows;
	Windows.Material = Glow;
	Windows.bShadow = false;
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
	bool bLounge = false; // the lounge belongs on one plate of the viewing deck, not on every one
	for (int32 i = 0; i < Steps; ++i)
	{
		// The ring turns at a radius of about a kilometre, so 5 m plates fan apart by less than half a metre
		// at its outer edge. The helices have 30 and 46 m: there 5 m plates would leave metre-wide wedges
		// between them, so the bridge and the top turn are built from eight times as many, shorter plates.
		// 27.1 The narrow dive bridges get twice as many, the loops at their bottoms are only 66 to 97 m
		const float StepMidCm = (i + 0.5f) * StepCm;
		const int32 Sub = StepMidCm < RingCm ? (DiveEdgeCm(StepMidCm) < 2000.f ? 2 : 1) : 8;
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
			// Ring: wide deck, hull below, and it narrows to the bridge width where a ramp leaves it. Ramps: a
			// narrow bridge, no hull, otherwise the hull of one turn would hang into the turn below
			const bool bOnRing = D < RingCm;
			const bool bOnTop = bOnRing ? false : D > TopStartCm && D < TopEndCm;
			float OuterCm;
			float InnerCm;
			if (bOnRing)
			{
				const float Edge = FMath::Min(FMath::Min(D, Length - D), FMath::Min(RingCm - D, DiveEdgeCm(D)));
				const float T = FMath::Clamp(Edge / (TaperM * 100.f), 0.f, 1.f);
				OuterCm = FMath::Lerp(StationRampDeckM, StationDeckOuterM, T) * 100.f;
				InnerCm = FMath::Lerp(StationRampDeckM, StationDeckInnerM, T) * 100.f;
			}
			else
			{
				OuterCm = InnerCm = (bOnTop ? TopDeckM : StationRampDeckM) * 100.f;
			}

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
			const bool bGlass = bOnRing && DeckEdgeCm >= TaperM * 100.f && OnGlassDeck(WideShare(D));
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
				DeckStrip(Deck.Instances, -(HalfRoadCm + OuterCm), -HalfRoadCm, Top - PlateThicknessM * 50.f,
					PlateThicknessM, bOnTop ? 200.f : 500.f);
			}
			DeckStrip(Deck.Instances, HalfRoadCm, HalfRoadCm + InnerCm, Top - PlateThicknessM * 50.f, PlateThicknessM,
				bOnTop ? 200.f : 500.f);

			if (bOnRing && OuterCm > StationDeckOuterM * 50.f)
			{
				// Hull below the outer and the inner edge, so the ring has a body when seen from the far side. Its
				// top lies 10 cm under the deck, otherwise the two up-facing faces would z-fight along the edge, and
				// its wall is inset 10 cm: flush side faces would z-fight for the height of the deck slab
				constexpr float HullInsetCm = 10.f;
				const float HullCm = Top - StationHullDepthM * 50.f - 10.f;
				Plate(Hull.Instances, -(HalfRoadCm + OuterCm - HullWallM * 50.f - HullInsetCm), HullWallM, HullCm, StationHullDepthM,
					ChordL(-(HalfRoadCm + OuterCm - HullWallM * 50.f - HullInsetCm)));
				Plate(Hull.Instances, HalfRoadCm + InnerCm - HullWallM * 50.f - HullInsetCm, HullWallM, HullCm, StationHullDepthM,
					ChordL(HalfRoadCm + InnerCm - HullWallM * 50.f - HullInsetCm));
				// Window band on the outside of the hull wall, slightly proud of it
				Plate(Windows.Instances, -(HalfRoadCm + OuterCm + 6.f), 0.4f, Top - WindowBandBelowCm, 1.4f,
					ChordL(-(HalfRoadCm + OuterCm + 6.f)));
			}

			// Parapets on both edges of the deck; the rider looks over them into the void
			Plate(Parapet.Instances, -(HalfRoadCm + OuterCm - ParapetThickM * 50.f), ParapetThickM,
				Top + ParapetHeightM * 50.f, ParapetHeightM, ChordL(-(HalfRoadCm + OuterCm - ParapetThickM * 50.f)));
			Plate(Parapet.Instances, HalfRoadCm + InnerCm - ParapetThickM * 50.f, ParapetThickM,
				Top + ParapetHeightM * 50.f, ParapetHeightM, ChordL(HalfRoadCm + InnerCm - ParapetThickM * 50.f));
			Plate(EdgeLight.Instances, -(HalfRoadCm + OuterCm - ParapetThickM * 50.f), ParapetThickM * 0.8f,
				Top + ParapetHeightM * 100.f + 11.f, 0.22f, ChordL(-(HalfRoadCm + OuterCm - ParapetThickM * 50.f)));
			Plate(EdgeLight.Instances, HalfRoadCm + InnerCm - ParapetThickM * 50.f, ParapetThickM * 0.8f,
				Top + ParapetHeightM * 100.f + 11.f, 0.22f, ChordL(HalfRoadCm + InnerCm - ParapetThickM * 50.f));
		}
	}

	MakePart(this, CubeMesh, Deck, RootComponent);
	MakePart(this, CubeMesh, Hull, RootComponent);
	MakePart(this, CubeMesh, Parapet, RootComponent);
	MakePart(this, CubeMesh, Windows, RootComponent);
	MakePart(this, CubeMesh, EdgeLight, RootComponent);
	MakePart(this, CubeMesh, GlassFloor, RootComponent);
	MakePart(this, CubeMesh, Frame, RootComponent);

	UE_LOG(LogTemp, Display,
		TEXT("WL station: %d deck plates, %d hull parts, %d window panels, %d glass panes (%.0f m deck, %.0f m void side)"),
		Deck.Instances.Num(), Hull.Instances.Num(), Windows.Instances.Num(), GlassFloor.Instances.Num(),
		StationDeckOuterM, StationDeckInnerM);

	StationRingLengthCm = RingCm;
	AddStationDecor(Plating, Glow);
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
		const float Share = FMath::Clamp(Fraction, 0.f, 1.f);
		float D = RingCm * Share;
		if (StationWideCm > 0.f && !StationWideSpansCm.IsEmpty())
		{
			// Walk the wide stretches until the fraction's share is used up
			float Left = Share * StationWideCm;
			D = StationWideSpansCm[0].X;
			for (const FVector2D& Span : StationWideSpansCm)
			{
				D = Span.X + FMath::Min(Left, Span.Y - Span.X);
				if (Left <= Span.Y - Span.X)
				{
					break;
				}
				Left -= Span.Y - Span.X;
			}
		}
		FPlace Out;
		Out.P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		Out.Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		Out.Tangent = Spline->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		Out.Yaw = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw;
		return Out;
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
	const float ReactorLaps[] = { 0.20f, 0.33f, 0.72f };
	for (const float Fraction : ReactorLaps)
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
	}
	MakePart(this, ColumnMesh, Columns, RootComponent);

	// 26.6 Hangar on a platform off the inner edge of the deck, its gate open towards the deck
	constexpr float HangarWidthM = 46.f;
	constexpr float HangarDepthM = 34.f;
	constexpr float HangarHeightM = 15.f;
	const FPlace Dock = Place(0.7f);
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
		DockBox(DockGlow, Along * (HangarWidthM * 0.5f - 6.f), 0.f, 0.3f, FVector(1.2, HangarDepthM - 4.f, 0.6));
	}

	MakePart(this, CubeMesh, Shell, RootComponent);
	MakePart(this, CubeMesh, Core, RootComponent);
	MakePart(this, CubeMesh, Beams, RootComponent);
	MakePart(this, CubeMesh, DockParts, RootComponent);
	MakePart(this, CubeMesh, DockGlow, RootComponent);

	// Imported kit mesh at a target length, its lowest point on Loc.Z; keeps the mesh's own material
	auto KitPart = [this](const TCHAR* Path, float LengthM, const FVector& Loc, float Yaw)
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
		Part.Instances.Add(FTransform(FRotator(0.f, Yaw, 0.f),
			FVector(Loc.X, Loc.Y, Loc.Z - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale), FVector(Scale)));
		MakePart(this, Mesh, Part, RootComponent);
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
	const FVector DockIn = -Dock.Right * (HangarDepthM * 30.f); // a third of the way into the hangar
	KitPart(TEXT("/Game/SpaceKit/Spaceship-Jqfed124pQ/StaticMeshes/Spaceship-Jqfed124pQ.Spaceship-Jqfed124pQ"),
		12.f, DockBase + DockIn - Dock.Tangent * 1100.f, Dock.Yaw);
	KitPart(TEXT("/Game/SpaceKit/Spaceship-VSxUAFhzbA/StaticMeshes/Spaceship-VSxUAFhzbA.Spaceship-VSxUAFhzbA"),
		12.f, DockBase + DockIn + Dock.Tangent * 1200.f, Dock.Yaw + 20.f);
	// 87.6 freight crates from the kit along the side wall, so the hangar reads as a loading bay. The row
	// stays inside the 23 m half width of the 46 m platform, off the two parked ships at out -10 m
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
		{ TEXT("/Game/SpaceKit/Geodesic_Dome/StaticMeshes/Geodesic_Dome.Geodesic_Dome"), 9.f, 0.26f, 2000.f, 0.f, 0.f },
		{ TEXT("/Game/SpaceKit/House_Open/StaticMeshes/House_Open.House_Open"), 5.f, 0.26f, 2500.f, 1600.f, 90.f },
		{ TEXT("/Game/SpaceKit/Plant-s0joFFrQoy/StaticMeshes/Plant-s0joFFrQoy.Plant-s0joFFrQoy"), 2.2f, 0.26f, 1000.f, -1200.f, 0.f },
		{ TEXT("/Game/SpaceKit/Plant/StaticMeshes/Plant.Plant"), 2.f, 0.26f, 1100.f, 900.f, 30.f },
		{ TEXT("/Game/SpaceKit/Solar_Panel_Structure/StaticMeshes/Solar_Panel_Structure.Solar_Panel_Structure"), 4.5f, 0.26f, 2100.f, -1800.f, 0.f },
		{ TEXT("/Game/SpaceKit/House_Pod/StaticMeshes/House_Cylinder.House_Cylinder"), 5.f, 0.65f, 2300.f, 0.f, 20.f },
		{ TEXT("/Game/SpaceKit/Solar_Panel_Ground/StaticMeshes/Solar_Panel_Ground.Solar_Panel_Ground"), 1.6f, 0.65f, 900.f, -1500.f, 0.f },
		{ TEXT("/Game/SpaceKit/Plant-VwXvoIpCHP/StaticMeshes/Plant-VwXvoIpCHP.Plant-VwXvoIpCHP"), 3.f, 0.65f, 1000.f, 1500.f, 0.f },
		{ TEXT("/Game/SpaceKit/Roof_Radar/StaticMeshes/Roof_Radar.Roof_Radar"), 3.f, 0.65f, 2400.f, 1400.f, 45.f },
		// 87.5 regolith from the surface below, scanned moon rocks set out between the pods like a rock garden
		// (moon_rock_01 ships its LODs as nodes, so its mesh is moon_rock_01_LOD0; the others are named after the file)
#define WL_MOON_ROCK(N) TEXT("/Game/PolyHaven/Models/moon_rock_0" #N "/StaticMeshes/moon_rock_0" #N ".moon_rock_0" #N)
		{ WL_MOON_ROCK(3), 1.8f, 0.26f, 1300.f, 400.f, 0.f },
		{ WL_MOON_ROCK(5), 1.0f, 0.26f, 1500.f, -500.f, 70.f },
		{ TEXT("/Game/PolyHaven/Models/moon_rock_01/StaticMeshes/moon_rock_01_LOD0.moon_rock_01_LOD0"), 2.4f, 0.26f, 3000.f, -900.f, 140.f },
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

	// 26.8 Freight on the inner deck: a tractor, its trailer and a beacon that pulses with the plasma
	// material. Parked rather than driving — the inner strip is 14 m wide and the rider passes at 36 km/h,
	// so a lorry would be gone from the frame in a second
	FStationPart Freight;
	Freight.Material = Plating;
	FStationPart Beacon;
	Beacon.Material = Plasma ? Plasma : Glow;
	Beacon.bShadow = false;
	int32 LorryCount = 0;
	for (const float Share : { 0.10f, 0.42f, 0.58f, 0.88f })
	{
		++LorryCount;
		const FPlace Bay = Place(Share);
		const FVector Base = Bay.P + Bay.Right * 1150.f + FVector(0.f, 0.f, DeckTopCm);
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

	// A lamp under the hangar top: the interior sees no star light, and the parked ships have to show.
	// A point light, not a second directional light: WLDayNight takes the brightest priority as the sun
	UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
	Lamp->SetMobility(EComponentMobility::Movable);
	Lamp->SetIntensityUnits(ELightUnits::Candelas);
	Lamp->SetIntensity(1100.f); // bright enough to read the parked ships, not bright enough to blow the floor out
	Lamp->SetAttenuationRadius(9000.f);
	Lamp->SetLightColor(FLinearColor(0.6f, 0.82f, 1.f));
	Lamp->SetCastShadows(false);
	Lamp->SetupAttachment(RootComponent);
	Lamp->RegisterComponent();
	Lamp->SetRelativeLocation(DockBase + FVector(0.f, 0.f, HangarHeightM * 50.f));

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
	struct FDroidSpot
	{
		FVector Base;
		FVector Forward;
		float Phase;
	};
	const FPlace Crew = Place(0.26f);
	const FDroidSpot Droids[] = {
		// In the gate corners: 3 m inside the platform edge and 20 m along, past the wings of the two parked ships
		// at 11 m with 6 m half span
		{ DockBase - Dock.Right * 1400.f + Dock.Tangent * 2000.f, -Dock.Right, 0.f },
		{ DockBase - Dock.Right * 1400.f - Dock.Tangent * 2000.f, -Dock.Right, 1.1f },
		{ Crew.P - Crew.Right * 1450.f + Crew.Tangent * 1000.f + FVector(0.f, 0.f, DeckTopCm), Crew.Right, 2.2f },
		{ Crew.P - Crew.Right * 1450.f - Crew.Tangent * 1000.f + FVector(0.f, 0.f, DeckTopCm), Crew.Right, 3.1f },
	};
	for (const TWeakObjectPtr<AActor>& Old : StationDroids)
	{
		if (Old.IsValid())
		{
			Old->Destroy();
		}
	}
	StationDroids.Reset();
	int32 DroidCount = 0;
	// 87.6 Only in the game: Build() also runs in the editor while a map is built, and an actor spawned there
	// is saved into the map — four more droids with every rebuild, stacked on the same spots. The editor map
	// gets its droids when BeginPlay builds again
	if (RobotMesh && RobotIdle && GetWorld() && GetWorld()->IsGameWorld())
	{
		for (const FDroidSpot& Spot : Droids)
		{
			const FRotator Rot(0.f, Spot.Forward.Rotation().Yaw, 0.f);
			FActorSpawnParameters SpawnParams;
			SpawnParams.Owner = this;
			SpawnParams.ObjectFlags |= RF_Transient; // never saved along with a map
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ASkeletalMeshActor* Droid = GetWorld()->SpawnActor<ASkeletalMeshActor>(
				ASkeletalMeshActor::StaticClass(), Spot.Base + FVector(0.f, 0.f, 197.f), Rot, SpawnParams);
			if (!Droid)
			{
				continue;
			}
			Droid->SetActorScale3D(FVector(0.01f));
			USkeletalMeshComponent* Comp = Droid->GetSkeletalMeshComponent();
			Comp->SetSkeletalMesh(RobotMesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Comp->OverrideAnimationData(RobotIdle, true, true, Spot.Phase, 1.f);
			StationDroids.Add(Droid);
			++DroidCount;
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
			-Union.Min.Z * Scale, Spec.LengthM * 50.f, YawOffsetDeg, FVector2D(Center.X, Center.Y) * Scale });
	}

	UE_LOG(LogTemp, Display, TEXT("WL station decor: %d reactors with lasers, %d hangar parts, %d deck outposts, "
		"%d ships on orbits, %d cargo lorries, %d droids, %d rovers"),
		UE_ARRAY_COUNT(ReactorLaps), DockParts.Instances.Num() + DockGlow.Instances.Num(), UE_ARRAY_COUNT(Decor),
		OrbitShips.Num(), LorryCount, DroidCount, DeckRovers.Num());
	UE_LOG(LogTemp, Display, TEXT("WL station deck: %.0f m full width in %d spans, lap %.0f m"),
		StationWideCm / 100.f, StationWideSpansCm.Num(), Spline ? Spline->GetSplineLength() / 100.f : 0.f);
	for (const FVector2D& Span : StationWideSpansCm)
	{
		UE_LOG(LogTemp, Display, TEXT("WL station wide deck: %.0f to %.0f m"), Span.X / 100.f, Span.Y / 100.f);
	}
}

// 26.6 Circle every ship on its orbit; the angle follows the station clock, so the ships keep their spacing
void AWLRoad::PoseStationMoving()
{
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
