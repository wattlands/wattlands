#pragma once

#include "CoreMinimal.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "WLProfile.h"

// 23.5 Liveliness: how much is going on around the road. One factor scales the decor layers (trees,
// rocks, undergrowth; buildings keep their spacing), spectators and pedestrians, bird flocks, animals
// (23.7), cross traffic and parked cars. "Normal" is factor 1 and leaves every world exactly as it was. The road
// applies it when it builds its decor, so a change rebuilds the road, as the detail level does.
namespace WLLife
{
	inline constexpr int32 NumLevels = 3; // 0 = little, 1 = normal, 2 = lots

	// Level name in German (translated via WLSettings::T)
	inline const TCHAR* Name(int32 Level)
	{
		static const TCHAR* Names[NumLevels] = { TEXT("Wenig"), TEXT("Normal"), TEXT("Viel") };
		return Names[FMath::Clamp(Level, 0, NumLevels - 1)];
	}

	inline float Factor(int32 Level)
	{
		static const float Factors[NumLevels] = { 0.5f, 1.f, 1.6f };
		return Factors[FMath::Clamp(Level, 0, NumLevels - 1)];
	}

	// A count scaled by the level, never below one: people in a group, cars per lane
	inline int32 Count(int32 Normal, int32 Level)
	{
		return FMath::Max(1, FMath::RoundToInt(Normal * Factor(Level)));
	}

	// The level in effect: -wllife= forces one for screenshots without saving it, otherwise the profile
	inline int32 Get()
	{
		int32 Dev = -1;
		return FMath::Clamp(FParse::Value(FCommandLine::Get(), TEXT("wllife="), Dev) ? Dev : UWLProfile::Get().Liveliness,
			0, NumLevels - 1);
	}
}
