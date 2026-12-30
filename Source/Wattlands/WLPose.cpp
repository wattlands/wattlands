#include "WLPose.h"
#include "WLPhysics.h"
#include "ReferenceSkeleton.h"
#include "TwoBoneIK.h"

namespace WLPose
{
	namespace
	{
		const TCHAR* BoneNames[Count] = { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"),
			TEXT("neck_01"), TEXT("head"), TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r"),
			TEXT("hand_l"), TEXT("hand_r"), TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"),
			TEXT("foot_l"), TEXT("foot_r"), TEXT("ball_l"), TEXT("ball_r") };

		// Share of the torso lean per bone from the pelvis up
		constexpr float SpineWeight[5] = { 0.3f, 0.2f, 0.2f, 0.15f, 0.15f };
		constexpr float HeadCounter = 0.4f; // neck and head each turn back this share of the lean
		// How far out the elbow points in the seated hold (sideways offset of the arm's IK pole from the
		// hand). 25 cm spread them wide seen from behind; 16 keeps them nearer the body
		constexpr float ElbowOutCm = 16.f;

		// The bone each driven bone aims along; the IK chains need these to be direct children
		constexpr EBone Child[][2] = { { UpperL, LowerL }, { UpperR, LowerR }, { LowerL, HandL }, { LowerR, HandR },
			{ ThighL, CalfL }, { ThighR, CalfR }, { CalfL, FootL }, { CalfR, FootR }, { FootL, BallL }, { FootR, BallR } };

		const TCHAR* FingerNames[5] = { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };

		// 38.5: finger angles in degrees per grip (WLBikeContacts::EGripPose), finger (thumb to little) and joint.
		// From the hand table of the concept: on the hoods index and middle rest on the brake lever, a straight
		// grip closes the fist over its lever; 89.1: the time trial hands close round the bullhorn ends like the flat grip. The thumb's first
		// joint is aimed at the bar in Solve (38.6), so its entry here only covers the two joints after it.
		// 97.3: the bar rows wrap the fingers round the real bars: Wattlands.Pose.Fit measures every finger on every
		// bike's bar under its own knuckle (WLBikeContacts FGrip::Fingers) and the old rows left them 1.5-3 cm off
		// it; a bar the row does not fit adds FGrip::WrapDeg. 128.2: the little finger is 4 cm shorter than the middle one and
		// reaches less far round, so it closes by up to 75 degrees less than the ring finger; Solve turns it in beside that one
		// first. ponytail: one row per hold for both figures, every finger in the one plane square to the knuckle line; the
		// upgrade is aiming each phalanx tangent to the bar's outline at its own station. 97.5: the aero row follows the hand down the extension's bend, behind the
		// shift paddle (ring 100 at the knuckle). 97.7: there the thumb's two outer joints bend
		// the other way (negative): its first bone passes behind the steep end, and bent like the others they stood
		// 2 cm off the bar into the air; bent forward they hook round the bar's inner side under the shifter
		constexpr float Curl[6][5][3] = {
			{ { 20, 25, 15 }, { 35, 40, 25 }, { 40, 45, 25 }, { 60, 70, 45 }, { 60, 70, 45 } }, // Hood
			{ { 30, 30, 20 }, { 83, 50, 36 }, { 90, 45, 50 }, { 76, 61, 51 }, { 31, 28, 68 } }, // Flat
			{ { 30, 30, 20 }, { 62, 76, 40 }, { 90, 55, 30 }, { 100, 50, 40 }, { 95, 30, 40 } }, // AeroEnd
			{ { 30, 30, 20 }, { 85, 66, 38 }, { 90, 58, 45 }, { 80, 65, 55 }, { 20, 39, 67 } }, // Top
			{ { 30, 30, 20 }, { 93, 60, 31 }, { 90, 55, 45 }, { 90, 60, 45 }, { 65, 45, 65 } }, // Drop
			{ { 20, -35, -30 }, { 95, 70, 40 }, { 100, 65, 50 }, { 100, 60, 50 }, { 80, 35, 65 } }, // Aero
		};

		// 38.9: the fist of an action is deeper than the hood's grip. 97.3: the bar rows above wrap further at the
		// knuckle; a fist closes tighter in the two joints after it (Wattlands.Pose.Fit: the thumb-up fist)
		// 129.3: index and middle finger off the bar and on the brake lever, by kind of hold. The tops and the aero bars
		// have none, there the hands change to the hoods or the base bar first (FStopClock::Hold). In the drops the lever is
		// out of reach of a hand at the lower bend: it stays closed. ponytail: a hold further up the hook would reach it
		constexpr float BrakeCurl[6][3] = { { 48.f, 52.f, 35.f }, { 38.f, 52.f, 38.f }, { 30.f, 50.f, 35.f }, {}, {}, {} };
		constexpr float ActionCurl[3] = { 70.f, 85.f, 45.f };
		// 97.2: round a 7.4 cm bottle: a finger of about 9 cm wraps some 110 degrees, the thumb lies along it
		constexpr float BottleCurl[3] = { 40.f, 45.f, 30.f };
		constexpr float BottleThumbCurl[3] = { 15.f, 15.f, 10.f };
	}

	FRig MakeRig(TArrayView<const FName> Names, TArrayView<const int32> Parents, TArrayView<const FTransform> RefLocal)
	{
		FRig Rig;
		if (Names.Num() != RefLocal.Num() || Parents.Num() != RefLocal.Num())
		{
			return Rig;
		}
		Rig.RefLocal = TArray<FTransform>(RefLocal);
		Rig.Parent = TArray<int32>(Parents);
		Rig.Driven.Init(-1, RefLocal.Num());
		for (int32 b = 0; b < Count; ++b)
		{
			Rig.Bones[b] = Names.IndexOfByKey(FName(BoneNames[b]));
			if (Rig.Bones[b] == INDEX_NONE)
			{
				return Rig;
			}
			Rig.Driven[Rig.Bones[b]] = int8(b);
		}
		for (int32 i = 0; i < Rig.Num(); ++i)
		{
			if (Rig.Parent[i] >= i) // the pass needs parents before children
			{
				return Rig;
			}
		}
		for (const EBone* Pair : Child)
		{
			if (Rig.Parent[Rig.Bones[Pair[1]]] != Rig.Bones[Pair[0]])
			{
				return Rig;
			}
		}
		// 97.2: the clavicle is optional; without one the drink's shoulder drop has nothing to turn
		const int32 Clavicle = Rig.Parent[Rig.Bones[UpperR]];
		Rig.ClavicleR = Clavicle != Rig.Bones[Spine4] && Rig.Driven[Clavicle] < 0 ? Clavicle : INDEX_NONE;
		const int32 Sit = Names.IndexOfByKey(FName(TEXT("ik_sit")));
		Rig.SitBone = Sit != INDEX_NONE && Rig.Parent[Sit] == Rig.Bones[Pelvis] ? Sit : INDEX_NONE;
		// 129.4: the helpers hang on the same parent as the bone they follow, so half its local turn is theirs
		for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
		{
			const TPair<const TCHAR*, const TCHAR*> Joints[] = { { TEXT("hip"), TEXT("thigh") }, { TEXT("knee"), TEXT("calf") }, { TEXT("shoulder"), TEXT("upperarm") } };
			for (const auto& Pair : Joints)
			{
				const int32 Half = Names.IndexOfByKey(FName(FString::Printf(TEXT("%s_half_%s"), Pair.Key, Side)));
				const int32 Of = Names.IndexOfByKey(FName(FString::Printf(TEXT("%s_%s"), Pair.Value, Side)));
				if (Half != INDEX_NONE && Of != INDEX_NONE && Rig.Parent[Half] == Rig.Parent[Of])
				{
					Rig.Halves.Add({ Half, Of });
				}
			}
		}
		// 38.10: the bottle's bone is optional, like the accessories; the mesh carries it, the pose places it
		const int32 Bottle = Names.IndexOfByKey(FName(TEXT("acc_bottle")));
		Rig.BottleBone = Bottle != INDEX_NONE && Rig.Parent[Bottle] == Rig.Bones[Pelvis] ? Bottle : INDEX_NONE;
		// 38.12: the tail is optional too (both figures carry it, a short cut collapses it); its two bones
		// must form a chain, so the pose can aim the first and let the second follow
		const int32 Tail0 = Names.IndexOfByKey(FName(TEXT("ponytail_01")));
		const int32 Tail1 = Names.IndexOfByKey(FName(TEXT("ponytail_02")));
		if (Tail0 != INDEX_NONE && Tail1 != INDEX_NONE && Rig.Parent[Tail1] == Tail0)
		{
			Rig.Ponytail[0] = Tail0;
			Rig.Ponytail[1] = Tail1;
		}
		// 105.1: the hat's tip is a two-bone chain under acc_hat too; the wind bends it there, the brim stays on
		// the skull. Optional like the tail, so a figure without a hat simply has nothing to move
		const int32 Hat0 = Names.IndexOfByKey(FName(TEXT("hat_tip_01")));
		const int32 Hat1 = Names.IndexOfByKey(FName(TEXT("hat_tip_02")));
		if (Hat0 != INDEX_NONE && Hat1 != INDEX_NONE && Rig.Parent[Hat1] == Hat0)
		{
			Rig.Hat[0] = Hat0;
			Rig.Hat[1] = Hat1;
		}
		// 38.7: an accessory bone is optional; a figure without one simply has nothing to hide there
		const TCHAR* AccessoryNames[AccessoryCount] = { TEXT("acc_helmet_road"), TEXT("acc_helmet_tt"), TEXT("acc_glasses"),
			TEXT("acc_hat") };
		for (int32 a = 0; a < AccessoryCount; ++a)
		{
			Rig.Accessory[a] = Names.IndexOfByKey(FName(AccessoryNames[a]));
		}
		Rig.bValid = true;

		// 38.5: the palm point under each hand, the finger chains, and the knuckle line in the hand's own
		// frame. The roll comes from the line, not from a fixed bone axis: the glTF import may roll the hand
		// any way
		TArray<FTransform> Rest;
		Rest.SetNumUninitialized(Rig.Num());
		for (int32 i = 0; i < Rig.Num(); ++i)
		{
			Rest[i] = Rig.RefLocal[i] * (Rig.Parent[i] < 0 ? FTransform::Identity : Rest[Rig.Parent[i]]);
		}
		// 38.10: the bottle rests on its bone, base at the bone's head and cap along its +Z (mesh space; Solve
		// puts it into bike space with the same MeshToBike as every other bone)
		if (Rig.BottleBone != INDEX_NONE)
		{
			Rig.BottleRest = Rest[Rig.BottleBone];
		}
		// 38.12: the tail follows the back, not the head: each of its bones is carried by the spine bone its
		// third of the strip lies over. The torso is skinned to those same bones, so the strip keeps the
		// small distance to the jersey it is built with, whatever the ride does with the spine
		if (Rig.Ponytail[0] != INDEX_NONE)
		{
			const int32 Carry[2] = { Rig.Bones[Spine4], Rig.Bones[Spine3] };
			for (int32 i = 0; i < 2; ++i)
			{
				Rig.PonytailCarry[i] = Rest[Rig.Ponytail[i]].GetRelativeTransform(Rest[Carry[i]]);
			}
		}
		// A missing finger bone stays INDEX_NONE: bone 0 is the pelvis, and the guards below rely on it
		for (auto& SideFingers : Rig.Finger)
		{
			for (auto& Fingers : SideFingers)
			{
				for (int32& Joint : Fingers)
				{
					Joint = INDEX_NONE;
				}
			}
		}
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const TCHAR* S = Side ? TEXT("r") : TEXT("l");
			const int32 Hand = Rig.Bones[HandL + Side];
			const int32 Grip = Names.IndexOfByKey(FName(FString::Printf(TEXT("ik_grip_%s"), S)));
			if (Grip != INDEX_NONE && Rig.Parent[Grip] == Hand)
			{
				Rig.GripBone[Side] = Grip;
				Rig.GripOffset[Side] = Rig.RefLocal[Grip].GetTranslation();
			}
			for (int32 f = 0; f < 5; ++f)
			{
				for (int32 j = 0; j < 3; ++j)
				{
					const int32 B = Names.IndexOfByKey(FName(FString::Printf(TEXT("%s_%02d_%s"), FingerNames[f], j + 1, S)));
					const int32 Parent = j ? Rig.Finger[Side][f][j - 1] : Hand;
					if (B == INDEX_NONE || Parent == INDEX_NONE || Rig.Parent[B] != Parent)
					{
						continue;
					}
					Rig.Finger[Side][f][j] = B;
					// The joint's direction in its own frame: to the next joint. The last joint has none, so it
					// continues the line from the joint before it, which turns the sign around
					const int32 Next = Names.IndexOfByKey(FName(FString::Printf(TEXT("%s_%02d_%s"), FingerNames[f], j + 2, S)));
					const int32 Prev = Rig.Parent[B];
					const FVector Dir = Next != INDEX_NONE && Rig.Parent[Next] == B ? Rest[Next].GetLocation() - Rest[B].GetLocation()
						: Prev != INDEX_NONE ? Rest[B].GetLocation() - Rest[Prev].GetLocation() : FVector::ZeroVector;
					if (!Dir.IsNearlyZero())
					{
						Rig.FingerAim[Side][f][j] = Rest[B].GetRotation().Inverse().RotateVector(Dir.GetSafeNormal());
					}
				}
			}
			const int32 IndexF = Rig.Finger[Side][1][0], Middle = Rig.Finger[Side][2][0];
			const int32 Pinky = Rig.Finger[Side][4][0], Thumb = Rig.Finger[Side][0][0];
			const int32 ThumbMid = Rig.Finger[Side][0][1]; // required: the root alone sits on the plane
			if (IndexF == INDEX_NONE || Middle == INDEX_NONE || Pinky == INDEX_NONE || Thumb == INDEX_NONE
				|| ThumbMid == INDEX_NONE || Rig.GripBone[Side] == INDEX_NONE)
			{
				continue;
			}
			const FQuat Roll = Rest[Hand].GetRotation().Inverse();
			const FVector Aim = (Rest[Middle].GetLocation() - Rest[Hand].GetLocation()).GetSafeNormal();
			const FVector K = (Rest[IndexF].GetLocation() - Rest[Pinky].GetLocation()).GetSafeNormal();
			if (Aim.IsNearlyZero() || K.IsNearlyZero())
			{
				continue;
			}
			Rig.AimLocal[Side] = Roll.RotateVector(Aim);
			// 54.6: the palm faces along the normal of the plane the fingers and the knuckle line span; the
			// thumb only says which of its two sides. Its root lies on that plane (2 mm off, too little to
			// tell a side), its second joint 3.5 cm on the palm side (both figures, both hands). Before, the
			// root's offset itself was the palm: with the knuckle line not square to the aim, what was left of
			// it lay nearly along the line, so the hand took the bar rolled about 80 degrees onto its thumb
			// side and the fingers curled across it
			const FVector N = FVector::CrossProduct(Aim, K).GetSafeNormal();
			const float ThumbSide = FVector::DotProduct(Rest[ThumbMid].GetLocation() - Rest[Middle].GetLocation(), N);
			if (!N.IsNearlyZero() && FMath::Abs(ThumbSide) > 0.5f)
			{
				const FVector Palm = ThumbSide > 0.f ? N : -N;
				Rig.PalmLocal[Side] = Roll.RotateVector(Palm);
				for (int32 f = 1; f < 5; ++f)
				{
					const int32 J0 = Rig.Finger[Side][f][0], J1 = Rig.Finger[Side][f][1];
					if (J0 != INDEX_NONE && J1 != INDEX_NONE)
					{
						const FVector Bone = Rest[J1].GetLocation() - Rest[J0].GetLocation();
						Rig.FingerRestBend[Side][f] = FMath::RadiansToDegrees(
							FMath::Atan2(FVector::DotProduct(Bone, Palm), FVector::DotProduct(Bone, Aim)));
					}
				}
			}
		}

