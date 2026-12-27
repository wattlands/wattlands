#pragma once

#include "CoreMinimal.h"
#include "WLParticles.h"

// 23.7 Animals on fixed paths. Herds and flocks walk an elliptic loop beside the road with their members a
// fixed step apart along it, so they never meet; single animals cross the road on a straight line, keep off
// the asphalt while the rider is near, and one caught on it hurries to the nearer edge.
namespace WLAnimals
{
	// A crosser waits while the rider is closer than this to its path (60 m: 4 s at 50 km/h, enough to get clear)
	inline constexpr float NearCm = 6000.f;
	// Camel loop, 60 x 30 m, and the step between caravan members along it: at least 4.7 m at the tight ends
	inline constexpr float CamelAlongCm = 3000.f;
	inline constexpr float CamelSideCm = 1500.f;
	inline constexpr float CamelGapU = 0.05f;
	// Ground heights stored along each path
	inline constexpr int32 GroundSamples = 32;

	// Point on an elliptic loop around its center, U in loops (any real number), X along the road, Y across
	inline FVector2D Loop(float U, float AlongCm, float SideCm)
	{
		const float A = UE_TWO_PI * U;
		return FVector2D(AlongCm * FMath::Cos(A), SideCm * FMath::Sin(A));
	}

	// Ground height at U from heights sampled evenly along the path: a loop wraps round, a crossing line runs 0..1
	inline float GroundAt(const TArray<float>& Ground, float U, bool bCross)
	{
		const int32 N = Ground.Num();
		const float X = bCross ? FMath::Clamp(U, 0.f, 1.f) * (N - 1) : FMath::Frac(U) * N;
		const int32 Lo = FMath::Min(FMath::FloorToInt(X), N - 1);
		return FMath::Lerp(Ground[Lo], Ground[(Lo + 1) % N], X - Lo);
	}

	// 119.4: parrots on the verge that a rider startles: T seconds after take-off, X how far they are away from the road, Y how
	// high, in cm. Gone after FlushSeconds
	inline constexpr float FlushNearCm = 3500.f;
	inline constexpr float FlushBackCm = 30000.f;
	inline constexpr float FlushSeconds = 5.f;
	inline FVector2D Flush(float T)
	{
		return FVector2D(2200.f * FMath::SmoothStep(0.f, FlushSeconds, T), 900.f * FMath::SmoothStep(0.f, 3.f, T));
	}

	// 119.4: a butterfly in a box of ButterflyBoxCm around Base: it drifts and flutters in the world, moving Base moves only the
	// box. Its height follows Base, so it stays over the road. Seed 0..1 per axis
	inline constexpr double ButterflyBoxCm = 2400.0;
	inline FVector Butterfly(const FVector& Seed, double Time, const FVector& Base)
	{
		const double Turn = 2.0 * UE_DOUBLE_PI * Seed.Z;
		FVector At = Base + WLParticles::WrapLocal(Seed, Time, FVector(50.0 * FMath::Cos(Turn), 50.0 * FMath::Sin(Turn), 0.0), Base,
			ButterflyBoxCm, 100.0);
		At.X += 15.0 * FMath::Sin(2.3 * Time + 40.0 * Seed.X);
		At.Y += 15.0 * FMath::Cos(1.9 * Time + 40.0 * Seed.Y);
		At.Z = Base.Z + 50.0 + 150.0 * FMath::Frac(Seed.Z * 7.0) + 15.0 * FMath::Sin(3.1 * Time + 40.0 * Seed.Z);
		return At;
	}

	// 119.4: turn of a wing whose mesh reaches from its joint to +Y: Side +1 right, -1 left (the same mesh turned over),
	// BeatDeg > 0 lifts the tip
	inline FQuat WingTurn(float Side, float BeatDeg)
	{
		return FRotator(0.f, 0.f, Side > 0.f ? -BeatDeg : 180.f + BeatDeg).Quaternion();
	}

