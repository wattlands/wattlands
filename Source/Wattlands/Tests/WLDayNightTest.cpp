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

	// 117.1: Neon is night whatever the menu says (PIE prefixes the level name); the station stands still in mode 0 only
	for (int32 Mode = 0; Mode < WLDayNight::NumModes; ++Mode)
	{
		TestEqual(FString::Printf(TEXT("Neon in mode %d"), Mode), WLDayNight::WorldHour(Mode, TEXT("UEDPIE_0_Neon"), 240.0), 22.f);
		TestEqual(FString::Printf(TEXT("City in mode %d"), Mode), WLDayNight::WorldHour(Mode, TEXT("City"), 240.0), WLDayNight::Hour(Mode, 240.0));
	}
	TestEqual(TEXT("station stands still"), WLDayNight::WorldHour(0, TEXT("Station"), 240.0), 10.f);
	TestEqual(TEXT("station at noon"), WLDayNight::WorldHour(2, TEXT("Station"), 240.0), 12.f);
	// 124: its star goes round in 25 minutes
	int32 Dark = 0;
	WLDayNight::FStar Before = WLDayNight::StationStar(0.0);
	TestEqual(TEXT("the star starts where hour 10 has it"), Before.ElevationDeg, 60.f);
	for (int32 Second = 1; Second <= 1500; ++Second)
	{
		const WLDayNight::FStar Star = WLDayNight::StationStar(Second);
		TestTrue(TEXT("star light 0..1"), Star.Day >= 0.f && Star.Day <= 1.f);
		TestTrue(TEXT("the star does not jump"), FMath::Abs(Star.ElevationDeg - Before.ElevationDeg) < 0.6f && FMath::Abs(Star.Day - Before.Day) < 0.08f);
		TestTrue(TEXT("day for the first five minutes"), Second > 300 || Star.Day == 1.f);
		Dark += Star.Day <= 0.f;
		Before = Star;
	}
	TestTrue(FString::Printf(TEXT("%d of 1500 s are dark"), Dark), Dark >= 180 && Dark <= 270);

	// Sun: high at noon, below the horizon at midnight, at the horizon at 6 and 18 o'clock
	TestTrue(TEXT("noon sun"), WLDayNight::Elevation(12.f) > 60.f);
	TestTrue(TEXT("night sun below"), WLDayNight::Elevation(0.f) < -60.f);
	TestTrue(TEXT("sunrise at the horizon"), FMath::Abs(WLDayNight::Elevation(6.f)) < 1.f);
	TestTrue(TEXT("sunset at the horizon"), FMath::Abs(WLDayNight::Elevation(18.f)) < 1.f);

	// Night level: 0 during the day, 1 at night, twilight in between (windows and street lamps)
	TestEqual(TEXT("day"), WLDayNight::NightFactor(12.f), 0.f);
	TestEqual(TEXT("night"), WLDayNight::NightFactor(0.f), 1.f);
	TestTrue(TEXT("twilight"), WLDayNight::NightFactor(18.f) > 0.3f && WLDayNight::NightFactor(18.f) < 0.9f);

	// 118.1: the low sun of the Ice world, only by day and only there; the length of the day stays
	TestEqual(TEXT("ice noon"), WLDayNight::SunHeight(TEXT("UEDPIE_0_Ice"), WLDayNight::Elevation(12.f)), 16.f, 0.01f);
	TestEqual(TEXT("ice midnight"), WLDayNight::SunHeight(TEXT("Ice"), WLDayNight::Elevation(0.f)), -70.f, 0.01f);
	TestEqual(TEXT("alps noon"), WLDayNight::SunHeight(TEXT("Alps"), WLDayNight::Elevation(12.f)), 70.f, 0.01f);
	TestEqual(TEXT("still day at 8"), WLDayNight::NightFactor(8.f), 0.f);

	// Every mode has a name
	for (int32 Mode = 0; Mode < WLDayNight::NumModes; ++Mode)
	{
		TestTrue(FString::Printf(TEXT("name %d"), Mode), FString(WLDayNight::Name(Mode)).Len() > 0);
	}
	return true;
}

#endif
