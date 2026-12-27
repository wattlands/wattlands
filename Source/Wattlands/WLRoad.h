#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WLRoadNetwork.h"
#include "WLPhysics.h"
#include "WLRoadBed.h"
#include "WLCrowd.h"
#include "WLHairpins.h"
#include "WLShade.h"
#include "WLStreetLights.h"
#include <atomic>
#include "WLRoad.generated.h"

namespace WLMeadow { struct FRing; }
namespace WLCoast { struct FStrip; }

namespace WLAmbience { struct FPlace; }
class UPointLightComponent;
class USplineComponent;
class USceneComponent;
class UStaticMesh;
class UMaterialInterface;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UAnimSequence;
class UMaterialInstanceDynamic;

// 106.22: on a network bridge edge the water runs are deck over the water, with no ground beside it. Half-open
// [start, end) in cm along the edge (the runs are stored in metres, FVector2D components are double), rounded in
// float once so the walk steps and the test sit on the same float value, and a shoulder run ends exactly at the
// deck start and starts again at its end
inline float WLWaterRunCm(double Metres)
{
	return static_cast<float>(Metres) * 100.f;
}

// 109.3: stones in the river. The water's shader knows one stone per piece of the ribbon (20 m); its white water reaches
// 12 m downstream and 2 m upstream, so stones at least this far apart never need two at once
inline constexpr float WLRiverWakeCm = 1200.f;
inline constexpr float WLRiverBowCm = 200.f;
inline constexpr float WLRiverRockGapCm = 2000.f + WLRiverWakeCm + WLRiverBowCm;

// 119.2: half width of the river on one side (SideSign +-1 from its middle) with bNaturalBank: bays and points instead of a
// ruled line, at most 3 m off HalfCm. Fade 0 .. 1 brings it back to HalfCm (ends of the river, bridges)
inline float WLRiverBankCm(float AlongCm, float SideSign, float HalfCm, float Fade = 1.f)
{
	return HalfCm + Fade * FMath::Clamp(200.f * FMath::PerlinNoise1D(AlongCm / 4500.f + 17.f * SideSign)
		+ 90.f * FMath::PerlinNoise1D(AlongCm / 1100.f + 5.f * SideSign), -300.f, 300.f);
}

// 109.3: way from the middle of an oasis to the waterline in the direction Angle: bays and tongues instead of a circle.
// Phase makes every pond its own; stays within 0.26 .. 0.44 of the basin
inline float WLPondShoreCm(float RadiusCm, float Angle, float Phase)
{
	return RadiusCm * (0.35f + 0.045f * FMath::Sin(2.f * Angle + Phase) + 0.03f * FMath::Sin(3.f * Angle + 2.f * Phase)
		+ 0.015f * FMath::Sin(5.f * Angle + 3.f * Phase));
}

// Ground of an oasis below its flat basin, by the distance inside the waterline (negative = on land): the bank starts
// 3 m outside, the waterline lies WLPondWaterCm down, the deepest 1.6 m from 12 m on
inline constexpr float WLPondWaterCm = 16.f;
inline float WLPondBedCm(float InsideCm)
{
	return 160.f * FMath::SmoothStep(-300.f, 1200.f, InsideCm);
}

inline bool WLOnBridgeWater(const TArray<FVector2D>& WaterRunsM, float AlongCm)
{
	for (const FVector2D& Run : WaterRunsM)
	{
		if (AlongCm >= WLWaterRunCm(Run.X) && AlongCm < WLWaterRunCm(Run.Y))
		{
			return true;
		}
	}
	return false;
}

// 106.24: the widest water run of a bridge edge, in cm along the edge: the suspension bridge's towers, cable
// and hangers and the causeway's arch live there. Run lengths are compared in metres. The old starting value
// was the whole edge (0..LengthCm) and always beat the runs, so the cables anchored at the edge ends on land
// and the hangers ran on over the land parts, ending above the ground where no railing carries them. An edge
// without a run list is all bridge (AddNetworkBridges treats an empty list as water): the whole edge stays
// the fallback
inline FVector2D WLWidestWaterRunCm(const TArray<FVector2D>* WaterRunsM, float LengthCm)
{
	if (!WaterRunsM || WaterRunsM->IsEmpty())
	{
		return FVector2D(0.0, static_cast<double>(LengthCm));
	}
	FVector2D Best(0.0, 0.0);
	for (const FVector2D& Run : *WaterRunsM)
	{
		if (Run.Y - Run.X > (Best.Y - Best.X) / 100.0)
		{
			Best = FVector2D(WLWaterRunCm(Run.X), WLWaterRunCm(Run.Y));
		}
	}
	return Best;
}

// 106.29: one straight piece of an arch ring: its middle (X along the road from the arch's middle, Z above the
// springing), its slope, its length, and the width along the road of the wall standing on it
struct FWLArchPiece
{
	float X = 0.f;
	float Z = 0.f;
	float PitchDeg = 0.f;
	float Length = 0.f;
	float Width = 0.f;
};

// 106.29: half an ellipse as a chain of chords, from -HalfSpan over the crown to +HalfSpan, in cm. A half circle
// cannot span a 40 m opening under a deck 4.5 m over the sea
inline TArray<FWLArchPiece> WLArchRing(float HalfSpanCm, float RiseCm, int32 Steps)
{
	TArray<FWLArchPiece> Ring;
	auto Point = [&](int32 k)
	{
		const float Angle = PI * k / Steps;
		return FVector2D(-FMath::Cos(Angle) * HalfSpanCm, FMath::Sin(Angle) * RiseCm);
	};
	for (int32 k = 0; k < Steps; ++k)
	{
		const FVector2D A = Point(k);
		const FVector2D B = Point(k + 1);
		FWLArchPiece& Piece = Ring.AddDefaulted_GetRef();
		Piece.X = 0.5f * (A.X + B.X);
		Piece.Z = 0.5f * (A.Y + B.Y);
		Piece.PitchDeg = FMath::RadiansToDegrees(FMath::Atan2(B.Y - A.Y, B.X - A.X));
		Piece.Length = FVector2D::Distance(A, B);
		Piece.Width = B.X - A.X;
	}
	return Ring;
}

// 106.29: where a causeway's arch springs (X) and has its crown (Y), heights of the ring's centre line in cm: from
// just below the water line (the sea lies at Z 0), or from the ground where that is higher, to right under the 20 cm deck
inline FVector2D WLArchHeightsCm(float DeckZ, float BedZ, float RingCm)
{
	const float Spring = FMath::Max(BedZ, -50.f);
	return FVector2D(Spring, FMath::Max(DeckZ - 20.f - RingCm * 0.5f, Spring + 100.f));
}

// 106.3: distance in cm from Location to the nearest of a closed list of road samples (the lap), coarse every
// 25 samples and fine around the coarse hits within half a coarse step (13 samples, 25 m) beside them.
// FindNearest answers for every edge of a network since 104.4; "how far to the road this path joins" needs the
// lap alone, or a side path reads 0 under its own wheels
inline float WLSampleDistanceCm(const TArray<FVector>& Samples, const FVector2D& Location)
{
	constexpr int32 Coarse = 25;
	const int32 Num = Samples.Num();
	if (Num == 0)
	{
		return TNumericLimits<float>::Max();
	}
	float BestCoarse = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Num; i += Coarse)
	{
		BestCoarse = FMath::Min(BestCoarse, FVector2D::DistSquared(Location, FVector2D(Samples[i])));
	}
	// The true nearest lies at most half a coarse step (25 samples, 50 m) beside a coarse point, so every
	// coarse hit within that reach is refined
	const float Limit = FMath::Square(FMath::Sqrt(BestCoarse) + 5000.f);
	float Best = TNumericLimits<float>::Max();
	for (int32 Center = 0; Center < Num; Center += Coarse)
	{
		if (FVector2D::DistSquared(Location, FVector2D(Samples[Center])) > Limit)
		{
			continue;
		}
		for (int32 k = -Coarse; k <= Coarse; ++k)
		{
			Best = FMath::Min(Best, FVector2D::DistSquared(Location, FVector2D(Samples[(Center + k + Num) % Num])));
		}
	}
	return FMath::Sqrt(Best);
}

// 51.4: height of the terrain next to a side path. The side path gets the same flat corridor as the lap,
// but it only applies outside the lap's own corridor (MainBlend, see WLBranchCorridorBlend, is 0 in there):
// a side path lies 2 cm above the lap so the two asphalts do not flicker, and its corridor must not lift the
// terrain over the lap and bury its asphalt.
inline float WLBranchCorridorZ(float Z, float MainBlend, float BranchFlatZ, float BranchBlend)
{
	return FMath::Lerp(Z, BranchFlatZ, (1.f - BranchBlend) * MainBlend);
}

// 98.8: the MainBlend to pass to WLBranchCorridorZ. The lap's blend alone shut the side path's corridor out of the
// whole blend band (25 m beside the lap's flat strip), and a side path leaving the lap at a shallow angle runs there
// for a hundred metres or more: in Desert the dune bank beside the lap buried it. In the band a point nearer to the
// side path than to the lap belongs to the side path (smooth over one half road width). The lap's flat strip
// (EdgeCm from the centre line, 82 m to each side in City) stays the lap's: the gate opens over the half road
// width before its edge.
inline float WLBranchCorridorBlend(float MainBlend, float LapDistance, float BranchDistance, float HalfRoadCm, float EdgeCm)
{
	const float Nearer = FMath::SmoothStep(-HalfRoadCm, HalfRoadCm, LapDistance - BranchDistance);
	return FMath::Max(MainBlend, Nearer * FMath::SmoothStep(EdgeCm - HalfRoadCm, EdgeCm, LapDistance));
}

// 60.6: which side of a shaped course keeps its guard rail. Along a straight both sides do (AlongDot is the
// tangent 25 m ahead against the one 25 m behind). In a turn only the outside does: on the inside the ground
// to the side is the spur under the next switchback, and a rail there would stand against the slope.
// Winding is the heading summed over 50 m, positive on a right turn (UE: X forward, Y right); Side is +1 to
// the right of travel, so the inside of a right turn is Side +1 and loses its rail.
inline bool WLGuardRailOnSide(float AlongDot, float Winding, float Side)
{
	// A gentle bend has no spur under it either (0.2 rad over 50 m, a radius beyond 250 m), and at the summit
	// seam of an out-and-back course the tangent behind already points downhill: both keep the rail
	return AlongDot > 0.75f || FMath::Abs(Winding) < 0.2f || Side * Winding < 0.f;
}

// 71.2: which stone wall stands on a verge, given the ground 20 m to the side in metres above the road (it falls
// away at 35 % beside a shaped course, so a positive value is the spur above a switchback). -1 none, 0 dry stone,
// 1 low, 2 mid, 3 high, 4 parapet. The three heights are the card's; a gentle fall keeps its grass verge the way
// every other world does, and only a real drop gets the parapet
inline int32 WLWallKind(float GroundM)
{
	if (GroundM >= 3.5f) { return 3; }
	if (GroundM >= 2.f) { return 2; }
	if (GroundM >= 1.f) { return 1; }
	if (GroundM >= 0.35f) { return 0; }
	return GroundM <= -4.f ? 4 : -1;
}

// Height of that wall above the road in metres. The builder reaches 1.5 m below the road under it, so no foot floats
inline float WLWallHeightM(int32 Kind)
{
	static const float Heights[] = { 0.45f, 0.6f, 1.f, 1.5f, 0.55f };
	return Heights[FMath::Clamp(Kind, 0, 4)];
}

// 74.4: which side a concrete parapet stands on, given the ground to each side in the callers' unit
// (TerrainHeight, centimetres); only the comparison matters. The lower side is the valley; a level
// cross-section keeps the right one, so a stretch does not break into stubs where the two sides swap
inline float WLParapetSide(float LeftGround, float RightGround)
{
	return LeftGround < RightGround ? -1.f : 1.f;
}

// 74.4: the red-white band of that parapet alternates in 1 m blocks; true = red
inline bool WLBandRed(int32 Index)
{
	return ((Index % 2) + 2) % 2 == 0;
}

// 112.2: does the roadside need a guard rail? DropCm is how far the ground 20 m beside the asphalt lies below the
// road: 4 m, a slope of about 1:5, the same drop that gets the Sella's parapet (WLWallKind). Before, 2 m at 40 m
// counted, a slope of 1:20, and half of the Villages' and the Ice world's roadside stood behind rails. In a place
// (bPlace, AWLRoad::IsInPlace) there is none at all: it stood between the road and the house doors
inline bool WLRailNeeded(float DropCm, bool bPlace)
{
	return !bPlace && DropCm > 400.f;
}

// 112.2: the drop WLRailNeeded judges, from the mean along the road and the drop at the point itself: from 8 m the
// point decides alone. On the ramp between two hairpins the upper leg ahead cancels the lower one behind in the mean,
// and the rail ended right above the leg below
inline float WLRailDropCm(float MeanCm, float HereCm)
{
	return FMath::Max(MeanCm, HereCm - 400.f);
}

// 122: a cabin on a cable: AlongCm ridden from the first point on, Share of the line ahead of the first cabin, wrapping at
// the end. It hangs upright and looks along the cable
inline constexpr int32 WLCableCabins = 6;
inline FTransform WLCableCabin(TConstArrayView<FVector> Points, float AlongCm, float Share)
{
	double Length = 0.0;
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		Length += FVector::Dist(Points[i - 1], Points[i]);
	}
	if (Length <= 0.0)
	{
		return FTransform::Identity;
	}
	double Left = FMath::Fmod(AlongCm + Share * Length, Length);
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		const FVector Span = Points[i] - Points[i - 1];
		const double Run = Span.Size();
		if (Left <= Run || i == Points.Num() - 1)
		{
			return FTransform(FRotator(0.f, Span.Rotation().Yaw, 0.f), Points[i - 1] + Span * (Run > 0.0 ? FMath::Min(Left / Run, 1.0) : 0.0));
		}
		Left -= Run;
	}
	return FTransform::Identity;
}

// 112.3: how a recorded switchback turns in the game, +1 to the right. The route files count it on the map, X east
// and Y north; the game takes the same numbers with Y to the right of X, which mirrors the course: every bend that
// turns right on the real road turns left here
inline int32 WLHairpinTurn(int32 RouteSide)
{
	return -RouteSide;
}

// 71.3: the side of the road a switchback's signs stand on — the outside of the bend, opposite its turn direction
// in the game (WLHairpinTurn)
inline float WLHairpinOutside(int32 Turn)
{
	return Turn > 0 ? -1.f : 1.f;
}

// 113.5: height of a round hill at DistanceCm from its top. No slope at the top nor at the foot, so the grade of a road
// over it has no kink; the steepest place is half way down, 1.5 * height / radius
inline float WLClimbHillCm(float DistanceCm, float HeightCm, float RadiusCm)
{
	return HeightCm * (1.f - FMath::SmoothStep(0.f, RadiusCm, DistanceCm));
}

