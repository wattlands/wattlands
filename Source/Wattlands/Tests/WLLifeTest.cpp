#include "WLLife.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLLifeTest, "Wattlands.Life.Levels",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLLifeTest::RunTest(const FString& Parameters)
{
	// 23.5: normal changes nothing, so every world looks exactly as before the setting existed
	TestEqual(TEXT("normal is factor 1"), WLLife::Factor(1), 1.f);
	TestTrue(TEXT("little thins out"), WLLife::Factor(0) < 1.f);
	TestTrue(TEXT("lots adds"), WLLife::Factor(2) > 1.f);
	// Out of range clamps instead of reading past the table (an edited ini)
	TestEqual(TEXT("below range"), WLLife::Factor(-3), WLLife::Factor(0));
	TestEqual(TEXT("above range"), WLLife::Factor(7), WLLife::Factor(2));
	TestEqual(TEXT("name"), FString(WLLife::Name(2)), FString(TEXT("Viel")));

	// Counts: unchanged on normal for every group size the road draws, never zero on little
	for (int32 Normal = 1; Normal <= 6; ++Normal)
	{
		TestEqual(FString::Printf(TEXT("normal keeps %d"), Normal), WLLife::Count(Normal, 1), Normal);
		TestTrue(FString::Printf(TEXT("little keeps one of %d"), Normal), WLLife::Count(Normal, 0) >= 1);
		TestTrue(FString::Printf(TEXT("lots adds to %d"), Normal), WLLife::Count(Normal, 2) >= Normal);
	}
	// Cross traffic: two cars per lane become one and three
	TestEqual(TEXT("cars little"), WLLife::Count(2, 0), 1);
	TestEqual(TEXT("cars lots"), WLLife::Count(2, 2), 3);
	return true;
}

#endif
