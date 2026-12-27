#include "WLCameraDirector.h"
#include "WLDayNight.h"
#include "WLLook.h"
#include "WLNameTags.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLLookTest, "Wattlands.Look.ExposureAndSky",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLLookTest::RunTest(const FString& Parameters)
{
	// PIE prefixes the level name, so the table matches on a part of it
	TestTrue(TEXT("night is darker than day"), WLLook::Exposure(TEXT("UEDPIE_0_City"), 1.f).Bias < WLLook::Exposure(TEXT("City"), 0.f).Bias - 1.f);
	TestEqual(TEXT("Neon at noon is as bright as the others"), WLLook::Exposure(TEXT("Neon"), 0.f).Bias, WLLook::Exposure(TEXT("City"), 0.f).Bias);
	TestTrue(TEXT("Neon at night keeps its signs from clipping"), WLLook::Exposure(TEXT("Neon"), 1.f).Bias < 0.f);
	TestFalse(TEXT("the station keeps the exposure of its map"), WLLook::HasExposure(TEXT("Station")));

	// 117.1: only Neon has a night of its own, the others keep the numbers they always had
	for (const TCHAR* Map : { TEXT("City"), TEXT("Alps"), TEXT("Station") })
	{
		const WLLook::FNight Old = WLLook::Night(Map);
		TestEqual(FString::Printf(TEXT("night haze in %s"), Map), Old.Fog, FLinearColor(0.015f, 0.02f, 0.04f, 1.f));
		TestEqual(FString::Printf(TEXT("night haze density in %s"), Map), Old.FogFactor, 3.f);
		TestEqual(FString::Printf(TEXT("moon colour in %s"), Map), Old.Moon, FLinearColor(0.45f, 0.55f, 0.9f, 1.f));
		TestTrue(FString::Printf(TEXT("moon from the map's sun in %s"), Map), Old.MoonLux < 0.f);
		TestEqual(FString::Printf(TEXT("dry road in %s"), Map), WLLook::RoadWet(Map), 0.f);
	}
	// 125.1: rose evening and a morning haze on the Coast alone
	for (const TCHAR* Map : { TEXT("City"), TEXT("Alps"), TEXT("Jungle"), TEXT("Desert") })
	{
		TestEqual(FString::Printf(TEXT("low sun in %s"), Map), WLLook::Evening(Map).Sun, FLinearColor(1.f, 0.86f, 0.74f, 1.f));
		TestEqual(FString::Printf(TEXT("haze of the evening in %s"), Map), WLLook::Evening(Map).FogShare, 0.f);
		TestEqual(FString::Printf(TEXT("no sea mist in %s"), Map), WLLook::SeaMist(Map, 7.f), 0.f);
	}
	const WLLook::FEvening Rose = WLLook::Evening(TEXT("Coast"));
	TestTrue(TEXT("no yellow in the light of the Coast"), Rose.Sun.G - Rose.Sun.B < 0.06f && Rose.Fog.B > Rose.Fog.G);
	TestEqual(TEXT("sea mist at seven"), WLLook::SeaMist(TEXT("Coast"), 7.f), 1.f);
	TestEqual(TEXT("gone at nine"), WLLook::SeaMist(TEXT("Coast"), 9.f), 0.f);
	const WLLook::FNight Neon = WLLook::Night(TEXT("Neon"));
	TestTrue(TEXT("violet haze in Neon"), Neon.Fog.R > Neon.Fog.G && Neon.Fog.B > Neon.Fog.G);
	TestTrue(TEXT("a moon, but a night"), Neon.MoonLux > 0.f && Neon.MoonLux <= 1.f);
	TestTrue(TEXT("the road of Neon is wet"), WLLook::RoadWet(TEXT("Neon")) > 0.f);

	TestTrue(TEXT("pass clouds above the 2.6 km peaks"), WLLook::FairCloudBaseKm(TEXT("Alps")) > 2.6f);
	TestTrue(TEXT("coast clouds above the 0.9 km peaks"), WLLook::FairCloudBaseKm(TEXT("Coast")) > 0.9f);
	for (const TCHAR* Map : { TEXT("Neon"), TEXT("Station"), TEXT("Menu"), TEXT("Stelvio"), TEXT("Sella"), TEXT("Jungle"), TEXT("Ice") })
	{
		TestEqual(FString::Printf(TEXT("no fair clouds in %s"), Map), WLLook::FairCloudBaseKm(Map), 0.f);
	}

	// 123.4: stars over the Desert in a clear night, not under clouds and not over the Ice, which has its northern lights
	TestEqual(TEXT("stars at midnight"), WLLook::Stars(TEXT("UEDPIE_0_Desert"), 1.f, 0.f), 1.f);
	TestEqual(TEXT("none by day"), WLLook::Stars(TEXT("Desert"), 0.f, 0.f), 0.f);
	TestEqual(TEXT("none in the sandstorm"), WLLook::Stars(TEXT("Desert"), 1.f, 1.f), 0.f);
	TestFalse(TEXT("the Ice keeps its own sky"), WLLook::HasStars(TEXT("Ice")));
	TestTrue(TEXT("fair clouds in the Desert by day"), WLLook::FairCloudBaseKm(TEXT("Desert")) > 0.f);

	TestTrue(TEXT("cloud shadows in the Alps"), WLLook::HasCloudShadows(TEXT("Alps")));
	TestFalse(TEXT("none on the coast"), WLLook::HasCloudShadows(TEXT("Coast")));

	TestEqual(TEXT("coarser leaves in the Jungle"), WLLook::NanitePixels(TEXT("UEDPIE_0_Jungle")), 2.f);
	TestEqual(TEXT("not in the City"), WLLook::NanitePixels(TEXT("City")), 1.f);

	// 120.1: morning mist in the valley of the Alps, 122: and of the Stelvio
	TestEqual(TEXT("mist at 7"), WLLook::ValleyMist(TEXT("Alps"), 7.f), 1.f);
	TestTrue(TEXT("still some when a ride starts at 8"), WLLook::ValleyMist(TEXT("UEDPIE_0_Alps"), 8.f) > 0.5f);
	TestEqual(TEXT("none at noon"), WLLook::ValleyMist(TEXT("Alps"), 12.f), 0.f);
	TestEqual(TEXT("none at midnight"), WLLook::ValleyMist(TEXT("Alps"), 0.f), 0.f);
	TestEqual(TEXT("mist on the Stelvio"), WLLook::ValleyMist(TEXT("Stelvio"), 7.f), 1.f);
	for (const TCHAR* Map : { TEXT("Sella"), TEXT("Coast"), TEXT("City") })
	{
		TestEqual(FString::Printf(TEXT("no mist in %s"), Map), WLLook::ValleyMist(Map, 7.f), 0.f);
	}

	// 119.1: no green filter over the Jungle; the others keep the gain of their map
	const TOptional<FVector4> Gain = WLLook::ColorGain(TEXT("UEDPIE_0_Jungle"));
	TestTrue(TEXT("the Jungle is nearly neutral"), Gain.IsSet() && FMath::Min3(Gain->X, Gain->Y, Gain->Z) > 0.9);
	TestFalse(TEXT("no gain for the City"), WLLook::ColorGain(TEXT("City")).IsSet());
	TestFalse(TEXT("nor for Neon"), WLLook::ColorGain(TEXT("Neon")).IsSet());
	// 119.4
	TestEqual(TEXT("mist at seven"), WLLook::Mist(TEXT("Jungle"), 7.f), 1.f);
	TestEqual(TEXT("clear at noon"), WLLook::Mist(TEXT("Jungle"), 12.f), 0.f);
	TestTrue(TEXT("a veil in the evening"), WLLook::Mist(TEXT("Jungle"), 20.f) > 0.3f && WLLook::Mist(TEXT("Jungle"), 20.f) < 0.4f);
	TestEqual(TEXT("no mist elsewhere"), WLLook::Mist(TEXT("Coast"), 7.f), 0.f);

	TestEqual(TEXT("sun at the horizon"), WLDayNight::LowSun(0.f), 1.f);
	TestEqual(TEXT("high sun"), WLDayNight::LowSun(40.f), 0.f);
	TestEqual(TEXT("night"), WLDayNight::LowSun(-20.f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCameraFeelTest, "Wattlands.Camera.Feel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCameraFeelTest::RunTest(const FString& Parameters)
{
	using namespace WLCamera;
	const FView Behind = { 450.f, FVector(0.f, 0.f, 120.f), FRotator(-10.f, 0.f, 0.f), 80.f };
	const FView Slow = Feel(Behind, 15.f, 0.f);
	TestEqual(TEXT("slow and upright changes nothing"), Slow.Fov, Behind.Fov);
	TestEqual(TEXT("no roll upright"), Slow.Rotation.Roll, 0.0);
	TestEqual(TEXT("fast is wider"), Feel(Behind, 80.f, 0.f).Fov, 85.f);
	TestTrue(TEXT("rolls into the bend"), Feel(Behind, 30.f, 10.f).Rotation.Roll > 1.0);
	TestTrue(TEXT("and stays small"), Feel(Behind, 30.f, 45.f).Rotation.Roll <= 3.0);
	FView Side = Behind, Front = Behind;
	Side.Rotation.Yaw = 90.f;
	Front.Rotation.Yaw = 180.f;
	TestTrue(TEXT("the side view stays level"), FMath::Abs(Feel(Side, 30.f, 20.f).Rotation.Roll) < 0.01);
	TestTrue(TEXT("seen from the front the lean is mirrored"), Feel(Front, 30.f, 10.f).Rotation.Roll < -1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNameTagTest, "Wattlands.Look.NameTags",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNameTagTest::RunTest(const FString& Parameters)
{
	using namespace WLNameTags;
	const FTag Near = Make(FVector(1000.f, 0.f, 0.f), 20.f, 8, 1);
	const FTag Behind = Make(FVector(2000.f, 20.f, 0.f), 40.f, 8, 2);
	const FTag Beside = Make(FVector(2000.f, 900.f, 0.f), 40.f, 8, 3);
	const TArray<FTag> All = { Near, Behind, Beside };
	TestTrue(TEXT("the nearest shows"), Shows(Near, All));
	TestFalse(TEXT("the covered one gives way"), Shows(Behind, All));
	TestTrue(TEXT("the free one shows"), Shows(Beside, All));
	TestFalse(TEXT("none in front of the lens"), Shows(Make(FVector(200.f, 0.f, 0.f), 8.f, 8), {}));
	TestFalse(TEXT("none behind the camera"), Shows(Make(FVector(-900.f, 0.f, 0.f), 18.f, 8), {}));
	const FTag Lens = Make(FVector(200.f, 0.f, 0.f), 8.f, 8, 4);
	TestTrue(TEXT("a tag hidden at the lens hides nobody"), Shows(Near, { Lens, Near }));
	for (int32 i = 0; i < 4; ++i)
	{
		// frame numbers far from the game's own, whose tags Claim may still hold
		TestTrue(TEXT("a rider pulling away keeps his name"), Claim(Make(FVector(1000.f + i, 0.f, 0.f), 20.f, 8, 1), MAX_uint64 - 10 + i));
	}
	return true;
}

#endif
