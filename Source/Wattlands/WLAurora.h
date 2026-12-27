#pragma once

#include "CoreMinimal.h"

// 118.3 Northern lights over the Ice world at night: how strong they are and what they do to the sky light. The curtains
// themselves are drawn by M_Aurora on a sphere around the camera (WLDayNight.cpp).
namespace WLAurora
{
	// 0 none .. 1 full. Night as in WLDayNight::NightFactor; Cloudiness 0 clear .. 1 covered, a tenth still shines through
	inline float Strength(const FString& Map, float Night, float Cloudiness)
	{
		return Map.Contains(TEXT("Ice"))
			? FMath::SmoothStep(0.5f, 1.f, Night) * (1.f - 0.9f * FMath::Clamp(Cloudiness, 0.f, 1.f)) : 0.f;
	}

	// The sky capture does not see the translucent curtains, so the sky light takes on their green here
	inline FLinearColor SkyColor(const FLinearColor& Own, float Strength)
	{
		return FMath::Lerp(Own, FLinearColor(0.62f, 1.f, 0.82f), 0.5f * FMath::Clamp(Strength, 0.f, 1.f));
	}

	inline float SkyGain(float Strength)
	{
		return 1.f + 0.35f * Strength;
	}
}
