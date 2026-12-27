#pragma once

#include "CoreMinimal.h"

// 113.4 / 113.3: the timetable of the elevated railway (AWLRoad::AddElevatedRail) and the places of the bus stops
// (AWLRoad::AddBusStops), pure functions
namespace WLTransit
{
	// The three knobs of the train
	inline constexpr float SpeedCm = 1200.f; // 43 km/h, faster than the rider: it overtakes and comes to meet him
	inline constexpr float AccelCm = 90.f;
	inline constexpr float DwellS = 20.f;
	// Middle to middle of two cars, half the train and half the distance of a car's bogies (make_transit_models.py)
	inline constexpr float CarPitchCm = 1420.f;
	inline constexpr float HalfTrainCm = 1.5f * CarPitchCm;
	inline constexpr float BogieCm = 460.f;

	// Seconds from standing to standing over DistCm, and the way covered after T of them
	inline float RunS(float DistCm)
	{
		const float RampCm = SpeedCm * SpeedCm / AccelCm; // speeding up and braking together
		return DistCm >= RampCm ? DistCm / SpeedCm + SpeedCm / AccelCm : 2.f * FMath::Sqrt(FMath::Max(DistCm, 0.f) / AccelCm);
	}
	inline float RunCm(float DistCm, float T)
	{
		const float Total = RunS(DistCm);
		T = FMath::Clamp(T, 0.f, Total);
		const float Ramp = FMath::Min(SpeedCm / AccelCm, Total * 0.5f);
		return T < Ramp ? 0.5f * AccelCm * T * T
			: T > Total - Ramp ? DistCm - 0.5f * AccelCm * FMath::Square(Total - T)
			: 0.5f * AccelCm * Ramp * Ramp + AccelCm * Ramp * (T - Ramp);
	}

	// Middle of the train (cm along the track) at a time: first end, station, second end, station and back, with a stop at each
	inline float TrainAt(double TimeS, float FirstCm, float StationCm, float LastCm)
	{
		const float Stops[] = { FirstCm, StationCm, LastCm, StationCm };
		double Cycle = 0.0;
		for (int32 i = 0; i < 4; ++i)
		{
			Cycle += DwellS + RunS(FMath::Abs(Stops[(i + 1) % 4] - Stops[i]));
		}
		float T = static_cast<float>(FMath::Fmod(TimeS, Cycle));
		for (int32 i = 0; i < 4; ++i)
		{
			const float Way = Stops[(i + 1) % 4] - Stops[i];
			const float Leg = DwellS + RunS(FMath::Abs(Way));
			if (T < Leg || i == 3)
			{
				return Stops[i] + FMath::Sign(Way) * RunCm(FMath::Abs(Way), T - DwellS);
			}
			T -= Leg;
		}
		return FirstCm;
	}

	// One stop every EveryCm: each looks for the free place nearest to the middle of its share, at most a sixth of the
	// share away, so neighbours keep two to four thirds of the distance. No free place, no stop
	template <typename BlockedType>
	TArray<float> BusStops(float LengthCm, float EveryCm, const BlockedType& Blocked)
	{
		TArray<float> Out;
		const int32 Count = EveryCm > 0.f ? FMath::RoundToInt32(LengthCm / EveryCm) : 0;
		for (int32 i = 0; i < Count; ++i)
		{
			const float Share = LengthCm / Count, Middle = (i + 0.5f) * Share;
			for (int32 k = 0; k * 1000.f <= Share / 6.f; ++k)
			{
				if (!Blocked(Middle + k * 1000.f))
				{
					Out.Add(Middle + k * 1000.f);
					break;
				}
				if (!Blocked(Middle - k * 1000.f))
				{
					Out.Add(Middle - k * 1000.f);
					break;
				}
			}
		}
		return Out;
	}
}