// 118.2: the most the ground may rise beside the coast of a lap world, InlandCm behind the waterline (0 there) and SeaCm
// in front of it, the bed; Cliff 0 = beach (30 m wide), 1 = cliff. From 300 to 900 m inland the limit lifts off: until
// then it cut the mountains inside the lap into steps
inline float WLLapShoreCm(float InlandCm, float SeaCm, float Cliff)
{
	const float Beach = FMath::Max(3000.f * (1.f - Cliff), 300.f); // even under cliffs a flat 3 m fringe at the water
	return FMath::Min(InlandCm, Beach) * 0.03f + FMath::Max(InlandCm - Beach, 0.f) * FMath::Lerp(0.35f, 1.5f, Cliff)
		- FMath::Min(SeaCm * FMath::Lerp(0.05f, 1.f, Cliff), 3000.f)
		+ FMath::SmoothStep(30000.f, 90000.f, InlandCm) * 200000.f;
}

// 118.2: is this share of the lap inside one of the sections (X from, Y to)?
inline bool WLInSections(const TArray<FVector2D>& Sections, float Fraction)
{
	return Sections.ContainsByPredicate([Fraction](const FVector2D& S) { return Fraction >= S.X && Fraction <= S.Y; });
}

// 51.4: height factor of a side path along a crossing: 0 inside the junction area (there the road takes the
// shared crossing height), 1 beyond the ramp (its own height). Both roads of a crossing use it, so the
// higher one no longer hangs over the lower one across the junction.
inline float WLBranchLevelKeep(float AlongCm, float HalfCm, float RampCm)
{
	return FMath::SmoothStep(HalfCm, HalfCm + FMath::Max(RampCm, 0.f), AlongCm);
}

// 103.1: caps the grade of a height line (Z in cm, distance in 2D along the points) at MaxGrade (0.15 = 15 %).
// The way a road is built: cut and fill balance. The line becomes the middle of the lowest line under it and the
// highest line over it that keep the grade (its lower and upper envelope), so a hump is cut and the foot of the
// climb raised by the same amount, each at most half the height the grade cannot reach. A pinned point (a junction
// with the lap or another side path) keeps its height: the others are clamped into the cone the grade allows around
// the pins. All four lines keep the grade, and so do their mean and the clamp of it. Points closer than LinkCm that
// are not neighbours on the line are one spot (a ring side path passes its gate twice and can cross its own
// connector): the envelopes run over that link as well, so both centre lines get one height there (across the road
// width each pass still keeps its own grade; there is no level crossing area like WLBranchLevelKeep's).
// Returns the number of points between pins the grade cannot join (they get the nearer cone and stay
// steeper there; 0 = every grade kept). MaxGrade <= 0 leaves the line as it is.
inline int32 WLLimitGrade(TArray<FVector>& Points, const TArray<bool>& Pinned, float MaxGrade, float LinkCm = 1.f)
{
	const int32 Num = Points.Num();
	if (Num < 2 || MaxGrade <= 0.f)
	{
		return 0;
	}
	constexpr float Open = 1e9f; // no pin in reach
	TArray<float> Rise, Low, High, PinLow, PinHigh;
	Rise.Init(0.f, Num);
	Low.SetNum(Num);
	High.SetNum(Num);
	PinLow.SetNum(Num);
	PinHigh.SetNum(Num);
	auto IsPin = [&Pinned](int32 i) { return Pinned.IsValidIndex(i) && Pinned[i]; };
	for (int32 i = 0; i < Num; ++i)
	{
		Low[i] = High[i] = Points[i].Z;
		PinLow[i] = IsPin(i) ? Points[i].Z : -Open;
		PinHigh[i] = IsPin(i) ? Points[i].Z : Open;
		if (i > 0)
		{
			Rise[i] = MaxGrade * FVector::Dist2D(Points[i - 1], Points[i]);
		}
	}
	TArray<FIntPoint> Twins;
	for (int32 i = 0; i < Num; ++i)
	{
		for (int32 j = i + 2; j < Num; ++j)
		{
			if (FVector::DistSquared2D(Points[i], Points[j]) < FMath::Square(LinkCm))
			{
				Twins.Add(FIntPoint(i, j));
			}
		}
	}
	bool bChanged = false;
	auto Relax = [&](int32 i, int32 From, float Step)
	{
		const float L = FMath::Min(Low[i], Low[From] + Step);
		const float H = FMath::Max(High[i], High[From] - Step);
		const float PL = FMath::Max(PinLow[i], PinLow[From] - Step);
		const float PH = FMath::Min(PinHigh[i], PinHigh[From] + Step);
		bChanged |= L != Low[i] || H != High[i] || PL != PinLow[i] || PH != PinHigh[i];
		Low[i] = L;
		High[i] = H;
		PinLow[i] = PL;
		PinHigh[i] = PH;
	};
	// Along the line both ways; a twin link can open a shorter way, so repeat until nothing moves (one round without
	// twins, a handful with a ring's gate)
	// ponytail: at most 32 rounds; a path linked to itself at many places could still be moving after them
	for (int32 Round = 0; Round < 32; ++Round)
	{
		bChanged = false;
		for (int32 i = 1; i < Num; ++i)
		{
			Relax(i, i - 1, Rise[i]);
		}
		for (int32 i = Num - 2; i >= 0; --i)
		{
			Relax(i, i + 1, Rise[i + 1]);
		}
		for (const FIntPoint& Twin : Twins)
		{
			Relax(Twin.X, Twin.Y, 0.f);
			Relax(Twin.Y, Twin.X, 0.f);
		}
		if (!bChanged || Twins.IsEmpty())
		{
			break;
		}
	}
	int32 Conflicts = 0;
	for (int32 i = 0; i < Num; ++i)
	{
		Conflicts += PinLow[i] > PinHigh[i] + 0.01f ? 1 : 0;
		if (!IsPin(i))
		{
			Points[i].Z = FMath::Max(FMath::Min((Low[i] + High[i]) * 0.5f, PinHigh[i]), PinLow[i]);
		}
	}
	return Conflicts;
}

// 51.4: nearest side path: distance (cm) and the height of its asphalt there, interpolated between the
// 10 m samples. Distance to the lap is not enough: the flat corridor has to follow the side path itself.
struct FWLBranchNear
{
	float Distance = TNumericLimits<float>::Max();
	float RoadZ = 0.f;
};

// Samples are the side paths' points, Ranges the [start, count] span of each path in them. Coarse every
// 5 samples (50 m), then only the segments near the best coarse hit: the same trick as AWLRoad::FindNearest,
// so a bake does not test every segment at every vertex. A location beyond the coarse window is still found:
// the window grows with the distance to the nearest coarse sample.
inline FWLBranchNear WLBranchNearest(const TArray<FVector>& Samples, const TArray<FIntPoint>& Ranges, const FVector2D& Location)
{
	FWLBranchNear Result;
	if (Samples.Num() < 2)
	{
		return Result;
	}
	constexpr int32 Coarse = 5;
	float BestCoarse = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Samples.Num(); i += Coarse)
	{
		BestCoarse = FMath::Min(BestCoarse, FVector2D::DistSquared(Location, FVector2D(Samples[i])));
	}
	const float Limit = FMath::Square(FMath::Sqrt(BestCoarse) + 5000.f); // a segment lies at most 50 m from a coarse point
	float Best = TNumericLimits<float>::Max();
	for (const FIntPoint& Range : Ranges)
	{
		for (int32 i = Range.X; i + 1 < Range.X + Range.Y; ++i)
		{
			if (FVector2D::DistSquared(Location, FVector2D(Samples[i])) > Limit
				&& FVector2D::DistSquared(Location, FVector2D(Samples[i + 1])) > Limit)
			{
				continue;
			}
			const FVector2D A(Samples[i]);
			const FVector2D AB = FVector2D(Samples[i + 1]) - A;
			const float Length2 = AB.SizeSquared();
			const float T = Length2 > 0.f ? FMath::Clamp(FVector2D::DotProduct(Location - A, AB) / Length2, 0.f, 1.f) : 0.f;
			const float D = FVector2D::DistSquared(Location, A + AB * T);
			if (D < Best)
			{
				Best = D;
				Result.RoadZ = FMath::Lerp(Samples[i].Z, Samples[i + 1].Z, T);
			}
		}
	}
	if (Best < TNumericLimits<float>::Max())
	{
		Result.Distance = FMath::Sqrt(Best);
	}
	return Result;
}

// Geometry of a network edge: the spline and the span on it where the edge lies
struct FWLRoadEdgePath
{
	USplineComponent* Spline = nullptr;
	float StartCm = 0.f;
	float EndCm = 0.f;
	float WidthM = 0.f;
	WLPhysics::ESurface Surface = WLPhysics::ESurface::Asphalt;
	bool bReverse = false; // 104.3: the twin of a network edge, ridden from EndCm towards StartCm

	// Both twins of a network edge span the whole spline; bReverse says which way along it the riding goes
	float LengthCm() const { return FMath::Abs(EndCm - StartCm); }
	float SplineCm(float AlongCm) const { return bReverse ? EndCm - AlongCm : StartCm + AlongCm; }
	// 122: the next edge goes on where this one ends, on the same spline and surface: one line on the map
	bool GoesOnIn(const FWLRoadEdgePath& Next) const
	{
		return Next.Spline == Spline && Next.Surface == Surface && !bReverse && !Next.bReverse && FMath::IsNearlyEqual(Next.StartCm, EndCm, 1.f);
	}
};

// 119.2: where a FWLLapPiece stands: on the ground, at road height or on the water of the river (40 cm below the road)
UENUM(BlueprintType)
enum class EWLPieceAnchor : uint8 { Ground, Road, Water };

// 119.2: a single piece beside the lap, placed by the map builder (giant tree, boats, jetty, animals)
USTRUCT(BlueprintType)
struct FWLLapPiece
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece")
	TObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece")
	float Fraction = 0.f;

	// From the middle of the road, + right, - left
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece")
	float OffsetM = 0.f;

	// Relative to the direction of the road
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece")
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece")
	FVector Scale = FVector::OneVector;

	// From there in metres: along the road, to the right, up. The parts of one thing share Fraction and OffsetM, so they
	// share the height of the ground too
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece")
	FVector ShiftM = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece")
	EWLPieceAnchor Anchor = EWLPieceAnchor::Ground;

	// Nothing of the scatter within this radius; 0 = it may touch the piece
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Piece", meta = (ClampMin = "0"))
	float KeepOutM = 0.f;
};

// One kind of roadside decor, e.g. palm trees or high-rises
USTRUCT(BlueprintType)
struct FWLScatterLayer
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	// 23.4: material for every instance of this layer (nullptr = the mesh's own), e.g. ice on a plain cube.
	// ponytail: one material per mesh, so the last layer with this mesh wins and a material-less layer
	// with the same mesh inherits it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	TObjectPtr<UMaterialInterface> Material;

	// Average spacing along the course in m (randomized to 0.5x to 1.5x)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float SpacingM = 20.f;

	// Distance from the road edge in m, in addition to half the object width
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MinOffsetM = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MaxOffsetM = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MinScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MaxScale = 1.f;

	// Stretch the height additionally (min, max), e.g. cubes into high-rises
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	FVector2D HeightStretch = FVector2D(1.f, 1.f);

	// Grass and undergrowth: density and view distance follow the detail level. Trees and buildings always stay visible.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bGroundCover = false;

	// Buildings stand parallel to the road instead of randomly rotated
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bAlignToRoad = false;

	// 78.1: long pieces (cars, barriers, fence panels) follow the road direction exactly — bAlignToRoad still
	// turns square footprints by a random quarter turn, and it spaces aligned pieces 2 m apart for buildings.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bAlongRoad = false;

	// 78.1: a run is laid piece by piece (fence panels, barriers) with SpacingM as the exact step, so the pieces
	// meet — the 0.5-1.5 jitter and the liveliness factor would open gaps or overlap them. Use with bAlongRoad.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bRun = false;

	// 79.4: decorate the side paths too. A layer's section is a fraction of whichever path it runs along, so a
	// layer that stays on the lap keeps its own stretch there instead of repeating it on every ring.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bBranches = true;

	// 87.5: only the right side of the road (the direction of travel's right), for a single row such as a power line
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bOneSide = false;

	// 117.3: only the left side, where the right one belongs to the canal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bLeftOnly = false;

	// 117.3: only along the side paths (with bScatterBranches), nothing on the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bBranchOnly = false;

	// 105.10: the layer stands only on a sand island (FWLNetworkLandDef::bSand, the palm forest); every other
	// layer keeps off it, so the trees and grass of the other coasts do not grow on the sand
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bOnSand = false;

	// 105.11: in the network only the side of the road nearer the sea (the promenade's walk side). 118.2: on a lap with
	// a coast (Ice) only the pieces that lie nearer the water than the road beside them
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bSeaSide = false;

	// 118.2: the piece tilts along the road direction with the ground and stands on it with its pivot, so a run of snow
	// banks climbs without steps; its model reaches below the pivot. Use with bAlongRoad
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bFollowSlope = false;

	// 119.2: trees that hold their crown over the road (WLCanopy.h): only the trunk keeps clear of it, the wide side of the
	// crown turns to it, and lianas hang from them. The offset counts from the trunk
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bOverhang = false;

	// 113.2: a closed row of houses (needs bAlignToRoad): each stands beside its neighbour by the real width of both,
	// its front (+Y of the mesh, make_city_buildings.py) to the road; SpacingM is not used. Where a house does not fit
	// (side road, cross street, square, basin, tunnel) the row pauses and goes on behind it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bClosedRow = false;

	// 113.2: room between two houses of a closed row, measured between the bounds: the cornices reach 33 cm past the
	// walls, so -0.65 lets the walls meet; a few metres make detached houses. The knob for the number of houses
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float RowGapM = 0.f;

	// 121.4: turns the piece of a closed row or of a layer along the road by this much more. The village houses have their
	// front on -Y instead of +Y (180), the arm of a power pole lies along X (90)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float FrontYawDeg = 0.f;

	// 121.4: >= 0: only along this side path, the section counts along it and the lap gets nothing. -1 = as bBranches says
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	int32 OnlyBranch = -1;

	// 113.3: how far awnings and fire escapes reach past the cornice, in m: the boards of AddWallArt hang on the wall,
	// not at the edge of the bounds. 0 = the bounds, as before
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float WallInsetM = 0.f;

	// 113.2: how far a piece keeps from the keep-outs (crowd, boards) in m, measured from its pivot: a tree of an avenue
	// may hold its crown over them, only the trunk must not stand there. 0 = the whole width of the piece, as before
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float KeepOutM = 0.f;

	// 125.4: how far down the sand of a network coast (its top lies at 2.1 m) the layer may grow, in m above the sea, thinning
	// out towards it: marram grass at 1.4 m. 0 = off the sand, as before
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float SandLimitM = 0.f;

	// 125.4: beyond this many metres the pieces of the layer are not drawn (vines, dry stone walls); 0 = 6 km, as before.
	// ponytail: per mesh, not per layer: another layer with the same mesh and a longer view wins
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float CullM = 0.f;

	// 73.3: the tree line. A piece whose ground lies below MinHeightM or above MaxHeightM metres does not
	// stand — 1 900 m keeps the wood off the crests above it, where only rock and cushions grow. 0 = no limit.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float MinHeightM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float MaxHeightM = 0.f;

	// Section of the lap (0 = start, 1 = finish), e.g. city center 0 to 0.55
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float EndFraction = 1.f;
};

