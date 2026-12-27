#pragma once

#include "CoreMinimal.h"

// 10.1 Time of day: sun, sky, haze and night light. Mode as in the menu:
// 0 real time (starts at 8 o'clock, one day in 24 minutes: one hour per minute), 1 morning, 2 noon, 3 evening, 4 night.
namespace WLDayNight
{
	inline constexpr int32 NumModes = 5;

	// Mode name in German (translated via WLSettings::T)
	const TCHAR* Name(int32 Mode);

	// Hour 0..24; only mode 0 uses world time, otherwise the mode's fixed hour applies
	float Hour(int32 Mode, double TimeSeconds);

	// 117.1: the hour a map really has: Neon is always night, the space station stands still in mode 0
	bool IsAlwaysNight(const FString& Map);
	float WorldHour(int32 Mode, const FString& Map, double TimeSeconds);

	// Sun elevation in degrees, negative = below the horizon
	float Elevation(float Hour);

	// 124: in mode 0 the star of the space station goes round once in about a lap: from 60 slowly down to 35 degrees, then
	// quickly behind the planet, 15 % dark, and up again. Day 0..1 is its light
	struct FStar
	{
		float ElevationDeg = 60.f;
		float Day = 1.f;
	};
	FStar StationStar(double TimeSeconds);

	// 118.1: how high the sun stands in this world for that elevation. Ice has the low sun of the far north, 16° at
	// noon instead of 70; the length of the day and the colour of the light keep the plain elevation
	float SunHeight(const FString& Map, float ElevationDeg);

	// 0 = bright day, 1 = night; in between dusk (windows and street lamps come on)
	float NightFactor(float Hour);

	// 107.1: 1 while the sun stands at the horizon, 0 at night and from 25° up
	float LowSun(float ElevationDeg);

	// The night level the last Apply set (0..1)
	float CurrentNight();

	// 126.2: the daylight of the last Apply (0 night .. 1 day, before the weather) and the way to the sun, which is the moon at
	// night; zero before the first Apply
	float CurrentDay();
	FVector ToSun();

	// 120.1: the hour of the last Apply (0..24), with -wlhour=, -wlcycle= and the fixed hours of Neon and the station
	float CurrentHour();

	// Rotates sun/sky light/haze and sets the global night level of the materials.
	// Call once per frame for the player's bike; -wlhour= forces a fixed hour, -wlcycle= overrides it
	// together with the season and the weather (WLDevCycle.h).
	void Apply(UWorld* World, int32 Mode);
}