		// 38.4: torso angle over pitch, posed from the reference (turned onto the bike as in the game) with every
		// limb aimed where it already is
		FInput In;
		In.MeshToBike = MeshToBike();
		TArray<FTransform> Local, Bike;
		Bike.SetNumUninitialized(Rig.Num());
		for (int32 i = 0; i < Rig.Num(); ++i)
		{
			Bike[i] = Rig.RefLocal[i] * (Rig.Parent[i] < 0 ? In.MeshToBike : Bike[Rig.Parent[i]]);
		}
		auto At = [&](EBone B) { return Bike[Rig.Bones[B]].GetLocation(); };
		In.Hip = At(Pelvis);
		for (int32 i = 0; i < 2; ++i)
		{
			In.Hand[i] = At(EBone(HandL + i));
			In.ArmPole[i] = At(EBone(LowerL + i));
			In.Ankle[i] = At(EBone(FootL + i));
			In.KneePole[i] = At(EBone(CalfL + i));
			In.Ball[i] = At(EBone(BallL + i));
		}
		for (int32 k = 0; k < TorsoSteps && Rig.bValid; ++k)
		{
			In.TorsoPitch = FMath::DegreesToRadians(k * TorsoStep);
			Rig.bValid = Solve(Rig, In, Local, Bike);
			Rig.TorsoAt[k] = TorsoDeg(Rig, Bike);
		}
		return Rig;
	}

	FRig MakeRig(const FReferenceSkeleton& Skeleton)
	{
		TArray<FName> Names;
		TArray<int32> Parents;
		for (const FMeshBoneInfo& Info : Skeleton.GetRefBoneInfo())
		{
			Names.Add(Info.Name);
			Parents.Add(Info.ParentIndex);
		}
		return MakeRig(Names, Parents, Skeleton.GetRefBonePose());
	}

	float TorsoDeg(const FRig& Rig, TArrayView<const FTransform> Bike)
	{
		auto Mid = [&](EBone L, EBone R) { return (Bike[Rig.Bones[L]].GetLocation() + Bike[Rig.Bones[R]].GetLocation()) / 2.; };
		const FVector D = Mid(UpperL, UpperR) - Mid(ThighL, ThighR);
		return FMath::RadiansToDegrees(FMath::Atan2(D.Z, D.X));
	}

	float PitchFor(const FRig& Rig, float Deg)
	{
		// The angle falls as the pitch grows
		for (int32 k = 0; k + 1 < TorsoSteps; ++k)
		{
			const float A = Rig.TorsoAt[k], B = Rig.TorsoAt[k + 1];
			if (A > B && Deg <= A && Deg >= B)
			{
				return FMath::DegreesToRadians((k + (A - Deg) / (A - B)) * TorsoStep);
			}
		}
		return FMath::DegreesToRadians(Deg > Rig.TorsoAt[0] ? 0.f : (TorsoSteps - 1) * TorsoStep);
	}

	FVector PedalAxle(float CrankAngle, int32 Side)
	{
		const float Angle = CrankAngle + Side * UE_PI;
		return FVector(FMath::Cos(Angle) * WLBikeContacts::CrankLength, (Side ? 1.f : -1.f) * WLBikeContacts::CrankY,
			WLBikeContacts::BottomBracketZ + FMath::Sin(Angle) * WLBikeContacts::CrankLength);
	}

	float RecentTolerance(float DeltaSeconds)
	{
		// UPrimitiveComponent::WasRecentlyRendered grants one frame on top of the tolerance by itself; when the
		// GPU is the bottleneck the renderer trails the game thread by more, so allow three frames — room for
		// two frames of lag
		return FMath::Max(0.2f, 3.f * DeltaSeconds);
	}

	FVector PoseWrist(const WLBikeContacts::FBike& Bike, int32 Pose, bool bRight)
	{
		if (Pose > 0 && Pose <= Bike.NumExtra)
		{
			const WLBikeContacts::FHand& H = Bike.Extra[Pose - 1];
			return FVector(H.X, bRight ? H.Y : -H.Y, H.Z);
		}
		return FVector(Bike.WristX, bRight ? Bike.WristY : -Bike.WristY, Bike.WristZ);
	}

	uint8 PoseGrip(const WLBikeContacts::FBike& Bike, int32 Pose)
	{
		return Pose > 0 && Pose <= Bike.NumExtra ? Bike.Extra[Pose - 1].Grip : Bike.Grip;
	}

	float PoseTorsoDeg(const WLBikeContacts::FBike& Bike, int32 Pose)
	{
		const bool bExtra = Pose > 0 && Pose <= Bike.NumExtra;
		return bExtra && Bike.Extra[Pose - 1].TorsoDeg > 0.f ? Bike.Extra[Pose - 1].TorsoDeg : Bike.TorsoDeg;
	}

	// The actions sit as offsets from the bar hand, so a shorter rider reaches them too: an absolute point
	// that suits the road bike left the hand of the women's bike 23 cm short of its target
	FActionPose ActionPose(EAction Action, const FVector& RightHand, const FVector& RightAlong,
		const FVector& RightIn, float Time, const FVector& Shoulder, float ArmCm)
	{
		FActionPose Out;
		FActionArm& Right = Out.Arm[1];
		Right = { RightHand, RightHand, RightAlong, RightIn, true };
		switch (Action)
		{
		case EAction::ThumbUp:
			// Fist next to the head with a real thumb: the knuckles point forward and up and the palm faces
			// the head, so the knuckle line leans up with the index on top, the fingers close sideways and the
			// thumb stands up on top of the fist (Solve aims it). 54.6: with the knuckles straight up the fist
			// closed over its own top and the thumb stuck out sideways; straight forward bent the wrist a full
			// right angle off the raised forearm. The back of the hand faces out, so the gesture reads from
			// behind.
			Right.Hand = RightHand + FVector(-27.f, 16.f, 51.f);
			Right.Pole = Right.Hand + FVector(-20.f, 50.f, -30.f);
			Right.Along = FVector(1.f, 0.f, 1.f).GetSafeNormal(); // knuckles forward and up
			Right.In = FVector(0.f, -1.f, 0.f); // palm towards the head, the back of the hand out
			Out.Fingers = EFingerPose::ThumbUp;
			break;
		case EAction::Wave:
		{
			// 129.2: the forearm swings from side to side about a resting elbow, the open palm forward; before, the whole
			// arm pumped up and down
			const float Swing = FMath::Sin(Time * 9.f);
			Right.Hand = RightHand + FVector(-43.f, 12.f + 8.f * Swing, 72.f);
			Right.Pole = RightHand + FVector(-68.f, 53.f, 37.f);
			Right.Along = FVector(0.f, 0.35f * Swing, 1.f).GetSafeNormal(); // fingers up
			Right.In = FVector(1.f, 0.f, 0.f);
			Out.Fingers = EFingerPose::Open; // 54.6: flat along the hand, not the rest pose's relaxed curl
			break;
		}
		case EAction::Elbow:
			// The chicken wing: the hand comes in and up off the bar so the arm bends, and the pole throws
			// the elbow far out to the side at shoulder height. With the hand on the bar the arm is nearly
			// straight and no pole can move the elbow off the line, which left the gesture unreadable
			Right.Hand = RightHand + FVector(-30.f, 18.f, 26.f);
			Right.Pole = RightHand + FVector(-30.f, 80.f, 30.f);
			break;
		case EAction::Victory:
		{
			// Both arms up in a V, torso upright: the winner's pose, under four seconds (concept 3.10). 129.2: the arms
			// stretched from the shoulders, the chin up; bent at a right angle it read as "hands up"
			const FVector V = FVector(0.12f, 0.55f, 0.83f).GetSafeNormal();
			Right.Hand = Shoulder + 0.97f * ArmCm * V;
			Right.Palm = Right.Hand + 4.f * V; // the hand carries on the line of the arm
			Right.Pole = Shoulder + 0.5f * ArmCm * V + FVector(-20.f, 40.f, -10.f);
			Right.Along = V;
			Out.HeadPitch = FMath::DegreesToRadians(14.f);
			Right.In = FVector(1.f, 0.f, 0.f); // palms forward, the backs of the hands to the camera behind
			Out.Fingers = EFingerPose::Open; // 54.6: open palms, flat along the hand
			FActionArm& Left = Out.Arm[0];
			Left = { FVector(Right.Hand.X, -Right.Hand.Y, Right.Hand.Z), FVector(Right.Pole.X, -Right.Pole.Y, Right.Pole.Z),
				FVector(V.X, -V.Y, V.Z), FVector(1.f, 0.f, 0.f), true, FVector(Right.Palm.X, -Right.Palm.Y, Right.Palm.Z) };
			Out.Upright = 1.f;
			break;
		}
		case EAction::Point:
			// The right arm reaches out and down towards the road with a bent elbow; to the side as well,
			// so the silhouette still reads from behind. The index finger stays straight, the rest close.
			Right.Hand = RightHand + FVector(-20.f, 12.f, 6.f);
			Right.Pole = RightHand + FVector(-47.f, 35.f, 26.f);
			Right.Along = FVector(1.f, 0.f, -0.5f).GetSafeNormal(); // fingers forward and down
			Right.In = FVector(0.f, 0.f, -1.f); // palm down
			Out.Fingers = EFingerPose::Point;
			break;
		default:
			Right.bUsed = false;
			break;
		}
		return Out;
	}

	void ApplyAction(FInput& In, const FActionPose& Action, float W)
	{
		for (int32 i = 0; i < 2; ++i)
		{
			const FActionArm& Arm = Action.Arm[i];
			if (!Arm.bUsed)
			{
				continue;
			}
			// 38.9: the action carries its own hand frame. Blended in and out smoothly, the hand leaves the bar and takes
			// it: knuckles up, palm away from the body
			// The palm target goes where the hand goes, or to its own place
			In.Grip[i] += (Arm.Palm.IsZero() ? Arm.Hand - In.Hand[i] : Arm.Palm - In.Grip[i]) * W;
			const FVector Along = FMath::Lerp(In.GripAlong[i], Arm.Along, W);
			if (!Along.IsNearlyZero())
			{
				In.GripAlong[i] = Along.GetSafeNormal();
			}
			In.GripIn[i] = FMath::Lerp(In.GripIn[i], Arm.In, W);
			In.ThumbRound[i] *= 1.f - W; // 97.7: off the bar the thumb is aimed like any other hand's
			// A named finger pose (thumb up, pointing index) closes the other fingers; the bar lets go
			In.Fingers[i] = Action.Fingers;
			In.FingerWeight[i] = Action.Fingers == EFingerPose::Auto ? 1.f - W : W;
			In.Hand[i] = FMath::Lerp(In.Hand[i], Arm.Hand, W);
			In.ArmPole[i] = FMath::Lerp(In.ArmPole[i], Arm.Pole, W);
		}
		// The winner sits up while the arms go to the V
		In.TorsoPitch = FMath::Lerp(In.TorsoPitch, FMath::DegreesToRadians(VictoryPitchDeg), Action.Upright * W);
		In.HeadPitch += Action.HeadPitch * W;
	}

	FVector VictoryShoulder(const FRig& Rig, const FInput& Riding, TArray<FTransform>& Local, TArray<FTransform>& Bike)
	{
		FInput Up = Riding;
		Up.TorsoPitch = FMath::DegreesToRadians(VictoryPitchDeg);
		Up.TorsoRoll = 0.f; // the arms mirror about the centre line
		Solve(Rig, Up, Local, Bike);
		return Bike[Rig.Bones[UpperR]].GetLocation();
	}

	int32 GripRule(WLBikeContacts::EGripPose Kind, float SpeedKmh, float GradePercent, float Watts, float FtpW, bool bStanding)
	{
		switch (Kind)
		{
		case WLBikeContacts::EGripPose::Hood:
			if (bStanding && Watts >= 1.6f * FtpW)
			{
				return 2; // sprint out of the saddle: the drops
			}
			if (bStanding)
			{
				return 0; // 129.2: climbing out of the saddle: the hoods
			}
			if (!bStanding && SpeedKmh >= 45.f && GradePercent < -1.f)
			{
				return 2; // fast descent
			}
			if (!bStanding && Watts >= 1.3f * FtpW)
			{
				return 2; // hard effort
			}
			if (!bStanding && GradePercent > 5.f)
			{
				return 1; // climb at moderate load: the tops, open chest
			}
			return -1; // no rule: the rider's habit
		case WLBikeContacts::EGripPose::AeroEnd:
			// the base bar while standing, climbing or slow; the extensions only on fast, gentle ground
			return !bStanding && SpeedKmh > 25.f && GradePercent < 4.f ? 1 : 0;
		default:
			return -1; // flat grips and the base bar have one hold
		}
	}

	float GripInterval(float Random01)
	{
		return 180.f + 420.f * FMath::Clamp(Random01, 0.f, 1.f);
	}

	void FGripClock::Seed(int32 Seed, int32 Count)
	{
		Rng.Initialize(Seed);
		// 129.2: a road cyclist rides on the hoods most of the time: three of four riders start there, and the other
		// holds last a third as long (Tick), about 75 % of a calm ride
		Habit = Count <= 1 || Rng.FRand() < 0.75f ? 0 : Rng.RandRange(1, Count - 1);
		HabitLeft = HabitSeconds();
		bSeeded = true;
	}

	void FGripClock::Tick(float DeltaSeconds, int32 Rule, int32 Count, bool bNow)
	{
		HabitLeft -= DeltaSeconds;
		if (HabitLeft <= 0.f)
		{
			// The new habit is always another hold: a change on a calm ride should be visible. 129.2: from the hoods to
			// one of the others and back
			Habit = Count <= 1 || Habit != 0 ? 0 : Rng.RandRange(1, Count - 1);
			HabitLeft = HabitSeconds();
		}
		ChoiceLeft = FMath::Max(0.f, ChoiceLeft - DeltaSeconds);
		const int32 Target = Rule >= 0 ? FMath::Min(Rule, Count - 1) : FMath::Min(Habit, Count - 1);
		// The dwell belongs to one target: another target starts it over
		if (Target != DwellTarget)
		{
			DwellTarget = Target;
			Dwell = 0.f;
		}
		Dwell = Target == Pose ? 0.f : Dwell + DeltaSeconds;
		// 129.3: braking gives no dwell in which a running change could end, so a third hold waits for it here
		if (Target != Pose && ((bNow && (Blend >= 1.f || Target == From)) || (ChoiceLeft <= 0.f && Dwell >= DwellSeconds)))
		{
			GoTo(Target);
			ChoiceLeft = 0.f;
		}
		Blend = FMath::Min(1.f, Blend + DeltaSeconds / BlendSeconds);
	}

	float FGripClock::HabitSeconds()
	{
		return GripInterval(Rng.FRand()) * (Habit == 0 ? 1.f : 1.f / 3.f);
	}

	void FGripClock::GoTo(int32 Target)
	{
		// 128.1: back to the hold the hands are just leaving: turn round where they are, a fresh blend starts at the bar.
		// ponytail: a third hold chosen half way still starts at Pose; blend from the solved hands if that shows
		const bool bBack = From == Target && Blend < 1.f;
		bLeftFirst = bBack && !bLeftFirst;
		Blend = bBack ? 1.f - Blend : 0.f;
		From = Pose;
		Pose = Target;
		Dwell = 0.f;
	}

	void FGripClock::Lend(bool bNow)
	{
		if (bNow && !bLent)
		{
			LentFrom = Pose;
			LentChoice = ChoiceLeft;
		}
		else if (!bNow && bLent && LentChoice > 0.f)
		{
			if (Pose != LentFrom)
			{
				GoTo(LentFrom);
			}
			ChoiceLeft = LentChoice;
		}
		bLent = bNow;
	}

	void FGripClock::Choose(int32 Count)
	{
		if (bLent)
		{
			LentFrom = GripNext(LentFrom, Count);
			LentChoice = ChoiceSeconds;
			return;
		}
		GoTo(GripNext(Pose, Count));
		ChoiceLeft = ChoiceSeconds;
	}

	void FStopClock::Tick(float DeltaSeconds, const FRide& Ride, int32 StandSide, float& CrankAngle)
	{
		// The concept's threshold: below 0.3 m/s without power and cadence
		bStopped = Ride.bNoPush && Ride.SpeedMps < 0.3f;
		// The slowing down announces the stop, so a relay rider shows it too (slower filter for the steps in its speed)
		const float Slowing = DeltaSeconds > 0.f ? FMath::Clamp((LastSpeedMps - Ride.SpeedMps) / DeltaSeconds, -10.f, 10.f) : 0.f;
		LastSpeedMps = Ride.SpeedMps;
		SlowingMps2 = FMath::FInterpTo(SlowingMps2, Slowing, DeltaSeconds, Ride.bRemote ? 2.f : 8.f);
		// Slowing down for a bend is no stop, and there the inner pedal has to stay up
		bAhead = Ride.bNoPush && !Ride.bForBend && FMath::Abs(Ride.LeanDeg) < 4.f && SlowingMps2 > 0.4f && Ride.SpeedMps < 1.3f * SlowingMps2;
		// A ramp slows the bike without any brake
		const float Braked = SlowingMps2 - FMath::Max(0.f, 9.81f * Ride.GradePercent / 100.f);
		Brake = FMath::FInterpTo(Brake, Ride.SpeedMps > 0.5f && (Ride.bBrakeKey || Braked > 1.5f) ? 1.f : 0.f, DeltaSeconds, 8.f);
		const float Target = Stop < 0.6f ? StopCrankAngle(StandSide) : WaitCrankAngle(StandSide);
		// The foot leaves the pedal once that one is down
		const bool bPedalDown = Ride.bPinned || Stop > StopReady + 0.01f || FMath::Abs(FMath::FindDeltaAngleRadians(CrankAngle, Target)) < 0.5f;
		const float Goal = bStopped && bPedalDown ? 1.f : bStopped || bAhead ? StopReady : 0.f;
		Stop = FMath::FInterpConstantTo(Stop, Goal, DeltaSeconds, 0.75f);
		// Setting off: the foot stands on the road, the bike rolls on; a start broken off takes the foot along to the bike
		TravelCm = Stop <= StopReady ? 0.f : bStopped ? FMath::FInterpConstantTo(TravelCm, 0.f, DeltaSeconds, 60.f)
			: FMath::Min(35.f, TravelCm + Ride.SpeedMps * 100.f * DeltaSeconds);
		// The pedal goes down only without a push; with one the crank turns with the pedal stroke
		if ((bStopped || bAhead) && !Ride.bPinned)
		{
			CrankAngle += FMath::Clamp(FMath::FindDeltaAngleRadians(CrankAngle, Target), -3.f * DeltaSeconds, 3.f * DeltaSeconds);
		}
	}

	int32 FStopClock::Hold(WLBikeContacts::EGripPose Kind, const FGripClock& Grip) const
	{
		const bool bStops = bAhead || Stop > 0.f;
		if (Brake <= 0.5f && !bStops)
		{
			return -1;
		}
		const bool bDrops = Kind == WLBikeContacts::EGripPose::Hood && (Grip.Pose == 2 || (Grip.From == 2 && Grip.Blend < 1.f));
		return bDrops && !bStops ? 2 : 0;
	}

	FInput Seated(const FRig& Rig, const WLBikeContacts::FBike& Bike, float CrankAngle, float SteerDeg, int32 Pose)
	{
		FInput In;
		In.MeshToBike = MeshToBike();
		In.Sit = FVector(Bike.SitX, 0.f, Bike.SitZ);
		In.SitAlpha = 1.f;
		In.Hip = In.Sit + FVector(2.f, 0.f, 8.8f); // where the pelvis ends up, for the knee poles
		// 38.6: a hold can have its own torso angle (the drops lean lower, the aero extensions run flat)
		In.TorsoPitch = PitchFor(Rig, PoseTorsoDeg(Bike, Pose));
		// 38.5: the bar turns about the vertical through its pivot, the grips and their frames turn with it.
		// 38.6: the pose picks the hand position and with it the grip
		const WLBikeContacts::FGrip& G = WLBikeContacts::Grips[PoseGrip(Bike, Pose)];
		const FRotator Steer(0.f, SteerDeg, 0.f);
		const FVector Pivot(WLBikeContacts::SteerPivotX, 0.f, WLBikeContacts::SteerPivotZ);
		auto Steered = [&](const FVector& P) { return Pivot + Steer.RotateVector(P - Pivot); };
		In.bGrip = Rig.GripBone[0] != INDEX_NONE && Rig.GripBone[1] != INDEX_NONE;
		for (int32 f = 0; f < 5; ++f)
		{
			for (int32 j = 0; j < 3; ++j)
			{
				// 97.3 review: this bike's bar adds its own wrap to the hold's row in the joints past the knuckle
				In.GripCurl[0][f][j] = In.GripCurl[1][f][j] = Curl[uint8(G.Pose)][f][j] + (f > 0 && j > 0 ? G.WrapDeg : 0.f);
			}
		}
		// The ball sits over the axle, the ankle behind and above it at the foot's own length
		const float Foot = Rig.RefLocal[Rig.Bones[BallL]].GetTranslation().Size();
		for (int32 i = 0; i < 2; ++i)
		{
			const float Y = i ? 1.f : -1.f;
			const FVector Axle = PedalAxle(CrankAngle, i);
			const float Tilt = FMath::DegreesToRadians(FootTiltDeg(CrankAngle, i)); // 129.3: about the axle
			const float Down = FMath::DegreesToRadians(WLBikeContacts::FootDownDeg) + Tilt;
			In.Ball[i] = FVector(Axle.X, Y * WLBikeContacts::FootY, Axle.Z) + WLBikeContacts::BallUp * FVector(FMath::Sin(Tilt), 0.f, FMath::Cos(Tilt));
			In.Ankle[i] = In.Ball[i] + Foot * FVector(-FMath::Cos(Down), 0.f, FMath::Sin(Down));
			In.KneePole[i] = In.Hip + FVector(60.f, 12.f * Y, -10.f);
			// Elbows out and down. The grip frame sits on the bar; the wrist target is a fallback for a rig
			// without ik_grip and for a hand that gestures (WLPose::Solve refines it from the palm point)
			const FVector Wrist = PoseWrist(Bike, Pose, i == 1);
			In.Hand[i] = Steered(Wrist);
			In.Grip[i] = Steered(Wrist + FVector(G.PalmX, Y * G.PalmY, G.PalmZ));
			In.GripAlong[i] = Steer.RotateVector(FVector(G.AlongX, Y * G.AlongY, G.AlongZ));
			In.GripIn[i] = Steer.RotateVector(FVector(G.InX, Y * G.InY, G.InZ));
			In.ThumbRound[i] = G.Pose == WLBikeContacts::EGripPose::Aero ? 1.f : 0.f;
			In.GripWeight[i] = In.bGrip ? 1.f : 0.f;
			In.FingerWeight[i] = In.GripWeight[i];
			// 38.6: on the aero extensions the elbows rest on the pads, so the pads are the IK's pole;
			// everywhere else the elbows point out and down — 25 cm out spread them wide seen from behind,
			// so the seated hold keeps them nearer the body
			In.ArmPole[i] = G.Pose == WLBikeContacts::EGripPose::Aero
				? Steered(FVector(Bike.PadX, Y * Bike.PadY, Bike.PadZ))
				: In.Hand[i] + FVector(-25.f, ElbowOutCm * Y, -15.f);
		}
		return In;
	}

	FInput Blend(const FInput& From, const FInput& To, float Alpha)
	{
		FInput In = To;
		In.TorsoPitch = FMath::Lerp(From.TorsoPitch, To.TorsoPitch, Alpha); // the aero hold lies lower
		In.TorsoRoll = FMath::Lerp(From.TorsoRoll, To.TorsoRoll, Alpha);
		In.HeadPitch = FMath::Lerp(From.HeadPitch, To.HeadPitch, Alpha);
		In.HeadYaw = FMath::Lerp(From.HeadYaw, To.HeadYaw, Alpha);
		In.HeadRoll = FMath::Lerp(From.HeadRoll, To.HeadRoll, Alpha);
		// 38.8: stopping and starting move the pelvis and both legs as well
		In.Hip = FMath::Lerp(From.Hip, To.Hip, Alpha);
		In.Sit = FMath::Lerp(From.Sit, To.Sit, Alpha);
		In.SitAlpha = FMath::Lerp(From.SitAlpha, To.SitAlpha, Alpha);
		for (int32 i = 0; i < 2; ++i)
		{
			In.Hand[i] = FMath::Lerp(From.Hand[i], To.Hand[i], Alpha);
			In.Grip[i] = FMath::Lerp(From.Grip[i], To.Grip[i], Alpha);
			In.ArmPole[i] = FMath::Lerp(From.ArmPole[i], To.ArmPole[i], Alpha);
			In.GripAlong[i] = FMath::Lerp(From.GripAlong[i], To.GripAlong[i], Alpha);
			In.GripIn[i] = FMath::Lerp(From.GripIn[i], To.GripIn[i], Alpha);
			In.ThumbRound[i] = FMath::Lerp(From.ThumbRound[i], To.ThumbRound[i], Alpha);
			In.Ball[i] = FMath::Lerp(From.Ball[i], To.Ball[i], Alpha);
			In.Ankle[i] = FMath::Lerp(From.Ankle[i], To.Ankle[i], Alpha);
			In.KneePole[i] = FMath::Lerp(From.KneePole[i], To.KneePole[i], Alpha);
			In.FootRot[i] = To.FootFlat[i] > 0.f ? To.FootRot[i] : From.FootRot[i];
			In.FootFlat[i] = FMath::Lerp(From.FootFlat[i], To.FootFlat[i], Alpha);
			// A named finger pose is discrete; the blend progress is its weight, so Solve bends from the
			// grip's curl towards the action's instead of snapping to it (AWLBike::UpdatePose does the same)
			In.Fingers[i] = Alpha > 0.f ? To.Fingers[i] : From.Fingers[i];
			In.FingerWeight[i] = In.Fingers[i] != EFingerPose::Auto && In.Fingers[i] != From.Fingers[i]
				? Alpha : FMath::Lerp(From.FingerWeight[i], To.FingerWeight[i], Alpha);
			// 129.2: from one gesture's fingers to another's by way of the grip's curl, where a named pose has the weight 0
			// and Auto 1: a direct change would snap
			auto Closed = [](EFingerPose P) { return P == EFingerPose::Auto ? 1.f : 0.f; };
			if (From.Fingers[i] != To.Fingers[i] && !FMath::IsNearlyEqual(From.FingerWeight[i], Closed(From.Fingers[i]), 1e-3f))
			{
				const bool bFirst = Alpha < 0.5f;
				In.Fingers[i] = bFirst ? From.Fingers[i] : To.Fingers[i];
				In.FingerWeight[i] = bFirst ? FMath::Lerp(From.FingerWeight[i], Closed(From.Fingers[i]), 2.f * Alpha)
					: FMath::Lerp(Closed(To.Fingers[i]), To.FingerWeight[i], 2.f * Alpha - 1.f);
			}
		}
		// 97.3 review: the holds' finger rows lie up to 90 degrees apart (hood to tops), so the fingers glide with
		// the palm instead of snapping to the new hold in the first frame
		for (int32 f = 0; f < 5; ++f)
		{
			for (int32 j = 0; j < 3; ++j)
			{
				for (int32 i = 0; i < 2; ++i)
				{
					In.GripCurl[i][f][j] = FMath::Lerp(From.GripCurl[i][f][j], To.GripCurl[i][f][j], Alpha);
				}
			}
		}
		return In;
	}

	FInput ChangeHold(const FInput& From, const FInput& To, float Progress, bool bLeftFirst)
	{
		constexpr float Way = 0.72f; // of the change each hand takes; the second starts 0.25 s later
		constexpr float LiftCm = 4.5f;
		FInput In = Blend(From, To, FMath::SmoothStep(0.f, 1.f, Progress));
		for (int32 i = 0; i < 2; ++i)
		{
			const float Start = (i == 0) == bLeftFirst ? 0.f : 1.f - Way;
			const float A = FMath::SmoothStep(0.f, 1.f, (Progress - Start) / Way);
			const float Off = FMath::Sin(UE_PI * A); // off the bar: 0..1..0
			const FInput Hand = Blend(From, To, A);
			// Away from the bar: against the palm, and up over it
			const FVector Lift = (FVector(0.f, 0.f, 0.6f) - Hand.GripIn[i].GetSafeNormal()).GetSafeNormal() * LiftCm * Off;
			In.Hand[i] = Hand.Hand[i] + Lift;
			In.Grip[i] = Hand.Grip[i] + Lift;
			In.ArmPole[i] = Hand.ArmPole[i];
			In.GripAlong[i] = Hand.GripAlong[i];
			In.GripIn[i] = Hand.GripIn[i];
			In.ThumbRound[i] = Hand.ThumbRound[i];
			for (int32 f = 0; f < 5; ++f)
			{
				for (int32 j = 0; j < 3; ++j)
				{
					In.GripCurl[i][f][j] = Hand.GripCurl[i][f][j] * (1.f - 0.6f * Off);
				}
			}
		}
		return In;
	}

	namespace
	{
		FQuat SpineTurn(int32 Bone, float Pitch, float Roll)
		{
			return FQuat(FVector::YAxisVector, Pitch * SpineWeight[Bone]) * FQuat(FVector::XAxisVector, Roll * SpineWeight[Bone]);
		}

		FTransform RestInBike(const FRig& Rig, int32 Bone)
		{
			FTransform T = Rig.RefLocal[Bone];
			for (int32 p = Rig.Parent[Bone]; p >= 0; p = Rig.Parent[p])
			{
				T = T * Rig.RefLocal[p];
			}
			return T * MeshToBike();
		}

		// 128.1: the pelvis for a middle of the hip joints. The bone itself sits 8 cm ahead of the joints on the male
		// figure and on them on the female, so a pose given at the bone put the two on the bike differently
		FTransform PelvisFor(const FRig& Rig, const FVector& HipMid, float Pitch, float Roll)
		{
			const FVector Mid = 0.5f * (Rig.RefLocal[Rig.Bones[ThighL]].GetTranslation() + Rig.RefLocal[Rig.Bones[ThighR]].GetTranslation());
			FTransform T = RestInBike(Rig, Rig.Bones[Pelvis]);
			T.SetRotation(SpineTurn(0, Pitch, Roll) * T.GetRotation());
			T.SetLocation(HipMid - T.TransformVector(Mid));
			return T;
		}

		// 128.1: the pitch at which the arms just reach their grips with a soft elbow, between Upright and flat. A
		// fixed angle per state left the hands up to 13 cm over the drops and 34 cm off the aero bars
		float ReachPitch(const FRig& Rig, const FInput& In, const FVector& HipMid, float Upright)
		{
			constexpr float Reach = 0.98f; // of the straight arm: a soft elbow
			TArray<int32, TInlineAllocator<8>> Chain[2]; // spine to shoulder, the shoulder first
			for (int32 i = 0; i < 2; ++i)
			{
				for (int32 b = Rig.Bones[UpperL + i]; b != INDEX_NONE && b != Rig.Bones[Pelvis]; b = Rig.Parent[b])
				{
					Chain[i].Add(b);
				}
			}
			auto Reaches = [&](float Pitch)
			{
				const FTransform Hips = PelvisFor(Rig, HipMid, Pitch, In.TorsoRoll);
				for (int32 i = 0; i < 2; ++i)
				{
					FTransform T = Hips;
					for (int32 k = Chain[i].Num() - 1; k >= 0; --k)
					{
						const int32 Bone = Chain[i][k];
						T = Rig.RefLocal[Bone] * T;
						if (Rig.Driven[Bone] >= Spine1 && Rig.Driven[Bone] <= Spine4)
						{
							T.SetRotation(SpineTurn(Rig.Driven[Bone] - Pelvis, Pitch, In.TorsoRoll) * T.GetRotation());
						}
					}
					if (FVector::Dist(T.GetLocation(), In.Hand[i]) > Reach * ArmLength(Rig))
					{
						return false;
					}
				}
				return true;
			};
			float Lo = Upright, Hi = FMath::DegreesToRadians((TorsoSteps - 1) * TorsoStep);
			if (Reaches(Lo))
			{
				return Lo;
			}
			for (int32 k = 0; k < 12; ++k)
			{
				const float Mid = 0.5f * (Lo + Hi);
				(Reaches(Mid) ? Hi : Lo) = Mid;
			}
			return Hi;
		}

		// Off the saddle: hip joints at HipMid, the torso down to where the hands reach
		void OffSaddle(const FRig& Rig, FInput& In, const FVector& HipMid, float Upright)
		{
			In.TorsoPitch = ReachPitch(Rig, In, HipMid, Upright);
			In.Hip = PelvisFor(Rig, HipMid, In.TorsoPitch, In.TorsoRoll).GetLocation();
			In.Sit = In.Hip;
			In.SitAlpha = 0.f;
		}
	}

	FInput Stopped(const FRig& Rig, const WLBikeContacts::FBike& Bike, int32 StandSide, float CrankAngle, float SteerDeg, int32 Pose)
	{
		FInput In = Seated(Rig, Bike, CrankAngle, SteerDeg, Pose);
		const int32 S = FMath::Clamp(StandSide, 0, 1);
		const float Y = S ? 1.f : -1.f;
		// 128.1: the bike leans towards the stand foot (AWLBike::TickPosture), the road does not: the shoe is placed on
		// the road as it stands in the reference pose and turned back into the leaning bike. Placed in bike space the
		// lean pressed the sole 2-7 cm into the asphalt and rolled it onto its outer edge.
		// 97.8: 10 cm clear of the pedal line, or the stand leg looked like it would topple the rider into the bike
		const float LeanDeg = WLPhysics::StopLeanDeg(1.f, S);
		const FQuat ToBike = FRotator(0.f, 0.f, LeanDeg).Quaternion().Inverse();
		const FTransform FootRest = RestInBike(Rig, Rig.Bones[FootL + S]);
		const FVector BallRest = RestInBike(Rig, Rig.Bones[BallL + S]).GetLocation();
		const FVector Ball(2.f, Y * (WLBikeContacts::FootY + 15.f), BallRest.Z);
		In.Ball[S] = ToBike.RotateVector(Ball);
		In.Ankle[S] = ToBike.RotateVector(Ball + FootRest.GetLocation() - BallRest);
		In.FootRot[S] = ToBike * FootRest.GetRotation();
		In.FootFlat[S] = 1.f;
		// Astride: the hips over the top tube, so the clipped leg goes down its own side of the frame, and as high as
		// the nearly straight stand leg carries them (measured against the frames: further forward or to the side the
		// thighs went up to 6 cm into the top tube). The torso stays upright in the leaning bike
		In.TorsoRoll = FMath::DegreesToRadians(LeanDeg);
		const float Leg = 0.99f * (Rig.RefLocal[Rig.Bones[CalfL]].GetTranslation().Size() + Rig.RefLocal[Rig.Bones[FootL]].GetTranslation().Size());
		FVector HipMid(2.f, Y, 0.f);
		const FVector Joint = PelvisFor(Rig, HipMid, 0.f, In.TorsoRoll).TransformPosition(Rig.RefLocal[Rig.Bones[ThighL + S]].GetTranslation());
		HipMid.Z = In.Ankle[S].Z - Joint.Z + FMath::Sqrt(FMath::Max(1.f, FMath::Square(Leg) - (Joint - In.Ankle[S]).SizeSquared2D()));
		OffSaddle(Rig, In, HipMid, PitchFor(Rig, 78.f));
		for (int32 i = 0; i < 2; ++i)
		{
			In.KneePole[i] = HipMid + FVector(60.f, i ? 30.f : -30.f, -10.f);
		}
		In.KneePole[S] = In.Ankle[S] + FVector(60.f, Y * 6.f, 10.f);
		return In;
	}

	FInput Riding(const FRig& Rig, const WLBikeContacts::FBike& Bike, float CrankAngle, float SteerDeg, int32 Pose,
		const FPosture& P)
	{
		const float Sway = FMath::Sin(CrankAngle);
		FInput In = Seated(Rig, Bike, CrankAngle, SteerDeg, Pose);
		// Effort lowers the bike's torso angle a little. 128.1: 1.5 degrees; 4 bent the elbows from 28 to 50 at threshold
		In.TorsoPitch = PitchFor(Rig, PoseTorsoDeg(Bike, Pose) - 1.5f * FMath::Min(P.Effort, 1.f)
			+ FMath::Min(P.TorsoDeg, 1.f)); // more upright than that and the arms no longer reach
		if (P.Tuck > 0.f)
		{
			// The tuck slides back on the saddle, flat, the hands on the tops beside the stem (128.1: they were moved
			// 10 cm outwards, off the bar)
			FInput Low = Seated(Rig, Bike, CrankAngle, SteerDeg, GripKind(Bike) == WLBikeContacts::EGripPose::Hood ? 1 : Pose);
			Low.Sit.X -= 3.f;
			Low.TorsoPitch = FMath::DegreesToRadians(88.f);
			In = Blend(In, Low, P.Tuck);
		}
		// Seated the pelvis rocks only slightly, otherwise the figure looks like a metronome
		In.Sit += FVector(0.f, 0.35f * Sway, 0.2f * FMath::Sin(2.f * CrankAngle));
		// 129.2: breathing out lowers the chest (never lifts it over the hold's angle, or the arms would not reach), and a
		// coasting rider moves on the saddle
		const float Breath = FMath::DegreesToRadians(FMath::Lerp(0.7f, 1.6f, FMath::Min(P.Effort, 1.f))) * P.Breath;
		In.TorsoPitch += Breath;
		In.Sit.Y += 1.2f * P.Shift;
		In.TorsoRoll = FMath::DegreesToRadians(0.6f) * Sway + FMath::DegreesToRadians(1.5f) * P.Shift;
		In.HeadYaw = P.HeadYaw;
		In.HeadRoll = P.HeadRoll;
		if (P.Stand > 0.f)
		{
			// Out of the saddle the hips go forward and up over the bottom bracket and sway with the pedal stroke, low
			// enough that the knee keeps a bend at the bottom (128.1: 10 cm higher the foot left the pedal)
			FInput Up = In;
			const FVector HipMid(2.f, 4.f * Sway, 104.f);
			// 129.2: the bike rocks away from the pushing leg under a body that stays upright, so the torso rolls against it
			Up.TorsoRoll = FMath::DegreesToRadians(-2.f) * Sway;
			OffSaddle(Rig, Up, HipMid, FMath::DegreesToRadians(15.f));
			Up.TorsoPitch += 0.3f * Breath; // the arms carry the chest here
			for (int32 i = 0; i < 2; ++i)
			{
				Up.KneePole[i] = HipMid + FVector(60.f, i ? 12.f : -12.f, -10.f);
			}
			In = Blend(In, Up, P.Stand);
		}
		const float Brake = P.Brake * (1.f - P.Tuck); // tucked, the hands are at the stem
		if (Brake > 0.f)
		{
			const float* Pull = BrakeCurl[uint8(WLBikeContacts::Grips[PoseGrip(Bike, Pose)].Pose)];
			for (int32 i = 0; i < 2 && Pull[0] > 0.f; ++i)
			{
				for (int32 f = 1; f < 3; ++f)
				{
					for (int32 j = 0; j < 3; ++j)
					{
						In.GripCurl[i][f][j] = FMath::Lerp(In.GripCurl[i][f][j], Pull[j], Brake);
					}
				}
			}
		}
		// 38.8: stopped, the rider leaves the saddle and stands over the bike with a foot on the road
		if (P.Stop <= 0.f)
		{
			return In;
		}
		FInput Astride = Stopped(Rig, Bike, P.StandSide, CrankAngle, SteerDeg, Pose);
		Astride.TorsoPitch += Breath;
		Astride.HeadYaw = P.HeadYaw;
		Astride.HeadRoll = P.HeadRoll;
		FInput Out = Blend(Astride, In, 1.f - StopPhase(P.Stop, 0.f, 0.6f));
		// 129.3: the stand foot on its own clock, in an arc out and over the pedal
		const int32 S = FMath::Clamp(P.StandSide, 0, 1);
		const float Foot = StopPhase(P.Stop, StopReady, 1.f);
		const float Off = FMath::Sin(UE_PI * Foot);
		const FVector Shift = FVector(-FMath::Clamp(P.PushBackCm, 0.f, 35.f) * Foot, 0.f, 0.f) + Off * FVector(0.f, S ? 4.f : -4.f, 4.f);
		Out.Ball[S] = FMath::Lerp(In.Ball[S], Astride.Ball[S], Foot) + Shift;
		Out.Ankle[S] = FMath::Lerp(In.Ankle[S], Astride.Ankle[S], Foot) + Shift;
		Out.KneePole[S] = FMath::Lerp(In.KneePole[S], Astride.KneePole[S], Foot);
		Out.FootFlat[S] = Foot;
		return Out;
	}

	bool Solve(const FRig& Rig, const FInput& In, TArray<FTransform>& OutLocal, TArray<FTransform>& OutBike)
	{
		const int32 Num = Rig.Num();
		OutLocal = Rig.RefLocal;
		// 38.7: an accessory that does not belong to this bike collapses into its bone. Written here in the
		// pose, so a level or figure swap cannot bring a hidden helmet back
		for (int32 a = 0; a < AccessoryCount; ++a)
		{
			const int32 i = Rig.Accessory[a];
			if (i != INDEX_NONE && (In.HiddenAccessories & (1 << a)))
			{
				OutLocal[i].SetScale3D(FVector::ZeroVector);
			}
		}
		// 38.12: the tail collapses the same way when the hairstyle is short or the TT helmet covers it
		if (!In.bPonytail)
		{
			for (const int32 Tail : Rig.Ponytail)
			{
				if (Tail != INDEX_NONE)
				{
					OutLocal[Tail].SetScale3D(FVector::ZeroVector);
				}
			}
		}
		OutBike.SetNumUninitialized(Num);
		auto ParentBike = [&](int32 i) -> const FTransform& { return Rig.Parent[i] < 0 ? In.MeshToBike : OutBike[Rig.Parent[i]]; };
		auto Rotate = [&](int32 i, const FQuat& Delta) { OutBike[i].SetRotation(Delta * OutBike[i].GetRotation()); };
		// Where a child sits under bone i as it is now; the children still hold their reference locals
		auto ChildAt = [&](int32 i, EBone C) { return OutBike[i].TransformPosition(OutLocal[Rig.Bones[C]].GetTranslation()); };
		// Turn bone i so the child at From points at Target; the twist stays as in the reference pose
		auto Aim = [&](int32 i, const FVector& From, const FVector& Target)
		{
			const FVector Root = OutBike[i].GetLocation();
			Rotate(i, FQuat::FindBetweenVectors(From - Root, Target - Root));
		};
		const FVector Side = FVector::YAxisVector;
		FVector Tip[4]; // where the hand or ankle has to land: arm left, arm right, leg left, leg right
		auto Limb = [&](int32 i, EBone Lower, EBone End, const FVector& Target, const FVector& Pole, int32 Chain)
		{
			const FVector LowerAt = ChildAt(i, Lower);
			const FVector EndAt = OutBike[i].TransformPosition(OutLocal[Rig.Bones[Lower]].TransformPosition(OutLocal[Rig.Bones[End]].GetTranslation()));
			FVector Joint;
			AnimationCore::SolveTwoBoneIK(OutBike[i].GetLocation(), LowerAt, EndAt, Pole, Target, Joint, Tip[Chain], false, 1.0, 1.0);
			Aim(i, LowerAt, Joint);
		};

		for (int32 i = 0; i < Num; ++i)
		{
			OutBike[i] = OutLocal[i] * ParentBike(i);
			if (Rig.Driven[i] < 0)
			{
				// 97.2: the drink drops the right shoulder forward and down: the clavicle turns towards it
				if (i == Rig.ClavicleR && In.ShoulderDrop > 0.f)
				{
					const FVector At = ChildAt(i, UpperR);
					Aim(i, At, At + DrinkShoulder * In.ShoulderDrop);
					OutLocal[i] = OutBike[i].GetRelativeTransform(ParentBike(i));
				}
				continue;
			}
			const EBone Bone = EBone(Rig.Driven[i]);
			switch (Bone)
			{
			case Pelvis: case Spine1: case Spine2: case Spine3: case Spine4:
			{
				Rotate(i, SpineTurn(Bone - Pelvis, In.TorsoPitch, In.TorsoRoll));
				if (Bone == Pelvis)
				{
					// 38.4: seated the pelvis goes where its ik_sit lands on the saddle, standing on the hip point
					const FVector Seat = Rig.SitBone == INDEX_NONE ? In.Hip
						: In.Sit - OutBike[i].TransformVector(Rig.RefLocal[Rig.SitBone].GetTranslation());
					OutBike[i].SetLocation(FMath::Lerp(In.Hip, Seat, In.SitAlpha));
				}
				break;
			}
			case Neck: case Head:
				// 97.2: the head's own tilt (the drink) is split over the two bones
				// 129.2: and so are its turn to the side and its tilt
				Rotate(i, FQuat(FVector::ZAxisVector, 0.5f * In.HeadYaw) * FQuat(FVector::XAxisVector, 0.5f * In.HeadRoll)
					* FQuat(Side, -(In.TorsoPitch * HeadCounter + 0.5f * In.HeadPitch)));
				break;
			case UpperL: case UpperR:
				Limb(i, Bone == UpperL ? LowerL : LowerR, Bone == UpperL ? HandL : HandR, In.Hand[Bone - UpperL], In.ArmPole[Bone - UpperL], Bone - UpperL);
				break;
			case LowerL: case LowerR:
				Aim(i, ChildAt(i, Bone == LowerL ? HandL : HandR), Tip[Bone - LowerL]);
				break;
			case ThighL: case ThighR:
				Limb(i, Bone == ThighL ? CalfL : CalfR, Bone == ThighL ? FootL : FootR, In.Ankle[Bone - ThighL], In.KneePole[Bone - ThighL], 2 + Bone - ThighL);
				break;
			case CalfL: case CalfR:
				Aim(i, ChildAt(i, Bone == CalfL ? FootL : FootR), Tip[2 + Bone - CalfL]);
				break;
			case FootL: case FootR:
				Aim(i, ChildAt(i, Bone == FootL ? BallL : BallR), In.Ball[Bone - FootL]);
				if (In.FootFlat[Bone - FootL] > 0.f)
				{
					OutBike[i].SetRotation(FQuat::Slerp(OutBike[i].GetRotation(), In.FootRot[Bone - FootL], In.FootFlat[Bone - FootL]));
				}
				break;
			default:
				continue; // hands and balls only mark the chain ends
			}
			OutLocal[i] = OutBike[i].GetRelativeTransform(ParentBike(i));
		}

		// 38.12: the ponytail. Each bone is carried by the spine bone its third of the strip lies over, so it
		// bends with the back and keeps its distance to the jersey. The ride's spring then turns the placed
		// tail rigidly about its root towards its tip; without a tip it stays as the spine carries it
		if (Rig.Ponytail[0] != INDEX_NONE && In.bPonytail)
		{
			const int32 P = Rig.Ponytail[0];
			const int32 Q = Rig.Ponytail[1];
			// UE's A * B applies A in B's frame, so the carry goes first and the spine bone is the parent
			OutBike[P] = Rig.PonytailCarry[0] * OutBike[Rig.Bones[Spine4]];
			OutBike[Q] = Rig.PonytailCarry[1] * OutBike[Rig.Bones[Spine3]];
			// 129.2: a head that turns takes the root along, the loose end only a part
			const FVector Neck0 = OutBike[Rig.Bones[Head]].GetLocation();
			const FVector FromHead = OutBike[P].GetLocation() - Neck0;
			const FVector Along = (FQuat(FVector::ZAxisVector, In.HeadYaw) * FQuat(FVector::XAxisVector, In.HeadRoll)).RotateVector(FromHead) - FromHead;
			OutBike[P].AddToTranslation(Along);
			OutBike[Q].AddToTranslation(0.4f * Along);
			const FVector Root = OutBike[P].GetLocation();
			const FVector Line = OutBike[Q].GetLocation() - Root;
			// A degenerate line has no direction to turn from, so the carried pose stays
			if (!In.PonytailTip.IsNearlyZero() && Line.SizeSquared() > 1e-4f)
			{
				const FQuat Turn = FQuat::FindBetweenVectors(Line, In.PonytailTip - Root);
				OutBike[P].SetRotation(Turn * OutBike[P].GetRotation());
				OutBike[Q] = FTransform(Turn * OutBike[Q].GetRotation(), Root + Turn.RotateVector(Line));
			}
			OutLocal[P] = OutBike[P].GetRelativeTransform(ParentBike(P));
			OutLocal[Q] = OutBike[Q].GetRelativeTransform(OutBike[P]);
		}

		// 105.1: the Santa hat. Its brim and the shell around the skull hang on acc_hat and stay with the head;
		// the two tip bones take the wind, so the whole hat does not lift off. A negative turn about the bike's
		// side axis lifts the tip that hangs beside the head back (positive drops it forward, as TorsoPitch
		// does), a turn about the up axis swings it sideways. A hidden hat is already collapsed to scale 0 on
		// acc_hat, so its tips are not touched
		if (Rig.Hat[0] != INDEX_NONE && !(In.HiddenAccessories & (1 << Hat)))
		{
			const int32 H0 = Rig.Hat[0];
			const int32 H1 = Rig.Hat[1];
			const float Back = -(In.HatBack + In.HatLift);
			const FQuat Wind(FVector::ZAxisVector, In.HatFlap);
			OutBike[H0] = OutLocal[H0] * ParentBike(H0);
			OutBike[H0].SetRotation(Wind * FQuat(Side, Back) * OutBike[H0].GetRotation());
			OutLocal[H0] = OutBike[H0].GetRelativeTransform(ParentBike(H0));
			// The second bone follows the first and takes a little more, so the tip curves instead of hinging
			OutBike[H1] = OutLocal[H1] * OutBike[H0];
			OutBike[H1].SetRotation(FQuat(FVector::ZAxisVector, In.HatFlap * 0.6f) * FQuat(Side, Back * 0.6f) * OutBike[H1].GetRotation());
			OutLocal[H1] = OutBike[H1].GetRelativeTransform(OutBike[H0]);
		}

		// 38.5: the hand takes the bar. It turns so the knuckles point along the grip and rolls so the palm
		// faces into it, the wrist lands where the palm's offset from the hand's origin puts it, and the
		// fingers curl towards the palm. A gesture keeps its own frame; only the fingers open
		for (int32 S = 0; S < 2 && In.bGrip; ++S)
		{
			const float W = FMath::Clamp(In.GripWeight[S], 0.f, 1.f);
			if (W <= 0.f || Rig.GripBone[S] == INDEX_NONE)
			{
				continue;
			}
			const int32 Hand = Rig.Bones[HandL + S], Upper = Rig.Bones[UpperL + S], Lower = Rig.Bones[LowerL + S];
			const FVector Offset = Rig.GripOffset[S];
			const FVector A = In.GripAlong[S].GetSafeNormal();
			const FVector Hand0 = OutBike[Hand].GetLocation(); // where the arm pass put the wrist
			FQuat HandRot = OutBike[Hand].GetRotation();
			FVector Wrist = In.Grip[S] - HandRot.RotateVector(Offset);
			auto Turn = [&](const FQuat& From)
			{
				// Knuckles along the bar, then the hand rolled until the palm faces into the grip
				FQuat R = FQuat::FindBetweenVectors(From.RotateVector(Rig.AimLocal[S]), A) * From;
				FVector N = R.RotateVector(Rig.PalmLocal[S]);
				FVector B = In.GripIn[S] - A * FVector::DotProduct(In.GripIn[S], A);
				N -= A * FVector::DotProduct(N, A);
				if (N.Normalize() && B.Normalize())
				{
					const float Angle = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(N, B), A), FVector::DotProduct(N, B));
					R = FQuat(A, Angle) * R;
				}
				return FQuat::Slerp(From, R, W);
			};
			// Puts the arm at Wrist: the upper aims at the elbow, the lower follows it there and aims the hand at
			// the tip. The lower has to be re-derived from the upper: solving only rotates bones, it never moves
			// a child to where its parent took it
			auto Place = [&](const FVector& Target)
			{
				Limb(Upper, EBone(LowerL + S), EBone(HandL + S), Target, In.ArmPole[S], S);
				OutLocal[Upper] = OutBike[Upper].GetRelativeTransform(ParentBike(Upper));
				OutBike[Lower] = OutLocal[Lower] * OutBike[Upper];
				Aim(Lower, ChildAt(Lower, EBone(HandL + S)), Tip[S]);
				OutLocal[Lower] = OutBike[Lower].GetRelativeTransform(OutBike[Upper]);
				OutBike[Hand] = OutLocal[Hand] * OutBike[Lower];
			};
			// The palm offset turns the wrist, the wrist turns the arm: iterate until the wrist settles
			FVector Last = Wrist;
			for (int32 Pass = 0; Pass < 8; ++Pass)
			{
				Place(FMath::Lerp(Hand0, Wrist, W));
				HandRot = Turn(OutBike[Hand].GetRotation());
				Last = Wrist;
				Wrist = In.Grip[S] - HandRot.RotateVector(Offset);
				if (FVector::Dist(Last, Wrist) < 0.01f)
				{
					break;
				}
			}
			// The last aim goes at the settled wrist, then the hand and the fingers
			Place(FMath::Lerp(Hand0, Wrist, W));
			OutBike[Hand].SetRotation(HandRot);
			OutLocal[Hand] = OutBike[Hand].GetRelativeTransform(OutBike[Lower]);
		}
		// Children of the arms now follow their bones (the hand, the fingers, ik_grip, the twist bones)
		for (int32 i = 0; i < Num && In.bGrip; ++i)
		{
			if (Rig.Driven[i] < 0)
			{
				OutBike[i] = OutLocal[i] * ParentBike(i);
			}
		}
		// 129.4: after the grip pass, which turns the upper arm again
		for (const FRig::FHalf& Half : Rig.Halves)
		{
			const FQuat Turn = OutLocal[Half.Of].GetRotation() * Rig.RefLocal[Half.Of].GetRotation().Inverse();
			OutLocal[Half.Bone].SetRotation(FQuat::Slerp(FQuat::Identity, Turn, 0.5f) * Rig.RefLocal[Half.Bone].GetRotation());
			OutBike[Half.Bone] = OutLocal[Half.Bone] * ParentBike(Half.Bone);
		}
		// 38.10: the rider's bottle. In the cage it stands where the frame's cage is; in the hand it is held at
		// its grip, 9 cm above its base. 97.2: placed from the solved hand, after the grip pass turned it: the
		// bottle's axis runs BottleOffset off ik_grip along the palm's normal, so the hand holds it on its
		// surface instead of the bottle running through the palm. The mesh is weighted to the bone, so placing
		// the bone moves the bottle rigidly: the resting bottle is turned from its own +Z to the axis and its
		// base put where it belongs
		if (Rig.BottleBone != INDEX_NONE)
		{
			const int32 B = Rig.BottleBone;
			FVector Axis = In.BottleAxis.GetSafeNormal();
			if (Axis.IsNearlyZero())
			{
				Axis = FVector::ZAxisVector;
			}
			FVector Base = In.BottleBase;
			if (In.Bottle == uint8(EBottle::Hand) && In.bGrip && Rig.GripBone[1] != INDEX_NONE)
			{
				FVector Normal = OutBike[Rig.Bones[HandR]].GetRotation().RotateVector(Rig.PalmLocal[1]);
				Normal = (Normal - Axis * FVector::DotProduct(Normal, Axis)).GetSafeNormal();
				Base = OutBike[Rig.GripBone[1]].GetLocation() + Normal * BottleOffset - Axis * BottleGrip;
			}
			const FQuat Turn = FQuat::FindBetweenNormals(FVector::ZAxisVector, Axis);
			// RestBike carries the mesh (MeshToBike), Place puts its base at Base turned onto the axis. UE's
			// A * B applies A in B's frame, so the rest goes first and Place is the parent: base = Base
			const FTransform RestBike = In.MeshToBike * Rig.BottleRest;
			const FTransform Place(Turn, Base - Turn.RotateVector(RestBike.GetLocation()));
			OutBike[B] = RestBike * Place;
			OutLocal[B] = OutBike[B].GetRelativeTransform(ParentBike(B));
		}
		// 38.5: every finger joint turns towards the palm normal: a fist around the bar, not a flat hand
		for (int32 S = 0; S < 2 && In.bGrip; ++S)
		{
			const float W = FMath::Clamp(In.FingerWeight[S], 0.f, 1.f);
			// 38.9: an action leaves single fingers out of the fist (thumb up, pointing index); Auto curls
			// every finger by the weight, as the grips do. A named pose runs even at weight 0: its angle
			// starts at the grip's curl, so the hand does not open and close again in one frame
			// 38.10: the shake hands hang open. FingerCurl is 0 there, so its weight is not the curl but
			// how far the straightening has come
			const bool bOpen = In.Fingers[S] == EFingerPose::Open;
			for (int32 f = 0; f < 5 && (W > 0.f || In.Fingers[S] != EFingerPose::Auto); ++f)
			{
				const float FingerW = bOpen ? W : W * FingerCurl(In.Fingers[S]);
				if (In.Fingers[S] == EFingerPose::Auto && FingerW <= 0.f)
				{
					continue; // the reference pose already stands in OutBike for this finger
				}
				for (int32 j = 0; j < 3; ++j)
				{
					const int32 B = Rig.Finger[S][f][j];
					if (B == INDEX_NONE)
					{
						continue;
					}
					OutBike[B] = OutLocal[B] * ParentBike(B);
					const FVector Dir = OutBike[B].GetRotation().RotateVector(Rig.FingerAim[S][f][j]);
					// 38.6: the thumb's rest pose points out of the palm plane, so curling it like another
					// finger left it hanging below the bar. Its base is aimed along the grip, a little towards
					// the bar's centre and towards the other hand; the two joints then bend to wrap the bar
					if (f == 0 && j == 0)
					{
						const FVector Inboard(0.f, S == 1 ? -1.f : 1.f, 0.f);
						// 89.1: only the level part of the knuckle line: a handshake grip points the hand down
						// over a forward bar, and the thumb lies on top of it, not along the fingers
						FVector Level(In.GripAlong[S].X, In.GripAlong[S].Y, 0.f);
						// 97.3: on a bar that sweeps back the knuckles point outwards; the thumb still runs inboard
						Level -= Inboard * FMath::Min(0.f, FVector::DotProduct(Level, Inboard));
						// 97.7: on the time trial extension's steep end the level part climbs the bar: the thumb's
						// axis ran 0.6 cm from the shifter's, through it, and 0.3 cm off the extension's surface (its
						// radius is 0.9). There it takes 0.4 of the knuckle direction itself, down included: the
						// first bone passes behind the bar just under the shifter, its axis 1.0 cm off the surface
						// (0.1 cm of skin gap), and Curl's aero row bends the rest forward round the inner side
						// (bike_contacts.py, Wattlands.Pose.Fit "aero thumb")
						Level = FMath::Lerp(Level, 0.4f * In.GripAlong[S], In.ThumbRound[S]);
						// 97.6: bike_contacts.py thumb() copies this aim for its shift paddle check
						FVector Want = (Level + 0.25f * In.GripIn[S] + 0.5f * Inboard).GetSafeNormal();
						// 54.6: the thumb up turns from that grip aim to straight up, a little towards the head,
						// as the gesture's weight comes in
						if (In.Fingers[S] == EFingerPose::ThumbUp)
						{
							Want = FMath::Lerp(Want, (FVector::ZAxisVector + 0.2f * In.GripIn[S]).GetSafeNormal(), FMath::Clamp(FingerW, 0.f, 1.f)).GetSafeNormal();
						}
						// 97.2: round the bottle the thumb lies along it towards the cap (against the fingers'
						// hinge, which points from the cap to the base), turning there as the hand closes
						else if (In.Fingers[S] == EFingerPose::Bottle)
						{
							const FVector Cap = -FVector::CrossProduct(In.GripAlong[S], In.GripIn[S]).GetSafeNormal();
							Want = FMath::Lerp(Want, (0.7f * Cap + 0.3f * In.GripIn[S]).GetSafeNormal(), FMath::Clamp(FingerW, 0.f, 1.f)).GetSafeNormal();
						}
						const FVector From = Dir.GetSafeNormal();
						// The grip aims the thumb while the hand holds the grip. A named pose keeps that aim at
						// full strength: its own weight only ramps in, and scaling the aim with it snapped the
						// thumb back towards its rest pose in the first frame (Wattlands.Pose.Continuity)
						// 54.6: an open hand lets go of that aim as it opens, back to the rest thumb, the way the
						// grip's curl faded when the wave and the victory still were Auto
						const float AimW = bOpen ? 1.f - FingerW : In.Fingers[S] != EFingerPose::Auto ? 1.f : FingerW;
						if (!From.IsNearlyZero() && !Want.IsNearlyZero())
						{
							const FQuat Turn = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(From, Want), AimW);
							OutBike[B].SetRotation(Turn * OutBike[B].GetRotation());
							OutLocal[B] = OutBike[B].GetRelativeTransform(OutBike[Rig.Parent[B]]);
						}
						continue;
					}
					// The fingers curl in one plane about the bar's axis (the way the knuckles point), so the
					// hinge stays put when a phalanx passes the palm normal; Dir x In flips there and made the
					// joint jump a whole bend in one frame
					const FVector Axis = FVector::CrossProduct(In.GripAlong[S], In.GripIn[S]);
					const FVector AxisDir = Axis.GetSafeNormal();
					if (Axis.SizeSquared() < 1e-6f || AxisDir.IsNearlyZero())
					{
						continue;
					}
					const bool bStraight = bOpen || (In.Fingers[S] == EFingerPose::ThumbUp && f == 0)
						|| (In.Fingers[S] == EFingerPose::Point && f == 1);
					// A named pose bends from the grip's curl towards the action's, so the change of the
					// finger pose rides along with the hand leaving the bar
					// 54.6: the curl counts from the hand's line; the first joint already bends by the rest pose's
					// own angle, so a curl of 0 is a finger straight along the hand and an open hand is flat
					// 128.2: the little finger is modelled spread out; closed like that it stuck out beside the bar
					// whatever its angles. It first turns in beside the ring finger; an open hand spreads it again
					if (f == 4 && j == 0)
					{
						const FVector From = Dir.GetSafeNormal();
						const FVector Beside = FVector::VectorPlaneProject(From, AxisDir).GetSafeNormal();
						const float CloseW = bOpen ? 1.f - FingerW : In.Fingers[S] != EFingerPose::Auto ? 1.f : FingerW;
						if (!From.IsNearlyZero() && !Beside.IsNearlyZero())
						{
							OutBike[B].SetRotation(FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(From, Beside), CloseW) * OutBike[B].GetRotation());
						}
					}
					const float RestDeg = j == 0 ? Rig.FingerRestBend[S][f] : 0.f;
					const float* Named = In.Fingers[S] != EFingerPose::Bottle ? ActionCurl : f == 0 ? BottleThumbCurl : BottleCurl;
					const float GripDeg = In.GripCurl[S][f][j];
					const float CurlDeg = (In.Fingers[S] == EFingerPose::Auto ? GripDeg
						: FMath::Lerp(GripDeg, bStraight ? 0.f : Named[j], FingerW)) - RestDeg;
					const float Angle = FMath::DegreesToRadians(In.Fingers[S] == EFingerPose::Auto ? CurlDeg * FingerW : CurlDeg);
					OutBike[B].SetRotation(FQuat(AxisDir, Angle) * OutBike[B].GetRotation());
					OutLocal[B] = OutBike[B].GetRelativeTransform(OutBike[Rig.Parent[B]]);
				}
			}
		}

		for (const FTransform& T : OutLocal)
		{
			if (T.ContainsNaN())
			{
				OutLocal = Rig.RefLocal;
				for (int32 i = 0; i < Num; ++i)
				{
					OutBike[i] = OutLocal[i] * ParentBike(i);
				}
				return false;
			}
		}
		return true;
	}

	FVector CarriedTailTip(const FRig& Rig, TArrayView<const FTransform> Bike, const FVector& Offset)
	{
		if (Rig.Ponytail[0] == INDEX_NONE || Bike.Num() != Rig.Num())
		{
			return FVector::ZeroVector;
		}
		// The tail as the spine carries it, before any turn towards a tip: the same two products Solve makes
		const FVector Root = (Rig.PonytailCarry[0] * Bike[Rig.Bones[Spine4]]).GetLocation();
		const FVector Mid = (Rig.PonytailCarry[1] * Bike[Rig.Bones[Spine3]]).GetLocation();
		// The split sits at a third of the strip's length, but the line is bent, so the chord from the split
		// to the tip is 2.62 times the chord from the nape to the split (measured 9.84 cm and 25.75 cm)
		return Mid + (Mid - Root) * 2.62f + Offset;
	}

	namespace
	{
		// 38.10, 97.2: the drink's timetable (WLPose.h ActivityReach/Grasp/Lift) in a 6.5-9 s run: the hand
		// leaves the bar for the cage, closes on the bottle, lifts it to the mouth, drinks and puts it back the
		// same way. The bottle travels up to 1.4 m and turns over the top on the way up, so the lift takes
		// 1.3 s to stay under 3 cm per 60 Hz frame on every figure; 1.8-4.3 s are left at the mouth.
		// 97.2: base to cap while drinking, as a pitch in the bike's XZ plane: 212 degrees (97.5: was 220) is the
		// cap 32 degrees below level pointing back into the mouth, the base up and ahead of the face, a little to
		// the left; the gulps tip it to 38. Steeper, the bottle and the hand stood in front of the glasses
		constexpr float DrinkPitchDeg = 212.f;
		constexpr float DrinkSide = -0.2f;
		constexpr float GulpDeg = 6.f; // each gulp tips the base this much higher

		// 97.2: two gulps in a short drink, three from 7.5 s; 0..1..0 over each gulp, 0 outside the window
		float GulpAt(float T, float Duration)
		{
			const float Start = ActivityReach + ActivityGrasp + ActivityLift;
			const float U = (T - Start) / FMath::Max(Duration - 2.f * Start, 0.01f);
			const int32 Gulps = Duration < 7.5f ? 2 : 3;
			return U > 0.f && U < 1.f ? FMath::Sin(UE_PI * FMath::Frac(U * Gulps)) : 0.f;
		}

		float Smooth(float X)
		{
			X = FMath::Clamp(X, 0.f, 1.f);
			return X * X * (3.f - 2.f * X);
		}

		// 38.10: the bottle travels over a metre between the cage and the mouth; the smoothstep's 1.5x peak put
		// its base over 3 cm per 60 Hz frame on the tallest figure. Half linear, half smooth: 1.25x at the peak
		float LiftEase(float X)
		{
			return 0.5f * FMath::Clamp(X, 0.f, 1.f) + 0.5f * Smooth(X);
		}

		float WrapPi(float A)
		{
			A = FMath::Fmod(A + UE_PI, 2.f * UE_PI);
			return (A < 0.f ? A + 2.f * UE_PI : A) - UE_PI;
		}
	}

	float ActivityLean(EActivity Activity, float Time, float Duration)
	{
		if (Activity != EActivity::Drink)
		{
			return 0.f;
		}
		// The timetable is symmetric: the way back is the way out, mirrored in time
		const float T = FMath::Min(FMath::Clamp(Time, 0.f, Duration), Duration - FMath::Clamp(Time, 0.f, Duration));
		const float LiftStart = ActivityReach + ActivityGrasp;
		if (T < ActivityReach)
		{
			return Smooth(T / ActivityReach);
		}
		// bent over the cage through the grasp, then the rider sits up with the bottle
		return 1.f - Smooth((T - LiftStart) / ActivityLift);
	}

	float ActivityHead(EActivity Activity, float Time, float Duration)
	{
		if (Activity != EActivity::Drink)
		{
			return 0.f;
		}
		// 97.2: a glance down at the cage, then up with the bottle until the chin is about 28 degrees up (97.5:
		// 18 hardly showed), a little more on each gulp; on the way back the head comes down early, in the first
		// 40 % of the lower
		const float Glance = FMath::DegreesToRadians(-8.f), Up = FMath::DegreesToRadians(28.f);
		const float T = FMath::Clamp(Time, 0.f, Duration);
		const float LiftStart = ActivityReach + ActivityGrasp, LiftEnd = LiftStart + ActivityLift;
		const float LowerStart = Duration - LiftEnd;
		if (T >= LiftEnd && T < LowerStart)
		{
			return Up + FMath::DegreesToRadians(2.f) * GulpAt(T, Duration);
		}
		if (T < ActivityReach || T > Duration - ActivityReach)
		{
			return Glance * Smooth(FMath::Min(T, Duration - T) / ActivityReach);
		}
		if (T < LiftStart || T > Duration - LiftStart)
		{
			return Glance;
		}
		if (T < LiftEnd)
		{
			const float U = (T - LiftStart) / ActivityLift;
			return Glance * (1.f - Smooth(U / 0.5f)) + Up * Smooth((U - 0.5f) / 0.5f);
		}
		const float V = (T - LowerStart) / ActivityLift;
		return Up * (1.f - Smooth(V / 0.4f)) + Glance * Smooth((V - 0.5f) / 0.5f);
	}

	FVector MouthPoint(const FRig& Rig, TArrayView<const FTransform> Bike, float HeadPitch)
	{
		// about 9 cm ahead of the head bone, a little below it: the lips of the figure. The rider looks
		// forward, so the direction does not follow the head's counter-rotation, only its own tilt (97.2;
		// + = chin up turns the lips up, as Solve turns the head). 97.2: 3.5 cm below, not 1: the -wlactivity=1
		// close-ups had the cap at the nose of both figures (each skeleton is fitted to its own body, so the
		// female's 4.4 cm lower mouth comes with a lower head bone; both caps sat the same)
		// ponytail: one offset for both figures, judged by eye in a close-up; per-figure offsets from
		// make_rider_model.py's mouth corners if a third figure differs
		return Bike[Rig.Bones[Head]].GetLocation() + FQuat(FVector::YAxisVector, -HeadPitch).RotateVector(FVector(9.f, 0.f, -3.5f));
	}

	float LeanFor(const FRig& Rig, TArrayView<const FTransform> Bike, const FVector& Grip)
	{
		const FVector Shoulder = Bike[Rig.Bones[UpperR]].GetLocation();
		const FVector Hip = Bike[Rig.Bones[Pelvis]].GetLocation();
		const float Arm = ArmLength(Rig);
		const FVector A = Shoulder - Hip, G = Grip - Hip;
		const float R = A.Size(), D = G.Size();
		if (R < 1.f || D < 1.f)
		{
			return 0.f;
		}
		// The pitch turns about the bike's side axis: an offset (x, 0, z) from the hip gains atan2(x, z)
		const float Phi = WrapPi(FMath::Atan2(G.X, G.Z) - FMath::Atan2(A.X, A.Z));
		const float CosMax = (R * R + D * D - FMath::Square(0.95f * Arm)) / (2.f * R * D);
		if (Phi <= 0.f || CosMax >= 1.f)
		{
			return 0.f;
		}
		return FMath::Max(0.f, Phi - FMath::Acos(FMath::Clamp(CosMax, -1.f, 1.f)));
	}

	float DrinkLean(const FRig& Rig, const FInput& Seated, const FVector& Grip, const FVector& BottleAxis,
		TArray<FTransform>& Local, TArray<FTransform>& Bike)
	{
		const FVector Wrist = DrinkPalm(Grip, BottleAxis, 0.f) + Seated.Hand[1] - Seated.Grip[1];
		const float Arm = ArmLength(Rig);
		float Lean = 0.f;
		for (int32 Pass = 0; Pass < 12; ++Pass)
		{
			FInput In = Seated;
			In.ShoulderDrop = 1.f; // the shoulder drops first, the lean covers the rest
			In.TorsoPitch += Lean;
			In.TorsoRoll += Lean > 0.f ? DrinkRoll : 0.f;
			if (!Solve(Rig, In, Local, Bike))
			{
				break;
			}
			// LeanFor pitches the shoulder rigidly about the hip; the spine bends over several bones, so the
			// last degree is checked on the solved shoulder with a little margin under LeanFor's 0.95
			const float More = LeanFor(Rig, Bike, Wrist);
			const float Reach = FVector::Dist(Bike[Rig.Bones[UpperR]].GetLocation(), Wrist) / FMath::Max(Arm, 1.f);
			if (More < FMath::DegreesToRadians(0.05f) && Reach <= 0.94f)
			{
				break;
			}
			Lean += FMath::Max(More, FMath::DegreesToRadians(0.5f));
		}
		return Lean;
	}

	FActivityPose ActivityPose(EActivity Activity, float Time, float Duration, const FActivityInput& In)
	{
		FActivityPose P;
		if (Activity == EActivity::None)
		{
			return P;
		}
		const float T = FMath::Clamp(Time, 0.f, Duration);
		if (Activity == EActivity::Shake)
		{
			// One arm hangs and shakes, then maybe the other one (97.1: after a regrip, never both). The hand is
			// 85 % of the arm below its shoulder (97.5: was 80, and 8 cm back and 14 out instead of 2 and 10: it
			// hung under the bar in front of the knee instead of beside the thigh) and swings sideways at about
			// 3.5 Hz, 7 cm peak to peak: faster or wider and the palm moves over 3 cm per 60 Hz frame while the arm
			// is still coming down
			const float Reach = 0.85f * FMath::Max(In.Reach, 1.f);
			const float Phase = 2.f * UE_PI * 3.5f * T;
			const float Swing = 3.5f * FMath::Sin(Phase);
			// 97.5: the loose wrist flops with the swing, the fingers trailing it by a quarter turn: about 20
			// degrees each way, 7 degrees and under 1 cm per frame at the palm
			const FQuat Flop(FVector::XAxisVector, -0.35f * FMath::Cos(Phase));
			// 97.1: one arm at a time: the second leaves the bar only after the first is back on it, so one hand
			// always holds the bike. Each hand crosses bar <-> hang over the whole Fade; Smooth clamps, so a
			// window is exactly 0 outside [A, B]
			const float F = FActivityClock::Fade;
			auto Window = [&](float A, float B) { return Smooth((T - A) / F) * (1.f - Smooth((T - (B - F)) / F)); };
			const float Half = 0.5f * FActivityClock::ShakeRegrip;
			P.Weight[1] = Window(0.f, In.bShakeOther ? In.ShakeSwitch - Half : Duration);
			P.Weight[0] = In.bShakeOther ? Window(In.ShakeSwitch + Half, Duration) : 0.f;
			for (int32 i = 0; i < 2; ++i)
			{
				if (P.Weight[i] <= 0.f)
				{
					continue;
				}
				const float Y = i ? 1.f : -1.f;
				P.Arm[i].Hand = In.Shoulder[i] + FVector(-8.f, 14.f * Y, -Reach) + FVector(0.f, Swing, 0.f);
				P.Arm[i].Pole = In.Shoulder[i] + FVector(-22.f, 28.f * Y, -30.f);
				P.Arm[i].Along = Flop.RotateVector(FVector(0.f, 0.f, -1.f));
				P.Arm[i].In = Flop.RotateVector(FVector(0.f, -Y, 0.f));
				P.Arm[i].bUsed = true;
				P.Fingers[i] = EFingerPose::Open;
				P.FingerWeight[i] = P.Weight[i];
			}
			// The bottle stays in its cage, lying the way the cage holds it: the frame's cage is tilted on
			// most bikes, and the default upright axis would lift the cap out of it
			P.BottleAxis = In.BottleAxis;
			return P;
		}

		if (Activity == EActivity::Wipe)
		{
			// 129.5: the back of the glove across mouth and cheek, from the left to the right, the elbow out in front
			const float F = FActivityClock::Fade;
			const float S = Smooth((T - 0.8f * F) / (Duration - 1.6f * F));
			P.Weight[1] = Smooth(T / F) * (1.f - Smooth((T - (Duration - F)) / F));
			P.Arm[1].Hand = In.Mouth + FVector(5.5f, FMath::Lerp(-2.f, 9.f, S), -1.f);
			P.Arm[1].Pole = In.Shoulder[1] + FVector(15.f, 45.f, -20.f);
			P.Arm[1].Along = FVector(0.1f, -0.9f, 0.4f).GetSafeNormal(); // knuckles across the face
			P.Arm[1].In = FVector(1.f, 0.f, 0.f); // the palm away from it
			P.Arm[1].bUsed = P.Weight[1] > 0.f;
			P.Fingers[1] = EFingerPose::Fist;
			P.FingerWeight[1] = P.Weight[1];
			P.BottleAxis = In.BottleAxis;
			return P;
		}

		// Drink: out of the cage, up to the mouth, two or three gulps, back into the cage
		const float LiftStart = ActivityReach + ActivityGrasp, LiftEnd = LiftStart + ActivityLift;
		const float LowerStart = Duration - LiftEnd, LowerEnd = Duration - LiftStart;
		const float ReturnStart = Duration - ActivityReach;
		const FVector Axis0 = In.BottleAxis.GetSafeNormal();
		// 97.2: the bottle tips over the top as one pitch in the bike's XZ plane, from the cage's tilt to the
		// drinking angle. 38.10's shortest arc between the two (164 degrees apart) laid it sideways across the
		// face and turned it about the cap at the lips, through the cheek
		const float Phi0 = FMath::Atan2(Axis0.Z, Axis0.X), Phi1 = FMath::DegreesToRadians(DrinkPitchDeg);
		auto AxisAt = [&](float S, float Extra)
		{
			const float Phi = FMath::Lerp(Phi0, Phi1, S) + Extra;
			return FVector(FMath::Cos(Phi), FMath::Lerp(Axis0.Y, DrinkSide, S), FMath::Sin(Phi)).GetSafeNormal();
		};
		// The palm at the mouth: the cap at the lips, the palm on the bottle's right (97.5: Under turns it below)
		auto AtMouth = [&](const FVector& A, float Under) { return DrinkPalm(In.Mouth - A * BottleToCap, A, 1.f, Under); };
		const FVector Cage = DrinkPalm(In.Grip, Axis0, 0.f);
		// 97.2: the lift at U (0 the cage, 1 the mouth): out of the cage along its axis past the lip, then a
		// curve that comes to the lips from ahead and above, cap first along the tipped bottle, so the cap
		// never passes under the chin; a little to the right on the way, past the top tube and clear of the
		// chest. The bottle starts turning once it is out (S) and arrives tipped
		float S = 0.f;
		float Under = 0.f; // 97.5: DrinkIn's: the palm turns under the bottle in the slow end of the lift
		float Level = 0.f; // DrinkIn's: the palm comes level on the way out of the cage, where the hand is slow;
		                   // with S, on top of the tip, the wrist moved over 3 cm per frame
		const FVector Out = Cage + Axis0 * 6.f;
		const FVector Ahead = AtMouth(AxisAt(1.f, 0.f), 1.f) - AxisAt(1.f, 0.f) * 20.f;
		auto Lift = [&](float U, FVector& Axis)
		{
			S = Smooth((U - 0.2f) / 0.8f);
			Under = Smooth((U - 0.6f) / 0.4f);
			Level = Smooth(U / 0.2f);
			Axis = AxisAt(S, 0.f);
			constexpr float OutU = 0.15f;
			if (U < OutU)
			{
				return FMath::Lerp(Cage, Out, U / OutU);
			}
			const float V = (U - OutU) / (1.f - OutU);
			// ponytail: the 20 cm lead and the side bump are tuned against Wattlands.Pose.Continuity's chin,
			// chest and thigh clearance on the male figure
			const FVector Curve = FMath::Lerp(FMath::Lerp(Out, Ahead, V), FMath::Lerp(Ahead, AtMouth(Axis, Under), V), V);
			return Curve + FVector(0.f, 9.f, 0.f) * FMath::Sin(UE_PI * V);
		};
		const float Gulp = GulpAt(T, Duration);
		FActionArm& Arm = P.Arm[1];
		FVector Axis = Axis0;
		if (T < ActivityReach)
		{
			Arm.Hand = FMath::Lerp(In.Palm[1], Cage, Smooth(T / ActivityReach));
		}
		else if (T < LiftStart || (T >= LowerEnd && T < ReturnStart))
		{
			Arm.Hand = Cage; // the hand closes on the bottle in the cage, or lets go of it there
		}
		else if (T < LiftEnd)
		{
			Arm.Hand = Lift(LiftEase((T - LiftStart) / ActivityLift), Axis);
		}
		else if (T < LowerStart)
		{
			S = 1.f;
			Under = 1.f;
			Level = 1.f;
			// the gulp tips the base up about the cap, which stays at the lips
			Axis = AxisAt(1.f, FMath::DegreesToRadians(GulpDeg) * Gulp);
			Arm.Hand = AtMouth(Axis, 1.f);
		}
		else if (T < LowerEnd)
		{
			Arm.Hand = Lift(1.f - LiftEase((T - LowerStart) / ActivityLift), Axis); // the lift backwards
		}
		else
		{
			Arm.Hand = FMath::Lerp(Cage, In.Palm[1], Smooth((T - ReturnStart) / ActivityReach));
		}
		// 97.2: the elbow goes from out and back (the reach to the cage) to below the hand, out and forward,
		// with the same S as the bottle's turn: the forearm turns from pointing down to pointing up with it
		Arm.Pole = Arm.Hand + FMath::Lerp(FVector(-20.f, 28.f, -8.f), FVector(5.f, 25.f, -30.f), S);
		// 97.2: the hand holds the bottle round its body: the palm faces it from the right and the fingers
		// curl about its axis (Along x In = -Axis: pinky towards the base, thumb towards the cap, as on the
		// flat bar, whose hinge points to the pinky); tilted down in the cage (DrinkIn)
		const FVector Palm = DrinkIn(Axis, Level, Under);
		Arm.In = Palm;
		Arm.Along = FVector::CrossProduct(Palm, -Axis).GetSafeNormal();
		Arm.bUsed = true;
		// The target is the bar's palm at both ends, so the weight only fades the hand's frame in and out of
		// the bottle's axis; at 0 the palm keeps the grip frame it has on the bar. It has to be complete
		// when the bottle changes hands — the reach puts the palm on the cage — or the bottle jumps from
		// the blended palm to the cage: a longer fade than the reach left it 6 cm short
		P.Weight[1] = Smooth(T / ActivityReach) * Smooth((Duration - T) / ActivityReach);
		P.Fingers[1] = EFingerPose::Bottle;
		// 97.2: the hand closes on the bottle at the end of the reach and in the grasp, not on the way there,
		// and squeezes a little on each gulp
		const float Close = FMath::Min(Smooth((T - (ActivityReach - 0.3f)) / (ActivityGrasp + 0.3f)),
			Smooth((Duration - T - (ActivityReach - 0.3f)) / (ActivityGrasp + 0.3f)));
		P.FingerWeight[1] = Close * (0.9f + 0.1f * Gulp);
		P.Lean = ActivityLean(Activity, T, Duration);
		P.HeadPitch = ActivityHead(Activity, T, Duration);
		P.Bottle = T >= LiftStart && T < LowerEnd ? uint8(EBottle::Hand) : uint8(EBottle::Holder);
		P.BottleAxis = Axis;
		return P;
	}

	namespace
	{
		// The seed decides the plan, so two riders of the same seed drink at the same times
		float Every(FRandomStream& Rng, float Min, float Max) { return FMath::Lerp(Min, Max, Rng.FRand()); }
	}

	void ApplyActivity(FInput& In, const FActivityPose& Act)
	{
		for (int32 i = 0; i < 2; ++i)
		{
			if (Act.Weight[i] <= 0.f || !Act.Arm[i].bUsed)
			{
				continue;
			}
			// 38.10: the drink takes the right arm, the shake the right and then, after a regrip, the left
			// (97.1). The activity's hand is the palm (the cage, the mouth), so the palm goes there and the
			// wrist keeps its offset to it: shifting the palm by the wrist's delta put it a wrist-to-palm off
			// the bottle's grip
			const FActionArm& Arm = Act.Arm[i];
			const float W = Act.Weight[i];
			In.Hand[i] += (Arm.Hand - In.Grip[i]) * W;
			In.Grip[i] = FMath::Lerp(In.Grip[i], Arm.Hand, W);
			const FVector Along = FMath::Lerp(In.GripAlong[i], Arm.Along, W);
			if (!Along.IsNearlyZero())
			{
				In.GripAlong[i] = Along.GetSafeNormal();
			}
			In.GripIn[i] = FMath::Lerp(In.GripIn[i], Arm.In, W);
			In.ThumbRound[i] *= 1.f - W;
			In.Fingers[i] = Act.Fingers[i];
			In.FingerWeight[i] = Act.FingerWeight[i];
			In.ArmPole[i] = FMath::Lerp(In.ArmPole[i], Arm.Pole, W);
		}
	}

	void FActivityClock::Seed(int32 Seed)
	{
		Rng.Initialize(Seed);
		DrinkLeft = Every(Rng, DrinkEveryMin, DrinkEveryMax);
		ShakeLeft = Every(Rng, ShakeEveryMin, ShakeEveryMax);
		WipeLeft = Every(Rng, WipeEveryMin, WipeEveryMax);
		bSeeded = true;
	}

	void FActivityClock::Start(EActivity New)
	{
		if (Activity != EActivity::None || New == EActivity::None || !bSeeded)
		{
			return;
		}
		Activity = New;
		Time = 0.f;
		if (New == EActivity::Drink)
		{
			Duration = Every(Rng, DrinkMin, DrinkMax);
			DrinkLeft = Every(Rng, DrinkEveryMin, DrinkEveryMax);
		}
		else if (New == EActivity::Wipe)
		{
			Duration = WipeSeconds;
			WipeLeft = Every(Rng, WipeEveryMin, WipeEveryMax);
		}
		else
		{
			Duration = Every(Rng, ShakeMin, ShakeMax); // one arm
			ShakeLeft = Every(Rng, ShakeEveryMin, ShakeEveryMax);
			bShakeOther = Rng.FRand() < 0.5f;
			if (bShakeOther)
			{
				Duration = 2.f * Duration + ShakeRegrip; // 97.1: concept 3.10, then the other arm, 3-4 s of its own
			}
			ShakeSwitch = 0.5f * Duration; // the middle of the regrip
		}
	}

	void FActivityClock::Tick(float DeltaSeconds, bool bAllowed, bool bReady)
	{
		if (!bSeeded)
		{
			return;
		}
		if (Activity != EActivity::None)
		{
			Time += DeltaSeconds;
			if (Time >= Duration)
			{
				Activity = EActivity::None;
				Time = 0.f;
			}
			return;
		}
		if (!bAllowed)
		{
			return;
		}
		DrinkLeft -= DeltaSeconds;
		ShakeLeft -= DeltaSeconds;
		WipeLeft -= DeltaSeconds;
		if (!bReady)
		{
			return;
		}
		Start(DrinkLeft <= 0.f ? EActivity::Drink : ShakeLeft <= 0.f ? EActivity::Shake
			: WipeLeft <= 0.f ? EActivity::Wipe : EActivity::None);
	}
}
