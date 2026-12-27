#include "WLCrowd.h"

int32 WLCrowd::Select(const TArray<FVector>& Places, const FVector& Player, float Reach, int32 Slots,
	TArray<int32>& Out, TArrayView<const int32> Shown, float Keep)
{
	Out.Reset();
	if (Slots <= 0 || Reach <= 0.f)
	{
		return 0;
	}
	// Everything in reach first, then the nearest Slots: the crowd has thousands of figures along the
	// route and only a few dozen are ever in reach, so the sort runs over a handful. A place already in
	// the pool is ranked Keep cm nearer, which is the hysteresis: it takes a clearly closer place to push
	// it out, so two figures at nearly equal distance no longer trade the slot back and forth
	TArray<TPair<float, int32>> Hits;
	const float Reach2 = Reach * Reach;
	for (int32 i = 0; i < Places.Num(); ++i)
	{
		const float Distance = FVector::Dist2D(Places[i], Player);
		if (Distance * Distance <= Reach2)
		{
			Hits.Emplace(Shown.Contains(i) ? Distance - Keep : Distance, i);
		}
	}
	Hits.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
	const int32 Count = FMath::Min(Slots, Hits.Num());
	Out.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		Out.Add(Hits[i].Value);
	}
	return Count;
}

WLCrowd::FWalkPose WLCrowd::WalkPose(const FVector& Along, float Phase, float Clock, float Fade)
{
	const FVector Forward = Along.GetSafeNormal2D();
	const FVector Side(Forward.Y, -Forward.X, 0.f);
	// 54.2: the walkers keep to the direction of travel — one way along the pavement, never back against
	// the traffic. The lap is a stretch of the pavement walked once; at its end the figure steps back to the
	// start while Wrap has faded it out (a step of 7.2 m that nobody sees in a crowd)
	const float Lap = FMath::Fmod(Phase / UE_TWO_PI + Clock / WalkPeriodS, 1.f);
	const float Along01 = Lap * 2.f - 1.f;                    // -1 … 1, always in the direction of travel
	const float Weave = FMath::Cos(Lap * UE_TWO_PI);
	FWalkPose Pose;
	Pose.Offset = (Forward * (WalkAlongCm * Along01) + Side * (WalkAcrossCm * Weave)) * Fade;
	// The body faces where it goes: the tangent of that line (the derivative of the offset over the lap),
	// which stays within a few degrees of the direction of travel because the stretch is much longer than
	// the weave across it. It turns most where the weave crosses the pavement, and runs straight at the ends
	const FVector Facing = Forward * (2.f * WalkAlongCm) - Side * (UE_TWO_PI * WalkAcrossCm * FMath::Sin(Lap * UE_TWO_PI));
	Pose.Yaw = Facing.Rotation().Yaw;
	// 0 at both ends of the lap, 1 along its middle: a caller that walks the whole lap scales the figure with it
	const float End = FMath::Clamp(FMath::Min(Lap, 1.f - Lap) / WalkWrapSweep, 0.f, 1.f);
	Pose.Wrap = End * End * (3.f - 2.f * End);
	return Pose;
}
