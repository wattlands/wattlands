#include "WLDevCycle.h"
#include "WLSeason.h"
#include "WLWeather.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLDevCycleTest, "Wattlands.Atmosphere.Cycle",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLDevCycleTest::RunTest(const FString& Parameters)
{
	// Eleven states: four hours, three seasons at noon, four weather modes at noon in summer
	TestEqual(TEXT("eleven states"), WLDevCycle::NumSteps, 11);
	const float ExpectedHours[4] = { 6.f, 12.f, 18.f, 0.f };
	for (int32 i = 0; i < 4; ++i)
	{
		TestEqual(TEXT("hour of a step"), WLDevCycle::Hour(i), ExpectedHours[i]);
	}
	TestEqual(TEXT("hours after the fourth"), WLDevCycle::Hour(4), 12.f);
	TestEqual(TEXT("summer"), WLDevCycle::Season(4), 1);
	TestEqual(TEXT("autumn"), WLDevCycle::Season(5), 2);
	TestEqual(TEXT("winter"), WLDevCycle::Season(6), 3);
	TestEqual(TEXT("weather states are clear"), WLDevCycle::Season(7), 1);
	TestEqual(TEXT("sun"), WLDevCycle::Weather(7), 0);
	TestEqual(TEXT("fog last"), WLDevCycle::Weather(10), 3);

	// Step at time: one state per length, wrapping; off without a length
	TestEqual(TEXT("first state"), WLDevCycle::StepAt(0.0, 3.f), 0);
	TestEqual(TEXT("still first"), WLDevCycle::StepAt(2.9, 3.f), 0);
	TestEqual(TEXT("second state"), WLDevCycle::StepAt(3.0, 3.f), 1);
	TestEqual(TEXT("wrap"), WLDevCycle::StepAt(33.0, 3.f), 0);
	TestEqual(TEXT("off"), WLDevCycle::StepAt(5.0, 0.f), -1);

	// Every change is blended over the last second of its step
	TestEqual(TEXT("still the first state"), WLDevCycle::BlendAt(2.0, 3.f).From, 0);
	TestEqual(TEXT("blend target"), WLDevCycle::BlendAt(2.5, 3.f).To, 1);
	TestTrue(TEXT("blend starts"), WLDevCycle::BlendAt(2.5, 3.f).Alpha > 0.4f);
	TestTrue(TEXT("blend ends"), WLDevCycle::BlendAt(2.99, 3.f).Alpha > 0.9f);
	TestEqual(TEXT("no blend without a length"), WLDevCycle::BlendAt(2.5, 0.f).From, -1);
	TestEqual(TEXT("hour in the blend"), WLDevCycle::Hour(WLDevCycle::BlendAt(3.f, 3.f)), 12.f);
	// 18 to 0 goes on to midnight: halfway is 21 o'clock, not noon
	TestEqual(TEXT("dusk runs into midnight"), WLDevCycle::Hour(WLDevCycle::BlendAt(8.5f, 3.f)), 21.f);

	// The cycle wins over the profile and the dev flags while it runs
	const WLDevCycle::FBlend Saved = WLDevCycle::Current();
	WLDevCycle::Current().From = 5;
	WLDevCycle::Current().To = 6;
	WLDevCycle::Current().Alpha = 0.f;
	TestEqual(TEXT("season from the cycle"), WLSeason::EffectiveMode(1), 2);
	WLDevCycle::Current().From = 9;
	WLDevCycle::Current().To = 10;
	TestEqual(TEXT("weather from the cycle"), WLWeather::EffectiveMode(0), 2);
	WLDevCycle::Current() = Saved;
	return true;
}

#endif
