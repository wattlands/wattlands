#pragma once

#include "CoreMinimal.h"

// Badges and achievements. The IDs live in the profile (Badges); progress comes from
// TotalKm and Koms in the profile as well as the ridden routes (RidesDone).
struct FWLBadge
{
	const TCHAR* Id;
	const TCHAR* Name;
	const TCHAR* Text;
	int32 Km = 0;            // threshold for total kilometers ridden
	int32 Koms = 0;          // threshold for completed KOMs
	bool bAllRoutes = false; // ridden all routes of a world
};

namespace WLBadges
{
	inline const TArray<FWLBadge>& Catalog()
	{
		static const TArray<FWLBadge> Badges = {
			{ TEXT("km100"), TEXT("100 km"), TEXT("Insgesamt 100 km gefahren"), 100 },
			{ TEXT("km1000"), TEXT("1000 km"), TEXT("Insgesamt 1000 km gefahren"), 1000 },
			{ TEXT("kom1"), TEXT("Erste Bergwertung"), TEXT("Eine Bergwertung beendet"), 0, 1 },
			{ TEXT("kom10"), TEXT("Bergziege"), TEXT("Zehn Bergwertungen beendet"), 0, 10 },
			{ TEXT("routen"), TEXT("Alle Routen"), TEXT("Alle Routen einer Welt gefahren"), 0, 0, true },
		};
		return Badges;
	}

	inline const FWLBadge* Find(const FString& Id)
	{
		for (const FWLBadge& Badge : Catalog())
		{
			if (Id == Badge.Id)
			{
				return &Badge;
			}
		}
		return nullptr;
	}

	// One route badge per ridden route; the ID is built from the route key "map/route"
	inline FString RouteId(const FString& RideKey)
	{
		return TEXT("route:") + RideKey;
	}

	inline bool IsRoute(const FString& Id)
	{
		if (!Id.StartsWith(TEXT("route:"), ESearchCase::CaseSensitive))
		{
			return false;
		}
		// Only "route:map/route" with non-empty parts is valid
		const FString Key = Id.RightChop(6);
		const int32 Slash = Key.Find(TEXT("/"), ESearchCase::CaseSensitive);
		return Slash > 0 && Slash < Key.Len() - 1;
	}

	// Reached? Ridden/Routes are the ridden and all routes of the current world.
	inline bool Met(const FWLBadge& Badge, int32 TotalKm, int32 Koms, int32 Ridden, int32 Routes)
	{
		return TotalKm >= Badge.Km && Koms >= Badge.Koms
			&& (!Badge.bAllRoutes || (Routes > 0 && Ridden >= Routes));
	}
}