// 121.4: a spot beside the lap (Branch -1) or a side path, for ponds, the mill and what is heard from its place
USTRUCT(BlueprintType)
struct FWLPathSite
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Branch = -1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float Fraction = 0.f;

	// Metres from the middle of the road, right of the riding direction positive
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float OffsetM = 0.f;

	// Ponds: radius of the basin, the water takes about a third of it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float RadiusM = 40.f;

	// Sounds: 0 church bell, 1 poultry yard, 2 market
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Kind = 0;

	// 123.1, OasisSites only: how deep the basin lies below the road, over what width at most the road bank runs out into it
	// (the wide bank of the Desert would fill the near half of the pond), palms around it, and the name on its board
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float DropM = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float BlendM = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Trees = 18;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FString Name;
};

// 123.1: a level place beside the lap (salt pan, camp, village), an ellipse along the road
USTRUCT(BlueprintType)
struct FWLFlatSpot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float Fraction = 0.f;

	// From the middle of the road, + right, - left
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float OffsetM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float HalfAlongM = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float HalfAcrossM = 20.f;

	// Width over which it rises or falls into the ground around it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float RimM = 20.f;

	// Relative to the road there
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float LevelM = 0.f;

	// Cracked salt on it (AddSaltPan)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	bool bSaltPan = false;
};

// 123.4: camels in single file on a closed track beside the lap (WLAnimals::Track)
USTRUCT(BlueprintType)
struct FWLCaravan
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float EndFraction = 0.f;

	// The near side of the track from the middle of the road, + right, - left; they come back 45 m further out
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float OffsetM = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 Camels = 7;
};

// 121.4: a village street: paving or earth over the asphalt and a strip of yard on both sides. The physics stays asphalt
USTRUCT(BlueprintType)
struct FWLStreetZone
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	int32 Branch = -1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float EndFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> Street;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> Yard;
};

// 71.5: a decoration zone of the lap with its own layers. The Sella Ronda rings four passes, so one set of
// layers cannot dress it: larches and meadow up to the tree line, bare scree above it. The builder gives the
// zone in route kilometres; here it is the same lap fraction the layers and segments use.
USTRUCT(BlueprintType)
struct FWLRoadsideZone
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float EndFraction = 1.f;

	// The zone's own decor; each layer's own section still applies inside it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	TArray<FWLScatterLayer> Layers;

	// 104.13: a network zone lies on one data edge (its id) with fractions along that edge; empty = the lap
	// of every other world, whose zones index the lap's fractions
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	FString Edge;

	// The density ramps up over this section of the lap *before* StartFraction and down over it before
	// EndFraction. Neighbouring zones cross-fade that way: the wood thins while the scree grows, instead of both
	// ending on the same straight seam. Neighbours must use the same fade for their ramps to add up to one.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float FadeFraction = 0.f;

	// 125.4: within 100 m of the road between its marks only the zone's own layers stand: no boulders, trees and scrub of the
	// other layers in the front gardens of a town
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bOwnsRoadside = false;

	// The lap's first zone must not fade in at the start/finish gate, its last one must not fade out there
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bFadeIn = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bFadeOut = true;
};

// Kind of a segment; the color returns in the HUD, on the map and on the arches
UENUM(BlueprintType)
enum class EWLSegmentKind : uint8
{
	Sprint, // green
	Climb,  // red, mountain classification (KOM)
	Lap,    // orange, one full lap
};

// Timing on the lap: start and finish arch at StartFraction and EndFraction (0 = start gate, 1 = start gate again).
// The lap has its finish arch at the start gate.
USTRUCT(BlueprintType)
struct FWLSegmentDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment")
	EWLSegmentKind Kind = EWLSegmentKind::Sprint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment", meta = (ClampMin = "0", ClampMax = "1"))
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment", meta = (ClampMin = "0", ClampMax = "1"))
	float EndFraction = 1.f;

	// 113.5: raise it (2, 3, ...) when the road under the segment changes so much that old times no longer compare:
	// best times then get a key of their own (UWLRecords::RevisionSuffix). 0 = the key as ever
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment", meta = (ClampMin = "0"))
	int32 Revision = 0;

	FLinearColor Color() const;
};

// 71.3 Sella: a switchback of the recorded route, given by its point on the track. Not by the route's kilometre:
// the spline's length and the track's differ by up to 0.15 km over the lap, so a kilometre would land at another bend
USTRUCT(BlueprintType)
struct FWLHairpin
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FVector At = FVector::ZeroVector;

	// Turn direction of the bend on the real road: +1 to the right, -1 to the left. The game mirrors it (WLHairpinTurn)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Side = 1;

	// The route's count, 1 at the bottom of the climb (91 on the Sella Ronda)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Number = 0;

	// 120.1: how many bends the climb has, the sign then reads "12 / 23"; 0 = the number alone
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Of = 0;

	// 122: a second line under the number (height, pass), on a larger panel; empty = the number alone
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FString Detail;
};

// 122: level ground for a house or a pass square: a box around At, turned by YawDeg; Z is the height of the ground on it.
// With bGroundHeight it is the height the ground has in the middle anyway. The road corridor always wins
USTRUCT(BlueprintType)
struct FWLLevelPad
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	FVector At = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float YawDeg = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	FVector2D HalfM = FVector2D(5.0, 5.0);

	// Over this width outside the box the ground returns to its own height
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain", meta = (ClampMin = "0"))
	float EdgeM = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	bool bGroundHeight = false;
};

// 122: one cable of a lift line from station to station, in cm; the cabins run on it from the first point to the last
USTRUCT(BlueprintType)
struct FWLCableLine
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<FVector> Points;
};

// 71.4 Sella: what a sign of the route says, which sets its board, its colours and the size of its text
UENUM(BlueprintType)
enum class EWLRoadSignKind : uint8
{
	Pass,      // summit sign: white board in a green frame, the pass and its height
	Town,      // town entrance: white board, black frame and text
	Direction, // blue board with white destination lines
	Info,      // green information board with white text
};

// 71.4 Sella: one signpost of the ring, given by its point on the track like the switchbacks
USTRUCT(BlueprintType)
struct FWLRoadSign
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FVector At = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	EWLRoadSignKind Kind = EWLRoadSignKind::Town;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FString Text;

	// Second line in smaller type: the altitude of a pass, the destinations of a direction board. Empty elsewhere
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FString Detail;
};

// Procedural loop course: seed -> spline with elevation profile -> road, terrain, decor.
UCLASS()
class AWLRoad : public AActor
{
	GENERATED_BODY()

public:
	AWLRoad();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	USplineComponent* GetSpline() const { return Spline; }
	// Road network: nodes at the spline points, edges between them; the default route follows the lap
	const FWLRoadNetwork& GetNetwork() const { return Network; }
	const TArray<int32>& GetDefaultRoute() const { return DefaultRoute; }
	float GetRouteLengthM() const { return RouteTable.LengthM; }
	// 122: place on the active route of a point on an edge, < 0 beside it (FWLRouteTable::PositionCm)
	float GetRoutePositionCm(int32 Edge, float AlongCm, int32 Index = INDEX_NONE) const { return RouteTable.PositionCm(Edge, AlongCm, Index); }
	// Does the route run the lap (also multi-lap variants like "Große Runde")? Segments, power-ups and
	// jerseys follow this; side-path laps and "Erkunden" do not have their marks. Loops at
	// junctions replace a piece of the lap with two side paths and start at the branch, while the
	// segment marks count from the start gate: different edges, different length, different start.
	bool IsLapRoute(int32 Index) const
	{
		return Routes.IsValidIndex(Index) && !Routes[Index].bFree && Routes[Index].Lap == Routes[0].Lap;
	}
	// Open course: start and finish are different gates, the ride ends at the last edge of the lap
	bool IsPointToPointRoute(int32 Index) const
	{
		return Routes.IsValidIndex(Index) && Routes[Index].bPointToPoint;
	}
	// Edge geometry for the rider: which spline, which span, how long
	const TArray<FWLRoadEdgePath>& GetEdgePaths() const { return EdgePaths; }
	// 23.9: surface under a rider. The edge's own surface, or the soft stretch of this world that covers
	// the spot (sand, snow, grass on the lap). Side paths keep their own surface. MapName is the rider's
	// cached world name, so no name is built per frame.
	WLPhysics::ESurface SurfaceAt(int32 Edge, float EdgeDistanceCm, const FString& MapName) const;
	// 108.3 (WLRoadSound.cpp): inside the tunnel or the gallery, and what is heard around the rider: the nearest
	// sea, river, falls, harbour, crowd, monkeys and camels, at most one each
	bool IsUnderRoof(int32 Edge, float EdgeDistanceCm) const;
	void SoundPlaces(const FVector& Rider, int32 Edge, float EdgeDistanceCm, TArray<WLAmbience::FPlace>& Out) const;
	// 126.3 (WLRoadShade.cpp): trees and houses, or a slope of the landscape, between a point (world, cm) and the sun
	bool IsInShade(const FVector& At, const FVector& ToSun) const;
	bool IsStation() const { return bStation; }
	bool IsBehindMountain(const FVector& At, const FVector& ToSun) const;
	const FWLRoadEdge& GetEdge(int32 Index) const { return Network.Edges[Index]; }
	float GetEdgeLengthCm(int32 Index) const;
	// Default edge or branch from a node
	int32 DefaultEdgeAt(int32 Node) const { return Network.DefaultNextEdge(Node, DefaultRoute); }
	int32 BranchEdgeAt(int32 Node) const { return Network.BranchEdgeAt(Node, DefaultRoute); }
	int32 DefaultPrevEdgeAt(int32 Node) const { return Network.DefaultPrevEdge(Node, DefaultRoute); } // 86.3
	// +1: branch to the right, -1: left, measured at the end of the incoming edge
	float GetBranchSide(int32 IncomingEdge, int32 BranchEdge) const;
	// Convert a position on the default route into edge and distance along it
	void LocateOnDefaultRoute(float RouteCm, int32& OutEdge, float& OutAlongCm) const;
	// Same for the lap (route 0), independent of the selected route: segments refer to that
	void LocateOnLap(float LapCm, int32& OutEdge, float& OutAlongCm) const;
	// Same for the whole course of the active route: lead-in first, then the lap
	void LocateOnCourse(float CourseCm, int32& OutEdge, float& OutAlongCm) const;
	// Named routes of the world; the active route provides DefaultRoute (lap) and LeadInRoute (feeder)
	const TArray<FWLRoute>& GetRoutes() const { return Routes; }
	int32 GetActiveRoute() const { return ActiveRoute; }
	bool IsFreeRide() const { return Routes.IsValidIndex(ActiveRoute) && Routes[ActiveRoute].bFree; }
	// 104.5: a route that lists its edges can ride a node twice, so the bike follows the list, not the node
	bool IsNetworkMode() const { return bNetworkMode; }
	const FWLNetworkData& GetNetworkData() const { return NetworkData; }
	// 104.6: the timed marks of the active route, placed from the data's edge positions
	float GetActiveRouteLengthCm() const { return RouteTable.LengthM * 100.f; }
	void SetActiveRoute(int32 Index);
	const TArray<int32>& GetLeadIn() const { return LeadInRoute; }
	float GetLeadInLengthM() const { return LeadInTable.LengthM; }
	// Segments of the world (sprint, KOM, lap), fractions refer to the lap
	const TArray<FWLSegmentDef>& GetSegments() const { return Segments; }
	// Length of the lap (not of the selected route): the segment fractions apply to the lap
	float GetLapLengthCm() const { return LapTable.LengthM * 100.f; }
	// 60.2 Spline points of a shaped course; empty without a shape. Out and back appends the points reversed
	// without the summit and without the start, so the closed loop runs that last piece of road home. Both
	// seams get a tangent of their own in BuildSpline: before and behind them lies the same place.
	static TArray<FVector> ShapeSpline(const TArray<FVector>& Points, bool bOutAndBack);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Seed = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float LengthKm = 8.f;

	// Time segments of the world: arches at start and finish, live timer and best time in the HUD
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FWLSegmentDef> Segments;

	// 71.3 Sella: the switchbacks of the recorded route, one numbered sign and the curve arrows each
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FWLHairpin> HairpinSigns;

	// 120.1: the bends of a generated pass (bPassRoad), found by BuildPass in lap order; empty in every other world.
	// Not in HairpinSigns, which the map file keeps
	TArray<FWLHairpin> PassHairpins;
	void GetHairpins(TArray<WLHairpins::FBend>& Out) const; // 122
	float ClimbTopCm(float FromCm) const;
	const TArray<FWLHairpin>& Bends() const { return PassHairpins.IsEmpty() ? HairpinSigns : PassHairpins; }

	// 71.4 Sella: pass summits, town entrances, direction and information boards of the recorded route
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FWLRoadSign> RoadSigns;

	// Maximum height difference of the hills in m
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float HillHeightM = 40.f;

