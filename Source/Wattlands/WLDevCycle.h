#pragma once

#include "CoreMinimal.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// 80.2 The demo video shows the world changing: -wlcycle=<s> steps every <s> seconds through the time of
// day, the seasons and the weather — the four hours 6, 12, 18 and 0, then summer, autumn and winter at
// noon, then the weather modes 0 to 3 at noon in summer: eleven states in all. Every change is blended
// over the last second of its step, so the clip shows a sunrise rather than a cut. The cycle wins over
// -wlhour=, -wlseason= and -wlweather=, so the static screenshots and clips keep their fixed values.
namespace WLDevCycle
{
	inline constexpr int32 NumSteps = 11;

	// Seconds over which one state turns into the next
	inline constexpr float RampS = 1.f;

	// Seconds per state; 0 = off. Read once from the command line.
	inline float SecondsPerStep()
	{
		static float Value = -1.f;
		if (Value < 0.f)
		{
			if (!FParse::Value(FCommandLine::Get(), TEXT("wlcycle="), Value) || Value <= 0.f)
			{
				Value = 0.f;
			}
		}
		return Value;
	}

	// The state at a ride time, growing and wrapping; the pure part of the cycle, testable without a command line
	inline int32 StepAt(double TimeSeconds, float Length)
	{
		return Length > 0.f ? FMath::FloorToInt(TimeSeconds / Length) % NumSteps : -1;
	}

	// The state of a ride time and how far the next one has already come in; -1 while the cycle is off
	inline int32 Step(double TimeSeconds)
	{
		return StepAt(TimeSeconds, SecondsPerStep());
	}

	// A state change in progress: From turns into To as Alpha runs from 0 to 1 over the last second of the step
	struct FBlend
	{
		int32 From = -1;
		int32 To = -1;
		float Alpha = 0.f;
	};

	inline FBlend BlendAt(double TimeSeconds, float Length)
	{
		FBlend Result;
		if (Length <= 0.f)
		{
			return Result;
		}
		Result.From = StepAt(TimeSeconds, Length);
		Result.To = (Result.From + 1) % NumSteps;
		const double Within = FMath::Fmod(TimeSeconds, static_cast<double>(Length));
		const float Ramp = FMath::Min(RampS, Length);
		Result.Alpha = Within > Length - Ramp ? static_cast<float>((Within - (Length - Ramp)) / Ramp) : 0.f;
		return Result;
	}

	// The blend of this frame. AWLBike::TickDevShot sets it from the ride clock, so the day, the season and the
	// weather share one step and a video clip keeps the same phase. The atmosphere passes run before the fill
	// in the same tick, so they read it one frame (1/30 s) old — fixed, therefore the same in every run
	inline FBlend& Current()
	{
		static FBlend Value;
		return Value;
	}

	inline int32 CurrentStep()
	{
		return Current().From;
	}

	// The hour of a step: 6, 12, 18 and 0 first; noon afterwards, which is what the seasons and the
	// weather states show best
	inline float Hour(int32 InStep)
	{
		static constexpr float Hours[4] = { 6.f, 12.f, 18.f, 0.f };
		return InStep >= 0 && InStep < 4 ? Hours[InStep] : 12.f;
	}

	// 1 summer, 2 autumn, 3 winter: steps 4 to 6, summer otherwise
	inline int32 Season(int32 InStep)
	{
		return InStep >= 4 && InStep < 7 ? InStep - 3 : 1;
	}

	// 0 sun, 1 cloudy, 2 rain, 3 fog: steps 7 to 10, clear otherwise
	inline int32 Weather(int32 InStep)
	{
		return InStep >= 7 && InStep < NumSteps ? InStep - 7 : 0;
	}

	// The hour between two steps, blended over the change. The step from 18 to 0 runs on to midnight:
	// a plain lerp would pass noon, and the sun would jump to its highest point and back within the second
	inline float Hour(const FBlend& InBlend)
	{
		const float From = Hour(InBlend.From);
		float To = Hour(InBlend.To);
		if (To < From)
		{
			To += 24.f;
		}
		return FMath::Fmod(FMath::Lerp(From, To, InBlend.Alpha), 24.f);
	}
}
