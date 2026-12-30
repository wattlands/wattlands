#pragma once

#include "CoreMinimal.h"

// ponytail: single-step Euler, constant air density, no drivetrain loss. Enough for feel, not for the lab.
namespace WLPhysics
{
	constexpr float AirDensity = 1.225f;  // kg/m³
	constexpr float Gravity = 9.81f;      // m/s²

	// Rolling resistance road bike per surface: typical values, off-road surfaces estimated.
	// 23.9: Gravel, Sand, Snow and Grass take tire tracks (see WLTracks.h); 23.4 adds Ice
	enum class ESurface : uint8 { Asphalt, Cobbles, Gravel, Sand, Snow, Grass, Ice };
	inline float Crr(ESurface Surface)
	{
		switch (Surface)
		{
		case ESurface::Cobbles: return 0.0065f;
		case ESurface::Gravel: return 0.012f;
		case ESurface::Sand: return 0.02f;
		case ESurface::Snow: return 0.01f;
		case ESurface::Grass: return 0.014f;
		case ESurface::Ice: return 0.005f; // smooth and hard: fast in a straight line, slippery in the corners
		default: return 0.004f;
		}
	}

	// 23.4: grip of a surface, 1 = dry asphalt. It scales the lateral force a corner may take: on ice a rider
	// has to slow down far more than the same corner on asphalt asks for.
	inline float Grip(ESurface Surface)
	{
		switch (Surface)
		{
		case ESurface::Cobbles: return 0.9f;
		case ESurface::Gravel: return 0.8f;
		case ESurface::Grass: return 0.7f;
		case ESurface::Snow: return 0.6f;
		case ESurface::Sand: return 0.55f;
		case ESurface::Ice: return 0.25f;
		default: return 1.f;
		}
	}

	// 51.2: cadence of a rider whose cadence is unknown — online riders (the relay sends no cadence) and a
	// rider without a trainer. A calm 80 rpm: standing legs on a rider that clearly rides looked broken, and
	// a guess at 85 spun the legs visibly faster than the bike rolled.
	constexpr float DefaultCadenceRpm = 80.f;

	// 51.2: the one rule for a silent cadence, shared by remote riders, bots and a trainer without a sensor:
	// the measured value if there is one, otherwise 80 rpm while the rider pushes, else 0 (standing)
	inline float CadenceRpm(float MeasuredRpm, float Watts)
	{
		return MeasuredRpm > 0.f ? MeasuredRpm : (Watts > 0.f ? DefaultCadenceRpm : 0.f);
	}

	// 23.10: visual rocking of the bike with the pedal stroke, not physics. The pushing leg tips the bike to its
	// side: tiny at a steady pace, more with effort and out of the saddle, none while coasting. Spinning rocks a
	// little more than grinding, but only up to 1.2x, so a sprint stays a wobble rather than a swerve.
	// 26.10.2026 on request half as far as in 23.10: ±0.56° steady, at most ±2.3° in a sprint.
	// 129.2: out of the saddle it is the other way round (negative): the rider pulls the bar up on the side of the
	// pushing leg, so the bike tips away from it
	inline float PedalLeanAmplitudeDeg(float CadenceRpm, float Effort, float StandAlpha)
	{
		const float Seated = 0.4f + 1.2f * Effort;
		return 0.5f * FMath::Clamp(CadenceRpm / 85.f, 0.f, 1.2f) * FMath::Lerp(Seated, -(Seated + 2.f), StandAlpha);
	}

	// Roll in degrees for a crank angle in radians; positive tips right (the convention of the turn lean)
	inline float PedalLeanDeg(float CrankAngleRad, float AmplitudeDeg)
	{
		return FMath::Sin(CrankAngleRad - UE_PI / 4.f) * AmplitudeDeg;
	}

	// 38.8: the lean of a stopped rider, 6-8 degrees towards the planted foot (Docs/konzept-fahrer.md, stop
	// sequence). Positive tips right, so the right stand leg (StandSide 1) leans right
	inline float StopLeanDeg(float StopAlpha, int32 StandSide)
	{
		return 7.f * FMath::Clamp(StopAlpha, 0.f, 1.f) * (StandSide ? 1.f : -1.f);
	}

