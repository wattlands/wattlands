#include "WLHudElements.h"
#include "WLProfile.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudElementsTest, "Wattlands.Hud.Elements",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudElementsTest::RunTest(const FString& Parameters)
{
	using namespace WLHudElements;

	// One bit per element, 14 of them
	TestEqual(TEXT("14 elements"), NumElements, 14);
	TestEqual(TEXT("all elements on"), int32(All), (1 << 14) - 1);

	// Standard sets: the free ride shows everything, the workout no race line and no rider list, the
	// race no workout panel, the group ride neither of the two
	TestEqual(TEXT("free ride shows everything"), int32(DefaultMask(EWLHudMode::Free)), int32(All));
	TestFalse(TEXT("workout without race"), Shows(DefaultMask(EWLHudMode::Workout), EWLHudElement::Race));
	TestFalse(TEXT("workout without rider list"), Shows(DefaultMask(EWLHudMode::Workout), EWLHudElement::Riders));
	TestTrue(TEXT("workout keeps its panel"), Shows(DefaultMask(EWLHudMode::Workout), EWLHudElement::Workout));
	TestEqual(TEXT("FTP test like a workout"), int32(DefaultMask(EWLHudMode::FtpTest)),
		int32(DefaultMask(EWLHudMode::Workout)));
	TestFalse(TEXT("race without workout panel"), Shows(DefaultMask(EWLHudMode::Race), EWLHudElement::Workout));
	TestTrue(TEXT("race keeps the race line"), Shows(DefaultMask(EWLHudMode::Race), EWLHudElement::Race));
	TestTrue(TEXT("race keeps the rider list"), Shows(DefaultMask(EWLHudMode::Race), EWLHudElement::Riders));
	TestFalse(TEXT("group ride without race"), Shows(DefaultMask(EWLHudMode::Group), EWLHudElement::Race));
	TestFalse(TEXT("group ride without workout panel"), Shows(DefaultMask(EWLHudMode::Group), EWLHudElement::Workout));
	TestTrue(TEXT("group ride keeps the rider list"), Shows(DefaultMask(EWLHudMode::Group), EWLHudElement::Riders));
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		for (EWLHudElement Element : { EWLHudElement::Power, EWLHudElement::Computer, EWLHudElement::Chips })
		{
			TestTrue(*FString::Printf(TEXT("mode %d keeps %s"), Mode, Name(Element)),
				Shows(DefaultMask(EWLHudMode(Mode)), Element));
		}
	}

	// Every element toggles on its own and back, whether it starts on or off
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		for (int32 Index = 0; Index < NumElements; ++Index)
		{
			const EWLHudElement Element = EWLHudElement(Index);
			const uint16 Start = DefaultMask(EWLHudMode(Mode));
			const uint16 Off = Toggle(Start, Element);
			TestTrue(*FString::Printf(TEXT("mode %d: %s flips"), Mode, Name(Element)),
				Shows(Off, Element) != Shows(Start, Element));
			TestEqual(*FString::Printf(TEXT("mode %d: only %s changed"), Mode, Name(Element)),
				int32(Off), int32(Start ^ Bit(Element)));
			TestEqual(*FString::Printf(TEXT("mode %d: %s back"), Mode, Name(Element)),
				int32(Toggle(Off, Element)), int32(Start));
		}
	}

	// Unknown bits from a hand-edited ini drop out
	TestEqual(TEXT("high bits dropped"), int32(Clean(0xFFFF)), int32(All));
	TestEqual(TEXT("no bits stay none"), int32(Clean(0)), 0);
	// 50.3: nothing switched on hides the whole ride layer, one element is enough to keep it
	TestFalse(TEXT("no element: the ride layer hides"), AnyShown(0));
	TestTrue(TEXT("everything: the ride layer shows"), AnyShown(All));
	TestTrue(TEXT("one element keeps the layer"), AnyShown(Bit(EWLHudElement::MapTitle)));
	TestFalse(TEXT("unknown bits alone keep nothing"), AnyShown(0xC000)); // the two bits above the 14

	// Mode of the ride: FTP test first, then race, then workout, then group, otherwise free
	TestTrue(TEXT("free ride"), ModeFor(false, false, false, false) == EWLHudMode::Free);
	TestTrue(TEXT("group ride"), ModeFor(false, false, false, true) == EWLHudMode::Group);
	TestTrue(TEXT("workout wins over group"), ModeFor(true, false, false, true) == EWLHudMode::Workout);
	TestTrue(TEXT("race wins over workout"), ModeFor(true, false, true, false) == EWLHudMode::Race);
	TestTrue(TEXT("FTP test wins over race"), ModeFor(true, true, true, true) == EWLHudMode::FtpTest);

	// -wlhud=0/1/2: everything, the standard set, off (off still comes from HudMode)
	uint16 Masks[NumModes];
	ApplyAbbreviation(0, Masks);
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		TestEqual(*FString::Printf(TEXT("-wlhud=0 mode %d"), Mode), int32(Masks[Mode]), int32(All));
	}
	ApplyAbbreviation(1, Masks);
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		TestEqual(*FString::Printf(TEXT("-wlhud=1 mode %d"), Mode),
			int32(Masks[Mode]), int32(DefaultMask(EWLHudMode(Mode))));
	}
	// "Aus" and unknown values are only the main switch: they leave the chosen elements alone
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		Masks[Mode] = uint16(Mode + 1);
	}
	ApplyAbbreviation(2, Masks);
	ApplyAbbreviation(9, Masks);
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		TestEqual(*FString::Printf(TEXT("-wlhud=2/9 keeps mode %d"), Mode), int32(Masks[Mode]), Mode + 1);
	}

	// A profile: Clamp drops unknown bits. 98.3: NewObject copies the masks of the developer's stored profile
	// (config defaults), so the test no longer expects the standard set there.
	UWLProfile* Profile = NewObject<UWLProfile>();
	TestEqual(TEXT("five modes"), int32(UE_ARRAY_COUNT(Profile->HudShown)), NumModes);
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		Profile->HudShown[Mode] = 0xFFFF;
	}
	Profile->HudMode = 9;
	Profile->Clamp();
	for (int32 Mode = 0; Mode < NumModes; ++Mode)
	{
		TestEqual(*FString::Printf(TEXT("clamped mode %d"), Mode), int32(Profile->HudShown[Mode]), int32(All));
	}
	TestEqual(TEXT("HudMode still clamped"), Profile->HudMode, 2);
	return true;
}

#endif
