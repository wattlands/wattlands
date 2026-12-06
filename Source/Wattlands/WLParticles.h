#pragma once

#include "CoreMinimal.h"
#include "WLPhysics.h"

// 10.6 Particles and details: dust on gravel, insects in the jungle and spray when wet. Like the rain,
// made of instances with tinted variants of M_Rain. 43.6: one falling set per world, snow in the ice
// world and glowing stars in neon; every other world falls nothing. 82.4: no more falling leaves in the
// jungle — they read as debris in the demo video, the insects stay.
namespace WLParticles
{
	// What falls from the sky in a world
	enum class EFall : uint8 { None, Snow, Stars };

	// From the map name: only Ice and Neon carry falling particles
	EFall FallForMap(const FString& Map);

	// Dust clouds per second: only from walking pace, more with speed
	float DustRate(float SpeedKmh);

	// Falling particles per second; zero when nothing falls
	float FallRate(EFall Kind);

	// 52.1: scale for a falling flake at DistanceCm from the camera: full size from 2 m, shrinking to
	// nothing at 30 cm. A 4.5 cm cube right in front of the lens would fill the screen as a white square.
	float NearCameraScale(float DistanceCm);

	// Call once per frame after physics; DeltaSeconds drives the motion. ViewLocation is the camera that
	// draws the frame: falling particles near it shrink (see NearCameraScale).
	void Apply(UWorld* World, AActor* Focus, float DeltaSeconds, float SpeedKmh, WLPhysics::ESurface Surface,
		bool bWet, bool bJungle, EFall Kind, const FVector& ViewLocation);
}
