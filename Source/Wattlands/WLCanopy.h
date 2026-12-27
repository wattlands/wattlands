#pragma once

#include "CoreMinimal.h"

// 119.2 The green tunnel of the Jungle: trees that keep only their trunk off the road and hold the crown over it (scatter
// layers with bOverhang), and the lianas that hang out of these crowns. Numbers of Poly Haven's tree_small_02, measured in
// its glTF: 4.5 m tall, the crown reaches 2.9 m to one side and 1.2 to 1.6 m to the others.
namespace WLCanopy
{
	// The side the crown reaches to furthest, as yaw in the mesh's own frame (about 79 degrees for tree_small_02)
	inline float LeanYaw(const FVector& BoundsOrigin)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(BoundsOrigin.Y, BoundsOrigin.X));
	}

	// Radius of the trunk at the ground
	inline float TrunkCm(float Scale)
	{
		return 45.f * Scale / 4.f;
	}

	// The lowest leaf hangs 1.45 m x Scale up. Below 5 m it would brush riders and camera
	inline bool ClearsRoad(float Scale)
	{
		return Scale * 145.f >= 500.f;
	}

	// Lianas: hung up inside the crown, and what they leave free over the asphalt and over the ground beside it
	inline float LianaTopCm(float Scale)
	{
		return 270.f * Scale;
	}
	inline constexpr float RoadFreeCm = 420.f;
	inline constexpr float GroundFreeCm = 150.f;

	// Height scale of a liana LengthCm long that hangs from TopZ over a road or ground at FloorZ; 0 = too little room
	inline float HangScale(float TopZ, float FloorZ, bool bOverRoad, float LengthCm)
	{
		const float Scale = FMath::Min((TopZ - FloorZ - (bOverRoad ? RoadFreeCm : GroundFreeCm)) / FMath::Max(LengthCm, 1.f), 1.f);
		return Scale >= 0.5f ? Scale : 0.f;
	}
}
