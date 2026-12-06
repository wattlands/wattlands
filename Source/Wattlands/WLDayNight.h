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

	// Sun elevation in degrees, negative = below the horizon
	float Elevation(float Hour);

	// 0 = bright day, 1 = night; in between dusk (windows and street lamps come on)
	float NightFactor(float Hour);

	// Rotates sun/sky light/haze and sets the global night level of the materials.
	// Call once per frame for the player's bike; -wlhour= forces a fixed hour, -wlcycle= overrides it
	// together with the season and the weather (WLDevCycle.h).
	void Apply(UWorld* World, int32 Mode);
}
