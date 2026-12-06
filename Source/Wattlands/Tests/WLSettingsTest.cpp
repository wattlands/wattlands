#include "WLSettings.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLSettingsTest, "Wattlands.Settings.Display",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLSettingsTest::RunTest(const FString& Parameters)
{
	// German is the key in the table; unknown texts stay German
	TestEqual(TEXT("German"), FString(WLSettings::T(TEXT("Welt"), 0)), FString(TEXT("Welt")));
	TestEqual(TEXT("English"), FString(WLSettings::T(TEXT("Welt"), 1)), FString(TEXT("World")));
	TestEqual(TEXT("without entry"), FString(WLSettings::T(TEXT("Nicht in der Tabelle"), 1)), FString(TEXT("Nicht in der Tabelle")));
	// 92.8: "Strecke" means the distance; the route has its own keys, or English shows "Distance: one lap"
	TestEqual(TEXT("wizard route"), FString(WLSettings::T(TEXT("Streckenwahl"), 1)), FString(TEXT("Route")));
	TestEqual(TEXT("race route"), FString(WLSettings::T(TEXT("Kurs"), 1)), FString(TEXT("Route")));
	TestEqual(TEXT("distance stays distance"), FString(WLSettings::T(TEXT("Strecke"), 1)), FString(TEXT("Distance")));
	// 92.8: the race start line keeps one decimal, as the old Printf did
	TestEqual(TEXT("race line English"), WLSettings::Format(TEXT("{0} + {1} {2} · {3}–{4} W/kg"),
		{ WLSettings::T(TEXT("Du"), 1), TEXT("10"), WLSettings::T(TEXT("Bots"), 1),
			WLSettings::Num(2.5f, 1), WLSettings::Num(3.2f, 1) }, 1),
		FString(TEXT("You + 10 bots · 2.5–3.2 W/kg")));

	// Units: display in miles, feet and mph
	TestEqual(TEXT("kilometers"), WLSettings::DistanceIn(10.f, false, 1), FString(TEXT("10.0 km")));
	TestEqual(TEXT("miles"), WLSettings::DistanceIn(10.f, true, 1), FString(TEXT("6.2 mi")));
	TestEqual(TEXT("km/h"), WLSettings::SpeedIn(30.f, false), FString(TEXT("30.0 km/h")));
	TestEqual(TEXT("mph"), WLSettings::SpeedIn(30.f, true), FString(TEXT("18.6 mph")));
	TestEqual(TEXT("elevation"), WLSettings::ElevationIn(100.f, false), FString(TEXT("100 Hm")));
	TestEqual(TEXT("feet"), WLSettings::ElevationIn(100.f, true), FString(TEXT("328 ft")));

	// Placeholders: the German and the English version insert the same values
	const TArray<FString> Args = { TEXT("Alpen"), TEXT("5") };
	TestEqual(TEXT("Format German"), WLSettings::Format(TEXT("{0} ist ab Level {1} frei"), Args, 0), FString(TEXT("Alpen ist ab Level 5 frei")));
	TestEqual(TEXT("Format English"), WLSettings::Format(TEXT("{0} ist ab Level {1} frei"), Args, 1), FString(TEXT("Alpen unlocks at level 5")));
	// Also with four values: the English version inserts the same placeholders
	TestEqual(TEXT("Format reordered"), WLSettings::Format(TEXT("‹ Woche {0}, {1}/{2}: {3} ›"), { TEXT("3"), TEXT("2"), TEXT("6"), TEXT("plan") }, 1),
		FString(TEXT("‹ Week 3, 2/6: plan ›")));
	// Finish messages of the point-to-point courses
	TestEqual(TEXT("Finish English"), WLSettings::Format(TEXT("Ziel erreicht: {0}"), { TEXT("Ziel Nebenweg 1") }, 1),
		FString(TEXT("Finish: Ziel Nebenweg 1")));
	TestEqual(TEXT("Finish with time English"), WLSettings::Format(TEXT("Ziel erreicht: {0} – {1}"), { TEXT("Ziel Nebenweg 1"), TEXT("12:34") }, 1),
		FString(TEXT("Finish: Ziel Nebenweg 1 – 12:34")));

	// Every line of the key list needs an English entry, otherwise it stays German
	for (const TCHAR* Line : WLSettings::HelpLines())
	{
		if (*Line)
		{
			TestNotEqual(FString(TEXT("Help translated: ")) + Line, FString(WLSettings::T(Line, 1)), FString(Line));
		}
	}
	// The two dropup rows added with 38.10 too (they are not in the key list)
	TestEqual(TEXT("Drink translated"), FString(WLSettings::T(TEXT("Trinken"), 1)), FString(TEXT("Drink")));
	TestEqual(TEXT("Shake translated"), FString(WLSettings::T(TEXT("Arme ausschütteln"), 1)), FString(TEXT("Shake the arms")));
	return true;
}

#endif
