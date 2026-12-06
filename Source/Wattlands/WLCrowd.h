#pragma once

#include "CoreMinimal.h"

// 46.2: the animated spectators around the rider. The crowd along the whole route stays baked poses in
// instanced meshes; the nearest few (medium detail and above) get a skeletal figure that plays one of the
// loops of 46.1/96.1/96.2 instead of hopping in the material.
namespace WLCrowd
{
	// Reach of the pool and its size: a figure at 45 m is small enough that the baked pose would do. In a
	// dense crowd the pool fills long before that, and the place where it hands over is where a baked pose
	// turns into an animated figure — a hard change in the middle of the pavement. 53.2: twice the figures
	// move that edge from about 13 m to about 22 m in the city (the log's "pool at 22 m"), where a figure
	// still shows about 60 % of the size it has at 13 m
	constexpr float ReachCm = 4500.f;
	constexpr int32 PoolSize = 48;
	// 53.2: a place the rider already sees keeps its slot until another place is this much closer. Without
	// the margin the pool swaps two figures at nearly equal distance every few frames, and each swap turns
	// one baked pose into an animated figure and back — that is the flicker at the edge of the pool
	constexpr float KeepCm = 300.f;

	// 46.3 The pedestrians walk along their stretch of pavement instead of standing in their stride pose.
	// 54.2: they walk it one way, in the direction of travel; once per lap the figure steps back to the start
	// of the stretch while it is faded out, so nobody is ever seen walking against the traffic. A short weave
	// across the pavement keeps it a walk and not a slide along a rail, and stays inside the slabs.
	// 87.10: in the game the walk now starts half way along the lap and stops short of its end (AWLRoad::MoveCrowd),
	// so the step back and Wrap no longer show; the lap stays the measure of where the figure is.
	// 7.2 m in 8 s: 0.9 m/s, the pace of the old oval, which the walk loop's play rate was tuned to
	constexpr float WalkPeriodS = 8.f;
	constexpr float WalkAlongCm = 360.f;
	constexpr float WalkAcrossCm = 15.f;
	// Share of the lap at either end over which the figure fades out and in again for that step back
	constexpr float WalkWrapSweep = 0.08f;

	struct FWalkPose
	{
		FVector Offset = FVector::ZeroVector; // from the place, cm
		float Yaw = 0.f;                      // where the body faces
		float Wrap = 1.f;                     // 0 at the ends of the stretch: the figure is scaled with it
	};
	// Where a walking figure stands Clock seconds into its lap, having started at Phase. Along is the
	// pavement's direction at the figure's place; Fade scales the stretch down to a point, so at the end of
	// reach the twin and the baked pose that takes over stand in the same spot.
	FWalkPose WalkPose(const FVector& Along, float Phase, float Clock, float Fade);

	// 96.2 The loops of the animated figures, in the order WLRoadLife's CrowdLoopNames loads them (the build
	// scripts match them by name). Every one is a 4 s phrase; the standing ones (all but Walk, Hold and SignUp)
	// rise out of the standing pose and settle back into it, so a cut at their shared frame 0 does not show.
	// 96.3: SignUp raises the card overhead, pumps it and lowers it; its frame 0 is Hold's
	enum class ELoop : uint8 { Wave, Cheer, Clap, Talk, Walk, Hold, Point, FistPump, Bounce, Idle, Peer, SignUp, Count };

	// Mixing hash over the place: a plain multiplication leaves the neighbouring places of a row on
	// almost the same colour, so a group of twins would still look dressed alike
	inline uint32 CrowdHash(uint32 X)
	{
		X ^= X >> 16;
		X *= 0x7feb352du;
		X ^= X >> 15;
		X *= 0x846ca68bu;
		X ^= X >> 16;
		return X;
	}

	// 96.2: the loop a standing spectator plays, by weight out of a hash of its place: mostly waiting (idle),
	// then clapping, looking out for the rider (peer), and the louder gestures more rarely. Never talk, hold
	// or walk, which belong to pairs, sign holders and pedestrians
	inline ELoop StandLoop(uint32 Hash)
	{
		struct FWeight { ELoop Loop; uint32 Weight; };
		static constexpr FWeight Weights[] = { { ELoop::Idle, 30 }, { ELoop::Clap, 20 }, { ELoop::Peer, 15 },
			{ ELoop::Wave, 10 }, { ELoop::Point, 10 }, { ELoop::FistPump, 8 }, { ELoop::Bounce, 7 } };
		static_assert([] { uint32 Sum = 0; for (const FWeight& W : Weights) { Sum += W.Weight; } return Sum; }() == 100u,
			"the weights are percent");
		uint32 Pick = Hash % 100u;
		for (const FWeight& W : Weights)
		{
			if (Pick < W.Weight)
			{
				return W.Loop;
			}
			Pick -= W.Weight;
		}
		return ELoop::Idle; // unreachable: the weights add up to 100
	}

