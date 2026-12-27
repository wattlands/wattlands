#include "WLCameraDirector.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// 85.1: the dynamic camera's director: every shot comes, it moves slowly, and it cuts only at the
// trackside camera
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCameraDynamicTest, "Wattlands.Camera.Dynamic",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCameraDynamicTest::RunTest(const FString& Parameters)
{
	using namespace WLCamera;
	float Cycle = 0.f;
	for (const EShot Shot : Sequence)
	{
		Cycle += ShotSeconds(Shot);
	}

	// Two full cycles at 60 fps, the trackside shot allowed; the rider never passes, so it runs its time
	for (const bool bTrackside : { true, false })
	{
		FDirector Director;
		TSet<int32> Seen;
		FDirector::FResult Last = Director.Tick(0.f, bTrackside, false);
		int32 Cuts = 0, Changes = 0, WorldTicks = 0;
		float MaxYaw = 0.f, MaxArm = 0.f;
		EShot Shot = Director.Shot();
		for (int32 Frame = 0; Frame < int32(2.f * Cycle * 60.f) + 30; ++Frame) // half a second spare for float sums
		{
			const FDirector::FResult Now = Director.Tick(1.f / 60.f, bTrackside, false);
			Seen.Add(int32(Director.Shot()));
			Changes += Director.Shot() != Shot;
			Cuts += Now.bCut;
			WorldTicks += Now.bWorldShot;
			if (Now.bCut)
			{
				TestTrue(TEXT("a cut goes into or out of the trackside shot"),
					Shot == EShot::Trackside || Director.Shot() == EShot::Trackside);
			}
			else if (!Now.bWorldShot && !Last.bWorldShot)
			{
				// Slow: at 60 fps less than a degree and 10 cm per frame, through the blends as well. The
				// tightest spot is the front-to-crane blend without trackside (190 deg over BlendSeconds, about
				// 0.8 deg a frame): new shot angles or a shorter blend show up here first
				MaxYaw = FMath::Max(MaxYaw, FMath::Abs(Now.View.Rotation.Yaw - Last.View.Rotation.Yaw));
				MaxArm = FMath::Max(MaxArm, FMath::Abs(Now.View.Arm - Last.View.Arm));
			}
			Shot = Director.Shot();
			Last = Now;
		}
		const FString Mode = bTrackside ? TEXT("with trackside") : TEXT("without trackside");
		TestTrue(Mode + TEXT(": yaw moves slowly"), MaxYaw < 1.f);
		TestTrue(Mode + TEXT(": arm moves slowly"), MaxArm < 10.f);
		TestTrue(Mode + TEXT(": the camera never stands still"), MaxYaw > 0.05f);
		if (bTrackside)
		{
			TestEqual(TEXT("all six shots come"), Seen.Num(), 6);
			TestEqual(TEXT("two trackside shots a cycle, each cut in and out"), Cuts, 2 * 2 * 2);
			TestEqual(TEXT("seven shots a cycle"), Changes, 2 * SequenceCount);
		}
		else
		{
			TestEqual(TEXT("five shots without the trackside camera"), Seen.Num(), 5);
			TestEqual(TEXT("no cut without the trackside camera"), Cuts, 0);
			TestEqual(TEXT("no world shot"), WorldTicks, 0);
		}
	}

	// The rider passing ends the trackside shot at once, with a cut back onto the rider
	FDirector Director;
	while (Director.Shot() != EShot::Trackside)
	{
		Director.Tick(0.5f, true, false);
	}
	Director.Tick(1.f, true, false);
	const FDirector::FResult After = Director.Tick(1.f / 60.f, true, true);
	TestTrue(TEXT("passing ends the trackside shot"), Director.Shot() == EShot::LowSide);
	TestTrue(TEXT("with a cut"), After.bCut && !After.bWorldShot);

	// 94.12: -wlviewphase jumps into the sequence, so clips share the director but not the opening shot
	FDirector Phased;
	Phased.Skip(10.f);
	TestTrue(TEXT("ten seconds is still the glide"), Phased.Shot() == EShot::Glide && FMath::IsNearlyEqual(Phased.Clock, 10.f, 0.01f));
	Phased.Skip(ShotSeconds(EShot::Glide) - 10.f + 3.f); // past the glide, three seconds into the trackside shot
	TestTrue(TEXT("a phase lands in another shot"), Phased.Shot() == EShot::Trackside && FMath::IsNearlyEqual(Phased.Clock, 3.f, 0.01f));
	Phased.Skip(Cycle); // a whole sequence further is the same spot again
	TestTrue(TEXT("a full cycle repeats the shot"), Phased.Shot() == EShot::Trackside && FMath::IsNearlyEqual(Phased.Clock, 3.f, 0.01f));
	return true;
}

// 106.21: the trackside camera stands ahead in riding order on a normal edge and on a reverse twin, for a
// normal rider, a turned bike and an oncoming rider: direction parity, placement and the pass check agree,
// or the shot ends in the frame it was placed
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCameraTracksideTest, "Wattlands.Camera.Trackside",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCameraTracksideTest::RunTest(const FString& Parameters)
{
	using namespace WLCamera;
	for (const bool bReverse : { false, true })
	{
		for (const bool bRidingOtherWay : { false, true })
		{
			const bool bAgainstSpline = AgainstSpline(bReverse, bRidingOtherWay);
			const FString Mode = FString::Printf(TEXT("%s edge, %s: "), bReverse ? TEXT("reverse") : TEXT("forward"),
				bRidingOtherWay ? TEXT("riding the other way") : TEXT("riding normally"));
			TestEqual(Mode + TEXT("direction parity"), bAgainstSpline, bReverse != bRidingOtherWay);
			// Rider at 10000 cm on the spline; against the spline its distance runs the other way
			const float Direction = bAgainstSpline ? -1.f : 1.f;
			const float CameraCm = TracksideAheadCm(10000.f, bAgainstSpline);
			TestTrue(Mode + TEXT("the camera stands 35 m ahead in riding order"), (CameraCm - 10000.f) * Direction > 3499.f);
			auto PassedAfter = [&](float RiddenCm)
			{
				return TracksidePassed((10000.f + Direction * RiddenCm) - CameraCm, bAgainstSpline);
			};
			TestFalse(Mode + TEXT("not passed at the start"), PassedAfter(0.f));
			TestFalse(Mode + TEXT("not passed 12 m before the camera"), PassedAfter(2300.f));
			TestTrue(Mode + TEXT("passed once 12 m beyond the camera"), PassedAfter(4701.f));
		}
	}
	return true;
}

#endif