	// 123.4: closed track of a caravan in the plan view: along the road at OffsetCm from its middle (+ right), a half circle,
	// back WidthCm further out, a half circle. Road and Rights: the middle of the road and its right vectors every few metres.
	// Points evenly spaced, about StepCm; the first one is not repeated
	inline TArray<FVector2D> Track(const TArray<FVector2D>& Road, const TArray<FVector2D>& Rights, double OffsetCm, double WidthCm, double StepCm)
	{
		TArray<FVector2D> Line;
		const int32 N = Road.Num();
		if (N < 2)
		{
			return Line;
		}
		const double Side = OffsetCm < 0.0 ? -1.0 : 1.0;
		const auto Turn = [&](int32 At, double Way) // Way +1: the end ahead, from the near side to the far one; -1: back
		{
			const FVector2D Out = Rights[At] * Side;
			const FVector2D Ahead = (Road[FMath::Min(At + 1, N - 1)] - Road[FMath::Max(At - 1, 0)]).GetSafeNormal() * Way;
			const FVector2D Middle = Road[At] + Out * (FMath::Abs(OffsetCm) + 0.5 * WidthCm);
			for (int32 k = 1; k < 16; ++k)
			{
				const double A = UE_DOUBLE_PI * k / 16.0;
				Line.Add(Middle - Out * Way * 0.5 * WidthCm * FMath::Cos(A) + Ahead * 0.5 * WidthCm * FMath::Sin(A));
			}
		};
		for (int32 i = 0; i < N; ++i)
		{
			Line.Add(Road[i] + Rights[i] * OffsetCm);
		}
		Turn(N - 1, 1.0);
		for (int32 i = N - 1; i >= 0; --i)
		{
			Line.Add(Road[i] + Rights[i] * (OffsetCm + Side * WidthCm));
		}
		Turn(0, -1.0);
		TArray<double> At = { 0.0 };
		for (int32 i = 0; i < Line.Num(); ++i)
		{
			At.Add(At.Last() + FVector2D::Distance(Line[i], Line[(i + 1) % Line.Num()]));
		}
		const int32 Count = FMath::Max(3, FMath::RoundToInt32(At.Last() / StepCm));
		TArray<FVector2D> Out;
		for (int32 k = 0, i = 0; k < Count; ++k)
		{
			const double D = At.Last() * k / Count;
			while (At[i + 1] < D)
			{
				++i;
			}
			Out.Add(FMath::Lerp(Line[i], Line[(i + 1) % Line.Num()], (D - At[i]) / FMath::Max(At[i + 1] - At[i], 1e-6)));
		}
		return Out;
	}

	// Point DistanceCm along a closed track whose points lie StepCm apart
	inline FVector OnTrack(const TArray<FVector>& Points, double DistanceCm, double StepCm)
	{
		const int32 N = Points.Num();
		const double X = FMath::Frac(DistanceCm / (StepCm * N)) * N;
		const int32 i = FMath::Min(FMath::FloorToInt32(X), N - 1);
		return FMath::Lerp(Points[i], Points[(i + 1) % N], X - i);
	}

	// 123.4: a tumbleweed on a line of LineCm across the road: X where it is, 0..1, Y its size, 0..1. 3.2 m/s with gusts of
	// 30 %, always with the wind; it grows and shrinks over 6 % at the ends and pauses 8 to 20 s before the next pass
	inline FVector2D Tumble(double Time, double Seed, double LineCm)
	{
		const double Pass = LineCm / 320.0;
		const double Pause = 8.0 + 12.0 * FMath::Frac(Seed * 7.3);
		const double T = FMath::Fmod(Time + Seed * 97.0, Pass + Pause) / Pass; // > 1 in the pause
		if (T >= 1.0)
		{
			return FVector2D(1.0, 0.0);
		}
		const double Gusts = 2.0 * UE_DOUBLE_PI * 3.0;
		const double U = T + 0.3 * FMath::Sin(Gusts * T) / Gusts;
		return FVector2D(U, FMath::SmoothStep(0.0, 0.06, U) * (1.0 - FMath::SmoothStep(0.94, 1.0, U)));
	}

	// Crossing path: T goes 0..1 from one end to the other and back (Dir +-1), the road covers RoadLo..RoadHi.
	// With the rider near the animal only moves when it is on the road, four times as fast to the nearer edge.
	inline void Cross(float& T, float& Dir, float Step, bool bRiderNear, float RoadLo, float RoadHi)
	{
		if (bRiderNear)
		{
			if (T > RoadLo && T < RoadHi)
			{
				Dir = T - RoadLo < RoadHi - T ? -1.f : 1.f;
				T = Dir < 0.f ? FMath::Max(T - 4.f * Step, RoadLo) : FMath::Min(T + 4.f * Step, RoadHi);
			}
			return;
		}
		T += Dir * Step;
		if (T > 1.f || T < 0.f)
		{
			Dir = -Dir;
			T = FMath::Clamp(T > 1.f ? 2.f - T : -T, 0.f, 1.f);
		}
	}
}
