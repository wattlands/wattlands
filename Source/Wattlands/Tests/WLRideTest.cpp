#include "WLRide.h"
#include "WLFit.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRideRecoveryTest, "Wattlands.Ride.Recovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRideRecoveryTest::RunTest(const FString& Parameters)
{
	FWLRide Ride;
	Ride.Map = TEXT("Stadt");
	Ride.Started = TEXT("20261023-101112");
	Ride.UnixStart = 1792740000u;
	Ride.Samples.Add({ 0.f, 200.f, 120.f, 90.f, 8.f, 10.f, 1.f, 2.f });
	Ride.Samples.Add({ 1.f, 250.f, 0.f, 91.f, 9.f, 11.f, 3.f, 4.f });

	// Round trip: what ToJson writes, FromJson reads back in (the crash state is the same file)
	FString Map, Started;
	uint32 Unix = 0;
	TArray<FWLRideSample> Samples;
	TestTrue(TEXT("recording readable"), FWLRide::FromJson(Ride.ToJson(), Map, Started, Unix, Samples));
	TestEqual(TEXT("map"), Map, FString(TEXT("Stadt")));
	TestEqual(TEXT("Start"), Started, FString(TEXT("20261023-101112")));
	TestEqual(TEXT("start time"), Unix, 1792740000u);
	TestEqual(TEXT("sample count"), Samples.Num(), 2);
	if (Samples.Num() == 2)
	{
		TestEqual(TEXT("time"), Samples[1].T, 1.f);
		TestEqual(TEXT("power"), Samples[1].Power, 250.f);
		TestEqual(TEXT("heart rate 0"), Samples[0].Heart, 120.f);
		TestEqual(TEXT("cadence"), Samples[1].Cadence, 91.f);
		TestEqual(TEXT("speed"), Samples[1].Speed, 9.f);
		TestEqual(TEXT("altitude"), Samples[1].Altitude, 11.f);
		TestEqual(TEXT("east"), Samples[1].East, 3.f);
		TestEqual(TEXT("north"), Samples[1].North, 4.f);
	}

	// half-written file: header missing, nothing to salvage
	TestFalse(TEXT("abort in the middle of the header"), FWLRide::FromJson(TEXT("{\"map\":\"Sta"), Map, Started, Unix, Samples));
	// truncated last sample: only the last sample drops out, the rest stays
	FString Truncated = Ride.ToJson();
	Truncated = Truncated.Left(Truncated.Find(TEXT("\"n\":4")));
	TestTrue(TEXT("truncated but still readable"), FWLRide::FromJson(Truncated, Map, Started, Unix, Samples));
	TestEqual(TEXT("truncated to one sample"), Samples.Num(), 1);
	return true;
}