	// Soft ground takes a tire track: everything but asphalt and cobbles
	inline bool IsSoft(ESurface Surface)
	{
		return Surface == ESurface::Gravel || Surface == ESurface::Sand || Surface == ESurface::Snow
			|| Surface == ESurface::Grass || Surface == ESurface::Ice;
	}

	// Frontal area rider + bike after Bassett et al. 1999: A = 0.0293 * H^0.725 * M^0.425 + 0.0604 (H in m, M in kg).
	// CdA scales with it from 0.35 m² at 75 kg / 178 cm on the hoods (gives 250 W flat ≈ 36 km/h).
	// Position: 1 = hoods, about 0.9 drops, 0.75 time trial position.
	inline float CdA(float WeightKg, float HeightCm, float Position = 1.f)
	{
		auto Area = [](float M, float H) { return 0.0293f * FMath::Pow(H / 100.f, 0.725f) * FMath::Pow(M, 0.425f) + 0.0604f; };
		return 0.35f * Position * Area(WeightKg, HeightCm) / Area(75.f, 178.f);
	}

	struct FRider
	{
		float MassKg = 83.f;  // rider + bike
		float CdA = 0.35f;    // m²
	};

	// AeroFactor from frame and wheels (1 = standard, smaller = faster)
	inline FRider MakeRider(float WeightKg, float HeightCm, float BikeKg, float AeroFactor = 1.f)
	{
		return { WeightKg + BikeKg, CdA(WeightKg, HeightCm) * FMath::Clamp(AeroFactor, 0.5f, 2.f) };
	}

	// Draft: factor for the air resistance behind a rider in front (1 = no draft, 0.7 = 30 % less).
	// GapM = gap from the rear wheel of the rider ahead to the front wheel here along the direction of travel (< 0: you are ahead), LateralM = lateral offset.
	// Directly behind 30 %: Blocken et al. 2013 (CFD, J. Wind Eng. Ind. Aerodyn. 121) 27 % at 0.01 m, 25 % at 1 m gap;
	// Kyle 1979 in a pack 38 %.
	// Falloff with an 8 m decay length: 26 % at 1 m, 21 % at 3 m, 9 % at 10 m. Laterally linear to 0 at 0.75 m (about shoulder width).
	// Zdravkovich et al. 1996 measure a quarter less already at 0.1 m offset; deliberately more forgiving here because in the game
	// nobody rides exactly in the lane.
	// ponytail: the wake does not widen behind and groups do not add up (the caller takes the best single wake);
	// model a pack bonus if group rides feel too weak
	inline float DraftFactor(float GapM, float LateralM)
	{
		const float Side = 1.f - FMath::Abs(LateralM) / 0.75f;
		if (!(GapM >= 0.f) || !(Side > 0.f)) // also NaN
		{
			return 1.f;
		}
		return 1.f - 0.3f * FMath::Exp(-GapM / 8.f) * Side;
	}

	// Pacer group (8.2): power factor that holds the gap to the rider ahead. GapM = distance to the pacer
	// (positive = he is ahead), TargetGapM = desired gap. Too far away = more watts, too close = less,
	// 4 % per meter and clamped to 0.7–1.3 so an outlier tips neither into a sprint nor into a standstill.
	inline float PaceFactor(float GapM, float TargetGapM)
	{
		if (!(GapM == GapM) || !(TargetGapM == TargetGapM)) // also NaN
		{
			return 1.f;
		}
		return FMath::Clamp(1.f + 0.04f * (GapM - TargetGapM), 0.7f, 1.3f);
	}

	// Group ride (8.5): the same gap, but clamped wider (0.5–1.8) and with 6 % per meter so the
	// group pulls a dropped rider back in ("Keep together") instead of dropping him
	inline float GroupPaceFactor(float GapM, float TargetGapM)
	{
		if (!(GapM == GapM) || !(TargetGapM == TargetGapM)) // also NaN
		{
			return 1.f;
		}
		return FMath::Clamp(1.f + 0.06f * (GapM - TargetGapM), 0.5f, 1.8f);
	}

	// Group ride (8.5): the leader waits once the player is 40 m behind and rides full again
	// once he is within 15 m. The hysteresis prevents it from constantly toggling at the threshold.
	inline bool GroupWaits(bool bWaiting, float BehindM)
	{
		if (!(BehindM == BehindM)) // NaN: keep state
		{
			return bWaiting;
		}
		return BehindM > (bWaiting ? 15.f : 40.f);
	}

