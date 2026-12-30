#pragma once

#include "CoreMinimal.h"
#include "WLBikeContacts.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"

struct FReferenceSkeleton;

// 38.1: the rider's posture as a pure function (Docs/konzept-fahrer.md section 3.4). One pass from the
// reference pose down the hierarchy in bike space (LeanPivot: X forward, Y right, Z up, cm); a driven
// bone is changed where the pass reaches it, its children follow through their local transforms. No
// fixed bone axis: a bone is turned so its child points at the target, as the glTF import swaps axes.
namespace WLPose
{
	struct FRig; // WLPose.h, below: the rig of one rider asset

	// The bones the posture drives, plus the ends their chains aim at
	enum EBone : uint8
	{
		Pelvis, Spine1, Spine2, Spine3, Spine4, Neck, Head,
		UpperL, UpperR, LowerL, LowerR, HandL, HandR,
		ThighL, ThighR, CalfL, CalfR, FootL, FootR, BallL, BallR,
		Count
	};

	// 38.4: torso calibration, every TorsoStep degrees of pitch from 0 to the last step
	constexpr float TorsoStep = 4.f;
	constexpr int32 TorsoSteps = 31;

	// 38.7: the accessories on the helper bones (Docs/konzept-fahrer.md 3.1). A hidden one is written at
	// scale 0, which costs nothing and survives every mesh swap because the pose is written every frame
	// 105.1: the Santa hat hangs on acc_hat with its two tip bones as children, so one scale 0 takes all
	enum EAccessory : uint8 { HelmetRoad, HelmetTT, Glasses, Hat, AccessoryCount };

	// 38.9: the actions of Docs/konzept-fahrer.md 3.10, ids 1-5 as they go over the wire
	enum class EAction : uint8 { None, ThumbUp, Wave, Elbow, Victory, Point };
	constexpr int32 ActionCount = 5;

	// 38.9: the finger pose of an action (concept 3.7: fist, thumb up, index finger, open hand); Auto
	// keeps the grip's own curl
	// 97.2: Bottle wraps a 7.4 cm bottle, looser than the fist
	enum class EFingerPose : uint8 { Auto, Open, Fist, ThumbUp, Point, Bottle };

	// 38.10: the rider's bottle (Docs/konzept-fahrer.md 3.10). It sits in its cage on the down tube and goes
	// into the right hand while drinking; only the cage stays on the bike
	enum class EBottle : uint8 { Holder, Hand };
	constexpr float BottleGrip = 9.f;    // cm from the bottle's base to where the palm holds it
	constexpr float BottleToCap = 10.3f; // cm from that grip to the cap (body 19.3 cm, cap to 21.7 cm)
	// 97.2: cm from ik_grip (the middle of the hand) to the bottle's axis: BOTTLE_R 3.7 plus half the palm
	// ponytail: estimate from make_rider_model.py, check it in a -wlactivity=1 close-up and tune here
	constexpr float BottleOffset = 5.f;
	// 97.2: the torso rolls this far (rad) at the full lean of the drink's reach; negative drops the right shoulder
	constexpr float DrinkRoll = -5.f * UE_PI / 180.f;
	// 97.2: cm the right shoulder moves at the full reach, forward and down in bike space, towards the cage (the
	// clavicle turns, as a real rider drops the shoulder instead of folding the whole trunk)
	// ponytail: one offset for every bike and figure, judged by the lean it saves; per-bike if a cage needs more
	const FVector DrinkShoulder(3.f, 0.f, -8.f);

	// 38.10: the local activities of concept 3.10, 129.5 with the wipe across the face. They stay off the wire: a relay rider never sends them
	enum class EActivity : uint8 { None, Drink, Shake, Wipe };
	constexpr int32 ActivityCount = 3;
	// 38.10, 97.2: the drink's timetable, s: the hand goes to the cage (Reach), closes on the bottle (Grasp),
	// lifts it to the mouth (Lift), drinks, and the same backwards (WLPose.cpp ActivityPose)
	constexpr float ActivityReach = 0.8f;
	constexpr float ActivityGrasp = 0.25f;
	constexpr float ActivityLift = 1.3f;

	// 0 leaves the fingers straight (an open hand), 1 closes them. The named finger of the thumb-up and
	// the pointing hand keeps its joints straight and is aimed or turned by its base instead (WLPose.cpp)
	inline float FingerCurl(EFingerPose Pose)
	{
		return Pose == EFingerPose::Open ? 0.f : 1.f;
	}

	// 38.9: where an action puts one hand (bike space), and the finger pose/torso that goes with it
	struct FActionArm
	{
		FVector Hand = FVector::ZeroVector;
		FVector Pole = FVector::ZeroVector;
		FVector Along = FVector(0.f, 0.f, 1.f);
		FVector In = FVector::ZeroVector;
		bool bUsed = false;
		FVector Palm = FVector::ZeroVector; // 129.2: where the palm goes; zero keeps its offset to the wrist from the bar
	};

	struct FActionPose
	{
		FActionArm Arm[2]; // left, right
		EFingerPose Fingers = EFingerPose::Auto;
		float Upright = 0.f; // 0..1 how far the torso rises towards upright
		float HeadPitch = 0.f; // 129.2: rad, + = chin up
	};

