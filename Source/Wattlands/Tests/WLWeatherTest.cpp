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

	// 118.1: in the Ice world it falls as snow, the road stays dry
	TestEqual(TEXT("ice dry"), WLWeather::Wetness(2, TEXT("Ice")), 0.f);
	TestEqual(TEXT("alps wet"), WLWeather::Wetness(2, TEXT("Alps")), 1.f);

	// Fog: thick haze, no cloud cover needed
	TestTrue(TEXT("fog haze"), WLWeather::FogExtra(3) > 1.f);
	// 123.4: the fog of the Desert is dust: a name and a colour of its own, everywhere else the grey of before
	TestEqual(TEXT("sandstorm"), FString(WLWeather::Name(3, TEXT("UEDPIE_0_Desert"))), FString(TEXT("Sandsturm")));
	TestEqual(TEXT("fog elsewhere"), FString(WLWeather::Name(3, TEXT("City"))), FString(TEXT("Nebel")));
	TestEqual(TEXT("sun is sun"), FString(WLWeather::Name(0, TEXT("Desert"))), FString(TEXT("Sonne")));
	TestTrue(TEXT("grey fog elsewhere"), WLWeather::FogColor(TEXT("Coast")).Equals(FLinearColor(0.55f, 0.57f, 0.6f)));
	const FLinearColor Dust = WLWeather::FogColor(TEXT("Desert"));
	TestTrue(TEXT("dust is brown, not yellow"), Dust.R > Dust.G && Dust.G - Dust.B < Dust.R - Dust.G);
	TestEqual(TEXT("fog wet"), WLWeather::Wetness(3), 0.f);

	// 117.1: a road that is always wet is no rain, and only Neon has one
	TestEqual(TEXT("City road dry without rain"), WLWeather::StandingWet(TEXT("City")), 0.f);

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
