#pragma once

#include "CoreMinimal.h"

// 10.2 Weather: clouds, rain with a wet road, fog. Mode as in the menu:
// 0 sun, 1 cloudy, 2 rain, 3 fog. Runs after WLDayNight because it lowers its light values further.
namespace WLWeather
{
	inline constexpr int32 NumModes = 4;

	// Mode name in German (translated via WLSettings::T)
	const TCHAR* Name(int32 Mode);
	// 123.4: as it is called in this world: the fog of the Desert is a sandstorm
	const TCHAR* Name(int32 Mode, const FString& Map);
	bool IsSandstorm(int32 Mode, const FString& Map);
	FLinearColor FogColor(const FString& Map); // of weather 3

	// The effective mode: -wlweather= from the command line, otherwise the profile value;
	// -wlcycle= overrides both (WLDevCycle.h)
	int32 EffectiveMode(int32 ProfileMode);

	// 0 = clear, 1 = solid cloud cover
	float Cloudiness(int32 Mode);

	// Road wetness 0..1 (roughness and color via MPC_Weather)
	float Wetness(int32 Mode);
	// 118.1: the same for a world: in the Ice world rain falls as snow (WLParticles::Snowfall) and the road stays dry
	float Wetness(int32 Mode, const FString& Map);

	// 117.1: wetness the road of this map keeps in any weather (WLLook::RoadWet), half of it at detail Low, 0 with -wldry
	float StandingWet(const FString& Map);

	// additional haze as a multiple of the map density
	float FogExtra(int32 Mode);

	// 126.2: what the last Apply took off the sun (0..1) and made of the sky light (1 = as on a clear day)
	float SunDim();
	float SkyGain();

	// Sets clouds, sun, haze and wetness; in rain it places raindrops around Focus.
	// Call once per frame after WLDayNight::Apply; -wlweather= forces a mode.
	void Apply(UWorld* World, int32 Mode, AActor* Focus);
}
