#pragma once

#include "CoreMinimal.h"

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
