#include "WLAurora.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAuroraTest, "Wattlands.DayNight.Aurora",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAuroraTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("clear night"), WLAurora::Strength(TEXT("UEDPIE_0_Ice"), 1.f, 0.f), 1.f);
	TestEqual(TEXT("faint behind clouds"), WLAurora::Strength(TEXT("Ice"), 1.f, 1.f), 0.1f, 0.001f);
	TestEqual(TEXT("nothing by day"), WLAurora::Strength(TEXT("Ice"), 0.f, 0.f), 0.f);
	TestEqual(TEXT("not before half the dusk"), WLAurora::Strength(TEXT("Ice"), 0.5f, 0.f), 0.f);
	TestTrue(TEXT("coming up"), WLAurora::Strength(TEXT("Ice"), 0.8f, 0.f) > 0.f && WLAurora::Strength(TEXT("Ice"), 0.8f, 0.f) < 1.f);
	TestEqual(TEXT("only in the Ice world"), WLAurora::Strength(TEXT("Alps"), 1.f, 0.f), 0.f);

	const FLinearColor Own(0.9f, 0.8f, 1.f);
	TestTrue(TEXT("the sky light keeps its colour without them"), WLAurora::SkyColor(Own, 0.f).Equals(Own));
	TestEqual(TEXT("and its intensity"), WLAurora::SkyGain(0.f), 1.f);

	TestNotNull(TEXT("M_Aurora exists (Scripts/setup_materials.py)"),
		LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Aurora.M_Aurora")));
	return true;
}

#endif