// 54.8: the checkpoint text is kept between writes and only the new points are appended. Two checkpoints must
// give the same file as one write of the whole recording, and a new ride must not reuse the old text.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRideCheckpointTest, "Wattlands.Ride.Checkpoint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRideCheckpointTest::RunTest(const FString& Parameters)
{
	FWLRide Ride;
	Ride.Begin(TEXT("Stadt"));
	const FString FirstPart = Ride.PartialPath(); // the name changes with the second Begin
	Ride.Add({ 0.f, 200.f, 120.f, 90.f, 8.f, 10.f, 1.f, 2.f });
	Ride.Add({ 1.f, 250.f, 0.f, 91.f, 9.f, 11.f, 3.f, 4.f });
	Ride.Checkpoint();
	FString Text;
	TestTrue(TEXT("first checkpoint written"), FFileHelper::LoadFileToString(Text, *Ride.PartialPath()));
	TestEqual(TEXT("first checkpoint"), Text, Ride.ToJson());

	// the second checkpoint appends the new point to the text of the first
	Ride.Add({ 2.f, 240.f, 121.f, 92.f, 9.5f, 12.f, 5.f, 6.f });
	Ride.Checkpoint();
	TestTrue(TEXT("second checkpoint written"), FFileHelper::LoadFileToString(Text, *Ride.PartialPath()));
	TestEqual(TEXT("second checkpoint"), Text, Ride.ToJson());
	// read back: a missing comma would compare equal above, both texts come from the same functions
	FString Map, Started;
	uint32 Unix = 0;
	TArray<FWLRideSample> Samples;
	TestTrue(TEXT("checkpoint is readable"), FWLRide::FromJson(Text, Map, Started, Unix, Samples));
	TestEqual(TEXT("checkpoint has every point"), Samples.Num(), 3);
	TestEqual(TEXT("last point of the checkpoint"), Samples.Num() == 3 ? Samples[2].Power : 0.f, 240.f);

	// a new ride in the same object: new header, no points of the last ride
	Ride.Begin(TEXT("Wueste"));
	Ride.Add({ 0.f, 150.f, 110.f, 85.f, 7.f, 5.f, 9.f, 10.f });
	Ride.Add({ 1.f, 160.f, 111.f, 86.f, 7.5f, 6.f, 11.f, 12.f });
	Ride.Checkpoint();
	TestTrue(TEXT("new ride written"), FFileHelper::LoadFileToString(Text, *Ride.PartialPath()));
	TestEqual(TEXT("new ride is the whole new recording"), Text, Ride.ToJson());
	TestFalse(TEXT("no point of the last ride"), Text.Contains(TEXT("\"w\":250")));

	// both files go: a leftover .part would be taken over as a real ride on the next start (Recover)
	IFileManager::Get().Delete(*FirstPart, false, true, true);
	IFileManager::Get().Delete(*Ride.PartialPath(), false, true, true);
	return true;
}

// 92.4: the save writes next to the target and moves it over, so a kill leaves no torn file; Recover may
// only replace the .part when the target parses. Distance and average feed the history entry and the FIT.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRideSaveTest, "Wattlands.Ride.Save",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRideSaveTest::RunTest(const FString& Parameters)
{
	FWLRide Ride;
	Ride.Map = TEXT("Stadt");
	Ride.Started = TEXT("20261023-101112");
	Ride.UnixStart = 1792740000u;
	Ride.Samples.Add({ 0.f, 300.f, 120.f, 90.f, 10.f, 10.f, 0.f, 0.f });
	Ride.Samples.Add({ 1.f, 300.f, 120.f, 90.f, 10.f, 10.f, 0.f, 0.f });
	Ride.Samples.Add({ 2.f, 300.f, 120.f, 90.f, 10.f, 10.f, 0.f, 0.f });

	TestEqual(TEXT("distance from speed"), Ride.DistanceKm(), 0.02f);
	TestEqual(TEXT("average power"), Ride.AveragePower(), 300.f);
	TestEqual(TEXT("seconds"), Ride.Seconds(), 2.f);

	TestTrue(TEXT("a written ride is complete"), FWLRide::IsCompleteRecording(Ride.ToJson()));
	TestFalse(TEXT("a torn target is not complete"), FWLRide::IsCompleteRecording(TEXT("{\"map\":\"Sta")));
	TestFalse(TEXT("an empty target is not complete"), FWLRide::IsCompleteRecording(FString()));
	TestTrue(TEXT("the temp file sits beside the target"), Ride.TempPath().StartsWith(Ride.FilePath()));
	TestTrue(TEXT("the temp file is not the target"), Ride.TempPath() != Ride.FilePath());
	TestFalse(TEXT("a target with fewer samples than the .part is not complete"), FWLRide::IsCompleteRecording(Ride.ToJson(), 4));

	// 92.4: Save writes through the temp and only then drops the crash state. The history line stays out
	// (tests must not leave rides in the player's Rides menu).
	Ride.Map = TEXT("WLRideSaveTest");
	Ride.Started = TEXT("20261116-120000");
	IFileManager::Get().Delete(*Ride.FilePath(), false, true, true);
	Ride.Checkpoint();
	TestTrue(TEXT("the crash state exists before the save"), IFileManager::Get().FileExists(*Ride.PartialPath()));
	TestTrue(TEXT("the save writes"), Ride.Save(false));
	TestTrue(TEXT("the target exists"), IFileManager::Get().FileExists(*Ride.FilePath()));
	TestFalse(TEXT("no temp is left behind"), IFileManager::Get().FileExists(*Ride.TempPath()));
	TestFalse(TEXT("the crash state goes after the ride is safe"), IFileManager::Get().FileExists(*Ride.PartialPath()));
	FString Saved;
	TestTrue(TEXT("the saved ride reads back"), FFileHelper::LoadFileToString(Saved, *Ride.FilePath()));
	TestTrue(TEXT("the saved ride is complete"), FWLRide::IsCompleteRecording(Saved, 3));
	IFileManager::Get().Delete(*Ride.FilePath(), false, true, true);
	return true;
}

