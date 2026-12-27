#include "WLBikeContacts.h"
#include "WLBikeLight.h"
#include "WLGear.h"
#include "WLShade.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// 126: lamps on in the dark, out in the light, and quiet between single trees
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBikeLightTest, "Wattlands.Bike.Light",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBikeLightTest::RunTest(const FString& Parameters)
{
	using namespace WLBikeLight;
	// The weather's figures: clear, cloudy, rain (WLWeather::Apply)
	const float Noon = Brightness(1.f, 0.f, 1.f, false), Shade = Brightness(1.f, 0.f, 1.f, true);
	TestTrue(TEXT("an open road at noon is bright"), Noon > BrightAbove);
	TestTrue(TEXT("shade at noon is dark"), Shade < DarkBelow);
	TestTrue(TEXT("clouds alone are bright"), Brightness(1.f, 0.55f, 1.2f, false) > BrightAbove);
	TestTrue(TEXT("rain alone is bright"), Brightness(1.f, 0.93f, 1.7f, false) > BrightAbove);
	TestTrue(TEXT("rain in the shade is dark"), Brightness(1.f, 0.93f, 1.7f, true) < DarkBelow);
	TestTrue(TEXT("night is dark"), Brightness(0.f, 0.f, 1.f, false) < DarkBelow);

	constexpr float Dt = 1.f / 60.f;
	FSwitch Lamp;
	auto Run = [&Lamp](float Seconds, float Light, bool bRoof)
	{
		int32 Switched = 0;
		for (float T = 0.f; T < Seconds; T += Dt)
		{
			const float Before = Lamp.Power();
			Switched += Lamp.Tick(Dt, Light, bRoof) ? 1 : 0;
			if (FMath::Abs(Lamp.Power() - Before) > 0.1f)
			{
				Switched += 100; // a jump
			}
		}
		return Switched;
	};
	Run(OffAfterS + 3.f, Noon, false);
	TestEqual(TEXT("out at noon"), Lamp.Power(), 0.f);
	Lamp.Tick(Dt, Noon, true);
	TestTrue(TEXT("a tunnel switches at once"), Lamp.bOn);
	Run(1.f, Noon, true);
	TestEqual(TEXT("full in the tunnel"), Lamp.Power(), 1.f);
	Run(OffAfterS - 0.2f, Noon, false);
	TestTrue(TEXT("still on right behind the tunnel"), Lamp.bOn);
	TestEqual(TEXT("then out, once and softly"), Run(OffAfterS + 1.f, Noon, false), 1);
	TestEqual(TEXT("gone"), Lamp.Power(), 0.f);
	TestEqual(TEXT("the evening switches once"), Run(3.f, Brightness(0.2f, 0.f, 1.f, false), false), 1);
	int32 Flicker = 0;
	for (int32 i = 0; i < 20; ++i) // a forest road with gaps
	{
		Flicker += Run(1.f, Shade, false) + Run(1.f, Noon, false);
	}
	TestEqual(TEXT("gaps of a second do not switch"), Flicker, 0);
	Run(OffAfterS + 3.f, Noon, false);
	Flicker = 0;
	for (int32 i = 0; i < 20; ++i)
	{
		Flicker += Run(0.2f, Shade, false) + Run(1.f, Noon, false);
	}
	TestEqual(TEXT("nor do spots of shade"), Flicker, 0);

	Lamp.Snap(true);
	Run(OffAfterS + 0.1f, Noon, false);
	TestFalse(TEXT("out"), Lamp.bOn);
	TestEqual(TEXT("no blink right after going out"), Run(AgainAfterS - 0.3f, Shade, false), 0);
	TestEqual(TEXT("but on if it stays dark"), Run(1.f, Shade, false), 1);

	// The mounts of every frame of the catalog
	for (const FWLGearItem& Item : WLGear::Catalog())
	{
		if (Item.Slot == EWLGearSlot::Frame)
		{
			const FString Model = WLGear::BikeModel(Item.Id);
			const WLBikeContacts::FBike& Bike = WLBikeContacts::Find(Model);
			TestEqual(TEXT("the model has a fit"), FString(Bike.Model), Model);
			TestTrue(*FString::Printf(TEXT("%s: front lamp ahead, rear lamp behind"), *Model),
				Bike.LampFrontX > 40.f && Bike.LampFrontZ > 70.f && Bike.LampRearX < -15.f && Bike.LampRearZ > 40.f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLShadeTest, "Wattlands.Bike.Shade",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLShadeTest::RunTest(const FString& Parameters)
{
	using namespace WLShade;
	const FVector Sun = FVector(0.0, 1.0, 1.0).GetSafeNormal(); // 45 degrees, from the right
	const FBox Unit(FVector(-50, -50, 0), FVector(50, 50, 100));

	FCasters House;
	House.Add(Unit, FTransform(FQuat::Identity, FVector(0, 1500, 0), FVector(20, 10, 10)), false); // 20 x 10 x 10 m, front at Y 1000
	TestTrue(TEXT("in front of the house"), House.Blocked(FVector(0, 500, 100), Sun));
	TestFalse(TEXT("past its corner"), House.Blocked(FVector(1100, 500, 100), Sun));
	TestFalse(TEXT("out of its shadow"), House.Blocked(FVector(0, -100, 100), Sun));
	TestFalse(TEXT("on the sunny side"), House.Blocked(FVector(0, 2500, 100), Sun));
	TestFalse(TEXT("inside a hollow box"), House.Blocked(FVector(0, 1500, 100), Sun));
	TestFalse(TEXT("sun below the horizon"), House.Blocked(FVector(0, 500, 100), FVector(0.0, 1.0, -0.1).GetSafeNormal()));

	FCasters Turned;
	Turned.Add(Unit, FTransform(FRotator(0.f, 90.f, 0.f), FVector(0, 1500, 0), FVector(20, 10, 10)), false); // 10 m wide now
	TestFalse(TEXT("a turned house is narrow"), Turned.Blocked(FVector(800, 0, 100), Sun));

	// The far tower of a low sun, several cells away, in every direction
	const FVector Low = FVector(1.0, 0.0, 0.15).GetSafeNormal();
	for (int32 Deg = 0; Deg < 360; Deg += 15)
	{
		const FRotator Turn(0.f, Deg, 0.f);
		FCasters Tower;
		Tower.Add(Unit, FTransform(FQuat::Identity, Turn.RotateVector(FVector(30000, 0, 0)), FVector(30, 30, 100)), false);
		TestTrue(*FString::Printf(TEXT("tower 300 m away at %d deg"), Deg), Tower.Blocked(FVector(0, 0, 100), Turn.RotateVector(Low)));
		TestFalse(*FString::Printf(TEXT("not against %d deg"), Deg), Tower.Blocked(FVector(0, 0, 100), Turn.RotateVector(FVector(-Low.X, 0.0, Low.Z))));
	}

	// Trees of 8 x 8 x 12 m at the kerb, 6 m to the right
	auto Shaded = [&Sun](const FCasters& Trees, double X)
	{
		int32 Count = 0;
		for (int32 i = 0; i < WLBikeLight::NumSamples; ++i)
		{
			Count += Trees.Blocked(FVector(X + WLBikeLight::SampleCm(i), 0, 100), Sun) ? 1 : 0;
		}
		return Count;
	};
	const FTransform Tree(FQuat::Identity, FVector(0, 600, 0), FVector(8, 8, 12));
	FCasters One, Row;
	One.Add(Unit, Tree, true);
	for (int32 i = -10; i <= 10; ++i)
	{
		Row.Add(Unit, FTransform(FQuat::Identity, FVector(i * 500.0, 600, 0), FVector(8, 8, 12)), true);
		Row.Add(Unit, FTransform(FQuat::Identity, FVector(i * 500.0, 1100, 0), FVector(8, 8, 18)), true);
	}
	FCasters Big;
	Big.Add(Unit, FTransform(FQuat::Identity, FVector(0, 1000, 0), FVector(16, 16, 20)), true);
	TestTrue(TEXT("a big tree does shade its spot"), Big.Blocked(FVector(0, 0, 100), Sun));
	TestFalse(TEXT("the thin edge of its crown does not"), Big.Blocked(FVector(600, 0, 100), Sun));
	FCasters Pair;
	const FTransform Slim(FQuat::Identity, FVector(0, 700, 0), FVector(7, 7, 14));
	Pair.Add(Unit, Slim, true);
	TestFalse(TEXT("light comes through one slim tree"), Pair.Blocked(FVector(0, 0, 100), Sun));
	Pair.Add(Unit, FTransform(FQuat::Identity, FVector(0, 1050, 0), FVector(7, 7, 20)), true);
	TestTrue(TEXT("but not through two"), Pair.Blocked(FVector(0, 0, 100), Sun));
	int32 Most = 0;
	for (double X = -3000; X <= 3000; X += 50)
	{
		Most = FMath::Max(Most, Shaded(Big, X));
	}
	TestTrue(TEXT("a big tree shades some of the points"), Most > 0);
	TestTrue(TEXT("but never enough for the lamps"), Most < WLBikeLight::ShadedSamples);
	TestTrue(TEXT("a dense row is"), Shaded(Row, 0) >= WLBikeLight::ShadedSamples);
	TestFalse(TEXT("under the crown at the trunk the low sun comes in"), One.Blocked(FVector(0, 0, 100), FVector(0.0, 1.0, 0.1).GetSafeNormal()));

	FCasters Small;
	Small.Add(Unit, FTransform(FQuat::Identity, FVector::ZeroVector, FVector(1, 1, 1)), false);
	Small.Add(Unit, FTransform(FQuat::Identity, FVector::ZeroVector, FVector(900, 900, 900)), false);
	TestEqual(TEXT("posts and backdrop mountains are left out"), Small.Casters.Num(), 0);
	return true;
}

#endif
