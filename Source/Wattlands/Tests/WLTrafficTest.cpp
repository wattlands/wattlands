#include "WLTraffic.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTrafficTest, "Wattlands.Traffic.Queue",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTrafficTest::RunTest(const FString& Parameters)
{
	using namespace WLTraffic;
	// Distance along the 120 m cycle, also across the wrap
	TestNearlyEqual(TEXT("plain distance"), DistanceAhead(-1000.f, 500.f), 1500.f);
	TestNearlyEqual(TEXT("across the wrap"), DistanceAhead(5800.f, -5900.f), 300.f);

	// Free road: moves; at the end it comes back at the other end without a jump in the cycle
	TestNearlyEqual(TEXT("free"), Advance(0.f, 15.f, -1150.f, false, 3000.f, 640.f), 15.f);
	TestNearlyEqual(TEXT("wraps"), Advance(5995.f, 15.f, -1150.f, false, -3000.f, 640.f), -5990.f);
	TestNearlyEqual(TEXT("alone in the lane"), Advance(0.f, 15.f, -1150.f, false, 0.f, -1.f), 15.f);

	// Stop line: waits while the rider is near, drives on once he is gone
	TestNearlyEqual(TEXT("stops at the line"), Advance(-1160.f, 15.f, -1150.f, true, 3000.f, 640.f), -1150.f);
	TestNearlyEqual(TEXT("then holds"), Advance(-1150.f, 15.f, -1150.f, true, 3000.f, 640.f), -1150.f);
	TestNearlyEqual(TEXT("goes when free"), Advance(-1160.f, 15.f, -1150.f, false, 3000.f, 640.f), -1145.f);

	// Queue: a car 6.5 m behind a stopped one may close to 6.4 m (two half cars plus the gap), not further
	TestNearlyEqual(TEXT("closes up"), Advance(-1810.f, 5.f, -1150.f, true, -1160.f, 640.f), -1805.f);
	TestNearlyEqual(TEXT("stops at the gap"), Advance(-1805.f, 15.f, -1150.f, true, -1160.f, 640.f), -1800.f);
	// ... also behind a vehicle that just wrapped round to the near end
	TestNearlyEqual(TEXT("gap across the wrap"), Advance(5800.f, 15.f, -1150.f, false, -5800.f, 640.f), 5800.f);
	// A long hitch (20 m in one frame) must not carry a vehicle past the one ahead
	TestNearlyEqual(TEXT("no overtaking on a hitch"), Advance(-1805.f, 2000.f, -1150.f, false, -1160.f, 640.f), -1800.f);

	// A whole lane of three standing at the line for a minute: no two ever closer than their gap
	float S[3] = { -5000.f, -3000.f, -1160.f }; // index 2 is at the front
	for (int32 Frame = 0; Frame < 3600; ++Frame)
	{
		for (int32 k = 2; k >= 0; --k)
		{
			const int32 Ahead = (k + 1) % 3;
			S[k] = Advance(S[k], 15.f, -1150.f, true, S[Ahead], 640.f);
		}
	}
	TestTrue(TEXT("queue 1 behind 2"), DistanceAhead(S[1], S[2]) >= 640.f - 0.01f);
	TestTrue(TEXT("queue 0 behind 1"), DistanceAhead(S[0], S[1]) >= 640.f - 0.01f);
	TestTrue(TEXT("front still waits"), S[2] <= -1150.f);
	return true;
}

#endif
