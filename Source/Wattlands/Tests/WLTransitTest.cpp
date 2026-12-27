#include "WLTransit.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTransitTrainTest, "Wattlands.Transit.Train",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTransitTrainTest::RunTest(const FString& Parameters)
{
	using namespace WLTransit;
	// A long and a short run (too short for full speed) start and end standing
	for (const float Dist : { 180000.f, 6000.f })
	{
		TestNearlyEqual(TEXT("starts"), RunCm(Dist, 0.f), 0.f);
		TestNearlyEqual(TEXT("half way at half time"), RunCm(Dist, RunS(Dist) * 0.5f), Dist * 0.5f, 5.f);
		TestNearlyEqual(TEXT("arrives"), RunCm(Dist, RunS(Dist) + 1.f), Dist);
	}
	// The whole shuttle: never past an end, never faster than the train, both ends and the station with a stop
	const float First = 2380.f, Station = 170000.f, Last = 357000.f, Step = 0.05f;
	float Was = TrainAt(0.0, First, Station, Last), Stood = 0.f, Lowest = Was, Highest = Was;
	int32 Stops = 0;
	bool bTooFast = false;
	for (double T = Step; T < 900.0; T += Step)
	{
		const float Now = TrainAt(T, First, Station, Last);
		bTooFast |= FMath::Abs(Now - Was) > SpeedCm * Step * 1.01f;
		Lowest = FMath::Min(Lowest, Now);
		Highest = FMath::Max(Highest, Now);
		Stood = FMath::Abs(Now - Was) < 0.01f ? Stood + Step : 0.f;
		Stops += Stood > DwellS * 0.9f && Stood - Step <= DwellS * 0.9f ? 1 : 0;
		Was = Now;
	}
	TestFalse(TEXT("no jump"), bTooFast);
	TestNearlyEqual(TEXT("first end"), Lowest, First, 1.f);
	TestNearlyEqual(TEXT("last end"), Highest, Last, 1.f);
	TestTrue(TEXT("stops at the ends and at the station"), Stops >= 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTransitStopsTest, "Wattlands.Transit.BusStops",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTransitStopsTest::RunTest(const FString& Parameters)
{
	const float Lap = 3000000.f, Every = 150000.f;
	TestEqual(TEXT("free lap"), WLTransit::BusStops(Lap, Every, [](float) { return false; }).Num(), 20);
	TestEqual(TEXT("switched off"), WLTransit::BusStops(Lap, 0.f, [](float) { return false; }).Num(), 0);
	// A tunnel in the middle of one share moves its stop aside, a whole blocked share has none
	auto Blocked = [](float D) { return (D > 215000.f && D < 240000.f) || (D > 1500000.f && D < 1650000.f); };
	const TArray<float> Stops = WLTransit::BusStops(Lap, Every, Blocked);
	TestEqual(TEXT("one share without"), Stops.Num(), 19);
	TestNearlyEqual(TEXT("aside to the near end"), Stops[1], 215000.f, 1.f);
	for (int32 i = 0; i < Stops.Num(); ++i)
	{
		TestFalse(TEXT("free"), Blocked(Stops[i]));
		TestTrue(TEXT("a kilometre apart"), i == 0 || Stops[i] - Stops[i - 1] >= 99999.f);
	}
	return true;
}

#endif
