#pragma once

#include "CoreMinimal.h"

// 124: pure logic of the space station (WLRoadStation.cpp), tested in Tests/WLStationTest.cpp
namespace WLStation
{
	// Everything on the ring places itself as a share of the full-width deck between the dives (27.1).
	// Glass arcs of the outer deck (26.2): about a third of it
	inline constexpr float GlassArcs[][2] = { { 0.05f, 0.16f }, { 0.44f, 0.55f }, { 0.81f, 0.91f } };
	// 124: 0.20 and 0.72 reached into a taper and into the approach of the hangar
	inline constexpr float ReactorShares[] = { 0.185f, 0.33f, 0.97f };
	inline constexpr float HangarShare = 0.7f;
	inline constexpr float LorryShares[] = { 0.10f, 0.42f, 0.58f, 0.88f }; // on the inner deck, which has no glass
	inline constexpr float FreighterShare = 0.39f; // 160 m long, beside the deck
	inline constexpr float OutpostShares[] = { 0.02f, 0.26f, 0.65f };

	inline bool OnGlassDeck(float Share)
	{
		for (const auto& Arc : GlassArcs)
		{
			if (Share > Arc[0] && Share < Arc[1])
			{
				return true;
			}
		}
		return false;
	}

	// Distance along the lap of a share of the wide spans (start and end of each, in lap order)
	inline float SpanDistance(float Share, const TArray<FVector2D>& Spans)
	{
		double Left = 0.0;
		for (const FVector2D& Span : Spans)
		{
			Left += Span.Y - Span.X;
		}
		Left *= FMath::Clamp(Share, 0.f, 1.f);
		for (const FVector2D& Span : Spans)
		{
			if (Left <= Span.Y - Span.X)
			{
				return Span.X + Left;
			}
			Left -= Span.Y - Span.X;
		}
		return Spans.IsEmpty() ? 0.f : Spans.Last().Y;
	}

	// Deck width EdgeM behind the place where a bridge begins: narrow there, wide after TaperM
	inline float DeckWidthM(float EdgeM, float NarrowM, float WideM, float TaperM)
	{
		return FMath::Lerp(NarrowM, WideM, FMath::Clamp(EdgeM / TaperM, 0.f, 1.f));
	}

	// Is there room at Point? Lap holds the closed lap every StepCm. False when a piece of it lies within HorizontalCm and
	// VerticalCm; the road within SkipCm along the lap of AtCm does not count (0 = all of it counts)
	inline bool IsClear(const TArray<FVector>& Lap, float StepCm, const FVector& Point, float AtCm, float SkipCm,
		float HorizontalCm, float VerticalCm)
	{
		const float LengthCm = Lap.Num() * StepCm;
		for (int32 i = 0; i < Lap.Num(); ++i)
		{
			const float Apart = FMath::Abs(i * StepCm - AtCm);
			if (FMath::Min(Apart, LengthCm - Apart) >= SkipCm && FMath::Abs(Lap[i].Z - Point.Z) < VerticalCm
				&& FVector::DistSquaredXY(Lap[i], Point) < FMath::Square(HorizontalCm))
			{
				return false;
			}
		}
		return true;
	}