	struct FInput;
	// The targets of one action from the right hand in the bike's default hold (PoseWrist 0); the left arm mirrors the
	// right about the centre line for the two-armed victory. Time drives the wave. 129.2: Shoulder is the right one of the
	// rider sitting up (VictoryShoulder) and Arm the arm's length: the victory stretches the arms from there
	FActionPose ActionPose(EAction Action, const FVector& RightHand, const FVector& RightAlong,
		const FVector& RightIn, float Time, const FVector& Shoulder = FVector(12.f, 18.f, 145.f), float Arm = 55.f);
	// 129.2: puts the action's arms, fingers, torso and head on a riding pose, Weight 0 (the bar) to 1. AWLBike and the
	// tests both call it; two actions cross-fade as Blend(applied old, applied new)
	void ApplyAction(FInput& In, const FActionPose& Action, float Weight);
	constexpr float VictoryPitchDeg = -4.f; // the winner's torso: upright, the chest open
	FVector VictoryShoulder(const FRig& Rig, const FInput& Riding, TArray<FTransform>& Local, TArray<FTransform>& Bike);

	// 38.10: what a drink or a shake needs from the ride: where each hand and shoulder is, the bottle in its
	// cage and the mouth the bottle goes to
	struct FActivityInput
	{
		FVector Palm[2] = {};  // the palm of each hand on the bar
		FVector Shoulder[2] = {}; // the shake hangs from these
		FVector Grip = FVector::ZeroVector; // the bottle's axis where the palm takes it in the cage (97.2: the
		                                    // palm itself sits BottleOffset to the right of it)
		FVector BottleAxis = FVector(0.f, 0.f, 1.f); // base to cap in the cage
		FVector Mouth = FVector::ZeroVector; // MouthPoint with this frame's ActivityHead
		float Reach = 62.f; // the arm's length, cm (the shake hangs 80 % of it)
		bool bShakeOther = false; // the second arm shakes after the first
		float ShakeSwitch = 0.f;  // s, the middle of the regrip: the first arm is back on the bar half a
		                          // ShakeRegrip before it, the second leaves half a ShakeRegrip after it
	};

	struct FActivityPose
	{
		FActionArm Arm[2];
		float Weight[2] = {}; // 0 keeps the hand on the bar (the shake's handover)
		float FingerWeight[2] = {}; // how far the fingers take the pose's curl (the fist closes on the bottle)
		EFingerPose Fingers[2] = { EFingerPose::Auto, EFingerPose::Auto };
		float Lean = 0.f; // 0..1 of the lean the reach needs
		uint8 Bottle = uint8(EBottle::Holder);
		FVector BottleAxis = FVector(0.f, 0.f, 1.f);
		float HeadPitch = 0.f; // 97.2: rad, + = chin up (ActivityHead)
	};

	// The pose of one activity at Time seconds of a run that lasts Duration. Only the arms, the fingers, the
	// lean and the bottle move; everything else stays as the ride has it
	FActivityPose ActivityPose(EActivity Activity, float Time, float Duration, const FActivityInput& In);
	// How far the torso is leaning for the reach at Time (0 = upright, the bar; 1 = fully bent to the cage)
	float ActivityLean(EActivity Activity, float Time, float Duration);
	// 97.2: how far the head tilts at Time (rad, + = chin up): a glance down at the cage, back while drinking
	float ActivityHead(EActivity Activity, float Time, float Duration);
	// 38.10: may an activity start by itself (concept 3.10): seated, rolling, not tucked or stopped, not on the last
	// kilometre of a race. 129.2: from 6 km/h, so a rider also drinks on a long climb; not above 45, not leaning into a
	// bend and not above 1.2 times threshold. Aero does not count any more: the hands go to the free-hand hold first
	inline bool ActivityAllowed(bool bSeated, bool bTuck, bool bStop, float SpeedKmh, float LeanDeg,
		float Watts, float FtpW, bool bRace, float RaceRemainingM)
	{
		return bSeated && !bTuck && !bStop && SpeedKmh >= 6.f && SpeedKmh <= 45.f && FMath::Abs(LeanDeg) < 5.f
			&& Watts < 1.2f * FMath::Max(FtpW, 1.f) && !(bRace && RaceRemainingM < 1000.f);
	}
	// 129.2: the hold for riding with one hand: the tops beside the stem, the base bar, the flat bar's only one
	inline int32 FreeHandPose(WLBikeContacts::EGripPose Kind) { return Kind == WLBikeContacts::EGripPose::Hood ? 1 : 0; }
	// 97.2: the palm's normal on a bottle along Axis: pointing left into it (the right hand), -Y without its part
	// along the axis. In the cage (Level 0) it is turned about the axis DrinkGripTilt downwards, the palm on the
	// bottle's upper right face, so the fingers wrap over the bottle instead of down into the down tube; it
	// comes level (1) while the bottle slides out of the cage (WLPose.cpp ActivityPose). 97.5: at the mouth
	// (Under 1) it turns DrinkUnderTilt the other way, the palm under the bottle's right side and the elbow low:
	// level beside it, the hand stood at eye height in front of the face
	constexpr float DrinkGripTilt = 20.f * UE_PI / 180.f;
	constexpr float DrinkUnderTilt = 35.f * UE_PI / 180.f;
	inline FVector DrinkIn(const FVector& Axis, float Level, float Under = 0.f)
	{
		const FVector A = Axis.GetSafeNormal();
		const FVector In = (FVector(0.f, -1.f, 0.f) + A * A.Y).GetSafeNormal();
		FVector Down = FVector::CrossProduct(A, In);
		Down = Down.Z > 0.f ? -Down : Down;
		const float Tilt = DrinkGripTilt * (1.f - FMath::Clamp(Level, 0.f, 1.f)) - DrinkUnderTilt * FMath::Clamp(Under, 0.f, 1.f);
		return In * FMath::Cos(Tilt) + Down * FMath::Sin(Tilt);
	}
	// 97.2: where the palm holds a bottle whose axis passes AxisPoint along Axis: BottleOffset off it against
	// DrinkIn
	inline FVector DrinkPalm(const FVector& AxisPoint, const FVector& Axis, float Level, float Under = 0.f)
	{
		return AxisPoint - DrinkIn(Axis, Level, Under) * BottleOffset;
	}
	// Where the bottle's cap goes: the mouth, about 9 cm ahead of the head bone; 97.2: it follows the head's
	// tilt (FInput::HeadPitch)
	FVector MouthPoint(const FRig& Rig, TArrayView<const FTransform> Bike, float HeadPitch = 0.f);
	// How far the torso has to pitch forward for the right shoulder to reach Grip (rad, 0 if it already can).
	// The arm's reach is 95 % of its length, as Wattlands.Pose.Continuity measures it
	float LeanFor(const FRig& Rig, TArrayView<const FTransform> Bike, const FVector& Grip);

