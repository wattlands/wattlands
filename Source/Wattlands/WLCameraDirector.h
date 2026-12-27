#pragma once

#include "CoreMinimal.h"

// 85.1: the "dynamic" camera (key 8). A small director walks through six shots in a fixed order: four
// follow shots that move slowly around the rider, a trackside camera that stands still beside the road and
// pans with the rider (TV look), and the helicopter. Follow shots blend into each other; into and out of
// the trackside shot it cuts. Pure logic: the bike turns the result into spring arm values (TickCamera).
namespace WLCamera
{
	// One camera pose relative to the rider: arm length, offset at the pivot, look direction, field of view
	// (cm/degrees). The fixed views of WLBike.cpp use the same struct.
	struct FView
	{
		float Arm = 0.f;
		FVector Offset = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float Fov = 80.f;
	};

	// Component-wise, without the shortest-path wrap of RInterpTo: a blend from the front view (yaw 180)
	// to behind (yaw 0) swings round the side, which is what a camera crane would do
	inline FView Lerp(const FView& A, const FView& B, float Alpha)
	{
		return { FMath::Lerp(A.Arm, B.Arm, Alpha), FMath::Lerp(A.Offset, B.Offset, Alpha),
			FRotator(FMath::Lerp(A.Rotation.Pitch, B.Rotation.Pitch, Alpha),
				FMath::Lerp(A.Rotation.Yaw, B.Rotation.Yaw, Alpha),
				FMath::Lerp(A.Rotation.Roll, B.Rotation.Roll, Alpha)),
			FMath::Lerp(A.Fov, B.Fov, Alpha) };
	}

	// 107.1: the follow camera answers the ride: up to 5° more field of view from 20 to 60 km/h, and a slight roll
	// into the bend. The lean is seen from behind, so it fades towards a side view and turns round from the front.
	inline FView Feel(FView View, float SpeedKmh, float LeanDeg)
	{
		View.Fov += 5.f * FMath::SmoothStep(20.f, 60.f, SpeedKmh);
		View.Rotation.Roll += FMath::Clamp(0.2f * LeanDeg, -3.f, 3.f) * FMath::Cos(FMath::DegreesToRadians(View.Rotation.Yaw));
		return View;
	}

	enum class EShot : uint8 { Glide, Trackside, LowSide, FrontPull, Crane, Heli };

	// The order the director walks; the trackside shot comes twice so the TV cut is part of every few minutes
	inline constexpr EShot Sequence[] = { EShot::Glide, EShot::Trackside, EShot::LowSide, EShot::FrontPull,
		EShot::Trackside, EShot::Crane, EShot::Heli };
	inline constexpr int32 SequenceCount = UE_ARRAY_COUNT(Sequence);
	inline constexpr float BlendSeconds = 6.f; // long enough that the front-to-behind swing stays under 1 deg a frame

	// How long a shot lasts; the trackside shot ends earlier once the rider has passed the camera
	inline float ShotSeconds(EShot Shot)
	{
		switch (Shot)
		{
		case EShot::Glide: return 22.f;
		case EShot::Trackside: return 14.f;
		case EShot::LowSide: return 15.f;
		case EShot::FrontPull: return 12.f;
		case EShot::Crane: return 15.f;
		case EShot::Heli: return 16.f;
		}
		return 15.f;
	}

	// The glide: overlaid sine waves with periods that share no common beat, so the path hardly repeats.
	// It swings from behind over the side to the front quarter and back, rises and sinks, breathes in
	// distance and focal length. At most ~15 deg/s of yaw.
	inline FView Glide(float T)
	{
		const float Tau = 2.f * PI;
		return { 575.f + 225.f * FMath::Sin(Tau * T / 31.f), FVector(0.f, 0.f, 110.f),
			FRotator(-13.f + 8.f * FMath::Sin(Tau * T / 23.f), 130.f * FMath::Sin(Tau * T / 55.f), 0.f),
			69.f + 9.f * FMath::Sin(Tau * T / 37.f) };
	}

