#include "WLStreetLights.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// 113.4: a ride at 40 km/h past lamps on both kerbs: the near ones are lit, nothing pops, nothing jumps
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStreetLightsTest, "Wattlands.City.StreetLights",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStreetLightsTest::RunTest(const FString& Parameters)
{
	using namespace WLStreetLights;
	TestEqual(TEXT("bulb of street_lamp_01"), float(Head(FBoxSphereBounds(FBox(FVector(-35, -19, 0), FVector(35, 19, 387)))).Z), 326.f, 2.f);

	TArray<FVector> Lamps;
	for (int32 k = 0; k < 100; ++k)
	{
		Lamps.Add(FVector(k * 2400.0, -770.0, 326.0));
		Lamps.Add(FVector(k * 2400.0 + 900.0, 770.0, 326.0));
	}
	FPool Pool;
	constexpr float Dt = 1.f / 30.f;
	float Clock = 1.f;
	int32 Popped = 0, Jumped = 0, Dark = 0;
	auto Ride = [&](const FVector& Player, bool bOn)
	{
		FPool Before = Pool;
		Clock += Dt;
		if (Clock >= 0.25f)
		{
			Clock = 0.f;
			Pool.Match(Lamps, Player, FVector::ForwardVector, bOn);
		}
		Pool.Fade(Dt);
		for (int32 i = 0; i < PoolSize; ++i)
		{
			Jumped += Pool.Slots[i].Lamp != Before.Slots[i].Lamp && Before.Slots[i].Level > 0.f ? 1 : 0;
			Popped += FMath::Abs(Pool.Slots[i].Power() - Before.Slots[i].Power()) > 0.07f ? 1 : 0;
		}
	};
	for (float X = 20000.f; X < 200000.f; X += 1111.f * Dt)
	{
		Ride(FVector(X, 300.0, 0.0), true);
		if (X < 22000.f)
		{
			continue; // the first fade in
		}
		// Every lamp from 5 m behind to 30 m ahead burns at full
		for (int32 i = 0; i < Lamps.Num(); ++i)
		{
			const float Ahead = Lamps[i].X - X;
			Dark += Ahead > -500.f && Ahead < 3000.f && !MakeArrayView(Pool.Slots).ContainsByPredicate(
				[i](const FSlot& Slot) { return Slot.Lamp == i && Slot.Level >= 1.f; }) ? 1 : 0;
		}
	}
	TestEqual(TEXT("no light jumps from lamp to lamp"), Jumped, 0);
	TestEqual(TEXT("no light pops"), Popped, 0);
	TestEqual(TEXT("no dark lamp near the rider"), Dark, 0);
	TSet<int32> Lit;
	for (const FSlot& Slot : Pool.Slots)
	{
		Lit.Add(Slot.bWanted ? Slot.Lamp : -1 - Lit.Num());
	}
	TestEqual(TEXT("one light per lamp"), Lit.Num(), PoolSize);

	// By day every light fades out
	for (float T = 0.f; T < 1.5f; T += Dt)
	{
		Ride(FVector(200000.0, 300.0, 0.0), false);
	}
	for (const FSlot& Slot : Pool.Slots)
	{
		TestEqual(TEXT("dark by day"), Slot.Power(), 0.f);
	}
	return true;
}

#endif