	// 38.7: which accessories a bike shows. The time trial bike carries the time trial helmet and its visor,
	// which takes the place of the glasses; every other bike the road helmet and the glasses. Takes the TCHAR*
	// of WLBikeContacts::FBike::Model, so the per-frame call allocates nothing.
	// 105.1: with the Santa hat both helmets go; on the time trial bike the visor leaves with its helmet, so
	// the normal glasses come back
	inline uint8 HiddenAccessoriesForModel(const TCHAR* Model, bool bSantaHat = false)
	{
		const bool bTimeTrial = Model && FCString::Strcmp(Model, TEXT("bike_tt")) == 0;
		uint8 Hidden = bTimeTrial
			? uint8(1 << HelmetRoad) | uint8(1 << Glasses) : uint8(1 << HelmetTT);
		if (!bSantaHat)
		{
			return Hidden | uint8(1 << Hat);
		}
		Hidden |= uint8(1 << HelmetRoad) | uint8(1 << HelmetTT);
		Hidden &= uint8(~(1 << Glasses));
		return Hidden;
	}

	// 38.12: the ponytail hangs out of the road helmet's rim; the time trial helmet tucks it in, so it goes
	// with the accessories that bike hides. One place for the rule, so a test can ask it without a bike.
	// 105.1: the Santa hat does not tuck it in, so the tail still shows under it
	inline bool ShowsPonytail(uint8 Hairstyle, uint8 HiddenAccessories, bool bSantaHat = false)
	{
		return Hairstyle == 1 && (bSantaHat || !(HiddenAccessories & (1 << HelmetRoad)));
	}

	// 105.1: true from 22 to 31 December (local date). A pure rule, so a test can ask it without a clock
	inline bool SantaHatDay(int32 Month, int32 Day)
	{
		return Month == 12 && Day >= 22 && Day <= 31;
	}

	// 105.1: whether riders wear the Santa hat today; -wlxmas=0/1 forces it off/on for screenshots and check
	// runs. Parsed once, like WLSeason::DevMode
	inline bool SantaHat()
	{
		static bool bParsed = false;
		static int32 Dev = -1;
		if (!bParsed)
		{
			bParsed = true;
			if (!FParse::Value(FCommandLine::Get(), TEXT("wlxmas="), Dev))
			{
				Dev = -1;
			}
		}
		if (Dev >= 0)
		{
			return Dev != 0;
		}
		const FDateTime Now = FDateTime::Now();
		return SantaHatDay(Now.GetMonth(), Now.GetDay());
	}

