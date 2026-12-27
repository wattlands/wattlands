#include "WLMeadow.h"
#include "Misc/AutomationTest.h"
#include "WLRoadNetwork.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLMeadowTest, "Wattlands.Look.Meadow",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLMeadowTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("no ring below the third level"), WLMeadow::RadiusM(2), 0.f);
	TestFalse(TEXT("no meadow in the city"), WLMeadow::HasMeadow(TEXT("City")));

	TestTrue(TEXT("grass below the snow line"), WLMeadow::Grows(0.95f, 1500.f, 0.8f, 2000.f, 1.f));
	TestFalse(TEXT("none in the snow"), WLMeadow::Grows(0.95f, 2100.f, 0.8f, 2000.f, 1.f));
	TestTrue(TEXT("grass above the beach"), WLMeadow::Grows(0.95f, 8.f, 0.8f, 3.f, -1.f));
	TestFalse(TEXT("none in the sand"), WLMeadow::Grows(0.95f, 2.f, 0.8f, 3.f, -1.f));
	TestFalse(TEXT("none on rock"), WLMeadow::Grows(0.7f, 1500.f, 0.8f, 2000.f, 1.f));
	{
		// 125.1: the ring keeps off a sand island: a triangle of sand beside a green one, outlines in metres
		TArray<FWLNetworkLandDef> Land;
		Land.SetNum(2);
		Land[0].Points = { FVector2D(0.f, 0.f), FVector2D(100.f, 0.f), FVector2D(0.f, 100.f) };
		Land[0].bSand = true;
		Land[1].Points = { FVector2D(200.f, 0.f), FVector2D(300.f, 0.f), FVector2D(200.f, 100.f) };
		const FBox2D Sand = WLSandBounds(Land);
		TestTrue(TEXT("a tuft on the sand"), Sand.IsInside(FVector2D(2000.f, 2000.f)) && WLSandGroundAt(Land, FVector2D(2000.f, 2000.f)));
		TestFalse(TEXT("beside its slanted shore"), WLSandGroundAt(Land, FVector2D(8000.f, 8000.f)));
		TestFalse(TEXT("the green island is outside the bounds"), Sand.IsInside(FVector2D(21000.f, 1000.f)));
	}

	// 122: thinner where the ground turns to scree
	TestEqual(TEXT("full below the scree"), WLMeadow::HighShare(2200.f, 2300.f, 350.f), 1.f);
	TestEqual(TEXT("a quarter above it"), WLMeadow::HighShare(2700.f, 2300.f, 350.f), 0.25f);

	// 113.2: the lawn layer of the City, lap of 30 km
	const FVector2D Park(0.5f, 0.62f);
	const TArray<FVector2D> Paved = { FVector2D(0.f, 0.5f), FVector2D(0.95f, 1.f) };
	const auto Lawn = [&](float AlongM, float DistanceM) { return WLMeadow::LawnWeight(AlongM, DistanceM, 30000.f, Park, Paved); };
	TestEqual(TEXT("the park is all lawn"), Lawn(16800.f, 20.f), 1.f);
	TestEqual(TEXT("downtown is paved to the houses"), Lawn(3000.f, 20.f), 0.f);
	TestEqual(TEXT("no patch at the start line"), Lawn(0.f, 20.f) + Lawn(29999.f, 20.f), 0.f);
	TestEqual(TEXT("patches in the residential district"), Lawn(24000.f, 20.f), 0.25f);
	TestEqual(TEXT("and far from the road"), Lawn(3000.f, 500.f), 0.25f);
	TestTrue(TEXT("soft border along the road"), Lawn(15025.f, 20.f) > 0.3f && Lawn(15025.f, 20.f) < 0.95f);

	WLMeadow::FRing Ring;
	Ring.Init(20.f); // 4 cells to each side
	TestEqual(TEXT("side"), Ring.Side, 9);
	const FVector2D Start(-120.f, 130.f); // west of zero: negative cells have to find their slot too
	TArray<int32> Gone;
	const TArray<FIntPoint> First = Ring.Claim(Start, 1000, Gone);
	TestTrue(TEXT("the first call fills the disc, not the square"), First.Num() > 50 && First.Num() < 81);
	TestEqual(TEXT("and empties nothing"), Gone.Num(), 0);
	TestEqual(TEXT("from the middle"), First[0], FIntPoint(-1, 0));
	TSet<int32> Slots;
	for (const FIntPoint& Cell : First)
	{
		TestTrue(TEXT("only cells in reach"), Ring.Reaches(Start, Cell));
		Slots.Add(Ring.Slot(Cell));
	}
	TestEqual(TEXT("every cell has its own slot"), Slots.Num(), First.Num());
	TestEqual(TEXT("standing still asks for nothing"), Ring.Claim(Start, 1000, Gone).Num(), 0);

	// Ride on with a small budget: at rest the ring shows exactly the cells in reach
	FVector2D At = Start;
	for (int32 i = 0; i < 60; ++i)
	{
		At += FVector2D(170.f, 60.f);
		TestTrue(TEXT("the budget holds"), Ring.Claim(At, 4, Gone).Num() <= 4);
	}
	Ring.Claim(At, 1000, Gone);
	int32 Shown = 0;
	for (const FIntPoint& Cell : Ring.Cells)
	{
		if (Cell.X != MAX_int32)
		{
			++Shown;
			TestTrue(TEXT("nothing left behind"), Ring.Reaches(At, Cell));
		}
	}
	TestTrue(TEXT("still a full disc"), Shown > 50);
	TestTrue(TEXT("slots were emptied on the way"), Gone.Num() > 0);
	return true;
}

#endif