	// 96.2: the loop of a standing spectator at place Person. Its own salt, so it does not follow the colours
	// (the place's plain hash)
	inline ELoop StandLoopAt(uint32 Person)
	{
		return StandLoop(CrowdHash(Person ^ 0x9E37u));
	}

	// 96.2: how a figure's baked pose meets its loop. Rest: baked standing (or holding its card). ArmsUp: baked
	// waving or cheering. Listener: the second of a talking pair, who listens while the first one speaks
	enum class EStart : uint8 { Rest, ArmsUp, Listener };

	// 96.2: where in its loop (a share of the loop's length) a figure starts when the pool takes its place, so
	// the baked pose turns into the animated one without a jump; the windows are make_people_models.py's REST,
	// ARMS_UP and LISTEN, which its build checks against the baked poses. A standing loop starts in its rest
	// window at the end (the baked standing pose itself), a waving or cheering one at a sixteenth where its
	// 2 Hz swing passes the baked pose, the listener in talk's pause half a loop on. The walk starts on the
	// stride of its baked pose (left leg forward: the fourth of each of the four strides), the card holder
	// where its sway passes zero
	inline float StartPhase(ELoop Loop, EStart Start, uint32 Hash)
	{
		const float Frac = static_cast<float>(Hash & 0xFFFFu) / 65535.f;
		const float Quarter = static_cast<float>((Hash >> 16) & 3u);
		// ponytail: the walk start matches the stride (same leg forward), not the knees of pose_walk (10-20 deg off,
		// hidden by the 0.4 s fade-in at the pool edge); re-key pose_walk from anim_walk(u=1/16) if a shot shows it
		if (Loop == ELoop::Walk)
		{
			return 0.0625f + 0.25f * Quarter + 0.01f * (Frac - 0.5f);
		}
		if (Loop == ELoop::Hold)
		{
			return FMath::Frac(0.985f + 0.03f * Frac);
		}
		// 96.3: the baked raised card is the loop at make_people_models.py's SIGNUP_START, where the body layer
		// and the pump pass zero; +-0.04 s, so two raised cards in a group do not pump in lockstep
		if (Loop == ELoop::SignUp)
		{
			return 0.5f + 0.02f * (Frac - 0.5f);
		}
		switch (Start)
		{
		case EStart::ArmsUp:   return 0.375f + 0.0625f * Quarter;
		case EStart::Listener: return 0.43f + 0.06f * Frac;
		default:               return 0.86f + 0.13f * Frac;
		}
	}

	// 96.4: the loop a figure plays as the rider comes, passes and goes. AheadCm is how far the place lies ahead of
	// the rider along the rider's heading (< 0 once passed). In the window around the pass three of four standing
	// figures break into a louder gesture, half of them clap after it, a third look out for the rider before it;
	// a chest card goes up overhead in the window. The result stays in Base's family (standing, card, walk/talk),
	// so a switch always meets the shared frame 0 of that family.
	// ponytail: bRaceCourse stands in for excitement (off race courses every roadside group stands on a climb by
	// construction); add the rider's IsRacer() when race events run on non-course worlds
	constexpr float NearAheadCm = 2500.f;
	constexpr float PassedCm = -600.f;
	constexpr float AfterCm = -2000.f;
	inline ELoop ReactLoop(ELoop Base, float AheadCm, bool bRaceCourse, uint32 Hash)
	{
		const bool bWindow = AheadCm >= PassedCm && AheadCm <= NearAheadCm;
		if (Base == ELoop::Walk || Base == ELoop::Talk || Base == ELoop::SignUp)
		{
			return Base;
		}
		if (Base == ELoop::Hold)
		{
			return bWindow ? ELoop::SignUp : ELoop::Hold;
		}
		if (bWindow)
		{
			static constexpr ELoop Race[] = { ELoop::Cheer, ELoop::FistPump, ELoop::Bounce, ELoop::Wave };
			static constexpr ELoop Climb[] = { ELoop::Cheer, ELoop::Wave, ELoop::Clap, ELoop::FistPump };
			return Hash % 4u == 0u ? Base : (bRaceCourse ? Race : Climb)[(Hash >> 3) % 4u];
		}
		if (AheadCm < PassedCm && AheadCm >= AfterCm)
		{
			return (Hash >> 6) & 1u ? ELoop::Clap : Base;
		}
		if (AheadCm > NearAheadCm)
		{
			return (Hash >> 9) % 3u == 0u ? ELoop::Peer : Base;
		}
		return Base;
	}

