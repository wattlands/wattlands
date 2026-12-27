#pragma once

#include "CoreMinimal.h"

// Training plan over four weeks of three units each, after that it starts over.
// Counted are completed workouts (Profile.PlanDone), not calendar days.
namespace WLPlan
{
	constexpr int32 Weeks = 4;
	constexpr int32 UnitsPerWeek = 3;
	// Order of the units of a week (files from Workouts/)
	inline const TCHAR* const Rotation[UnitsPerWeek] = { TEXT("sweet_spot_3x10.zwo"), TEXT("vo2max_kurz.zwo"), TEXT("erholung.zwo") };

	inline int32 Week(int32 Done) { return Done / UnitsPerWeek % Weeks + 1; }
	inline int32 Unit(int32 Done) { return Done % UnitsPerWeek + 1; }
	inline const TCHAR* NextFile(int32 Done) { return Rotation[Done % UnitsPerWeek]; }
}
