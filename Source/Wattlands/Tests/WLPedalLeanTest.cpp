#include "WLPhysics.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPedalLeanTest, "Wattlands.Bike.PedalLean",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPedalLeanTest::RunTest(const FString& Parameters)
{
	// 51.2: an unknown cadence (online rider, no cadence sensor) turns the cranks at 80 rpm, not a racing 85;
	// a measured cadence wins, and a rider who is not pushing stands still
	TestEqual(TEXT("unknown cadence: 80 rpm"), WLPhysics::DefaultCadenceRpm, 80.f, 0.001f);
	TestEqual(TEXT("silent sensor while pushing"), WLPhysics::CadenceRpm(0.f, 200.f), 80.f, 0.001f);
	TestEqual(TEXT("silent sensor while standing"), WLPhysics::CadenceRpm(0.f, 0.f), 0.f, 0.001f);
	TestEqual(TEXT("measured cadence wins"), WLPhysics::CadenceRpm(93.f, 200.f), 93.f, 0.001f);
	// A measured cadence turns the cranks even at 0 W, a broken measurement falls back instead of reaching the crank
	TestEqual(TEXT("measured cadence at 0 W"), WLPhysics::CadenceRpm(93.f, 0.f), 93.f, 0.001f);
	TestEqual(TEXT("negative measurement falls back"), WLPhysics::CadenceRpm(-5.f, 200.f), 80.f, 0.001f);
	// 23.10: a coasting rider does not rock, a pedalling one does, more with effort and out of the saddle
	TestEqual(TEXT("coasting"), WLPhysics::PedalLeanAmplitudeDeg(0.f, 1.f, 1.f), 0.f, 0.001f);
	const float Steady = WLPhysics::PedalLeanAmplitudeDeg(85.f, 0.6f, 0.f);
	TestTrue(TEXT("steady is small"), Steady > 0.4f && Steady < 2.f);
	TestTrue(TEXT("more with effort"), WLPhysics::PedalLeanAmplitudeDeg(85.f, 1.2f, 0.f) > Steady);
	TestTrue(TEXT("more standing, away from the pushing leg"), WLPhysics::PedalLeanAmplitudeDeg(85.f, 0.6f, 1.f) < -Steady);
	TestTrue(TEXT("low cadence rocks less"), WLPhysics::PedalLeanAmplitudeDeg(30.f, 0.6f, 0.f) < Steady);
	TestTrue(TEXT("spinning rocks more"), WLPhysics::PedalLeanAmplitudeDeg(100.f, 0.6f, 0.f) > Steady);
	TestTrue(TEXT("sprint stays a wobble"), FMath::Abs(WLPhysics::PedalLeanAmplitudeDeg(120.f, 1.2f, 1.f)) < 5.f);

	// The pushing leg tips the bike to its side: right pedal at the front-bottom (135°) tips right, left (315°) left
	TestEqual(TEXT("right push tips right"), WLPhysics::PedalLeanDeg(3.f * UE_PI / 4.f, 2.f), 2.f, 0.001f);
	TestEqual(TEXT("left push tips left"), WLPhysics::PedalLeanDeg(7.f * UE_PI / 4.f, 2.f), -2.f, 0.001f);
	// A negative crank angle is the same position one turn earlier and must tip the same way
	TestEqual(TEXT("negative angle wraps"), WLPhysics::PedalLeanDeg(3.f * UE_PI / 4.f - UE_TWO_PI, 2.f), 2.f, 0.001f);
	TestTrue(TEXT("quarter turn before tips left"), WLPhysics::PedalLeanDeg(-UE_PI / 4.f, 2.f) < 0.f);
	TestEqual(TEXT("no amplitude, no lean"), WLPhysics::PedalLeanDeg(3.f * UE_PI / 4.f, 0.f), 0.f, 0.001f);
	// One crank turn later the lean repeats, so the rocking never jumps at the wrap
	TestEqual(TEXT("periodic"), WLPhysics::PedalLeanDeg(0.3f, 1.5f), WLPhysics::PedalLeanDeg(0.3f + UE_TWO_PI, 1.5f), 0.001f);
	// Equal pushes on both sides: the average over a full crank turn is level
	float Sum = 0.f;
	for (int32 i = 0; i < 360; ++i)
	{
		Sum += WLPhysics::PedalLeanDeg(FMath::DegreesToRadians(float(i)), 1.f);
	}
	TestEqual(TEXT("level on average"), Sum / 360.f, 0.f, 0.001f);
	return true;
}

#endif
