#pragma once

#include "CoreMinimal.h"
#include "WLWorkout.h"

// FTP test: ramp test (20 min, 100 W + 20 W per minute) or 20-min test.
// Pure logic, no render code; target values are FTP fractions as in workouts.
enum class EWLFtpTest : uint8 { None, Ramp, TwentyMin };

namespace WLFtpTest
{
	constexpr int32 RampMinutes = 20;
	constexpr float RampStartW = 100.f;
	constexpr float RampStepW = 20.f;
	constexpr float TwentyMinSeconds = 1200.f;

	// Test program as a workout; the ramp test climbs from 100 W to 500 W
	inline FWLWorkout Program(EWLFtpTest Test, float Ftp)
	{
		const float Base = FMath::Max(Ftp, 1.f);
		FWLWorkout Out;
		if (Test == EWLFtpTest::Ramp)
		{
			Out.Name = TEXT("Rampentest");
			Out.Description = TEXT("20 Minuten, 100 W plus 20 W je Minute");
			for (int32 i = 0; i < RampMinutes; ++i)
			{
				FWLSegment Segment;
				Segment.Type = EWLSegment::Ramp;
				Segment.Duration = 60.f;
				Segment.Power = (RampStartW + RampStepW * i) / Base;
				Segment.PowerEnd = (RampStartW + RampStepW * (i + 1)) / Base;
				Out.Segments.Add(Segment);
			}
		}
		else if (Test == EWLFtpTest::TwentyMin)
		{
			Out.Name = TEXT("20-min-Test");
			Out.Description = TEXT("20 Minuten frei fahren, so gleichmäßig wie möglich");
			FWLSegment Segment;
			Segment.Type = EWLSegment::FreeRide;
			Segment.Duration = TwentyMinSeconds;
			Out.Segments.Add(Segment);
		}
		return Out;
	}

	// Ramp test: 75 % of the best minute; 20-min test: 95 % of the average
	inline float FromRamp(float BestMinuteW) { return 0.75f * BestMinuteW; }
	inline float FromTwentyMin(float AverageW) { return 0.95f * AverageW; }

	// Profile FTP: rounded and clamped to 50–600 W
	inline int32 ToProfile(float Watts) { return FMath::Clamp(FMath::RoundToInt(Watts), 50, 600); }

	// Result of the test; 0 = no usable power data, the FTP stays. Below 50 W a
	// test result is not a result but an empty ride (coasting, device gone)
	inline int32 Evaluate(EWLFtpTest Test, float BestMinuteW, float AverageW)
	{
		const float Watts = Test == EWLFtpTest::Ramp ? FromRamp(BestMinuteW)
			: Test == EWLFtpTest::TwentyMin ? FromTwentyMin(AverageW) : 0.f;
		return Watts >= 50.f ? ToProfile(Watts) : 0;
	}
}
