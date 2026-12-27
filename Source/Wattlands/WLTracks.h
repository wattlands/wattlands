#pragma once

#include "CoreMinimal.h"

// 23.9 Tire tracks on soft ground: every rider keeps a short trail of flat segments behind the bike,
// each fading out over LifeSeconds. The rendering is one instanced component per rider; the fade rides
// in the per-instance custom data of M_Track, so a whole trail stays a single draw call.
namespace WLTracks
{
	// Seconds a segment stays visible; its opacity falls linearly from 1 to 0
	inline constexpr float LifeSeconds = 6.f;

	// One segment every this many metres of travel, so a trail is continuous at any speed
	inline constexpr float SpacingM = 2.f;

	// Ring size per rider: 40 segments cover 80 m, more than a trail of LifeSeconds at race speed
	inline constexpr int32 MaxSegments = 40;

	// Width of a track band in m: as wide as a road tire, so the trail reads as a tire line, not as a lane
	inline constexpr float WidthM = 0.04f;

	// Material of the band: unlit, translucent, opacity from per-instance custom data 0
	inline constexpr const TCHAR* MaterialPath = TEXT("/Game/Materials/M_Track");

	// 1 right after the segment was laid, 0 once its life is over
	inline float Fade(float AgeSeconds)
	{
		return FMath::Clamp(1.f - AgeSeconds / LifeSeconds, 0.f, 1.f);
	}
}