	// The pose of a follow shot `T` seconds after it began. Every shot moves on its own: eased from a start
	// to an end pose over its duration, so a shot never stands still. The trackside shot has no follow pose
	// (the bike places it in the world); the behind view stands in for it.
	inline FView ShotView(EShot Shot, float T)
	{
		const float Eased = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(T / ShotSeconds(Shot), 0.f, 1.f));
		switch (Shot)
		{
		case EShot::Glide:
			return Glide(T);
		case EShot::LowSide: // at handlebar height beside the rider, sliding from the front quarter to the back
			return { 450.f, FVector(0.f, 0.f, 90.f), FRotator(1.f, FMath::Lerp(75.f, 105.f, Eased), 0.f), 58.f };
		case EShot::FrontPull: // in front, pulling back: the rider rides into the picture
			return { FMath::Lerp(300.f, 700.f, Eased), FVector(0.f, 0.f, 110.f),
				FRotator(-6.f, FMath::Lerp(170.f, 190.f, Eased), 0.f), FMath::Lerp(70.f, 60.f, Eased) };
		case EShot::Crane: // behind, rising up and back
			return { FMath::Lerp(250.f, 1200.f, Eased), FVector(0.f, 0.f, FMath::Lerp(120.f, 250.f, Eased)),
				FRotator(FMath::Lerp(-10.f, -40.f, Eased), FMath::Lerp(0.f, 20.f, Eased), 0.f), 75.f };
		case EShot::Heli: // far and high, circling slowly
			return { 2000.f, FVector(0.f, 0.f, 400.f), FRotator(-28.f, FMath::Lerp(20.f, -40.f, Eased), 0.f), 70.f };
		case EShot::Trackside:
			break;
		}
		return { 450.f, FVector(0.f, 0.f, 120.f), FRotator(-10.f, 0.f, 0.f), 80.f };
	}

	// 106.21: the riding direction lies against the spline iff exactly one of "rides the edge the other way"
	// (oncoming rider, turned bike) and "the edge path is the reverse twin" holds. With OR, a turned bike or
	// an oncoming rider on a reverse twin rode along the spline and counted as against it
	inline bool AgainstSpline(bool bReverse, bool bRidingOtherWay)
	{
		return bReverse != bRidingOtherWay;
	}

	// The trackside camera stands 35 m ahead in riding order and ends once the rider is 12 m past it. On a
	// reverse twin or for a turned bike the spline distance runs the other way; AgainstSpline gives the
	// one flag that placement and pass check share (both at once cancel out there)
	inline float TracksideAheadCm(float RouteCm, bool bAgainstSpline)
	{
		return RouteCm + (bAgainstSpline ? -3500.f : 3500.f);
	}

	inline bool TracksidePassed(float AheadCm, bool bAgainstSpline)
	{
		return (bAgainstSpline ? -AheadCm : AheadCm) > 1200.f;
	}

	struct FDirector
	{
		int32 Step = 0;    // index into Sequence
		float Clock = 0.f; // seconds into the current shot
		int32 PrevStep = INDEX_NONE; // the follow shot that still plays out during the blend, if any
		float PrevSeconds = 0.f;     // how long that shot ran

		EShot Shot() const { return Sequence[Step]; }

		// Jumps Seconds ahead through the sequence without ticking: a demo clip that wants the third shot opens
		// in it instead of on the glide (every clip otherwise starts on the first shot, since they all begin at
		// the same ride time). The trackside shot counts as its full length here; a bike that cannot place it
		// moves on with the first tick.
		void Skip(float Seconds)
		{
			for (int32 Guard = 0; Seconds > 0.f && Guard < 64; ++Guard)
			{
				const float Left = ShotSeconds(Shot()) - Clock;
				if (Seconds < Left)
				{
					Clock += Seconds;
					return;
				}
				Seconds -= Left;
				Clock = 0.f;
				Step = (Step + 1) % SequenceCount;
				PrevStep = INDEX_NONE;
			}
			Clock = FMath::Max(Clock, 0.f);
		}

		struct FResult
		{
			FView View;              // follow pose; meaningless on a world shot
			bool bWorldShot = false; // the trackside shot: the bike places the camera in the world
			bool bCut = false;       // this tick starts a new shot without a blend
		};

		// One tick. `bTracksideOk`: the route ahead is long enough for a trackside camera (otherwise the
		// director skips it); `bRiderPassed`: the bike reports the rider rode past it, which ends it early
		FResult Tick(float DeltaSeconds, bool bTracksideOk, bool bRiderPassed)
		{
			FResult Out;
			Clock += DeltaSeconds;
			const bool bEnd = Clock >= ShotSeconds(Shot()) || (Shot() == EShot::Trackside && bRiderPassed);
			if (bEnd)
			{
				const int32 Ended = Step;
				const float Ran = Clock;
				Advance(bTracksideOk);
				const bool bFromWorld = Sequence[Ended] == EShot::Trackside;
				Out.bCut = bFromWorld || Shot() == EShot::Trackside;
				PrevStep = Out.bCut ? INDEX_NONE : Ended;
				PrevSeconds = Ran;
			}
			Out.bWorldShot = Shot() == EShot::Trackside;
			Out.View = ShotView(Shot(), Clock);
			if (PrevStep != INDEX_NONE && Clock < BlendSeconds && !Out.bWorldShot)
			{
				const float Alpha = FMath::SmoothStep(0.f, 1.f, Clock / BlendSeconds);
				Out.View = Lerp(ShotView(Sequence[PrevStep], PrevSeconds + Clock), Out.View, Alpha);
			}
			return Out;
		}

	private:
		void Advance(bool bTracksideOk)
		{
			Clock = 0.f;
			Step = (Step + 1) % SequenceCount;
			if (Sequence[Step] == EShot::Trackside && !bTracksideOk)
			{
				Step = (Step + 1) % SequenceCount; // no two trackside shots stand next to each other
			}
		}
	};
}
