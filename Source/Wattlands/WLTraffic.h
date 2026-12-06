#pragma once

#include "CoreMinimal.h"

// 23.6 City traffic on the cross streets. A lane is a cycle: a vehicle leaving the far end comes back at
// the near one, so the order in a lane never changes and each vehicle only has to watch the one ahead.
// Queueing keeps the bumpers apart, at the stop line as much as behind a slower start.
namespace WLTraffic
{
	// The cross street runs from -RangeCm to +RangeCm (60 m each side of the main road's center)
	inline constexpr float RangeCm = 6000.f;
	// Bumper to bumper while queueing
	inline constexpr float GapCm = 200.f;

	// Distance from S forward to AheadS along the cycle, 0 to 2 RangeCm
	inline float DistanceAhead(float S, float AheadS)
	{
		return FMath::Fmod(AheadS - S + 4.f * RangeCm, 2.f * RangeCm);
	}

	// Next position after moving Step: up to StopCm at most while bHold (the rider is near the junction), up to
	// MinDistCm behind the vehicle ahead at most (centers; negative = alone in the lane), wraps at the end. The
	// step is shortened rather than dropped, so even a long frame hitch never carries a vehicle past the one ahead.
	// The stop line is taken as it is, not as S plus the rest: a float sum could land a hair past it and let the
	// vehicle drive on.
	inline float Advance(float S, float Step, float StopCm, bool bHold, float AheadS, float MinDistCm)
	{
		float Next = S + Step;
		if (bHold && S <= StopCm)
		{
			Next = FMath::Min(Next, StopCm);
		}
		if (MinDistCm >= 0.f)
		{
			Next = FMath::Min(Next, S + FMath::Max(0.f, DistanceAhead(S, AheadS) - MinDistCm));
		}
		return Next > RangeCm ? Next - 2.f * RangeCm : Next;
	}
}
