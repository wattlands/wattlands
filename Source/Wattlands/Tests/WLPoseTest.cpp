#include "WLPose.h"
#include "WLPhysics.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// A stick figure with the bone names of the rider: straight chains, no rotations in the reference pose
	struct FStick
	{
		TArray<FName> Names;
		TArray<int32> Parents;
		TArray<FTransform> Ref;

		int32 Add(const TCHAR* Name, int32 Parent, const FVector& Offset)
		{
			Names.Add(Name);
			Parents.Add(Parent);
			Ref.Add(FTransform(Offset));
			return Names.Num() - 1;
		}

		FStick()
		{
			const int32 Root = Add(TEXT("root"), INDEX_NONE, FVector::ZeroVector);
			const int32 Pelvis = Add(TEXT("pelvis"), Root, FVector(0.f, 0.f, 100.f));
			Add(TEXT("ik_sit"), Pelvis, FVector(-2.f, 0.f, -9.f));
			int32 Spine = Pelvis;
			for (const TCHAR* Name : { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04") })
			{
				Spine = Add(Name, Spine, FVector(0.f, 0.f, 10.f));
			}
			Add(TEXT("head"), Add(TEXT("neck_01"), Spine, FVector(0.f, 0.f, 8.f)), FVector(0.f, 0.f, 8.f));
			for (const float Y : { -1.f, 1.f })
			{
				const TCHAR* S = Y < 0.f ? TEXT("_l") : TEXT("_r");
				const int32 Upper = Add(*(FString(TEXT("upperarm")) + S), Spine, FVector(0.f, 20.f * Y, 0.f));
				Add(*(FString(TEXT("hand")) + S), Add(*(FString(TEXT("lowerarm")) + S), Upper, FVector(0.f, 34.f * Y, 0.f)), FVector(0.f, 32.f * Y, 0.f));
				const int32 Thigh = Add(*(FString(TEXT("thigh")) + S), Pelvis, FVector(0.f, 10.f * Y, 0.f));
				const int32 Foot = Add(*(FString(TEXT("foot")) + S), Add(*(FString(TEXT("calf")) + S), Thigh, FVector(0.f, 0.f, -45.f)), FVector(0.f, 0.f, -45.f));
				Add(*(FString(TEXT("ball")) + S), Foot, FVector(12.f, 0.f, -5.f));
			}
		}

		WLPose::FRig Rig() const { return WLPose::MakeRig(Names, Parents, Ref); }
	};

	// A seated posture on the hoods with the crank at 3 o'clock, for the stick figure (from before the bike fit)
	WLPose::FInput HoodsInput()
	{
		WLPose::FInput In;
		In.Hip = FVector(-18.f, 0.f, 106.f);
		In.TorsoPitch = FMath::DegreesToRadians(70.f);
		In.TorsoRoll = FMath::DegreesToRadians(0.6f);
		for (int32 i = 0; i < 2; ++i)
		{
			const float Y = i ? 1.f : -1.f;
			In.Hand[i] = FVector(56.f, 18.f * Y, 94.f);
			In.ArmPole[i] = In.Hand[i] + FVector(-25.f, 25.f * Y, -15.f);
			In.Ball[i] = FVector(i ? -17.f : 17.f, 10.f * Y, 33.f);
			In.Ankle[i] = In.Ball[i] + FVector(-14.f, 0.f, 7.f);
			In.KneePole[i] = In.Hip + FVector(60.f, 12.f * Y, -10.f);
		}
		return In;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseSolveTest, "Wattlands.Pose.Solve",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseSolveTest::RunTest(const FString& Parameters)
{
	// 38.1: hands, ankles and balls land on their targets, elbows and knees bend toward the poles, and the
	// local pose that goes to the component gives back the bike-space bones
	const FStick Stick;
	const WLPose::FRig Rig = Stick.Rig();
	TestTrue(TEXT("the stick figure makes a rig"), Rig.bValid);
	WLPose::FInput In = HoodsInput();
	In.MeshToBike = FTransform(FVector(0.f, 0.f, 2.f)); // a lifted mesh: the pelvis still lands on the hip point
	TArray<FTransform> Local, Bike;
	TestTrue(TEXT("solves"), WLPose::Solve(Rig, In, Local, Bike));
	TestEqual(TEXT("one local per bone"), Local.Num(), Rig.Num());
	auto At = [&](WLPose::EBone Bone) { return Bike[Rig.Bones[Bone]].GetLocation(); };
	TestTrue(TEXT("pelvis on the hip point"), At(WLPose::Pelvis).Equals(In.Hip, 0.01));
	for (int32 i = 0; i < 2; ++i)
	{
		TestTrue(TEXT("hand on the hood"), At(WLPose::EBone(WLPose::HandL + i)).Equals(In.Hand[i], 0.01));
		TestTrue(TEXT("ankle on its point"), At(WLPose::EBone(WLPose::FootL + i)).Equals(In.Ankle[i], 0.01));
		const FVector Foot = At(WLPose::EBone(WLPose::FootL + i));
		TestTrue(TEXT("foot points at the ball target"),
			FVector::DotProduct((At(WLPose::EBone(WLPose::BallL + i)) - Foot).GetSafeNormal(), (In.Ball[i] - Foot).GetSafeNormal()) > 0.9999);
		auto TowardPole = [&](WLPose::EBone Root, WLPose::EBone Joint, WLPose::EBone End, const FVector& Pole)
		{
			const FVector Mid = (At(Root) + At(End)) / 2.;
			return FVector::DotProduct(At(Joint) - Mid, Pole - Mid) > 0.;
		};
		TestTrue(TEXT("elbow bends toward its pole"), TowardPole(WLPose::EBone(WLPose::UpperL + i), WLPose::EBone(WLPose::LowerL + i),
			WLPose::EBone(WLPose::HandL + i), In.ArmPole[i]));
		TestTrue(TEXT("knee bends toward its pole"), TowardPole(WLPose::EBone(WLPose::ThighL + i), WLPose::EBone(WLPose::CalfL + i),
			WLPose::EBone(WLPose::FootL + i), In.KneePole[i]));
	}
	TestTrue(TEXT("torso leans forward"), At(WLPose::Spine4).X > At(WLPose::Pelvis).X + 20.);
	// 38.4: seated, the pelvis goes where its ik_sit lands on the saddle point
	WLPose::FInput Sitting = In;
	Sitting.Sit = FVector(-20.f, 0.f, 95.f);
	Sitting.SitAlpha = 1.f;
	WLPose::Solve(Rig, Sitting, Local, Bike);
	TestTrue(TEXT("ik_sit on the saddle point"), Bike[Rig.SitBone].GetLocation().Equals(Sitting.Sit, 0.01));
	for (int32 i = 0; i < Rig.Num(); ++i)
	{
		const FTransform Fk = Local[i] * (Rig.Parent[i] < 0 ? In.MeshToBike : Bike[Rig.Parent[i]]);
		TestTrue(TEXT("the local pose gives back the bike-space bones"), Fk.Equals(Bike[i], 0.001));
	}

	// NaN in, reference pose out; a skeleton without the driven bones makes no rig
	In.Hip.X = std::numeric_limits<double>::quiet_NaN();
	TestFalse(TEXT("NaN input is refused"), WLPose::Solve(Rig, In, Local, Bike));
	TestTrue(TEXT("and leaves the reference pose"), Local[Rig.Bones[WLPose::Pelvis]].Equals(Stick.Ref[Rig.Bones[WLPose::Pelvis]]));
	FStick Broken = Stick;
	Broken.Names[Rig.Bones[WLPose::CalfL]] = TEXT("knee_l");
	TestFalse(TEXT("a missing bone leaves the rig invalid"), Broken.Rig().bValid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseIdempotentTest, "Wattlands.Pose.Idempotent",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseIdempotentTest::RunTest(const FString& Parameters)
{
	// 38.1: the pose follows from the input alone. The arrays come back from the component every frame,
	// so what is in them before must not leak into the result.
	const WLPose::FRig Rig = FStick().Rig();
	const WLPose::FInput In = HoodsInput();
	TArray<FTransform> First, Bike;
	WLPose::Solve(Rig, In, First, Bike);
	TArray<FTransform> Again = First;
	for (FTransform& T : Again)
	{
		T.SetRotation(FQuat(FVector::XAxisVector, 1.0)); // stale pose from another frame
	}
	WLPose::Solve(Rig, In, Again, Bike);
	bool bSame = true;
	for (int32 i = 0; i < First.Num(); ++i)
	{
		bSame &= First[i].Equals(Again[i], 0.0);
	}
	TestTrue(TEXT("the same input gives the same pose, whatever was there before"), bSame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseRecentToleranceTest, "Wattlands.Pose.RecentTolerance",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseRecentToleranceTest::RunTest(const FString& Parameters)
{
	// 45.2: a rider drawn last frame counts as visible even when the renderer trails the game thread by more
	// than the one frame WasRecentlyRendered grants; at 2.4 fps the legs froze while the cranks kept turning
	TestEqual(TEXT("60 fps keeps the fixed window"), WLPose::RecentTolerance(1.f / 60.f), 0.2f);
	for (const float Fps : { 30.f, 10.f, 5.f, 3.f, 2.f })
	{
		const float Tolerance = WLPose::RecentTolerance(1.f / Fps);
		TestTrue(FString::Printf(TEXT("%.0f fps: %.2f s covers a frame of %.2f s"), Fps, Tolerance, 1.f / Fps),
			Tolerance > 1.f / Fps);
	}
	TestTrue(TEXT("2.5 fps leaves room for two frames of render lag"), WLPose::RecentTolerance(0.4f) >= 0.8f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseRemoteTest, "Wattlands.Pose.Remote",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseRemoteTest::RunTest(const FString& Parameters)
{
	// 38.2: a relay rider's gesture, frame by frame as TickRemote and TickPosture drive it. Before, its clock
	// never ran and the arm never left the bar. The relay shows the wave for 5 s (longer than a local one runs).
	constexpr float Dt = 1.f / 30.f;
	for (const bool bVictory : { false, true }) // 129.2: whose fade is longer
	{
		WLPose::FGestureClock Clock;
		bool bActive = false;
		float Last = 0.f, MaxStep = 0.f, FullAt = -1.f, GoneAt = -1.f;
		for (int32 Frame = 0; Frame < 8 * 30; ++Frame)
		{
			const float T = Frame * Dt;
			const bool bShown = T < 5.f;
			Clock.Follow(bShown);
			if (bShown && !bActive)
			{
				Clock.Start(false, bVictory);
				bActive = true;
			}
			bActive = bActive && Clock.Tick(Dt, false);
			const float Blend = bActive ? Clock.Blend() : 0.f;
			MaxStep = FMath::Max(MaxStep, FMath::Abs(Blend - Last));
			FullAt = FullAt < 0.f && Blend >= 1.f ? T : FullAt;
			GoneAt = GoneAt < 0.f && !bShown && !bActive ? T : GoneAt;
			TestTrue(TEXT("held at full while the relay shows it"), !(bShown && T > Clock.FadeTime + 1.5f * Dt) || Blend >= 1.f);
			Last = Blend;
		}
		// The fade is as long as the victory needs to keep its hand under 3 cm per frame; a frame of slack
		TestTrue(TEXT("the arm is up after the fade"), FullAt >= 0.f && FullAt <= Clock.FadeTime + Dt);
		TestTrue(TEXT("and down within a fade after the relay drops it"), GoneAt >= 5.f && GoneAt <= 5.f + Clock.FadeTime + 2.f * Dt);
		TestTrue(TEXT("never jumps"), MaxStep <= 1.25f * Dt / Clock.FadeTime + 0.01f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseFitTest, "Wattlands.Pose.Fit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseFitTest::RunTest(const FString& Parameters)
{
	// 38.4: the real figure on every bike (WLBikeContacts, from Scripts/bike_contacts.py): knee bend at the bottom
	// of the stroke 33-43 degrees, sit bones on the saddle, torso within 5 degrees of the bike's angle, hands at
	// the grips and feet on the pedals. The bike numbers assume the figure's measurements; this is where a
	// figure that no longer matches them shows.
	// 38.12: both figures ride every bike (Docs/konzept-fahrer.md 3.2). The female is a little shorter at the
	// same leg length, so a fit that only holds for the male shows here
	float PadReach = 0.f; // the clavicle-to-elbow reach the TT pad stack is built to: the first figure (male)
	// Clavicle plus upper arm is the chain from the shoulder girdle to the elbow, and that is what decides
	// how far the elbow sits below the shared pads. The rest translation of lowerarm_r is the upper arm,
	// so the sum is clavicle + upper arm, not upper arm + forearm
	auto ArmReach = [](const WLPose::FRig& R)
	{
		return R.RefLocal[R.Bones[WLPose::UpperR]].GetTranslation().Size()
			+ R.RefLocal[R.Bones[WLPose::LowerR]].GetTranslation().Size();
	};
	auto CheckFigure = [&](const TCHAR* Figure, const TCHAR* Path)
	{
		AddInfo(FString::Printf(TEXT("figure %s"), Figure));
		const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Path);
		if (!TestNotNull(FString::Printf(TEXT("%s rider is imported (Scripts/build_all.sh)"), Figure), Mesh))
		{
			return;
		}
		const WLPose::FRig Rig = WLPose::MakeRig(Mesh->GetRefSkeleton());
		if (!TestTrue(FString::Printf(TEXT("%s: the figure makes a rig with ik_sit"), Figure), Rig.bValid && Rig.SitBone != INDEX_NONE))
		{
			return;
		}
		if (PadReach == 0.f)
		{
			PadReach = ArmReach(Rig); // the male, whose arm the cockpit's pads are built for
		}
		// 54.6: the palm in the rest pose stands square on the hand's plane — the plane the fingers and the
		// knuckle line span — and on the side the thumb bends to. Before, it lay nearly along the knuckle
		// line (0.97), and every grip held the hand rolled onto its thumb side
		{
			TArray<FTransform> Rest;
			Rest.SetNum(Rig.Num());
			for (int32 i = 0; i < Rig.Num(); ++i)
			{
				Rest[i] = Rig.RefLocal[i] * (Rig.Parent[i] < 0 ? FTransform::Identity : Rest[Rig.Parent[i]]);
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FTransform& Hand = Rest[Rig.Bones[WLPose::HandL + Side]];
				auto Joint = [&](int32 f, int32 j) { return Rest[Rig.Finger[Side][f][j]].GetLocation(); };
				const FVector Palm = Hand.GetRotation().RotateVector(Rig.PalmLocal[Side]);
				const FVector Aim = Hand.GetRotation().RotateVector(Rig.AimLocal[Side]);
				const FVector Knuckles = (Joint(1, 0) - Joint(4, 0)).GetSafeNormal();
				const float AlongLine = FMath::Abs(FVector::DotProduct(Palm, Knuckles));
				const float AlongAim = FMath::Abs(FVector::DotProduct(Palm, Aim));
				// The thumb's second joint is required for the palm side (MakeRig skips the hand without it)
				TestTrue(FString::Printf(TEXT("%s side %d: the thumb has a second joint"), Figure, Side),
					Rig.Finger[Side][0][1] != INDEX_NONE);
				if (Rig.Finger[Side][0][1] == INDEX_NONE)
				{
					continue;
				}
				const float ThumbIn = FVector::DotProduct(Joint(0, 1) - Joint(2, 0), Palm);
				AddInfo(FString::Printf(TEXT("%s side %d rest palm: %.3f along the knuckles, %.3f along the fingers, thumb %.1f cm in front"),
					Figure, Side, AlongLine, AlongAim, ThumbIn));
				TestTrue(FString::Printf(TEXT("%s side %d: the palm has a direction"), Figure, Side), Palm.IsNormalized());
				TestTrue(FString::Printf(TEXT("%s side %d: the palm is square to the knuckle line, %.3f"), Figure, Side, AlongLine), AlongLine < 0.01f);
				TestTrue(FString::Printf(TEXT("%s side %d: the palm is square to the fingers, %.3f"), Figure, Side, AlongAim), AlongAim < 0.01f);
				TestTrue(FString::Printf(TEXT("%s side %d: the thumb bends to the palm side, %.1f cm"), Figure, Side, ThumbIn), ThumbIn > 2.f);
				// 97.3: the grips are derived for this hand (Scripts/bike_contacts.py): the knuckle of every finger
				// across the knuckle line from ik_grip, where the finger check below finds that finger's bar. A hand
				// that changes in make_rider_model.py moves the fingers off the bars the grips were placed for
				{
					const FVector Line = (Knuckles - Aim * FVector::DotProduct(Knuckles, Aim)).GetSafeNormal();
					const FVector GripAt = Rest[Rig.GripBone[Side]].GetLocation();
					for (int32 f = 1; f < 5; ++f)
					{
						const float Across = FVector::DotProduct(Joint(f, 0) - GripAt, Line);
						AddInfo(FString::Printf(TEXT("%s side %d finger %d knuckle %.2f cm across from ik_grip"), Figure, Side, f, Across));
						TestTrue(FString::Printf(TEXT("%s side %d finger %d: knuckle %.2f cm across, grips assume %.1f"), Figure, Side, f, Across, WLBikeContacts::HandKnuckles[f - 1]),
							FMath::Abs(Across - WLBikeContacts::HandKnuckles[f - 1]) <= 0.5f);
					}
				}
				// Independent of the thumb: the relaxed fingers bend into the palm. A palm along the knuckle
				// line or on the back of the hand leaves this near 0 or negative
				for (int32 f = 1; f < 5; ++f)
				{
					const float Bend = Rig.FingerRestBend[Side][f];
					TestTrue(FString::Printf(TEXT("%s side %d finger %d: rest bend %.1f deg into the palm"), Figure, Side, f, Bend),
						Bend > 30.f && Bend < 75.f);
				}
			}
		}
		TArray<FTransform> Local, Bike;
		// 97.3: the fingers close round the bar of this bike and hold, independent of the arm's reach. Each finger is
		// measured at its own station: the bar's centre under its knuckle (WLBikeContacts FGrip::Fingers, steered,
		// moved with the hand's solved palm) with the tangent through the neighbouring stations, so the curved drops
		// and the city bar count too. Its middle and last joints and its tip within 2 cm of that station must lie
		// 0.4-1.6 cm outside the bar's outline in their direction (FBarAt::Reach: round bars, the aero wing that reaches
		// 2.5 cm forward, the ergonomic grip's wing behind the bar) — not in it, not floating off it (a finger is about 1.7 cm thick).
		// Every finger needs a point there. The hood is exempt: index and middle finger reach forward to the lever.
		// Worst is the largest miss in cm (0 = every point in the band)
		auto Wrap = [&](const WLBikeContacts::FBike& B, int32 Pose, int32 Side, float Steer, const WLPose::FInput& In, float& Worst)
		{
			const WLBikeContacts::FGrip& G = WLBikeContacts::Grips[WLPose::PoseGrip(B, Pose)];
			if (G.Pose == WLBikeContacts::EGripPose::Hood || Rig.GripBone[Side] == INDEX_NONE)
			{
				return; // 97.4: every other grip, the city bike's too, is measured
			}
			const float Y = Side ? 1.f : -1.f;
			const FRotator Turn(0.f, Steer, 0.f);
			const FVector Pivot(WLBikeContacts::SteerPivotX, 0.f, WLBikeContacts::SteerPivotZ);
			const FVector Delta = Bike[Rig.GripBone[Side]].GetLocation() - In.Grip[Side];
			const FVector Wrist = WLPose::PoseWrist(B, Pose, Side == 1);
			FVector At[4];
			for (int32 k = 0; k < 4; ++k)
			{
				const WLBikeContacts::FBarAt& F = G.Fingers[k];
				At[k] = Pivot + Turn.RotateVector(Wrist + FVector(F.X, Y * F.Y, F.Z) - Pivot) + Delta;
			}
			float Near = 1e9f, Far = -1e9f;
			FString Each; // steer 0, right hand: every finger's points over the surface, for tuning WLPose's curl
			for (int32 f = 1; f < 5; ++f)
			{
				const int32 k = f - 1;
				const WLBikeContacts::FBarAt& F = G.Fingers[k];
				const FVector Ax = (At[FMath::Min(k + 1, 3)] - At[FMath::Max(k - 1, 0)]).GetSafeNormal();
				const FVector Up = (FVector::UpVector - Ax * Ax.Z).GetSafeNormal();
				FVector Front = FVector::CrossProduct(Up, Ax).GetSafeNormal();
				Front *= Front.X < 0.f ? -1.f : 1.f;
				const int32 J1 = Rig.Finger[Side][f][1], J2 = Rig.Finger[Side][f][2];
				int32 Points = 0;
				if (J1 != INDEX_NONE && J2 != INDEX_NONE)
				{
					const FVector P1 = Bike[J1].GetLocation(), P2 = Bike[J2].GetLocation();
					// no tip bone: the last phalanx is about 0.8 of the middle one
					const FVector Tip = P2 + Bike[J2].GetRotation().RotateVector(Rig.FingerAim[Side][f][2]) * 0.8f * FVector::Dist(P1, P2);
					// 128.2: the little finger closes round the bar like its neighbours, it does not stick out along it
					if (f == 4)
					{
						const float Out = FMath::RadiansToDegrees(FMath::Asin(FMath::Abs(FVector::DotProduct((Tip - Bike[Rig.Finger[Side][f][0]].GetLocation()).GetSafeNormal(), Ax))));
						TestTrue(FString::Printf(TEXT("%s pose %d side %d, steer %.0f: little finger %.0f deg along the bar"), B.Model, Pose, Side, Steer, Out), Out <= 20.f);
					}
					for (const FVector& P : { P1, P2, Tip })
					{
						const FVector D = P - At[k];
						const float Along = FVector::DotProduct(D, Ax);
						if (FMath::Abs(Along) > 2.f)
						{
							continue;
						}
						const FVector R = D - Ax * Along;
						const float Dist = R.Size();
						// the outline along R, between the two reaches of the section either side of it
						float Angle = FMath::Atan2(FVector::DotProduct(R, Up), FVector::DotProduct(R, Front)) / (0.25f * UE_PI);
						Angle += Angle < 0.f ? 8.f : 0.f;
						const int32 i = FMath::Min(int32(Angle), 7);
						const float Gap = Dist - FMath::Lerp(F.Reach[i], F.Reach[(i + 1) % 8], Angle - i);
						Each += FString::Printf(TEXT(" %d:%.1f"), f, Gap);
						Near = FMath::Min(Near, Gap);
						Far = FMath::Max(Far, Gap);
						++Points;
					}
				}
				TestTrue(FString::Printf(TEXT("%s pose %d side %d, steer %.0f: finger %d has %d points at its station"), B.Model, Pose, Side, Steer, f, Points), Points >= (f == 4 ? 3 : 1));
			}
			Worst = FMath::Max(Worst, FMath::Max(0.4f - Near, Far - 1.6f));
			if (Steer == 0.f && Side == 1)
			{
				AddInfo(FString::Printf(TEXT("%s pose %d fingers over the bar's surface (want 0.4-1.6):%s"), B.Model, Pose, *Each));
			}
			TestTrue(FString::Printf(TEXT("%s pose %d side %d, steer %.0f: fingers %.2f-%.2f cm over the bar's surface, want 0.4-1.6"),
				B.Model, Pose, Side, Steer, Near, Far), Near >= 0.4f && Far <= 1.6f);
		};
		for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
		{
			for (int32 Side = 0; Side < 2; ++Side)
			{
				// This leg's pedal at 6 o'clock
				const WLPose::FInput In = WLPose::Seated(Rig, B, -UE_HALF_PI - Side * UE_PI);
				TestTrue(FString::Printf(TEXT("%s solves"), B.Model), WLPose::Solve(Rig, In, Local, Bike));
				auto At = [&](int32 Bone) { return Bike[Rig.Bones[Bone]].GetLocation(); };
				const FVector Hip = At(WLPose::ThighL + Side), Knee = At(WLPose::CalfL + Side), Ankle = At(WLPose::FootL + Side);
				const float Bend = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct((Knee - Hip).GetSafeNormal(), (Ankle - Knee).GetSafeNormal())));
				TestTrue(FString::Printf(TEXT("%s: knee bend %.1f at the bottom, 33-43"), B.Model, Bend), Bend >= 33.f && Bend <= 43.f);
				TestTrue(FString::Printf(TEXT("%s: ankle %.1f cm off its point"), B.Model, FVector::Dist(Ankle, In.Ankle[Side])),
					FVector::Dist(Ankle, In.Ankle[Side]) <= 1.f);
				TestTrue(FString::Printf(TEXT("%s: ball of the foot %.1f cm off the pedal"), B.Model, FVector::Dist(At(WLPose::BallL + Side), In.Ball[Side])),
					FVector::Dist(At(WLPose::BallL + Side), In.Ball[Side]) <= 1.f);
				TestTrue(FString::Printf(TEXT("%s: sit bones %.1f cm off the saddle"), B.Model, FVector::Dist(Bike[Rig.SitBone].GetLocation(), In.Sit)),
					FVector::Dist(Bike[Rig.SitBone].GetLocation(), In.Sit) <= 1.f);
				const float Torso = WLPose::TorsoDeg(Rig, Bike);
				TestTrue(FString::Printf(TEXT("%s: torso %.1f, bike %.1f"), B.Model, Torso, B.TorsoDeg), FMath::Abs(Torso - B.TorsoDeg) <= 5.f);
				// 38.5: the palm (ik_grip) sits on the grip; the wrist follows behind it, not onto the bar
				TestTrue(FString::Printf(TEXT("%s: ik_grip in the hand"), B.Model), Rig.GripBone[Side] != INDEX_NONE);
				// The grips turn with the bar; the palm stays on the grip at full lock either way
				float WorstPalm = 0.f, WorstTip = 0.f, WorstSide = 1e9f, WorstWrap = 0.f;
				const WLPose::FInput Straight = WLPose::Seated(Rig, B, -UE_HALF_PI - Side * UE_PI);
				for (const float Steer : { 0.f, 8.f, -8.f })
				{
					const WLPose::FInput Turned = WLPose::Seated(Rig, B, -UE_HALF_PI - Side * UE_PI, Steer);
					TestTrue(FString::Printf(TEXT("%s solves at %.0f degrees"), B.Model, Steer), WLPose::Solve(Rig, Turned, Local, Bike));
					const float Off = FVector::Dist(Bike[Rig.GripBone[Side]].GetLocation(), Turned.Grip[Side]);
					WorstPalm = FMath::Max(WorstPalm, Off);
					TestTrue(FString::Printf(TEXT("%s side %d, steer %.0f: palm %.2f cm off the grip"), B.Model, Side, Steer, Off), Off <= 1.f);
					// The bar really turns: without this the palm check above would hold for any steering
					const float Moved = FVector::Dist(Straight.Grip[Side], Turned.Grip[Side]);
					TestTrue(FString::Printf(TEXT("%s side %d: grip moves %.1f cm at %.0f degrees"), B.Model, Side, Moved, Steer),
						Steer == 0.f ? Moved < 0.1f : Moved > 1.f);
					// The fingers close around the bar: the last joint of the middle finger turns into the palm.
					// Its own rotation never moves the bone's head, so the direction it points is what to measure.
					// A joint aimed backwards measures a negative number here
					const int32 Tip = Rig.Finger[Side][2][2];
					if (!TestTrue(FString::Printf(TEXT("%s: middle fingertip bone"), B.Model), Tip != INDEX_NONE))
					{
						return; // no bone to measure; the test already failed
					}
					const FVector TipDir = Bike[Tip].GetRotation().RotateVector(Rig.FingerAim[Side][2][2]);
					const float IntoPalm = FVector::DotProduct(TipDir, Turned.GripIn[Side]);
					const float TipOff = FVector::Dist(Bike[Tip].GetLocation(), Turned.Grip[Side]);
					WorstTip = FMath::Max(WorstTip, TipOff);
					WorstSide = FMath::Min(WorstSide, IntoPalm);
					// 97.3: or past it: round a flat grip the fingers wrap on until the tip points back at the palm
					const float Back = -FVector::DotProduct(TipDir, Turned.GripAlong[Side].GetSafeNormal());
					TestTrue(FString::Printf(TEXT("%s side %d, steer %.0f: last finger joint turns %.2f into the palm, %.2f back"), B.Model, Side, Steer, IntoPalm, Back),
						IntoPalm > 0.05f || Back > 0.3f);
					Wrap(B, 0, Side, Steer, Turned, WorstWrap);
				}
				AddInfo(FString::Printf(TEXT("%s %s side %d: fingers at most %.2f cm off the bar's band"), Figure, B.Model, Side, WorstWrap));
				{
					// 129.3: how far the wrist bends back between forearm and knuckles, the bar straight; it was up to 60 degrees
					WLPose::Solve(Rig, Straight, Local, Bike);
					const FVector Fore = (Bike[Rig.Bones[WLPose::HandL + Side]].GetLocation() - Bike[Rig.Bones[WLPose::LowerL + Side]].GetLocation()).GetSafeNormal();
					const float Wrist = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(Fore, Bike[Rig.Bones[WLPose::HandL + Side]].GetRotation().RotateVector(Rig.AimLocal[Side]))));
					TestTrue(FString::Printf(TEXT("%s %s side %d: wrist bent %.0f deg"), Figure, B.Model, Side, Wrist), Wrist <= 48.f);
				}
				AddInfo(FString::Printf(TEXT("%s side %d: palm at most %.2f cm off, last finger joint at most %.1f cm off, %.2f into the palm"), B.Model, Side, WorstPalm, WorstTip, WorstSide));
				const int32 T0 = Rig.Finger[Side][0][0], T2 = Rig.Finger[Side][0][2];
				if (T0 != INDEX_NONE && T2 != INDEX_NONE)
				{
					const FVector Dir = (Bike[T2].GetLocation() - Bike[T0].GetLocation()).GetSafeNormal();
					const float Inboard = -Dir.Y * (Side ? 1.f : -1.f);
					AddInfo(FString::Printf(TEXT("%s side %d: thumb %.2f up, %.2f inboard"), B.Model, Side, Dir.Z, Inboard));
					TestTrue(FString::Printf(TEXT("%s side %d: thumb %.2f up and %.2f inboard, not down or out"), B.Model, Side, Dir.Z, Inboard),
						Dir.Z >= 0.3f || Inboard >= 0.2f);
					TestTrue(FString::Printf(TEXT("%s side %d: thumb not hanging down, %.2f"), B.Model, Side, Dir.Z), Dir.Z >= -0.35f);
				}
			}
			// 38.6: every further hand position of this bike (tops, drops, aero): the palm sits on its grip at
			// standstill and at full lock, and on the time trial bike the elbows rest on the aero pads
			for (int32 Pose = 1; Pose < WLPose::PoseCount(B); ++Pose)
			{
				float WorstWrap = 0.f;
				for (const float Steer : { -8.f, 0.f, 8.f })
				{
					const WLPose::FInput P = WLPose::Seated(Rig, B, -UE_HALF_PI, Steer, Pose);
					TestTrue(FString::Printf(TEXT("%s pose %d solves"), B.Model, Pose), WLPose::Solve(Rig, P, Local, Bike));
					for (int32 Side = 0; Side < 2; ++Side)
					{
						TestTrue(FString::Printf(TEXT("%s pose %d: ik_grip in the hand"), B.Model, Pose), Rig.GripBone[Side] != INDEX_NONE);
						const float Off = FVector::Dist(Bike[Rig.GripBone[Side]].GetLocation(), P.Grip[Side]);
						TestTrue(FString::Printf(TEXT("%s pose %d side %d, steer %.0f: palm %.2f cm off the grip"), B.Model, Pose, Side, Steer, Off), Off <= 1.f);
						Wrap(B, Pose, Side, Steer, P, WorstWrap);
						// 38.6: the thumb lies along the grip towards the other hand or points up — never down,
						// the way a hand holding a bar does not. The rest pose put it out of the palm plane, so
						// Solve aims its base; this measures the thumb on the solved figure
						const int32 T0 = Rig.Finger[Side][0][0], T2 = Rig.Finger[Side][0][2];
						if (T0 != INDEX_NONE && T2 != INDEX_NONE)
						{
							const FVector Dir = (Bike[T2].GetLocation() - Bike[T0].GetLocation()).GetSafeNormal();
							const float Inboard = -Dir.Y * (Side ? 1.f : -1.f);
							AddInfo(FString::Printf(TEXT("%s pose %d side %d: thumb %.2f up, %.2f inboard"), B.Model, Pose, Side, Dir.Z, Inboard));
							TestTrue(FString::Printf(TEXT("%s pose %d side %d: thumb %.2f up and %.2f inboard, not down or out"), B.Model, Pose, Side, Dir.Z, Inboard),
								Dir.Z >= 0.3f || Inboard >= 0.2f);
							TestTrue(FString::Printf(TEXT("%s pose %d side %d: thumb not hanging down, %.2f"), B.Model, Pose, Side, Dir.Z), Dir.Z >= -0.35f);
						}
					}
				}
				AddInfo(FString::Printf(TEXT("%s %s pose %d: fingers at most %.2f cm off the bar's band"), Figure, B.Model, Pose, WorstWrap));
				// 38.6: every hold brings its own torso angle, and the figure comes out at it — the drops and the
				// aero extensions lean lower than the hoods, the tops a little higher. The aero hold only counts
				// if it is measured on the solved figure, not merely stored (the pose is what the render shows)
				const WLPose::FInput TorsoIn = WLPose::Seated(Rig, B, -UE_HALF_PI, 0.f, Pose);
				WLPose::Solve(Rig, TorsoIn, Local, Bike);
				const float Torso = WLPose::TorsoDeg(Rig, Bike);
				const float Want = WLPose::PoseTorsoDeg(B, Pose);
				AddInfo(FString::Printf(TEXT("%s pose %d: torso %.1f deg, wants %.1f"), B.Model, Pose, Torso, Want));
				TestTrue(FString::Printf(TEXT("%s pose %d: torso %.1f vs %.1f"), B.Model, Pose, Torso, Want), FMath::Abs(Torso - Want) <= 1.5f);
				if (WLBikeContacts::Grips[WLPose::PoseGrip(B, Pose)].Pose == WLBikeContacts::EGripPose::Top) // 97.3: a row per bike and hold
				{
					TestTrue(FString::Printf(TEXT("%s pose %d: the tops sit a little higher"), B.Model, Pose), Want >= WLPose::PoseTorsoDeg(B, 0));
				}
				else
				{
					TestTrue(FString::Printf(TEXT("%s pose %d: the hold leans lower than the default"), B.Model, Pose), Want < WLPose::PoseTorsoDeg(B, 0));
				}
				if (WLBikeContacts::Grips[WLPose::PoseGrip(B, Pose)].Pose == WLBikeContacts::EGripPose::Aero)
				{
					// The arm rests on the pad: the pad top is where the skin touches, the forearm bone runs
					// one forearm radius above it (BONE_RADIUS lowerarm in make_rider_model.py)
					const WLPose::FInput P = WLPose::Seated(Rig, B, -UE_HALF_PI, 0.f, Pose);
					WLPose::Solve(Rig, P, Local, Bike);
					// 97.7: the right thumb's joints and tip in bike space (cm), for bike_contacts.py's THUMBS model
					FString Thumb;
					for (int32 j = 0; j < 3; ++j)
					{
						const int32 J = Rig.Finger[1][0][j];
						if (J != INDEX_NONE)
						{
							const FVector At = Bike[J].GetLocation();
							Thumb += FString::Printf(TEXT(" (%.2f %.2f %.2f)"), At.X, At.Y, At.Z);
						}
					}
					const int32 T1 = Rig.Finger[1][0][1], T2 = Rig.Finger[1][0][2];
					if (T1 != INDEX_NONE && T2 != INDEX_NONE)
					{
						const FVector Tip = Bike[T2].GetLocation() + Bike[T2].GetRotation().RotateVector(Rig.FingerAim[1][0][2])
							* 0.8f * FVector::Dist(Bike[T1].GetLocation(), Bike[T2].GetLocation());
						Thumb += FString::Printf(TEXT(" tip (%.2f %.2f %.2f)"), Tip.X, Tip.Y, Tip.Z);
					}
					// and the index finger's joints, which the thumb's tip must not go through
					Thumb += TEXT(" index");
					for (int32 j = 0; j < 3; ++j)
					{
						const int32 J = Rig.Finger[1][1][j];
						if (J != INDEX_NONE)
						{
							const FVector At = Bike[J].GetLocation();
							Thumb += FString::Printf(TEXT(" (%.2f %.2f %.2f)"), At.X, At.Y, At.Z);
						}
					}
					const FVector Palm = Bike[Rig.GripBone[1]].GetLocation();
					AddInfo(FString::Printf(TEXT("%s %s aero thumb:%s palm (%.2f %.2f %.2f) target (%.2f %.2f %.2f)"), Figure, B.Model, *Thumb,
						Palm.X, Palm.Y, Palm.Z, P.Grip[1].X, P.Grip[1].Y, P.Grip[1].Z));
					const FVector Elbow = Bike[Rig.Bones[WLPose::LowerR]].GetLocation();
					const float Over = Elbow.Z - B.PadZ - 3.5f; // cm above the pad, minus the forearm's half thickness
					const float Side = Elbow.Y - B.PadY, Fore = Elbow.X - B.PadX;
					AddInfo(FString::Printf(TEXT("%s aero: elbow %.1f cm over the pad, %.1f cm sideways, %.1f cm ahead"), B.Model, Over, Side, Fore));
					// 128.3: the arm is bent over the pad, not stretched to it (it was 39 degrees)
					const FVector Shoulder = Bike[Rig.Bones[WLPose::UpperR]].GetLocation(), Wrist = Bike[Rig.Bones[WLPose::HandR]].GetLocation();
					const float ElbowDeg = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct((Elbow - Shoulder).GetSafeNormal(), (Wrist - Elbow).GetSafeNormal())));
					TestTrue(FString::Printf(TEXT("%s %s: aero elbow bent %.0f deg"), Figure, B.Model, ElbowDeg), ElbowDeg >= 70.f && ElbowDeg <= 100.f);
					TestTrue(FString::Printf(TEXT("%s: forearm at most 1 cm over the pad, %.1f"), B.Model, Over), Over <= 1.f);
					// The pads are one fixed part of the shared cockpit, built to the male arm. A figure with a
					// shorter arm reaches the extensions with its elbow that much lower and sinks into the pad;
					// a per-figure pad stack would fix it (review finding, deferred). Allow exactly that deficit
					const float Deficit = FMath::Max(0.f, PadReach - ArmReach(Rig));
					TestTrue(FString::Printf(TEXT("%s: forearm not in the pad, %.1f (%.1f allowed for the arm)"), B.Model, Over, Deficit),
						Over >= -1.f - Deficit);
					TestTrue(FString::Printf(TEXT("%s: elbow over the pad, %.1f cm sideways"), B.Model, Side), FMath::Abs(Side) <= 4.f);
					TestTrue(FString::Printf(TEXT("%s: elbow on the pad, %.1f cm off"), B.Model, Fore), FMath::Abs(Fore) <= 6.f);
				}
			}
			// 38.5: a raised waving hand as AWLBike::UpdatePose sets it (the wave target and its pole): the hand
			// keeps its frame after it leaves the bar, so the palm faces forward (129.2) and the fingers open. Before,
			// the frame faded with the grip and the palm turned wherever the arm's roll left it
			const WLPose::FInput Seated = WLPose::Seated(Rig, B, 0.f);
			const WLPose::FActionPose P = WLPose::ActionPose(WLPose::EAction::Wave, Seated.Hand[1],
				Seated.GripAlong[1], Seated.GripIn[1], 0.7f);
			WLPose::FInput Wave = Seated;
			Wave.Hand[1] = P.Arm[1].Hand;
			Wave.ArmPole[1] = P.Arm[1].Pole;
			Wave.Grip[1] += P.Arm[1].Hand - Seated.Hand[1]; // the palm target goes with the hand
			Wave.GripAlong[1] = P.Arm[1].Along; // fingers up
			Wave.GripIn[1] = P.Arm[1].In;
			Wave.Fingers[1] = P.Fingers; // 54.6: an open hand waves, flat along the hand
			Wave.FingerWeight[1] = 1.f;
			TestTrue(FString::Printf(TEXT("%s: the wave solves"), B.Model), WLPose::Solve(Rig, Wave, Local, Bike));
			const FVector Palm = Bike[Rig.Bones[WLPose::HandR]].GetRotation().RotateVector(Rig.PalmLocal[1]);
			const float Out = FVector::DotProduct(Palm, FVector::XAxisVector);
			// The knuckles point up and the palm square forward: the wave is that frame
			const FVector Aim = Bike[Rig.Bones[WLPose::HandR]].GetRotation().RotateVector(Rig.AimLocal[1]);
			const float Up = FVector::DotProduct(Aim, FVector::ZAxisVector);
			AddInfo(FString::Printf(TEXT("%s wave: palm %.4f forward, knuckles %.4f up"), B.Model, Out, Up));
			TestTrue(FString::Printf(TEXT("%s: the waving palm faces forward, %.4f"), B.Model, Out), Out > 0.99f);
			TestTrue(FString::Printf(TEXT("%s: the waving knuckles point up, %.4f"), B.Model, Up), Up > 0.99f);
			TestTrue(FString::Printf(TEXT("%s: the waving palm reaches its target, %.1f cm off"), B.Model,
				FVector::Dist(Bike[Rig.GripBone[1]].GetLocation(), Wave.Grip[1])),
				FVector::Dist(Bike[Rig.GripBone[1]].GetLocation(), Wave.Grip[1]) <= 1.f);
			// 54.6: the waving hand is open: every finger's first bone lies along the hand, not bent in by the
			// rest pose's 49-55 degrees
			for (int32 f = 1; f < 5; ++f)
			{
				const FVector Bone = Bike[Rig.Finger[1][f][1]].GetLocation() - Bike[Rig.Finger[1][f][0]].GetLocation();
				const float Bend = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Bone, Palm), FVector::DotProduct(Bone, Aim)));
				TestTrue(FString::Printf(TEXT("%s: waving finger %d lies along the hand, %.1f deg"), B.Model, f, Bend), FMath::Abs(Bend) < 5.f);
			}
			// 54.6: the thumb up as AWLBike sets it: the thumb stands up out of a fist that faces the head
			const WLPose::FActionPose T = WLPose::ActionPose(WLPose::EAction::ThumbUp, Seated.Hand[1],
				Seated.GripAlong[1], Seated.GripIn[1], 0.f);
			WLPose::FInput Thumb = Seated;
			Thumb.Hand[1] = T.Arm[1].Hand;
			Thumb.ArmPole[1] = T.Arm[1].Pole;
			Thumb.Grip[1] += T.Arm[1].Hand - Seated.Hand[1];
			Thumb.GripAlong[1] = T.Arm[1].Along;
			Thumb.GripIn[1] = T.Arm[1].In;
			Thumb.Fingers[1] = T.Fingers;
			Thumb.FingerWeight[1] = 1.f;
			TestTrue(FString::Printf(TEXT("%s: the thumb up solves"), B.Model), WLPose::Solve(Rig, Thumb, Local, Bike));
			const FVector ThumbLine = Bike[Rig.Finger[1][0][2]].GetLocation() - Bike[Rig.Finger[1][0][0]].GetLocation();
			const float ThumbUp = FVector::DotProduct(ThumbLine.GetSafeNormal(), FVector::ZAxisVector);
			const FVector Palm2 = Bike[Rig.Bones[WLPose::HandR]].GetRotation().RotateVector(Rig.PalmLocal[1]);
			const float FistIn = FVector::DotProduct(Palm2, T.Arm[1].In);
			AddInfo(FString::Printf(TEXT("%s thumb up: thumb %.2f up, palm %.2f towards the head"), B.Model, ThumbUp, FistIn));
			TestTrue(FString::Printf(TEXT("%s: the thumb points up, %.2f"), B.Model, ThumbUp), ThumbUp > 0.7f);
			// The thumb's last bone too, not only the aimed base, and the four fingers close into the palm:
			// a fist curled sideways or over its own top fails here
			const int32 ThumbTip = Rig.Finger[1][0][2];
			const float TipUp = FVector::DotProduct(Bike[ThumbTip].GetRotation().RotateVector(Rig.FingerAim[1][0][2]).GetSafeNormal(), FVector::ZAxisVector);
			TestTrue(FString::Printf(TEXT("%s: the thumb's tip points up, %.2f"), B.Model, TipUp), TipUp > 0.7f);
			// The relaxed rest hand already bends its fingers in by about 50 degrees, so the fist is measured by
			// how far each finger's last bone has turned from the hand's line: about 53 degrees at rest, past
			// 120 only when the finger rolls into a fist (a tip's depth on the palm side cannot tell, a fist
			// curls past it)
			const FVector Aim2 = Bike[Rig.Bones[WLPose::HandR]].GetRotation().RotateVector(Rig.AimLocal[1]);
			for (int32 f = 1; f < 5; ++f)
			{
				const int32 Last = Rig.Finger[1][f][2];
				const FVector Dir = Bike[Last].GetRotation().RotateVector(Rig.FingerAim[1][f][2]).GetSafeNormal();
				const float Turned = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Dir, Aim2), -1.f, 1.f)));
				TestTrue(FString::Printf(TEXT("%s: finger %d closes into the fist, last bone %.0f deg from the hand's line"), B.Model, f, Turned),
					Turned > 120.f);
				// ... in the plane of the hand's line and the palm: a finger curled sideways leans along the knuckles
				const FVector Knuckles = (Bike[Rig.Finger[1][1][0]].GetLocation() - Bike[Rig.Finger[1][4][0]].GetLocation()).GetSafeNormal();
				TestTrue(FString::Printf(TEXT("%s: finger %d curls in the hand's plane, %.2f along the knuckles"), B.Model, f, FVector::DotProduct(Dir, Knuckles)),
					FMath::Abs(FVector::DotProduct(Dir, Knuckles)) < 0.5f);
			}
			TestTrue(FString::Printf(TEXT("%s: the fist faces the head, %.2f"), B.Model, FistIn), FistIn > 0.99f);
		}
	};
	CheckFigure(TEXT("male"), TEXT("/Game/Rider/rider_male_high/SkeletalMeshes/rider_male_high.rider_male_high"));
	CheckFigure(TEXT("female"), TEXT("/Game/Rider/rider_female_high/SkeletalMeshes/rider_female_high.rider_female_high"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseActionsTest, "Wattlands.Pose.Actions",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseActionsTest::RunTest(const FString& Parameters)
{
	// 38.9: the five actions of Docs/konzept-fahrer.md 3.10, ids 1-5 as they go over the wire
	using WLPose::EAction;
	using WLPose::EFingerPose;
	TestEqual(TEXT("thumb up is id 1"), int32(EAction::ThumbUp), 1);
	TestEqual(TEXT("wave is id 2"), int32(EAction::Wave), 2);
	TestEqual(TEXT("elbow is id 3"), int32(EAction::Elbow), 3);
	TestEqual(TEXT("victory is id 4"), int32(EAction::Victory), 4);
	TestEqual(TEXT("point is id 5"), int32(EAction::Point), 5);
	TestEqual(TEXT("five actions"), WLPose::ActionCount, int32(EAction::Point));

	// The bar hand the actions start from
	const FVector Hand(56.f, 18.f, 94.f), Along(1.f, 0.f, 0.f), In(0.f, 0.f, -1.f);
	auto Pose = [&](EAction Action, float Time) { return WLPose::ActionPose(Action, Hand, Along, In, Time); };
	TestFalse(TEXT("no action leaves the bar"), Pose(EAction::None, 0.f).Arm[0].bUsed || Pose(EAction::None, 0.f).Arm[1].bUsed);

	// Every action takes the right hand off the bar so the gesture reads from the camera behind, and no
	// two actions put it in the same place
	TArray<FVector> Targets;
	for (const EAction Action : { EAction::ThumbUp, EAction::Wave, EAction::Elbow, EAction::Victory, EAction::Point })
	{
		const WLPose::FActionPose P = Pose(Action, 0.5f);
		const FString Name = FString::Printf(TEXT("action %d"), int32(Action));
		TestTrue(*FString::Printf(TEXT("%s uses the right arm"), *Name), P.Arm[1].bUsed);
		TestTrue(*FString::Printf(TEXT("%s leaves the bar (%.0f cm)"), *Name, FVector::Dist(P.Arm[1].Hand, Hand)),
			FVector::Dist(P.Arm[1].Hand, Hand) >= 15.f);
		for (const FVector& Other : Targets)
		{
			TestTrue(*FString::Printf(TEXT("%s is apart from the actions before (%.0f cm)"), *Name, FVector::Dist(P.Arm[1].Hand, Other)),
				FVector::Dist(P.Arm[1].Hand, Other) >= 10.f);
		}
		Targets.Add(P.Arm[1].Hand);
	}

	// The hand frames: knuckles up for the raised gestures, the palms of the victory forward so the rider
	// behind the line sees them, the pointing hand down at the road
	// 54.6: the thumb up holds its knuckles forward and up, so the thumb stands on top of the fist
	TestEqual(TEXT("thumb up: knuckles forward and up"), Pose(EAction::ThumbUp, 0.f).Arm[1].Along, FVector(1.f, 0.f, 1.f).GetSafeNormal());
	TestEqual(TEXT("wave: fingers up"), Pose(EAction::Wave, 0.f).Arm[1].Along, FVector(0.f, 0.f, 1.f));
	TestTrue(TEXT("victory: palm forward"), Pose(EAction::Victory, 0.f).Arm[1].In.X > 0.99f);
	TestTrue(TEXT("point: fingers forward and down"), Pose(EAction::Point, 0.f).Arm[1].Along.X > 0.5f && Pose(EAction::Point, 0.f).Arm[1].Along.Z < 0.f);
	// The elbow gesture lifts the hand in off the bar and throws the elbow out to the side: the bent arm
	// is what makes it read, a straight arm at the bar hides the elbow
	const WLPose::FActionPose Elbow = Pose(EAction::Elbow, 0.f);
	TestTrue(TEXT("elbow: the hand rises off the bar"), Elbow.Arm[1].Hand.Z > Hand.Z + 15.f);
	TestTrue(TEXT("elbow: the pole sits far outboard"), Elbow.Arm[1].Pole.Y > Hand.Y + 50.f);
	// The flare itself is measured on the solved elbow in Wattlands.Pose.Continuity: the pole alone would
	// only repeat the offset above

	// The wave swings: 129.2: the hand goes from side to side over a still elbow
	float Low = 1e9f, High = -1e9f;
	for (int32 i = 0; i < 60; ++i)
	{
		const float Side = Pose(EAction::Wave, i / 60.f * UE_TWO_PI / 9.f).Arm[1].Hand.Y;
		Low = FMath::Min(Low, Side);
		High = FMath::Max(High, Side);
	}
	TestTrue(TEXT("the wave swings 8 cm to each side"), High - Low >= 14.f);
	TestEqual(TEXT("the wave: the elbow stays"), Pose(EAction::Wave, 0.1f).Arm[1].Pole, Pose(EAction::Wave, 0.4f).Arm[1].Pole);

	// The victory is the only two-armed action: both arms up in a V, mirrored, and the torso sits up
	const WLPose::FActionPose Victory = Pose(EAction::Victory, 0.f);
	TestTrue(TEXT("victory: both arms"), Victory.Arm[0].bUsed && Victory.Arm[1].bUsed);
	TestEqual(TEXT("victory: the arms mirror about the centre line"), Victory.Arm[0].Hand, FVector(Victory.Arm[1].Hand.X, -Victory.Arm[1].Hand.Y, Victory.Arm[1].Hand.Z));
	TestTrue(TEXT("victory: arms above the shoulders"), Victory.Arm[0].Hand.Z > 150.f && Victory.Arm[1].Hand.Z > 150.f);
	TestTrue(TEXT("victory: the rider sits up"), Victory.Upright >= 1.f);
	TestTrue(TEXT("only the victory sits up"), Pose(EAction::Wave, 0.f).Upright == 0.f && Pose(EAction::ThumbUp, 0.f).Upright == 0.f);

	// The finger poses: a thumb up with a closed hand, a pointing index, an open hand for the rest
	TestTrue(TEXT("thumb up: the thumb shows"), Pose(EAction::ThumbUp, 0.f).Fingers == EFingerPose::ThumbUp);
	TestTrue(TEXT("point: the index shows"), Pose(EAction::Point, 0.f).Fingers == EFingerPose::Point);
	// 54.6: the wave and the victory open the hand flat; the elbow keeps the grip's curl, which the blend
	// fades out into the rest pose's relaxed hand
	TestTrue(TEXT("wave: open hand"), Pose(EAction::Wave, 0.f).Fingers == EFingerPose::Open);
	TestTrue(TEXT("victory: open hands"), Pose(EAction::Victory, 0.f).Fingers == EFingerPose::Open);
	TestTrue(TEXT("elbow: the grip's curl fades"), Pose(EAction::Elbow, 0.f).Fingers == EFingerPose::Auto);
	TestEqual(TEXT("an open hand stays straight"), WLPose::FingerCurl(EFingerPose::Open), 0.f);
	for (const EFingerPose Closed : { EFingerPose::Auto, EFingerPose::Fist, EFingerPose::ThumbUp, EFingerPose::Point })
	{
		TestEqual(TEXT("every closed hand curls its fingers"), WLPose::FingerCurl(Closed), 1.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseScheduleTest, "Wattlands.Pose.Schedule",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseScheduleTest::RunTest(const FString& Parameters)
{
	// 38.6: the rules of Docs/konzept-fahrer.md 3.8 on the bar kinds
	using WLBikeContacts::EGripPose;
	// Road bike: hoods by default, the tops on a climb at moderate load, the drops under hard effort or on
	// a fast descent, and the drops out of the saddle in a sprint. A calm ride leaves the hold to the habit
	TestEqual(TEXT("calm on the flat: no rule"), WLPose::GripRule(EGripPose::Hood, 30.f, 0.f, 200.f, 250.f, false), -1);
	TestEqual(TEXT("climb: tops"), WLPose::GripRule(EGripPose::Hood, 15.f, 7.f, 220.f, 250.f, false), 1);
	TestEqual(TEXT("hard effort: drops"), WLPose::GripRule(EGripPose::Hood, 35.f, 0.f, 330.f, 250.f, false), 2);
	TestEqual(TEXT("descent: drops"), WLPose::GripRule(EGripPose::Hood, 50.f, -5.f, 0.f, 250.f, false), 2);
	TestEqual(TEXT("sprint: drops"), WLPose::GripRule(EGripPose::Hood, 40.f, 0.f, 450.f, 250.f, true), 2);
	// A hard climb keeps the drops: the effort rule comes first
	TestEqual(TEXT("hard climb: drops"), WLPose::GripRule(EGripPose::Hood, 12.f, 8.f, 340.f, 250.f, false), 2);
	TestEqual(TEXT("climb out of the saddle: hoods"), WLPose::GripRule(EGripPose::Hood, 12.f, 9.f, 260.f, 250.f, true), 0); // 129.2
	// Time trial bike: the extensions over 25 km/h on flat to gentle ground, the base bar otherwise
	TestEqual(TEXT("time trial fast: aero"), WLPose::GripRule(EGripPose::AeroEnd, 38.f, 1.f, 220.f, 250.f, false), 1);
	TestEqual(TEXT("time trial slow: base bar"), WLPose::GripRule(EGripPose::AeroEnd, 20.f, 1.f, 120.f, 250.f, false), 0);
	TestEqual(TEXT("time trial climb: base bar"), WLPose::GripRule(EGripPose::AeroEnd, 30.f, 6.f, 250.f, 250.f, false), 0);
	// Flat grips never change: no rule on any ride
	TestEqual(TEXT("flat grips keep their hold on a climb"), WLPose::GripRule(EGripPose::Flat, 12.f, 10.f, 500.f, 250.f, true), -1);
	TestEqual(TEXT("flat grips keep their hold on a descent"), WLPose::GripRule(EGripPose::Flat, 60.f, -8.f, 0.f, 250.f, false), -1);
	// The habit changes every 3 to 10 minutes
	for (const float R : { 0.f, 0.25f, 0.5f, 0.75f, 1.f })
	{
		const float Interval = WLPose::GripInterval(R);
		TestTrue(FString::Printf(TEXT("habit interval %.0f s in 180-600"), Interval), Interval >= 180.f && Interval <= 600.f);
	}
	TestTrue(TEXT("the interval grows with the random value"), WLPose::GripInterval(0.f) < WLPose::GripInterval(1.f));
	// The key cycles the holds of this bike back to the first
	TestEqual(TEXT("one hold stays"), WLPose::GripNext(0, 1), 0);
	TestEqual(TEXT("hoods -> tops"), WLPose::GripNext(0, 3), 1);
	TestEqual(TEXT("tops -> drops"), WLPose::GripNext(1, 3), 2);
	TestEqual(TEXT("drops -> hoods"), WLPose::GripNext(2, 3), 0);
	TestEqual(TEXT("base bar -> aero"), WLPose::GripNext(0, 2), 1);
	TestEqual(TEXT("aero -> base bar"), WLPose::GripNext(1, 2), 0);
	// The header's own poses match the rule's indices: road bikes have the tops and drops, the time trial
	// bike the extensions
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		const int32 Count = WLPose::PoseCount(B);
		const EGripPose Kind = WLPose::GripKind(B);
		TestEqual(*FString::Printf(TEXT("%s: holds"), B.Model), Count, Kind == EGripPose::Hood ? 3 : (Kind == EGripPose::AeroEnd ? 2 : 1));
		for (int32 Pose = 1; Pose < Count; ++Pose)
		{
			const EGripPose Grip = WLBikeContacts::Grips[WLPose::PoseGrip(B, Pose)].Pose; // 97.3: the index is a row, not the kind
			TestTrue(*FString::Printf(TEXT("%s pose %d: %d is tops, drops or aero"), B.Model, Pose, int32(Grip)),
				Grip == EGripPose::Top || Grip == EGripPose::Drop || Grip == EGripPose::Aero);
		}
	}
	// 38.6: the hold schedule itself (WLPose::FGripClock), which AWLBike::TickGrip only feeds: seeded habit,
	// the 1.5 s dwell on a rule, the 0.5 s blend, and the three minutes key L holds
	{
		WLPose::FGripClock Clock;
		Clock.Seed(7, 3);
		TestTrue(TEXT("the clock seeds a habit"), Clock.bSeeded && Clock.Habit >= 0 && Clock.Habit < 3);
		TestTrue(TEXT("the first habit change comes in 3-10 min"), Clock.HabitLeft >= 180.f && Clock.HabitLeft <= 600.f);
		const int32 Held = Clock.Pose;
		const int32 Rule = WLPose::GripNext(Held, 3);
		for (int32 i = 0; i < 14; ++i)
		{
			Clock.Tick(0.1f, Rule, 3);
		}
		TestEqual(TEXT("a rule waits the dwell"), Clock.Pose, Held);
		Clock.Tick(0.1f, Rule, 3);
		TestEqual(TEXT("after 1.5 s the rule takes the hold"), Clock.Pose, Rule);
		TestTrue(TEXT("the change starts to blend"), Clock.Blend > 0.f && Clock.Blend < 0.5f);
		for (int32 i = 0; i < 5; ++i)
		{
			Clock.Tick(0.1f, Rule, 3);
		}
		TestTrue(TEXT("the blend is on its way"), Clock.Blend < 1.f);
		for (int32 i = 0; i < 4; ++i)
		{
			Clock.Tick(0.1f, Rule, 3);
		}
		TestTrue(TEXT("the blend arrives within a second"), Clock.Blend >= 1.f);
	}
	{
		WLPose::FGripClock Clock;
		Clock.Seed(11, 3);
		Clock.Choose(3);
		const int32 Chosen = Clock.Pose;
		TestEqual(TEXT("the key moves one hold on"), Chosen, WLPose::GripNext(0, 3));
		const int32 Other = WLPose::GripNext(Chosen, 3);
		for (int32 i = 0; i < 175; ++i)
		{
			Clock.Tick(1.f, Other, 3);
		}
		TestEqual(TEXT("the choice holds against the schedule"), Clock.Pose, Chosen);
		for (int32 i = 0; i < 6; ++i)
		{
			Clock.Tick(1.f, Other, 3);
		}
		TestEqual(TEXT("after three minutes the schedule wins again"), Clock.Pose, Other);
	}
	{
		// A calm flat ride: the rider shows his own habit within the first seconds, and it is the one the seed
		// drew, so a screenshot of such a ride is reproducible
		WLPose::FGripClock Clock;
		int32 Seed = 0;
		do // 129.2: three of four seeds draw the hoods
		{
			Clock.Seed(++Seed, 3);
		} while (Clock.Habit == 0 && Seed < 100);
		const int32 First = Clock.Habit;
		// A seed that drew the default hold would pass this test without the habit ever being shown
		TestNotEqual(TEXT("the seed draws a hold other than the default"), First, 0);
		for (int32 i = 0; i < 16; ++i)
		{
			Clock.Tick(0.1f, -1, 3);
		}
		TestEqual(TEXT("the rider's own hold shows on a calm ride"), Clock.Pose, First);
	}
	{
		WLPose::FGripClock Clock;
		Clock.Seed(3, 2);
		int32 Rolls = 0;
		int32 Last = Clock.Habit;
		for (int32 i = 0; i < 7200; ++i)
		{
			Clock.Tick(1.f, -1, 2);
			if (Clock.Habit != Last)
			{
				++Rolls;
				Last = Clock.Habit;
			}
		}
		// Two hours of free riding: a new habit every 3-10 min, and never the one before
		TestTrue(FString::Printf(TEXT("the habit rolls %d times in two hours"), Rolls), Rolls >= 12 && Rolls <= 40);
	}
	{
		// 129.2: the hoods most of a calm ride, over a field of riders
		float Hoods = 0.f, All = 0.f;
		for (int32 Seed = 0; Seed < 40; ++Seed)
		{
			WLPose::FGripClock Clock;
			Clock.Seed(Seed, 3);
			for (int32 i = 0; i < 7200; ++i)
			{
				Clock.Tick(1.f, -1, 3);
				Hoods += Clock.Pose == 0 ? 1.f : 0.f;
				All += 1.f;
			}
		}
		TestTrue(FString::Printf(TEXT("on the hoods %.0f %% of the time"), 100.f * Hoods / All), Hoods >= 0.65f * All && Hoods <= 0.85f * All);
	}
	{
		// A calm ten-minute ride on a road bike: the longest habit interval still ends inside it, so the ride
		// never shows one grip all along (the -wlshot=600 run logs each change for the screenshot proof)
		WLPose::FGripClock Clock;
		Clock.Seed(7, 3);
		int32 Rolls = 0;
		int32 Last = Clock.Habit;
		for (int32 i = 0; i < 600; ++i)
		{
			Clock.Tick(1.f, -1, 3);
			if (Clock.Habit != Last)
			{
				++Rolls;
				Last = Clock.Habit;
			}
		}
		TestTrue(FString::Printf(TEXT("a calm 10-min ride changes hold %d times"), Rolls), Rolls >= 1);
	}
	{
		// 129.2: a drink that is due waits until the hands are in the free-hand hold, on every kind of bar
		for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
		{
			const int32 Count = WLPose::PoseCount(B), Free = WLPose::FreeHandPose(WLPose::GripKind(B));
			WLPose::FGripClock Hands;
			Hands.Seed(4, Count);
			Hands.Pose = Count - 1;
			WLPose::FActivityClock Clock;
			Clock.Seed(4);
			Clock.DrinkLeft = 0.5f;
			float Started = -1.f;
			for (int32 i = 0; i < 300 && Started < 0.f; ++i)
			{
				const bool bReady = Hands.Pose == Free && Hands.Blend >= 1.f;
				Clock.Tick(1.f / 60.f, true, bReady);
				TestTrue(TEXT("no drink before the hands are ready"), bReady || !Clock.Running());
				Started = Clock.Running() ? i / 60.f : -1.f;
				Hands.Tick(1.f / 60.f, Clock.Due() ? Free : Count - 1, Count, Clock.Due());
			}
			TestTrue(FString::Printf(TEXT("%s: the drink starts after %.1f s"), B.Model, Started), Started >= 0.4f && Started <= 2.f);
			TestFalse(TEXT("and is not due any more"), Clock.Due());
		}
	}
	{
		// 129.2: glances come by themselves, to both sides, and end; without permission the head comes back at once
		WLPose::FLookClock Look;
		Look.Seed(3);
		int32 Glances = 0;
		float Away = 0.f, Low = 0.f, High = 0.f, Before = 0.f;
		for (int32 i = 0; i < 36000; ++i)
		{
			const float Yaw = Look.Tick(1.f / 60.f, true);
			Glances += Yaw != 0.f && Before == 0.f ? 1 : 0;
			Away += Yaw != 0.f ? 1.f / 60.f : 0.f;
			Low = FMath::Min(Low, Yaw);
			High = FMath::Max(High, Yaw);
			Before = Yaw;
		}
		TestTrue(FString::Printf(TEXT("%d glances in ten minutes, %.0f s away, %.0f to %.0f deg"), Glances, Away, Low, High),
			Glances >= 15 && Glances <= 60 && Away < 60.f && Low < -20.f && High > 20.f && Low >= -65.f && High <= 65.f);
		TestEqual(TEXT("eyes on the road when it matters"), Look.Tick(1.f / 60.f, false), 0.f);
		// The cranks of a coasting rider: level with the nearer foot ahead, in a bend the inner pedal at the top
		TestEqual(TEXT("level, left ahead"), WLPose::CoastCrankAngle(0.7f, 0.f, false), 0.f);
		TestTrue(TEXT("level, right ahead"), WLPose::PedalAxle(WLPose::CoastCrankAngle(2.5f, 0.f, false), 1).X > 15.f);
		for (const int32 Inner : { 0, 1 })
		{
			const float Crank = WLPose::CoastCrankAngle(0.7f, Inner ? 10.f : -10.f, true);
			TestTrue(TEXT("the inner pedal is up"), WLPose::PedalAxle(Crank, Inner).Z > WLBikeContacts::BottomBracketZ + WLBikeContacts::CrankLength - 0.1f);
		}
	}
	{
		// 128.1: the time trial rider leaves the aero bars at once for a stop or to stand up, also when the key chose
		// them, and a change that turns round half way goes back from where the hands are
		WLPose::FGripClock Clock;
		Clock.Seed(5, 2);
		Clock.Choose(2);
		TestEqual(TEXT("the key takes the aero bars"), Clock.Pose, 1);
		Clock.Tick(0.1f, 0, 2);
		TestEqual(TEXT("the rule alone does not override the key"), Clock.Pose, 1);
		const float Way = Clock.Blend;
		Clock.Tick(0.f, 0, 2, true);
		TestEqual(TEXT("before a stop the hands go to the base bar"), Clock.Pose, 0);
		TestEqual(TEXT("from the aero bars"), Clock.From, 1);
		TestTrue(TEXT("from where they are"), FMath::IsNearlyEqual(Clock.Blend, 1.f - Way, 1e-3f));
	}
	{
		// The rule's indices are the header's pose order: 1 is the tops, 2 the drops on a road bike
		for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
		{
			if (WLPose::GripKind(B) != EGripPose::Hood)
			{
				continue;
			}
			TestEqual(*FString::Printf(TEXT("%s: pose 1 is the tops"), B.Model), WLBikeContacts::Grips[WLPose::PoseGrip(B, 1)].Pose, EGripPose::Top);
			TestEqual(*FString::Printf(TEXT("%s: pose 2 is the drops"), B.Model), WLBikeContacts::Grips[WLPose::PoseGrip(B, 2)].Pose, EGripPose::Drop);
		}
	}
	return true;
}

// 38.10: the plan of the local activities and when the ride lets one start (concept 3.10)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseActivityScheduleTest, "Wattlands.Pose.ActivitySchedule",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseActivityScheduleTest::RunTest(const FString& Parameters)
{
	using WLPose::ActivityAllowed;
	TestTrue(TEXT("seated, rolling: an activity may start"), ActivityAllowed(true, false, false, 30.f, 0.f, 200.f, 250.f, false, 0.f));
	TestFalse(TEXT("not in the saddle: no"), ActivityAllowed(false, false, false, 30.f, 0.f, 200.f, 250.f, false, 0.f));
	TestFalse(TEXT("tucked: no"), ActivityAllowed(true, true, false, 30.f, 0.f, 200.f, 250.f, false, 0.f));
	TestFalse(TEXT("standing at a stop: no"), ActivityAllowed(true, false, true, 30.f, 0.f, 200.f, 250.f, false, 0.f));
	// 129.2: a long climb at 9 km/h is where a rider drinks; a fast descent, a bend and a hard effort are not
	TestTrue(TEXT("on a long climb: yes"), ActivityAllowed(true, false, false, 9.f, 0.f, 230.f, 250.f, false, 0.f));
	TestFalse(TEXT("almost standing: no"), ActivityAllowed(true, false, false, 5.f, 0.f, 200.f, 250.f, false, 0.f));
	TestFalse(TEXT("a fast descent: no"), ActivityAllowed(true, false, false, 50.f, 0.f, 0.f, 250.f, false, 0.f));
	TestFalse(TEXT("a right bend: no"), ActivityAllowed(true, false, false, 30.f, 8.f, 200.f, 250.f, false, 0.f));
	TestFalse(TEXT("a left bend: no"), ActivityAllowed(true, false, false, 30.f, -8.f, 200.f, 250.f, false, 0.f));
	TestFalse(TEXT("over threshold: no"), ActivityAllowed(true, false, false, 40.f, 0.f, 320.f, 250.f, false, 0.f));
	TestFalse(TEXT("the last kilometre of a race: no"), ActivityAllowed(true, false, false, 40.f, 0.f, 200.f, 250.f, true, 999.f));
	TestTrue(TEXT("a race with more to go: yes"), ActivityAllowed(true, false, false, 40.f, 0.f, 200.f, 250.f, true, 1001.f));
	TestTrue(TEXT("the last kilometre of a free ride: yes"), ActivityAllowed(true, false, false, 40.f, 0.f, 200.f, 250.f, false, 999.f));

	using Clock = WLPose::FActivityClock;
	Clock Plan;
	Plan.Seed(7);
	TestTrue(TEXT("the first drink comes in 4-8 min"), Plan.DrinkLeft >= Clock::DrinkEveryMin && Plan.DrinkLeft <= Clock::DrinkEveryMax);
	TestTrue(TEXT("the first shake comes in 5-10 min"), Plan.ShakeLeft >= Clock::ShakeEveryMin && Plan.ShakeLeft <= Clock::ShakeEveryMax);
	TestFalse(TEXT("nothing runs at the start"), Plan.Running());
	// A stop or a hard effort holds the plan: nothing starts and the timers stand still, so a rider who
	// could not drink during the sprint does not owe himself one afterwards
	const float DrinkBefore = Plan.DrinkLeft, ShakeBefore = Plan.ShakeLeft;
	for (int32 i = 0; i < 1200; ++i)
	{
		Plan.Tick(1.f, false);
	}
	TestFalse(TEXT("a ride that does not allow it starts nothing"), Plan.Running());
	TestTrue(TEXT("the plan does not run on while the ride does not allow it"),
		Plan.DrinkLeft == DrinkBefore && Plan.ShakeLeft == ShakeBefore);
	for (int32 i = 0; i < 1200 && Plan.DrinkLeft > 0.f && !Plan.Running(); ++i)
	{
		Plan.Tick(1.f, true);
	}
	TestTrue(TEXT("an activity starts when its time has come"), Plan.Running());
	// 97.1: a two-arm shake is two shakes of 3-4 s each with a regrip between them
	auto ShakeOk = [](const Clock& C)
	{
		const float A = C.bShakeOther ? (C.Duration - Clock::ShakeRegrip) / 2.f : C.Duration;
		return A >= Clock::ShakeMin - 1e-3f && A <= Clock::ShakeMax + 1e-3f && FMath::IsNearlyEqual(C.ShakeSwitch, 0.5f * C.Duration);
	};
	TestTrue(TEXT("it lasts what its kind lasts"),
		Plan.Activity == WLPose::EActivity::Drink
			? Plan.Duration >= Clock::DrinkMin && Plan.Duration <= Clock::DrinkMax
			: Plan.Activity == WLPose::EActivity::Wipe ? Plan.Duration == Clock::WipeSeconds : ShakeOk(Plan));
	// Let it run out (not allowed, so nothing new starts), then a drink of its own
	for (int32 i = 0; i < 900 && Plan.Running(); ++i)
	{
		Plan.Tick(0.1f, false);
	}
	Plan.Start(WLPose::EActivity::Drink);
	TestTrue(TEXT("a drink lasts 6.5-9 s"), Plan.Duration >= Clock::DrinkMin && Plan.Duration <= Clock::DrinkMax);
	const float Fresh = Plan.DrinkLeft;
	// One arm, one thing: a second start while the first runs is ignored
	Plan.Start(WLPose::EActivity::Shake);
	TestEqual(TEXT("no second activity while one runs"), Plan.Activity, WLPose::EActivity::Drink);
	const float DrinkOver = Plan.Duration;
	for (int32 i = 0; i < int32(DrinkOver * 60.f) - 2; ++i)
	{
		Plan.Tick(1.f / 60.f, true);
	}
	TestTrue(TEXT("the drink is still running a frame before its end"), Plan.Running());
	for (int32 i = 0; i < 4; ++i)
	{
		Plan.Tick(1.f / 60.f, true);
	}
	TestFalse(TEXT("the drink ends by itself"), Plan.Running());
	// The one or two frames between the end and this line already count the fresh wait down again, so a
	// plan that landed just above the minimum may be a frame-group short of it; the fresh wait must not
	// move otherwise, which the upper bound at the value taken right after Start holds
	TestTrue(TEXT("the next drink waits again 4-8 min"),
		Plan.DrinkLeft >= Clock::DrinkEveryMin - 0.1f && Plan.DrinkLeft <= Clock::DrinkEveryMax);
	TestTrue(TEXT("the wait does not run on while the drink runs"),
		Plan.DrinkLeft >= Fresh - 0.1f && Plan.DrinkLeft <= Fresh);
	// The shake's own duration, and that the plan really runs both over two hours
	Plan.Start(WLPose::EActivity::Shake);
	TestEqual(TEXT("the shake starts"), Plan.Activity, WLPose::EActivity::Shake);
	TestTrue(TEXT("each arm shakes 3-4 s, the second after a regrip"), ShakeOk(Plan));
	int32 Drinks = 0, Shakes = 0, Wipes = 0;
	WLPose::EActivity Last = Plan.Activity;
	for (int32 i = 0; i < 7200; ++i)
	{
		Plan.Tick(1.f, true);
		if (Plan.Activity != Last)
		{
			if (Plan.Activity == WLPose::EActivity::Drink) { ++Drinks; }
			if (Plan.Activity == WLPose::EActivity::Shake) { ++Shakes; }
			if (Plan.Activity == WLPose::EActivity::Wipe) { ++Wipes; }
			Last = Plan.Activity;
		}
	}
	TestTrue(FString::Printf(TEXT("the rider wipes the face %d times in two hours (2.5-7 min apart)"), Wipes), Wipes >= 14 && Wipes <= 48);
	// 129.5: out of the saddle only after coasting on end, for 3 to 5 s
	{
		WLPose::FStretchClock Stretch;
		FRandomStream Rng(7);
		bool bUp = false;
		for (int32 i = 0; i < 6000; ++i) { bUp |= Stretch.Tick(0.1f, i % 60 < 50, Rng); } // ten minutes of freewheels of 5 s
		TestFalse(TEXT("short freewheels never lift the rider"), bUp);
		int32 Until = 0, Lasts = 0;
		while (!Stretch.Tick(0.1f, true, Rng) && Until < 2000) { ++Until; }
		while (Stretch.Tick(0.1f, true, Rng) && Lasts < 2000) { ++Lasts; }
		TestTrue(FString::Printf(TEXT("coasting on end does after %.0f s, for %.1f s"), 0.1f * Until, 0.1f * Lasts), Until >= 390 && Until <= 1010 && Lasts >= 28 && Lasts <= 51);
	}
	// 129.5: the wipe, on every bike: the glove passes in front of the mouth, within reach, without a jump
	for (const TCHAR* Figure : { TEXT("male"), TEXT("female") })
	{
		const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Rider/rider_%s_high/SkeletalMeshes/rider_%s_high.rider_%s_high"), Figure, Figure, Figure));
		if (!TestNotNull(FString::Printf(TEXT("%s rider is imported (Scripts/build_all.sh)"), Figure), Mesh))
		{
			return true;
		}
		const WLPose::FRig Rig = WLPose::MakeRig(Mesh->GetRefSkeleton());
		TestEqual(TEXT("129.4: the helper bones at hips, knees and shoulders"), Rig.Halves.Num(), 6);
		for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
		{
			TArray<FTransform> Local, Bike;
			const WLPose::FInput Bar = WLPose::Seated(Rig, B, 0.f, 0.f, WLPose::FreeHandPose(WLBikeContacts::Grips[WLPose::PoseGrip(B, 0)].Pose));
			WLPose::Solve(Rig, Bar, Local, Bike);
			WLPose::FActivityInput AIn;
			AIn.Shoulder[1] = Bike[Rig.Bones[WLPose::UpperR]].GetLocation();
			AIn.Mouth = WLPose::MouthPoint(Rig, Bike, 0.f);
			// 129.4: each helper turns by half of what its bone does, about the same axis and place
			for (const WLPose::FRig::FHalf& Half : Rig.Halves)
			{
				const FQuat Whole = Local[Half.Of].GetRotation() * Rig.RefLocal[Half.Of].GetRotation().Inverse();
				const FQuat Part = Local[Half.Bone].GetRotation() * Rig.RefLocal[Half.Bone].GetRotation().Inverse();
				TestTrue(FString::Printf(TEXT("%s %s helper %d: half of %.0f deg, %.2f cm apart"), Figure, B.Model, Half.Bone, FMath::RadiansToDegrees(Whole.GetAngle()),
					FVector::Dist(Bike[Half.Bone].GetLocation(), Bike[Half.Of].GetLocation())),
					(Part * Part).AngularDistance(Whole) < 0.01f && FVector::Dist(Bike[Half.Bone].GetLocation(), Bike[Half.Of].GetLocation()) < 0.05f);
			}
			FVector LastPalm = Bike[Rig.GripBone[1]].GetLocation();
			float Most = 0.f, Off = 0.f, Gap = UE_BIG_NUMBER;
			for (int32 Step = 0; Step <= 180; ++Step)
			{
				const WLPose::FActivityPose P = WLPose::ActivityPose(WLPose::EActivity::Wipe, Step / 60.f, Clock::WipeSeconds, AIn);
				WLPose::FInput In = Bar;
				WLPose::ApplyActivity(In, P);
				WLPose::Solve(Rig, In, Local, Bike);
				const FVector Palm = Bike[Rig.GripBone[1]].GetLocation();
				Most = FMath::Max(Most, float(FVector::Dist(Palm, LastPalm)));
				LastPalm = Palm;
				if (P.Weight[1] >= 0.999f)
				{
					Off = FMath::Max(Off, float(FVector::Dist(Palm, In.Grip[1])));
				}
				Gap = FMath::Min(Gap, float(Palm.X - AIn.Mouth.X));
			}
			TestTrue(FString::Printf(TEXT("%s %s wipe: %.1f cm per frame, palm %.1f cm off, never closer than %.1f cm in front of the lips"), Figure, B.Model, Most, Off, Gap),
				Most <= 3.f && Off <= 2.f && Gap >= 4.f);
		}
	}
	AddInfo(FString::Printf(TEXT("two hours of riding: %d drinks, %d shakes"), Drinks, Shakes));
	TestTrue(FString::Printf(TEXT("the rider drinks %d times in two hours (4-8 min apart)"), Drinks), Drinks >= 15 && Drinks <= 31);
	TestTrue(FString::Printf(TEXT("the rider shakes the arms %d times in two hours (5-10 min apart)"), Shakes), Shakes >= 12 && Shakes <= 25);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseDrinkPathTest, "Wattlands.Pose.DrinkPath",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseDrinkPathTest::RunTest(const FString& Parameters)
{
	// 97.2: the drink's targets alone, no rig: the bottle tips over the top on the way up, the hand holds it
	// round its body, the gulps raise its base, the palm stays on its right and the head tilts back
	WLPose::FActivityInput AIn;
	AIn.Palm[0] = FVector(58.f, -20.f, 92.f);
	AIn.Palm[1] = FVector(58.f, 20.f, 92.f);
	AIn.Shoulder[0] = FVector(25.f, -18.f, 135.f);
	AIn.Shoulder[1] = FVector(25.f, 18.f, 135.f);
	AIn.Grip = FVector(16.f, 0.f, 59.f);
	AIn.BottleAxis = FVector(0.674f, 0.f, 0.738f);
	AIn.Mouth = FVector(35.f, 0.f, 150.f);
	const FVector Axis0 = AIn.BottleAxis.GetSafeNormal();
	constexpr float R = WLPose::ActivityReach, G = WLPose::ActivityGrasp, L = WLPose::ActivityLift;
	auto At = [&](float T, float D) { return WLPose::ActivityPose(WLPose::EActivity::Drink, T, D, AIn); };
	for (const float D : { 6.5f, 7.5f, 9.f })
	{
		const FString Run = FString::Printf(TEXT("drink %.1f s"), D);
		const float WindowStart = R + G + L, WindowEnd = D - R - G - L;
		const FVector AxisMouth = At(0.5f * (WindowStart + WindowEnd), D).BottleAxis.GetSafeNormal();
		const float Turn = FMath::Acos(FMath::Clamp(FVector::DotProduct(Axis0, AxisMouth), -1.f, 1.f));
		float MaxSide = 0.f, MidZ = -2.f, MidGap = UE_BIG_NUMBER, MaxAlongDot = 0.f, MaxHinge = -1.f, HeadMax = -1.f;
		float RiseMin = UE_BIG_NUMBER, RiseMax = -UE_BIG_NUMBER;
		for (int32 Step = 0; Step <= int32(D * 60.f); ++Step)
		{
			const float T = Step / 60.f;
			const WLPose::FActivityPose P = At(T, D);
			const FVector A = P.BottleAxis.GetSafeNormal();
			MaxSide = FMath::Max(MaxSide, FMath::Abs(A.Y));
			// (a) halfway through the turn from the cage to the mouth the cap points up, not sideways
			if (T < WindowStart + 0.5f)
			{
				const float Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(Axis0, A), -1.f, 1.f));
				if (FMath::Abs(Angle - 0.5f * Turn) < MidGap)
				{
					MidGap = FMath::Abs(Angle - 0.5f * Turn);
					MidZ = A.Z;
				}
			}
			// (b) the knuckles go round the bottle: the fingers curl about its axis, pinky to the base
			if (P.Bottle == uint8(WLPose::EBottle::Hand) && P.Weight[1] >= 0.999f)
			{
				const WLPose::FActionArm& Arm = P.Arm[1];
				MaxAlongDot = FMath::Max(MaxAlongDot, FMath::Abs(FVector::DotProduct(Arm.Along.GetSafeNormal(), A)));
				MaxHinge = FMath::Max(MaxHinge, FVector::DotProduct(FVector::CrossProduct(Arm.Along, Arm.In).GetSafeNormal(), A));
			}
			if (T > WindowStart && T < WindowEnd)
			{
				HeadMax = FMath::Max(HeadMax, WLPose::ActivityHead(WLPose::EActivity::Drink, T, D));
				// 97.5: how far the base stands above the cap (the axis runs base to cap, down and back to the lips)
				const float Rise = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-A.Z, -1.f, 1.f)));
				RiseMin = FMath::Min(RiseMin, Rise);
				RiseMax = FMath::Max(RiseMax, Rise);
			}
		}
		AddInfo(FString::Printf(TEXT("%s: side %.2f, cap at mid-turn %.2f, along.axis %.2f, hinge.axis %.2f, head %.0f deg"),
			*Run, MaxSide, MidZ, MaxAlongDot, MaxHinge, FMath::RadiansToDegrees(HeadMax)));
		TestTrue(*FString::Printf(TEXT("%s: the bottle tips over the top, not sideways (|Y| %.2f)"), *Run, MaxSide), MaxSide <= 0.35f);
		TestTrue(*FString::Printf(TEXT("%s: halfway through the tip the cap points up (%.2f)"), *Run, MidZ), MidZ >= 0.5f);
		TestTrue(*FString::Printf(TEXT("%s: the knuckles go round the bottle (along.axis %.2f)"), *Run, MaxAlongDot), MaxAlongDot <= 0.15f);
		TestTrue(*FString::Printf(TEXT("%s: the fingers curl about the bottle, thumb to the cap (%.2f)"), *Run, MaxHinge), MaxHinge <= -0.9f);
		// (c) a gulp tips the base up: the cap points further down at a gulp's peak than between two gulps
		const int32 Gulps = D < 7.5f ? 2 : 3;
		const float Slot = (WindowEnd - WindowStart) / Gulps;
		const float PeakZ = At(WindowStart + 1.5f * Slot, D).BottleAxis.GetSafeNormal().Z;
		const float TroughZ = At(WindowStart + Slot, D).BottleAxis.GetSafeNormal().Z;
		TestTrue(*FString::Printf(TEXT("%s: a gulp raises the base (cap %.2f at the peak, %.2f between)"), *Run, PeakZ, TroughZ), PeakZ < TroughZ - 0.02f);
		// (d) the palm is on the right of the bottle at the mouth, not inside it or on its far side
		const WLPose::FActivityPose Mid = At(0.5f * (WindowStart + WindowEnd), D);
		const float PalmSide = Mid.Arm[1].Hand.Y - (AIn.Mouth - Mid.BottleAxis.GetSafeNormal() * WLPose::BottleToCap).Y;
		TestTrue(*FString::Printf(TEXT("%s: the palm is on the right of the bottle (%.1f cm)"), *Run, PalmSide), PalmSide >= 0.5f * WLPose::BottleOffset);
		// (e) the head tilts back while drinking and is level at both ends. 97.5: far enough to see (18 degrees
		// hardly showed in the -wlactivity=1 shots)
		TestTrue(*FString::Printf(TEXT("%s: the head tilts back (%.0f deg)"), *Run, FMath::RadiansToDegrees(HeadMax)), HeadMax >= FMath::DegreesToRadians(24.f));
		// (n) 97.5: at the mouth the bottle lies 30-42 degrees above level, base up and ahead, cap back to the lips,
		// gulps included: steeper stood it in front of the glasses
		AddInfo(FString::Printf(TEXT("%s: the base rises %.0f-%.0f deg over the cap"), *Run, RiseMin, RiseMax));
		TestTrue(*FString::Printf(TEXT("%s: the bottle lies flat at the mouth (%.0f-%.0f deg)"), *Run, RiseMin, RiseMax),
			RiseMin >= 30.f && RiseMax <= 42.f);
		TestTrue(*FString::Printf(TEXT("%s: the head is level at the start and the end"), *Run),
			FMath::IsNearlyZero(WLPose::ActivityHead(WLPose::EActivity::Drink, 0.f, D)) && FMath::IsNearlyZero(WLPose::ActivityHead(WLPose::EActivity::Drink, D, D)));
		// (m) the fingers close in the grasp, not during the reach
		const float Early = At(R - 0.3f, D).FingerWeight[1], Closed = At(R + G, D).FingerWeight[1];
		TestTrue(*FString::Printf(TEXT("%s: the fingers close on the bottle in the grasp (%.2f before, %.2f at the lift)"), *Run, Early, Closed),
			Early <= 0.5f && Closed >= 0.9f);
	}
	// The drink's roll drops the right shoulder towards the cage
	const FStick Stick;
	const WLPose::FRig Rig = Stick.Rig();
	TArray<FTransform> Local, Bike;
	WLPose::FInput In = HoodsInput();
	WLPose::Solve(Rig, In, Local, Bike);
	const float Level = Bike[Rig.Bones[WLPose::UpperR]].GetLocation().Z - Bike[Rig.Bones[WLPose::UpperL]].GetLocation().Z;
	In.TorsoRoll += WLPose::DrinkRoll;
	WLPose::Solve(Rig, In, Local, Bike);
	const float Rolled = Bike[Rig.Bones[WLPose::UpperR]].GetLocation().Z - Bike[Rig.Bones[WLPose::UpperL]].GetLocation().Z;
	TestTrue(*FString::Printf(TEXT("the drink's roll drops the right shoulder (%.1f -> %.1f cm)"), Level, Rolled), Rolled < Level - 1.f);
	// 97.2: in the cage the palm sits on the bottle's upper right face (DrinkGripTilt), so the fingers wrap over
	// it rather than down into the down tube; at the mouth it is level. Either way it stays across the axis
	const FVector CageAxis = FVector(0.7f, 0.f, 0.7f).GetSafeNormal();
	const FVector InCage = WLPose::DrinkIn(CageAxis, 0.f), InOut = WLPose::DrinkIn(CageAxis, 1.f);
	const FVector PalmCage = WLPose::DrinkPalm(FVector::ZeroVector, CageAxis, 0.f), PalmOut = WLPose::DrinkPalm(FVector::ZeroVector, CageAxis, 1.f);
	TestTrue(TEXT("the palm's normal stays across the bottle"), FMath::Abs(FVector::DotProduct(InCage, CageAxis)) < 1e-3f && FMath::IsNearlyEqual(InCage.Size(), 1.f, 1e-3f));
	TestTrue(*FString::Printf(TEXT("in the cage the palm sits higher on the bottle (%.1f vs %.1f cm)"), PalmCage.Z, PalmOut.Z),
		PalmCage.Z > PalmOut.Z + 1.f && FMath::Acos(FVector::DotProduct(InCage, InOut)) > FMath::DegreesToRadians(19.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseContactTest, "Wattlands.Pose.Contact",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseContactTest::RunTest(const FString& Parameters)
{
	// 128.1: palms on the grips and feet on the pedals in every state, not only seated (Wattlands.Pose.Fit): out of
	// the saddle, working, tucked and stopped, both figures, every bike, every hold. At a stop the shoe stands on the
	// road once the bike leans, and the clipped leg stays on its own side of the frame
	for (const TCHAR* Figure : { TEXT("male"), TEXT("female") })
	{
		const FString Path = FString::Printf(TEXT("/Game/Rider/rider_%s_high/SkeletalMeshes/rider_%s_high.rider_%s_high"), Figure, Figure, Figure);
		const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
		if (!TestNotNull(FString::Printf(TEXT("%s rider is imported (Scripts/build_all.sh)"), Figure), Mesh))
		{
			continue;
		}
		const WLPose::FRig Rig = WLPose::MakeRig(Mesh->GetRefSkeleton());
		if (!TestTrue(TEXT("the figure makes a rig with palms"), Rig.bValid && Rig.GripBone[0] != INDEX_NONE && Rig.GripBone[1] != INDEX_NONE))
		{
			continue;
		}
		TArray<FTransform> Rest, Local, Pose;
		Rest.SetNum(Rig.Num());
		for (int32 i = 0; i < Rig.Num(); ++i)
		{
			Rest[i] = Rig.RefLocal[i] * (Rig.Parent[i] < 0 ? WLPose::MeshToBike() : Rest[Rig.Parent[i]]);
		}
		auto At = [&](WLPose::EBone B) { return Pose[Rig.Bones[B]].GetLocation(); };
		// Bend of a joint in degrees, 0 = straight
		auto Bend = [&](WLPose::EBone A, WLPose::EBone B, WLPose::EBone C)
		{
			return float(FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct((At(B) - At(A)).GetSafeNormal(), (At(C) - At(B)).GetSafeNormal()))));
		};
		for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
		{
			for (int32 Hold = 0; Hold < WLPose::PoseCount(B); ++Hold)
			{
				struct FCase { const TCHAR* Name; WLPose::FPosture P; };
				// Nobody stands up or stops on the aero bars (AWLBike::TickGrip), and only a drop bar tucks (TickPosture)
				const bool bAero = WLPose::GripKind(B) == WLBikeContacts::EGripPose::AeroEnd && Hold > 0;
				TArray<FCase> Cases = { { TEXT("working"), { 0.f, 0.f, 1.f } }, { TEXT("upright bot coasting"), { 0.f, 0.f, 0.f, 0.f, 4.f } },
					{ TEXT("low bot working"), { 0.f, 0.f, 1.f, 0.f, -4.f } },
					{ TEXT("half stopped"), { 0.f, 0.f, 0.f, 0.25f } },
					{ TEXT("coasting, breathed out, left, looking right"), { 0.f, 0.f, 0.f, 0.f, 4.f, 0, 1.f, -1.f, 1.1f, 0.17f } },
					{ TEXT("coasting, breathed out, right, looking left"), { 0.f, 0.f, 0.f, 0.f, 0.f, 0, 1.f, 1.f, -1.1f, -0.17f } } };
				if (!bAero)
				{
					Cases.Append({ { TEXT("standing"), { 1.f } }, { TEXT("half up"), { 0.5f } },
						{ TEXT("standing, breathed out"), { 1.f, 0.f, 1.f, 0.f, 0.f, 0, 1.f } } });
				}
				if (WLPose::GripKind(B) == WLBikeContacts::EGripPose::Hood)
				{
					Cases.Append({ { TEXT("tucked"), { 0.f, 1.f } }, { TEXT("half tucked"), { 0.f, 0.5f } } });
				}
				for (const FCase& Case : Cases)
				{
					float Palm = 0.f, Foot = 0.f, ElbowMin = 180.f, ElbowMax = 0.f, KneeMin = 180.f;
					for (int32 Step = 0; Step < 24; ++Step)
					{
						const WLPose::FInput In = WLPose::Riding(Rig, B, Step * UE_TWO_PI / 24.f, 0.f, Hold, Case.P);
						TestTrue(TEXT("solves"), WLPose::Solve(Rig, In, Local, Pose));
						for (int32 i = 0; i < 2; ++i)
						{
							Palm = FMath::Max(Palm, float(FVector::Dist(Pose[Rig.GripBone[i]].GetLocation(), In.Grip[i])));
							Foot = FMath::Max(Foot, float(FVector::Dist(At(WLPose::EBone(WLPose::BallL + i)), In.Ball[i])));
							const float Elbow = Bend(WLPose::EBone(WLPose::UpperL + i), WLPose::EBone(WLPose::LowerL + i), WLPose::EBone(WLPose::HandL + i));
							ElbowMin = FMath::Min(ElbowMin, Elbow);
							ElbowMax = FMath::Max(ElbowMax, Elbow);
							KneeMin = FMath::Min(KneeMin, Bend(WLPose::EBone(WLPose::ThighL + i), WLPose::EBone(WLPose::CalfL + i), WLPose::EBone(WLPose::FootL + i)));
						}
					}
					const FString Label = FString::Printf(TEXT("%s %s hold %d %s"), Figure, B.Model, Hold, Case.Name);
					AddInfo(FString::Printf(TEXT("%s: palm %.1f cm, foot %.1f cm off, elbow %.0f-%.0f, knee from %.0f deg"), *Label, Palm, Foot, ElbowMin, ElbowMax, KneeMin));
					TestTrue(FString::Printf(TEXT("%s: palms on the grips (%.1f cm off)"), *Label, Palm), Palm <= 1.f);
					TestTrue(FString::Printf(TEXT("%s: feet on the pedals (%.1f cm off)"), *Label, Foot), Foot <= 1.f);
					if (Case.P.Stand >= 1.f)
					{
						TestTrue(FString::Printf(TEXT("%s: soft elbows (%.0f-%.0f deg)"), *Label, ElbowMin, ElbowMax), ElbowMin >= 8.f
							&& ElbowMax <= (FCString::Strcmp(B.Model, TEXT("bike_damen")) ? 52.f : 67.f)); // its bar is high and close
					}
					TestTrue(FString::Printf(TEXT("%s: the knee never locks (%.0f deg)"), *Label, KneeMin), KneeMin >= 15.f);
				}
				for (int32 S = 0; S < 2 && !bAero; ++S)
				{
					WLPose::FPosture P;
					P.Stop = 1.f;
					P.StandSide = S;
					const WLPose::FInput In = WLPose::Riding(Rig, B, WLPose::WaitCrankAngle(S), 0.f, Hold, P);
					TestTrue(TEXT("solves"), WLPose::Solve(Rig, In, Local, Pose));
					const FString Label = FString::Printf(TEXT("%s %s hold %d foot down %s"), Figure, B.Model, Hold, S ? TEXT("right") : TEXT("left"));
					float Palm = 0.f;
					for (int32 i = 0; i < 2; ++i)
					{
						Palm = FMath::Max(Palm, float(FVector::Dist(Pose[Rig.GripBone[i]].GetLocation(), In.Grip[i])));
					}
					// The bike leans about the line of its wheels on the road (LeanPivot); the shoe has to stand there as it
					// stands in the reference pose, whose sole is at 0
					const FRotator Lean(0.f, 0.f, WLPhysics::StopLeanDeg(1.f, S));
					const FTransform Foot = Pose[Rig.Bones[WLPose::FootL + S]] * FTransform(Lean);
					const FTransform& FootRest = Rest[Rig.Bones[WLPose::FootL + S]];
					const float BallZ = Lean.RotateVector(At(WLPose::EBone(WLPose::BallL + S))).Z - Rest[Rig.Bones[WLPose::BallL + S]].GetLocation().Z;
					const float Tilt = FMath::RadiansToDegrees(Foot.GetRotation().AngularDistance(FootRest.GetRotation()));
					const float Knee = At(WLPose::EBone(WLPose::CalfL + 1 - S)).Y * (S ? -1.f : 1.f);
					const float Clipped = FVector::Dist(At(WLPose::EBone(WLPose::BallL + 1 - S)), In.Ball[1 - S]);
					const float StandKnee = Bend(WLPose::EBone(WLPose::ThighL + S), WLPose::EBone(WLPose::CalfL + S), WLPose::EBone(WLPose::FootL + S));
					AddInfo(FString::Printf(TEXT("%s: palm %.1f cm off, sole %.1f cm over the road, tilted %.0f deg, clipped knee %.1f cm on its side, stand knee %.0f deg, torso %.0f deg"),
						*Label, Palm, BallZ, Tilt, Knee, StandKnee, WLPose::TorsoDeg(Rig, Pose)));
					TestTrue(FString::Printf(TEXT("%s: palms on the grips (%.1f cm off)"), *Label, Palm), Palm <= 1.f);
					const float Elbow = Bend(WLPose::UpperR, WLPose::LowerR, WLPose::HandR);
					AddInfo(FString::Printf(TEXT("%s: elbow %.0f deg"), *Label, Elbow));
					TestTrue(FString::Printf(TEXT("%s: soft elbow (%.0f deg)"), *Label, Elbow), Elbow >= 8.f
						&& Elbow <= (FCString::Strcmp(B.Model, TEXT("bike_damen")) ? 60.f : 100.f)); // high and close, as above
					TestTrue(FString::Printf(TEXT("%s: the shoe stands on the road (%.1f cm)"), *Label, BallZ), FMath::Abs(BallZ) <= 0.5f);
					TestTrue(FString::Printf(TEXT("%s: the sole is flat (%.0f deg)"), *Label, Tilt), Tilt <= 3.f);
					TestTrue(FString::Printf(TEXT("%s: the clipped knee stays on its side (%.1f cm)"), *Label, Knee), Knee >= 8.f);
					TestTrue(FString::Printf(TEXT("%s: the clipped foot stays on the pedal (%.1f cm off)"), *Label, Clipped), Clipped <= 1.f);
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPoseContinuityTest, "Wattlands.Pose.Continuity",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPoseContinuityTest::RunTest(const FString& Parameters)
{
	// 38.6: a change of hand position blends from one hold to the next (AWLBike::UpdatePose). Between two
	// poses the palm follows the blended target and the elbow slides instead of jumping: an arm that
	// flips over the top would show here
	const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Rider/rider_male_high/SkeletalMeshes/rider_male_high.rider_male_high"));
	if (!TestNotNull(TEXT("the rider is imported (Scripts/build_all.sh)"), Mesh))
	{
		return true;
	}
	const WLPose::FRig Rig = WLPose::MakeRig(Mesh->GetRefSkeleton());
	if (!TestTrue(TEXT("the figure makes a rig"), Rig.bValid && Rig.GripBone[0] != INDEX_NONE))
	{
		return true;
	}
	TArray<FTransform> Local, Bike;
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		// One blend, step by step: the palm follows the blended target, the thumb keeps its direction and
		// the elbow glides instead of jumping
		auto CheckBlend = [&](const WLPose::FInput& A, const WLPose::FInput& Z, const FString& Label)
		{
			FVector LastElbow[2];
			float StepMove[2] = {}, StepMax[2] = {};
			// 97.3 review: every finger joint glides with the palm too; the holds' rows lie up to 90 degrees apart
			FQuat LastFinger[2][5][3];
			float FingerMove[2][5][3] = {}, FingerMax[2][5][3] = {};
			for (int32 Step = 0; Step <= 10; ++Step)
			{
				const float T = Step / 10.f;
				// 97.3 review: the first step is the hold before the change itself, so a field Blend takes from
				// the new hold at once (the finger rows did) shows as a jump into the first 10%
				const WLPose::FInput In = Step == 0 ? A : WLPose::Blend(A, Z, T);
				TestTrue(FString::Printf(TEXT("%s %s at %.0f%% solves"), B.Model, *Label, T * 100.f), WLPose::Solve(Rig, In, Local, Bike));
				for (int32 i = 0; i < 2; ++i)
				{
					const float Palm = FVector::Dist(Bike[Rig.GripBone[i]].GetLocation(), In.Grip[i]);
					TestTrue(FString::Printf(TEXT("%s %s side %d at %.0f%%: palm %.1f cm off"), B.Model, *Label, i, T * 100.f, Palm), Palm <= 1.5f);
					// The thumb keeps pointing up or towards the other hand through the whole blend, not
					// only at its two ends
					const int32 T0 = Rig.Finger[i][0][0], T2 = Rig.Finger[i][0][2];
					if (T0 != INDEX_NONE && T2 != INDEX_NONE)
					{
						const FVector Dir = (Bike[T2].GetLocation() - Bike[T0].GetLocation()).GetSafeNormal();
						const float Inboard = -Dir.Y * (i ? 1.f : -1.f);
						TestTrue(FString::Printf(TEXT("%s %s side %d at %.0f%%: thumb %.2f up, %.2f inboard"), B.Model, *Label, i, T * 100.f, Dir.Z, Inboard),
							Dir.Z >= 0.3f || Inboard >= 0.2f);
						TestTrue(FString::Printf(TEXT("%s %s side %d at %.0f%%: thumb not hanging down, %.2f"), B.Model, *Label, i, T * 100.f, Dir.Z), Dir.Z >= -0.35f);
					}
					const FVector Elbow = Bike[Rig.Bones[WLPose::LowerL + i]].GetLocation();
					if (Step > 0)
					{
						const float Move = FVector::Dist(Elbow, LastElbow[i]);
						StepMove[i] += Move;
						StepMax[i] = FMath::Max(StepMax[i], Move);
					}
					LastElbow[i] = Elbow;
					for (int32 f = 0; f < 5; ++f)
					{
						for (int32 j = 0; j < 3; ++j)
						{
							const int32 Bone = Rig.Finger[i][f][j];
							if (Bone == INDEX_NONE)
							{
								continue;
							}
							const FQuat Q = Local[Bone].GetRotation();
							if (Step > 0)
							{
								const float Deg = FMath::RadiansToDegrees(Q.AngularDistance(LastFinger[i][f][j]));
								FingerMove[i][f][j] += Deg;
								FingerMax[i][f][j] = FMath::Max(FingerMax[i][f][j], Deg);
							}
							LastFinger[i][f][j] = Q;
						}
					}
				}
			}
			// The same glide rule for the fingers, with 2 degrees of slack for joints that hardly move
			for (int32 i = 0; i < 2; ++i)
			{
				for (int32 f = 0; f < 5; ++f)
				{
					for (int32 j = 0; j < 3; ++j)
					{
						const float Mean = FingerMove[i][f][j] / 10.f;
						if (FingerMax[i][f][j] > 2.5f * Mean + 2.f)
						{
							AddError(FString::Printf(TEXT("%s %s side %d finger %d joint %d: step max %.1f, mean %.1f deg"),
								B.Model, *Label, i, f, j, FingerMax[i][f][j], Mean));
						}
					}
				}
			}
			// The elbow glides: no single step may be far larger than the average step of the change. A
			// blend that jumps (an IK flip) shows here even when the total travel is long
			for (int32 i = 0; i < 2; ++i)
			{
				const float Mean = StepMove[i] / 10.f;
				TestTrue(FString::Printf(TEXT("%s %s side %d: elbow max %.1f, mean %.1f, total %.1f cm"), B.Model, *Label, i, StepMax[i], Mean, StepMove[i]),
					StepMax[i] <= 2.5f * Mean + 0.5f);
			}
		};
		const WLPose::FInput A = WLPose::Seated(Rig, B, -UE_HALF_PI, 0.f, 0);
		for (int32 Pose = 1; Pose < WLPose::PoseCount(B); ++Pose)
		{
			CheckBlend(A, WLPose::Seated(Rig, B, -UE_HALF_PI, 0.f, Pose), FString::Printf(TEXT("pose %d"), Pose));
			// Habit and the L key also go from one further hold to another (tops to drops)
			for (int32 Next = Pose + 1; Next < WLPose::PoseCount(B); ++Next)
			{
				CheckBlend(WLPose::Seated(Rig, B, -UE_HALF_PI, 0.f, Pose), WLPose::Seated(Rig, B, -UE_HALF_PI, 0.f, Next),
					FString::Printf(TEXT("pose %d to %d"), Pose, Next));
			}
		}
	}
	// 38.8: stopping and starting (Docs/konzept-fahrer.md, stop sequence): the stand foot beside the bottom
	// bracket on the road, the clipped foot on the 2 o'clock pedal, the pelvis forward off the saddle, and
	// the way back into it frame by frame without a jump
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		for (int32 S = 0; S < 2; ++S)
		{
			const FString Side = S ? TEXT("right") : TEXT("left");
			// 38.8: the stop starts with the stand pedal at 6 o'clock (bottom) and the other at 12
			const FVector Bottom = WLPose::PedalAxle(WLPose::StopCrankAngle(S), S);
			const FVector Top = WLPose::PedalAxle(WLPose::StopCrankAngle(S), 1 - S);
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the stand pedal is at 6 o'clock (%.1f, %.1f)"), B.Model, *Side, Bottom.X, Bottom.Z),
				FMath::Abs(Bottom.X) < 1.f && FMath::Abs(Bottom.Z - (WLBikeContacts::BottomBracketZ - WLBikeContacts::CrankLength)) < 1.f
				&& Top.Z > WLBikeContacts::BottomBracketZ + WLBikeContacts::CrankLength - 1.f);
			// 38.8: the bike leans towards the foot that is down; positive rolls right
			const float Lean = WLPhysics::StopLeanDeg(1.f, S);
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the bike leans towards the stand foot (%.1f deg)"), B.Model, *Side, Lean),
				S ? Lean >= 6.f && Lean <= 8.f : Lean <= -6.f && Lean >= -8.f);
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the lean is gone while riding"), B.Model, *Side),
				FMath::IsNearlyZero(WLPhysics::StopLeanDeg(0.f, S)));
			const float Wait = WLPose::WaitCrankAngle(S);
			const WLPose::FInput Stand = WLPose::Stopped(Rig, B, S, Wait);
			if (!TestTrue(*FString::Printf(TEXT("%s, stand %s: the stop solves"), B.Model, *Side), WLPose::Solve(Rig, Stand, Local, Bike)))
			{
				continue;
			}
			const FVector Ball = FRotator(0.f, 0.f, Lean).RotateVector(Bike[Rig.Bones[WLPose::BallL + S]].GetLocation());
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the foot is on the road (z %.1f)"), B.Model, *Side, Ball.Z), Ball.Z > 0.f && Ball.Z < 6.f);
			// 97.8: 10 cm clear of the pedal line, so the stand leg does not lean into the bike
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the foot is beside the bottom bracket (%.1f, %.1f)"), B.Model, *Side, Ball.X, Ball.Y),
				FMath::Abs(Ball.X) < 10.f && FMath::Abs(Ball.Y) >= WLBikeContacts::FootY + 10.f);
			const FVector Clipped = Bike[Rig.Bones[WLPose::BallL + 1 - S]].GetLocation();
			const FVector Pedal = WLPose::PedalAxle(Wait, 1 - S);
			// 38.8: 2 o'clock is 30 degrees above forward. The angle is pinned, not just the quadrant, so a
			// WaitCrankAngle that waits at 1 or 3 o'clock fails here
			const float PedalDeg = FMath::RadiansToDegrees(FMath::Atan2(Pedal.Z - WLBikeContacts::BottomBracketZ, Pedal.X));
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the clipped pedal waits at 2 o'clock (%.0f deg)"), B.Model, *Side, PedalDeg),
				FMath::Abs(PedalDeg - 30.f) < 1.f
				&& FVector::Dist(Clipped, FVector(Pedal.X, Clipped.Y, Pedal.Z + WLBikeContacts::BallUp)) < 2.f);
			const FVector Pelvis = Bike[Rig.Bones[WLPose::Pelvis]].GetLocation();
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the pelvis is forward off the saddle (%.1f, %.1f)"), B.Model, *Side, Pelvis.X, Pelvis.Z),
				Pelvis.X > B.SitX + 10.f && Pelvis.Z < B.SitZ);
			// Starting: back into the saddle and onto the pedal, step by step. The crank keeps rolling forward
			// while StopAlpha ramps, as it does in the game, so the blend is tested against a turning pedal
			const TCHAR* Effector[4] = { TEXT("pelvis"), TEXT("ball left"), TEXT("ball right"), TEXT("head") };
			FVector Last[4];
			float StepMax[4] = {};
			int32 StepAt[4] = {};
			for (int32 Step = 0; Step <= 20; ++Step)
			{
				const float Alpha = Step / 20.f;
				const WLPose::FInput In = WLPose::Blend(Stand, WLPose::Seated(Rig, B, Wait - Alpha * UE_PI / 3.f), Alpha);
				TestTrue(*FString::Printf(TEXT("%s, stand %s: the start at %.0f%% solves"), B.Model, *Side, Step * 5.f), WLPose::Solve(Rig, In, Local, Bike));
				const FVector Now[4] = { Bike[Rig.Bones[WLPose::Pelvis]].GetLocation(), Bike[Rig.Bones[WLPose::BallL]].GetLocation(),
					Bike[Rig.Bones[WLPose::BallR]].GetLocation(), Bike[Rig.Bones[WLPose::Head]].GetLocation() };
				for (int32 i = 0; Step > 0 && i < 4; ++i)
				{
					const float Move = float(FVector::Dist(Now[i], Last[i]));
					if (Move > StepMax[i]) { StepMax[i] = Move; StepAt[i] = Step; }
				}
				for (int32 i = 0; i < 4; ++i)
				{
					Last[i] = Now[i];
				}
			}
			// 20 steps for the whole change: a pelvis that jumps off the saddle or a foot that snaps to the
			// pedal shows here
			TestTrue(*FString::Printf(TEXT("%s, stand %s: the start glides (max %s %.1f at step %d, pelvis %.1f at %d, head %.1f at %d cm per step)"),
				B.Model, *Side, Effector[StepMax[1] >= StepMax[2] ? 1 : 2], FMath::Max(StepMax[1], StepMax[2]), StepAt[1], StepMax[0], StepAt[0], StepMax[3], StepAt[3]),
				StepMax[0] < 3.f && StepMax[1] < 3.f && StepMax[2] < 3.f && StepMax[3] < 3.f);
		}
	}
	// 38.9: a gesture takes the arms off the bar and back the way AWLBike::UpdatePose builds it, at 60 Hz:
	// the target has to lie within the arm on every bike, and neither hand, palm nor finger may jump more
	// than the concept allows (3 cm, 15 degrees) in one frame (Docs/konzept-fahrer.md, .Continuity)
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		for (const WLPose::EAction Action : { WLPose::EAction::ThumbUp, WLPose::EAction::Wave, WLPose::EAction::Elbow,
			WLPose::EAction::Victory, WLPose::EAction::Point })
		{
			const FString Name = FString::Printf(TEXT("%s action %d"), B.Model, int32(Action));
			const WLPose::FInput Bar = WLPose::Seated(Rig, B, -UE_HALF_PI);
			const WLPose::FActionPose P = WLPose::ActionPose(Action, Bar.Hand[1], Bar.GripAlong[1], Bar.GripIn[1], 0.7f,
				WLPose::VictoryShoulder(Rig, Bar, Local, Bike), WLPose::ArmLength(Rig));
			WLPose::FGestureClock Clock;
			Clock.Start(false, Action == WLPose::EAction::Victory);
			// The IK arm: shoulder to elbow plus elbow to wrist, the lengths the reference pose carries
			auto SegmentLen = [&](int32 Bone) { return static_cast<float>(Rig.RefLocal[Bone].GetTranslation().Size()); };
			const float Arm[2] = { SegmentLen(Rig.Bones[WLPose::LowerL]) + SegmentLen(Rig.Bones[WLPose::HandL]),
				SegmentLen(Rig.Bones[WLPose::LowerR]) + SegmentLen(Rig.Bones[WLPose::HandR]) };
			const int32 Frames = FMath::CeilToInt(Clock.FadeTime * 60.f);
			FVector LastHand[2], LastPalm[2];
			TArray<FQuat> LastFinger;
			LastFinger.SetNumZeroed(Rig.Num());
			bool bFirst = true;
			float MaxHand = 0.f, MaxPalm = 0.f, MaxFingerDeg = 0.f, Reach = 0.f, Palm = 0.f, ElbowFlare = 0.f;
			for (int32 Step = 0; Step <= Frames + 6; ++Step)
			{
				const float T = FMath::Min(Step / float(Frames), 1.f);
				Clock.Time = T * Clock.FadeTime;
				WLPose::FInput In = Bar;
				WLPose::ApplyAction(In, P, Clock.Blend()); // as AWLBike::UpdatePose does
				if (!TestTrue(*FString::Printf(TEXT("%s at %.0f%% solves"), *Name, T * 100.f), WLPose::Solve(Rig, In, Local, Bike)))
				{
					return true;
				}
				for (int32 i = 0; i < 2; ++i)
				{
					if (!P.Arm[i].bUsed)
					{
						continue;
					}
					const FVector Hand = Bike[Rig.Bones[i == 1 ? WLPose::HandR : WLPose::HandL]].GetLocation();
					const FVector PalmPos = Rig.GripBone[i] != INDEX_NONE ? Bike[Rig.GripBone[i]].GetLocation() : Hand;
					const FVector Elbow = Bike[Rig.Bones[i == 1 ? WLPose::LowerR : WLPose::LowerL]].GetLocation();
					Palm = FMath::Max(Palm, static_cast<float>(FVector::Dist(PalmPos, In.Grip[i])));
					if (!bFirst)
					{
						MaxHand = FMath::Max(MaxHand, static_cast<float>(FVector::Dist(Hand, LastHand[i])));
						MaxPalm = FMath::Max(MaxPalm, static_cast<float>(FVector::Dist(PalmPos, LastPalm[i])));
					}
					LastHand[i] = Hand;
					LastPalm[i] = PalmPos;
					if (T >= 1.f)
					{
						// The target lies within the arm, so the hand really reaches the action
						const FVector Shoulder = Bike[Rig.Bones[i == 1 ? WLPose::UpperR : WLPose::UpperL]].GetLocation();
						Reach = FMath::Max(Reach, static_cast<float>(FVector::Dist(Shoulder, In.Hand[i])) / Arm[i]);
						if (Action == WLPose::EAction::Victory)
						{
							// 129.2: the winner's arms are stretched; the target carries the palm's offset, so measure the pose
							const float Bend = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct((Elbow - Shoulder).GetSafeNormal(), (Hand - Elbow).GetSafeNormal())));
							TestTrue(*FString::Printf(TEXT("%s side %d: stretched arm (%.0f deg)"), *Name, i, Bend), Bend >= 8.f && Bend <= 40.f);
							Reach = 0.f;
						}
						if (Action == WLPose::EAction::Elbow && i == 1)
						{
							const FVector Line = Hand - Shoulder;
							ElbowFlare = Line.IsNearlyZero() ? 0.f : static_cast<float>(FMath::PointDistToLine(Elbow, Line.GetSafeNormal(), Shoulder));
						}
					}
				}
				// Finger joints are local rotations: the concept allows 15 degrees per frame
				for (int32 S = 0; S < 2; ++S)
				{
					for (int32 f = 0; f < 5; ++f)
					{
						for (int32 j = 0; j < 3; ++j)
						{
							const int32 Bone = Rig.Finger[S][f][j];
							if (Bone == INDEX_NONE)
							{
								continue;
							}
							const FQuat Now = Local[Bone].GetRotation();
							if (!bFirst)
							{
								MaxFingerDeg = FMath::Max(MaxFingerDeg,
									static_cast<float>(FMath::RadiansToDegrees(LastFinger[Bone].AngularDistance(Now))));
							}
							LastFinger[Bone] = Now;
						}
					}
				}
				bFirst = false;
				if (Step == Frames + 6 && Action == WLPose::EAction::ThumbUp)
				{
					// The thumb points up out of the fist, the way a rider raises it
					const int32 T0 = Rig.Finger[1][0][0], T2 = Rig.Finger[1][0][2];
					if (T0 != INDEX_NONE && T2 != INDEX_NONE)
					{
						const FVector Dir = (Bike[T2].GetLocation() - Bike[T0].GetLocation()).GetSafeNormal();
						AddInfo(FString::Printf(TEXT("%s thumb up: thumb %.2f up, %.2f inboard"), B.Model, Dir.Z, -Dir.Y));
						TestTrue(*FString::Printf(TEXT("%s: the raised thumb points up (%.2f)"), B.Model, Dir.Z), Dir.Z >= 0.3f);
					}
				}
			}
			AddInfo(FString::Printf(TEXT("%s: reach %.2f of the arm, palm %.2f cm off, hand max %.1f cm, palm max %.1f cm, fingers max %.1f deg per frame, elbow flare %.1f cm"),
				*Name, Reach, Palm, MaxHand, MaxPalm, MaxFingerDeg, ElbowFlare));
			TestTrue(*FString::Printf(TEXT("%s: the target is within the arm (%.2f)"), *Name, Reach), Reach <= 0.95f);
			TestTrue(*FString::Printf(TEXT("%s: the palm follows (%.2f cm off)"), *Name, Palm), Palm <= 2.f);
			TestTrue(*FString::Printf(TEXT("%s: the hand glides (%.1f cm per frame)"), *Name, MaxHand), MaxHand <= 3.f);
			TestTrue(*FString::Printf(TEXT("%s: the palm glides (%.1f cm per frame)"), *Name, MaxPalm), MaxPalm <= 3.f);
			TestTrue(*FString::Printf(TEXT("%s: the fingers turn smoothly (%.1f deg per frame)"), *Name, MaxFingerDeg), MaxFingerDeg <= 15.f);
			if (Action == WLPose::EAction::Elbow)
			{
				TestTrue(*FString::Printf(TEXT("%s: the elbow flares out (%.1f cm off the shoulder-hand line)"), *Name, ElbowFlare), ElbowFlare >= 5.f);
			}
		}
	}
	// 129.3: the movements as the game runs them, at 60 Hz: a change of hold one hand after the other, braking, and the
	// whole stop and start. The hands lift off and land, nothing jumps
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		const int32 Watched[] = { WLPose::Pelvis, WLPose::Head, WLPose::HandL, WLPose::HandR, WLPose::LowerL, WLPose::LowerR, WLPose::CalfL, WLPose::CalfR, WLPose::BallL, WLPose::BallR };
		TArray<FVector> Last;
		// The largest step of the watched bones since the last call
		auto Moved = [&]()
		{
			float Most = 0.f;
			TArray<FVector> Now;
			for (const int32 Bone : Watched)
			{
				Now.Add(Bike[Rig.Bones[Bone]].GetLocation());
				Most = Last.Num() ? FMath::Max(Most, float(FVector::Dist(Now.Last(), Last[Now.Num() - 1]))) : 0.f;
			}
			Last = Now;
			return Most;
		};
		const int32 Holds = WLPose::PoseCount(B);
		for (int32 From = 0; From < Holds; ++From)
		{
			for (int32 To = 0; To < Holds; ++To)
			{
				const WLPose::FInput A = WLPose::Seated(Rig, B, 0.f, 0.f, From), Z = WLPose::Seated(Rig, B, 0.f, 0.f, To);
				WLPose::FGripClock Clock;
				Clock.Pose = From;
				Clock.GoTo(To);
				Last.Reset();
				float Most = 0.f, Palm = 0.f, Lift = 0.f, Turned = 0.f;
				for (int32 Step = 0; From != To && Step <= 60; ++Step)
				{
					// Half the changes turn round after 0.4 s
					if (Step == 24 && (From + To) % 2)
					{
						Clock.GoTo(From);
						Turned = 1.f;
					}
					const bool bBack = Turned > 0.f;
					const WLPose::FInput In = WLPose::ChangeHold(bBack ? Z : A, bBack ? A : Z, Clock.Blend, Clock.bLeftFirst);
					TestTrue(TEXT("solves"), WLPose::Solve(Rig, In, Local, Bike));
					Most = FMath::Max(Most, Moved());
					for (int32 i = 0; i < 2; ++i)
					{
						Palm = FMath::Max(Palm, float(FVector::Dist(Bike[Rig.GripBone[i]].GetLocation(), In.Grip[i])));
						Lift = FMath::Max(Lift, float(FMath::PointDistToLine(In.Grip[i], (Z.Grip[i] - A.Grip[i]).GetSafeNormal(), A.Grip[i])));
					}
					Clock.Tick(1.f / 60.f, Clock.Pose, Holds);
				}
				if (From != To)
				{
					TestTrue(FString::Printf(TEXT("%s hold %d to %d%s: %.1f cm per frame, palm %.1f cm off its way, lifted %.1f cm"), B.Model, From, To,
						Turned > 0.f ? TEXT(" and back") : TEXT(""), Most, Palm, Lift), Most <= 3.f && Palm <= 1.5f && Lift >= 2.f);
				}
			}
		}
		for (int32 S = 0; S < 2; ++S)
		{
			// The real clock: coasts, brakes to a halt, stands, sets off, breaks the start off after 0.7 s, sets off again.
			// The first strokes are slow (AWLBike)
			WLPose::FStopClock Clock;
			Clock.LastSpeedMps = 6.f;
			float Crank = WLPose::CoastCrankAngle(0.f, 0.f, false), Speed = 6.f, MostDown = 0.f, MostUp = 0.f, Slide = 0.f, Palm = 0.f, FootOff = 0.f;
			bool bSeen = false;
			FVector Road = FVector::ZeroVector;
			Last.Reset();
			for (int32 Step = 0; Step < 600; ++Step)
			{
				const float Dt = 1.f / 60.f;
				const bool bPush = (Step >= 300 && Step < 342) || Step >= 440;
				Speed = FMath::Max(0.f, Speed + (bPush ? 1.2f : Step > 30 ? -5.f : 0.f) * Dt);
				if (bPush)
				{
					Crank -= FMath::Lerp(1.f, 0.4f, Clock.Stop) * 80.f / 60.f * UE_TWO_PI * Dt;
				}
				WLPose::FStopClock::FRide Ride;
				Ride.SpeedMps = Speed;
				Ride.bNoPush = !bPush;
				Clock.Tick(Dt, Ride, S, Crank);
				bSeen |= Clock.bAhead && !Clock.bStopped;
				WLPose::FPosture P;
				P.Stop = Clock.Stop;
				P.Brake = Clock.Brake;
				P.StandSide = S;
				P.PushBackCm = Clock.TravelCm;
				const WLPose::FInput In = WLPose::Riding(Rig, B, Crank, 0.f, 0, P);
				TestTrue(TEXT("solves"), WLPose::Solve(Rig, In, Local, Bike));
				const float Move = Moved();
				(bPush ? MostUp : MostDown) = FMath::Max(bPush ? MostUp : MostDown, Move);
				for (int32 i = 0; i < 2; ++i)
				{
					Palm = FMath::Max(Palm, float(FVector::Dist(Bike[Rig.GripBone[i]].GetLocation(), In.Grip[i])));
					const float Off = FVector::Dist(Bike[Rig.Bones[WLPose::BallL + i]].GetLocation(), In.Ball[i]);
					// In the air the stand foot turns on its own line between pedal and road
					FootOff = FMath::Max(FootOff, i == S ? Off - 1.f : Off);
				}
				// The foot on the road does not slide along with the bike for the first 5 cm
				const FVector Foot = Bike[Rig.Bones[WLPose::BallL + S]].GetLocation() + FVector(Clock.TravelCm, 0.f, 0.f);
				if (Step == 299 || Step == 439)
				{
					TestTrue(FString::Printf(TEXT("%s stand %d: stands before the start (%.2f, %.1f cm)"), B.Model, S, Clock.Stop, Clock.TravelCm), Clock.Stop >= 1.f && Clock.TravelCm <= 0.f);
					Road = Foot;
				}
				else if (bPush && Clock.Stop > WLPose::StopReady && Clock.TravelCm < 5.f)
				{
					Slide = FMath::Max(Slide, float(FMath::Abs(Foot.X - Road.X)));
				}
			}
			TestTrue(FString::Printf(TEXT("%s stand %d: the stop is seen coming and ends in the saddle (%.2f)"), B.Model, S, Clock.Stop), bSeen && Clock.Stop <= 0.f);
			TestTrue(FString::Printf(TEXT("%s stand %d: stop %.1f, start %.1f cm per frame, palms %.1f, feet %.1f cm off, foot slides %.1f cm"), B.Model, S,
				MostDown, MostUp, Palm, FootOff, Slide), MostDown <= 3.f && MostUp <= 4.f /* the crank alone moves a foot 2.4 cm */ && Palm <= 1.f && FootOff <= 1.f && Slide <= 4.f);
		}
	}
	// 129.3: which hold the brakes and a stop ask for, through the hold's own clock
	{
		using EHold = WLBikeContacts::EGripPose;
		const float Dt = 1.f / 60.f;
		auto Frame = [&](WLPose::FGripClock& Grip, const WLPose::FStopClock& Stop, int32 Rule)
		{
			const int32 Hold = Stop.Hold(EHold::Hood, Grip), From = Grip.From, Pose = Grip.Pose;
			const float Blend = Grip.Blend;
			Grip.Lend(Hold >= 0);
			Grip.Tick(Dt, Hold >= 0 ? Hold : Rule, 3, Hold >= 0);
			// A new change starts from where the hands are: landed, or on the way back
			TestTrue(TEXT("no third hold half way"), Grip.Pose == Pose || Blend >= 1.f || Grip.Pose == From);
		};
		WLPose::FStopClock Brakes, Stands;
		Brakes.Brake = 1.f;
		Stands.Stop = 1.f;
		WLPose::FGripClock Grip;
		Grip.HabitLeft = 1000.f;
		Grip.Habit = 1;
		Grip.Pose = Grip.From = 2;
		for (int32 i = 0; i < 180; ++i) { Frame(Grip, Brakes, -1); }
		TestEqual(TEXT("braking in the drops stays there"), Grip.Pose, 2);
		for (int32 i = 0; i < 180; ++i) { Frame(Grip, Stands, -1); }
		TestEqual(TEXT("a stop brings the hands to the hoods, and they stay"), Grip.Pose, 0);
		// From the drops to the tops, braking half way: back to the drops, then to the hoods for the stop
		Grip.Pose = 2;
		Grip.GoTo(1);
		for (int32 i = 0; i < 20; ++i) { Frame(Grip, {}, 1); }
		for (int32 i = 0; i < 10; ++i) { Frame(Grip, Brakes, 1); }
		TestEqual(TEXT("braking on the way out of the drops turns round"), Grip.Pose, 2);
		for (int32 i = 0; i < 90; ++i) { Frame(Grip, Stands, 1); }
		TestEqual(TEXT("then the hoods"), Grip.Pose, 0);
		// The key's choice outlives the brakes, also one made while braking and one that is the hold already
		WLPose::FGripClock Chosen;
		Chosen.HabitLeft = 1000.f;
		Chosen.Choose(3);
		for (int32 i = 0; i < 90; ++i) { Frame(Chosen, Brakes, -1); }
		TestEqual(TEXT("braking takes the hands off the tops"), Chosen.Pose, 0);
		for (int32 i = 0; i < 90; ++i) { Frame(Chosen, {}, -1); }
		TestTrue(TEXT("the chosen hold comes back"), Chosen.Pose == 1 && Chosen.ChoiceLeft > 170.f);
		WLPose::FGripClock Same;
		Same.Habit = 0;
		Same.HabitLeft = 1000.f;
		Same.Pose = Same.From = 2;
		Same.Lend(true);
		Same.Choose(3); // from the drops on to the hoods
		Same.Pose = 0;  // where the free hand rides already
		Same.Lend(false);
		TestTrue(TEXT("a choice that is the hold already still counts"), Same.Pose == 0 && Same.ChoiceLeft > 170.f);
		// Slowing down that is no stop: a bend, and a ramp without brakes
		WLPose::FStopClock Bend, Ramp;
		float Crank = 0.f, Speed = 8.f;
		Bend.LastSpeedMps = Ramp.LastSpeedMps = Speed;
		for (int32 i = 0; i < 30; ++i)
		{
			Speed -= 6.f * Dt;
			WLPose::FStopClock::FRide Ride;
			Ride.SpeedMps = Speed;
			Ride.bNoPush = Ride.bForBend = true;
			Bend.Tick(Dt, Ride, 0, Crank);
			TestFalse(TEXT("a bend is no stop"), Bend.bAhead);
			Ride.SpeedMps = 8.f - 1.8f * Dt * (i + 1);
			Ride.bNoPush = Ride.bForBend = false;
			Ride.GradePercent = 18.f;
			Ramp.Tick(Dt, Ride, 0, Crank);
		}
		TestTrue(FString::Printf(TEXT("levers in the bend %.2f, none on the ramp %.2f"), Bend.Brake, Ramp.Brake), Bend.Brake > 0.5f && Bend.Stop <= 0.f && Ramp.Brake < 0.1f);
	}
	// 129.2: one gesture replaces another half way through its fade: the pose glides, hands and fingers alike
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		const WLPose::FInput Bar = WLPose::Seated(Rig, B, -UE_HALF_PI);
		const FVector Shoulder = WLPose::VictoryShoulder(Rig, Bar, Local, Bike);
		auto Applied = [&](WLPose::EAction Action, float Weight)
		{
			WLPose::FInput In = Bar;
			WLPose::ApplyAction(In, WLPose::ActionPose(Action, Bar.Hand[1], Bar.GripAlong[1], Bar.GripIn[1], 0.2f, Shoulder, WLPose::ArmLength(Rig)), Weight);
			return In;
		};
		for (int32 From = 1; From <= WLPose::ActionCount; ++From)
		{
			for (int32 To = 1; To <= WLPose::ActionCount; ++To)
			{
				for (const float Started : { 0.4f, 1.f })
				{
					const WLPose::FInput A = Applied(WLPose::EAction(From), Started), Z = Applied(WLPose::EAction(To), 1.f);
					const int32 Frames = FMath::RoundToInt(WLPose::FGestureClock::CrossSeconds * 60.f);
					FVector Last[2];
					TArray<FTransform> Before;
					float Hand = 0.f, Finger = 0.f;
					for (int32 Step = -1; From != To && Step <= Frames + 1; ++Step)
					{
						// The frame before is the old gesture alone, the frame after the new one alone
						const WLPose::FInput In = Step < 0 ? A : Step > Frames ? Z
							: WLPose::Blend(A, Z, WLPose::FGestureClock::Ease(Step / float(Frames)));
						TestTrue(TEXT("solves"), WLPose::Solve(Rig, In, Local, Bike));
						for (int32 i = 0; i < 2; ++i)
						{
							const FVector Now = Bike[Rig.Bones[WLPose::HandL + i]].GetLocation();
							Hand = Step < 0 ? Hand : FMath::Max(Hand, float(FVector::Dist(Now, Last[i])));
							Last[i] = Now;
							for (int32 f = 0; f < 5 && Step >= 0; ++f)
							{
								for (const int32 Bone : Rig.Finger[i][f])
								{
									Finger = FMath::Max(Finger, float(FMath::RadiansToDegrees(Local[Bone].GetRotation().AngularDistance(Before[Bone].GetRotation()))));
								}
							}
						}
						Before = Local;
					}
					TestTrue(FString::Printf(TEXT("%s gesture %d (%.1f) to %d glides: hand %.1f cm, fingers %.1f deg per frame"), B.Model, From, Started, To, Hand, Finger),
						Hand <= 3.f && Finger <= 15.f);
				}
			}
		}
	}
	// 38.10: the drink at 60 Hz, built the way AWLBike::UpdatePose builds it: the right hand leaves the bar,
	// takes the bottle out of the cage, lifts it to the mouth and puts it back. The bottle is never in the
	// air — its base sits in the cage or its grip sits in the palm — and no effector jumps more than the
	// concept allows (3 cm, 15 degrees) per frame
	// 97.2: for both figures, as Fit does: the female is shorter at the same leg length (shorter arm), and
	// her lower mouth is why MouthPoint moved
	auto CheckDrink = [this, &Local, &Bike](const WLPose::FRig& Rig, const TCHAR* Figure)
	{
		for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
		{
			const FString Name = FString::Printf(TEXT("%s %s drink"), Figure, B.Model);
			if (!TestTrue(*FString::Printf(TEXT("%s: the figure carries the bottle bone (Scripts/make_rider_model.py)"), *Name),
				Rig.BottleBone != INDEX_NONE))
			{
				continue;
			}
			const WLPose::FInput Bar = WLPose::Seated(Rig, B, -UE_HALF_PI, 0.f, WLPose::FreeHandPose(WLPose::GripKind(B)));
			const FVector BottleBase(B.BottleX, B.BottleY, B.BottleZ);
			const FVector BottleAxis = FVector(B.BottleDirX, B.BottleDirY, B.BottleDirZ).GetSafeNormal();
			const FVector Cage = BottleBase + BottleAxis * WLPose::BottleGrip;
			// The lean the figure needs to reach its cage, as AWLBike measures it once per run
			const float LeanMax = WLPose::DrinkLean(Rig, Bar, Cage, BottleAxis, Local, Bike);
			WLPose::Solve(Rig, Bar, Local, Bike);
			AddInfo(FString::Printf(TEXT("%s: the cage is %.0f cm from the shoulder, lean %.0f deg"), *Name,
				FVector::Dist(Bike[Rig.Bones[WLPose::UpperR]].GetLocation(), Cage), FMath::RadiansToDegrees(LeanMax)));
			// 97.2: the right shoulder drops forward first (DrinkShoulder), so a road bike needs at most 35
			// degrees of lean (32 for the female on the steel bike, 45 before the drop) instead of folding the trunk
			// ponytail: the city bike's cage is a metre from the shoulder and still needs over 60 degrees (60
			// male, 63 female, lips 13.4/10.9 cm over the bar); upgrade path: a higher cage on bike_damen
			// (WLBikeContacts BottleZ) or no drink there, then this exception goes
			const bool bCity = FCString::Strcmp(B.Model, TEXT("bike_damen")) == 0;
			TestTrue(*FString::Printf(TEXT("%s: the cage is within the arm with a lean (%.0f deg)"), *Name,
				FMath::RadiansToDegrees(LeanMax)), LeanMax <= FMath::DegreesToRadians(bCity ? 66.f : 35.f));
			// The drop really moves the shoulder (the figure has a clavicle to turn)
			WLPose::FInput Dropped = Bar;
			Dropped.ShoulderDrop = 1.f;
			WLPose::Solve(Rig, Dropped, Local, Bike);
			const FVector ShoulderDropped = Bike[Rig.Bones[WLPose::UpperR]].GetLocation();
			WLPose::Solve(Rig, Bar, Local, Bike);
			const FVector ShoulderSeated = Bike[Rig.Bones[WLPose::UpperR]].GetLocation();
			const float Drop = FVector::Dist(ShoulderDropped, ShoulderSeated);
			TestTrue(*FString::Printf(TEXT("%s: the shoulder drops %.1f cm forward and down"), *Name, Drop),
				Drop >= 6.f && ShoulderDropped.X > ShoulderSeated.X && ShoulderDropped.Z < ShoulderSeated.Z);
			// The shortest and longest drinks as well as the middle: at 6.5 s the window between lift and lower
			// is the shortest one the timetable leaves, from 7.5 s the drink has three gulps
			for (const float Duration : { 6.5f, 7.5f, 9.f })
			{
				const FString Run = FString::Printf(TEXT("%s %.1f s"), *Name, Duration);
				const int32 Frames = int32(Duration * 60.f);
				// 97.2: the drinking window between lift and lower, and its middle half
				const float WindowStart = WLPose::ActivityReach + WLPose::ActivityGrasp + WLPose::ActivityLift;
				const float WindowEnd = Duration - WindowStart;
				const float MidStart = FMath::Lerp(WindowStart, WindowEnd, 0.25f), MidEnd = FMath::Lerp(WindowStart, WindowEnd, 0.75f);
				FVector LastHand, LastPalm, LastBottle;
				TArray<FQuat> LastFinger;
				LastFinger.SetNumZeroed(Rig.Num());
				bool bFirst = true;
				float MaxHand = 0.f, MaxPalm = 0.f, MaxBottle = 0.f, MaxFingerDeg = 0.f, Reach = 0.f, Palm = 0.f, Air = 0.f;
				float AxisGap = 0.f, Clear[3] = { UE_BIG_NUMBER, UE_BIG_NUMBER, UE_BIG_NUMBER }, HeadUp = UE_BIG_NUMBER, Cap = 0.f;
				float ElbowBelowHand = UE_BIG_NUMBER, ElbowOverShoulder = -UE_BIG_NUMBER, ElbowOut = UE_BIG_NUMBER;
				float HeadOverBar = UE_BIG_NUMBER, PalmOverEye = -UE_BIG_NUMBER;
				FQuat Head0 = FQuat::Identity;
				int32 HandFrames = 0;
				for (int32 Step = 0; Step <= Frames + 30; ++Step)
				{
					const float T = Step / 60.f;
					WLPose::FInput Leaned = Bar;
					Leaned.BottleBase = BottleBase;
					Leaned.BottleAxis = BottleAxis;
					const float LeanNow = WLPose::ActivityLean(WLPose::EActivity::Drink, T, Duration);
					Leaned.TorsoPitch += LeanMax * LeanNow;
					Leaned.TorsoRoll += WLPose::DrinkRoll * LeanNow;
					Leaned.ShoulderDrop = LeanNow;
					Leaned.HeadPitch = WLPose::ActivityHead(WLPose::EActivity::Drink, T, Duration);
					if (!TestTrue(*FString::Printf(TEXT("%s at %.2f s solves"), *Run, T), WLPose::Solve(Rig, Leaned, Local, Bike)))
					{
						return;
					}
					WLPose::FActivityInput AIn;
					AIn.Palm[0] = Bar.Grip[0]; // the activity's path starts at the palm, as its targets are palms
					AIn.Palm[1] = Bar.Grip[1];
					AIn.Reach = WLPose::ArmLength(Rig);
					AIn.Grip = Cage;
					AIn.BottleAxis = BottleAxis;
					AIn.Mouth = WLPose::MouthPoint(Rig, Bike, Leaned.HeadPitch);
					const WLPose::FActivityPose P = WLPose::ActivityPose(WLPose::EActivity::Drink, T, Duration, AIn);
					// Leaned already carries the lean, the roll and the head (AWLBike::UpdatePose adds them to the
					// seated pose once; 38.10's test added the lean a second time here)
					WLPose::FInput In = Leaned;
					In.Bottle = P.Bottle;
					In.BottleAxis = P.BottleAxis;
					In.HeadPitch = P.HeadPitch;
					const float W = P.Weight[1];
					// The activity's hand is the palm (AWLBike::UpdatePose does the same): the palm goes where it
					// says, the wrist keeps its offset to it
					In.Hand[1] = Bar.Hand[1] + (P.Arm[1].Hand - Bar.Grip[1]) * W;
					In.Grip[1] = FMath::Lerp(Bar.Grip[1], P.Arm[1].Hand, W);
					const FVector Along = FMath::Lerp(Bar.GripAlong[1], P.Arm[1].Along, W);
					if (!Along.IsNearlyZero())
					{
						In.GripAlong[1] = Along.GetSafeNormal();
					}
					In.GripIn[1] = FMath::Lerp(Bar.GripIn[1], P.Arm[1].In, W);
					In.Fingers[1] = P.Fingers[1];
					In.FingerWeight[1] = P.FingerWeight[1];
					In.ArmPole[1] = FMath::Lerp(Bar.ArmPole[1], P.Arm[1].Pole, W);
					if (!TestTrue(*FString::Printf(TEXT("%s at %.2f s solves with the bottle"), *Run, T), WLPose::Solve(Rig, In, Local, Bike)))
					{
						return;
					}
					const FVector PalmPos = Bike[Rig.GripBone[1]].GetLocation();
					Palm = FMath::Max(Palm, static_cast<float>(FVector::Dist(PalmPos, In.Grip[1])));
					if (W >= 0.999f)
					{
						// Only where the hand really goes: on the way the target is a blend of bar and bottle, which
						// may lie beyond the arm (the solver keeps the wrist inside it either way)
						Reach = FMath::Max(Reach, static_cast<float>(FVector::Dist(Bike[Rig.Bones[WLPose::UpperR]].GetLocation(), In.Hand[1]))
							/ WLPose::ArmLength(Rig));
					}
					// The bottle: in the cage, or in the palm — never anywhere else. 97.2: in the hand its axis runs
					// BottleOffset off the palm, along the palm's normal, not through the palm
					const FVector BottleNow = Bike[Rig.BottleBone].GetLocation();
					const bool bInHand = P.Bottle == uint8(WLPose::EBottle::Hand);
					const FVector Axis = P.BottleAxis.GetSafeNormal();
					FVector Normal = Bike[Rig.Bones[WLPose::HandR]].GetRotation().RotateVector(Rig.PalmLocal[1]);
					Normal = (Normal - Axis * FVector::DotProduct(Normal, Axis)).GetSafeNormal();
					const FVector Want = bInHand ? PalmPos + Normal * WLPose::BottleOffset - Axis * WLPose::BottleGrip : BottleBase;
					Air = FMath::Max(Air, static_cast<float>(FVector::Dist(BottleNow, Want)));
					HandFrames += bInHand ? 1 : 0;
					if (bInHand)
					{
						// (g) the palm sits on the bottle's surface: its distance to the axis line is the offset
						const float ToAxis = FMath::PointDistToLine(PalmPos, Axis, BottleNow);
						AxisGap = FMath::Max(AxisGap, FMath::Abs(ToAxis - WLPose::BottleOffset));
						// (h) the bottle stays out of the chin, the chest and the thigh
						auto Bone = [&](WLPose::EBone E) { return Bike[Rig.Bones[E]].GetLocation(); };
						for (int32 k = 0; k <= 4; ++k)
						{
							const FVector Q = BottleNow + Axis * (21.7f * k / 4.f);
							const float C0 = FMath::Min(FVector::Dist(Q, Bone(WLPose::Neck)), FVector::Dist(Q, Bone(WLPose::Head) - FVector(0.f, 0.f, 8.f)));
							Clear[0] = FMath::Min(Clear[0], C0);
							Clear[1] = FMath::Min(Clear[1], static_cast<float>(FMath::Min(FMath::PointDistToSegment(Q, Bone(WLPose::Spine2), Bone(WLPose::Spine3)),
								FMath::PointDistToSegment(Q, Bone(WLPose::Spine3), Bone(WLPose::Spine4)))));
							Clear[2] = FMath::Min(Clear[2], static_cast<float>(FMath::PointDistToSegment(Q, Bone(WLPose::ThighR), Bone(WLPose::CalfR))));
						}
						if (T > WindowStart && T < WindowEnd)
						{
							// (k) the cap is at the lips, which follow the head's tilt
							Cap = FMath::Max(Cap, static_cast<float>(FVector::Dist(BottleNow + Axis * (WLPose::BottleGrip + WLPose::BottleToCap),
								WLPose::MouthPoint(Rig, Bike, In.HeadPitch))));
							// (j) the elbow hangs below the hand, out to the side and not above the shoulder
							const FVector Elbow = Bone(WLPose::LowerR), Shoulder = Bone(WLPose::UpperR);
							ElbowBelowHand = FMath::Min(ElbowBelowHand, static_cast<float>(Bone(WLPose::HandR).Z - Elbow.Z));
							ElbowOverShoulder = FMath::Max(ElbowOverShoulder, static_cast<float>(Elbow.Z - Shoulder.Z));
							ElbowOut = FMath::Min(ElbowOut, static_cast<float>(Elbow.Y - Shoulder.Y));
							// (l) 97.5: the hand stays under the eyes (the glasses' bone sits between them), so it
							// does not hide the face
							if (Rig.Accessory[WLPose::Glasses] != INDEX_NONE)
							{
								PalmOverEye = FMath::Max(PalmOverEye, static_cast<float>(PalmPos.Z - Bike[Rig.Accessory[WLPose::Glasses]].GetLocation().Z));
							}
						}
					}
					// 97.2: the head stays over the bar on the reach (the left hand holds it)
					// measured at the lips, not the skull base: 5 cm over the bar at the head bone left the face at bar height
					HeadOverBar = FMath::Min(HeadOverBar, static_cast<float>(WLPose::MouthPoint(Rig, Bike, In.HeadPitch).Z - Bar.Grip[0].Z));
					// (i) the head tilts back over the middle of the drinking
					if (Step == 0)
					{
						Head0 = Bike[Rig.Bones[WLPose::Head]].GetRotation();
					}
					else if (T > MidStart && T < MidEnd)
					{
						HeadUp = FMath::Min(HeadUp, static_cast<float>((Bike[Rig.Bones[WLPose::Head]].GetRotation() * Head0.Inverse()).RotateVector(FVector::XAxisVector).Z));
					}
					if (!bFirst)
					{
						const FVector Hand = Bike[Rig.Bones[WLPose::HandR]].GetLocation();
						MaxHand = FMath::Max(MaxHand, static_cast<float>(FVector::Dist(Hand, LastHand)));
						MaxPalm = FMath::Max(MaxPalm, static_cast<float>(FVector::Dist(PalmPos, LastPalm)));
						MaxBottle = FMath::Max(MaxBottle, static_cast<float>(FVector::Dist(BottleNow, LastBottle)));
					}
					LastHand = Bike[Rig.Bones[WLPose::HandR]].GetLocation();
					LastPalm = PalmPos;
					LastBottle = BottleNow;
					for (int32 f = 0; f < 5; ++f)
					{
						for (int32 j = 0; j < 3; ++j)
						{
							const int32 Bone = Rig.Finger[1][f][j];
							if (Bone == INDEX_NONE)
							{
								continue;
							}
							if (!bFirst)
							{
								MaxFingerDeg = FMath::Max(MaxFingerDeg,
									static_cast<float>(FMath::RadiansToDegrees(LastFinger[Bone].AngularDistance(Local[Bone].GetRotation()))));
							}
							LastFinger[Bone] = Local[Bone].GetRotation();
						}
					}
					bFirst = false;
				}
				AddInfo(FString::Printf(TEXT("%s: reach %.2f, palm %.2f cm off, hand max %.1f, palm max %.1f, bottle max %.1f, off %.1f cm, fingers max %.1f deg, in hand %d frames"),
					*Run, Reach, Palm, MaxHand, MaxPalm, MaxBottle, Air, MaxFingerDeg, HandFrames));
				TestTrue(*FString::Printf(TEXT("%s: the target is within the arm (%.2f)"), *Run, Reach), Reach <= 0.95f);
				TestTrue(*FString::Printf(TEXT("%s: the palm follows (%.2f cm off)"), *Run, Palm), Palm <= 2.f);
				TestTrue(*FString::Printf(TEXT("%s: the hand glides (%.1f cm per frame)"), *Run, MaxHand), MaxHand <= 3.f);
				TestTrue(*FString::Printf(TEXT("%s: the palm glides (%.1f cm per frame)"), *Run, MaxPalm), MaxPalm <= 3.f);
				TestTrue(*FString::Printf(TEXT("%s: the bottle never jumps (%.1f cm per frame)"), *Run, MaxBottle), MaxBottle <= 3.f);
				TestTrue(*FString::Printf(TEXT("%s: the bottle is never in the air (%.1f cm off)"), *Run, Air), Air <= 2.5f);
				TestTrue(*FString::Printf(TEXT("%s: the bottle really leaves the cage (%d frames in the hand)"), *Run, HandFrames), HandFrames >= int32(3.f * 60.f));
				TestTrue(*FString::Printf(TEXT("%s: the fingers turn smoothly (%.1f deg per frame)"), *Run, MaxFingerDeg), MaxFingerDeg <= 15.f);
				AddInfo(FString::Printf(TEXT("%s: palm to axis %.2f cm off the offset, clear of chin %.1f, chest %.1f, thigh %.1f cm, head up %.2f, cap %.1f cm off the lips, elbow %.1f below the hand, %.1f over the shoulder, %.1f out, head %.1f cm over the bar, palm %.1f cm over the eyes"),
					*Run, AxisGap, Clear[0], Clear[1], Clear[2], HeadUp, Cap, ElbowBelowHand, ElbowOverShoulder, ElbowOut, HeadOverBar, PalmOverEye));
				TestTrue(*FString::Printf(TEXT("%s: the hand stays below the eyes (%.1f cm over)"), *Run, PalmOverEye), PalmOverEye <= -2.5f);
				TestTrue(*FString::Printf(TEXT("%s: the palm is on the bottle, not in it (%.2f cm off)"), *Run, AxisGap), AxisGap <= 0.5f);
				TestTrue(*FString::Printf(TEXT("%s: the bottle stays out of the chin (%.1f cm)"), *Run, Clear[0]), Clear[0] >= 6.f);
				TestTrue(*FString::Printf(TEXT("%s: the bottle stays out of the chest (%.1f cm)"), *Run, Clear[1]), Clear[1] >= 12.f);
				TestTrue(*FString::Printf(TEXT("%s: the bottle stays out of the thigh (%.1f cm)"), *Run, Clear[2]), Clear[2] >= 9.f);
				TestTrue(*FString::Printf(TEXT("%s: the head tilts back while drinking (%.2f)"), *Run, HeadUp), HeadUp >= FMath::Sin(FMath::DegreesToRadians(24.f)));
				TestTrue(*FString::Printf(TEXT("%s: the cap is at the lips (%.1f cm)"), *Run, Cap), Cap <= 1.5f);
				TestTrue(*FString::Printf(TEXT("%s: the elbow hangs below the hand (%.1f cm)"), *Run, ElbowBelowHand), ElbowBelowHand >= 8.f);
				TestTrue(*FString::Printf(TEXT("%s: the elbow stays below the shoulder (%.1f cm over)"), *Run, ElbowOverShoulder), ElbowOverShoulder <= 5.f);
				TestTrue(*FString::Printf(TEXT("%s: the elbow points out (%.1f cm)"), *Run, ElbowOut), ElbowOut >= 0.f);
				// 97.2: the city bike's reach is the deepest (lips 13.4 cm over the bar, female 10.9); a roll that grows with the lean
				// only moved the right shoulder out, needed more lean and put the head lower
				TestTrue(*FString::Printf(TEXT("%s: the head stays over the bar (%.1f cm)"), *Run, HeadOverBar), HeadOverBar >= 5.f);
			}
		}
	};
	CheckDrink(Rig, TEXT("male"));
	const USkeletalMesh* Female = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Rider/rider_female_high/SkeletalMeshes/rider_female_high.rider_female_high"));
	if (TestNotNull(TEXT("the female rider is imported (Scripts/build_all.sh)"), Female))
	{
		const WLPose::FRig FemaleRig = WLPose::MakeRig(Female->GetRefSkeleton());
		if (TestTrue(TEXT("the female figure makes a rig"), FemaleRig.bValid && FemaleRig.GripBone[1] != INDEX_NONE))
		{
			CheckDrink(FemaleRig, TEXT("female"));
		}
	}
	// 38.10: the shake, at 60 Hz: one arm hangs off the shoulder and swings sideways; 97.1: the second arm
	// follows only after the first is back on the bar; the bottle stays in its cage
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		const FString Name = FString::Printf(TEXT("%s shake"), B.Model);
		const WLPose::FInput Bar = WLPose::Seated(Rig, B, -UE_HALF_PI);
		if (!WLPose::Solve(Rig, Bar, Local, Bike))
		{
			return true;
		}
		const FVector BottleBase(B.BottleX, B.BottleY, B.BottleZ);
		WLPose::FActivityInput AIn;
		for (int32 i = 0; i < 2; ++i)
		{
			AIn.Palm[i] = Bar.Grip[i];
			AIn.Shoulder[i] = Bike[Rig.Bones[i == 1 ? WLPose::UpperR : WLPose::UpperL]].GetLocation();
		}
		AIn.Reach = WLPose::ArmLength(Rig);
		AIn.BottleAxis = FVector(B.BottleDirX, B.BottleDirY, B.BottleDirZ).GetSafeNormal();
		AIn.bShakeOther = true;
		const float Duration = 2.f * 3.5f + WLPose::FActivityClock::ShakeRegrip;
		AIn.ShakeSwitch = 0.5f * Duration;
		// 97.1: one hand always holds the bike, and both regrip between the two arms
		for (const bool bOther : {false, true})
		{
			WLPose::FActivityInput W = AIn;
			W.bShakeOther = bOther;
			const float D = bOther ? Duration : 3.5f;
			W.ShakeSwitch = 0.5f * D;
			int32 Both = 0, OnBar = 0;
			for (int32 s = 0; s <= int32(D * 60.f); ++s)
			{
				const float T = s / 60.f;
				const WLPose::FActivityPose Q = WLPose::ActivityPose(WLPose::EActivity::Shake, T, D, W);
				Both += Q.Weight[0] > 0.f && Q.Weight[1] > 0.f;
				OnBar += T > 1.f && T < D - 1.f && Q.Weight[0] == 0.f && Q.Weight[1] == 0.f;
			}
			TestEqual(*FString::Printf(TEXT("%s: never both hands off the bar (other %d)"), *Name, int32(bOther)), Both, 0);
			if (bOther)
			{
				TestTrue(*FString::Printf(TEXT("%s: both hands regrip between the arms (%d frames)"), *Name, OnBar), OnBar >= 12);
			}
		}
		// 97.5: the legs over one crank turn, thigh and shin of each side: the hanging hand stays out of their path
		TArray<TPair<FVector, FVector>> Legs[2];
		for (int32 c = 0; c < 12; ++c)
		{
			if (WLPose::Solve(Rig, WLPose::Seated(Rig, B, c * UE_TWO_PI / 12.f), Local, Bike))
			{
				for (int32 i = 0; i < 2; ++i)
				{
					const FVector Hip = Bike[Rig.Bones[i ? WLPose::ThighR : WLPose::ThighL]].GetLocation();
					const FVector Knee = Bike[Rig.Bones[i ? WLPose::CalfR : WLPose::CalfL]].GetLocation();
					const FVector Ankle = Bike[Rig.Bones[i ? WLPose::FootR : WLPose::FootL]].GetLocation();
					Legs[i].Emplace(Hip, Knee);
					Legs[i].Emplace(Knee, Ankle);
				}
			}
		}
		WLPose::Solve(Rig, Bar, Local, Bike);
		float LegGap[2] = { UE_BIG_NUMBER, UE_BIG_NUMBER }, FlopLow = UE_BIG_NUMBER, FlopHigh = -UE_BIG_NUMBER;
		const int32 Frames = int32(Duration * 60.f);
		FVector LastHand[2], LastPalm[2];
		TArray<FQuat> LastFinger;
		LastFinger.SetNumZeroed(Rig.Num());
		bool bMoved[2] = {};
		float MaxHand = 0.f, MaxPalmGlide = 0.f, MaxFingerDeg = 0.f, Reach = 0.f, Palm = 0.f, Air = 0.f;
		float Drop[2] = {}, SwingLow = 1e9f, SwingHigh = -1e9f, Open = 0.f;
		float Used[2] = {};
		for (int32 Step = 0; Step <= Frames + 30; ++Step)
		{
			const float T = Step / 60.f;
			const WLPose::FActivityPose P = WLPose::ActivityPose(WLPose::EActivity::Shake, T, Duration, AIn);
			WLPose::FInput In = Bar;
			In.BottleBase = BottleBase;
			In.Bottle = P.Bottle;
			In.BottleAxis = P.BottleAxis;
			for (int32 i = 0; i < 2; ++i)
			{
				if (P.Weight[i] <= 0.f)
				{
					continue;
				}
				In.Hand[i] = Bar.Hand[i] + (P.Arm[i].Hand - Bar.Grip[i]) * P.Weight[i];
				In.Grip[i] = FMath::Lerp(Bar.Grip[i], P.Arm[i].Hand, P.Weight[i]);
				const FVector Along = FMath::Lerp(Bar.GripAlong[i], P.Arm[i].Along, P.Weight[i]);
				if (!Along.IsNearlyZero())
				{
					In.GripAlong[i] = Along.GetSafeNormal();
				}
				In.GripIn[i] = FMath::Lerp(Bar.GripIn[i], P.Arm[i].In, P.Weight[i]);
				In.Fingers[i] = P.Fingers[i];
				In.FingerWeight[i] = P.FingerWeight[i];
				In.ArmPole[i] = FMath::Lerp(Bar.ArmPole[i], P.Arm[i].Pole, P.Weight[i]);
				Used[i] = FMath::Max(Used[i], P.Weight[i]);
			}
			if (!WLPose::Solve(Rig, In, Local, Bike))
			{
				return true;
			}
			// The bottle stays in the cage, lying the way the cage holds it: the shake must carry the cage's
			// axis through, or the cap jumps out of it
			Air = FMath::Max(Air, static_cast<float>(FVector::Dist(Bike[Rig.BottleBone].GetLocation(), In.BottleBase)));
			for (int32 i = 0; i < 2; ++i)
			{
				const FVector Hand = Bike[Rig.Bones[i == 1 ? WLPose::HandR : WLPose::HandL]].GetLocation();
				const FVector PalmPos = Bike[Rig.GripBone[i]].GetLocation();
				const FVector Shoulder = Bike[Rig.Bones[i == 1 ? WLPose::UpperR : WLPose::UpperL]].GetLocation();
				if (P.Weight[i] >= 0.999f)
				{
					// Where the arm really goes: at a low weight the wrist is still on the bar, which is at
					// arm's length from the shoulder by itself
					Reach = FMath::Max(Reach, static_cast<float>(FVector::Dist(Shoulder, In.Hand[i])) / WLPose::ArmLength(Rig));
					// The hand hangs open, while the bar's grip curls it: every finger's first bone lies along
					// the hand's line (54.6: the reference pose bends it about 55 degrees into the palm at the
					// knuckle), the joints after it are back at the reference pose
					const FQuat HandRot = Bike[Rig.Bones[i == 1 ? WLPose::HandR : WLPose::HandL]].GetRotation();
					const FVector HandAim = HandRot.RotateVector(Rig.AimLocal[i]);
					const FVector HandPalm = HandRot.RotateVector(Rig.PalmLocal[i]);
					for (int32 f = 0; f < 5; ++f)
					{
						for (int32 j = 0; j < 3; ++j)
						{
							const int32 Bone = Rig.Finger[i][f][j];
							if (Bone != INDEX_NONE && f > 0 && j == 0 && Rig.Finger[i][f][1] != INDEX_NONE)
							{
								const FVector Dir = Bike[Rig.Finger[i][f][1]].GetLocation() - Bike[Bone].GetLocation();
								Open = FMath::Max(Open, FMath::Abs(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(
									FVector::DotProduct(Dir, HandPalm), FVector::DotProduct(Dir, HandAim))))));
							}
							else if (Bone != INDEX_NONE && (f > 0 || j > 0))
							{
								Open = FMath::Max(Open, static_cast<float>(FMath::RadiansToDegrees(
									Local[Bone].GetRotation().AngularDistance(Rig.RefLocal[Bone].GetRotation()))));
							}
						}
					}
				}
				Palm = FMath::Max(Palm, static_cast<float>(FVector::Dist(PalmPos, In.Grip[i])));
				if (P.Weight[i] >= 0.999f)
				{
					// The hand hangs off the shoulder and swings sideways: an arm that stays put does not read
					// as a shake. 97.1: only while the arm fully hangs (at least 1 s per arm), so the bar's Y
					// of the regrip does not count as swing; both arms hang, the swing is the right one's
					Drop[i] = FMath::Max(Drop[i], static_cast<float>(Shoulder.Z - Hand.Z));
					if (i == 1)
					{
						SwingLow = FMath::Min(SwingLow, static_cast<float>(Hand.Y));
						SwingHigh = FMath::Max(SwingHigh, static_cast<float>(Hand.Y));
						// 97.5: the loose wrist flops sideways with the swing (the hand's line against the vertical)
						const FVector Aim = Bike[Rig.Bones[WLPose::HandR]].GetRotation().RotateVector(Rig.AimLocal[1]);
						const float Flop = FMath::RadiansToDegrees(FMath::Atan2(Aim.Y, -Aim.Z));
						FlopLow = FMath::Min(FlopLow, Flop);
						FlopHigh = FMath::Max(FlopHigh, Flop);
					}
					// 97.5: the hand hangs beside the leg, clear of the thigh and the knee over the whole crank turn
					for (const TPair<FVector, FVector>& Seg : Legs[i])
					{
						LegGap[i] = FMath::Min(LegGap[i], static_cast<float>(FMath::Min(FMath::PointDistToSegment(Hand, Seg.Key, Seg.Value),
							FMath::PointDistToSegment(PalmPos, Seg.Key, Seg.Value))));
					}
				}
				// A hand on the bar is no frame to measure a move from: the arm only moves while its weight is
				// above zero, so the first of those frames has nothing to compare with
				if (bMoved[i])
				{
					MaxHand = FMath::Max(MaxHand, static_cast<float>(FVector::Dist(Hand, LastHand[i])));
					MaxPalmGlide = FMath::Max(MaxPalmGlide, static_cast<float>(FVector::Dist(PalmPos, LastPalm[i])));
					for (int32 f = 0; f < 5; ++f)
					{
						for (int32 j = 0; j < 3; ++j)
						{
							const int32 Bone = Rig.Finger[i][f][j];
							if (Bone != INDEX_NONE)
							{
								MaxFingerDeg = FMath::Max(MaxFingerDeg,
									static_cast<float>(FMath::RadiansToDegrees(LastFinger[Bone].AngularDistance(Local[Bone].GetRotation()))));
							}
						}
					}
				}
				LastHand[i] = Hand;
				LastPalm[i] = PalmPos;
				for (int32 f = 0; f < 5; ++f)
				{
					for (int32 j = 0; j < 3; ++j)
					{
						const int32 Bone = Rig.Finger[i][f][j];
						if (Bone != INDEX_NONE)
						{
							LastFinger[Bone] = Local[Bone].GetRotation();
						}
					}
				}
				bMoved[i] = true;
			}
		}
		AddInfo(FString::Printf(TEXT("%s: reach %.2f, palm %.1f cm off, hand max %.1f, palm max %.1f, fingers max %.1f deg, hang %.0f/%.0f cm, swing %.0f cm, open %.1f deg"),
			*Name, Reach, Palm, MaxHand, MaxPalmGlide, MaxFingerDeg, Drop[0], Drop[1], SwingHigh - SwingLow, Open));
		// 97.1: the left arm follows after a regrip, never both at once
		TestTrue(*FString::Printf(TEXT("%s: the right arm shakes (%.2f of the run)"), *Name, Used[1]), Used[1] >= 0.9f);
		TestTrue(*FString::Printf(TEXT("%s: the left arm follows (%.2f)"), *Name, Used[0]), Used[0] >= 0.999f);
		for (int32 i = 0; i < 2; ++i)
		{
			TestTrue(*FString::Printf(TEXT("%s: the hand %d hangs %.0f cm below the shoulder"), *Name, i, Drop[i]), Drop[i] >= 30.f);
		}
		TestTrue(*FString::Printf(TEXT("%s: the hand swings %.0f cm sideways"), *Name, SwingHigh - SwingLow), SwingHigh - SwingLow >= 6.f);
		AddInfo(FString::Printf(TEXT("%s: leg gap %.1f/%.1f cm, wrist flop %.0f to %.0f deg"), *Name, LegGap[0], LegGap[1], FlopLow, FlopHigh));
		for (int32 i = 0; i < 2; ++i)
		{
			TestTrue(*FString::Printf(TEXT("%s: the hand %d hangs clear of the leg (%.1f cm)"), *Name, i, LegGap[i]), LegGap[i] >= 16.f);
		}
		TestTrue(*FString::Printf(TEXT("%s: the wrist flops with the swing (%.0f deg)"), *Name, FlopHigh - FlopLow), FlopHigh - FlopLow >= 20.f);
		TestTrue(*FString::Printf(TEXT("%s: the target is within the arm (%.2f)"), *Name, Reach), Reach <= 0.95f);
		TestTrue(*FString::Printf(TEXT("%s: the palm follows (%.1f cm off)"), *Name, Palm), Palm <= 2.f);
		TestTrue(*FString::Printf(TEXT("%s: the hand glides (%.1f cm per frame)"), *Name, MaxHand), MaxHand <= 3.f);
		TestTrue(*FString::Printf(TEXT("%s: the palm glides (%.1f cm per frame)"), *Name, MaxPalmGlide), MaxPalmGlide <= 3.f);
		TestTrue(*FString::Printf(TEXT("%s: the fingers turn smoothly (%.1f deg per frame)"), *Name, MaxFingerDeg), MaxFingerDeg <= 15.f);
		TestTrue(*FString::Printf(TEXT("%s: the hand hangs open (%.1f deg off)"), *Name, Open), Open <= 2.f);
		TestTrue(*FString::Printf(TEXT("%s: the bottle stays in the cage (%.1f cm off)"), *Name, Air), Air <= 2.5f);
	}
	return true;
}

#endif