	// 113.5: one round hill on the seeded loop, for a climb segment: the ground rises with the road (ClimbCm), so there
	// is no embankment. The top stands on a spline point, ClimbTopFraction counts points like the side path fractions.
	// The hill reaches ClimbRadiusM; keep side paths radius + road corridor + blend band away. 0 = off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "0"))
	float ClimbHeightM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "100"))
	float ClimbRadiusM = 1300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "0", ClampMax = "1"))
	float ClimbTopFraction = 0.5f;

	// Mountain pass instead of a hill loop: in switchbacks up a mountain in the middle, mirrored back down, valley road out.
	// LengthKm, HillHeightM and Curviness then do not apply.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bPassRoad = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "50"))
	float PassHeightM = 960.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "1", ClampMax = "20"))
	float PassGradePct = 8.f;

	// 60.2 Course from a point list instead of the seeded loop, local coordinates in cm (x east, y north,
	// z height). Empty leaves the world exactly as it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FVector> ShapePoints;

	// The lap runs the shape out and back on the same road: the list is appended reversed, the summit
	// and the start are not repeated.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bShapeIsOutAndBack = false;

	// Share of the shaped course that gets road and furnishings. 0.5 builds the way out only: the way
	// back rides the same asphalt, and a second ribbon would only z-fight with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "0.1", ClampMax = "1"))
	float ShapeRoadHalf = 1.f;

	// Number of hill waves per lap (approximate)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float HillFrequency = 3.f;

	// 0 = circle, 0.4 = strongly winding
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float Curviness = 0.25f;

	// Lap squashed in X (0.5 = half as wide as long), e.g. so that one side runs along the coast for a long stretch.
	// The lap thereby becomes shorter than LengthKm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "0.1", ClampMax = "1"))
	float LoopAspect = 1.f;

	// 26.1 Space station: no landscape, a deck ring with hull and parapets instead of roadside furniture,
	// no advertising, signs, animals, birds or spectators
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	bool bStation = false;

	// Deck width outside and inside the road edge in m; the hull hangs this deep below the deck
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationDeckOuterM = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationDeckInnerM = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationHullDepthM = 22.f;

	// Plating of the deck, walkway and hull; without it a plain dark grey
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	TObjectPtr<UMaterialInterface> StationDeckMaterial;

	// Glass of the floor sections (26.2); the C++ decor loads it from /Game/Materials/M_Glass
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	TObjectPtr<UMaterialInterface> StationGlassMaterial;

	// Unlit glow (M_Neon instance): window band of the hull, edge strips, reactors
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	TObjectPtr<UMaterialInterface> StationGlowMaterial;

	// 26.4 Rideable ramp tower: the lap leaves the ring at the tower, climbs a helix next to it and comes
	// down again on a second one. 0 = flat ring only
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "0"))
	float StationRampHeightM = 34.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "1"))
	float StationRampTurns = 3.f;

	// Radius of the climbing and of the descending helix around the tower axis. The distance between the two
	// is the deck width on the ramps, so the turns never meet
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampRadiusUpM = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampRadiusDownM = 46.f;

	// Distance of the tower axis outside the centre line of the ring
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampGapM = 260.f;

	// 27.1 How often the lap dives from the rim through the middle of the station. Three is what the ring has
	// room for: every dive's own path is about 2 km, so a fourth one cuts into its neighbours
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "1", ClampMax = "3"))
	int32 StationDives = 3;

	// The reach of a dive towards the middle; each dive scales it by 0.55 to 1.25. Below 100 m the code's own
	// floor would win, above 500 m a dive would leave the ring's inner deck on the shipped 8 km ring
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "100", ClampMax = "500"))
	float StationDiveRadiusM = 360.f;

	// Deck width beside the road on the ramps; the ring uses StationDeckOuterM/InnerM instead
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampDeckM = 2.5f;

	// Neon world: glowing arches over the road and vertical signs at the roadside
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bNeonWorld = false;

	// 117.1: where along the lap (0..1) the quarters of Neon end: canyon, market, railway, canal; the harbour takes the
	// rest (WLNeon::EQuarter). 0.40 and not 0.38: the power-up gate at 0.4 must not stand under the railway
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> NeonQuarters = { 0.18f, 0.40f, 0.56f, 0.76f };

	// 117.3: the tower of Neon whose rings light up over the lap: X fraction of the lap (< 0 = none), Y metres to the right
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FVector2D NeonTowerSite = FVector2D(-1.f, 0.f);

	// Side path between two points of the lap (branch); the default route stays the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bBranch = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float BranchStartFraction = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float BranchEndFraction = 0.8f;

	// Deflection of the side path from the chord, outward
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float BranchBulgeM = 80.f;

	// Several side paths: one branch per entry. Empty = the three values above apply to one side path.
	// Shorter lists are filled from the last value.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchStartFractions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchEndFractions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchBulgesM;

	// Side path as a ring elsewhere: radius of the ring in m, 0 (or missing) = the usual detour along the chord.
	// The ring centre lies beyond the chord by BranchBulgeM plus the radius, so the lap stays clear: ride out,
	// do a lap there, ride back onto the lap and continue.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchLoopRadiiM;

	// Names of the side paths for the route list ("Hafenrunde"); missing entries fall back to "Nebenweg N"
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FString> BranchNames;

	// 103.1: steepest grade of a side path in percent, 0 = it follows the terrain however steep (WLLimitGrade).
	// The terrain follows the capped path through its corridor; a forest trail follows the ground and stays out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "0", ClampMax = "50"))
	float BranchMaxGradePct = 0.f;

	// 118.2: a side path under packed snow (one entry per path): M_Trail_Snow instead of the asphalt, surface Snow, no
	// markings, snow poles on both sides
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<bool> BranchSnow;

	// Side path as a forest trail: narrow, without marking, surface TrailMaterial, rolling resistance like gravel
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bBranchTrail = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float TrailWidthM = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> TrailMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float RoadWidthM = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor RoadColor = FLinearColor(0.03f, 0.03f, 0.035f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bCenterLine = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bEdgeLines = true;

	// 121.1: the edge lines along the side paths too, in the runs of their shoulder (none at the junction mouths)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bBranchEdgeLines = false;

	// City: curb and sidewalk on both sides, drains at the right edge
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bSidewalks = false;

	// 113.2: paving of the sidewalks (M_City_Slabs); empty = the plain grey
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> SidewalkMaterial;

	// 113.2: the park (X from, Y to as fractions of the lap): BakeLandscape paints the "Lawn" layer there, which the
	// ground material reads with its static switch LawnLayer, and the meadow ring grows. Y <= X = no such layer
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FVector2D LawnSection = FVector2D::ZeroVector;

	// 113.2: with a LawnSection, stretches paved without lawn patches from the kerb to behind the houses
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FVector2D> PavedSections;

	// 118.2: views over the water of a lap with a coast (X from, Y to as fractions of the lap): there nothing of the scatter
	// taller than 1.5 m and no ad board stands on the sea side. Empty = none
	// 119.2: on a lap without a coast the free side is the right one
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FVector2D> ViewSections;

	// 119.2: how far from the middle of the road the views are kept free, in m; 0 = as far as the scatter reaches
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0"))
	float ViewDepthM = 0.f;

	// 119.1: ground cover: view distance in m (0 = WLDetail's alone, otherwise the shorter of the two) and share of its density
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0"))
	float GroundCoverCullM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0"))
	float GroundCoverDensityScale = 1.f;

	// 119.1: ground cover stays out of Lumen and the distance field, and pieces up to 1.2 m tall cast no shadow
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bCheapGroundCover = false;

	// 119.1: wet leaves on the edges of the asphalt and on the verge (AddLeafLitter)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bCanopyLitter = false;

	// 119.1: no ad boards inside these stretches of the lap (X from, Y to), and with bAdsOneSide one board at a time instead
	// of a pair
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FVector2D> NoAdSections;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bAdsOneSide = false;

	// 123.1: distance of the ad boards along the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "100"))
	float AdEveryM = 320.f;

	// 123.1: the only traffic sign of this world, in its own materials (camel sign of the Desert), and its spacing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UStaticMesh> OwnSignMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "100"))
	float OwnSignEveryM = 2200.f;

	// 119.2: single pieces beside the lap (AddLapPieces)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FWLLapPiece> LapPieces;

	// 119.2: hangs from the trees of the bOverhang layers: two or three per tree inside LianaSection (X from, Y to), one
	// from every other tree elsewhere. Its pivot is the upper end
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UStaticMesh> LianaMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FVector2D LianaSection = FVector2D::ZeroVector;

	// 119.1: rail along the river as well (off: only where the ground beside the road drops away), and wooden beams on
	// posts instead of the steel rail
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bRiverRail = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bTimberRail = false;

	// 121.2: fields between the villages (WLFields.h), drawn by the ground material with its static switch Fields. BakeLandscape
	// paints "Lawn" where they stop: at the roads, in the places and on every clearing and pond
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bFields = false;

	// Guard rail at the river and wherever the ground beside the road really drops (WLRailNeeded)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bGuardRails = true;

	// 71.2 Sella: stone walls along the roadside — retaining walls of three heights and dry stone borders where
	// the ground rises, a stone parapet where it falls away and no guard rail stands
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bRoadsideWalls = false;

	// 120.1: with bRoadsideWalls on a generated pass, walls only this far (m along the road) round its bends; 0 = all along
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0"))
	float WallsNearBendsM = 0.f;

	// 71.3 Sella: the roadside of a pass — delineator posts and snow poles along the verge, and from HairpinSigns a
	// numbered sign and curve arrows at every switchback
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bPassFurniture = false;

	// 122: from this fraction of the lap on (folded onto the way up) a steel rail only above a drop of 12 m, the stone parapet
	// of bRoadsideWalls takes the rest, as on the old pass roads; < 0 = off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float StoneEdgeFromFraction = -1.f;

	// 122: a printed sheet on the lower half of every third hairpin panel; none = no stickers
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> StickerMaterial;

	// 118.2: with bPassFurniture, orange snow poles all along the road instead of only above 1 900 m
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bSnowPoles = false;

	// Tunnel through a hill: closed box with portal and lamps
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bTunnel = false;

	// 119.2: the tunnel is a rough cave (cave_ring of make_jungle_models.py): rocks hide its portals, plants its roof
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bCaveTunnel = false;

	// Position and length of the tunnel, as a section of the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float TunnelFraction = 0.72f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float TunnelLengthM = 80.f;

	// 117.3: the ground rises beside the tube. False = a tunnel between houses, the terrain stays as it is
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bTunnelHill = true;

	// 74.4 Sella: the gallery on the Pordoi with its concrete portal and the underpass beneath the pass
	// shoulder. GalleryFraction is the entrance, the lengths are in metres, 0 = no gallery
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float GalleryFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float GalleryLengthM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float UnderpassLengthM = 20.f;

	// 74.4 Sella: a bridge crossing above the road; 0 = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float OverpassFraction = 0.f;

	// 74.4 Sella: concrete parapet with the red-white band over a section of the lap; equal = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float ParapetStartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float ParapetEndFraction = 0.f;

	// Start/finish arch at kilometer 0
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor GateColor = FLinearColor(1.f, 0.35f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FWLScatterLayer> ScatterLayers;

	// 71.5: decor that stands only in part of the lap, given by kilometre marks of the route
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FWLRoadsideZone> RoadsideZones;

	// Also scatter along the side paths: a world of places (ring per village) needs houses and trees there,
	// a world whose side paths are forest trails does not.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bScatterBranches = false;

	// 121.4: the closed rows are laid first and one after the other, no house stands in another, and everything else keeps up
	// to 1.5 m away from their walls
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bHousesKeepOut = false;

	// 121.4: three sagging wires from pole to pole of the power line (meshes named pole_*, FrontYawDeg 90)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bPowerWires = false;

	// 121.4: streets of the villages
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FWLStreetZone> StreetZones;

	// 121.4: with bFields: maize stands on its plots beside the road, bales lie on the harvested ones, a tractor with a
	// plough drives up and down one ploughed plot. A missing mesh is left out
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UStaticMesh> MaizeMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UStaticMesh> BaleMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UStaticMesh> TractorMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UStaticMesh> PloughMesh;

	// 121.4: the wheel of the mill (pivot in the axle, axle along Y), turned by PoseLife; its foot hangs in the nearest pond
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UStaticMesh> MillWheelMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FWLPathSite MillSite;

	// 121.5: what is heard from its place (FWLPathSite::Kind)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<FWLPathSite> SoundSites;

	// River to the right of the road, 0 = no river
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverWidthM = 0.f;

	// Distance from river center to road center
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverOffsetM = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverStartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverEndFraction = 1.f;

	// 117.3: the river is a canal: still dark water between paved quays with a railing (AddCanal)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	bool bCanal = false;

	// Water color; with WaterMaterial the scattering per metre of depth (109.3), otherwise the flat color
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	FLinearColor RiverColor = FLinearColor(0.02f, 0.12f, 0.15f);

	// Only with WaterMaterial: absorption per metre of depth, determines the hue (lots of blue gone = murky, brownish water)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	FLinearColor RiverAbsorption = FLinearColor(0.6f, 0.15f, 0.1f);

	// Water with waves and shore foam (M_Water); without a material flat in RiverColor
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	TObjectPtr<UMaterialInterface> WaterMaterial;

	// 119.2: a bank with bays and points (WLRiverBankCm), mud along the waterline (landscape layer "Sand") and ground that
	// rises to 15 cm below the road beside the water. The parallel river of a lap only
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	bool bNaturalBank = false;

	// 109.3: stones that stand out of the river, with white water behind them; empty = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	TArray<TObjectPtr<UStaticMesh>> RiverRocks;

	// Stream crossing the road, with a bridge: straight bed across the road
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	bool bRiverCrossing = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverCrossingFraction = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverCrossingWidthM = 10.f;

	// Waterfall over a rock face at the end of the river; without a rock no waterfall
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	TObjectPtr<UStaticMesh> WaterfallRock;

	// 119.2: on waterfall_sheet (make_jungle_models.py), which brings the width in its UV
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	TObjectPtr<UMaterialInterface> WaterfallMaterial;

	// 119.2: height of the ground behind the waterfall over the road in m, so the river comes out of a hill; 0 = flat
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River", meta = (ClampMin = "0"))
	float WaterfallHillM = 0.f;

	// 119.2: stepped pyramid to the right of the road on a level clearing (AddPyramid, models of make_jungle_models.py); if
	// it lies at the river, an old stone bridge leads across
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ruins")
	bool bRuins = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ruins")
	float RuinsFraction = 0.25f;

	// 119.2: rocks and plants the C++ of the Jungle places itself (falls, cave, pyramid), found by the start of their name:
	// rock_face_01, rock_face_02, boulder_01, mountainside, shrub_02, fern_02, anthurium. A property, so the map carries
	// them into the packaged game; a missing one is left out
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ruins")
	TArray<TObjectPtr<UStaticMesh>> WildProps;

	// City: cross streets with traffic lights and crosswalks, evenly distributed up to CrossStreetsEndFraction
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "0"))
	int32 CrossStreets = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float CrossStreetsEndFraction = 0.5f;

	// Square with fountain to the left of the road, < 0 = none; PlazaProps (e.g. benches) stand in a circle around the fountain
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float PlazaFraction = -1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<TObjectPtr<UStaticMesh>> PlazaProps;

	// 87.4: figure on the fountain's pedestal (scanned statue); empty = the old 3 m stone column
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TObjectPtr<UStaticMesh> PlazaStatue;

	// 87.4: manhole cover in the right lane every 60 m (sidewalk worlds); empty = the old black drain boxes at the kerb
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TObjectPtr<UStaticMesh> DrainMesh;

	// 91.3: without sidewalks, DrainMesh covers lie every 60-120 m inside these stretches of the lap (X from, Y to
	// as fractions): the villages
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<FVector2D> ManholeSections;

	// Harbor basin to the right of the road (100 x 60 m between the middles of its quay walls, which are two landscape
	// tiles wide) with promenade, containers and HarborBoats, < 0 = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float HarborFraction = -1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<TObjectPtr<UStaticMesh>> HarborBoats;

	// 113.2: the models of the promenade, found by name in AddHarborQuay (lamp, bench, lifebuoy, crate, cafe table, planter);
	// a missing one is left out. A property, so the map carries them into the packaged game
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<TObjectPtr<UStaticMesh>> HarborProps;

	// 113.4: landmarks of the City (make_landmarks.py), found by name in AddCityLandmarks; a missing one is left out
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<TObjectPtr<UStaticMesh>> LandmarkMeshes;

	// 113.4: where they stand: X fraction of the lap (< 0 = none), Y metres to the right of the middle of the road.
	// The wheel is 54 m across and stands turned, 22 m of it reach towards the road
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	FVector2D TowerSite = FVector2D(-1.f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	FVector2D WheelSite = FVector2D(-1.f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	FVector2D WaterTowerSite = FVector2D(-1.f, 0.f);

	// 104.12: small boats at the quay of a network fishing village (Calafonda)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TArray<TObjectPtr<UStaticMesh>> HarborFishingBoats;

	// 125.1: the sailing boats at the piers of a network marina (make_coast_props.py), their waterline at z 0; empty = the
	// fishing boats
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TArray<TObjectPtr<UStaticMesh>> HarborSailboats;

	// Boats out on the open sea (23.8): ship parts like HarborBoats, set out seawards of the waterline
	// wherever the water is deep enough; only for worlds with a sea (SeaClearanceM > 0)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TArray<TObjectPtr<UStaticMesh>> SeaBoats;

	// 87.4: channel buoys a little off the shore, a pair at each sea boat's stretch of coast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TObjectPtr<UStaticMesh> SeaMark;

	// 105.6: the cape lighthouses as a model (Fab, make_fab_models.py); null keeps the towers of cubes
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TObjectPtr<UStaticMesh> LighthouseMesh;

	// 106.18: the keeper's house beside each lighthouse as a model (a coast house, make_coast_models.py);
	// null keeps the white cube
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TObjectPtr<UStaticMesh> LighthouseHouseMesh;

	// Elevated railway over the left half of the carriageway, section of the lap; equal = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float RailStartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float RailEndFraction = 0.f;

	// 113.4: its models (make_transit_models.py), found by name in AddElevatedRail; without them no railway is built
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<TObjectPtr<UStaticMesh>> RailMeshes;

	// 113.3: bus stops with waiting people on the right sidewalk, one every BusStopEveryM; without the mesh none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TObjectPtr<UStaticMesh> BusStopMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "200"))
	float BusStopEveryM = 1500.f;

	// Spectators at the roadside where it climbs at least this steeply (%); 0 = none (except with bRaceCourse).
	// Every sixth group (every twentieth on the loop course) has a flag.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = "0"))
	float SpectatorGradePct = 0.f;

	// 120.1: where the crowd of a world without a race course is dense (from X to Y as fractions of the lap, Y may pass 1),
	// thin on the climbs between, on any grade inside. Empty = an even row on the climbs
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<FVector2D> SpectatorPeaks;

	// 122: the cables of the lifts the map builder placed, and the cabin that hangs on them
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<FWLCableLine> CableLines;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UStaticMesh> CabinMesh;

	// 122: where a placed brook or fall is heard, in cm
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<FVector> StreamSpots;

	// Bouncing material behind the spectators: the street figures hop through M_PersonSkin and M_PersonCloth,
	// this one dresses the Quaternius stand-in and any slot whose own material is missing (color via
	// BaseColorFactor); without it they stand still
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UMaterialInterface> SpectatorMaterial;

	// Race course: dense crowd along the whole loop course instead of only on climbs, plus banners at the roadside
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bRaceCourse = false;

	// 113.3: where along the lap a small group does something of its own (WLCrowd::Scene: dancers, clappers and two
	// photographers at the kerb) in place of the row of spectators
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<float> CrowdScenes;

	// 113.4: at night real light under the street lamps nearest to the rider (WLStreetLights.h), and lit lantern panes
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bLampLights = false;

	// Flocks of birds circling high above the course
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = "0"))
	int32 BirdFlocks = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FLinearColor BirdColor = FLinearColor(0.03f, 0.03f, 0.03f);

	// 75.3: where the flocks circle, as fractions of the lap (the jackdaws over the rock walls of the Sella);
	// empty spreads BirdFlocks evenly over the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<float> BirdFractions;

	// 120.1: a single bird of prey gliding its circle over the road at these fractions of the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<float> RaptorFractions;

	// 75.3: clearings for what the map builder places itself after the bake (the herds of the Sella pastures):
	// X and Y in cm, Z the radius in cm. Only low ground cover grows inside one, as in a soft clearing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Decoration")
	TArray<FVector> Clearings;

	// Animals beside and on the road (23.7): 0 none, 1 jungle (monkeys, macaws, snakes), 2 desert (camels, lizards)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = "0", ClampMax = "2"))
	int32 AnimalSet = 0;

	// Asphalt; without a material flat in RoadColor
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> RoadMaterial;

	// 122: the real ground under a course from ShapePoints instead of a slope of 35 % off the road: heights in decimetres
	// row by row (y ascending), shifted to the route's heights (Scripts/dem.py relief_grid). ReliefColumns 0 = off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TArray<int32> ReliefDm;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	int32 ReliefColumns = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	FVector2D ReliefOriginM = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain", meta = (ClampMin = "1"))
	float ReliefStepM = 20.f;

	// > 0: the grid is a patch in the old ground, which runs out over this width inside its edges
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain", meta = (ClampMin = "0"))
	float ReliefFadeM = 0.f;

	// Between these distances from the road the landscape sinks under the backdrop, which shows the same ground
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float ReliefSinkFromM = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float ReliefSinkToM = 450.f;

	// 122: level ground under houses and squares
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TArray<FWLLevelPad> LevelPads;

	// 125.1: asphalt with edge lines and wheel tracks drawn in the material, for the roads of a network away from its
	// junctions; empty = RoadMaterial everywhere and the lines as ribbons
	UPROPERTY(EditAnywhere, Category = "Look")
	TObjectPtr<UMaterialInterface> LinedRoadMaterial;

	// Grid spacing of the landscape in m
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float LandscapeQuadM = 2.f;

	// 104.3: a road network from Scripts/coast_network.json instead of a lap with side paths (the island coast).
	// Empty builds the seeded loop or the shape points, as before. Relative paths are taken from the project dir
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road")
	FString NetworkJson;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TObjectPtr<UMaterialInterface> LandscapeMaterial;

	// This is how far the terrain reaches beyond the course
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float TerrainMarginM = 1500.f;

	// Flat strip next to the road edge (shoulder, sidewalk)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float FlatWidthM = 6.f;

	// Transition from the flat strip to the natural hills
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float BlendWidthM = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float HillAmplitudeM = 20.f;

	// Typical width of a hill
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float HillScaleM = 400.f;

	// Mountains grow from MountainStartM distance to the road, 0 = no mountains
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float MountainHeightM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float MountainStartM = 500.f;

	// 120.1: bumps on the slope from the edge of the road corridor on, so the cone of a generated pass is no ruled
	// surface; 0 = off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain", meta = (ClampMin = "0"))
	float SlopeWaveM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain", meta = (ClampMin = "1"))
	float SlopeWaveScaleM = 70.f;

	// 120.1: level shelves on the slope of a generated pass for farms and the pass square: X fraction of the lap, Y m to
	// the right of the road centre (negative = left), Z radius in m. The road itself never moves
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TArray<FVector> Terraces;

	// Dunes (23.3): ridged noise on top of the hills gives long crests instead of round hills, 0 = off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain", meta = (ClampMin = "0"))
	float DuneHeightM = 0.f;

	// Crest-to-crest distance of the dunes
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float DuneScaleM = 150.f;

	// Oases (23.3): flat basin with a pond and trees a little way off the road
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	bool bOases = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	int32 OasisCount = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<TObjectPtr<UStaticMesh>> OasisTrees;

	// 123.1: oases at given places instead of the OasisCount spread ones: groups of OasisTrees, PondPlants as reeds at the
	// shore, OasisGrass and OasisBushes behind it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<FWLPathSite> OasisSites;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<TObjectPtr<UStaticMesh>> OasisGrass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<TObjectPtr<UStaticMesh>> OasisBushes;

	// 123.1: what the dunes are lowered by, so their troughs lie at the road instead of above it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert", meta = (ClampMin = "0"))
	float DuneBaseM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<FWLFlatSpot> FlatSpots;

	// 123.1: the ground stands CanyonHeightM over the road on both sides of this stretch of the lap; the walls in front of
	// it are a closed row of the scatter. End <= Start = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	float CanyonStartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	float CanyonEndFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	float CanyonHeightM = 20.f;

	// 123.1: red soil in the hollows between the dunes, baked as the landscape layer "Lawn"; SoilSections: X from, Y to as
	// fractions of the lap, Z how much of it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	bool bSoilLayer = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<FVector> SoilSections;

	// 123.4: with caravans the random camels stay away
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<FWLCaravan> Caravans;

	// 123.4: a flickering light 60 cm over the ground at night (camp fire, village)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<FWLPathSite> FireSites;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert", meta = (ClampMin = "0"))
	int32 Tumbleweeds = 0;

	// 123.4: tongues of sand on the edge of the asphalt
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert", meta = (ClampMin = "0"))
	float SandDriftPerKm = 0.f;

	// 121.4: village ponds at given places instead of the oases spread over the lap: a shallower basin, OasisTrees as three
	// willows, PondPlants at the shore and five PondBirds on the water
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TArray<FWLPathSite> PondSites;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TArray<TObjectPtr<UStaticMesh>> PondPlants;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TArray<TObjectPtr<UStaticMesh>> PondBirds;

	// Sea in +X with water level at Z = 0: The course is raised until its lowest point lies SeaClearanceM above the
	// water (0 = no sea). The coast follows the outer edge of the lap, beaches and cliffs alternate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast", meta = (ClampMin = "0"))
	float SeaClearanceM = 0.f;

	// Minimum distance road–waterline, headlands come on top. Raised to at least the transition to the road
	// (CoastDistance), otherwise it would lift the shore above the water.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	float CoastOffsetM = 50.f;

	// Terrain height (local, cm) at a location, for the analytic checks (drop, slope, lake depth, radius);
	// the decor places on LandscapeHeight, the grid the bake really has (81.1/81.3). bBranches = false while a side
	// path computes its own height: the corridor around the side paths flattens toward their height, so a
	// side path must not read its own corridor (51.4)
	float TerrainHeight(const FVector2D& Location, bool bBranches = true) const;
	// 122: the same without RoadBed: the ground beside the road, also where a triangle of the landscape reaches under it
	float OpenTerrainHeight(const FVector2D& Location, bool bBranches = true) const;

	// Builds a real landscape in the level from TerrainHeight (editor only, replaces a previous one)
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Terrain")
	void BakeLandscape();

	// 94.3: MPC_RVT.Blend for the props' ground blend, 0 where there is no landscape to sample (the station)
	void SetGroundBlend(bool bOn);

	// 81.1: the corner heights of one cell of the baked landscape. The scatter probes five points per piece
	// and a footprint shorter than a cell stays in one or two cells, so its probes share them.
	struct FLandscapeCell
	{
		FIntPoint Key = FIntPoint(-1, -1);
		float Corners[4] = { 0.f, 0.f, 0.f, 0.f };
		uint8 Loaded = 0; // 106.18: bit per computed corner (only the triangle a probe needs is computed)
	};
	// 81.1: the height the baked landscape really has at a location — TerrainHeight on the grid of
	// BakeLandscape, interpolated over the cell. Beside a cliff the landscape lies metres below
	// TerrainHeight, so the scatter places on this, otherwise a piece at the edge hangs in the air.
	// `Cells` is a scratch the caller keeps across its probes: a probe in a cell that is already there
	// costs no TerrainHeight call.
	float LandscapeHeight(const FVector2D& Location, const FBox2D& Bounds, FLandscapeCell* Cells = nullptr,
		int32 NumCells = 0) const;
	// 106.18: a grid vertex height for LandscapeHeight from the shared lock-free cache of the scatter pass;
	// the cache key is the grid vertex alone, so Bounds must be LandscapeBounds() (as all callers pass)
	float LandscapeCornerHeight(int32 Vx, int32 Vy, const FBox2D& Bounds) const;
	// 106.18: vertex heights (key in the high 32 bit, float bits in the low 32) shared by all scatter jobs
	TUniquePtr<std::atomic<uint64_t>[]> HeightVertexCache;
	// The area BakeLandscape covers: the road plus TerrainMarginM
	FBox2D LandscapeBounds() const;

	// Rebuild road and decor, e.g. after changing the detail level
	void Build();
	// 117.2: the light along the kerbs of Neon; the player's bike calls it every frame. Effort = power / FTP.
	// LapFraction lights the rings of the tower (117.3)
	void TickNeon(float DeltaSeconds, float Effort, float LapFraction);
	void TickStation(float LapPositionCm); // 124: the light of the chevrons; < 0 beside the lap
	void TickMeadow(const FVector& View); // 107.3: the player's bike calls it every frame with the camera
	void RebuildDetail(); // 106.18: detail level change: road wear and ground cover only

