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

	// 113.1: how far the pool reaches where the crowd is densest: the least distance, over all Probes along the lap, that
	// holds PoolSize places, in steps of 1 m; ReachCm where there are never that many.
	// With the rider as the only probe: how far it reaches right here
	inline float HandOverCm(TConstArrayView<FVector> Places, TConstArrayView<FVector> Probes)
	{
		int32 Least = static_cast<int32>(ReachCm / 100.f);
		for (const FVector& Probe : Probes)
		{
			int32 PerMetre[static_cast<int32>(ReachCm / 100.f)] = {};
			for (const FVector& Place : Places)
			{
				const double Distance = FVector::DistSquared(Place, Probe);
				if (Distance < FMath::Square(Least * 100.0))
				{
					++PerMetre[static_cast<int32>(FMath::Sqrt(Distance) / 100.0)];
				}
			}
			for (int32 Metre = 0, Sum = 0; Metre < Least; ++Metre)
			{
				Sum += PerMetre[Metre];
				if (Sum >= PoolSize)
				{
					Least = Metre + 1;
				}
			}
		}
		return Least * 100.f;
	}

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
	// 96.3: SignUp raises the card overhead, pumps it and lowers it; its frame 0 is Hold's. 110.1: Cheer2 (claps
	// overhead, fist pump), Photo (both hands on a phone), Dance and Laugh, standing loops as well
	enum class ELoop : uint8 { Wave, Cheer, Clap, Talk, Walk, Hold, Point, FistPump, Bounce, Idle, Peer, SignUp,
		Cheer2, Photo, Dance, Laugh, Count };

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
	// or walk, which belong to pairs, sign holders and pedestrians, and never cheer or cheer2, the reactions
	inline ELoop StandLoop(uint32 Hash)
	{
		struct FWeight { ELoop Loop; uint32 Weight; };
		static constexpr FWeight Weights[] = { { ELoop::Idle, 26 }, { ELoop::Clap, 16 }, { ELoop::Peer, 12 },
			{ ELoop::Wave, 9 }, { ELoop::Photo, 9 }, { ELoop::Point, 8 }, { ELoop::FistPump, 6 }, { ELoop::Bounce, 5 },
			{ ELoop::Laugh, 5 }, { ELoop::Dance, 4 } };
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

	// 110.1: which figure of a set a spectator is, from one draw in 0..PickRange-1. The set lists its Adults first and
	// its children last; an adult takes AdultWeight draws, a child one (12 and 2 figures: 2 of 50 are children). A card
	// is an adult's size, so a child that would hold one is swapped for an adult by Hash, without another draw
	constexpr int32 AdultWeight = 4;
	inline int32 PickRange(int32 Adults, int32 Figures)
	{
		return Adults * AdultWeight + (Figures - Adults);
	}
	inline int32 PickFigure(int32 Draw, int32 Adults, bool bCard, uint32 Hash)
	{
		if (Draw < Adults * AdultWeight)
		{
			return Draw / AdultWeight;
		}
		return bCard ? static_cast<int32>((Hash >> 16) % static_cast<uint32>(Adults)) : Adults + Draw - Adults * AdultWeight;
	}

	// 110.2: keeps doubles apart: a figure that is among the Recent ones (the last RecentCount placed) gives way to an
	// adult that is not, by Hash and without another draw. Two thirds of the others are remembered (7 of 12 adults, 5 of
	// 9 figures, none of 2): with all of them only one figure would ever be left, and the row would repeat one fixed order
	inline int32 RecentCount(int32 Figures)
	{
		return (Figures - 1) * 2 / 3;
	}
	inline int32 UnlikeNeighbours(int32 Pick, int32 Adults, TArrayView<const int32> Recent, uint32 Hash)
	{
		for (int32 i = 0; Recent.Contains(Pick) && i < Adults; ++i)
		{
			const int32 Other = static_cast<int32>((Hash % static_cast<uint32>(Adults) + i) % Adults);
			if (!Recent.Contains(Other))
			{
				return Other;
			}
		}
		return Pick;
	}

	// 96.2: how a figure's baked pose meets its loop. Rest: baked standing (or holding its card). ArmsUp: baked
	// waving or cheering. Listener: the second of a talking pair, who listens while the first one speaks
	enum class EStart : uint8 { Rest, ArmsUp, Listener };

	// 96.2: where in its loop (a share of the loop's length) a figure starts when the pool takes its place, so
	// the baked pose turns into the animated one without a jump; the windows are make_people_models.py's REST,
	// ARMS_UP and LISTEN, which its build checks against the baked poses. A standing loop starts in its rest
	// window at the end (the baked standing pose itself), a waving or cheering one at the middle of its loop,
	// the one frame its baked pose is taken from (110.1: captured motion passes a pose only once; +-0.02 s, the
	// play rates pull neighbours apart), the listener in talk's pause half a loop on. The walk starts on the
	// stride of its baked pose (left leg forward: the fourth of each of the four strides), the card holder
	// where its sway passes zero
	inline float StartPhase(ELoop Loop, EStart Start, uint32 Hash)
	{
		const float Frac = static_cast<float>(Hash & 0xFFFFu) / 65535.f;
		const float Quarter = static_cast<float>((Hash >> 16) & 3u);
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
		case EStart::ArmsUp:   return 0.5f + 0.01f * (Frac - 0.5f);
		case EStart::Listener: return 0.43f + 0.06f * Frac;
		default:               return 0.86f + 0.13f * Frac;
		}
	}

	// 96.4: the loop a figure plays as the rider comes, passes and goes. AheadCm is how far the place lies ahead of
	// the rider along the rider's heading (< 0 once passed). In the window around the pass three of four standing
	// figures break into a louder gesture, half of them clap after it, a third look out for the rider before it;
	// a chest card goes up overhead in the window. The result stays in Base's family (standing, card, walk/talk),
	// so a switch never crosses to a pose of another kind (a card in the hands, a stride).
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
			static constexpr ELoop Race[] = { ELoop::Cheer, ELoop::Cheer2, ELoop::FistPump, ELoop::Bounce,
				ELoop::Wave, ELoop::Cheer2, ELoop::Dance, ELoop::Photo };
			static constexpr ELoop Climb[] = { ELoop::Cheer, ELoop::Cheer2, ELoop::Wave, ELoop::Clap,
				ELoop::FistPump, ELoop::Wave, ELoop::Photo, ELoop::Clap };
			return Hash % 4u == 0u ? Base : (bRaceCourse ? Race : Climb)[(Hash >> 3) % 8u];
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

	// 110.2: spreads the moment the members of a group react, up to 4 m earlier or later, by hash
	inline float ReactJitterCm(uint32 Hash)
	{
		return static_cast<float>((Hash >> 16) & 0xFFu) / 255.f * 800.f - 400.f;
	}

	// 110.2: where (share of its length) a cross-fade enters loop To while From plays at Phase. Out of the middle of
	// a gesture straight into the middle of the next one: entered at frame 0, raised arms would drop to the standing
	// pose and rise again just as the rider arrives. From a calm pose, and for the cards, at the start as authored.
	// Every standing gesture is up from 0.14 to 0.72 of its loop (make_people_models.py, people_mocap.py)
	inline float EnterPhase(ELoop From, ELoop To, float Phase)
	{
		const bool bCalm = From == ELoop::Idle || From == ELoop::Laugh;
		const bool bCard = To == ELoop::Hold || To == ELoop::SignUp;
		return !bCalm && !bCard && Phase >= 0.14f && Phase <= 0.72f ? 0.16f : 0.f;
	}

	// 96.4: how far (deg) a standing figure turns from its base facing towards the rider: the signed angle from
	// BaseYaw to ToRiderYaw, clamped to +-MaxDeg and scaled by Fade (AWLRoad::CrowdWalkFade, 0 at the pool edge),
	// so the twin turns back to its baked heading before the pool hands the place back
	constexpr float WatchMaxDeg = 35.f;
	constexpr float TurnDegPerS = 120.f;
	inline float WatchYaw(float BaseYaw, float ToRiderYaw, float Fade, float MaxDeg = WatchMaxDeg)
	{
		return FMath::Clamp(FRotator::NormalizeAxis(ToRiderYaw - BaseYaw), -MaxDeg, MaxDeg) * Fade;
	}
	// 96.4: Current turned towards Target by at most DegPerS in DeltaSeconds
	inline float Approach(float Current, float Target, float DeltaSeconds, float DegPerS = TurnDegPerS)
	{
		const float Step = DegPerS * DeltaSeconds;
		return Current + FMath::Clamp(Target - Current, -Step, Step);
	}

	// 110.2: how far (deg) neck and head turn on top of the body: with its 35 deg that is 90, along the kerb. Not
	// while taking a picture (the phone is held in front of the captured gaze) and little under the hand that shades
	// the brow. A rider at 36 km/h, 4 m away, sweeps 143 deg/s at the pass
	constexpr float LookDegPerS = 240.f;
	inline float LookMaxDeg(ELoop Loop)
	{
		return Loop == ELoop::Photo ? 0.f : Loop == ELoop::Peer ? 20.f : 55.f;
	}

	// 113.1: the crowd's rhythm along a race course: people per slot against a plain full row. Peaks are stretches of the
	// lap (from, to as fractions; to may pass 1 for one across the start line); between them a third stands, and the
	// numbers fade over Ramp (fraction) beside a peak. More than 1.4 would pull the pool's edge, where the baked poses
	// turn into animated ones, back to the 12 m that 53.2 moved it away from
	constexpr float PeakDensity = 1.4f;
	constexpr float ThinDensity = 1.f / 3.f;
	inline float Density(float Fraction, TConstArrayView<FVector2f> Peaks, float Ramp)
	{
		float Off = 1.f; // to the nearest peak, round the lap
		for (const FVector2f& Peak : Peaks)
		{
			const bool bInside = FMath::Frac(Fraction - Peak.X) <= Peak.Y - Peak.X;
			Off = FMath::Min(Off, bInside ? 0.f : FMath::Min(FMath::Frac(Peak.X - Fraction), FMath::Frac(Fraction - Peak.Y)));
		}
		return FMath::Lerp(PeakDensity, ThinDensity, FMath::Clamp(Off / FMath::Max(Ramp, UE_SMALL_NUMBER), 0.f, 1.f));
	}
	// 120.1: off a race course a slot counts on a climb of at least MinGradePct (0 = none does) or inside a peak
	inline bool ClimbOrPeak(float SlotDensity, float GradePct, float MinGradePct)
	{
		return SlotDensity > PeakDensity - 0.01f || (MinGradePct > 0.f && GradePct >= MinGradePct);
	}
	// Whether the next slot along the road carries a group: below 1 the density thins the slots evenly, above it every
	// slot is taken and the groups grow. Due is the running rest, 0 at the start of the lap
	inline bool TakeSlot(float& Due, float SlotDensity)
	{
		Due += FMath::Min(SlotDensity, 1.f);
		if (Due < 0.999f)
		{
			return false;
		}
		Due -= 1.f;
		return true;
	}

	// 113.1: the finish of a race course, the last 800 m of the lap and the first 300 m behind the line: barriers, more
	// flags, no parked cars
	constexpr float FinishBeforeCm = 80000.f;
	constexpr float FinishAfterCm = 30000.f;
	inline bool InFinish(float DistanceCm, float LapCm)
	{
		return DistanceCm < FinishAfterCm || DistanceCm > LapCm - FinishBeforeCm;
	}

	// 113.3: people who do something of their own (AWLRoad::CrowdScenes): four dance, two clap to it, two take pictures at
	// the kerb. In cm along the road from the middle of the scene and out from the edge of the asphalt; Face is the
	// direction they look in, in the same axes, so (0, -1) looks at the road. The dancers stand behind the outer lane of
	// the sidewalk, where the pedestrians walk
	struct FScenePerson
	{
		FVector2f At;
		FVector2f Face;
		ELoop Loop;
	};
	inline constexpr float SceneStepCm = 2400.f; // the race boards stand on multiples of it, a scene half way between
	inline constexpr float SceneRadiusCm = 420.f; // round SceneMidCm out from the edge, holds everybody
	inline constexpr float SceneMidCm = 260.f;
	inline TConstArrayView<FScenePerson> Scene()
	{
		static const FScenePerson People[] = {
			{ FVector2f(-70.f, 330.f), FVector2f(0.3f, -1.f), ELoop::Dance }, { FVector2f(60.f, 300.f), FVector2f(-0.2f, -1.f), ELoop::Dance },
			{ FVector2f(160.f, 400.f), FVector2f(-0.6f, -0.8f), ELoop::Dance }, { FVector2f(-20.f, 430.f), FVector2f(0.f, -1.f), ELoop::Dance },
			{ FVector2f(-200.f, 360.f), FVector2f(1.f, -0.3f), ELoop::Clap }, { FVector2f(280.f, 310.f), FVector2f(-1.f, -0.2f), ELoop::Clap },
			{ FVector2f(-370.f, 100.f), FVector2f(0.15f, -1.f), ELoop::Photo }, { FVector2f(375.f, 110.f), FVector2f(-0.3f, -1.f), ELoop::Photo } };
		return People;
	}

	// 117.3: the same for the night market of Neon: two pairs in talk, somebody laughing, two at the stall (AddNeon builds it
	// 5.4 m out), one takes a picture of the street
	inline TConstArrayView<FScenePerson> MarketScene()
	{
		static const FScenePerson People[] = {
			{ FVector2f(-170.f, 290.f), FVector2f(1.f, 0.f), ELoop::Talk }, { FVector2f(-80.f, 290.f), FVector2f(-1.f, 0.f), ELoop::Idle },
			{ FVector2f(190.f, 330.f), FVector2f(1.f, 0.f), ELoop::Talk }, { FVector2f(280.f, 330.f), FVector2f(-1.f, 0.f), ELoop::Idle },
			{ FVector2f(75.f, 380.f), FVector2f(-0.5f, 1.f), ELoop::Laugh }, { FVector2f(-20.f, 425.f), FVector2f(0.f, 1.f), ELoop::Idle },
			{ FVector2f(130.f, 455.f), FVector2f(-0.2f, 1.f), ELoop::Idle }, { FVector2f(330.f, 110.f), FVector2f(-0.3f, -1.f), ELoop::Photo } };
		return People;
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
	// one is above 1.66 m), smooth in between while the card goes up. The limits are those of a 1.75 m figure and go
	// with FigureM, the figure's own height (110.1). make_people_models.py's card_lift
	inline float CardLift(float HandsUp, float FigureM = 1.75f)
	{
		return 0.14f * FMath::SmoothStep(1.48f, 1.66f, HandsUp * 1.75f / FigureM);
	}

	// 110.2: whether the phone of the photo loop shows: only while both hands hold it, so it never hangs between two
	// lowered arms. GapCm between the grip joints (people_mocap.py holds them 15 to 16.3 cm apart on every figure and
	// lets them part on the way up and down); HandsUp their middle over the feet (m), at the shoulders or higher
	inline bool PhoneShown(float GapCm, float HandsUp, float FigureM = 1.75f)
	{
		return GapCm < 17.f && HandsUp * 1.75f / FigureM > 1.35f;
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

	// 121.5: where the people of the villages stand: along every section (fractions of the road) a spot every 45 m and side
	// is taken with a chance of 45 %, and on both sides of each square (its place in cm) one is always
	struct FVillageSpot
	{
		float Cm = 0.f;
		float Side = 1.f;
	};

	inline TArray<FVillageSpot> VillageSpots(float LengthCm, TConstArrayView<FVector2D> Sections, TConstArrayView<float> Squares, FRandomStream& Rng)
	{
		constexpr float StepCm = 4500.f;
		TArray<FVillageSpot> Spots;
		for (const float Square : Squares)
		{
			Spots.Add({ Square - 300.f, -1.f });
			Spots.Add({ Square + 300.f, 1.f });
		}
		for (const FVector2D& Section : Sections)
		{
			for (float D = Section.X * LengthCm + 0.5f * StepCm; D < Section.Y * LengthCm; D += StepCm)
			{
				for (const float Side : { -1.f, 1.f })
				{
					const float At = D + Rng.FRandRange(-0.3f, 0.3f) * StepCm; // both numbers drawn for every spot
					if (Rng.FRand() < 0.15f && !Squares.ContainsByPredicate([At](float Square) { return FMath::Abs(At - Square) < 1000.f; }))
					{
						Spots.Add({ At, Side });
					}
				}
			}
		}
		return Spots;
	}
}
