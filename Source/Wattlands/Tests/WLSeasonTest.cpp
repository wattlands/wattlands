#include "WLSeason.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLSeasonTest, "Wattlands.Season.Preset",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLSeasonTest::RunTest(const FString& Parameters)
{
	// Names for the menu, also outside the valid range
	TestTrue(TEXT("name automatic"), FString(WLSeason::Name(0)) == TEXT("Automatisch"));
	TestTrue(TEXT("name winter"), FString(WLSeason::Name(3)) == TEXT("Winter"));
	TestTrue(TEXT("name clamped"), FString(WLSeason::Name(99)) == FString(WLSeason::Name(WLSeason::NumModes - 1)));

	// Leaves: autumn strongest, summer barely, desert not at all
	TestTrue(TEXT("autumn > summer"), WLSeason::Leaf(2, TEXT("Jungle")) > WLSeason::Leaf(1, TEXT("Jungle")));
	TestEqual(TEXT("desert without leaves"), WLSeason::Leaf(0, TEXT("Desert")), 0.f);
	TestTrue(TEXT("city in autumn"), WLSeason::Leaf(0, TEXT("City")) > WLSeason::Leaf(0, TEXT("Jungle")));

	// 120.1: a touch of autumn in the Alps, half of it turned the meadow olive
	TestEqual(TEXT("120: the Alps stay as green as the Jungle"), WLSeason::Leaf(0, TEXT("Alps")), WLSeason::Leaf(0, TEXT("Jungle")));

	// Snow only in winter
	TestEqual(TEXT("winter snow"), WLSeason::Snow(3), 1.f);
	TestEqual(TEXT("autumn without snow"), WLSeason::Snow(2), 0.f);
	TestEqual(TEXT("automatic without snow"), WLSeason::Snow(0), 0.f);
	// 118.1: always in the Ice world
	TestEqual(TEXT("ice under snow"), WLSeason::Snow(0, TEXT("UEDPIE_0_Ice")), 1.f);
	TestEqual(TEXT("alps without snow"), WLSeason::Snow(0, TEXT("Alps")), 0.f);
	TestEqual(TEXT("no snow on the holiday island"), WLSeason::Snow(3, TEXT("Coast")), 0.f);
	TestEqual(TEXT("alps in winter"), WLSeason::Snow(3, TEXT("Alps")), 1.f);
	TestEqual(TEXT("119.1: none in the rainforest"), WLSeason::Snow(3, TEXT("UEDPIE_0_Jungle")), 0.f);
	TestEqual(TEXT("the city keeps its winter"), WLSeason::Snow(3, TEXT("City")), 1.f);
	return true;
}

#endif