	// Avoidance (8.3): side on which an obstacle is passed: +1 right, -1 left, 0 on NaN.
	// SideM = lateral offset of the obstacle (positive right), LaneM = own lane. If the obstacle is
	// nearly centered, the side with more room counts. Whether to avoid at all is decided by the distance.
	inline float AvoidSide(float SideM, float LaneM)
	{
		if (!(SideM == SideM)) // NaN
		{
			return 0.f;
		}
		if (FMath::Abs(SideM) >= 0.2f)
		{
			return SideM > 0.f ? -1.f : 1.f;
		}
		return LaneM > 0.f ? -1.f : 1.f;
	}

	// Avoidance lane (8.3): target lane 1.6 m beside the own one, on the side with more room (AvoidSide).
	// If the room up to the road edge is not enough, the other side; otherwise clamped. LaneM = own lane,
	// MaxLaneM = half the road minus 1 m edge. Without an obstacle (SideM NaN) the own lane is kept.
	inline float AvoidLane(float SideM, float LaneM, float MaxLaneM)
	{
		const float Side = AvoidSide(SideM, LaneM);
		if (!(LaneM == LaneM)) // NaN
		{
			return 0.f;
		}
		if (!(MaxLaneM >= 0.f))
		{
			return LaneM; // no road known: hold the lane
		}
		if (Side == 0.f)
		{
			return FMath::Clamp(LaneM, -MaxLaneM, MaxLaneM);
		}
		constexpr float ShiftM = 1.6f;
		float Target = LaneM + Side * ShiftM;
		if (Target > MaxLaneM || Target < -MaxLaneM)
		{
			// The other side is closer to the obstacle. Only if at least one meter remains there, otherwise
			// stay in the own lane (the spacing keeper then brakes behind the obstacle)
			const float Other = LaneM - Side * ShiftM;
			Target = FMath::Abs(Other - (LaneM + SideM)) >= 1.f ? Other : LaneM;
		}
		return FMath::Clamp(Target, -MaxLaneM, MaxLaneM);
	}

	// Lane check (8.3): lateral distance of a lane LaneM to a rider whose offset SideM was measured relative
	// to the own lane OwnLaneM. 0 = he is in this lane. Both reference systems (relative
	// to the rider and absolute to the road center) mix here in one place.
	inline float LaneGap(float SideM, float OwnLaneM, float LaneM)
	{
		return LaneM - (OwnLaneM + SideM);
	}

	// 51.1: lateral speed of a lane change; Steer() moves the target at the same rate, so the bike does
	// not keep sliding after the key was released
	constexpr float LaneSpeedMps = 2.f;

	// 51.1: one frame of a lane change. A rider swings over at most SpeedMps, so an avoidance target
	// that flips sides never teleports them sideways — at 30 fps an exponential ease used to cover more
	// than a metre in one frame, which read as a jump when two riders touched. A NaN target keeps the
	// lane; a NaN lane itself recovers to the target.
	inline float LaneStep(float CurrentM, float TargetM, float DeltaSeconds,
		float SpeedMps = LaneSpeedMps)
	{
		if (!(TargetM == TargetM) || !(DeltaSeconds > 0.f))
		{
			return CurrentM;
		}
		if (!(CurrentM == CurrentM))
		{
			return TargetM; // a lane already lost to NaN comes back instead of staying NaN forever
		}
		const float Step = FMath::Max(SpeedMps, 0.f) * DeltaSeconds;
		return FMath::Clamp(TargetM, CurrentM - Step, CurrentM + Step);
	}

	// 54.11: the bike points where the lane change takes it. The yaw comes from the sideways motion —
	// atan(Δ lane / Δt / speed) — not from the key, so a finished lane change ends straight again. A rider
	// standing still has no direction: below MinSpeedMps the yaw is 0, and it fades in up to FullSpeedMps
	// because 2 m/s sideways at walking pace would be no line a wheel could take. NaN gives 0, not NaN.
	constexpr float FrontAxleM = 0.58f; // front axle ahead of the bottom bracket (WLBike.cpp: FrontAxleXCm)
	constexpr float RearAxleM = 0.41f; // rear axle behind it (-RearAxleXCm); together the 990 mm wheelbase