private:
	// 60.2 Share of the lap's own spline that gets ribbons; 1 unless a shaped course builds the way out only
	float GeometryEndFraction = 1.f;
	// 60.2 End of the geometry in cm of a spline of the given length — a hair short of the summit, see the body
	float GeometryEndCm(float Length) const;
	// 60.2 Distance on the lap folded into the way out: on an out and back course d and Length - d are one place
	float MirrorToAscent(float DistanceCm) const;
	// 26.4 Spline point where the ring ends and the ramp bridge leaves it; 0 for a flat ring
	int32 StationRingEndPoint = 0;
	// 26.4 First and last spline point of the level top turn: its pitch is close to level at the junctions, so
	// the deck width there has to follow the point range and not the pitch
	int32 StationTopStartPoint = 0;
	int32 StationTopEndPoint = 0;
	// 26.4 length and radius (cm) of the deck ring: reactors, hangar and ship orbits place themselves from it
	float StationRingLengthCm = 0.f;
	float StationRingRadiusCm = 0.f;
	// 27.1 Spline point indices of the elevated dives into the middle: narrow bridge, no hull, nothing beside it
	TArray<FIntPoint> StationDivePoints;
	// 27.1 Start and end of every full-width stretch of the ring, and their total length: glass arcs and decor
	// both place themselves as a share of these, so neither lands on a dive
	TArray<FVector2D> StationWideSpansCm;
	float StationWideCm = 0.f;

	void BuildSpline();
	void BuildNetworkSplines(); // 104.3: one spline per edge of NetworkJson, Spline is the first
	void BuildNetworkFromJson(); // 104.3: nodes, both directions per edge and the routes from NetworkJson
	void BuildNetworkSegments(); // 104.6: the data's timed marks as lap fractions of the active route
	void BuildLandField(); // 104.7: signed distance to the shore from the land outlines, on a 40 m grid
	float LandDistanceCm(const FVector2D& Location) const;
	// 106.17: the beach and cliff sections of the network as segments in a 500 m grid. Coast has 435 segments
	// and the scatter asks TerrainHeight millions of times; a ring search in the grid reads a handful of them
	// instead of all and stops once nothing outside the rings can change the answer (see AWLRoad::ShoreAt)
	struct FWLShoreSegment
	{
		FVector2D A = FVector2D::ZeroVector; // cm
		FVector2D B = FVector2D::ZeroVector;
		float WidthCm = 0.f; // section width for the beach profile
		float Cliff = 0.f;   // section cliff 0..1
		bool bCliff = false;
	};
	struct FWLShoreIndex
	{
		float CellCm = 50000.f;
		TArray<FWLShoreSegment> Segments;
		FIntPoint MinCell = FIntPoint(TNumericLimits<int32>::Max(), TNumericLimits<int32>::Max());
		FIntPoint MaxCell = FIntPoint(TNumericLimits<int32>::Lowest(), TNumericLimits<int32>::Lowest());
		// flat cell table: CellSegments[CellStart[i]..CellStart[i + 1]] belong to cell i of the grid
		TArray<int32> CellStart;
		TArray<int32> CellSegments;
		bool bHasCliff = false;
		bool bHasBeach = false;
		bool IsEmpty() const { return Segments.IsEmpty(); }
		int32 SizeX() const { return MaxCell.X - MinCell.X + 1; }
		int32 SizeY() const { return MaxCell.Y - MinCell.Y + 1; }
	};
	void BuildShoreIndex();
	// 106.17: beach width and cliff weight from the shores index; the values equal the former section walk
	// (WLCliffSectionWeight and BeachWidthCm) over all sections
	void ShoreAt(const FVector2D& Location, float InlandCm, bool bNeedCliffWeight, float& OutBeachCm,
		float& OutCliff, float& OutCliffness) const;
	FWLShoreIndex ShoreIndex;
	// 105.10: a network edge whose data says "surface": "sand" (index of NetworkData.Edges, 0 = Spline)
	bool IsSandEdge(int32 DataEdge) const
	{
		return bNetworkMode && NetworkData.Edges.IsValidIndex(DataEdge) && NetworkData.Edges[DataEdge].Surface == TEXT("sand");
	}
	// 105.2: the beach of a network shore that no section names: sand, 60 m
	static constexpr float DefaultBeachCm = 6000.f;
	bool LoadNetworkFile(FWLNetworkData& Out);
	void BuildPass();
	// 26.4 The station lap: a ring with a ramp tower instead of the plain circle; false for every other world
	bool BuildStationSpline();
	// Mountain height of the pass road (cm) over the distance to the mountain center, 0 without a pass
	float PassHeight(float RadiusCm) const;
	bool IsSnowBranch(int32 Branch) const { return !bNetworkMode && BranchSnow.IsValidIndex(Branch) && BranchSnow[Branch]; } // 118.2
	// 118.2: a spot beside the lap that lies nearer the water than the road point RoadAt; false in worlds without a lap coast
	bool IsSeaward(const FVector& Spot, const FVector& RoadAt) const;
	float ClimbCm(const FVector2D& Location) const; // 113.5: what the climb hill adds here, 0 without one
	TOptional<FVector2D> ClimbTop; // set in BuildSpline
	void BuildBranches();
	void BuildNetwork();
	void BuildRoutes();
	// Elevation gain of a sequence of edges: sum of the climbs, sampled every 10 m
	float ElevationGainM(const TArray<int32>& Edges) const;
	UMaterialInterface* ColorMaterial(const FLinearColor& Color, float Roughness = 0.9f);
	void AddRibbon(float WidthM, float ThicknessM, float TopOffsetM, UMaterialInterface* Material, float SegmentM, bool bDashed,
		float LateralOffsetM = 0.f, float StartFraction = 0.f, float EndFraction = 1.f, const USplineComponent* Path = nullptr,
		float CullM = 0.f); // 125.1: not drawn beyond CullM, 0 = always
	void AddAsphalt(const USplineComponent* Path, UMaterialInterface* Material); // 125.1
	float NetworkCullM(float Meters) const; // 125.1: draw distance of a ribbon in a network world, 0 = none
	bool UsesLinedRoad() const;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> TownPaving; // 125.4: slabs along the kerb, as SidewalkMaterial
	bool IsInRiver(float Distance, float Offset, float HalfSize) const;
	UStaticMeshComponent* AddBox(const FVector& Location, const FRotator& Rotation, const FVector& SizeM, const FLinearColor& Color);
	UStaticMeshComponent* AddBox(const FVector& Location, const FRotator& Rotation, const FVector& SizeM, UMaterialInterface* Material);
	// 92.9: one instanced component for repeated cubes (guard-rail posts, parapet blocks): thousands of
	// individual movable components were the cost, not the geometry
	UInstancedStaticMeshComponent* AddCubeLayer(UMaterialInterface* Material, float CullMeters);	// Shoulder, curb, guard rails, wear, bridge and tunnel
	void BuildRoadFurniture();
	// 120.1: with Pieces it only collects the 4 m pieces of the model guard_rail, otherwise it builds ribbon and posts
	void AddGuardRail(float StartFraction, float EndFraction, float Side, TArray<FTransform>* Pieces);
	void AddBridge();
	void AddNetworkBridges(); // 104.10: decks, railings, piers and towers on the data edges marked "bridge"
	void AddNetworkHarbors(); // 104.12: one basin per network place of kind town, harbour or village
	void AddNetworkLandmarks(); // 104.13: two lighthouses and the salt pans of the saline edge
	void AddNetworkBeachLife(); // 105.7: parasols, loungers, lifeguard towers, nets and huts on the sand beaches
	void AddNetworkPromenades(); // 104.14: the paved promenade along the lido edge
	void AddNetworkParapets(); // 104.26: stone parapet on the sea side of every cliff road
	float SeaSideOf(const class USplineComponent* S) const; // 105.11: +1/-1, the side of the right vector nearer the sea
	void AddNetworkTowns(); // 125.4: paved strips with lamps, benches, palms and tables in the towns (WLRoadCoast.cpp)
	bool TownPavingAt(const WLCoast::FStrip& Strip, float AwayM, float Side, float OutM, FTransform& Out) const;
	void AddNetworkSaltPans(); // 125.4
	void AddNetworkQuay(const FVector& P, const FVector& T, const FVector& R, float EdgeCm, float WidthCm); // 125.1
	void MoorBoats(const TArray<FVector>& Berths, float AlongYaw); // 125.1: X, Y of the berth, Z the side of the pier (+-1)
	bool LaunchBoat(TArray<TObjectPtr<UStaticMesh>> Parts, const FVector2D& Spot, const FVector2D& Along); // 125.1
	void PoseBoats(const FVector* Player);
	void CollectBeachProps(TArray<FWLBeachProp>& Out, int32& Clusters) const; // 125.5: the beach life and its people read the same list
	void AddTownCars(); // 125.5: parked cars on the paving of the network towns
	USplineComponent* NetworkSpline(int32 DataEdge) const;
	// 125.4: instanced props in components of their own (not in Structures, whose pieces stand on the ground), lamps lit
	void AddPropLayers(const TMap<UStaticMesh*, TArray<FTransform>>& Props, float CullMeters);
	void AddPropParts(TMap<UStaticMesh*, TArray<FTransform>>& Out, const TCHAR* Name, const FTransform& At) const; // from HarborProps and WildProps
	void AddNetworkFurniture(); // 104.9b: kilometre stones, junction signs and ad boards along every edge
	void AddTunnel();

	// 74.4 Pordoi: open gallery with portal and underpass, bridge above the road, concrete parapet
	void AddGallery();
	void AddOverpass();
	// ForcedSide = -1 or 1 pins the parapet to that side (the gallery's open part), 0 follows the terrain
	void AddParapet(float FromFraction, float ToFraction, float ForcedSide = 0.f);
	// Asphalt material with a different brightness (wear, patches), keeps the texture
	UMaterialInterface* TintedRoadMaterial(float Tint);
	// 43.4: the verge texture of this world, plain gravel color where the world has none. WidthM/WobbleM/FadeM/Side
	// override the material's edge parameters; 0 keeps the shoulder's own (106.3: the fringe over the tarmac)
	UMaterialInterface* ShoulderMaterial(float WidthM = 0.f, float WobbleM = 0.f, float FadeM = 0.f, float Side = 0.f);
	// 106.3: the frayed border of the asphalt, one band per side on top of the road edge; From/To are fractions of Path
	void AddEdgeFringe(const USplineComponent* Path, float FromFraction, float ToFraction, float Side = 0.f);
	// 106.3: distance to the LAP's centreline (edge 0), in cm. FindNearest answers for every edge of a network since
	// 104.4, so a side path asking "how far to the road I join" got 0 and lost its shoulder
	float DistanceToLapCm(const FVector2D& Location) const;
	// 106.3: true near a node where another road meets (WLJunctionSpots, filled once per build): the asphalt edge
	// fringe must stay off the crossing road's tarmac at its mouth
	bool NearJunction(const FVector& Location, float RadiusCm) const;
	// the two fringe materials of this build (+1 and -1), made once: a MID per band and run would be dozens
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> FringeMaterials;
	TArray<FVector> JunctionSpots;
	// Sea: long waves, clear Mediterranean blue. River: RiverColor with a current along the ribbon. Pond: clear and calm
	enum class EWater : uint8 { Sea, River, Pond, Dock, Oasis };
	UMaterialInterface* WaterSurface(EWater Kind);
	// Sea: coastline (X per 10 m in Y) and distance to it, > 0 seaward
	TArray<float> CoastX;
	float CoastY0 = 0.f;
	float TerrainLift = 0.f; // how much higher the terrain lies because the course was lifted over the sea
	void BuildCoast();
	float CoastDistance(const FVector2D& Location) const;
	// Position of the crossing stream in local coordinates, set in BuildSpline
	FVector CrossingCenter = FVector::ZeroVector;
	FVector CrossingDir = FVector::ZeroVector;
	bool IsInCrossing(const FVector& Location, float HalfSize) const;
	bool IsInTunnel(float DistanceCm) const;
	// 112.2: inside one of the ManholeSections, the places of a road without sidewalks (91.3); only the Villages set them
	bool IsInPlace(float DistanceCm) const;

	// 74.4: true inside the Pordoi works (gallery, underpass, the parapet stretch and below the bridge),
	// where no stone wall or steel rail stands
	bool InPordoiWorks(float DistanceCm) const;
	// 74.4: how far those works reach sideways at that distance, in centimetres, so nothing scattered
	// grows through the deck, the gallery wall or the parapet; 0 elsewhere on the lap
	float PordoiClearanceCm(float DistanceCm) const;
	// Guard rail at this place and side (-1 left, 1 right)? No spectators stand there either
	bool NeedsGuardRail(float DistanceCm, float Side) const;
	// Bridge: half length with supports next to the water; Margin widens the area (guard rails end before)
	float BridgeHalfCm() const { return RiverCrossingWidthM * 50.f + 600.f; }
	bool IsInBridge(float DistanceCm, float MarginCm = 200.f) const;
	// 106.22: on the deck of a network bridge over water (EdgeIndex in spline order; only in network mode)
	bool OnBridgeDeck(int32 EdgeIndex, float DistanceCm) const;
	void AddStartGate();
	void AddSegmentGates();
	// Arch over the road at this place of the lap (posts, banner, plate with its words on both faces, 113.7)
	// Back: the words for the way back where they differ
	void AddLapGate(float LapCm, const FLinearColor& Color, const FString& Words, const FString& Back = FString());
	void AddArch(const FVector& At, const FVector& Right, const FRotator& Rot, const FLinearColor& Color, const FString& Words, const FString& Back = FString());
	// Words on both faces of a sign, OutCm in front of its middle, no wider than RoomCm
	void WriteSign(const FVector& At, const FRotator& Rot, float OutCm, float RoomCm, float SizeCm, const FString& Words, const FString& Back);
	// Power-up arches: one per lap for each kind, color from WLPowerUp.h
	void AddPowerUpGates();
	void AddPyramid();
	// 119.2: middle of the pyramid's clearing, Z = height of its ground; set before the terrain is asked for
	TOptional<FVector> PyramidSite;
	void FindPyramidSite();
	UStaticMesh* WildProp(const TCHAR* Name) const;
	void AddLapPieces();
	void AddLeafLitter();
	// 119.2: a tree of a bOverhang layer, as the scatter placed it; Inward points to the road
	struct FOverhang
	{
		FVector At;
		FVector2D Inward;
		float Scale = 1.f;
		float Fraction = 0.f;
	};
	// 119.4: eight green parrots on the verge that fly up when the rider comes (WLAnimals::Flush)
	struct FFlock
	{
		FVector At, Forward, Away;
		float T = -1.f; // seconds since they took off, < 0 = they sit
	};
	TArray<FFlock> VergeFlocks;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> FlockBodies;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> FlockWings;
	// 119.4: butterflies around the rider, one component per colour, two instances (wings) per butterfly
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Butterflies;
	void AddFlutter();
	void TickFlutter(const FVector& Player, const FVector& Forward, float DeltaSeconds);
	void HangLianas(const TArray<FOverhang>& Trees, TArray<FTransform>& Out) const;
	void AddTimberRail(float StartFraction, float EndFraction, float Side);
	void AddCave(float Center, float Half);
	// 119.2: does the river run past the road on this side? Without bRiverRail neither rail nor board stands there
	bool OnRiverSide(float DistanceCm, float Side) const;
	// 119.2: half width of the river there; SideSign +1 = the bank away from the road (at RiverOffsetM > 0)
	float RiverHalfCm(float DistanceCm, float SideSign) const;
	static constexpr float PyramidPadCm = 2400.f; // radius of the level clearing round the pyramid
	// 119.2: materials for all instances of a mesh (wet rock), laid on by the scatter
	UPROPERTY(Transient)
	TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UMaterialInterface>> StructureMaterials;
	// 119.2: point lights that burn like fire at night (the bowls of the pyramid)
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPointLightComponent>> FireLights;
	TArray<float> FireCandela; // 123.4: parallel to FireLights
	// Stone bridge over the parallel river at DistanceCm; returns the deck's far end plus 4 m in metres from the
	// road centre, 0 where no river runs or without the model
	float AddRiverBridge(float DistanceCm);
	void AddWaterfall();
	// 109.3: stones in the river; RiverRockSpots keeps them (cm along the road, cm from the river's middle, radius in cm)
	// for the water around them, sorted, WLRiverRockGapCm or more apart
	void AddRiverRocks();
	TArray<FVector> RiverRockSpots;
	// Desert oases (23.3): pond and trees in a flat basin; the spots are found before the landscape is
	// baked so TerrainHeight can flatten the basin
	struct FOasis
	{
		FVector2D Center;
		float FlatCm = 0.f;
		float RadiusCm = 0.f;
		float RimCm = 3000.f; // 121.4: the basin rises to the terrain over this width
		float BlendCm = 0.f;  // 123.1: the road bank ends within this width there, 0 = BlendWidthM
		int32 Trees = 0;
		FString Name;
		float Phase() const { return static_cast<float>(FMath::Fmod(Center.X * 0.01, 6.28)); } // 109.3: bank line of its own
	};
	void FindOasisSpots();
	// 120.1: Terraces on the built spline, at the height of the pass there
	struct FTerrace
	{
		FVector2D Center;
		float RadiusCm = 0.f;
		float FlatCm = 0.f;
	};
	void FindTerraces();
	void PrepareRelief(); // 122: after BuildSamples
	TArray<float> ReliefDelta; // road height minus relief at every 200 m of the course, as FindNearest walks it
	TArray<FWLLevelPad> Pads;  // LevelPads with their heights
	FWLRoadBed RoadBed;        // 122: only on a recorded course, every other world keeps its ground
	TArray<FVector> BuiltRoad() const; // 122: the samples of the road that is built, an out and back course once
	void AddSupportWalls(UMaterialInterface* Stone); // 122: under a leg whose edge hangs over the leg below
	FBox2D PadBounds = FBox2D(ForceInit);
	TArray<FTerrace> TerraceSpots;
	void AddOases();
	// 123.1: the Desert (WLRoadDesert.cpp). Flat spots on the built spline, their level as an absolute height
	struct FFlatPlace
	{
		FVector2D Center, Along;
		FVector2D HalfCm;
		float RimCm = 0.f, LevelCm = 0.f;
		bool bSaltPan = false;
		float Mask(const FVector2D& Location) const;
	};
	TArray<FFlatPlace> FlatPlaces;
	void FindFlatPlaces();
	float DuneCrest(const FVector2D& Location) const; // 0..1, 1 on the crest line
	float SoilAt(const FVector2D& Location) const;    // share of red soil there
	void AddOasisPlants(const FOasis& Oasis, FRandomStream& Rng, int32& Trees);
	void AddSaltPan();
	void AddFires();
	void AddSandDrifts();
	bool AddCaravans(); // false without caravans or without the model: then the random camels come
	void AddTumbleweeds();
	void PoseDesert(const FVector* Player);
	struct FCamel { int32 Track = 0; float StartCm = 0.f, SpeedCm = 0.f; };
	TArray<TArray<FVector>> CamelTracks; // closed, points evenly spaced
	TArray<FCamel> Camels;
	TArray<FTransform> CamelPlaces;      // also read by the sound
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> CamelBodies;
	struct FTumbleweed { UStaticMeshComponent* Body = nullptr; FVector2D From, To; TArray<float> Ground; float Seed = 0.f; };
	TArray<FTumbleweed> TumbleBodies;
	// 121.4: the path of a site, false where there is none; the point lies on the road's height
	USplineComponent* PathOf(int32 Branch) const { return Branch < 0 ? Spline.Get() : BranchSplines.IsValidIndex(Branch) ? BranchSplines[Branch].Get() : nullptr; }
	bool SitePoint(const FWLPathSite& Site, FVector& Out) const;
	bool InStreetZone(float DistanceCm) const; // on the lap
	void AddStreets();
	// 121.4: a house of a closed row (bHousesKeepOut) on the ground, kept for the other jobs and the ground cover pass
	struct FHouseSpot { FVector2D Middle, Axis, Half; };
	TArray<FHouseSpot> HouseSpots;
	bool NearHouse(const FVector2D& Location, float MarginCm) const;
	// 121.2: (X, Y, radius) in cm where the fields stop besides the roads: clearings, ponds, the places on side paths
	TArray<FVector> LawnSpots;
	void FindLawnSpots();
	bool OnField(const FVector2D& Location) const; // no grass there: a plot with soil or a crop
	void AddPowerWires(const TMap<UStaticMesh*, TArray<FTransform>>& Placed);
	void AddFieldLife();
	void AddMill();
	void PoseCountry(const FVector* Player); // mill wheel and tractor
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> MillWheel;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Tractor;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Plough;
	FVector2D TractorMiddle = FVector2D::ZeroVector, TractorAlong = FVector2D(1.f, 0.f);
	float TractorRunCm = 0.f;
	float MillYaw = 0.f;
	TArray<FOasis> OasisSpots;
	void AddCrossStreets();
	// 113.1: a traffic light on every foot (+X along the road, +Y away from it), green along the road; bSideRed adds a
	// red lamp on the +Y face for the side street
	void AddTrafficLights(const TArray<FTransform>& Feet, float MastLowCm, float MastHighCm, bool bSideRed);
	void AddPlaza();
	void AddHarbor();
	void AddCanal(); // 117.3
	// 113.4: glowing panes and an entry in LampHeads for every street lamp of Comp; does nothing for other meshes
	void LightLamps(UInstancedStaticMeshComponent* Comp, const TArray<FTransform>& Lamps);
	void AddHarborQuay(float D, float EdgeM, float FarEdgeM, float HalfM, float WallM);
	void AddElevatedRail();
	void AddCityLandmarks(); // 113.4
	// 113.4: wheel and cabins at time LifeTime; with a player only when he is near enough to see it turn
	void PoseWheel(const FVector* Player);
	void AddCableCabins(); // 122
	void PoseCabins(const FVector* Player);
	FVector WheelHub = FVector::ZeroVector;
	FQuat WheelFacing = FQuat::Identity;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> WheelRotor;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> WheelCabins;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> LiftCabins;
	void AddBusStops();
	// 113.4: is there a bus stop, the station of the elevated railway or the path to the big wheel within MarginCm of this spot?
	bool NearTransit(const FVector& Spot, float MarginCm) const;
	TArray<FVector> TransitSpots;   // (X, Y, radius) in cm: what the boards, cars and crowd, which know no KeepOut, stay clear of
	TArray<float> BusStopCm;        // their places along the lap
	// 113.4: the train of the elevated railway: middle of the track at every support (road height), the way along the track
	// up to there, where the train stops at the station, its three cars from the first to the last
	TArray<FVector> RailTrack;
	TArray<float> RailTrackCm;
	float RailStationCm = 0.f;
	TArray<UStaticMeshComponent*> RailCars;
	bool bTrainMoves = false; // 117.4: PoseTrain
	void PoseTrain(const FVector* Player);
	// Living world (WLRoadLife.cpp): spectators and passers-by, flags, birds, cars on cross streets and at the roadside; Tick moves them
	void AddSpectators();
	void AddRaceBanners();
	void AddBirds();
	void AddCrossTraffic();
	void AddParkedCars();
	void AddAnimals();
	// Start gate, segment or power-up arch within MarginCm of this place of the lap?
	bool NearGate(float DistanceCm, float MarginCm) const;
	// Wattlands advertising boards along both roadsides
	void AddAds();
	// Kilometre stones, direction signs at the junctions and place-name boards (23.8)
	void AddSigns();
	// 87.8: the imported traffic signs (no entry, give way, arrows) along the verge
	void AddTrafficSigns();
	// 94.2: Megascans/Fab decals on the asphalt
	void AddDecals();
	// 95.3: boards on the street-facing walls recorded by Scatter() — after it, so they hang on
	// real facades instead of a guessed offset
	void AddWallArt();
	// Boats on the open sea of the coast world (23.8)
	void AddSeaBoats();
	// Neon world: glowing arches and signs
	void AddNeon();
	void AddNeonTower(); // 117.3
	WLShade::FCasters Shade; // 126.3: filled at the end of Build
	TArray<TWeakObjectPtr<AActor>> Backdrops;
	void BuildShade();
	void AddAirship(); // 117.4: over the light canyon, PoseLife moves it
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Airship;
	// 117.4: what SoundPlaces offers in Neon: tubes on poles, bars behind every fifth sign on a wall
	TArray<FVector> NeonHumSpots, NeonBarSpots;
	void AddNeonWallSigns(); // 117.2: signs at right angles on the walls recorded by Scatter()
	float NeonPhase = 0.f, NeonPhaseFast = 0.f; // 117.2: TickNeon
	// 26.1 Space station (WLRoadStation.cpp): deck ring with hull, glass floor and railings, ramp tower,
	// reactors, lasers, hangar and ships
	void AddStation();
	// 26.5/26.6 Fusion reactors with laser beams, deck edge lights, a hangar with parked ships and droids,
	// freight on the inner deck, and ships that circle the station
	void AddStationDecor(UMaterialInterface* Plating, UMaterialInterface* Glow);
	bool AddStationPortal(); // 124: false when the model is missing
	TArray<FVector> StationReactors; // 124: middle of each core, for the hum
	FVector StationPad = FVector::ZeroVector; // 124: middle of the landing pad in the hangar
	// 26.6/27.3 Moves the circling ships along their orbits and the rovers along the deck; called from Tick
	void PoseStationMoving(const FVector& Player);
	void AddStationDives(UMaterialInterface* Plating); // 124
	void AddStationTower(UMaterialInterface* Plating, UMaterialInterface* Glow); // 124
	TArray<FVector2D> StationDivesCm; // 124: start and end of each dive on the lap
	FVector StationTowerCm = FVector::ZeroVector; // 124: middle of the ramp tower at ring height; zero without a ramp
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> StationCabins[3];
	// 124: one piece floating beside the third dive, WLStation::DriftPose moves it
	struct FWLDrift
	{
		UInstancedStaticMeshComponent* Comp = nullptr;
		int32 Index = 0;
		int32 Seed = 0;
		FTransform Frame; // the road there
		FVector Home;     // in that frame
		float Scale = 1.f;
		bool bFar = false;
	};
	TArray<FWLDrift> StationDrift;
	// 124: the ship that lands in the hangar on one lap and leaves on the next (WLStation::DockPose)
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> StationShip;
	FVector StationDockIn = FVector::RightVector; // from the road into the hangar
	float StationDockYaw = 0.f;
	float StationShipLiftCm = 0.f; // pivot over the landing gear
	float StationDockStart = -1.f; // LifeTime when the flight began, < 0 = none
	bool bStationDocked = false;
	bool bStationDockArmed = true;
	void TickStationDock(const FVector& Player);
	// 124: a drone that flies to and fro along the parapet and welds now and then
	struct FWLDrone
	{
		UStaticMeshComponent* Mesh = nullptr;
		UMaterialInstanceDynamic* Spark = nullptr;
		float FromCm = 0.f;
		float RightCm = 0.f;
		float Phase = 0.f;
	};
	TArray<FWLDrone> StationDrones;
	// One ship on a circular orbit over the station; Angle = Phase + LifeTime * SpeedRad
	struct FWLShip
	{
		UStaticMeshComponent* Mesh = nullptr;
		float RadiusCm = 0.f;
		float HeightCm = 0.f;
		float SpeedRad = 0.f;
		float Phase = 0.f;
	};
	TArray<FWLShip> OrbitShips;
	// 87.6 the spawned dock droids: Build() runs several times per map, so each run clears the last
	TArray<TWeakObjectPtr<AActor>> StationDroids;
	// 27.3 One rover patrolling a full-width stretch of the deck between two dives: out to the end of the
	// stretch and back again. LiftCm puts the mesh's lowest point on the deck
	struct FWLRover
	{
		UStaticMeshComponent* Mesh = nullptr;
		int32 Span = 0;
		float PhaseCm = 0.f;
		float SpeedCm = 0.f;
		float OutCm = 0.f;
		float LiftCm = 0.f;
		float HalfLengthCm = 0.f; // keeps the nose off the taper where the deck narrows and the parapet closes in
		float YawOffsetDeg = 0.f; // 90 when the kit mesh is modelled along Y instead of X
		FVector2D CenterCm = FVector2D::ZeroVector; // pivot to the model's box centre, in the model's own frame
	};
	TArray<FWLRover> DeckRovers;
	// 120.1: bGlide holds the wings still (bird of prey), WingCm is the middle of a wing from the body
	// 123.4: a vulture is one mesh: Wings[1] is nullptr then
	struct FBird { UStaticMeshComponent* Wings[2]; FVector Center; float Radius, Speed, Phase; bool bGlide = false; float WingCm = 20.f;
		UStaticMeshComponent* Body = nullptr; }; // 125.5: a gull: body and two wings turning in the shoulder
	// 125.1: a boat that goes to and fro on a straight course (LaunchBoat, PoseBoats)
	struct FSailing { TArray<UStaticMeshComponent*> Parts; FVector2D From, Along; float SpanCm, Speed; FVector Centre; };
	TArray<FSailing> Sailing;
	struct FFlag { TArray<UStaticMeshComponent*> Strips; FVector Top; float Phase; };
	// One vehicle model (25.5, table in WLRoadLife.cpp) per car; Ahead is the vehicle in front in the same lane (23.6)
	struct FCar { UStaticMeshComponent* Body; int32 Crossing; float Dir, S; float LengthCm = 0.f; int32 Ahead = 0; float HalfWidthCm = 0.f; };
	// 117.2: head and tail lights of the cross traffic in Neon, two instances per car in the order of Cars
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> CarLights[2];
	TArray<FTransform> CarLightPlaces[2];
	// 23.7 One animal on its path (WLAnimals.h): a loop around Center with half axes Along (Forward) and Across
	// (Right), U in loops plus LifeTime * Speed; or with bCross the line Center +- Right * Across, U 0..1 walked
	// in Tick. Ground holds the ground height at GroundSamples points along the path; Lift raises flyers.
	struct FAnimal
	{
		TArray<UStaticMeshComponent*> Parts;
		int32 Kind = 0;
		bool bModel = false; // 119.4: built from AnimalModels instead of the boxes of AnimalParts
		bool bCross = false;
		FVector Center, Forward, Right;
		float Along = 0.f, Across = 0.f, Lift = 0.f, PathCm = 1.f, Speed = 0.f, U = 0.f, Dir = 1.f, RoadLo = 0.f, RoadHi = 0.f;
		TArray<float> Ground;
	};
	// 25.5 Vehicle models and car paints, loaded once and kept across Build() calls; false (with a warning)
	// while the models are not imported
	bool ReadyVehicles();
	UStaticMeshComponent* AddVehicle(int32 Model, UMaterialInterface* Paint);
	// Mesh and slot materials by slot name; Paint is used where the model has no paint of its own
	void DressVehicle(UStaticMeshComponent* Body, int32 Model, UMaterialInterface* Paint);
	// Paint for one vehicle: mostly a neutral color, sometimes a bright one
	UMaterialInterface* RandomPaint(FRandomStream& Rng);
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> VehicleMeshes;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> CarPaints;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> InstancePaint; // 113.4: M_CarPaint, takes the paint of a parked car from its instance data
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> ModelPaints; // per model, nullptr = random car paint
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInterface>> SlotMaterials;
	TArray<FBird> Birds;
	TArray<FFlag> Flags;
	TArray<FCar> Cars;
	TArray<FAnimal> Animals;
	float LifeTime = 0.f;
	// Bring birds, flags, cars and animals to their pose at time LifeTime; with a player only near it
	void PoseLife(const FVector* Player);

	// 46.2 One spectator that can swap its baked pose for an animated figure near the rider. Hism and
	// Instance name the place it currently occupies (scale 0 while an animated figure stands there) and
	// Transform restores it. The twin does not copy the HISM's slot materials: it wears its own, tinted per
	// place in UpdateCrowd (CrowdSlotMaterials), so the figures around the rider differ in colour.
	struct FWSpectator
	{
		UHierarchicalInstancedStaticMeshComponent* Hism = nullptr;
		int32 Instance = 0;
		FTransform Transform;
		uint8 Loop = 0;  // a WLCrowd::ELoop, the index into CrowdLoopNames (WLRoadLife.cpp)
		// 96.2: how the baked pose meets the loop, which sets where the animated twin starts (WLCrowd::StartPhase)
		WLCrowd::EStart Start = WLCrowd::EStart::Rest;
		bool bKeepLoop = false; // 113.3: one of a scene, who dances or takes pictures instead of reacting to the rider
		uint8 Figure = 0;  // 87.10: index into the figure set AddSpectators loaded (CrowdMeshes)
		// 46.3: a pedestrian walks a short stretch from its place instead of standing in its stride pose.
		// WalkDir is the pavement's direction at that place (the pose's own yaw is up to 20° off it).
		bool bWalk = false;
		FVector WalkDir = FVector::ForwardVector;
		int32 WalkGroup = INDEX_NONE; // 87.10: the sidewalk group this walker belongs to (shared walk clock)
		// 46.4: which of the three head shapes this figure wears (the code in the mesh's colour attribute:
		// 0.25 cap, 0.5 beanie, 0.75 long hair); the material hides the other two
		float Head = 1.f;
		// 96.3: a sign holder's card. While the animated twin stands here the card follows its hands
		// (MoveCrowd); CardRest is where it hangs at the baked pose (relative to the road), restored on release
		UStaticMeshComponent* Card = nullptr;
		FTransform CardRest;
	};
	TArray<FWSpectator> Spectators;
	// The spectators' places in one plain array: the search walks it every quarter second and has no use
	// for the rest of the record
	TArray<FVector> CrowdPlaces;
	// Pool of skeletal figures, one per place in reach; CrowdShown holds the spectator index each pool
	// slot currently stands in, INDEX_NONE while free. The loops and meshes are loaded once.
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> CrowdPool;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> CrowdPhones; // 110.2: one hidden phone per pool slot, for the photo loop
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMesh>> CrowdMeshes; // one per figure of the set in use (AddSpectators)
	TArray<float> CrowdHeights; // 110.1: each figure's own height, m
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequence>> CrowdLoops;  // the first figure's loops (CrowdLoopNames), then the next's
	// 87.10: the Sketchfab and Rocketbox figures' slot materials by slot name, shared by their baked poses and animated twins
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInterface>> PackMaterials;
	// Eight materials per pool slot (skin, shirt, trousers, shoes, hair, eye, iris, cap): a twin wears its own
	// colours instead of copying the pose mesh it replaced, which would give every figure of one pose the
	// same clothes
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> CrowdSlotMaterials;
	TArray<int32> CrowdShown;
	// 46.3: how far a figure has slid onto its stretch, 0 at the moment the pool takes its place. It starts where
	// the baked pose stood, so wherever the pool edge lies the swap is a short slide, never a jump
	TArray<float> CrowdFadeIn;
	// 96.4: how far (deg) each slot's body has turned from the baked heading towards the rider
	TArray<float> CrowdYaw;
	// Seconds since the crowd was last matched to the rider's place
	float CrowdClock = 0.f;
	// 87.10: seconds each pool slot's pedestrian has been walking since the pool took its place; drives its stretch
	// from half way along it to just short of its end, where it stands (MoveCrowd)
	TArray<float> CrowdWalkTime;
	// Distance at which the pool hands a place back (46.3): in a dense crowd it fills long before the full
	// reach, and a walker dropped there would jump the length of its stretch. 113.1: CrowdReachGoalCm is measured
	// at the rider on every match (UpdateCrowd), CrowdReachCm glides after it (MoveCrowd), so that no walker jerks
	float CrowdReachGoalCm = 0.f;
	float CrowdReachCm = 0.f;
	// 53.2: figures taken into the pool since the last line, how many of those places came back within five
	// seconds (a flap — the figure the rider saw was replaced by itself), and when the line was written
	int32 CrowdSwaps = 0;
	int32 CrowdRetakes = 0;
	int32 CrowdSwitches = 0; // 96.4: loop switches since the last line (MoveCrowd)
	// When the pool last took each place (the time of the take, not of its release). A time stamp rather than
	// a set per window, so a place that was taken, released and taken again across a line boundary still
	// counts as the flap it is
	TMap<int32, double> CrowdTakenAt;
	double CrowdSwapLogAt = 0.0;
	// Puts animated figures in the pool where the rider is and hands the rest back (46.2); without a rider
	// (null) every place gets its baked pose. 96.4: Forward is the rider's heading (road space), for ReactLoop
	void UpdateCrowd(const FVector* Player, const FVector& Forward);
	// 110.2: the loop (WLCrowd::ELoop) the spectator at Place plays with the rider where Player is
	int32 CrowdReaction(int32 Place, const FVector& Player, const FVector& Forward) const;
	// 46.3 Moves the walking twins along their stretch; runs every frame, the pool is matched only four
	// times a second (an update at that rate would show as stutter)
	void MoveCrowd(const FVector* Player, const FVector& Forward, float DeltaSeconds);
	// 46.3 How open a pedestrian's walk still is: 1 at the place, 0 where the baked pose takes over. The pool
	// hands a place back only at 0, so the swap is never a jump
	float CrowdWalkFade(const FVector& Place, const FVector& Player) const;
	// 113.4: the bulbs of the street lamps of Scatter and AddHarborQuay (road space, a little towards the road), and the pool of lights
	TArray<FVector> LampHeads;
	// 117.3: where the groups of CrowdScenes stand: Edge on the edge of the asphalt, Along and Out as the axes of
	// WLCrowd::FScenePerson. AddNeon puts a stall behind each
	struct FSceneSpot { FVector Edge, Along, Out; };
	TArray<FSceneSpot> SceneSpots;
	TArray<FLinearColor> LampColors; // 117.1: parallel to LampHeads, the signs of Neon light in their own colour
	WLStreetLights::FPool LampSlots;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPointLightComponent>> LampPool;
	void AddLampLights();
	// bMatch: pick the lamps again (four times a second); fading and the night level follow every frame
	void UpdateLampLights(const FVector& Player, const FVector& Forward, float DeltaSeconds, bool bMatch);
	// Cross street at this place of the lap (half width plus MarginCm)?
	bool IsAtCrossStreet(float DistanceCm, float MarginCm) const;
	// 117.1: kerb and sidewalk on this side of the lap (-1 left, 1 right)? Open at side paths and cross streets
	bool HasSidewalk(float DistanceCm, float Side) const;
	float CrossStreetCm(int32 Index) const;
	// Harbor basin: position along the lap and laterally (cm, right > 0)
	static constexpr float HarborHalfCm = 5000.f;
	float HarborNearCm() const { return (RoadWidthM * 0.5f + 10.f) * 100.f; }
	float HarborFarCm() const { return HarborNearCm() + 6000.f; }
	// Fixed structures (ruin, rock) as instances, Scatter places them with the decor; KeepOut: (X, Y, radius) in cm without decor
	TMap<UStaticMesh*, TArray<FTransform>> Structures;
	TArray<FVector> KeepOut;
	// Same as KeepOut, but ground cover may still grow there: a clearing around a landmark loses trees and
	// shrubs, not the grass and ferns that make it read as a jungle gap instead of mown lawn
	TArray<FVector> SoftKeepOut;
	void Scatter(bool bGroundOnly = false);
	// 107.3: dense grass around the camera (WLRoadMeadow.cpp); a rebuild or a new detail level starts it over
	void ResetMeadow();
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> MeadowComponent;
	TSharedPtr<WLMeadow::FRing> MeadowRing;
	bool bMeadowTried = false;
	bool bMeadowCut = false;        // 121.2: the young crop is harvested (autumn)
	bool bMeadowFilled = false;     // the first fill takes the whole ring at once
	TArray<FVector> MeadowKeepOut;  // (X, Y, radius) in cm, paving that only the meadow has to spare: the promenade
	TArray<FBox2D> MeadowBoxes;     // the same for placed squares and car parks
	float MeadowRockZ = 0.8f;       // RockSlope of the ground material
	float MeadowSnowM = 100000.f;   // SnowStartM, SnowSign: snow above (1) or sand below (-1) that height
	float MeadowSnowSign = 1.f;
	float MeadowHighM = 100000.f, MeadowHighBlendM = 1.f; // 122: HighStartM and HighBlendM of the ground material
	// 106.18: a detail level change updates only the dependent decor (road wear ribbons from level High, the
	// ground cover density and view distance) instead of rebuilding the whole road
	void AddRoadWear();
	// 106.18: the HISM components Scatter made for the ground cover and the components AddRoadWear made
	TArray<UHierarchicalInstancedStaticMeshComponent*> GroundScatterComponents;
	TArray<USceneComponent*> WearComponents;
	void BuildSamples();

	// 95.3: the street-facing face of a scattered building, as Scatter() placed it: the face centre on the
	// ground, the road's yaw (for a board's thin axis) and the face normal's yaw (to set the board off the wall)
	struct FWLBuildingWall
	{
		FVector Face = FVector::ZeroVector;
		float RoadYaw = 0.f;
		float NormalYaw = 0.f;
	};
	TArray<FWLBuildingWall> BuildingWalls;

	// Nearest point of the road to a location (2D)
	struct FNearest
	{
		float Distance = 0.f;   // horizontal, cm
		float RoadZ = 0.f;      // road height there
		float SmoothZ = 0.f;    // 60.3 height without the jump at a nearest-sample border, = RoadZ unless shaped
		float SmoothDelta = 0.f; // 122: how far the road lies above the relief around here, 0 far from it
		float Signed = 0.f;     // > 0 right of the road
		float Along = 0.f;      // position along the course, cm; 104.4: in network mode along the nearest edge
		FVector2D Point = FVector2D::ZeroVector; // 125.5: the nearest sample itself, only in network mode
		bool bBridge = false;   // 104.10: the nearest road sample lies on a bridge, so the ground keeps its shape
	};
	FNearest FindNearest(const FVector2D& Location) const;
	float LawnAt(const FNearest& Near, const FVector2D& Location) const; // 113.2: share of lawn there, baked and asked by the meadow ring
	float MudAt(const FVector2D& Location, const FNearest& Near) const; // 119.2: share of river mud, with bNaturalBank
	// 104.4: the network puts every road sample into one 100 m grid, so a probe does not scan 50 000 points
	struct FWLRoadGrid
	{
		float CellCm = 10000.f;
		TArray<FVector> Points;
		TArray<FVector> Rights;
		TArray<float> AlongCm; // the sample's distance along its own spline
		TArray<uint8> BridgeFlags; // 104.10: sample lies on a bridge edge, parallel to Points
		TMap<FIntPoint, TArray<int32>> Cells;
		FIntPoint CellMin = FIntPoint(TNumericLimits<int32>::Max(), TNumericLimits<int32>::Max());
		FIntPoint CellMax = FIntPoint(TNumericLimits<int32>::Lowest(), TNumericLimits<int32>::Lowest());
		bool IsEmpty() const { return Points.IsEmpty(); }
	};
	void BuildRoadIndex();
	FNearest FindNearestInGrid(const FVector2D& Location, bool bSkipBridge = false,
		float MaxCm = TNumericLimits<float>::Max()) const;
	FWLRoadGrid RoadGrid;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USplineComponent> Spline;

	// Road points every 2 m, for fast distance queries
	TArray<FVector> Samples;
	TArray<FVector> SampleRights;
	float SampleStep = 0.f;
	FVector2D NoiseOffset = FVector2D::ZeroVector;
	TArray<FVector2D> PassProfile; // (radius, height) in cm, ascending by radius

	// Network of spline points and edges; DefaultRoute is the lap of the active route
	FWLRoadNetwork Network;
	TArray<int32> DefaultRoute;
	TArray<int32> LeadInRoute;
	FWLRouteTable RouteTable, LeadInTable, LapTable; // 122: of DefaultRoute, LeadInRoute and the lap (route 0), from SetActiveRoute
	TArray<FWLRoute> Routes;
	int32 ActiveRoute = 0;
	TArray<FWLRoadEdgePath> EdgePaths; // parallel to Network.Edges

	// Side paths: one spline each, nodes of the ends in the main lap, points for decor exclusion
	UPROPERTY(Transient)
	TArray<TObjectPtr<USplineComponent>> BranchSplines;
	TArray<FIntPoint> BranchNodeIndices;
	TArray<int32> BranchEdgeStarts; // first network edge per side path, parallel to BranchSplines
	TArray<FString> BranchRouteNames; // route name per side path, parallel to BranchSplines (empty = "Nebenweg N")
	// 104.3: network mode. Spline is the first edge, BranchSplines holds the others; NetworkFirstEdge[i] is the
	// forward network edge of data edge i (its backward twin follows), so a route edge is first + (reverse ? 1 : 0)
	FWLNetworkData NetworkData;
	TArray<FWLNetworkSegmentDef> NetworkSegments; // parsed once, placed per active route
	// 104.7: signed distance to the shore in cm, positive on land; 40 m cells over the landscape bounds
	TArray<float> LandField;
	FVector2D LandOrigin = FVector2D::ZeroVector;
	int32 LandDimX = 0;
	int32 LandDimY = 0;
	static constexpr float LandCellCm = 4000.f;
	TArray<FString> NetworkEdgeIds;
	TArray<FString> NetworkEdgeBridge; // 104.10: bridge kind per data edge (spline order), empty for plain road
	// 104.29: the water stretches of a bridge edge in cm along it; only there is a sample a bridge sample
	TArray<TArray<FVector2D>> NetworkEdgeWaterCm;
	// 104.12: a network harbour: the basin rectangle in world space, dug to -6 m by TerrainHeight
