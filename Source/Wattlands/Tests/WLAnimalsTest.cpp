#include "WLAnimals.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAnimalsTest, "Wattlands.Animals.Paths",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAnimalsTest::RunTest(const FString& Parameters)
{
	using namespace WLAnimals;
	// Free path: walks, turns at the ends, stays on its line
	float T = 0.9f, Dir = 1.f;
	Cross(T, Dir, 0.15f, false, 0.3f, 0.7f);
	TestNearlyEqual(TEXT("turns at the end"), T, 0.95f);
	TestEqual(TEXT("walks back"), Dir, -1.f);
	T = 0.5f; Dir = 1.f;
	Cross(T, Dir, 5.f, false, 0.3f, 0.7f);
	TestTrue(TEXT("a hitch stays on the line"), T >= 0.f && T <= 1.f);

	// Rider near: off the road it waits, on the road it hurries to the nearer edge and stops there
	T = 0.2f; Dir = 1.f;
	Cross(T, Dir, 0.05f, true, 0.3f, 0.7f);
	TestNearlyEqual(TEXT("waits beside the road"), T, 0.2f);
	T = 0.4f; Dir = 1.f;
	Cross(T, Dir, 0.01f, true, 0.3f, 0.7f);
	TestNearlyEqual(TEXT("hurries back to the near edge"), T, 0.36f);
	for (int32 k = 0; k < 100; ++k)
	{
		Cross(T, Dir, 0.01f, true, 0.3f, 0.7f);
	}
	TestNearlyEqual(TEXT("stops at the edge"), T, 0.3f);

	// A whole minute with the rider coming and going: never on the road while he is near for more than 1 s
	T = 0.f; Dir = 1.f;
	int32 OnRoadNear = 0, Worst = 0;
	for (int32 Frame = 0; Frame < 3600; ++Frame)
	{
		const bool bNear = (Frame / 400) % 2 == 1;
		Cross(T, Dir, 0.004f, bNear, 0.3f, 0.7f);
		OnRoadNear = bNear && T > 0.3f && T < 0.7f ? OnRoadNear + 1 : 0;
		Worst = FMath::Max(Worst, OnRoadNear);
	}
	TestTrue(TEXT("clears the road within a second"), Worst < 60);

	// Ground along a path: a loop wraps from the last sample to the first, a crossing ends on its last one
	const TArray<float> Ground { 0.f, 10.f, 20.f, 30.f };
	TestNearlyEqual(TEXT("loop between samples"), GroundAt(Ground, 0.375f, false), 15.f);
	TestNearlyEqual(TEXT("loop wraps"), GroundAt(Ground, 0.875f, false), 15.f);
	TestNearlyEqual(TEXT("loop below zero"), GroundAt(Ground, -0.125f, false), 15.f);
	TestNearlyEqual(TEXT("crossing middle"), GroundAt(Ground, 0.5f, true), 15.f);
	TestNearlyEqual(TEXT("crossing end"), GroundAt(Ground, 1.f, true), 30.f);

	// Caravan: neighbours on the camel loop never closer than a camel plus a meter, all the way round
	float Closest = 1e9f;
	for (int32 k = 0; k < 720; ++k)
	{
		const float U = k / 720.f;
		Closest = FMath::Min(Closest, FVector2D::Distance(Loop(U, CamelAlongCm, CamelSideCm), Loop(U - CamelGapU, CamelAlongCm, CamelSideCm)));
	}
	TestTrue(FString::Printf(TEXT("caravan gap %.0f cm"), Closest), Closest > 340.f);
	return true;
}

#endif
