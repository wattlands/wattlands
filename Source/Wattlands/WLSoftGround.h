#pragma once

#include "CoreMinimal.h"
#include "WLPhysics.h"

// 23.9 Soft ground: stretches of the lap where sand, snow, grass or ice (23.4) covers the road instead of
// asphalt. The road draws them as a ribbon and the physics asks for the surface at the same spline fraction,
// so the tires start leaving tracks exactly where the ground changes. Fractions refer to the road spline.
struct FWLSoftZone
{
	float From = 0.f;
	float To = 0.f;
	WLPhysics::ESurface Surface = WLPhysics::ESurface::Sand;
	const TCHAR* Material = nullptr;
};

namespace WLSoftGround
{
	// One world and the stretches where its road turns soft
	struct FWLSoftWorld
	{
		const TCHAR* Map;
		TArray<FWLSoftZone> Zones;
	};

	// Soft stretches of a world; the map name is only checked with Contains, so "UEDPIE_0_Desert" works
	inline const TArray<FWLSoftZone>& Zones(const FString& MapName)
	{
		// A stretch shortly after the start: where the first riders and bots begin, and where the screenshot of
		// a world can find it without a detour. The ice world has a snow-covered stretch and right behind it the
		// bare ice sheet (23.4), so both surfaces show up on the way, and a second sheet of ice beside the lake
		// near the end of the lap (118.1).
		static const FWLSoftWorld All[] = {
			{ TEXT("Desert"), { FWLSoftZone{ 0.010f, 0.040f, WLPhysics::ESurface::Sand,
				TEXT("/Game/Materials/M_Trail_Sand") } } },
			{ TEXT("Ice"), { FWLSoftZone{ 0.010f, 0.025f, WLPhysics::ESurface::Snow,
				TEXT("/Game/Materials/M_Trail_Snow") },
				FWLSoftZone{ 0.025f, 0.055f, WLPhysics::ESurface::Ice,
				TEXT("/Game/Materials/M_Trail_Ice") },
				FWLSoftZone{ 0.902f, 0.937f, WLPhysics::ESurface::Ice,
				TEXT("/Game/Materials/M_Trail_Ice") } } },
			{ TEXT("Villages"), { FWLSoftZone{ 0.010f, 0.040f, WLPhysics::ESurface::Grass,
				TEXT("/Game/Materials/M_Trail_Grass") } } } };
		static const TArray<FWLSoftZone> None;
		for (const FWLSoftWorld& World : All)
		{
			if (MapName.Contains(World.Map))
			{
				return World.Zones;
			}
		}
		return None;
	}

	// The edge's own surface unless a soft stretch of this world covers the spot (Fraction 0..1 of the spline).
	// A soft side path (the gravel trail) keeps its surface; only asphalt road can turn soft.
	inline WLPhysics::ESurface SurfaceAt(const FString& MapName, WLPhysics::ESurface EdgeSurface, float Fraction)
	{
		if (WLPhysics::IsSoft(EdgeSurface))
		{
			return EdgeSurface;
		}
		for (const FWLSoftZone& Zone : Zones(MapName))
		{
			if (Fraction >= Zone.From && Fraction < Zone.To)
			{
				return Zone.Surface;
			}
		}
		return EdgeSurface;
	}
}
