#pragma once

#include "CoreMinimal.h"

// 126.2: when the lamps of a bike are on. They come on by themselves where it is dark: at night, under a roof and in shade
// that goes on for a while; in the light the game hides them altogether. Pure logic; AWLBike::TickLamps feeds it.
namespace WLBikeLight
{
	// Brightness: 1 on an open road at noon. Between the two marks the lamps stay as they are
	constexpr float DarkBelow = 0.4f;
	constexpr float BrightAbove = 0.5f;
	constexpr float OnAfterS = 0.3f;
	constexpr float OffAfterS = 4.f;
	constexpr float AgainWithinS = 8.f; // so soon after going out they wait longer for the dark, a last gap is no blink
	constexpr float AgainAfterS = 2.f;
	constexpr float FadeInS = 0.3f;
	constexpr float FadeOutS = 0.8f;
	constexpr float SkyShare = 0.4f;    // of the light on an open road that comes from the sky instead of the sun
	constexpr float ShadeOfSky = 0.6f;  // what a crown or a wall that hides the sun takes of that sky as well

	// The shade of one tree is no reason: the road is looked at in NumSamples points from ReachCm behind the bike to ReachCm
	// ahead of it, and all but one of them have to lie in the shade
	constexpr int32 NumSamples = 5;
	constexpr int32 ShadedSamples = 4;
	constexpr float ReachCm = 1000.f;
	inline float SampleCm(int32 Index) { return ReachCm * (2.f * Index / (NumSamples - 1) - 1.f); }

	// The beam of the own bike. A road lamp lies flat on the road, hence far more candela than a street lamp
	// (WLStreetLights::Candela) that shines straight down
	constexpr float BeamCandela = 3500.f;
	constexpr float BeamPitchDeg = -2.f;
	constexpr float BeamInnerDeg = 1.f;
	constexpr float BeamOuterDeg = 24.f;
	constexpr float BeamRadiusCm = 5000.f;
	constexpr float BeamAheadCm = 35.f; // of the lens: the light starts ahead of bar, hands and front wheel, or it would burn them
	constexpr float RearCandela = 0.6f; // backwards only: all round it dyed legs and frame red
	constexpr float RearPitchDeg = -20.f;
	constexpr float RearOuterDeg = 65.f;
	constexpr float RearRadiusCm = 400.f;
	constexpr float FrontGlow = 6.f; // of the lenses (M_Color, Glow)
	constexpr float RearGlow = 0.5f;
	inline const FLinearColor FrontColor(1.f, 0.95f, 0.88f);
	inline const FLinearColor RearColor(1.f, 0.f, 0.f);

	// Day: 0 night .. 1 day (WLDayNight::CurrentDay); SunDim and SkyGain: what the weather makes of sun and sky
	inline float Brightness(float Day, float SunDim, float SkyGain, bool bShaded)
	{
		const float Sun = bShaded ? 0.f : (1.f - SkyShare) * (1.f - SunDim);
		const float Sky = SkyShare * SkyGain * (bShaded ? 1.f - ShadeOfSky : 1.f);
		return Day * (Sun + Sky);
	}

	enum class EReason : uint8 { None, Night, Roof, Shade };
	inline const TCHAR* Name(EReason Reason)
	{
		static const TCHAR* const Names[] = { TEXT("bright"), TEXT("night"), TEXT("roof"), TEXT("shade") };
		return Names[static_cast<int32>(Reason)];
	}

	struct FSwitch
	{
		bool bOn = false;
		float DarkS = 0.f;   // how long it has been dark, or bright
		float BrightS = 0.f;
		float OutS = AgainWithinS; // since they went out
		float Level = 0.f;   // 0 out (the lamps are gone) .. 1 full

		// Light: Brightness() at the bike. A roof counts at once. True when the lamps were switched
		bool Tick(float DeltaSeconds, float Light, bool bRoof)
		{
			const bool bDark = bRoof || Light < DarkBelow;
			DarkS = bDark ? DarkS + DeltaSeconds : 0.f;
			BrightS = !bRoof && Light > BrightAbove ? BrightS + DeltaSeconds : 0.f;
			const bool bWas = bOn;
			bOn = bOn ? BrightS < OffAfterS : bDark && (bRoof || DarkS >= (OutS < AgainWithinS ? AgainAfterS : OnAfterS));
			OutS = bOn ? 0.f : OutS + DeltaSeconds;
			Level = FMath::Clamp(Level + (bOn ? DeltaSeconds / FadeInS : -DeltaSeconds / FadeOutS), 0.f, 1.f);
			return bOn != bWas;
		}

		// The start, the garage, -wlbikelight: no delay and no fade
		void Snap(bool bNewOn)
		{
			*this = FSwitch();
			bOn = bNewOn;
			Level = bNewOn ? 1.f : 0.f;
		}

		float Power() const { return Level * Level * (3.f - 2.f * Level); }
	};
}
