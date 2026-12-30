#include "WLDetail.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLDetailStartTest, "Wattlands.Detail.StartTest",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLDetailStartTest::RunTest(const FString& Parameters)
{
	using WLDetail::EStartTest;
	TestTrue(TEXT("first start measures"), WLDetail::StartTest(false, FString()) == EStartTest::Test);
	TestTrue(TEXT("measured before 116.5"), WLDetail::StartTest(true, FString()) == EStartTest::Keep);
	TestTrue(TEXT("measured"), WLDetail::StartTest(true, TEXT("done")) == EStartTest::Keep);
	TestTrue(TEXT("the first test killed the game"), WLDetail::StartTest(false, TEXT("running")) == EStartTest::Lowest);
	TestTrue(TEXT("a test from the menu killed the game"), WLDetail::StartTest(true, TEXT("running")) == EStartTest::Lowest);
	TestTrue(TEXT("skipped: the level chosen since stays"), WLDetail::StartTest(false, TEXT("skipped")) == EStartTest::Keep);
	return true;
}

#endif