	// Per asset: reference pose, hierarchy and where the driven bones sit
	struct FRig
	{
		TArray<FTransform> RefLocal;
		TArray<int32> Parent;
		TArray<int8> Driven;  // EBone per bone index, -1 for bones that only follow
		int32 Bones[Count];   // bone index per EBone
		int32 SitBone = INDEX_NONE; // 38.4: ik_sit under the pelvis, the sit bones
		int32 ClavicleR = INDEX_NONE; // 97.2: the parent of upperarm_r if it is not spine_04 (FInput::ShoulderDrop)
		// 38.5: ik_grip under the hand (the palm) with its offset from the hand's origin, and two directions
		// in the hand's own frame: to the knuckles and out of the palm.
		// The imported skeleton has no fixed bone axis, so the pose never assumes one
		int32 GripBone[2] = { INDEX_NONE, INDEX_NONE };
		FVector GripOffset[2] = {};
		FVector AimLocal[2] = {}, PalmLocal[2] = {};
		int32 Finger[2][5][3] = {}; // filled with INDEX_NONE in MakeRig
		FVector FingerAim[2][5][3] = {}; // each joint's direction in its own frame
		// 54.6: how far each finger already bends into the palm in the rest pose, in degrees from the hand's
		// aim line (wrist to middle knuckle; the base mesh's relaxed hand: 49-55 degrees at the knuckle). The
		// grip's curl counts from that line, so the first joint takes this off
		float FingerRestBend[2][5] = {};
		int32 Accessory[AccessoryCount] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE }; // 38.7, optional
		int32 BottleBone = INDEX_NONE; // 38.10: acc_bottle under the pelvis, optional
		FTransform BottleRest = FTransform::Identity; // its rest transform in bike space
		int32 Ponytail[2] = { INDEX_NONE, INDEX_NONE }; // 38.12: ponytail_01/02 under the head, optional
		// 105.1: hat_tip_01/02 under acc_hat, the two bones the wind moves; optional like the accessories
		int32 Hat[2] = { INDEX_NONE, INDEX_NONE };
		// 38.12: each tail bone's rest transform relative to the spine bone its third of the strip lies over
		// (spine_04 for the top third, spine_03 for the rest). The back is skinned to those same bones, so the
		// tail keeps the distance to the jersey that it has in the reference pose, however far the torso leans
		FTransform PonytailCarry[2] = { FTransform::Identity, FTransform::Identity };
		// 129.4: the helper bones at hip, knee and shoulder (make_rider_model.py add_helpers), optional. Each turns by half
		// of what its bone does, so a joint that bends far keeps its thickness
		struct FHalf { int32 Bone = INDEX_NONE; int32 Of = INDEX_NONE; };
		TArray<FHalf> Halves;
		float TorsoAt[TorsoSteps] = {}; // 38.4: torso angle (TorsoDeg) at each step of pitch
		bool bValid = false;

