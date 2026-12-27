#pragma once

#include "CoreMinimal.h"
#include "WLPhysics.h"

// 10.6 Particles and details: dust on gravel, insects in the jungle and spray when wet. Like the rain, made of
// instances with tinted variants of M_Rain: soft quads that face the camera (107.2; cubes before). 43.6: one
// falling set per world, snow in the ice world and glowing stars in neon; every other world falls nothing. 82.4:
// no more falling leaves in the jungle — they read as debris in the demo video, the insects stay.
namespace WLParticles
{
	// What falls from the sky in a world
	// 123.4: Sand hangs over the road of the Desert: flat veils on a calm day, streaks in the sandstorm
	enum class EFall : uint8 { None, Snow, Stars, Sand };

	// From the map name: only Ice, Neon and the Desert carry particles of their own
	EFall FallForMap(const FString& Map);

	// Dust clouds per second: only from walking pace, more with speed
	float DustRate(float SpeedKmh);

	// Falling particles per second; zero when nothing falls. 118.1: the snow has no rate, see Snowfall
	float FallRate(EFall Kind);

	// 118.1: position relative to Base of a drop or flake that hangs in the world: it falls with Velocity and is
	// wrapped into the box around Base, so moving Base moves the box over the flakes and not the flakes. Seed 0..1
	// per axis; a fifth of the box lies below Base. Shared by the rain (WLWeather) and the snow.
	inline FVector WrapLocal(const FVector& Seed, double TimeSeconds, const FVector& Velocity, const FVector& Base,
		double Box, double Height)
	{
		const auto Wrap = [](double Value, double Size) { return Value - Size * FMath::FloorToDouble(Value / Size); };
		return FVector(
			Wrap(Seed.X * Box + TimeSeconds * Velocity.X - Base.X, Box) - 0.5 * Box,
			Wrap(Seed.Y * Box + TimeSeconds * Velocity.Y - Base.Y, Box) - 0.5 * Box,
			Wrap(Seed.Z * Height + TimeSeconds * Velocity.Z - Base.Z, Height) - 0.2 * Height);
	}

	// 118.1: the snow of the Ice world per weather mode (0 sun, 1 cloudy, 2 "Regen" = snowfall, 3 fog)
	struct FSnowfall
	{
		int32 Count = 0;                          // flakes in the box around the camera
		FVector Velocity = FVector::ZeroVector;   // cm/s
		float Size = 1.f;                         // of a flake; the glitter of a sunny day is finer
		float Drift = 0.f;                        // opacity of the snow that blows over the road
	};
	FSnowfall Snowfall(int32 WeatherMode);

	// 123.4: what the wind of the Desert carries, along the wind of the flags (WindYaw 40 degrees in WLRoadLife.cpp)
	struct FSandstorm
	{
		int32 Streaks = 0;
		float StreakCmS = 0.f; // each up to a tenth faster or slower
		float VeilCmS = 0.f;
	};
	FSandstorm Sandstorm(int32 WeatherMode);

	// 52.1: scale for a falling flake at DistanceCm from the camera: full size from 2 m, shrinking to
	// nothing at 30 cm. A flake right in front of the lens would fill the screen.
	float NearCameraScale(float DistanceCm);

	// 107.2: turns the engine plane (normal +Z) at At towards Camera; with Along its X axis lies exactly on that
	// direction, for streaks of rain. All three in the same space.
	FQuat FaceCamera(const FVector& At, const FVector& Camera, const FVector& Along = FVector::ZeroVector);

	// Opacity of a puff over its life (Age 0 birth .. 1 end): quickly there, then thinning out
	float LifeFade(float Age);

	// Call once per frame after physics; DeltaSeconds drives the motion. ViewLocation is the camera that
	// draws the frame: falling particles near it shrink (see NearCameraScale). WeatherMode only drives the snow.
	void Apply(UWorld* World, AActor* Focus, float DeltaSeconds, float SpeedKmh, WLPhysics::ESurface Surface,
		bool bWet, bool bJungle, EFall Kind, const FVector& ViewLocation, int32 WeatherMode);
}
