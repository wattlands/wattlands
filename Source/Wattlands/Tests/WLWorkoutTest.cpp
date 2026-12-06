#include "WLWorkout.h"
#include "WLTrainingPeaks.h"
#include "WLFtpTest.h"
#include "WLPlan.h"
#include "WLProfile.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* SampleFiles[] = { TEXT("sweet_spot_3x10.zwo"), TEXT("vo2max_kurz.zwo"), TEXT("erholung.zwo") };

	FWLSegment Segment(EWLSegment Type, float Duration, float Power, float PowerEnd = 0.f)
	{
		FWLSegment S;
		S.Type = Type;
		S.Duration = Duration;
		S.Power = Power;
		S.PowerEnd = PowerEnd;
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutTimelineTest, "Wattlands.Workout.Timeline",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutTimelineTest::RunTest(const FString& Parameters)
{
	// Warmup 60 s, Steady 120 s, 3x (30 s On / 15 s Off), Freeride 60 s, Cooldown 60 s = 435 s
	FWLWorkout W;
	W.Segments.Add(Segment(EWLSegment::Warmup, 60.f, 0.5f, 0.7f));
	W.Segments.Add(Segment(EWLSegment::Steady, 120.f, 0.8f));
	W.Segments.Last().Cadence = 90.f;
	FWLSegment Intervals = Segment(EWLSegment::Intervals, 30.f, 1.2f, 0.5f);
	Intervals.OffDuration = 15.f;
	Intervals.Repeat = 3;
	Intervals.Cadence = 100.f;
	Intervals.CadenceOff = 80.f;
	W.Segments.Add(Intervals);
	W.Segments.Add(Segment(EWLSegment::FreeRide, 60.f, 0.f));
	W.Segments.Add(Segment(EWLSegment::Cooldown, 60.f, 0.6f, 0.4f));
	const float Ftp = 200.f;
	TestEqual(TEXT("total duration"), W.Duration(), 435.f);
	// 93.1: pure power targets; the picker names only pulse steps as heart-rate driven
	TestTrue(TEXT("power targets"), WLWorkout::TargetType(W) == WLWorkout::ETarget::Power);
	FWLWorkout Free;
	Free.Segments.Add(Segment(EWLSegment::FreeRide, 60.f, 0.f));
	TestTrue(TEXT("free ride has no target type"), WLWorkout::TargetType(Free) == WLWorkout::ETarget::None);
	// 35.2: SegmentStart is where skipping jumps to — the start of each segment, past the end the duration
	TestEqual(TEXT("segment start 0"), W.SegmentStart(0), 0.f);
	TestEqual(TEXT("segment start after the warmup"), W.SegmentStart(1), 60.f);
	TestEqual(TEXT("segment start of the interval block"), W.SegmentStart(2), 180.f);
	TestEqual(TEXT("segment start after all repetitions"), W.SegmentStart(3), 315.f);
	TestEqual(TEXT("segment start of the free ride"), W.SegmentStart(4), 375.f);
	TestEqual(TEXT("segment start past the end is the duration"), W.SegmentStart(5), 435.f);
	TestEqual(TEXT("negative index stays at the start"), W.SegmentStart(-3), 0.f);

	FWLWorkoutTarget T = W.TargetAt(0.f, Ftp);
	TestEqual(TEXT("start: warmup"), T.Segment, 0);
	TestEqual(TEXT("start: next segment"), T.NextSegment, 1);
	TestEqual(TEXT("start: 50 % FTP"), T.Watts, 100.f);
	TestEqual(TEXT("start: remaining time"), T.Remaining, 60.f);
	TestEqual(TEXT("before start same as start"), W.TargetAt(-5.f, Ftp).Watts, 100.f);
	TestEqual(TEXT("ramp interpolates"), W.TargetAt(30.f, Ftp).Watts, 120.f, 0.01f);

	T = W.TargetAt(90.f, Ftp);
	TestEqual(TEXT("steady: segment"), T.Segment, 1);
	TestEqual(TEXT("steady: watts"), T.Watts, 160.f, 0.01f);
	TestEqual(TEXT("steady: cadence"), T.Cadence, 90.f);
	TestEqual(TEXT("steady: remaining time"), T.Remaining, 90.f);

	T = W.TargetAt(180.f, Ftp);
	TestTrue(TEXT("interval 1 on"), T.Segment == 2 && T.Repeat == 0 && T.bOn);
	TestEqual(TEXT("on: watts"), T.Watts, 240.f, 0.01f);
	TestEqual(TEXT("on: cadence"), T.Cadence, 100.f);
	TestEqual(TEXT("on: remaining time until off"), T.Remaining, 30.f);

	T = W.TargetAt(215.f, Ftp);
	TestTrue(TEXT("interval 1 off"), T.Repeat == 0 && !T.bOn);
	TestEqual(TEXT("off: watts"), T.Watts, 100.f, 0.01f);
	TestEqual(TEXT("off: cadence"), T.Cadence, 80.f);
	TestEqual(TEXT("off: remaining time until on"), T.Remaining, 10.f);

	T = W.TargetAt(225.f, Ftp);
	TestTrue(TEXT("interval 2 on"), T.Repeat == 1 && T.bOn);
	T = W.TargetAt(314.f, Ftp);
	TestTrue(TEXT("interval 3 off, last second"), T.Segment == 2 && T.Repeat == 2 && !T.bOn);
	TestEqual(TEXT("last second: remaining time"), T.Remaining, 1.f, 0.01f);

	T = W.TargetAt(320.f, Ftp);
	TestTrue(TEXT("freeride without target watts"), T.Segment == 3 && T.Watts == 0.f);
	T = W.TargetAt(405.f, Ftp);
	TestTrue(TEXT("cooldown is the last segment"), T.Segment == 4 && T.NextSegment == INDEX_NONE);
	TestEqual(TEXT("cooldown interpolates"), T.Watts, 100.f, 0.01f);
	TestFalse(TEXT("not finished before the end"), T.bFinished);

	T = W.TargetAt(435.f, Ftp);
	TestTrue(TEXT("end reached"), T.bFinished && T.Segment == INDEX_NONE && T.Watts == 0.f);
	TestTrue(TEXT("far after the end"), W.TargetAt(1e9f, Ftp).bFinished);
	TestTrue(TEXT("empty workout is finished immediately"), FWLWorkout().TargetAt(0.f, Ftp).bFinished);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutZwoFilesTest, "Wattlands.Workout.ZwoFiles",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutZwoFilesTest::RunTest(const FString& Parameters)
{
	FWLWorkout W;
	FString Error;
	if (!FWLWorkout::Load(SampleFiles[0], W, Error))
	{
		AddError(TEXT("Sweet Spot: ") + Error);
		return false;
	}
	TestTrue(TEXT("name"), W.Name.Equals(TEXT("Sweet Spot 3x10"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("description with umlaut"), W.Description.Contains(TEXT("Blöcke")));
	TestEqual(TEXT("category from tags"), W.Category, FString(TEXT("Sweet Spot")));
	TestEqual(TEXT("3 segments"), W.Segments.Num(), 3);
	TestEqual(TEXT("duration 10 + 3x15 + 5 min"), W.Duration(), 3600.f);
	TestEqual(TEXT("intervals: repeats"), W.Segments[1].Repeat, 3);
	TestEqual(TEXT("on power at FTP 250"), W.TargetAt(600.f, 250.f).Watts, 225.f, 0.01f);
	TestEqual(TEXT("cooldown falls"), W.TargetAt(3599.f, 250.f).Watts, 100.f, 0.5f);

	if (!FWLWorkout::Load(SampleFiles[1], W, Error))
	{
		AddError(TEXT("VO2max: ") + Error);
		return false;
	}
	TestTrue(TEXT("entity in the name"), W.Name.Equals(TEXT("VO2max kurz & knackig"), ESearchCase::CaseSensitive));
	TestEqual(TEXT("category from tags"), W.Category, FString(TEXT("VO2max")));
	TestEqual(TEXT("comment and textevent do not interfere"), W.Segments.Num(), 5);
	TestTrue(TEXT("freeride recognized"), W.Segments[3].Type == EWLSegment::FreeRide);
	TestEqual(TEXT("steady cadence"), W.Segments[1].Cadence, 95.f);
	TestEqual(TEXT("cadence in the off phase"), W.Segments[2].CadenceOff, 85.f);

	if (!FWLWorkout::Load(SampleFiles[2], W, Error))
	{
		AddError(TEXT("Recovery: ") + Error);
		return false;
	}
	TestTrue(TEXT("ramp recognized"), W.Segments.Num() == 3 && W.Segments[1].Type == EWLSegment::Ramp);
	TestEqual(TEXT("duration 40 min"), W.Duration(), 2400.f);
	TestEqual(TEXT("category from tags"), W.Category, FString(TEXT("Recovery")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutCategoriesTest, "Wattlands.Workout.Categories",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutCategoriesTest::RunTest(const FString& Parameters)
{
	FString Error;
	FWLWorkout W;
	const FString Xml = TEXT("<workout_file><name>x</name><tags><tag name=\" \"/><tag name=\"Sweet Spot\"/><tag name=\"VO2max\"/></tags>")
		TEXT("<workout><SteadyState Duration=\"60\" Power=\"0.5\"/></workout></workout_file>");
	TestTrue(TEXT("tags parsed: ") + Error, FWLWorkout::FromZwo(Xml, W, Error));
	TestEqual(TEXT("first named tag wins"), W.Category, FString(TEXT("Sweet Spot")));
	FWLWorkout Again;
	TestTrue(TEXT("category survives the round trip"), FWLWorkout::FromZwo(W.ToZwo(), Again, Error) && Again.Category == W.Category);
	TestTrue(TEXT("without tags"), FWLWorkout::FromZwo(
		TEXT("<workout_file><workout><SteadyState Duration=\"60\" Power=\"0.5\"/></workout></workout_file>"), W, Error));
	TestTrue(TEXT("no category"), W.Category.IsEmpty());

	// Grouping: catalog order, unknown categories after it in order of appearance, untagged last
	using namespace WLWorkout;
	const TArray<FString> Input = { TEXT("Sprint"), TEXT(""), TEXT("FTP Build"), TEXT("Eigene"), TEXT("sprint"), TEXT("") };
	const TArray<TPair<FString, TArray<int32>>> Groups = GroupCategories(Input);
	if (!TestEqual(TEXT("four non-empty groups"), Groups.Num(), 4))
	{
		return false; // the indices below would be invalid
	}
	TestEqual(TEXT("catalog order: FTP Build first"), Groups[0].Key, FString(TEXT("FTP Build")));
	TestTrue(TEXT("FTP Build keeps its index"), Groups[0].Value == TArray<int32>({ 2 }));
	TestEqual(TEXT("then Sprint"), Groups[1].Key, FString(TEXT("Sprint")));
	TestTrue(TEXT("case-insensitive, both entries kept"), Groups[1].Value == TArray<int32>({ 0, 4 }));
	TestEqual(TEXT("unknown category keeps its name"), Groups[2].Key, FString(TEXT("Eigene")));
	TestTrue(TEXT("untagged last"), Groups[3].Key.IsEmpty() && Groups[3].Value == TArray<int32>({ 1, 5 }));
	TestTrue(TEXT("no categories, no groups"), GroupCategories(TArray<FString>()).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutLibraryTest, "Wattlands.Workout.Library",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutLibraryTest::RunTest(const FString& Parameters)
{
	// Every file has to load and carry a name; a player's own .zwo may come without warmup, description or
	// tags, so the full structure is only required of the generated catalog (19.1) from catalog.txt
	const TArray<FString> Files = FWLWorkout::Files();
	const TArray<FString> Catalog = FWLWorkout::CatalogFiles();
	TestTrue(FString::Printf(TEXT("library has at least 100 workouts, found %d"), Files.Num()), Files.Num() >= 100);
	TestTrue(FString::Printf(TEXT("catalog lists at least 100 workouts, found %d"), Catalog.Num()), Catalog.Num() >= 100);
	for (const FString& File : Catalog)
	{
		TestTrue(FString::Printf(TEXT("%s is listed in the catalog but missing"), *File), Files.Contains(File));
	}
	for (const FString& File : Files)
	{
		FWLWorkout W;
		FString Error;
		const bool bLoaded = FWLWorkout::Load(File, W, Error); // before Printf: argument order is unspecified
		if (!TestTrue(FString::Printf(TEXT("%s loads: %s"), *File, *Error), bLoaded))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s has a name"), *File), !W.Name.IsEmpty());
		if (!Catalog.Contains(File))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s has a description"), *File), !W.Description.IsEmpty());
		TestTrue(FString::Printf(TEXT("%s has a category"), *File), !W.Category.IsEmpty());
		TestTrue(FString::Printf(TEXT("%s has warmup, main part and cooldown"), *File), W.Segments.Num() >= 3);
		TestTrue(FString::Printf(TEXT("%s has a duration"), *File), W.Duration() >= 60.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutZwoErrorsTest, "Wattlands.Workout.ZwoErrors",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutZwoErrorsTest::RunTest(const FString& Parameters)
{
	auto Wrap = [](const TCHAR* Steps) { return FString::Printf(TEXT("<workout_file><name>x</name><workout>%s</workout></workout_file>"), Steps); };
	// Too large but otherwise valid: fails only at the size limit
	FWLWorkout Big;
	FString BigError;
	TestFalse(TEXT("over 256 KB rejected"), FWLWorkout::FromZwo(
		Wrap(*(TEXT("<SteadyState Duration=\"60\" Power=\"0.5\"/>") + FString::ChrN(300 * 1024, TEXT(' ')))), Big, BigError));
	TestTrue(TEXT("error text names the size: ") + BigError, BigError.Contains(TEXT("zu groß")));

	const FString Broken[] = {
		TEXT(""),
		TEXT("kein xml"),
		TEXT("<workout_file><workout><SteadyState Duration=\"60\" Power=\"0.5\"/>"),          // truncated
		TEXT("<foo><workout><SteadyState Duration=\"60\" Power=\"0.5\"/></workout></foo>"),  // wrong root
		TEXT("<workout_file><name>x</name></workout_file>"),                                 // no <workout>
		Wrap(TEXT("")),                                                                      // empty
		Wrap(TEXT("<Bogus Duration=\"60\"/>")),                                              // only unknown
		Wrap(TEXT("<SteadyState Power=\"0.5\"/>")),                                          // Duration missing
		Wrap(TEXT("<SteadyState Duration=\"-60\" Power=\"0.5\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"0\" Power=\"0.5\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"60\" Power=\"abc\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"60\" Power=\"0.5x\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"60\" Power=\"1e3\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"60\" Power=\".\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"60\" Power=\"-\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"60\" PowerHigh=\"0.5\"/>")),                   // without Power and PowerLow
		Wrap(TEXT("<SolidState Duration=\"60\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"99999999999999999999999999999999999999999999\" Power=\"0.5\"/>")),
		Wrap(TEXT("<SteadyState Duration=\"60\" Power=\"0.5\" Cadence=\"schnell\"/>")),
		Wrap(TEXT("<Warmup Duration=\"60\" PowerLow=\"0.5\"/>")),
		Wrap(TEXT("<IntervalsT Repeat=\"2000000000\" OnDuration=\"30\" OffDuration=\"30\" OnPower=\"1\" OffPower=\"0.5\"/>")),
		Wrap(TEXT("<IntervalsT Repeat=\"2.5\" OnDuration=\"30\" OffDuration=\"30\" OnPower=\"1\" OffPower=\"0.5\"/>")),
		Wrap(TEXT("<IntervalsT Repeat=\"0\" OnDuration=\"30\" OffDuration=\"30\" OnPower=\"1\" OffPower=\"0.5\"/>")),
		Wrap(TEXT("<IntervalsT Repeat=\"1000\" OnDuration=\"3600\" OffDuration=\"3600\" OnPower=\"1\" OffPower=\"0.5\"/>")), // > 24 h
	};
	for (const FString& Xml : Broken)
	{
		FWLWorkout W;
		W.Name = TEXT("unverändert");
		FString Error;
		TestFalse(FString::Printf(TEXT("rejected: %s"), *Xml), FWLWorkout::FromZwo(Xml, W, Error));
		TestFalse(TEXT("with error message: ") + Xml, Error.IsEmpty());
		TestEqual(TEXT("target stays unchanged"), W.Name, FString(TEXT("unverändert")));
	}

	// Skip unknown and timeless elements, case-insensitive
	FWLWorkout W;
	FString Error;
	TestTrue(TEXT("unknown is skipped"), FWLWorkout::FromZwo(
		Wrap(TEXT("<Bogus Duration=\"20\"/><textevent timeoffset=\"0\" message=\"hi\"/><steadystate duration=\" 60 \" power=\"0.5\"/>")), W, Error));
	TestTrue(TEXT("one segment left"), W.Segments.Num() == 1 && W.Segments[0].Duration == 60.f);

	// MaxEffort and SolidState are time blocks: freeride and steady respectively
	TestTrue(TEXT("MaxEffort/SolidState: ") + Error, FWLWorkout::FromZwo(Wrap(TEXT("<Warmup Duration=\"600\" PowerLow=\"0.4\" PowerHigh=\"0.7\"/>")
		TEXT("<MaxEffort Duration=\"30\"/><SolidState Duration=\"300\" Power=\"0.6\"/>")), W, Error));
	TestEqual(TEXT("timeline with MaxEffort"), W.Duration(), 930.f);
	TestEqual(TEXT("MaxEffort without target watts"), W.TargetAt(610.f, 200.f).Watts, 0.f);
	TestEqual(TEXT("SolidState like steady"), W.TargetAt(700.f, 200.f).Watts, 120.f, 0.01f);
	FWLWorkout Again;
	TestTrue(TEXT("MaxEffort survives the round trip"), FWLWorkout::FromZwo(W.ToZwo(), Again, Error) && Again == W);

	// Power from Low/High when Power/OnPower/OffPower is missing
	TestTrue(TEXT("PowerOnLow/High: ") + Error, FWLWorkout::FromZwo(Wrap(
		TEXT("<IntervalsT Repeat=\"2\" OnDuration=\"30\" OffDuration=\"30\" PowerOnLow=\"1.1\" PowerOnHigh=\"1.3\" PowerOffLow=\"0.5\"/>")
		TEXT("<SteadyState Duration=\"60\" PowerLow=\"0.6\" PowerHigh=\"0.8\"/>")), W, Error));
	TestEqual(TEXT("on from mean"), W.Segments[0].Power, 1.2f, 0.0001f);
	TestEqual(TEXT("off from Low only"), W.Segments[0].PowerEnd, 0.5f);
	TestEqual(TEXT("steady from PowerLow/High"), W.Segments[1].Power, 0.7f, 0.0001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutZwoRoundTripTest, "Wattlands.Workout.ZwoRoundTrip",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutZwoRoundTripTest::RunTest(const FString& Parameters)
{
	TArray<FWLWorkout> Workouts;
	for (const TCHAR* File : SampleFiles)
	{
		FString Error;
		if (!FWLWorkout::Load(File, Workouts.AddDefaulted_GetRef(), Error))
		{
			AddError(FString::Printf(TEXT("%s: %s"), File, *Error));
		}
	}
	// Special characters and awkward numbers
	FWLWorkout& Odd = Workouts.AddDefaulted_GetRef();
	Odd.Name = TEXT("A & B <C> \"D\" 'E'");
	Odd.Description = TEXT("Größer > kleiner &amp; fertig");
	Odd.Category = TEXT("Kraft & Technik \"hart\"");
	Odd.Segments.Add(Segment(EWLSegment::Steady, 61.5f, 0.123456789f));
	Odd.Segments.Last().Cadence = 87.5f;
	Odd.Segments.Add(Segment(EWLSegment::Ramp, 60.f, 0.00005f, 1e-30f)); // tiny: export without exponent

	for (const FWLWorkout& W : Workouts)
	{
		FWLWorkout Again;
		FString Error;
		if (!FWLWorkout::FromZwo(W.ToZwo(), Again, Error))
		{
			AddError(TEXT("export not readable: ") + Error);
		}
		// FString == ignores case, so also compare the texts exactly
		TestTrue(TEXT("round trip equal: ") + W.Name, Again == W
			&& Again.Name.Equals(W.Name, ESearchCase::CaseSensitive) && Again.Description.Equals(W.Description, ESearchCase::CaseSensitive)
			&& Again.Category.Equals(W.Category, ESearchCase::CaseSensitive));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutLoadTest, "Wattlands.Workout.Load",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutLoadTest::RunTest(const FString& Parameters)
{
	FWLWorkout Relative, Absolute;
	FString Error;
	TestTrue(TEXT("relative to Workouts/"), FWLWorkout::Load(TEXT("erholung.zwo"), Relative, Error));
	const FString Full = FWLWorkout::ResolvePath(TEXT("erholung.zwo"));
	TestTrue(TEXT("resolved path is absolute and in Workouts/"), !FPaths::IsRelative(Full) && Full.EndsWith(TEXT("/Workouts/erholung.zwo")));
	TestEqual(TEXT("absolute path stays"), FWLWorkout::ResolvePath(Full), Full);
	TestTrue(TEXT("absolute path"), FWLWorkout::Load(Full, Absolute, Error));
	TestTrue(TEXT("both equal"), !Relative.Segments.IsEmpty() && Relative == Absolute);
	TestFalse(TEXT("missing file"), FWLWorkout::Load(TEXT("gibt_es_nicht.zwo"), Absolute, Error));
	TestEqual(TEXT("error without path"), Error, FString(TEXT("Datei nicht lesbar")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutZoneTest, "Wattlands.Workout.Zone",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutZoneTest::RunTest(const FString& Parameters)
{
	using namespace WLWorkout;
	// Zone boundaries of WLWorkout::Zone; .zwo values like 0.9 should land in the upper zone exactly on the boundary
	const TPair<float, int32> Cases[] = { { 0.f, 0 }, { 0.3f, 1 }, { 0.59f, 1 }, { 0.6f, 2 }, { 0.75f, 2 }, { 0.76f, 3 },
		{ 0.9f, 4 }, { 1.04f, 4 }, { 1.05f, 5 }, { 1.19f, 6 }, { 3.f, 6 } };
	for (const TPair<float, int32>& Case : Cases)
	{
		TestEqual(FString::Printf(TEXT("zone at %.2f FTP"), Case.Key), Zone(Case.Key), Case.Value);
	}

	// Heart rate zones from a 190 max heart rate, 0 = no heart rate
	const TPair<float, int32> HeartCases[] = { { 0.f, 0 }, { -10.f, 0 }, { 1.f, 1 }, { 60.f, 1 }, { 113.f, 1 }, { 114.f, 2 },
		{ 132.f, 2 }, { 133.f, 3 }, { 151.f, 3 }, { 152.f, 4 }, { 170.f, 4 }, { 171.f, 5 }, { 190.f, 5 }, { 210.f, 5 } };
	for (const TPair<float, int32>& Case : HeartCases)
	{
		TestEqual(FString::Printf(TEXT("heart rate zone at %.0f"), Case.Key), HeartZone(Case.Key, 190.f), Case.Value);
	}
	// Tech debt #8: the zones follow the profile's maximum, 150 is zone 5 at a maximum of 160
	TestEqual(TEXT("heart rate zone at 150 of 160"), HeartZone(150.f, 160.f), 5);
	TestEqual(TEXT("heart rate zone at 150 of 200"), HeartZone(150.f, 200.f), 3);

	TestEqual(TEXT("at target"), Deviation(205.f, 200.f), 0);
	TestEqual(TEXT("just below"), Deviation(180.f, 200.f), 1);
	TestEqual(TEXT("just above"), Deviation(225.f, 200.f), 1);
	TestEqual(TEXT("well below"), Deviation(150.f, 200.f), 2);
	TestEqual(TEXT("without target always at target"), Deviation(300.f, 0.f), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutBeepTest, "Wattlands.Workout.Beep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutBeepTest::RunTest(const FString& Parameters)
{
	// Steady 10 s, then 2x (5 s on / 5 s off): change at 10, 15, 20, 25 and end at 30 s
	FWLWorkout W;
	W.Segments.Add(Segment(EWLSegment::Steady, 10.f, 0.6f));
	FWLSegment Intervals = Segment(EWLSegment::Intervals, 5.f, 1.2f, 0.5f);
	Intervals.OffDuration = 5.f;
	Intervals.Repeat = 2;
	W.Segments.Add(Intervals);

	// 10 frames per second as in the game, keep target from the last frame
	TArray<float> Countdown, Change;
	FWLWorkoutTarget Before = W.TargetAt(0.f, 1.f);
	for (int32 i = 1; i <= 320; ++i)
	{
		const float Time = i / 10.f;
		const FWLWorkoutTarget Now = W.TargetAt(Time, 1.f);
		const int32 Beep = WLWorkout::Beep(Before, Now);
		if (Beep)
		{
			(Beep == 1 ? Countdown : Change).Add(Time);
		}
		Before = Now;
	}
	TestEqual(TEXT("change beeps"), Change, TArray<float>{ 10.f, 15.f, 20.f, 25.f, 30.f });
	TestEqual(TEXT("countdown 3-2-1 before each change"), Countdown.Num(), 15);
	TestTrue(TEXT("first countdown at 3, 2, 1 s remaining"), Countdown.Num() >= 3 && Countdown[0] == 7.f && Countdown[1] == 8.f && Countdown[2] == 9.f);

	// Stutter: one frame skips several seconds, still only one beep
	TestEqual(TEXT("jump over the change"), WLWorkout::Beep(W.TargetAt(9.5f, 1.f), W.TargetAt(10.5f, 1.f)), 2);
	TestEqual(TEXT("jump over the countdown"), WLWorkout::Beep(W.TargetAt(6.5f, 1.f), W.TargetAt(9.5f, 1.f)), 1);
	TestEqual(TEXT("no beep in the middle of a segment"), WLWorkout::Beep(W.TargetAt(2.f, 1.f), W.TargetAt(3.f, 1.f)), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutCallTest, "Wattlands.Workout.Call",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutCallTest::RunTest(const FString& Parameters)
{
	// 59.2: one steady 10 s segment — the call counts 5, 4, 3, 2, 1 in the last five seconds
	FWLWorkout W;
	W.Segments.Add(Segment(EWLSegment::Steady, 10.f, 0.6f));
	TestEqual(TEXT("five seconds to go"), WLWorkout::CountdownSeconds(W.TargetAt(5.f, 1.f)), 5);
	TestEqual(TEXT("still five in the middle of its second"), WLWorkout::CountdownSeconds(W.TargetAt(5.5f, 1.f)), 5);
	TestEqual(TEXT("four seconds to go"), WLWorkout::CountdownSeconds(W.TargetAt(6.f, 1.f)), 4);
	TestEqual(TEXT("one second to go"), WLWorkout::CountdownSeconds(W.TargetAt(9.5f, 1.f)), 1);
	TestEqual(TEXT("outside the last five seconds"), WLWorkout::CountdownSeconds(W.TargetAt(4.9f, 1.f)), 0);
	TestEqual(TEXT("after the end no call"), WLWorkout::CountdownSeconds(W.TargetAt(10.5f, 1.f)), 0);

	// Go or Rest: the new target decides; a ramp that starts on the old value counts by the second after it
	TestEqual(TEXT("rising target is Go"), WLWorkout::ChangeDirection(0.5f, 0.9f, 0.9f), 1);
	TestEqual(TEXT("falling target is Rest"), WLWorkout::ChangeDirection(1.2f, 0.5f, 0.5f), -1);
	TestEqual(TEXT("same target gets no call"), WLWorkout::ChangeDirection(0.5f, 0.5f, 0.5f), 0);
	TestEqual(TEXT("ramp rising from the old value is Go"), WLWorkout::ChangeDirection(0.5f, 0.5f, 0.65f), 1);
	TestEqual(TEXT("ramp falling from the old value is Rest"), WLWorkout::ChangeDirection(0.5f, 0.5f, 0.35f), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutSummaryTest, "Wattlands.Workout.Summary",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutSummaryTest::RunTest(const FString& Parameters)
{
	// Summary of the workout choice: duration as clock time, average FTP share, blocks with zones
	TestEqual(TEXT("duration 45 min"), WLWorkout::Clock(2700.f), FString(TEXT("45:00")));
	TestEqual(TEXT("duration 0"), WLWorkout::Clock(0.f), FString(TEXT("0:00")));
	TestEqual(TEXT("negative duration"), WLWorkout::Clock(-30.f), FString(TEXT("0:00")));
	TestEqual(TEXT("seconds two digits"), WLWorkout::Clock(65.f), FString(TEXT("1:05")));

	// Sweet Spot 3x10 rebuilt: warmup 10 min, 3x (10 min on / 5 min off), cooldown 5 min
	FWLWorkout W;
	W.Segments.Add(Segment(EWLSegment::Warmup, 600.f, 0.45f, 0.75f));
	FWLSegment Intervals = Segment(EWLSegment::Intervals, 600.f, 0.9f, 0.55f);
	Intervals.OffDuration = 300.f;
	Intervals.Repeat = 3;
	W.Segments.Add(Intervals);
	W.Segments.Add(Segment(EWLSegment::Cooldown, 300.f, 0.6f, 0.4f));
	TestEqual(TEXT("total duration"), W.Duration(), 3600.f);
	// (0.6*600 + 3*(0.9*600 + 0.55*300) + 0.5*300) / 3600
	TestEqual(TEXT("average FTP share"), WLWorkout::Intensity(W), 2625.f / 3600.f, 0.001f);
	TestEqual(TEXT("blocks"), WLWorkout::Blocks(W), FString(TEXT("10:00 Z2 · 3× 10:00 Z4 · 5:00 Z1")));

	// Freeride has no target: drops out of blocks and average
	FWLWorkout Free;
	Free.Segments.Add(Segment(EWLSegment::FreeRide, 600.f, 0.f));
	TestEqual(TEXT("freeride only: no average"), WLWorkout::Intensity(Free), 0.f);
	TestEqual(TEXT("freeride only: no blocks"), WLWorkout::Blocks(Free), FString());
	Free.Segments.Insert(Segment(EWLSegment::Steady, 60.f, 1.f), 0);
	Free.Segments.Insert(Segment(EWLSegment::Steady, 60.f, 1.f), 1);
	TestEqual(TEXT("equal segments merged"), WLWorkout::Blocks(Free), FString(TEXT("2× 1:00 Z4")));
	TestEqual(TEXT("freeride does not count in the average"), WLWorkout::Intensity(Free), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLFtpTestTest, "Wattlands.Workout.FtpTest",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLFtpTestTest::RunTest(const FString& Parameters)
{
	const float Ftp = 200.f;
	const FWLWorkout Ramp = WLFtpTest::Program(EWLFtpTest::Ramp, Ftp);
	TestEqual(TEXT("ramp test takes 20 min"), Ramp.Duration(), 1200.f, 0.01f);
	TestEqual(TEXT("one step per minute"), Ramp.Segments.Num(), WLFtpTest::RampMinutes);
	TestNearlyEqual(TEXT("start at 100 W"), Ramp.TargetAt(0.f, Ftp).Watts, 100.f, 0.1f);
	TestNearlyEqual(TEXT("after 30 s 110 W"), Ramp.TargetAt(30.f, Ftp).Watts, 110.f, 0.1f);
	TestNearlyEqual(TEXT("last step from 480 W"), Ramp.TargetAt(19.f * 60.f, Ftp).Watts, 480.f, 0.1f);
	TestNearlyEqual(TEXT("end at 500 W"), Ramp.TargetAt(1200.f - 0.01f, Ftp).Watts, 500.f, 0.5f);
	// The steps are absolute: a different profile FTP does not shift them
	TestNearlyEqual(TEXT("steps stay absolute"), WLFtpTest::Program(EWLFtpTest::Ramp, 300.f).TargetAt(0.f, 300.f).Watts, 100.f, 0.1f);

	const FWLWorkout Twenty = WLFtpTest::Program(EWLFtpTest::TwentyMin, Ftp);
	TestEqual(TEXT("20-min test takes 20 min"), Twenty.Duration(), WLFtpTest::TwentyMinSeconds, 0.01f);
	TestEqual(TEXT("one segment"), Twenty.Segments.Num(), 1);
	TestEqual(TEXT("free ride without target"), Twenty.TargetAt(600.f, Ftp).Watts, 0.f);

	TestNearlyEqual(TEXT("ramp test 75 %"), WLFtpTest::FromRamp(200.f), 150.f, 0.01f);
	TestNearlyEqual(TEXT("20-min test 95 %"), WLFtpTest::FromTwentyMin(200.f), 190.f, 0.01f);
	TestEqual(TEXT("rounded"), WLFtpTest::ToProfile(149.6f), 150);
	TestEqual(TEXT("clamped below 50 W"), WLFtpTest::ToProfile(10.f), 50);
	TestEqual(TEXT("clamped above 600 W"), WLFtpTest::ToProfile(999.f), 600);
	TestEqual(TEXT("ramp test from 200 W minute"), WLFtpTest::Evaluate(EWLFtpTest::Ramp, 200.f, 0.f), 150);
	TestEqual(TEXT("20-min test from 200 W average"), WLFtpTest::Evaluate(EWLFtpTest::TwentyMin, -1.f, 200.f), 190);
	TestEqual(TEXT("without power data the FTP stays"), WLFtpTest::Evaluate(EWLFtpTest::Ramp, -1.f, 0.f), 0);
	TestEqual(TEXT("an empty 20-min test is no result"), WLFtpTest::Evaluate(EWLFtpTest::TwentyMin, -1.f, 0.f), 0);
	TestEqual(TEXT("result below 50 W is no result"), WLFtpTest::Evaluate(EWLFtpTest::TwentyMin, -1.f, 10.f), 0);
	TestEqual(TEXT("no test, no result"), WLFtpTest::Evaluate(EWLFtpTest::None, 200.f, 200.f), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutPlanTest, "Wattlands.Workout.Plan",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutPlanTest::RunTest(const FString& Parameters)
{
	using namespace WLPlan;
	TestEqual(TEXT("week 1"), Week(0), 1);
	TestEqual(TEXT("third session"), Unit(2), 3);
	TestEqual(TEXT("fourth week"), Week(11), 4);
	TestEqual(TEXT("last session of the fourth week"), Unit(11), 3);
	TestEqual(TEXT("after four weeks the plan starts over"), Week(12), 1);
	TestEqual(TEXT("session starts over"), Unit(12), 1);
	TestTrue(TEXT("rotation restarts after four weeks"), FCString::Strcmp(NextFile(12), NextFile(0)) == 0);
	TestTrue(TEXT("rotation starts with Sweet Spot"), FCString::Strcmp(NextFile(0), TEXT("sweet_spot_3x10.zwo")) == 0);
	TestTrue(TEXT("rotation repeats"), FCString::Strcmp(NextFile(3), NextFile(0)) == 0);
	for (int32 i = 0; i < UnitsPerWeek; ++i)
	{
		TestTrue(TEXT("plan session is in Workouts/"), FCString::Strcmp(NextFile(i), Rotation[i]) == 0);
	}

	// Library: finds the sample files and every plan session is loadable
	const TArray<FString> Files = FWLWorkout::Files();
	FWLWorkout W;
	FString Error;
	for (int32 i = 0; i < UnitsPerWeek; ++i)
	{
		const FString File = NextFile(i);
		TestTrue(FString::Printf(TEXT("%s is in the library"), *File), Files.Contains(File));
		TestTrue(FString::Printf(TEXT("%s is loadable"), *File), FWLWorkout::Load(File, W, Error) && !W.Segments.IsEmpty());
	}

	// Plan progress in the profile; counting on in the HUD (finished workout) is not testable without a world
	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->PlanDone = -2;
	Profile->Clamp();
	TestEqual(TEXT("negative plan progress is clamped"), Profile->PlanDone, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutSearchTest, "Wattlands.Workout.Search",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutSearchTest::RunTest(const FString& Parameters)
{
	const FString Text = TEXT("Sweet Spot 3x10 60:00 · 88 % FTP Drei Bloecke knapp unter der Schwelle");
	TestTrue(TEXT("empty query matches"), WLWorkout::Matches(TEXT(""), Text));
	TestTrue(TEXT("name, any case"), WLWorkout::Matches(TEXT("sWEEt"), Text));
	TestTrue(TEXT("tag"), WLWorkout::Matches(TEXT("spot"), Text));
	TestTrue(TEXT("description word"), WLWorkout::Matches(TEXT("schwelle"), Text));
	TestTrue(TEXT("two words, different fields"), WLWorkout::Matches(TEXT("sweet schwelle"), Text));
	TestFalse(TEXT("word outside the text"), WLWorkout::Matches(TEXT("sweet ramp"), Text));
	// 19.2: the production search text includes the category
	const FString WithCategory = WLWorkout::SearchText(TEXT("Rampentest"), TEXT("FTP Build"),
		TEXT("10:00 · 100 % FTP"), TEXT("Steigern bis zum Anschlag"), TEXT("10:00 Z3"));
	TestTrue(TEXT("category only"), WLWorkout::Matches(TEXT("ftp build"), WithCategory));
	TestFalse(TEXT("word only in another category"), WLWorkout::Matches(TEXT("sprint"), WithCategory));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutProfileTest, "Wattlands.Workout.Profile",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutProfileTest::RunTest(const FString& Parameters)
{
	// 24.9: the category tiles and the picker rows show a preview of the session
	FWLWorkout W;
	W.Segments.Add(Segment(EWLSegment::Steady, 100.f, 0.5f));
	W.Segments.Add(Segment(EWLSegment::Steady, 100.f, 1.f));
	const TArray<FVector2D> Points = WLWorkout::Profile(W, 4);
	if (!TestEqual(TEXT("one point per sample"), Points.Num(), 4))
	{
		return false;
	}
	TestEqual(TEXT("x spans the workout"), Points[3].X, 1.0, 0.001);
	TestEqual(TEXT("first half at 50 % FTP"), Points[0].Y, 0.5, 0.001);
	TestEqual(TEXT("second half at 100 % FTP"), Points[2].Y, 1.0, 0.001);

	// Ramps are sampled in the middle of each slice: two samples of a 100 s ramp sit at 25 s and 75 s
	FWLWorkout Ramp;
	Ramp.Segments.Add(Segment(EWLSegment::Warmup, 100.f, 0.5f, 1.f));
	TestEqual(TEXT("ramp first quarter"), WLWorkout::Profile(Ramp, 2)[0].Y, 0.625, 0.001);
	TestEqual(TEXT("ramp third quarter"), WLWorkout::Profile(Ramp, 2)[1].Y, 0.875, 0.001);

	// Freeride has no target, an empty workout no points at all
	FWLWorkout Free;
	Free.Segments.Add(Segment(EWLSegment::FreeRide, 60.f, 0.f));
	TestEqual(TEXT("freeride stays at zero"), WLWorkout::Profile(Free, 2)[1].Y, 0.0);
	TestTrue(TEXT("empty workout"), WLWorkout::Profile(FWLWorkout(), 8).IsEmpty());
	TestTrue(TEXT("one sample is no line"), WLWorkout::Profile(Ramp, 1).IsEmpty());

	// Every catalog category has a description in both languages; an unknown tag gets a generic one too
	for (const FString& Category : WLWorkout::CategoryOrder())
	{
		const FString German = WLWorkout::CategoryDescription(Category);
		const FString English = WLWorkout::CategoryDescription(Category, 1);
		TestFalse(TEXT("German description: ") + Category, German.IsEmpty());
		TestFalse(TEXT("English description: ") + Category, English.IsEmpty());
		TestNotEqual(TEXT("translated: ") + Category, German, English);
	}
	TestFalse(TEXT("case-insensitive"), WLWorkout::CategoryDescription(TEXT("sweet spot")).IsEmpty());
	// 48.2: a tag outside the catalog still reads as a category; only the untagged group stays open
	const FString OwnGerman = WLWorkout::CategoryDescription(TEXT("Eigene"));
	const FString OwnEnglish = WLWorkout::CategoryDescription(TEXT("Eigene"), 1);
	TestFalse(TEXT("unknown category has a line"), OwnGerman.IsEmpty());
	TestNotEqual(TEXT("unknown category is translated too"), OwnGerman, OwnEnglish);
	TestTrue(TEXT("the untagged group has none"), WLWorkout::CategoryDescription(TEXT("")).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutTrainingPeaksTest, "Wattlands.Workout.TrainingPeaks",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutTrainingPeaksTest::RunTest(const FString& Parameters)
{
	// 57.1: a TrainingPeaks structure becomes a .zwo the game reads back. Warmup 10 min (unit minute),
	// 4x 30/30 as IntervalsT, 2x three steps unrolled, a step without target as free ride, cooldown
	auto Parse = [](const TCHAR* Text)
	{
		TSharedPtr<FJsonObject> Json;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json);
		return Json;
	};
	const TSharedPtr<FJsonObject> Workout = Parse(TEXT("{\"title\": \"A & B <Test>\", \"description\": \"locker\"}"));
	const TSharedPtr<FJsonObject> Structure = Parse(TEXT(R"({"primaryIntensityMetric": "percentOfFtp", "structure": [
		{"type": "step", "steps": [{"intensityClass": "warmUp", "length": {"value": 10, "unit": "minute"}, "targets": [{"minValue": 50, "maxValue": 75}]}]},
		{"type": "repetition", "length": {"value": 4, "unit": "repetition"}, "steps": [
			{"intensityClass": "active", "length": {"value": 30, "unit": "second"}, "targets": [{"minValue": 110, "maxValue": 130}]},
			{"intensityClass": "rest", "length": {"value": 30, "unit": "second"}, "targets": [{"minValue": 50, "maxValue": 60}]}]},
		{"type": "repetition", "length": {"value": 2, "unit": "repetition"}, "steps": [
			{"length": {"value": 60, "unit": "second"}, "targets": [{"minValue": 90}]},
			{"length": {"value": 60, "unit": "second"}, "targets": [{"maxValue": 100}]},
			{"length": {"value": 60, "unit": "second"}, "targets": [{"minValue": 60, "maxValue": 60}]}]},
		{"type": "step", "steps": [{"length": {"value": 120, "unit": "second"}}]},
		{"type": "step", "steps": [{"intensityClass": "coolDown", "length": {"value": 300, "unit": "second"}, "targets": [{"minValue": 40, "maxValue": 60}]}]}
	]})"));
	if (!TestTrue(TEXT("sample JSON parses"), Workout.IsValid() && Structure.IsValid()))
	{
		return false;
	}
	FString Xml;
	FString Error;
	TestTrue(TEXT("structure converts"), WLTrainingPeaks::ToZwo(*Workout, *Structure, Xml, Error));
	FWLWorkout W;
	if (!TestTrue(FString::Printf(TEXT("the .zwo loads: %s"), *Error), FWLWorkout::FromZwo(Xml, W, Error)))
	{
		return false;
	}
	TestEqual(TEXT("title survives escaping"), W.Name, FString(TEXT("A & B <Test>")));
	TestEqual(TEXT("own category tile"), W.Category, FString(TEXT("TrainingPeaks")));
	TestEqual(TEXT("segments: warmup, intervals, 6 unrolled, free ride, cooldown"), W.Segments.Num(), 10);
	TestEqual(TEXT("total duration 600 + 240 + 360 + 120 + 300 s"), W.Duration(), 1620.f);
	if (W.Segments.Num() == 10)
	{
		TestTrue(TEXT("warmup is a ramp 50 -> 75 %"), W.Segments[0].Type == EWLSegment::Warmup);
		TestEqual(TEXT("warmup end"), W.Segments[0].PowerEnd, 0.75f, 0.001f);
		TestTrue(TEXT("on/off pair becomes IntervalsT"), W.Segments[1].Type == EWLSegment::Intervals);
		TestEqual(TEXT("intervals repeat"), W.Segments[1].Repeat, 4);
		TestEqual(TEXT("on power is the middle of the range"), W.Segments[1].Power, 1.2f, 0.001f);
		TestEqual(TEXT("off power"), W.Segments[1].PowerEnd, 0.55f, 0.001f);
		TestEqual(TEXT("only a minimum counts as the target"), W.Segments[2].Power, 0.9f, 0.001f);
		TestEqual(TEXT("only a maximum counts as the target"), W.Segments[3].Power, 1.f, 0.001f);
		TestEqual(TEXT("the triple repeats"), W.Segments[5].Power, 0.9f, 0.001f);
		TestTrue(TEXT("step without target is a free ride"), W.Segments[8].Type == EWLSegment::FreeRide);
		TestEqual(TEXT("cooldown starts high"), W.Segments[9].Power, 0.6f, 0.001f);
		TestEqual(TEXT("cooldown ends low"), W.Segments[9].PowerEnd, 0.4f, 0.001f);
	}
	// Distance steps cannot become a .zwo
	const TSharedPtr<FJsonObject> Meters = Parse(TEXT(R"({"structure": [{"type": "step", "steps": [{"length": {"value": 5000, "unit": "meter"}}]}]})"));
	TestFalse(TEXT("distance step is refused"), WLTrainingPeaks::ToZwo(*Workout, *Meters, Xml, Error));
	TestTrue(TEXT("error names the unit"), Error.Contains(TEXT("meter")));

	// The cookie as pasted: whitespace, copied name and Set-Cookie attributes go away
	TestEqual(TEXT("cookie trimmed"), WLTrainingPeaks::CleanCookie(TEXT("  abc123 \n")), FString(TEXT("abc123")));
	TestEqual(TEXT("cookie name dropped"), WLTrainingPeaks::CleanCookie(TEXT("Production_tpAuth=abc123")), FString(TEXT("abc123")));
	TestEqual(TEXT("cookie attributes dropped"), WLTrainingPeaks::CleanCookie(TEXT("Production_tpAuth=abc; Path=/; HttpOnly")), FString(TEXT("abc")));
	TestEqual(TEXT("file name without slashes"), WLTrainingPeaks::SafeFileName(TEXT("LIT 2h / Z2")), FString(TEXT("LIT_2h___Z2")));
	TestEqual(TEXT("each odd character becomes one _ (as in tp_today_zwo.py)"), WLTrainingPeaks::SafeFileName(TEXT("Z2 // LIT")), FString(TEXT("Z2____LIT")));
	TestEqual(TEXT("cookie inside a pasted Cookie header"), WLTrainingPeaks::CleanCookie(TEXT("a=1; Production_tpAuth=xyz; b=2")), FString(TEXT("xyz")));
	TestEqual(TEXT("a longer cookie name does not count"), WLTrainingPeaks::CleanCookie(TEXT("Production_tpAuthX=bad")), FString(TEXT("Production_tpAuthX=bad")));
	TestEqual(TEXT("joined Set-Cookie lines stop at the comma"), WLTrainingPeaks::CleanCookie(TEXT("Production_tpAuth=new, other=1")), FString(TEXT("new")));

	// Expired (popup) against network error (log only): measured 401 without cookie, 500 with an invalid one
	TestTrue(TEXT("401 is a rejected cookie"), WLTrainingPeaks::CookieRejected(401, true));
	TestTrue(TEXT("500 is a rejected cookie"), WLTrainingPeaks::CookieRejected(500, true));
	TestTrue(TEXT("JSON without a token is a rejected cookie"), WLTrainingPeaks::CookieRejected(200, true));
	TestFalse(TEXT("a non-JSON page (captive portal) is a network error"), WLTrainingPeaks::CookieRejected(200, false));
	TestFalse(TEXT("no connection is a network error"), WLTrainingPeaks::CookieRejected(0, false));
	TestFalse(TEXT("502 is a network error"), WLTrainingPeaks::CookieRejected(502, true));
	TestFalse(TEXT("503 is a network error"), WLTrainingPeaks::CookieRejected(503, false));
	return true;
}

#endif

// 88.1: workouts from .fit and the heart-rate ERG
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorkoutFitTest, "Wattlands.Workout.Fit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorkoutFitTest::RunTest(const FString& Parameters)
{
	// The TrainingPeaks export of 13.11.2026: 80 min at 109-127 bpm, cadence 90-100, then an open cooldown
	const TArray<uint8> User = { 0x0e, 0x10, 0x95, 0x52, 0xc9, 0x00, 0x00, 0x00, 0x2e, 0x46, 0x49, 0x54, 0x5c, 0xb1, 0x40, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x01, 0x00, 0x01, 0x02, 0x84, 0x02, 0x02, 0x84, 0x03, 0x04, 0x8c, 0x04, 0x04, 0x86, 0x00, 0x05, 0x1c, 0x00, 0x00, 0x00, 0xa1, 0x17, 0xfc, 0xef, 0x10, 0x8e, 0x59, 0x45, 0x40, 0x00, 0x00, 0x31, 0x00, 0x01, 0x00, 0x02, 0x84, 0x00, 0x01, 0x00, 0x40, 0x00, 0x00, 0x1b, 0x00, 0x0d, 0x00, 0x07, 0x07, 0x02, 0x04, 0x86, 0x03, 0x01, 0x00, 0x04, 0x04, 0x86, 0x05, 0x04, 0x86, 0x06, 0x04, 0x86, 0x07, 0x01, 0x00, 0x13, 0x01, 0x00, 0x14, 0x04, 0x86, 0x15, 0x04, 0x86, 0x16, 0x04, 0x86, 0xfe, 0x02, 0x84, 0x01, 0x01, 0x00, 0x00, 0x41, 0x63, 0x74, 0x69, 0x76, 0x65, 0x00, 0x00, 0x3e, 0x49, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0xd1, 0x00, 0x00, 0x00, 0xe3, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x03, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01, 0x00, 0x05, 0x40, 0x00, 0x00, 0x1a, 0x00, 0x03, 0x04, 0x01, 0x00, 0x08, 0x06, 0x07, 0x06, 0x02, 0x84, 0x00, 0x02, 0x38, 0x30, 0x6d, 0x69, 0x6e, 0x00, 0x02, 0x00, 0xb2, 0x45 };
	FWLWorkout W;
	FString Error;
	TestTrue(TEXT("TrainingPeaks file loads"), FWLWorkout::FromFit(User, 250.f, 190.f, W, Error));
	TestEqual(TEXT("name"), W.Name, FString(TEXT("80min")));
	TestEqual(TEXT("open cooldown dropped"), W.Segments.Num(), 1);
	TestTrue(TEXT("pulse step marks the workout as heart-rate driven"), WLWorkout::TargetType(W) == WLWorkout::ETarget::Heart); // 93.1
	if (W.Segments.Num() == 1)
	{
		const FWLSegment& S = W.Segments[0];
		TestEqual(TEXT("80 min"), S.Duration, 4800.f);
		TestEqual(TEXT("bpm low"), S.HeartLow, 109.f);
		TestEqual(TEXT("bpm high"), S.HeartHigh, 127.f);
		TestEqual(TEXT("secondary cadence"), S.Cadence, 95.f);
		TestEqual(TEXT("estimate from the band middle"), S.Power, WLWorkout::HeartToFtp(118.f / 190.f));
		const FWLWorkoutTarget T = W.TargetAt(100.f, 1.f);
		TestEqual(TEXT("target carries the band"), T.HeartLow, 109.f);
		TestEqual(TEXT("target carries the band high"), T.HeartHigh, 127.f);
	}

	// Synthetic (made with fitparse): warmup 10 min 50-60 % FTP, then 3x (2 min 250 W, 1 min heart-rate zone 2)
	// as a repeat step, open cooldown
	const TArray<uint8> Synthetic = { 0x0c, 0x10, 0x54, 0x08, 0x8c, 0x00, 0x00, 0x00, 0x2e, 0x46, 0x49, 0x54, 0x40, 0x00, 0x00, 0x1b, 0x00, 0x08, 0xfe, 0x02, 0x84, 0x01, 0x01, 0x00, 0x02, 0x04, 0x86, 0x03, 0x01, 0x00, 0x04, 0x04, 0x86, 0x05, 0x04, 0x86, 0x06, 0x04, 0x86, 0x07, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x27, 0x09, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x32, 0x00, 0x00, 0x00, 0x3c, 0x00, 0x00, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0xc0, 0xd4, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0xe2, 0x04, 0x00, 0x00, 0xe2, 0x04, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x60, 0xea, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x03, 0x00, 0x06, 0x01, 0x00, 0x00, 0x00, 0xff, 0x03, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x04, 0x00, 0x05, 0xff, 0xff, 0xff, 0xff, 0x02, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x03, 0xc1, 0x83 };
	TestTrue(TEXT("synthetic file loads"), FWLWorkout::FromFit(Synthetic, 250.f, 200.f, W, Error));
	TestEqual(TEXT("warmup + 3x2 segments"), W.Segments.Num(), 7);
	// 93.1: power warmup and power repeat steps next to pulse repeats = mixed, the picker shows both
	TestTrue(TEXT("power and pulse steps mix"), WLWorkout::TargetType(W) == WLWorkout::ETarget::Mixed);
	TestEqual(TEXT("duration"), W.Duration(), 1140.f);
	if (W.Segments.Num() == 7)
	{
		TestTrue(TEXT("warmup type"), W.Segments[0].Type == EWLSegment::Warmup);
		TestEqual(TEXT("warmup 55 %"), W.Segments[0].Power, 0.55f);
		TestEqual(TEXT("250 W at FTP 250"), W.Segments[5].Power, 1.f);
		TestEqual(TEXT("zone 2 low"), W.Segments[6].HeartLow, 120.f);
		TestEqual(TEXT("zone 2 high"), W.Segments[6].HeartHigh, 140.f);
		TestEqual(TEXT("power step has no band"), W.Segments[5].HeartHigh, 0.f);
	}

	// Broken input: no crash, an error and Out unchanged
	const FWLWorkout Before = W;
	TestFalse(TEXT("not a FIT file"), FWLWorkout::FromFit(TArray<uint8>{ 1, 2, 3 }, 250.f, 200.f, W, Error));
	for (int32 Cut = 0; Cut < Synthetic.Num(); Cut += 7)
	{
		TArray<uint8> Short(Synthetic.GetData(), Cut);
		FWLWorkout Ignored;
		FWLWorkout::FromFit(Short, 250.f, 200.f, Ignored, Error); // truncated: must stay inside the buffer
	}
	TestTrue(TEXT("failed load leaves Out"), W == Before);

	// Hand-made records: header, definitions (0x40 | local type) and data records
	const auto Fit = [](TArray<uint8> Records)
	{
		TArray<uint8> File = { 12, 0x10, 0, 0, uint8(Records.Num()), uint8(Records.Num() >> 8), uint8(Records.Num() >> 16), 0, '.', 'F', 'I', 'T' };
		File.Append(Records);
		return File;
	};
	// Review 88.1: workout name (field 8) declared as uint32 must not be taken as an offset into the file
	TestTrue(TEXT("name field as number loads"), FWLWorkout::FromFit(Fit({
		0x40, 0, 0, 26, 0, 1, 8, 4, 0x86,  0x00, 0xF0, 0xFF, 0xFF, 0x7F,
		0x41, 0, 0, 27, 0, 2, 1, 1, 0, 2, 4, 0x86,  0x01, 0, 0x60, 0xEA, 0, 0 }), 250.f, 200.f, W, Error));
	TestTrue(TEXT("numeric name ignored"), W.Name.IsEmpty());
	TestTrue(TEXT("one free 60 s step"), W.Segments.Num() == 1 && W.Segments[0].Duration == 60.f && W.Segments[0].Type == EWLSegment::FreeRide);
	// Review 88.1: repeat steps that all point at step 0 are capped in total, not per step
	TArray<uint8> Records = { 0x40, 0, 0, 27, 0, 4, 254, 2, 0x84, 1, 1, 0, 2, 4, 0x86, 4, 4, 0x86,  0x00, 0, 0, 0, 0x60, 0xEA, 0, 0, 0, 0, 0, 0 };
	for (int32 i = 1; i < 999; ++i)
	{
		Records.Append({ 0x00, uint8(i), uint8(i >> 8), 6, 0, 0, 0, 0, 0xE8, 0x03, 0, 0 }); // repeat from 0, 1000 times
	}
	TestFalse(TEXT("exploding repeats refused"), FWLWorkout::FromFit(Fit(Records), 250.f, 200.f, W, Error));

	// Heart-rate ERG: up below the band, down above, hold inside and without a sensor, clamp
	TestTrue(TEXT("below the band raises"), WLWorkout::HeartErg(0.f, 100.f, 110.f, 130.f, 200.f, 1.f, 75.f) > 0.f);
	TestTrue(TEXT("above the band lowers"), WLWorkout::HeartErg(0.f, 140.f, 110.f, 130.f, 200.f, 1.f, 75.f) < 0.f);
	TestEqual(TEXT("inside holds"), WLWorkout::HeartErg(5.f, 120.f, 110.f, 130.f, 200.f, 1.f, 75.f), 5.f);
	TestEqual(TEXT("no sensor holds"), WLWorkout::HeartErg(5.f, 0.f, 110.f, 130.f, 200.f, 1.f, 75.f), 5.f);
	TestEqual(TEXT("at most 0.5 W/s"), WLWorkout::HeartErg(0.f, 60.f, 110.f, 130.f, 200.f, 1.f, 75.f), 0.5f);
	TestEqual(TEXT("settling at the step start holds"), WLWorkout::HeartErg(5.f, 60.f, 110.f, 130.f, 30.f, 1.f, 75.f), 5.f);
	TestEqual(TEXT("clamped"), WLWorkout::HeartErg(75.f, 60.f, 110.f, 130.f, 200.f, 10.f, 75.f), 75.f);
	return true;
}
#endif