	// Things that float beside the third dive. Home and Rider in the frame of the road there: X along, Y to the right, Z up
	inline constexpr float DriftKeepCm = 780.f; // outside the parapet
	inline constexpr float DriftPushCm = 250.f, DriftReachCm = 2000.f; // 20 m: everything floats 8.5 m and more beside the rider
	struct FDrift
	{
		FVector Offset;
		FQuat Spin;
	};
	inline FDrift DriftPose(int32 Seed, float Time, const FVector& Home, const FVector& Rider, float Pace = 1.f)
	{
		auto Hash = [Seed](int32 Salt) { return FMath::Frac(FMath::Abs(FMath::Sin((Seed * 7 + Salt) * 12.9898f)) * 43758.5453f); };
		FDrift Out;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Out.Offset[Axis] = 40.f * FMath::Sin(UE_TWO_PI * (Pace * Time / (9.f + 8.f * Hash(Axis)) + Hash(Axis + 3)));
		}
		// The rider's draught: depends on the distance alone, so it comes and goes without a jump
		const FVector Away = Home - Rider;
		Out.Offset += Away.GetSafeNormal() * (DriftPushCm * FMath::Square(FMath::Clamp(1.f - Away.Size() / DriftReachCm, 0.f, 1.f)));
		const float Side = Home.Y < 0.f ? -1.f : 1.f;
		Out.Offset.Y = Side * FMath::Max(Side * (Home.Y + Out.Offset.Y), DriftKeepCm) - Home.Y;
		const FVector About = FVector(Hash(6) - 0.5f, Hash(7) - 0.5f, Hash(8) - 0.5f).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		Out.Spin = FQuat(About, FMath::DegreesToRadians(FMath::Fmod(Pace * Time * (4.f + 11.f * Hash(9)) + 360.f * Hash(10), 360.f)));
		return Out;
	}

	// Lifts on the outside of the ramp tower: height over the ring of cabin 0..2, a third of a round apart
	inline float CabinZ(float Time, int32 Cabin)
	{
		constexpr float LowM = -5.f, HighM = 36.f, Mps = 4.f, StopS = 3.f;
		constexpr float RunS = (HighM - LowM) / Mps, RoundS = 2.f * (RunS + StopS);
		const float T = FMath::Fmod(Time + RoundS * Cabin / 3.f, RoundS);
		const float Way = T < RunS ? T / RunS : T < RunS + StopS ? 1.f : T < 2.f * RunS + StopS ? 2.f + (StopS - T) / RunS : 0.f;
		return FMath::Lerp(LowM, HighM, Way) * 100.f;
	}

	// The ship that lands in the hangar. Flown is 0 far out and 1 on the pad; In is the level direction from the road into
	// the hangar, Along the direction of the road. In over the road in a shallow bend, hold 32 m above the pad, straight
	// down. Leaving is the same way backwards with the nose turned round over the pad
	struct FDock
	{
		FVector Offset; // from the pad
		float YawDeg;
	};
	inline constexpr float DockFlightS = 40.f, DockHoverCm = 3200.f;
	inline FDock DockPose(float Flown, bool bLeaving, const FVector& In, const FVector& Along, float PadYawDeg)
	{
		constexpr float Hover = 0.7f;
		const FVector Far = In * -45000.f + Along * 20000.f + FVector(0.0, 0.0, 9000.0);
		const FVector Bend = In * -12000.f + FVector(0.0, 0.0, 3500.0);
		const FVector Hold(0.0, 0.0, DockHoverCm);
		const float U = FMath::Clamp(Flown / Hover, 0.f, 1.f);
		const float S = 1.f - FMath::Square(1.f - U); // brakes until it hangs still
		FDock Out;
		Out.Offset = FMath::Square(1.f - S) * Far + 2.f * S * (1.f - S) * Bend + S * S * Hold;
		const FVector Heading = (1.f - S) * (Bend - Far) + S * (Hold - Bend);
		const float FlightYaw = Heading.Rotation().Yaw + (bLeaving ? 180.f : 0.f);
		const float Down = FMath::SmoothStep(0.f, 1.f, FMath::Clamp((Flown - Hover) / (1.f - Hover), 0.f, 1.f));
		Out.Offset.Z *= 1.f - Down;
		Out.YawDeg = FlightYaw + Down * FMath::FindDeltaAngleDegrees(FlightYaw, PadYawDeg);
		return Out;
	}

	// To and fro over LengthCm: the place after WayCm, and whether it is on its way back
	inline float Patrol(float WayCm, float LengthCm, bool& bBack)
	{
		const float Cycle = FMath::Fmod(WayCm, 2.f * LengthCm);
		bBack = Cycle > LengthCm;
		return bBack ? 2.f * LengthCm - Cycle : Cycle;
	}

	// Repair drones fly 8 s at 3 m/s, then stand and weld for 4 s
	inline float DroneWayCm(float Time, bool& bWorks)
	{
		const float Round = FMath::Floor(Time / 12.f), In = Time - Round * 12.f;
		bWorks = In >= 8.f;
		return 300.f * (Round * 8.f + FMath::Min(In, 8.f));
	}
}