	inline float LaneYawDeg(float DeltaOffsetM, float DeltaSeconds, float SpeedMps, float MinSpeedMps = 0.5f,
		float FullSpeedMps = 2.f)
	{
		if (!(DeltaSeconds > 0.f) || !FMath::IsFinite(DeltaOffsetM) || !FMath::IsFinite(SpeedMps)
			|| SpeedMps <= MinSpeedMps)
		{
			return 0.f;
		}
		const float Fade = FMath::Clamp((SpeedMps - MinSpeedMps) / FMath::Max(FullSpeedMps - MinSpeedMps, 1e-3f),
			0.f, 1.f);
		return Fade * FMath::RadiansToDegrees(FMath::Atan2(DeltaOffsetM / DeltaSeconds, SpeedMps));
	}

	// One frame towards the yaw the lane change asks for; 0.15 s, so the wheel rolls into the new line
	// instead of snapping. A NaN target keeps the current angle (0 if that is NaN too).
	inline float LaneYawStep(float CurrentDeg, float TargetDeg, float DeltaSeconds, float Tau = 0.15f)
	{
		const float Held = FMath::IsFinite(CurrentDeg) ? CurrentDeg : 0.f;
		if (!FMath::IsFinite(TargetDeg) || !(DeltaSeconds > 0.f))
		{
			return Held;
		}
		return Held + (TargetDeg - Held) * (1.f - FMath::Exp(-DeltaSeconds / FMath::Max(Tau, 1e-3f)));
	}

	// 54.11: a frame must not jump. 180°/s is 3° per frame at 60 Hz — a straight line at 60 km/h needs only
	// 0,15° — and the absolute 3° also holds when a slow rider turns hard over 0,15 s or a relay packet
	// arrives 0,2 s late, so neither a climb nor a network gap snaps the bike.
	constexpr float LaneYawMaxFrameDeg = 3.f;

	inline float LaneYawRateLimit(float CurrentDeg, float TargetDeg, float DeltaSeconds,
		float MaxRateDegPerS = 180.f)
	{
		const float Held = FMath::IsFinite(CurrentDeg) ? CurrentDeg : 0.f;
		if (!FMath::IsFinite(TargetDeg))
		{
			return Held;
		}
		const float Step = FMath::Min(FMath::Max(MaxRateDegPerS, 0.f) * FMath::Max(DeltaSeconds, 0.f),
			LaneYawMaxFrameDeg);
		return FMath::Clamp(TargetDeg, Held - Step, Held + Step);
	}