		int32 Num() const { return RefLocal.Num(); }
	};

	// 38.10: the right arm as the activity poses measure it — shoulder to wrist, cm. The rest translations
	// of lowerarm_r and hand_r are the upper arm and the forearm; the clavicle-to-shoulder gap is not part
	// of the arm itself and stays out
	inline float ArmLength(const FRig& Rig)
	{
		return Rig.RefLocal[Rig.Bones[LowerR]].GetTranslation().Size()
			+ Rig.RefLocal[Rig.Bones[HandR]].GetTranslation().Size();
	}

	// Missing bones or chains that are not direct parent and child leave the rig invalid
	FRig MakeRig(TArrayView<const FName> Names, TArrayView<const int32> Parents, TArrayView<const FTransform> RefLocal);
	FRig MakeRig(const FReferenceSkeleton& Skeleton);

	struct FInput
	{
		FTransform MeshToBike;  // the mesh component relative to LeanPivot
		FVector Hip = FVector::ZeroVector; // pelvis
		FVector Sit = FVector::ZeroVector; // 38.4: where ik_sit goes; SitAlpha blends from Hip to it
		float SitAlpha = 0.f;
		float TorsoPitch = 0.f; // rad forward from upright, spread over pelvis and spine; head looks forward again
		float TorsoRoll = 0.f;  // rad sideways, spread the same way
		float HeadPitch = 0.f;  // 97.2: rad, + = chin up, on top of the counter-turn; split over neck and head
		float HeadYaw = 0.f;    // 129.2: rad, + = to the right, split the same way
		float HeadRoll = 0.f;   // 129.2: rad, the sign of TorsoRoll: positive tips the head to the left
		float ShoulderDrop = 0.f; // 97.2: 0..1 of DrinkShoulder (turns clavicle_r)
		FVector Hand[2] = {}, ArmPole[2] = {};   // left, right
		FVector Ankle[2] = {}, KneePole[2] = {}, Ball[2] = {};
		// 128.1: a planted foot takes this rotation (bike space): aiming ankle to ball leaves the roll of the sole open
		FQuat FootRot[2] = { FQuat::Identity, FQuat::Identity };
		float FootFlat[2] = {}; // how far it does
		// 38.5: the grip frame under each palm: the grip point itself, where the knuckles point and the palm
		// normal (the fingers curl towards it). The frame stays while the hand gestures (WLBike.cpp).
		FVector Grip[2] = {}, GripAlong[2] = {}, GripIn[2] = {};
		float GripWeight[2] = {}; // how far the hand takes that frame
		float FingerWeight[2] = {}; // how far the fingers close; for an action's own pose, how far it has come
		EFingerPose Fingers[2] = { EFingerPose::Auto, EFingerPose::Auto }; // 38.9: an action's own finger pose
		// 97.3 review: the hold's finger angles in degrees (finger thumb to little, joint), its row plus the bar's
		// FGrip::WrapDeg. Numbers, not the hold's kind, so Blend glides them from one hold to the next
		// 129.3: per hand, as the two change their hold one after the other
		float GripCurl[2][5][3] = {};
		// 97.7: 1 aims the thumb behind the time trial extension's steep end, under the shifter, instead of over
		// the bar's top (Solve); a number so Blend glides it, like GripCurl
		float ThumbRound[2] = {};
		bool bGrip = false; // the rig has ik_grip and fingers; otherwise the hand only follows the wrist
		uint8 HiddenAccessories = 0; // 38.7: bits of EAccessory that go to scale 0 (HiddenAccessoriesForModel)
		// 38.10: where the bottle is and how it lies. EBottle::Hand puts it in the right palm (In.Grip[1])
		uint8 Bottle = uint8(EBottle::Holder);
		FVector BottleBase = FVector::ZeroVector; // EBottle::Holder: the bottom of the cage
		FVector BottleAxis = FVector(0.f, 0.f, 1.f); // base to cap
		// 38.12: the ponytail. Without bPonytail it collapses into its bone (short hair, or tucked under
		// the time trial helmet); Tip is where the end of the tail points in bike space, zero keeps the
		// reference pose. The ride's spring supplies it, so the pose stays a pure function
		bool bPonytail = false;
		FVector PonytailTip = FVector::ZeroVector;
		// 105.1: the Santa hat (acc_hat and its two tip bones). The accessory bit shows or hides it; the three
		// angles (rad) are the ride's wind, so the pose stays a pure function
		float HatBack = 0.f; // laid back by the speed
		float HatFlap = 0.f; // side to side
		float HatLift = 0.f; // up and down
	};

	// 38.2: timing of an action: faded in, held, faded out (the victory moves both arms)
	struct FGestureClock
	{
		static constexpr float Fade = 0.8f; // s; the victory hand travels 104 cm, under 3 cm per 60 Hz frame
		static constexpr float VictoryFade = 1.2f; // 129.2: stretched arms travel further
		static constexpr float CrossSeconds = 1.f; // 129.2: from one gesture into the next
		float Time = 0.f; // s since the start, drives the wave
		float Left = 0.f; // s until it is retracted
		float FadeTime = Fade;

		// A gesture runs 3 s, the victory 3.8; one that replaces another skips the fade-in (AWLBike cross-fades the two)
		void Start(bool bReplaces, bool bVictory = false)
		{
			FadeTime = bVictory ? VictoryFade : Fade;
			Time = bReplaces ? FadeTime : 0.f;
			Left = bVictory ? 3.8f : 3.f;
		}
		// A relay rider holds it while the relay shows one (a little longer than the fade, the next frame tops it up),
		// then it fades out
		void Follow(bool bShown) { Left = bShown ? FMath::Max(Left, FadeTime + 0.2f) : FMath::Min(Left, FadeTime); }
		// False once it is over; bHold keeps it running (screenshots)
		bool Tick(float Dt, bool bHold) { Time += Dt; Left = bHold ? 3.f : Left - Dt; return Left > 0.f; }
		// 129.2: eased at both ends (half linear, half smooth: 1.25 times the mean speed at the peak)
		float Blend() const { return Ease(FMath::Min(Time, Left) / FadeTime); }
		static float Ease(float X) { X = FMath::Clamp(X, 0.f, 1.f); return 0.5f * X + 0.5f * X * X * (3.f - 2.f * X); }
	};

	// 129.2: a glance to the side now and then, sometimes back over the shoulder, on the rider's own seeded plan
	struct FLookClock
	{
		float Left = 0.f;  // s until the next glance, or until this one is over
		float YawDeg = 0.f; // where this glance goes, 0 between two
		bool bSeeded = false;
		FRandomStream Rng;

		void Seed(int32 Seed) { Rng.Initialize(Seed); Left = Rng.FRandRange(4.f, 20.f); YawDeg = 0.f; bSeeded = true; }
		// The yaw the head should turn to; the caller smooths it
		float Tick(float DeltaSeconds, bool bAllowed)
		{
			if (!bAllowed)
			{
				YawDeg = 0.f;
				return 0.f;
			}
			Left -= DeltaSeconds;
			if (Left <= 0.f)
			{
				const bool bGlance = YawDeg == 0.f;
				YawDeg = !bGlance ? 0.f : (Rng.FRand() < 0.5f ? -1.f : 1.f) * (Rng.FRand() < 0.25f ? 62.f : Rng.FRandRange(22.f, 42.f));
				Left = bGlance ? Rng.FRandRange(0.8f, 1.6f) : Rng.FRandRange(10.f, 32.f);
			}
			return YawDeg;
		}
	};

	// 129.5: who coasts for long gets out of the saddle for a few seconds and stretches the legs, by the rider's own plan
	struct FStretchClock
	{
		float Wait = 40.f, Left = 40.f; // s of coasting on end until the next one, or until this one is over
		bool bOn = false;

		bool Tick(float DeltaSeconds, bool bCoasts, FRandomStream& Rng)
		{
			if (!bCoasts)
			{
				if (bOn || Left != Wait)
				{
					Left = Wait = Rng.FRandRange(40.f, 100.f); // pushing in between starts it over
				}
				return bOn = false;
			}
			Left -= DeltaSeconds;
			if (Left <= 0.f)
			{
				bOn = !bOn;
				Left = Wait = bOn ? Rng.FRandRange(3.f, 5.f) : Rng.FRandRange(40.f, 100.f);
			}
			return bOn;
		}
	};

	// 38.6: the hand position over time (Docs/konzept-fahrer.md 3.8) as a small state machine, so the
	// schedule can be ticked without an actor. Rule < 0 means no rule: the rider's habit decides. A change
	// of target waits Dwell seconds, a manual choice (key L) holds ChoiceSeconds against everything but bNow
	struct FGripClock
	{
		static constexpr float DwellSeconds = 1.5f;
		static constexpr float ChoiceSeconds = 180.f;
		static constexpr float BlendSeconds = 0.9f; // 129.3: one hand after the other (ChangeHold), 0.65 s each

		int32 Pose = 0;    // what the rider holds now
		int32 From = 0;    // the hold a change blends from
		float Blend = 1.f; // 0 .. 1 progress of the change
		bool bLeftFirst = false; // 129.3: which hand goes first; a change that turns round goes back the way it came
		int32 Habit = 0;   // the rider's own hold, re-rolled every GripInterval seconds
		float HabitLeft = 0.f;
		float ChoiceLeft = 0.f; // seconds the key's choice still wins
		float Dwell = 0.f;      // seconds the target has stayed different, for one and the same target
		int32 DwellTarget = -1;
		bool bSeeded = false;
		// 129.3: a drink or the brakes borrow the hands; afterwards a hold the key had chosen comes back
		bool bLent = false;
		int32 LentFrom = 0;
		float LentChoice = 0.f;
		FRandomStream Rng;

		void Seed(int32 Seed, int32 Count);
		void Lend(bool bNow); // each frame, before Tick
		// bNow: the rule wins over the key's choice and without the dwell (the time trial bar before a stop). A third hold
		// still waits until the hands have landed
		void Tick(float DeltaSeconds, int32 Rule, int32 Count, bool bNow = false);
		void GoTo(int32 Target);
		float HabitSeconds(); // 129.2: how long the habit just drawn lasts
		void Choose(int32 Count); // the key: one hold further, held for ChoiceSeconds; while the hands are lent it counts from then on
	};

	// 38.10: the random plan of the local activities (concept 3.10): a drink every 4-8 minutes for 6.5-9 s, a
	// shake every 5-10 minutes for 3-4 s per arm, the second arm (if any) after a regrip (97.1), and
	// the glove across the face every 2.5-7 minutes. The rider's seed decides the times, so the plan is local and the relay never sees it
	struct FActivityClock
	{
		static constexpr float DrinkMin = 6.5f, DrinkMax = 9.f;   // s; 97.2: 1.8-4.3 s of it at the mouth
		static constexpr float ShakeMin = 3.f, ShakeMax = 4.f;    // s
		static constexpr float DrinkEveryMin = 240.f, DrinkEveryMax = 480.f; // s between two drinks
		static constexpr float ShakeEveryMin = 300.f, ShakeEveryMax = 600.f; // s between two shakes
		static constexpr float Fade = 1.f; // s the hand takes to leave or take the bar (the shake's arm is a
		                                   // metre of travel, and 3 cm per 60 Hz frame is the limit)
		static constexpr float ShakeRegrip = 0.3f; // 97.1: s both hands hold the bar between the two arms of a shake

		EActivity Activity = EActivity::None;
		float Time = 0.f;     // s since the activity started
		float Duration = 0.f; // s the activity lasts
		bool bShakeOther = false; // the second arm shakes after the first, 3-4 s of its own
		float ShakeSwitch = 0.f;  // s, the middle of the regrip between the two arms
		static constexpr float WipeSeconds = 3.f, WipeEveryMin = 150.f, WipeEveryMax = 420.f; // 129.5: the glove across the face
		float DrinkLeft = 0.f, ShakeLeft = 0.f, WipeLeft = 0.f; // s until the next one by itself
		bool bSeeded = false;
		FRandomStream Rng;

		void Seed(int32 Seed);
		// One frame: runs what is on, and starts a drink or a shake when its time has come and the ride
		// allows it. A key start goes through Start
		// 129.2: due and not yet bReady (the hands still go to the free-hand hold) waits
		void Tick(float DeltaSeconds, bool bAllowed, bool bReady = true);
		void Start(EActivity New);
		bool Running() const { return Activity != EActivity::None; }
		bool Due() const { return bSeeded && !Running() && (DrinkLeft <= 0.f || ShakeLeft <= 0.f || WipeLeft <= 0.f); }
	};

	// 129.5: the arms of a drink, a shake or a wipe on top of the riding pose
	void ApplyActivity(FInput& In, const FActivityPose& Act);

	// Writes the full local pose (OutLocal) and every bone in bike space (OutBike). An input that ends in
	// NaN gives the reference pose and false.
	bool Solve(const FRig& Rig, const FInput& In, TArray<FTransform>& OutLocal, TArray<FTransform>& OutBike);
	// 97.2: the drink's full lean (rad) from the seated pose: enough for the wrist's target at the cage (the palm
	// on the bottle, DrinkPalm, plus the seated wrist's offset to its palm) to lie within LeanFor's reach. The
	// lean bends the spine over several bones and the roll (DrinkRoll) moves the shoulder out, so one LeanFor
	// falls short on a deep reach: it is re-measured from the leaned pose until it settles. Solves into
	// Local/Bike; 0 if the seated pose does not solve
	float DrinkLean(const FRig& Rig, const FInput& Seated, const FVector& Grip, const FVector& BottleAxis,
		TArray<FTransform>& Local, TArray<FTransform>& Bike);

	// 38.12: where the ponytail would end if it kept the line the spine carries it on, plus Offset (the
	// ride's wind and swing, cm). Built from the spine bones alone, so it never reads back the turn the last
	// solve made — a tip built on the solved tail would feed its own rotation into the next one and creep
	// towards horizontal every frame. Zero when the rig has no tail
	FVector CarriedTailTip(const FRig& Rig, TArrayView<const FTransform> Bike, const FVector& Offset);

	// 38.4: the line from the middle of the hip joints to the middle of the shoulder joints, in degrees above
	// horizontal (90 upright), as the research measures it
	float TorsoDeg(const FRig& Rig, TArrayView<const FTransform> Bike);
	// The pitch (rad) that gives this torso angle on this figure; the spine curves differently per figure
	float PitchFor(const FRig& Rig, float TorsoDeg);

	// 38.4: pedal axle of the left (0) or right (1) crank
	FVector PedalAxle(float CrankAngle, int32 Side);
	// 45.2: how old a render may be for a rider to still count as visible. WasRecentlyRendered grants one frame
	// itself; a GPU-bound renderer trails the game thread by more, and at 2.4 fps the rider in view counted as
	// off screen — its legs froze while the cranks, set before, kept turning
	float RecentTolerance(float DeltaSeconds);
	// Seated on a bike (WLBikeContacts): sit bones on the saddle, torso at the bike's angle, hands at its grips,
	// balls of the feet on the pedals beside the crank arms. Riding adds tuck, standing and stopping, the game gestures.
	// SteerDeg turns the bar about its pivot (WLBikeContacts::SteerPivot), the grips turn with it.
	// 38.6: Pose picks the hand position: 0 is the default (hoods, flat grip or base bar), 1..Bike.NumExtra
	// the tops, drops or aero position in Bike.Extra.
	FInput Seated(const FRig& Rig, const WLBikeContacts::FBike& Bike, float CrankAngle, float SteerDeg = 0.f,
		int32 Pose = 0);
	// 38.6: how many hand positions a bike has (default plus extra)
	inline int32 PoseCount(const WLBikeContacts::FBike& Bike) { return 1 + Bike.NumExtra; }
	// The wrist target and grip index of a pose, 0 = the default
	FVector PoseWrist(const WLBikeContacts::FBike& Bike, int32 Pose, bool bRight = true);
	uint8 PoseGrip(const WLBikeContacts::FBike& Bike, int32 Pose);
	// 38.6: the torso angle a hand position rides at (the bike's own when the hold brings none)
	float PoseTorsoDeg(const WLBikeContacts::FBike& Bike, int32 Pose);
	// 38.6: halfway between two hand positions: the torso and both arms glide, so the hands do not jump
	// from one grip to the next (AWLBike::UpdatePose). Alpha 0 is From, 1 is To
	FInput Blend(const FInput& From, const FInput& To, float Alpha);
	// 129.3: a change of hold: the first hand lifts off the bar in an arc with open fingers and closes on the new grip,
	// the other follows a quarter of a second later; the body glides. Progress 0..1 is FGripClock::Blend
	FInput ChangeHold(const FInput& From, const FInput& To, float Progress, bool bLeftFirst = false);
	// 38.8: stopped, the rider stands astride the bike (Docs/konzept-fahrer.md, stop sequence): the pelvis
	// forward off the saddle over the top tube, the stand foot beside the bottom bracket on the road, the
	// other foot on the pedal. StandSide 0 is left, 1 right; the crank rolls from StopCrankAngle to
	// WaitCrankAngle and the clipped foot follows it, so the pose reads the crank every frame
	FInput Stopped(const FRig& Rig, const WLBikeContacts::FBike& Bike, int32 StandSide, float CrankAngle,
		float SteerDeg = 0.f, int32 Pose = 0);
	// 128.1: what the ride adds to a hold: how far the rider is up from the saddle, tucked, working and stopped
	struct FPosture
	{
		float Stand = 0.f, Tuck = 0.f, Effort = 0.f, Stop = 0.f; // 0..1
		float TorsoDeg = 0.f; // a bot's own posture streak
		int32 StandSide = 0;  // the foot that goes down: 0 left, 1 right
		// 129.2: life. Breath 0..1 is breathed in .. out, deeper with Effort; Shift -1..1 the weight on the saddle while
		// coasting; the head turns as in FInput
		float Breath = 0.f, Shift = 0.f, HeadYaw = 0.f, HeadRoll = 0.f;
		float Brake = 0.f;      // 129.3: 0..1 index and middle finger on the brake lever
		float PushBackCm = 0.f; // 129.3: setting off, the foot on the road stays behind while the bike rolls away
	};
	// 129.3: Stop is the progress of a sequence, not one blend: first the hips come off the saddle, then the foot leaves
	// the pedal and goes out and down while the bike tips towards it. Setting off is the same backwards. AWLBike tips the
	// bike by StopLeanPhase
	inline float StopPhase(float Stop, float From, float To) { return FMath::SmoothStep(From, To, Stop); }
	inline float StopLeanPhase(float Stop) { return StopPhase(Stop, 0.3f, 1.f); }
	constexpr float StopReady = 0.25f; // so far with both feet on the pedals: a stop that is only expected waits here
	// 129.3: what a rider makes of the way the bike slows down: fingers on the levers, the stop seen coming, foot down, and
	// setting off again. AWLBike feeds it, the pose reads it
	struct FStopClock
	{
		struct FRide
		{
			float SpeedMps = 0.f, LeanDeg = 0.f, GradePercent = 0.f;
			bool bNoPush = false;   // no watts, no cadence
			bool bBrakeKey = false;
			bool bForBend = false;  // the speed limit of a bend does the braking
			bool bRemote = false;   // the speed comes in steps from the relay
			bool bPinned = false;   // -wlcrank holds the crank for a still
		};
		float Stop = 0.f;     // 0 riding ... 1 standing over the bike with a foot on the road
		float Brake = 0.f;    // 0..1 the fingers on the levers
		float TravelCm = 0.f; // rolled since the start while a foot is still off its pedal
		float SlowingMps2 = 0.f, LastSpeedMps = 0.f;
		bool bStopped = false, bAhead = false; // standing; the stop is about 1.3 s away

		void Tick(float DeltaSeconds, const FRide& Ride, int32 StandSide, float& CrankAngle);
		// The hold for who brakes or stands: where the levers are, -1 without. From the drops only a stop brings the hands up
		int32 Hold(WLBikeContacts::EGripPose Kind, const FGripClock& Grip) const;
	};
	// 129.3: the ankle works through the turn: the heel drops as the leg pushes, the toes point down on the way up.
	// Degrees the foot and the pedal tip toes down
	inline float FootTiltDeg(float CrankAngle, int32 Side)
	{
		return 12.f * FMath::Cos(CrankAngle + Side * UE_PI - FMath::DegreesToRadians(200.f));
	}
	// 128.1: the whole riding pose of one hold, before gestures and activities. AWLBike and the contact test
	// (Wattlands.Pose.Contact) both call it, so the test measures what the game shows
	FInput Riding(const FRig& Rig, const WLBikeContacts::FBike& Bike, float CrankAngle, float SteerDeg, int32 Pose,
		const FPosture& Posture);
	// 38.8: the crank of the stop: the stand pedal at 6 o'clock, then a sixth of a turn forward (the pedalling
	// direction) so the clipped pedal waits at 2 o'clock for the start
	inline float StopCrankAngle(int32 StandSide) { return -UE_HALF_PI - StandSide * UE_PI; }
	inline float WaitCrankAngle(int32 StandSide) { return StopCrankAngle(StandSide) - UE_PI / 3.f; }
	// 129.2: where the cranks rest while the rider coasts: level, whichever foot is nearer the front, or in a bend with
	// the inner pedal up (LeanDeg > 0 is a right bend)
	inline float CoastCrankAngle(float CrankAngle, float LeanDeg, bool bBend)
	{
		return bBend ? (LeanDeg > 0.f ? -UE_HALF_PI : UE_HALF_PI)
			: FMath::Abs(FMath::FindDeltaAngleRadians(CrankAngle, 0.f)) <= UE_HALF_PI ? 0.f : UE_PI;
	}
	// Which kind of bar a bike has: the default grip tells it (hoods = drop bar, aero end = time trial, flat)
	inline WLBikeContacts::EGripPose GripKind(const WLBikeContacts::FBike& Bike) { return WLBikeContacts::Grips[Bike.Grip].Pose; }
	// 38.6: the hand position the ride asks for right now (Docs/konzept-fahrer.md 3.8): -1 = free, the rider's
	// own habit decides; otherwise the pose index in Bike.Extra (tops or drops on a climb, aero on the extensions)
	int32 GripRule(WLBikeContacts::EGripPose Kind, float SpeedKmh, float GradePercent, float Watts, float FtpW, bool bStanding);
	// The next pose when the rider cycles the grip by hand (L); a bike with one hand position keeps it
	inline int32 GripNext(int32 Pose, int32 Count) { return Count <= 1 ? 0 : (Pose + 1) % Count; }
	// 38.6: seconds until the rider's habit changes by itself, 3 to 10 minutes from a value in [0, 1)
	float GripInterval(float Random01);
	// The figure's mesh in bike space: Blender's +Y forward is -Y in Unreal, a yaw of 90 turns it forward
	inline FTransform MeshToBike() { return FTransform(FRotator(0.f, 90.f, 0.f)); }
}