public:
	struct FWLHarborSpot
	{
		FVector Centre = FVector::ZeroVector; // basin middle, XY
		FRotator Rot = FRotator::ZeroRotator; // road direction at the basin (yaw)
		FVector2D Half = FVector2D::ZeroVector; // along the road, away from it
		FVector2D ChannelCentre = FVector2D::ZeroVector; // channel middle, XY
		FVector2D ChannelHalf = FVector2D::ZeroVector; // across the channel, along its length
		bool bMarina = false; // jetties and masts instead of ships
	};
	const TArray<FWLHarborSpot>& GetHarborSpots() const { return HarborSpots; }
private:
	TArray<FWLHarborSpot> HarborSpots;
	TArray<int32> NetworkFirstEdge;
	bool bNetworkMode = false;
	TArray<FVector> BranchSamples;
	TArray<FIntPoint> BranchSampleRanges; // (start, count) per side path in BranchSamples, parallel to BranchSplines

	// Crossing of two side paths: the intersection lies in both splines (same point, same height)
	// and becomes a shared node in the network where one can turn onto the other road
	struct FWLBranchCrossing
	{
		int32 BranchA = INDEX_NONE;
		int32 PointA = INDEX_NONE;
		int32 BranchB = INDEX_NONE;
		int32 PointB = INDEX_NONE;
		FVector Location = FVector::ZeroVector; // the same point in both splines so that the network has one node
	};
	TArray<FWLBranchCrossing> BranchCrossings;
	TArray<int32> BranchCrossingNodes; // shared network node per crossing, parallel to BranchCrossings
	// Half length of the junction area along road A, from the crossing angle
	float JunctionHalfCm(const FWLBranchCrossing& Crossing) const;
	// Crosswalks, curb and traffic lights at every junction
	void AddJunctionFurniture();
	// 87.4/91.3: one DrainMesh cover in the middle of the right lane at distance D, tilted with the grade, rim half a
	// centimetre proud of the asphalt; false (nothing placed) on a bridge
	bool AddManhole(float DistanceCm);
	// 91.4: paint and chalk on the asphalt up to EndCm: give-way teeth where a paved side path joins, bike
	// pictograms in the city lanes, chalked words on the climbs
	void AddRoadMarkings(float EndCm);
	// Decor clearance to the side paths; ExcludeBranch skips one road (scattering along that road itself) and
	// checks it with ExcludeRadiusCm instead, so only its asphalt is excluded.
	bool NearBranch(const FVector& Location, float RadiusCm, int32 ExcludeBranch = INDEX_NONE, float ExcludeRadiusCm = 0.f) const;
	// 107.4: whether a piece of this radius reaches the asphalt of any side path, measured on the splines
	bool OnBranchRoad(const FVector& Location, float RadiusCm) const;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BaseMaterial;

	UPROPERTY(VisibleAnywhere, Category = "Terrain")
	TObjectPtr<AActor> Landscape;
};
