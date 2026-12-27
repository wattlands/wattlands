#pragma once

#include "CoreMinimal.h"

// 107.1: the look of a world that the camera sets at runtime: exposure bias and local exposure, and the height of
// its fair-weather clouds. One table instead of a value per map file, so a change needs no map rebuild. The bias
// here replaces the one of the map's post process volume (grading() in Scripts/build_maps.py).
namespace WLLook
{
	struct FExposure
	{
		float Bias = 0.f;       // f-stops on top of the automatic exposure
		float Highlights = 1.f; // local exposure: below 1 pulls the sky and snow back
		float Shadows = 1.f;    // local exposure: below 1 opens dark kit and shaded slopes
	};

	// Night: 0 day .. 1 night (WLDayNight::NightFactor). The automatic exposure lifts any darkness back to a day
	// picture, a ride at 22 h looked like noon; the night therefore takes stops away again.
	inline FExposure Exposure(const FString& Map, float Night)
	{
		if (Map.Contains(TEXT("Neon")))
		{
			// at night lit by its own signs, which clipped road edge, kit and sky to white at the map's old
			// +0.55. 117.1: day only with -wlhour, with the exposure of the others
			return { FMath::Lerp(0.3f, -0.4f, FMath::Clamp(Night, 0.f, 1.f)), 0.7f, 0.85f };
		}
		const float Day = Map.Contains(TEXT("Jungle")) ? -0.1f : 0.3f;
		// 113.2: the City rides from the shade of the towers into sunlit paving, which burnt out at 0.8
		const float Highlights = Map.Contains(TEXT("City")) ? 0.65f : 0.8f;
		if (Map.Contains(TEXT("Ice")))
		{
			// 118.1: the automatic exposure turns a white world grey; the bias gives the snow its white back
			return { FMath::Lerp(0.45f, -1.5f, FMath::Clamp(Night, 0.f, 1.f)), 0.65f, 0.75f };
		}
		return { FMath::Lerp(Day, -1.5f, FMath::Clamp(Night, 0.f, 1.f)), Highlights, 0.75f };
	}

	// 117.1: haze and moon of the night (WLDayNight::Apply). The defaults are the night of every other world
	struct FNight
	{
		FLinearColor Fog = FLinearColor(0.015f, 0.02f, 0.04f, 1.f);
		float FogFactor = 3.f;  // times the haze of the map
		FLinearColor Moon = FLinearColor(0.45f, 0.55f, 0.9f, 1.f);
		float MoonLux = -1.f;   // below 0: 18 % of the map's sun
	};
	inline FNight Night(const FString& Map)
	{
		FNight Look;
		if (Map.Contains(TEXT("Neon")))
		{
			// The map's sun is so weak that its share gave 0.07 lux: nothing without a glow of its own could be seen. Violet
			// city haze, thinner than elsewhere at night, so the signs carry far. Not above 1 lux: a night, not a dim day
			Look.Fog = FLinearColor(0.05f, 0.012f, 0.09f, 1.f);
			Look.FogFactor = 0.5f;
			Look.Moon = FLinearColor(0.55f, 0.38f, 1.f, 1.f);
			Look.MoonLux = 0.6f;
		}
		return Look;
	}

	// 117.1: how wet the road stays without rain, 0..1 (MPC_Weather.Wet): the signs of Neon mirror in it. The knob if it
	// costs too much: 0.45
	inline float RoadWet(const FString& Map)
	{
		return Map.Contains(TEXT("Neon")) ? 0.7f : 0.f;
	}

	// 119.1: colour gain of the ride camera in place of the map's, unset = the map keeps its own. The Jungle had a green
	// filter over everything (0.68, 0.86, 0.58): turquoise sky, green asphalt, mint bike. The canopy gives the green now
	inline TOptional<FVector4> ColorGain(const FString& Map)
	{
		return Map.Contains(TEXT("Jungle")) ? TOptional<FVector4>(FVector4(0.94, 0.98, 0.96, 1.0)) : TOptional<FVector4>();
	}

	// 125.1: colour of a low sun (WLDayNight::Apply) and what it does to the haze: Fog by FogShare. Over the pale sand of
	// the Coast the light of the others, reddened once more by the atmosphere, came out yellow; peach and rose instead
	struct FEvening
	{
		FLinearColor Sun = FLinearColor(1.f, 0.86f, 0.74f, 1.f);
		FLinearColor Fog = FLinearColor::Black;
		float FogShare = 0.f;
	};
	inline FEvening Evening(const FString& Map)
	{
		return Map.Contains(TEXT("Coast")) ? FEvening{ FLinearColor(1.f, 0.78f, 0.74f, 1.f), FLinearColor(0.62f, 0.48f, 0.52f, 1.f), 0.35f } : FEvening();
	}

