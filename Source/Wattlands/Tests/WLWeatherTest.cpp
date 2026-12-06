#include "WLWeather.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWeatherTest, "Wattlands.Weather.Modes",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWeatherTest::RunTest(const FString& Parameters)
{
	// Sun: no clouds, dry, no extra haze
	TestEqual(TEXT("sun clouds"), WLWeather::Cloudiness(0), 0.f);
	TestEqual(TEXT("sun wet"), WLWeather::Wetness(0), 0.f);
	TestEqual(TEXT("sun haze"), WLWeather::FogExtra(0), 0.f);

	// Cloudy: clouds, but dry road
	TestEqual(TEXT("cloudy clouds"), WLWeather::Cloudiness(1), 1.f);
	TestEqual(TEXT("cloudy wet"), WLWeather::Wetness(1), 0.f);

	// Rain: clouds and wet road, some haze
	TestEqual(TEXT("rain clouds"), WLWeather::Cloudiness(2), 1.f);
	TestEqual(TEXT("rain wet"), WLWeather::Wetness(2), 1.f);

	// Fog: thick haze, no cloud cover needed
	TestTrue(TEXT("fog haze"), WLWeather::FogExtra(3) > 1.f);
	TestEqual(TEXT("fog wet"), WLWeather::Wetness(3), 0.f);

	// Outside the range everything falls back to sun
	TestEqual(TEXT("unknown mode"), WLWeather::Cloudiness(9), 0.f);

	// Every mode has a name
	for (int32 Mode = 0; Mode < WLWeather::NumModes; ++Mode)
	{
		TestTrue(FString::Printf(TEXT("name %d"), Mode), FString(WLWeather::Name(Mode)).Len() > 0);
	}
	return true;
}

#endif