	// 96.4: how far (deg) a standing figure turns from its base facing towards the rider: the signed angle from
	// BaseYaw to ToRiderYaw, clamped to +-35 deg and scaled by Fade (AWLRoad::CrowdWalkFade, 0 at the pool edge),
	// so the twin turns back to its baked heading before the pool hands the place back
	constexpr float WatchMaxDeg = 35.f;
	constexpr float TurnDegPerS = 120.f;
	inline float WatchYaw(float BaseYaw, float ToRiderYaw, float Fade)
	{
		return FMath::Clamp(FRotator::NormalizeAxis(ToRiderYaw - BaseYaw), -WatchMaxDeg, WatchMaxDeg) * Fade;
	}
	// 96.4: Current turned towards Target by at most TurnDegPerS in DeltaSeconds
	inline float Approach(float Current, float Target, float DeltaSeconds)
	{
		const float Step = TurnDegPerS * DeltaSeconds;
		return Current + FMath::Clamp(Target - Current, -Step, Step);
	}

	// 96.3: how a placard is held. Chest: the calm card in front of the chest (Hold); Raised: overhead (SignUp)
	enum class EPlacard : uint8 { Chest, Raised };

	// 96.3: which members of a roadside group hold a placard, as a bit per member (bit k: the k-th of Count).
	// From a hash of the group, never from the crowd's random stream, so the layout, the flags and the keep-outs
	// stay where they were. None at the lowest liveliness; a group on a climb holds one 6 % of the time per
	// liveliness level, on a race course (groups every 12 m, all round) 2.5 %; one member, or two in a group of
	// three or more on one hash bit in two
	inline uint32 SignMembers(uint32 GroupHash, int32 Count, int32 Life, bool bRaceCourse)
	{
		const float Chance = (bRaceCourse ? 0.025f : 0.06f) * Life;
		if (Life <= 0 || Count <= 0 || static_cast<float>(GroupHash % 10000u) >= Chance * 10000.f)
		{
			return 0u;
		}
		const uint32 N = static_cast<uint32>(FMath::Min(Count, 32));
		const uint32 First = (GroupHash >> 14) % N;
		uint32 Bits = 1u << First;
		if (N >= 3u && ((GroupHash >> 30) & 1u))
		{
			Bits |= 1u << ((First + 1u + (GroupHash >> 20) % (N - 1u)) % N);
		}
		return Bits;
	}

	// 96.3: half the cards go up overhead, half stay at the chest
	inline EPlacard SignKind(uint32 Hash)
	{
		return (Hash >> 7) & 1u ? EPlacard::Raised : EPlacard::Chest;
	}

	// 96.3: a raised card is held by its lower part, so it stands over the head instead of in front of the face.
	// How far (m) its centre sits above the grips along its own up axis, from where their middle stands over the
	// feet (m, figure space): none at the chest (every chest grip is below 1.48 m), 0.14 m overhead (every raised
	// one is above 1.66 m), smooth in between while the card goes up. make_people_models.py's card_lift
	inline float CardLift(float HandsUp)
	{
		return 0.14f * FMath::SmoothStep(1.48f, 1.66f, HandsUp);
	}

	// 96.3: the card between a figure's hands (the ik_grip joints, world space): its centre 3 cm in front of
	// their middle and Lift cm up its own Z, its thin X axis along Facing (the way the figure looks, horizontal),
	// its Y along the line from the left hand to the right one, so it rolls with the hands. That line is the
	// right of Facing; should a rig ever bring its sides swapped, the line is turned round, so the print is
	// never upside down
	inline FTransform CardPose(const FVector& L, const FVector& R, const FVector& Facing, const FVector& Scale,
		float Lift = 0.f)
	{
		const FVector Ahead = Facing.GetSafeNormal();
		FVector Across = R - L;
		if (FVector::DotProduct(FVector::CrossProduct(Ahead, Across), FVector::UpVector) < 0.f)
		{
			Across = -Across;
		}
		const FMatrix Axes = FRotationMatrix::MakeFromXY(Ahead, Across);
		return FTransform(Axes.ToQuat(), (L + R) * 0.5f + Ahead * 3.f + Axes.GetUnitAxis(EAxis::Z) * Lift, Scale);
	}

	// Indices of up to Slots places within Reach of Player, nearest first. Places and Player are in the
	// same space (both local to the road). Writes them to Out and returns how many were written; empty
	// when nothing is in reach. Shown lists the places the pool holds now (INDEX_NONE for a free slot);
	// they count Keep cm nearer, so a figure in view is only pushed out by a clearly closer one.
	int32 Select(const TArray<FVector>& Places, const FVector& Player, float Reach, int32 Slots, TArray<int32>& Out,
		TArrayView<const int32> Shown = {}, float Keep = 0.f);
}
