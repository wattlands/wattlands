#include "WLDayNight.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLDayNightTest, "Wattlands.DayNight.Cycle",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLDayNightTest::RunTest(const FString& Parameters)
{
	// Fixed modes: morning, noon, evening, night
	TestEqual(TEXT("morning"), WLDayNight::Hour(1, 0.0), 6.f);
	TestEqual(TEXT("noon"), WLDayNight::Hour(2, 0.0), 12.f);
	TestEqual(TEXT("evening"), WLDayNight::Hour(3, 0.0), 18.f);
	TestEqual(TEXT("night"), WLDayNight::Hour(4, 0.0), 0.f);
	// Real time: start at 8 o'clock, one day in 24 minutes (1 min per hour)
	TestEqual(TEXT("real time start"), WLDayNight::Hour(0, 0.0), 8.f);
	TestEqual(TEXT("real time after 4 min"), WLDayNight::Hour(0, 240.0), 12.f);
	TestEqual(TEXT("real time after 8 min"), WLDayNight::Hour(0, 480.0), 16.f);

	// Sun: high at noon, below the horizon at midnight, at the horizon at 6 and 18 o'clock
	TestTrue(TEXT("noon sun"), WLDayNight::Elevation(12.f) > 60.f);
	TestTrue(TEXT("night sun below"), WLDayNight::Elevation(0.f) < -60.f);
	TestTrue(TEXT("sunrise at the horizon"), FMath::Abs(WLDayNight::Elevation(6.f)) < 1.f);
	TestTrue(TEXT("sunset at the horizon"), FMath::Abs(WLDayNight::Elevation(18.f)) < 1.f);

	// Night level: 0 during the day, 1 at night, twilight in between (windows and street lamps)
	TestEqual(TEXT("day"), WLDayNight::NightFactor(12.f), 0.f);
	TestEqual(TEXT("night"), WLDayNight::NightFactor(0.f), 1.f);
	TestTrue(TEXT("twilight"), WLDayNight::NightFactor(18.f) > 0.3f && WLDayNight::NightFactor(18.f) < 0.9f);

	// Every mode has a name
	for (int32 Mode = 0; Mode < WLDayNight::NumModes; ++Mode)
	{
		TestTrue(FString::Printf(TEXT("name %d"), Mode), FString(WLDayNight::Name(Mode)).Len() > 0);
	}
	return true;
}

#endif
