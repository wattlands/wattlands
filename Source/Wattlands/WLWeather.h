#pragma once

#include "CoreMinimal.h"

// 10.2 Weather: clouds, rain with a wet road, fog. Mode as in the menu:
// 0 sun, 1 cloudy, 2 rain, 3 fog. Runs after WLDayNight because it lowers its light values further.
namespace WLWeather
{
	inline constexpr int32 NumModes = 4;

	// Mode name in German (translated via WLSettings::T)
	const TCHAR* Name(int32 Mode);

	// The effective mode: -wlweather= from the command line, otherwise the profile value;
	// -wlcycle= overrides both (WLDevCycle.h)
	int32 EffectiveMode(int32 ProfileMode);

	// 0 = clear, 1 = solid cloud cover
	float Cloudiness(int32 Mode);

	// Road wetness 0..1 (roughness and color via MPC_Weather)
	float Wetness(int32 Mode);

	// additional haze as a multiple of the map density
	float FogExtra(int32 Mode);

	// Sets clouds, sun, haze and wetness; in rain it places raindrops around Focus.
	// Call once per frame after WLDayNight::Apply; -wlweather= forces a mode.
	void Apply(UWorld* World, int32 Mode, AActor* Focus);
}