	// 125.1: a thin haze on the water of the Coast at sunrise, 0..1, gone by half past eight. SeaMistDensity is the knob (the
	// second fog layer; 0 takes it out), SeaMistFalloff keeps it within some 15 m of the sea
	constexpr float SeaMistDensity = 0.003f, SeaMistFalloff = 0.7f;
	inline float SeaMist(const FString& Map, float Hour)
	{
		return Map.Contains(TEXT("Coast")) ? FMath::SmoothStep(5.f, 6.f, Hour) * (1.f - FMath::SmoothStep(7.5f, 8.5f, Hour)) : 0.f;
	}

	// 119: r.Nanite.MaxPixelsPerEdge. Drawing leaves took 13 of 42 ms in the Jungle; at 2 it runs at 27.6 instead of 21.8 fps, and
	// the crowns stay full, because their meshes keep the leaf area (NEEDLE_TREES in setup_materials.py)
	inline float NanitePixels(const FString& Map)
	{
		return Map.Contains(TEXT("Jungle")) || Map.Contains(TEXT("Coast")) ? 2.f : 1.f;
	}

	// 119.4: mist over river and ground, 0 none .. 1: thick at sunrise and gone by ten, a thin veil in the evening
	inline float Mist(const FString& Map, float Hour)
	{
		return Map.Contains(TEXT("Jungle")) ? FMath::SmoothStep(4.5f, 6.f, Hour) * (1.f - FMath::SmoothStep(8.5f, 10.f, Hour))
			+ 0.35f * FMath::SmoothStep(18.f, 19.5f, Hour) : 0.f;
	}

	// The space station pins its exposure in the map (min = max) and keeps it
	inline bool HasExposure(const FString& Map)
	{
		return !Map.Contains(TEXT("Station"));
	}

	// Base of the fair-weather cumulus in km above the map's zero, 0 = this world keeps an empty sunny sky.
	// It lies above the highest ground of each world: Coast 0.9 km, Alps 2.4 (backdrop, 120.1).
	// The Stelvio and the jungle keep the empty sky: the clouds cost 2 to 3 ms, and they run below 30 fps already.
	// 107.4: so does the Sella (user decision): a cloud over the rider took the contrast out of the midday picture
	// 118.1: and Ice, whose forest runs below 30 fps; a clear sky also suits the frost
	inline float FairCloudBaseKm(const FString& Map)
	{
		if (Map.Contains(TEXT("Alps")))
		{
			return 3.6f;
		}
		for (const TCHAR* Low : { TEXT("Coast"), TEXT("City"), TEXT("Villages"), TEXT("Desert") })
		{
			if (Map.Contains(Low))
			{
				return 1.5f;
			}
		}
		return 0.f;
	}

	// 123.4: worlds whose clear night shows the stars and the Milky Way (M_NightSky on the sky sphere of WLDayNight.cpp)
	inline bool HasStars(const FString& Map)
	{
		return Map.Contains(TEXT("Desert"));
	}

	// How bright: Cover 0 clear .. 1 clouded or in fog
	inline float Stars(const FString& Map, float Night, float Cover)
	{
		return HasStars(Map) ? FMath::Square(FMath::Clamp(Night, 0.f, 1.f)) * (1.f - FMath::Clamp(Cover, 0.f, 1.f)) : 0.f;
	}

	// 120.1: mist on the valley floor of the Alps, 0..1: thickest from 6 to 8:30, gone at 10. The real-time day starts at
	// 8, so a ride begins in it and climbs out
	inline float ValleyMist(const FString& Map, float Hour)
	{
		// 122: the Stelvio starts at 910 m, above the Vinschgau full of mist
		return Map.Contains(TEXT("Alps")) || Map.Contains(TEXT("Stelvio"))
			? FMath::SmoothStep(4.5f, 6.f, Hour) * (1.f - FMath::SmoothStep(8.5f, 10.f, Hour)) : 0.f;
	}

	// The height of that mist's floor in cm; it is half as dense every 100 m further up, so at 1 600 m the Stelvio is clear
	inline float ValleyMistBaseCm(const FString& Map)
	{
		return Map.Contains(TEXT("Stelvio")) ? 95000.f : 0.f;
	}

	// 122: rose light of a low sun on the pale rock of the far mountains, 0..1 (MPC_Night.Glow)
	inline float RockGlow(const FString& Map, float LowSun, float Night)
	{
		return Map.Contains(TEXT("Sella")) || Map.Contains(TEXT("Stelvio")) ? LowSun * (1.f - Night) : 0.f;
	}

	// The clouds' shadow map costs another ms, which the coast (24 fps) does not have
	inline bool HasCloudShadows(const FString& Map)
	{
		return FairCloudBaseKm(Map) > 0.f && !Map.Contains(TEXT("Coast"));
	}
}