// 98.3: Recover compared the existing target against the moved-from (empty) sample array, so any short .json
// won over a longer .part and the .part was deleted. The longer crash state must win now.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRideRecoverPartTest, "Wattlands.Ride.RecoverPart",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRideRecoverPartTest::RunTest(const FString& Parameters)
{
	FWLRide Long;
	Long.Map = TEXT("WLRideRecoverPartTest");
	Long.Started = TEXT("20261128-100000");
	Long.UnixStart = 1795000000u;
	for (int32 i = 0; i < 10; ++i)
	{
		Long.Samples.Add({ float(i), 200.f, 0.f, 0.f, 8.f, 10.f, 8.f * i, 0.f });
	}
	FWLRide Short = Long;
	Short.Samples.SetNum(3);
	const FString FitPath = FPaths::ChangeExtension(Long.FilePath(), TEXT("fit"));
	auto Cleanup = [&]()
	{
		for (const FString& Path : { Long.FilePath(), Long.PartialPath(), Long.TempPath(), FitPath, WLFit::ExportPath(FitPath) })
		{
			IFileManager::Get().Delete(*Path, false, true, true);
		}
	};
	Cleanup();

	// a short (older, torn) target next to a longer crash state: the .part wins
	FFileHelper::SaveStringToFile(Short.ToJson(), *Long.FilePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Long.Checkpoint();
	TArray<FWLRide> Recovered = FWLRide::Recover(Long.Map, false);
	TestEqual(TEXT("the longer .part is recovered"), Recovered.Num(), 1);
	TestEqual(TEXT("the recovered ride holds every sample"), Recovered.Num() == 1 ? Recovered[0].Samples.Num() : 0, 10);
	FString Saved;
	TestTrue(TEXT("the target reads back"), FFileHelper::LoadFileToString(Saved, *Long.FilePath()));
	TestTrue(TEXT("the target now holds the .part"), FWLRide::IsCompleteRecording(Saved, 10));
	TestFalse(TEXT("the .part is gone"), IFileManager::Get().FileExists(*Long.PartialPath()));

	// a complete target without its FIT (crash after the move): the .part goes, the ride comes back for the FIT
	Long.Checkpoint();
	Recovered = FWLRide::Recover(Long.Map, false);
	TestEqual(TEXT("a complete target without FIT is returned for the export"), Recovered.Num(), 1);
	TestFalse(TEXT("the .part goes when the target is complete"), IFileManager::Get().FileExists(*Long.PartialPath()));

	// with the FIT in place there is nothing to catch up; 98.5: a temp of a killed write is removed
	FFileHelper::SaveStringToFile(TEXT("x"), *FitPath);
	FFileHelper::SaveStringToFile(TEXT("x"), *Long.TempPath());
	Long.Checkpoint();
	TestEqual(TEXT("a complete target with FIT is not returned"), FWLRide::Recover(Long.Map, false).Num(), 0);
	TestFalse(TEXT("a leftover .tmp is removed"), IFileManager::Get().FileExists(*Long.TempPath()));
	Cleanup();
	return true;
}

// 98.3: a route switch or race line-up moves the rider by kilometers; that jump is no climb in the FIT
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRideFitTeleportTest, "Wattlands.Ride.FitTeleport",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRideFitTeleportTest::RunTest(const FString& Parameters)
{
	TArray<FWLRideSample> S;
	// 10 m/s on a 10 % climb: 1 m up per second
	for (int32 i = 0; i < 5; ++i)
	{
		S.Add({ float(i), 250.f, 0.f, 0.f, 10.f, 100.f + i, 10.f * i, 0.f });
	}
	// teleport to a pass 1800 m higher and 20 km away, then a descent of 2 m per second
	for (int32 i = 0; i < 4; ++i)
	{
		S.Add({ 5.f + i, 0.f, 0.f, 0.f, 15.f, 1900.f - 2.f * i, 20000.f + 15.f * i, 0.f });
	}
	float Ascent = 0.f, Descent = 0.f;
	WLFit::Climb(S, Ascent, Descent);
	TestEqual(TEXT("ascent without the teleport"), Ascent, 4.f);
	TestEqual(TEXT("descent without the teleport"), Descent, 6.f);

	// a line-up while standing still: same place in height, but kilometers away at speed 0
	TArray<FWLRideSample> LineUp;
	LineUp.Add({ 0.f, 0.f, 0.f, 0.f, 0.f, 500.f, 0.f, 0.f });
	LineUp.Add({ 1.f, 0.f, 0.f, 0.f, 0.f, 520.f, 3000.f, 0.f });
	WLFit::Climb(LineUp, Ascent, Descent);
	TestEqual(TEXT("no ascent from a line-up"), Ascent, 0.f);

	// a sample gap (menu open, the bike stood) with real climbing on both sides still counts
	TArray<FWLRideSample> Gap;
	Gap.Add({ 0.f, 200.f, 0.f, 0.f, 0.f, 300.f, 0.f, 0.f });
	Gap.Add({ 60.f, 200.f, 0.f, 0.f, 5.f, 300.5f, 2.f, 0.f });
	Gap.Add({ 61.f, 200.f, 0.f, 0.f, 5.f, 301.f, 7.f, 0.f });
	WLFit::Climb(Gap, Ascent, Descent);
	TestEqual(TEXT("climb after a pause counts"), Ascent, 1.f);
	return true;
}

// 98.3: without a cadence sensor the ride holds 0 rpm; the FIT then carries "no value" (0xFF) like the heart
// rate, not a measured 0 (or the made-up 80 rpm of the animation)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRideFitCadenceTest, "Wattlands.Ride.FitCadence",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRideFitCadenceTest::RunTest(const FString& Parameters)
{
	// the record message (local type 1) starts with its timestamp; cadence follows altitude and heart rate
	auto RecordCadence = [](const TArray<uint8>& Fit, uint32 Stamp) -> int32
	{
		for (int32 i = 14; i + 8 < Fit.Num(); ++i)
		{
			if (Fit[i] == 1 && Fit[i + 1] == (Stamp & 0xFF) && Fit[i + 2] == ((Stamp >> 8) & 0xFF)
				&& Fit[i + 3] == ((Stamp >> 16) & 0xFF) && Fit[i + 4] == (Stamp >> 24))
			{
				return Fit[i + 8];
			}
		}
		return -1;
	};
	FWLRide Ride;
	Ride.Map = TEXT("Jungle");
	Ride.Started = TEXT("20261128-100000");
	Ride.UnixStart = 1700000000u;
	Ride.Samples.Add({ 0.f, 200.f, 0.f, 0.f, 8.f, 10.f, 0.f, 0.f });
	Ride.Samples.Add({ 1.f, 200.f, 0.f, 0.f, 8.f, 10.f, 8.f, 0.f });
	TestEqual(TEXT("never measured: record cadence is 0xFF"),
		RecordCadence(WLFit::FromRide(Ride), WLFit::Timestamp(1.f, Ride.UnixStart)), 0xFF);

	// with a sensor a coasting 0 is a real value and stays 0
	Ride.Samples[0].Cadence = 90.f;
	const TArray<uint8> Fit = WLFit::FromRide(Ride);
	TestEqual(TEXT("measured cadence"), RecordCadence(Fit, WLFit::Timestamp(0.f, Ride.UnixStart)), 90);
	TestEqual(TEXT("coasting with a sensor stays 0"), RecordCadence(Fit, WLFit::Timestamp(1.f, Ride.UnixStart)), 0);
	return true;
}

#endif