	// Both wheels stay on the road. The origin is the bottom bracket, so the front axle sits FrontAxleM ahead
	// of it and the rear axle RearAxleM behind: |offset + lever · sin(yaw)| ≤ MaxLaneM for each. Towards the
	// kerb the band of allowed angles narrows and the angle is clamped into it; right at the edge only 0 fits
	// (the bike runs straight), and an offset already past the edge has no angle at all and also gets 0.
	inline float LaneYawLimitDeg(float YawDeg, float OffsetM, float MaxLaneM, float FrontM = FrontAxleM,
		float RearM = RearAxleM)
	{
		if (!FMath::IsFinite(YawDeg) || !FMath::IsFinite(OffsetM) || !(MaxLaneM > 0.f)
			|| !(FrontM > 0.f) || !(RearM > 0.f))
		{
			return 0.f;
		}
		// Allowed band for sin(yaw); the rear wheel sits on the other side, so its lever is negative
		float Low = -1.f, High = 1.f;
		for (const float Lever : { FrontM, -RearM })
		{
			const float A = (-MaxLaneM - OffsetM) / Lever;
			const float B = (MaxLaneM - OffsetM) / Lever;
			Low = FMath::Max(Low, FMath::Min(A, B));
			High = FMath::Min(High, FMath::Max(A, B));
		}
		if (Low > High)
		{
			return 0.f; // the offset is already past the edge, no angle fits
		}
		const float MinDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Low, -1.f, 1.f)));
		const float MaxDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(High, -1.f, 1.f)));
		return FMath::Clamp(YawDeg, MinDeg, MaxDeg);
	}

	// Maximum cornering speed from lateral acceleration: v = sqrt(a / κ), κ in 1/m.
	// 4.5 m/s² is roughly the limit on dry asphalt; without curvature (or on NaN) no limit.
	inline float CurveSpeedLimit(float CurvaturePerM, float MaxLateralAccel = 4.5f)
	{
		if (!(CurvaturePerM > 0.f))
		{
			return TNumericLimits<float>::Max();
		}
		return FMath::Sqrt(MaxLateralAccel / CurvaturePerM);
	}

	// 86.1: steering by hand. The bike keeps its heading in the world; the road frame (edge, lane) stays the
	// state, plus the heading relative to the road. Signs: lane and heading + = right, road curvature + = the
	// road turns right. Frenet equations of a point moving over a curve:
	//   ds/dt = v·cos ψ / (1 − κ·d),  dd/dt = v·sin ψ,  dψ/dt = ω − κ·ds/dt
	// so without input the road turns away under a bike running straight and it drifts to the outer edge.
	constexpr float SteerMinRadiusM = 3.f;   // full lock: a U-turn needs about 6 m, the usable road is 6 m wide
	constexpr float SteerTauS = 0.15f;       // the bar follows the input in about this time, no twitching
	constexpr float SteerPushMps = 1.f;      // below walking pace the bike still turns (pushed by hand)
	constexpr float SteerKerbLoss = 0.4f;    // speed lost hitting the kerb head-on; scales with sin of the angle

	struct FSteerState
	{
		float HeadingDeg = 0.f;   // relative to the edge direction; beyond ±90 the bike rides the edge backwards
		float LaneM = 0.f;        // like LaneOffsetM
		float Curvature1pm = 0.f; // the bike's own path curvature now (1/R), what lean and bar show
	};

	struct FSteerResult
	{
		float DsM = 0.f;          // progress along the edge, negative backwards
		bool bKerb = false;
		float SpeedFactor = 1.f;  // multiply the speed with it (kerb loss)
	};

	// One frame. Input −1..1 (stick X or arrow keys) asks for curvature Input / SteerMinRadiusM; the tyres give
	// at most MaxLateralAccel, so a fast bike runs wide (the same 4.5 m/s² as CurveSpeedLimit). At the edge the
	// lane is held, the heading turns parallel to the kerb and the speed drops. bKerb holds every frame the bike
	// scrapes along the edge (the bar still pushing it out); the caller logs and rumbles on its rising edge. Substeps of at most 0.05 s keep
	// a slow frame from cutting the U-turn. Broken numbers leave the state as it is.
	inline FSteerResult SteerStep(FSteerState& State, float SpeedMps, float Input, float RoadCurvature1pm,
		float HalfWidthM, float DeltaSeconds, float MaxLateralAccel = 4.5f)
	{
		FSteerResult Out;
		if (!FMath::IsFinite(SpeedMps) || !FMath::IsFinite(Input) || !FMath::IsFinite(RoadCurvature1pm)
			|| !(HalfWidthM > 0.f) || !(DeltaSeconds > 0.f) || !FMath::IsFinite(DeltaSeconds)
			|| !FMath::IsFinite(State.HeadingDeg) || !FMath::IsFinite(State.LaneM) || !FMath::IsFinite(State.Curvature1pm)
			|| !(MaxLateralAccel > 0.f))
		{
			return Out;
		}
		const float Speed = FMath::Max(SpeedMps, 0.f);
		const float Grip = MaxLateralAccel / FMath::Square(FMath::Max(Speed, 0.1f));
		const float Target = FMath::Clamp(FMath::Clamp(Input, -1.f, 1.f) / SteerMinRadiusM, -Grip, Grip);
		const float Frame = FMath::Min(DeltaSeconds, 1.f); // a hitch longer than a second does not ride on blind
		const int32 Steps = FMath::CeilToInt32(Frame / 0.05f);
		const float Dt = Frame / Steps;
		float Psi = FMath::DegreesToRadians(State.HeadingDeg);
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			State.Curvature1pm += (Target - State.Curvature1pm) * (1.f - FMath::Exp(-Dt / SteerTauS));
			const float Ds = Speed * FMath::Cos(Psi) / FMath::Max(1.f - RoadCurvature1pm * State.LaneM, 0.2f) * Dt;
			State.LaneM += Speed * FMath::Sin(Psi) * Dt;
			Psi += FMath::Max(Speed, SteerPushMps) * State.Curvature1pm * Dt - RoadCurvature1pm * Ds;
			Out.DsM += Ds;
			if (FMath::Abs(State.LaneM) > HalfWidthM)
			{
				State.LaneM = FMath::Sign(State.LaneM) * HalfWidthM;
				const float Sin = FMath::Sin(Psi);
				if (Sin * State.LaneM > 0.f) // still pointing out of the road
				{
					Out.bKerb = true;
					Out.SpeedFactor *= 1.f - SteerKerbLoss * FMath::Abs(Sin);
					Psi = FMath::Cos(Psi) >= 0.f ? 0.f : PI;
				}
			}
		}
		State.HeadingDeg = FMath::UnwindDegrees(FMath::RadiansToDegrees(Psi));
		return Out;
	}

	// 86.3: a rider for test runs (-wlturn): the bar input that rides along the road (TargetHeadingDeg 0) or
	// back down it (180), keeping right of the middle in its own direction. Feed-forward follows the bend
	// (input R_min · κ · cos ψ), feedback turns the heading towards the lane; a heading 180° off asks for full
	// lock. The U-turn turns across the road from where the bike is — the lane hold takes over once the heading is
	// within 45° of the target. (Until 16.12.2026 it swung out to the far edge first; on the 14 m boulevard that
	// swing was the one kerb contact of the demo clip, and two turns in a row went round the edge instead of
	// drawing a figure eight.)
	inline float SteerAutopilot(const FSteerState& State, float RoadCurvature1pm, float TargetHeadingDeg, float HalfWidthM,
		float KeepRightM = 2.f)
	{
		const float Follow = SteerMinRadiusM * RoadCurvature1pm * FMath::Cos(FMath::DegreesToRadians(State.HeadingDeg));
		const auto Hold = [&State, Follow](float HeadingDeg, float LaneM)
		{
			const float Dir = FMath::Cos(FMath::DegreesToRadians(HeadingDeg)) >= 0.f ? 1.f : -1.f;
			const float WantDeg = HeadingDeg + Dir * FMath::Clamp(FMath::RadiansToDegrees(0.3f * (LaneM - State.LaneM)), -30.f, 30.f);
			return FMath::Clamp(Follow + FMath::DegreesToRadians(FMath::UnwindDegrees(WantDeg - State.HeadingDeg)), -1.f, 1.f);
		};
		const float TargetDir = FMath::Cos(FMath::DegreesToRadians(TargetHeadingDeg)) >= 0.f ? 1.f : -1.f;
		KeepRightM = FMath::Min(KeepRightM, FMath::Max(HalfWidthM - 0.3f, 0.f)); // a narrow path has no 2 m lane
		const float NowDeg = FMath::Cos(FMath::DegreesToRadians(State.HeadingDeg)) >= 0.f ? 0.f : 180.f;
		const float Error = FMath::UnwindDegrees(TargetHeadingDeg + TargetDir * 30.f - State.HeadingDeg);
		if (FMath::Abs(FMath::UnwindDegrees(TargetHeadingDeg - NowDeg)) > 90.f && FMath::Abs(Error) > 90.f)
		{
			// Bar at full lock until the heading is within 45° of the target, then the lane hold of the new direction
			if (FMath::Abs(FMath::UnwindDegrees(TargetHeadingDeg - State.HeadingDeg)) <= 45.f)
			{
				return Hold(TargetHeadingDeg, TargetDir * KeepRightM);
			}
			// Towards the wider part of the road (left from the right half) and keeps its side once begun
			const float NowDir = NowDeg == 0.f ? 1.f : -1.f;
			const float Begun = FMath::UnwindDegrees(State.HeadingDeg - NowDeg);
			return FMath::Abs(Begun) > 45.f ? FMath::Sign(Begun) : (State.LaneM * NowDir > 0.f ? -1.f : 1.f);
		}
		return Hold(TargetHeadingDeg, TargetDir * KeepRightM);
	}

	// 75.1: an oncoming rider rides the lap backwards — every frame its lap distance shrinks and wraps at the
	// start of the lap. Without a lap (0) or with a broken number there is nowhere to wrap to and the spot stays
	inline float OncomingStepCm(float Cm, float StepCm, float LapCm)
	{
		if (!(LapCm > 0.f) || !FMath::IsFinite(Cm) || !FMath::IsFinite(StepCm))
		{
			return Cm;
		}
		const float Next = FMath::Fmod(Cm - StepCm, LapCm);
		return Next < 0.f ? Next + LapCm : Next;
	}

	// Speed in m/s after Dt seconds at power Watts and grade GradePercent (%).
	// At 0 W (coasting) only gravity, rolling and air resistance brake: the bike rolls to a gentle stop, never backwards.
	// DragFactor from DraftFactor() reduces the air resistance in the draft.
	inline float Step(float Speed, float Watts, float GradePercent, float Dt, const FRider& Rider, ESurface Surface, float DragFactor = 1.f)
	{
		const float Theta = FMath::Atan(GradePercent / 100.f);
		const float Drive = FMath::Max(Watts, 0.f) / FMath::Max(Speed, 1.f); // starting: avoid division by 0
		const float Slope = Rider.MassKg * Gravity * FMath::Sin(Theta);
		const float Rolling = Crr(Surface) * Rider.MassKg * Gravity * FMath::Cos(Theta);
		const float Drag = 0.5f * AirDensity * Rider.CdA * DragFactor * Speed * FMath::Abs(Speed);
		const float Accel = (Drive - Slope - Rolling - Drag) / Rider.MassKg;
		return FMath::Max(0.f, Speed + Accel * Dt);
	}

	// Sliding power average over the last WindowSeconds (the HUD shows 3 s), weighted by time
	struct FPowerAverage
	{
		float WindowSeconds = 3.f;
		TArray<FVector2f> Samples; // (duration, watts)

		void Add(float Dt, float Watts)
		{
			if (Dt <= 0.f)
			{
				return;
			}
			Samples.Add(FVector2f(Dt, Watts));
			float Seconds = 0.f;
			for (const FVector2f& S : Samples)
			{
				Seconds += S.X;
			}
			// ponytail: RemoveAt(0) shifts ~180 entries per frame; ring buffer if it ever shows up in the profiler
			while (Samples.Num() > 1 && Seconds - Samples[0].X >= WindowSeconds - 1e-4f) // tolerance against float summation error
			{
				Seconds -= Samples[0].X;
				Samples.RemoveAt(0);
			}
		}

		float Get() const
		{
			float Seconds = 0.f, Energy = 0.f;
			for (const FVector2f& S : Samples)
			{
				Seconds += S.X;
				Energy += S.X * S.Y;
			}
			return Seconds > 0.f ? Energy / Seconds : 0.f;
		}
	};

	// Best average power over fixed windows (5 s, 1, 5 and 20 min).
	// One value per full second for the whole ride; 4 bytes per second, even on long rides.
	struct FPowerCurve
	{
		TArray<float> Samples; // watts per second
		float Sum = 0.f;       // watt·s of the current second
		float Time = 0.f;

		// true = a full second has been added; then the best-value check is worth it
		bool Add(float Dt, float Watts)
		{
			if (Dt <= 0.f)
			{
				return false;
			}
			if (!FMath::IsFinite(Watts))
			{
				Watts = 0.f; // otherwise a NaN would poison every future Best()
			}
			Sum += Watts * Dt;
			Time += Dt;
			if (Time < 1.f)
			{
				return false;
			}
			Samples.Add(Sum / Time);
			Sum = Time = 0.f;
			return true;
		}

		// -1 while the window is not yet full
		float Best(int32 Seconds) const
		{
			if (Seconds <= 0 || Samples.Num() < Seconds)
			{
				return -1.f;
			}
			float Window = 0.f;
			for (int32 i = 0; i < Seconds; ++i)
			{
				Window += Samples[i];
			}
			float Best = Window;
			for (int32 i = Seconds; i < Samples.Num(); ++i)
			{
				Window += Samples[i] - Samples[i - Seconds];
				Best = FMath::Max(Best, Window);
			}
			return Best / Seconds;
		}

		// Mean over all collected seconds; 0 while there is nothing
		float Average() const
		{
			if (Samples.IsEmpty())
			{
				return 0.f;
			}
			float SumAll = 0.f;
			for (const float Sample : Samples)
			{
				SumAll += Sample;
			}
			return SumAll / Samples.Num();
		}

		static const TArray<int32>& Windows()
		{
			static const TArray<int32> List = { 5, 60, 300, 1200 };
			return List;
		}

		static FString WindowName(int32 Seconds)
		{
			return Seconds < 60 ? FString::Printf(TEXT("%d s"), Seconds) : FString::Printf(TEXT("%d min"), Seconds / 60);
		}
	};
}
