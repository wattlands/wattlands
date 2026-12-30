#include "WLPhysics.h"
#include "WLProfile.h"
#include "WLBadges.h"
#include "WLGear.h"
#include "WLRace.h"
#include "WLRide.h"
#include "WLFit.h"
#include "WLHistory.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "WLRecords.h"
#include "WLPowerUp.h"
#include "WLBike.h"
#include "Misc/AutomationTest.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

using namespace WLPhysics;

namespace
{
	// 600 s in 0.1 s steps so that the speed has settled
	float Settle(float Watts, float Grade, const FRider& Rider = FRider(), ESurface Surface = ESurface::Asphalt, float DragFactor = 1.f)
	{
		float Speed = 0.f;
		for (int32 i = 0; i < 6000; ++i)
		{
			Speed = Step(Speed, Watts, Grade, 0.1f, Rider, Surface, DragFactor);
		}
		return Speed;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsSpeedTest, "Wattlands.Physics.SpeedFromPower",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsSpeedTest::RunTest(const FString& Parameters)
{
	// Reference rider 75 kg, 178 cm, bike 8 kg. Tolerance ±1 km/h: power scales with v³, i.e. ±8 % power,
	// less than the spread of CdA/Crr in the literature. The range rules out the old model (CdA 0.32, 85 kg: 37.2 km/h).
	const FRider Reference = MakeRider(75.f, 178.f, 8.f);
	TestNearlyEqual(TEXT("reference rider = defaults"), Reference.CdA, FRider().CdA, 0.001f);
	const float FlatKmh = Settle(250.f, 0.f, Reference) * 3.6f;
	AddInfo(FString::Printf(TEXT("250 W flat: %.1f km/h"), FlatKmh));
	TestTrue(TEXT("250 W flat, asphalt: 35 to 37 km/h"), FlatKmh > 35.f && FlatKmh < 37.f);

	const float Climb = Settle(250.f, 8.f, Reference);
	TestTrue(TEXT("8 % grade is much slower than flat"), Climb * 3.6f < FlatKmh * 0.5f);

	TestTrue(TEXT("heavier rider slower uphill"), Settle(250.f, 8.f, MakeRider(100.f, 178.f, 8.f)) < Climb * 0.85f);
	TestTrue(TEXT("aero gear lowers CdA"), MakeRider(75.f, 178.f, 8.f, 0.94f).CdA < Reference.CdA);
	TestTrue(TEXT("aero gear is faster on the flat"), Settle(250.f, 0.f, MakeRider(75.f, 178.f, 8.f, 0.90f)) > Settle(250.f, 0.f, Reference));
	TestTrue(TEXT("tall rider has more CdA"), CdA(75.f, 195.f) > CdA(75.f, 178.f));
	TestTrue(TEXT("drops position has less CdA"), CdA(75.f, 178.f, 0.9f) < CdA(75.f, 178.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsSurfaceTest, "Wattlands.Physics.Surface",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsSurfaceTest::RunTest(const FString& Parameters)
{
	const float Asphalt = Settle(250.f, 0.f);
	const float Cobbles = Settle(250.f, 0.f, FRider(), ESurface::Cobbles);
	const float Gravel = Settle(250.f, 0.f, FRider(), ESurface::Gravel);
	TestTrue(TEXT("cobbles slower than asphalt"), Cobbles < Asphalt);
	TestTrue(TEXT("gravel slower than cobbles"), Gravel < Cobbles);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsCoastTest, "Wattlands.Physics.Coasting",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsCoastTest::RunTest(const FString& Parameters)
{
	// Coasting down from 36 km/h at 0 W: falls monotonically, at most 0.05 m/s per 0.1 s (no full braking),
	// the last value before standstill is small (no jump to 0), and the bike stops at some point.
	float Speed = 10.f, MaxDrop = 0.f, LastMoving = Speed;
	bool bMonotonic = true;
	int32 Steps = 0;
	for (; Speed > 0.f && Steps < 100000; ++Steps)
	{
		const float Next = Step(Speed, 0.f, 0.f, 0.1f, FRider(), ESurface::Asphalt);
		bMonotonic &= Next <= Speed;
		MaxDrop = FMath::Max(MaxDrop, Speed - Next);
		LastMoving = Speed;
		Speed = Next;
	}
	TestTrue(TEXT("monotonically decreasing"), bMonotonic);
	TestTrue(TEXT("gentle: at most 0.05 m/s per 0.1 s"), MaxDrop <= 0.05f);
	TestTrue(TEXT("no jump to 0"), LastMoving < 0.01f);
	TestEqual(TEXT("stands at the end"), Speed, 0.f);
	TestTrue(TEXT("coasts longer than 30 s"), Steps > 300);

	TestEqual(TEXT("negative watts do not brake"), Step(5.f, -500.f, 0.f, 0.1f, FRider(), ESurface::Asphalt),
		Step(5.f, 0.f, 0.f, 0.1f, FRider(), ESurface::Asphalt));
	TestEqual(TEXT("uphill without power no rolling backwards"), Step(0.f, 0.f, 10.f, 0.1f, FRider(), ESurface::Asphalt), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsDraftTest, "Wattlands.Physics.Draft",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsDraftTest::RunTest(const FString& Parameters)
{
	TestNearlyEqual(TEXT("directly behind ≈ 30 % less air drag"), DraftFactor(0.f, 0.f), 0.7f, 0.01f);
	TestTrue(TEXT("1 m gap: 25 to 30 %"), DraftFactor(1.f, 0.f) > 0.7f && DraftFactor(1.f, 0.f) < 0.75f);
	bool bMonotonic = true;
	for (float Gap = 0.f; Gap < 50.f; Gap += 0.5f)
	{
		bMonotonic &= DraftFactor(Gap, 0.f) < DraftFactor(Gap + 0.5f, 0.f);
	}
	TestTrue(TEXT("draft falls monotonically with distance"), bMonotonic);
	TestTrue(TEXT("half offset: less draft"), DraftFactor(1.f, 0.4f) > DraftFactor(1.f, 0.f));
	TestEqual(TEXT("large offset: no draft"), DraftFactor(1.f, 1.f), 1.f);
	TestEqual(TEXT("large offset left: no draft"), DraftFactor(1.f, -1.f), 1.f);
	TestEqual(TEXT("ahead: no draft"), DraftFactor(-2.f, 0.f), 1.f);
	TestEqual(TEXT("NaN: no draft"), DraftFactor(NAN, 0.f), 1.f);
	TestEqual(TEXT("NaN offset: no draft"), DraftFactor(1.f, NAN), 1.f);

	const float Alone = Settle(250.f, 0.f);
	const float Drafting = Settle(250.f, 0.f, FRider(), ESurface::Asphalt, DraftFactor(0.5f, 0.f));
	AddInfo(FString::Printf(TEXT("250 W flat: alone %.1f km/h, drafting %.1f km/h"), Alone * 3.6f, Drafting * 3.6f));
	TestTrue(TEXT("same power in the draft at least 3 km/h faster"), Drafting * 3.6f > Alone * 3.6f + 3.f);
	TestEqual(TEXT("default = no draft"), Step(8.f, 200.f, 0.f, 0.1f, FRider(), ESurface::Asphalt),
		Step(8.f, 200.f, 0.f, 0.1f, FRider(), ESurface::Asphalt, DraftFactor(5.f, 2.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsPaceTest, "Wattlands.Physics.Pace",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsPaceTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("at target distance: base power"), PaceFactor(5.f, 5.f), 1.f);
	TestNearlyEqual(TEXT("3 m too far away: +12 %"), PaceFactor(8.f, 5.f), 1.12f, 0.001f);
	TestNearlyEqual(TEXT("3 m too close: -12 %"), PaceFactor(2.f, 5.f), 0.88f, 0.001f);
	TestEqual(TEXT("far behind: clamped"), PaceFactor(40.f, 5.f), 1.3f);
	TestEqual(TEXT("far too close: clamped"), PaceFactor(-40.f, 5.f), 0.7f);
	TestEqual(TEXT("NaN: base power"), PaceFactor(NAN, 5.f), 1.f);
	TestEqual(TEXT("NaN target: base power"), PaceFactor(5.f, NAN), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsGroupPaceTest, "Wattlands.Physics.GroupPace",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsGroupPaceTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("at target distance: base power"), GroupPaceFactor(4.f, 4.f), 1.f);
	TestNearlyEqual(TEXT("5 m too far away: +30 %"), GroupPaceFactor(9.f, 4.f), 1.3f, 0.001f);
	TestNearlyEqual(TEXT("5 m too close: -30 %"), GroupPaceFactor(-1.f, 4.f), 0.7f, 0.001f);
	TestEqual(TEXT("far behind: clamped wider than for the pacer"), GroupPaceFactor(40.f, 4.f), 1.8f);
	TestEqual(TEXT("far ahead: clamped wider than for the pacer"), GroupPaceFactor(-40.f, 4.f), 0.5f);
	TestEqual(TEXT("NaN: base power"), GroupPaceFactor(NAN, 4.f), 1.f);
	TestEqual(TEXT("NaN target: base power"), GroupPaceFactor(4.f, NAN), 1.f);
	// Leader waiting: on from 40 m behind, off again only below 15 m
	TestFalse(TEXT("30 m behind: still full"), GroupWaits(false, 30.f));
	TestTrue(TEXT("41 m behind: waiting"), GroupWaits(false, 41.f));
	TestTrue(TEXT("already waiting, 20 m behind: keep waiting"), GroupWaits(true, 20.f));
	TestFalse(TEXT("already waiting, 14 m behind: full again"), GroupWaits(true, 14.f));
	TestTrue(TEXT("NaN: keep state"), GroupWaits(true, NAN));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRideJsonTest, "Wattlands.Ride.Json",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRideJsonTest::RunTest(const FString& Parameters)
{
	FWLRide Ride; // copy instead of singleton so the run leaves nothing behind
	FWLRideSample Stale;
	Ride.Add(Stale);
	Ride.Begin(TEXT("Jungle"));
	TestEqual(TEXT("Begin clears the recording"), Ride.Samples.Num(), 0);
	TestTrue(TEXT("path Saved/Rides/<map>-<start>.json"), Ride.FilePath().EndsWith(TEXT("/Saved/Rides/Jungle-" + Ride.Started + ".json")));
	FWLRideSample Sample;
	Sample.T = 1.f;
	Sample.Power = 200.f;
	Sample.Cadence = 85.f;
	Sample.Speed = 7.f;
	Sample.Altitude = 12.f;
	Sample.East = 3.f;
	Sample.North = -4.f;
	Ride.Add(Sample);
	Ride.Add(Sample);
	const FString Json = Ride.ToJson();
	TestTrue(TEXT("map and start are in the header"), Json.Contains(TEXT("\"map\":\"Jungle\"")) && Json.Contains(TEXT("\"started\":\"")));
	TestTrue(TEXT("sample with all values"), Json.Contains(TEXT("{\"t\":1.00,\"w\":200,\"hr\":0,\"cad\":85,\"v\":7.00,\"alt\":12.0,\"e\":3.0,\"n\":-4.0}")));
	TestTrue(TEXT("two samples separated by comma"), Json.Contains(TEXT("},\n{\"t\":1.00")));
	TestTrue(TEXT("valid ending"), Json.EndsWith(TEXT("\n]}\n")));
	FWLRide One;
	One.Begin(TEXT("Jungle"));
	One.Add(Sample);
	TestFalse(TEXT("a single sample is not saved"), One.Save());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLFitTest, "Wattlands.Ride.Fit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLFitTest::RunTest(const FString& Parameters)
{
	FWLRide Ride; // copy instead of singleton so the run leaves nothing behind
	Ride.Begin(TEXT("Jungle"));
	TestTrue(TEXT("start time is UTC (not local time treated as UTC)"),
		FMath::Abs(int64(Ride.UnixStart) - FDateTime::UtcNow().ToUnixTimestamp()) < 5);
	Ride.UnixStart = 1700000000;
	auto Point = [](float T, float Power, float Heart, float Cadence)
	{
		FWLRideSample S;
		S.T = T;
		S.Power = Power;
		S.Heart = Heart;
		S.Cadence = Cadence;
		S.Speed = 7.f;
		S.Altitude = 12.f + T;
		S.East = 3.f * T;
		S.North = -4.f * T;
		return S;
	};
	Ride.Add(Point(0.f, 200.f, 120.f, 85.f));
	Ride.Add(Point(1.f, 210.f, 125.f, 86.f));
	Ride.Add(Point(2.f, 220.f, 130.f, 87.f));
	Ride.Add(Point(3.f, 200.f, 0.f, 0.f)); // no heart rate and no cadence: FIT sentinel instead of 0

	const TArray<uint8> Fit = WLFit::FromRide(Ride);
	TestTrue(TEXT("file is long enough"), Fit.Num() > 16);
	TestEqual(TEXT("header size 14"), int32(Fit[0]), 14);
	TestTrue(TEXT("identifier .FIT"), Fit.Num() > 12 && Fit[8] == '.' && Fit[9] == 'F' && Fit[10] == 'I' && Fit[11] == 'T');
	const int32 Size = Fit[4] | (Fit[5] << 8) | (Fit[6] << 16) | (Fit[7] << 24);
	TestEqual(TEXT("data section and trailing checksum match the header size"), Fit.Num(), 14 + Size + 2);
	TestEqual(TEXT("header checksum"), int32(WLFit::Crc(Fit, 12)), int32(Fit[12] | (Fit[13] << 8)));
	TestEqual(TEXT("checksum over header and data"), int32(WLFit::Crc(Fit, Fit.Num() - 2)), int32(Fit[Fit.Num() - 2] | (Fit[Fit.Num() - 1] << 8)));

	FWLRide Single;
	Single.Begin(TEXT("Jungle"));
	Single.Add(Point(0.f, 200.f, 120.f, 85.f));
	TestEqual(TEXT("a single sample yields no FIT file"), WLFit::FromRide(Single).Num(), 0);

	// check file for the reference parser (Scripts/fit_check.py, runs in the check run afterwards)
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Check"), TEXT("fit-selftest.fit"));
	TestTrue(TEXT("check file for the reference parser written"), FFileHelper::SaveArrayToFile(Fit, *Path));

	// export folder: same file under Saved/Export so TrainingPeaks/intervals.icu can read it
	const FString RidePath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Check"), TEXT("fit-export-test.fit"));
	const FString CopyPath = WLFit::ExportPath(RidePath);
	TestEqual(TEXT("export path is in Saved/Export"), FPaths::GetPath(CopyPath),
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Export")));
	TestTrue(TEXT("export copy written"), WLFit::Write(Fit, RidePath));
	TArray<uint8> Copy;
	TestTrue(TEXT("export copy readable"), FFileHelper::LoadFileToArray(Copy, *CopyPath));
	TestEqual(TEXT("export copy is the FIT file"), Copy.Num(), Fit.Num());
	IFileManager::Get().Delete(*RidePath);
	IFileManager::Get().Delete(*CopyPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHistoryTest, "Wattlands.History.Totals",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHistoryTest::RunTest(const FString& Parameters)
{
	// line format: one ride per line, tabs; broken lines are dropped instead of interfering
	FWLHistoryEntry Entry;
	TestTrue(TEXT("line read"), FWLHistory::ParseLine(TEXT("1700000000\tJungle\t3600\t32.500\t210\t20231114-221320"), Entry));
	TestEqual(TEXT("start time"), int64(Entry.Unix), int64(1700000000));
	TestEqual(TEXT("map"), Entry.Map, FString(TEXT("Jungle")));
	TestEqual(TEXT("duration"), Entry.Seconds, 3600.f);
	TestEqual(TEXT("distance"), Entry.Km, 32.5f);
	TestEqual(TEXT("average power"), Entry.AvgPower, 210.f);
	TestEqual(TEXT("local time for display"), Entry.Started, FString(TEXT("20231114-221320")));
	TestFalse(TEXT("too few columns"), FWLHistory::ParseLine(TEXT("1700000000\tJungle\t60"), Entry));
	TestFalse(TEXT("start time 0"), FWLHistory::ParseLine(TEXT("0\tJungle\t60\t1\t100"), Entry));
	TestFalse(TEXT("non-numeric columns"), FWLHistory::ParseLine(TEXT("1700000000\tJungle\t60\tabc\t100"), Entry));
	TestFalse(TEXT("empty field does not shift the columns"), FWLHistory::ParseLine(TEXT("1700000000\tJungle\t\t\t100"), Entry));
	TestTrue(TEXT("five columns without start text"), FWLHistory::ParseLine(TEXT("1700000000\tJungle\t60\t1\t100"), Entry));
	TestTrue(TEXT("start text stays empty then"), Entry.Started.IsEmpty());

	FWLHistoryEntry Roundtrip;
	FWLHistoryEntry Source;
	Source.Unix = 1700000000;
	Source.Map = TEXT("Alps");
	Source.Seconds = 61.f;
	Source.Km = 1.25f;
	Source.AvgPower = 199.f;
	Source.Started = TEXT("20231114-221320");
	TestTrue(TEXT("Line and ParseLine match"), FWLHistory::ParseLine(FWLHistory::Line(Source), Roundtrip));
	TestEqual(TEXT("same start time"), int64(Roundtrip.Unix), int64(Source.Unix));
	TestEqual(TEXT("same distance"), Roundtrip.Km, Source.Km);

	// week (7 days) and month (30 days) as rolling windows, total without limit
	const uint32 Now = 1700000000;
	TArray<FWLHistoryEntry> Rides;
	Rides.SetNum(3);
	Rides[0].Unix = Now - 86400;   // yesterday
	Rides[1].Unix = Now - 10 * 86400;
	Rides[2].Unix = Now - 40 * 86400;
	Rides[0].Km = 10.f; Rides[0].Seconds = 1800.f;
	Rides[1].Km = 20.f; Rides[1].Seconds = 3600.f;
	Rides[2].Km = 30.f; Rides[2].Seconds = 5400.f;
	const FWLHistory::FTotals Week = FWLHistory::Sum(Rides, 7, Now);
	TestEqual(TEXT("week: one ride"), Week.Rides, 1);
	TestEqual(TEXT("week: distance"), Week.Km, 10.f);
	const FWLHistory::FTotals Month = FWLHistory::Sum(Rides, 30, Now);
	TestEqual(TEXT("month: two rides"), Month.Rides, 2);
	TestEqual(TEXT("month: distance"), Month.Km, 30.f);
	TestEqual(TEXT("month: duration"), Month.Seconds, 5400.f);
	const FWLHistory::FTotals All = FWLHistory::Sum(Rides, 0, Now);
	TestEqual(TEXT("total: three rides"), All.Rides, 3);
	TestEqual(TEXT("total: distance"), All.Km, 60.f);
	Rides[0].Unix = Now + 3600; // clock was ahead: lies in the future and does not count
	TestEqual(TEXT("future does not count"), FWLHistory::Sum(Rides, 7, Now).Rides, 0);
	Rides[0].Unix = Now - 7 * 86400; // exactly on the boundary: still part of the week
	TestEqual(TEXT("week boundary is inclusive"), FWLHistory::Sum(Rides, 7, Now).Rides, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsAvoidTest, "Wattlands.Physics.Avoid",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsAvoidTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("obstacle right: to the left"), AvoidSide(0.5f, 2.f), -1.f);
	TestEqual(TEXT("obstacle left: to the right"), AvoidSide(-0.5f, 2.f), 1.f);
	TestEqual(TEXT("centered in right lane: to the left"), AvoidSide(0.f, 2.f), -1.f);
	TestEqual(TEXT("centered in left lane: to the right"), AvoidSide(0.f, -2.f), 1.f);
	TestEqual(TEXT("obstacle right, already beside it: keep left"), AvoidSide(1.5f, 2.f), -1.f);
	TestEqual(TEXT("NaN: no side"), AvoidSide(NAN, 2.f), 0.f);
	// avoidance lane: 1.6 m to the side, at the road edge the other side, otherwise clamped
	TestEqual(TEXT("obstacle right: 1.6 m to the left"), AvoidLane(1.5f, 2.f, 2.5f), 0.4f);
	TestEqual(TEXT("obstacle left: 1.6 m to the right"), AvoidLane(-1.5f, 0.9f, 2.5f), 2.5f);
	TestEqual(TEXT("no room on the right, left free: to the left side"), AvoidLane(-0.5f, 2.5f, 2.5f), 0.9f);
	TestEqual(TEXT("other side too close to the obstacle: stay in lane"), AvoidLane(-1.5f, 0.5f, 1.f), 0.5f);
	TestEqual(TEXT("wide road, other side too close: stay in lane"), AvoidLane(-1.5f, 2.f, 2.5f), 2.f);
	TestEqual(TEXT("NaN: own lane"), AvoidLane(NAN, 1.5f, 2.5f), 1.5f);
	// lane check: SideM relative to the rider, LaneM absolute to the road center
	TestEqual(TEXT("rider ahead in own lane"), LaneGap(0.f, 2.f, 2.f), 0.f);
	TestEqual(TEXT("avoidance lane 1.6 m left"), LaneGap(0.f, 2.f, 0.4f), -1.6f);
	TestEqual(TEXT("lane measured relative: 1 m gap"), LaneGap(1.5f, 2.f, 2.5f), -1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsLaneRateTest, "Wattlands.Physics.LaneRate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsLaneRateTest::RunTest(const FString& Parameters)
{
	// 51.1: a lane change keeps a lateral speed, so a flipped avoidance target cannot jump the rider
	TestNearlyEqual(TEXT("lane step at 30 fps: 2 m/s = 6.7 cm"), LaneStep(0.f, 5.f, 1.f / 30.f), 0.0667f, 0.001f);
	TestNearlyEqual(TEXT("lane step backwards"), LaneStep(0.f, -5.f, 0.1f), -0.2f, 0.001f);
	TestEqual(TEXT("lane step reaches a nearby target exactly"), LaneStep(0.f, 0.02f, 1.f / 30.f), 0.02f);
	TestEqual(TEXT("lane step keeps the lane on a NaN target"), LaneStep(1.f, NAN, 0.1f), 1.f);
	TestEqual(TEXT("lane step with no time does not move"), LaneStep(1.f, 5.f, 0.f), 1.f);
	// A lane that is already NaN comes back instead of staying broken
	TestEqual(TEXT("lane step recovers a NaN lane"), LaneStep(NAN, 0.5f, 0.1f), 0.5f);
	return true;
}

// 54.11: the bike points where the lane change takes it — yaw from the sideways motion, held at the kerb
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsLaneYawTest, "Wattlands.Physics.LaneYaw",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsLaneYawTest::RunTest(const FString& Parameters)
{
	const float Dt = 1.f / 60.f;
	// straight: the lane does not move, so the bike stays straight
	TestEqual(TEXT("no sideways motion: straight"), LaneYawDeg(0.f, Dt, 9.f), 0.f);
	// 2 m/s to the right at 9 m/s: atan(2/9) = 12.5°, positive
	TestNearlyEqual(TEXT("lane change right: 12.5°"), LaneYawDeg(LaneSpeedMps * Dt, Dt, 9.f), 12.53f, 0.05f);
	TestNearlyEqual(TEXT("lane change left: -12.5°"), LaneYawDeg(-LaneSpeedMps * Dt, Dt, 9.f), -12.53f, 0.05f);
	// twice the speed, half the angle: the yaw follows the line, not the key
	TestNearlyEqual(TEXT("18 m/s: 6.3°"), LaneYawDeg(LaneSpeedMps * Dt, Dt, 18.f), 6.34f, 0.05f);
	// standing still has no direction, and NaN never reaches the bike
	TestEqual(TEXT("standing: 0"), LaneYawDeg(LaneSpeedMps * Dt, Dt, 0.f), 0.f);
	TestEqual(TEXT("no time: 0"), LaneYawDeg(LaneSpeedMps, 0.f, 9.f), 0.f);
	TestEqual(TEXT("NaN motion: 0"), LaneYawDeg(NAN, Dt, 9.f), 0.f);
	TestEqual(TEXT("NaN speed: 0"), LaneYawDeg(LaneSpeedMps * Dt, Dt, NAN), 0.f);
	// below walking pace the angle fades in instead of jumping to atan(2/0.5) = 76°: 0 up to 0.5 m/s, full
	// from 2 m/s on (fade 0.5 at 1.25 m/s)
	TestEqual(TEXT("0.5 m/s: no angle yet"), LaneYawDeg(LaneSpeedMps * Dt, Dt, 0.5f), 0.f);
	TestTrue(TEXT("0.51 m/s stays below 5°"), LaneYawDeg(LaneSpeedMps * Dt, Dt, 0.51f) < 5.f);
	TestNearlyEqual(TEXT("2 m/s: full atan(2/2) = 45°"), LaneYawDeg(LaneSpeedMps * Dt, Dt, 2.f), 45.f, 0.05f);

	// the follow: 0.15 s time constant, so after 0.15 s about 63 % of the way
	TestNearlyEqual(TEXT("0.15 s: 63 % of the target"), LaneYawStep(0.f, 10.f, 0.15f), 6.32f, 0.02f);
	TestTrue(TEXT("the follow never overshoots"), LaneYawStep(9.9f, 10.f, 0.15f) <= 10.f);
	TestEqual(TEXT("a NaN target keeps the angle"), LaneYawStep(4.f, NAN, Dt), 4.f);
	TestEqual(TEXT("a NaN angle starts over at 0"), LaneYawStep(NAN, 4.f, 0.f), 0.f);

	// the frame cap: 180°/s is 3° at 60 Hz, and 3° stays the ceiling for a long frame (a late relay packet)
	TestEqual(TEXT("60 Hz: 3° per frame at most"), LaneYawRateLimit(0.f, 40.f, Dt), 3.f);
	TestEqual(TEXT("0.2 s frame: still 3°"), LaneYawRateLimit(0.f, 40.f, 0.2f), 3.f);
	TestEqual(TEXT("turning back is capped as well"), LaneYawRateLimit(10.f, -40.f, Dt), 7.f);
	TestEqual(TEXT("a small step passes unchanged"), LaneYawRateLimit(0.f, 1.f, Dt), 1.f);
	TestEqual(TEXT("paused: no angle"), LaneYawRateLimit(0.f, 40.f, 0.f), 0.f);
	TestEqual(TEXT("a NaN target keeps the angle"), LaneYawRateLimit(4.f, NAN, Dt), 4.f);

	// the kerb: |offset + lever · sin(yaw)| ≤ max lane for both wheels (front axle 58 cm ahead of the
	// bottom bracket, rear axle 41 cm behind)
	TestEqual(TEXT("middle of the road: no limit"), LaneYawLimitDeg(12.f, 0.f, 3.5f), 12.f);
	TestNearlyEqual(TEXT("front wheel 10 cm from the kerb: asin(0.1/0.58) = 9.9°"),
		LaneYawLimitDeg(12.f, 3.4f, 3.5f), 9.93f, 0.05f);
	TestEqual(TEXT("at the kerb: straight"), LaneYawLimitDeg(12.f, 3.5f, 3.5f), 0.f);
	TestEqual(TEXT("past the kerb: straight"), LaneYawLimitDeg(12.f, 4.f, 3.5f), 0.f);
	TestEqual(TEXT("at the right kerb turning left stays allowed"), LaneYawLimitDeg(-12.f, 3.4f, 3.5f), -12.f);
	// the rear wheel is the one that would leave the road when steering away from the right kerb
	TestNearlyEqual(TEXT("rear wheel 5 cm from the kerb: asin(0.05/0.41) = 7.0°"),
		LaneYawLimitDeg(-12.f, 3.45f, 3.5f), -7.0f, 0.05f);
	TestEqual(TEXT("at the left kerb turning left is taken back"), LaneYawLimitDeg(-12.f, -3.5f, 3.5f), 0.f);
	TestEqual(TEXT("NaN yaw: straight"), LaneYawLimitDeg(NAN, 0.f, 3.5f), 0.f);

	// a whole lane change at 60 fps, right then left, stays within 3° per frame at every riding speed and
	// ends straight (4 m at 2 m/s = 2 s each way; the loop runs 2 s longer so the yaw can run out). Slow
	// riders swing the widest, so the cap has to hold there, not only at riding pace.
	for (const float Speed : { 3.f, 5.f, 5.6f, 9.f, 18.f })
	{
		const FString Label = FString::Printf(TEXT("%.1f m/s"), Speed);
		float Lane = 2.f, Yaw = 0.f, Worst = 0.f;
		for (int32 i = 0; i < 360; ++i)
		{
			const float Target = i < 120 ? -2.f : 2.f;
			const float Before = Lane;
			Lane = LaneStep(Lane, Target, Dt);
			const float PrevYaw = Yaw;
			const float Turned = LaneYawRateLimit(Yaw, LaneYawStep(Yaw, LaneYawDeg(Lane - Before, Dt, Speed), Dt), Dt);
			Yaw = LaneYawLimitDeg(Turned, Lane, 3.5f);
			if (i > 0)
			{
				Worst = FMath::Max(Worst, FMath::Abs(Yaw - PrevYaw));
			}
		}
		TestTrue(Label + TEXT(": at most 3° per frame"), Worst <= 3.f);
		TestNearlyEqual(Label + TEXT(": ends straight"), Yaw, 0.f, 0.5f);
	}

	// The kerb is a condition, not a style: riding into the edge at full lane speed the limit takes the angle
	// back faster than the frame cap allows (measured 3,33° at 9 m/s, 3,78° at 3 m/s). What has to hold is the
	// wheel: at every frame of the approach both wheels stay inside the lane, and the step stays small.
	{
		float Lane = 2.f, Yaw = 0.f, Worst = 0.f, Off = 0.f;
		for (int32 i = 0; i < 90; ++i)
		{
			const float Before = Lane;
			Lane = LaneStep(Lane, 3.5f, Dt);
			const float PrevYaw = Yaw;
			const float Turned = LaneYawRateLimit(Yaw, LaneYawStep(Yaw, LaneYawDeg(Lane - Before, Dt, 9.f), Dt), Dt);
			Yaw = LaneYawLimitDeg(Turned, Lane, 3.5f);
			Worst = FMath::Max(Worst, FMath::Abs(Yaw - PrevYaw));
			// front axle 58 cm ahead and rear 41 cm behind the bottom bracket, in metres along the lane
			Off = FMath::Max(Off, FMath::Max(FMath::Abs(Lane + FrontAxleM * FMath::Sin(FMath::DegreesToRadians(Yaw))),
				FMath::Abs(Lane - RearAxleM * FMath::Sin(FMath::DegreesToRadians(Yaw)))));
		}
		TestTrue(TEXT("kerb approach: at most 4° per frame"), Worst <= 4.f);
		TestTrue(TEXT("kerb approach: no wheel leaves the lane"), Off <= 3.5f + 1e-3f);
		TestEqual(TEXT("kerb approach: stands straight at the edge"), Yaw, 0.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRaceFinishTest, "Wattlands.Race.Finish",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRaceFinishTest::RunTest(const FString& Parameters)
{
	FWLRace& Race = FWLRace::Get();
	Race.Start(100.f, 5000.f);
	TestEqual(TEXT("starts with countdown"), static_cast<int32>(Race.State), static_cast<int32>(FWLRace::EState::Countdown));
	TestEqual(TEXT("start signal after 5 s"), Race.GoAt, 105.f);
	TestEqual(TEXT("lap length"), Race.LengthM, 5000.f);
	Race.Tick(104.f);
	TestEqual(TEXT("still countdown"), static_cast<int32>(Race.State), static_cast<int32>(FWLRace::EState::Countdown));
	Race.Tick(105.f);
	TestEqual(TEXT("start signal: race running"), static_cast<int32>(Race.State), static_cast<int32>(FWLRace::EState::Racing));
	// finishes: place by time, the player is found
	TestEqual(TEXT("first finish: place 1"), Race.Finish(TEXT("Bot"), 90.f, false), 1);
	TestEqual(TEXT("second finish: place 2"), Race.Finish(TEXT("Du"), 95.f, true), 2);
	TestEqual(TEXT("player place"), Race.PlayerPlace(), 2);
	// same time: the one entered first stays ahead
	TestEqual(TEXT("same time: behind"), Race.Finish(TEXT("Bot2"), 95.f, false), 3);
	TestEqual(TEXT("order stays"), Race.Results[1].Name, FString(TEXT("Du")));
	// a faster latecomer pushes forward
	TestEqual(TEXT("fastest finish: place 1"), Race.Finish(TEXT("Bot3"), 80.f, false), 1);
	TestEqual(TEXT("winner"), Race.Results[0].Name, FString(TEXT("Bot3")));
	TestEqual(TEXT("player drops to 3"), Race.PlayerPlace(), 3);
	TestEqual(TEXT("four finishes"), Race.Results.Num(), 4);
	// new race: list empty again
	Race.Start(0.f, 1000.f);
	TestEqual(TEXT("new race: no finishes"), Race.Results.Num(), 0);
	TestEqual(TEXT("new race: only the player counts"), Race.Racers, 1);
	Race = FWLRace();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRaceFieldTest, "Wattlands.Race.Field",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRaceFieldTest::RunTest(const FString& Parameters)
{
	// A single bot rides exactly the chosen strength; values outside the band are clamped
	TestEqual(TEXT("one bot at the strength"), FWLRace::BotWkgAt(0, 1, 3.3f), 3.3f);
	TestEqual(TEXT("strength below the band"), FWLRace::BotWkgAt(0, 1, 1.f), FWLRace::MinBotWkg);
	TestEqual(TEXT("strength above the band"), FWLRace::BotWkgAt(0, 1, 9.f), FWLRace::MaxBotWkg);
	// Five bots: ascending around the strength, all inside the band, the middle one exactly on it
	float Prev = 0.f;
	for (int32 i = 0; i < 5; ++i)
	{
		const float Wkg = FWLRace::BotWkgAt(i, 5, 3.3f);
		TestTrue(TEXT("inside the band"), Wkg >= FWLRace::MinBotWkg && Wkg <= FWLRace::MaxBotWkg);
		TestTrue(TEXT("ascending"), Wkg >= Prev);
		Prev = Wkg;
	}
	TestNearlyEqual(TEXT("middle bot at the strength"), FWLRace::BotWkgAt(2, 5, 3.3f), 3.3f, 0.001f);
	TestNearlyEqual(TEXT("five bots span 0.15 per place"), FWLRace::BotWkgAt(0, 5, 3.3f), 3.0f, 0.001f);
	TestNearlyEqual(TEXT("five bots end 0.15 per place"), FWLRace::BotWkgAt(4, 5, 3.3f), 3.6f, 0.001f);
	// A full field reduces the step instead of clamping early: interior value below the centre
	TestNearlyEqual(TEXT("full field steps by 0.063"), FWLRace::BotWkgAt(5, FWLRace::MaxBots, 3.3f), 3.0158f, 0.001f);
	// A full field spreads over the whole band instead of piling up on the clamped ends
	TestNearlyEqual(TEXT("full field at the bottom"), FWLRace::BotWkgAt(0, FWLRace::MaxBots, 3.3f), FWLRace::MinBotWkg, 0.001f);
	TestNearlyEqual(TEXT("full field at the top"), FWLRace::BotWkgAt(FWLRace::MaxBots - 1, FWLRace::MaxBots, 3.3f),
		FWLRace::MaxBotWkg, 0.001f);
	// Profile values are clamped on load
	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->RaceBots = 99;
	Profile->RaceStrengthWkg = 7.f;
	Profile->Clamp();
	TestEqual(TEXT("bot count clamps to the maximum"), Profile->RaceBots, FWLRace::MaxBots);
	TestEqual(TEXT("strength clamps to the band"), Profile->RaceStrengthWkg, FWLRace::MaxBotWkg);
	Profile->RaceBots = 0;
	Profile->RaceStrengthWkg = 1.f;
	Profile->Clamp();
	TestEqual(TEXT("bot count clamps to the minimum"), Profile->RaceBots, 1);
	TestEqual(TEXT("strength clamps to the bottom"), Profile->RaceStrengthWkg, FWLRace::MinBotWkg);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRiderLodTest, "Wattlands.Rider.Lod",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRiderLodTest::RunTest(const FString& Parameters)
{
	// 21.2: the player's bike switches by camera distance, with a metre of hysteresis at both lines
	TestEqual(TEXT("close up is high"), AWLBike::RiderLodForDistance(5.f, false, 2), 2);
	TestEqual(TEXT("high lasts to 13 m going out"), AWLBike::RiderLodForDistance(12.9f, false, 2), 2);
	TestEqual(TEXT("beyond 13 m becomes mid"), AWLBike::RiderLodForDistance(13.5f, false, 2), 1);
	TestEqual(TEXT("mid already returns high below 12 m"), AWLBike::RiderLodForDistance(11.5f, false, 1), 2);
	TestEqual(TEXT("mid lasts to 30 m going out"), AWLBike::RiderLodForDistance(29.f, false, 1), 1);
	TestEqual(TEXT("beyond 30 m becomes low"), AWLBike::RiderLodForDistance(30.1f, false, 1), 0);
	TestEqual(TEXT("low keeps to 29 m"), AWLBike::RiderLodForDistance(29.1f, false, 0), 0);
	TestEqual(TEXT("low returns to mid below 29 m"), AWLBike::RiderLodForDistance(28.5f, false, 0), 1);
	// 38.14: a bot near the camera switches to mid, so helmet, glasses and face mask show; the two
	// thresholds keep a bot at the edge from flickering. Bots never take the high level.
	TestEqual(TEXT("bot right in front is mid"), AWLBike::RiderLodForDistance(3.f, true, 2), 1);
	TestEqual(TEXT("bot below 22 m goes to mid"), AWLBike::RiderLodForDistance(21.9f, true, 0), 1);
	TestEqual(TEXT("bot at 22 m stays low"), AWLBike::RiderLodForDistance(22.1f, true, 0), 0);
	TestEqual(TEXT("mid bot keeps mid to 26 m"), AWLBike::RiderLodForDistance(25.9f, true, 1), 1);
	TestEqual(TEXT("mid bot beyond 26 m drops to low"), AWLBike::RiderLodForDistance(26.1f, true, 1), 0);
	TestEqual(TEXT("bot far away is low"), AWLBike::RiderLodForDistance(60.f, true, 0), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsCurveTest, "Wattlands.Physics.Curve",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsCurveTest::RunTest(const FString& Parameters)
{
	// v = sqrt(4.5 / κ): r = 100 m ≈ 76 km/h, r = 50 m ≈ 54 km/h
	TestNearlyEqual(TEXT("radius 100 m"), CurveSpeedLimit(0.01f) * 3.6f, 76.4f, 0.2f);
	TestNearlyEqual(TEXT("radius 50 m"), CurveSpeedLimit(0.02f) * 3.6f, 54.f, 0.2f);
	TestTrue(TEXT("straight road: no limit"), CurveSpeedLimit(0.f) > 1000.f);
	TestTrue(TEXT("negative curvature: no limit"), CurveSpeedLimit(-1.f) > 1000.f);
	TestTrue(TEXT("NaN: no limit"), CurveSpeedLimit(NAN) > 1000.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLProfileClampTest, "Wattlands.Profile.Clamp",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLProfileClampTest::RunTest(const FString& Parameters)
{
	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->WeightKg = -5.f;
	Profile->HeightCm = 1e30f;
	Profile->FtpW = NAN;
	Profile->BikeKg = 0.f;
	Profile->TrainerDifficultyPct = 250.f;
	Profile->MaxHeartRate = 40.f;
	// the CDO may have loaded a saved garage; Clamp then sets up the defaults
	Profile->OwnedGear.Reset();
	Profile->Clamp();
	TestEqual(TEXT("weight at minimum"), Profile->WeightKg, 30.f);
	TestEqual(TEXT("height at maximum"), Profile->HeightCm, 220.f);
	TestTrue(TEXT("FTP from NaN within range"), Profile->FtpW >= 50.f && Profile->FtpW <= 600.f);
	TestEqual(TEXT("bike weight comes from frame and wheels"), Profile->BikeKg, 8.f);
	TestEqual(TEXT("trainer difficulty at 100 %"), Profile->TrainerDifficultyPct, 100.f);
	TestEqual(TEXT("maximum heart rate at minimum"), Profile->MaxHeartRate, 120.f);
	// 108.2: a profile from before the ambience slider takes over the effects, a chosen 0 stays 0
	Profile->VolumeEffects = 40;
	Profile->VolumeAmbience = -1;
	Profile->Clamp();
	TestEqual(TEXT("ambience never set: as loud as the effects"), Profile->VolumeAmbience, 40);
	Profile->VolumeAmbience = 0;
	Profile->Clamp();
	TestEqual(TEXT("ambience off stays off"), Profile->VolumeAmbience, 0);

	const FRider Rider = Profile->Rider();
	TestEqual(TEXT("mass = rider + bike"), Rider.MassKg, 38.f);
	TestTrue(TEXT("CdA finite and positive"), FMath::IsFinite(Rider.CdA) && Rider.CdA > 0.f);
	const float Speed = Settle(250.f, 0.f, Rider);
	TestTrue(TEXT("physics stays finite"), FMath::IsFinite(Speed) && Speed > 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRecordsBestTest, "Wattlands.Records.Best",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRecordsBestTest::RunTest(const FString& Parameters)
{
	TArray<FString> Entries = { TEXT("Jungle/Sprint=42.50"), TEXT("Alps/Pass-KOM=1830.25"),
		TEXT("City/Hafen-Sprint="), TEXT("Coast/Küsten-Sprint=abc"), TEXT("City/Stadtberg=0") };
	TestEqual(TEXT("best time read"), UWLRecords::BestIn(Entries, TEXT("Jungle/Sprint")), 42.5f);
	TestEqual(TEXT("long best time read"), UWLRecords::BestIn(Entries, TEXT("Alps/Pass-KOM")), 1830.25f);
	TestTrue(TEXT("unknown segment"), UWLRecords::BestIn(Entries, TEXT("Jungle/Runde")) < 0.f);
	TestTrue(TEXT("empty value"), UWLRecords::BestIn(Entries, TEXT("City/Hafen-Sprint")) < 0.f);
	TestTrue(TEXT("broken value"), UWLRecords::BestIn(Entries, TEXT("Coast/Küsten-Sprint")) < 0.f);
	TestTrue(TEXT("zero as best time"), UWLRecords::BestIn(Entries, TEXT("City/Stadtberg")) < 0.f);

	// times: smaller wins
	TestTrue(TEXT("faster time stored"), UWLRecords::StoreIn(Entries, TEXT("Jungle/Sprint"), 40.f, true));
	TestEqual(TEXT("new best time"), UWLRecords::BestIn(Entries, TEXT("Jungle/Sprint")), 40.f);
	TestFalse(TEXT("slower time does not overwrite"), UWLRecords::StoreIn(Entries, TEXT("Jungle/Sprint"), 41.f, true));
	TestTrue(TEXT("new segment added"), UWLRecords::StoreIn(Entries, TEXT("Jungle/Runde"), 300.f, true));
	TestEqual(TEXT("segment read"), UWLRecords::BestIn(Entries, TEXT("Jungle/Runde")), 300.f);
	TestFalse(TEXT("invalid value"), UWLRecords::StoreIn(Entries, TEXT("Jungle/Runde"), 0.f, true));
	TestFalse(TEXT("NaN"), UWLRecords::StoreIn(Entries, TEXT("Jungle/Runde"), NAN, true));

	// 113.5: a rebuilt road writes to a key of its own, the old time stays; revision 0 keeps the key of every other segment
	TestEqual(TEXT("no suffix without a revision"), UWLRecords::RevisionSuffix(0), FString());
	TArray<FString> Rebuilt = { TEXT("City/Stadtberg=371.47") };
	const FString NewKey = TEXT("City/Stadtberg") + UWLRecords::RevisionSuffix(2);
	TestTrue(TEXT("no best time on the new road yet"), UWLRecords::BestIn(Rebuilt, NewKey) < 0.f);
	TestTrue(TEXT("first time on the new road"), UWLRecords::StoreIn(Rebuilt, NewKey, 150.f, true));
	TestEqual(TEXT("new time read"), UWLRecords::BestIn(Rebuilt, NewKey), 150.f);
	TestEqual(TEXT("old time kept"), UWLRecords::BestIn(Rebuilt, TEXT("City/Stadtberg")), 371.47f);

	// power: larger wins
	TArray<FString> Power = { TEXT("60=300.00") };
	TestFalse(TEXT("fewer watts do not overwrite"), UWLRecords::StoreIn(Power, TEXT("60"), 250.f, false));
	TestTrue(TEXT("more watts stored"), UWLRecords::StoreIn(Power, TEXT("60"), 320.f, false));
	TestEqual(TEXT("best power"), UWLRecords::BestIn(Power, TEXT("60")), 320.f);
	TestTrue(TEXT("new window added"), UWLRecords::StoreIn(Power, TEXT("5"), 800.f, false));
	TestEqual(TEXT("two windows"), Power.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLLevelTest, "Wattlands.Profile.Level",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLLevelTest::RunTest(const FString& Parameters)
{
	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->Xp = 0;
	TestEqual(TEXT("starts at level 1"), Profile->Level(), 1);
	TestEqual(TEXT("requirement level 1"), Profile->XpForNextLevel(), 200);
	Profile->Xp = 199;
	TestEqual(TEXT("199 XP"), Profile->Level(), 1);
	TestEqual(TEXT("199 XP in level"), Profile->XpInLevel(), 199);
	Profile->Xp = 200;
	TestEqual(TEXT("200 XP = Level 2"), Profile->Level(), 2);
	TestEqual(TEXT("level 2 starts at 0"), Profile->XpInLevel(), 0);
	TestEqual(TEXT("requirement level 2"), Profile->XpForNextLevel(), 220);
	Profile->Xp = 420;
	TestEqual(TEXT("420 XP = Level 3"), Profile->Level(), 3);
	Profile->Xp = 116820;
	TestEqual(TEXT("116.820 XP = Level 100"), Profile->Level(), 100);
	TestEqual(TEXT("level 100 has no further goal"), Profile->XpForNextLevel(), 0);
	Profile->Xp = 999999;
	Profile->Clamp();
	TestEqual(TEXT("too much XP is clamped"), Profile->Xp, 116820);
	Profile->Xp = 0;
	Profile->AddXp(10);
	TestEqual(TEXT("AddXp adds up"), Profile->Xp, 10);
	Profile->AddXp(-100);
	TestEqual(TEXT("AddXp does not fall below 0"), Profile->Xp, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLGearTest, "Wattlands.Profile.Gear",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLGearTest::RunTest(const FString& Parameters)
{
	UWLProfile* Profile = NewObject<UWLProfile>();
	// fresh garage state; the CDO may already have loaded the saved ini
	Profile->OwnedGear = { TEXT("bike_standard"), TEXT("wheels_standard"), TEXT("kit_blau"),
		TEXT("helm_weiss"), TEXT("brille_schwarz"), TEXT("schuhe_weiss") };
	Profile->EquippedBike = TEXT("bike_standard");
	Profile->EquippedWheels = TEXT("wheels_standard");
	Profile->EquippedKit = TEXT("kit_blau");
	Profile->EquippedHelmet = TEXT("helm_weiss");
	Profile->EquippedGlasses = TEXT("brille_schwarz");
	Profile->EquippedShoes = TEXT("schuhe_weiss");
	Profile->WattPoints = 0;
	Profile->Clamp();
	TestEqual(TEXT("default frame and wheels weigh 8 kg"), Profile->BikeKg, 8.f);
	TestEqual(TEXT("default is aero-neutral"), Profile->Aero, 1.f);
	TestTrue(TEXT("default bike is owned"), Profile->Owns(TEXT("bike_standard")));
	TestTrue(TEXT("blue jersey is owned"), Profile->Owns(TEXT("kit_blau")));
	const FWLGearItem* Carbon = WLGear::Find(TEXT("bike_carbon"));
	TestTrue(TEXT("carbon road bike in the catalog"), Carbon != nullptr);
	if (!Carbon)
	{
		return false;
	}
	Profile->WattPoints = Carbon->Price - 1;
	Profile->Buy(*Carbon);
	TestFalse(TEXT("too expensive: not bought"), Profile->Owns(TEXT("bike_carbon")));
	TestEqual(TEXT("too expensive: points unchanged"), Profile->WattPoints, Carbon->Price - 1);
	TestEqual(TEXT("too expensive: weight unchanged"), Profile->BikeKg, 8.f);
	Profile->WattPoints = Carbon->Price;
	Profile->Buy(*Carbon);
	TestTrue(TEXT("bought"), Profile->Owns(TEXT("bike_carbon")));
	TestEqual(TEXT("points deducted"), Profile->WattPoints, 0);
	TestEqual(TEXT("carbon equipped"), Profile->EquippedBike, FString(TEXT("bike_carbon")));
	TestEqual(TEXT("weight: carbon frame plus default wheels"), Profile->BikeKg, Carbon->Kg + 3.f);
	TestEqual(TEXT("aero of the carbon frame"), Profile->Aero, Carbon->Aero);
	// wheels are a separate slot
	const FWLGearItem* Deep = WLGear::Find(TEXT("wheels_deep"));
	TestTrue(TEXT("deep-section wheels in the catalog"), Deep != nullptr);
	if (Deep)
	{
		Profile->WattPoints = Deep->Price;
		Profile->Buy(*Deep);
		TestEqual(TEXT("wheels equipped"), Profile->EquippedWheels, FString(TEXT("wheels_deep")));
		TestEqual(TEXT("weight with deep-section wheels"), Profile->BikeKg, Carbon->Kg + Deep->Kg);
		TestNearlyEqual(TEXT("aero from frame times wheels"), Profile->Aero, Carbon->Aero * Deep->Aero, 1e-4f);
	}
	Profile->Equip(TEXT("kit_rot"));
	TestEqual(TEXT("unbought items are not equipped"), Profile->EquippedKit, FString(TEXT("kit_blau")));
	Profile->Equip(TEXT("wheels_standard"));
	Profile->Equip(TEXT("bike_standard"));
	TestEqual(TEXT("back to the default bike"), Profile->BikeKg, 8.f);
	TestEqual(TEXT("default aero-neutral again"), Profile->Aero, 1.f);
	const FWLGearItem* Red = WLGear::Find(TEXT("kit_rot"));
	Profile->WattPoints = Red ? Red->Price : 0;
	if (Red)
	{
		Profile->Buy(*Red);
		TestTrue(TEXT("jersey color applied"), Profile->KitColor().Equals(Red->Color));
	}
	// helmet, glasses and shoes are separate slots and do not change the jersey
	const FWLGearItem* Helm = WLGear::Find(TEXT("helm_rot"));
	Profile->WattPoints = Helm ? Helm->Price : 0;
	if (Helm)
	{
		Profile->Buy(*Helm);
		TestEqual(TEXT("helmet equipped"), Profile->EquippedHelmet, FString(TEXT("helm_rot")));
		TestTrue(TEXT("helmet color applied"), Profile->EquippedColor(EWLGearSlot::Helmet).Equals(Helm->Color));
		TestEqual(TEXT("jersey stays"), Profile->EquippedKit, FString(TEXT("kit_rot")));
		TestTrue(TEXT("glasses keep default color"), Profile->EquippedColor(EWLGearSlot::Glasses).Equals(
			WLGear::Default(EWLGearSlot::Glasses).Color));
	}
	Profile->AddWattPoints(-9999);
	TestEqual(TEXT("points do not go negative"), Profile->WattPoints, 0);
	Profile->WattPoints = TNumericLimits<int32>::Max();
	Profile->AddWattPoints(1000);
	TestEqual(TEXT("points do not overflow"), Profile->WattPoints, TNumericLimits<int32>::Max());
	TestEqual(TEXT("0 W: 10 points per km"), UWLProfile::WattPointsForKm(1, 0.f, 200.f, 0.f), 10);
	TestEqual(TEXT("FTP: 30 points per km"), UWLProfile::WattPointsForKm(1, 200.f, 200.f, 0.f), 30);
	TestEqual(TEXT("double FTP: 50 per km"), UWLProfile::WattPointsForKm(1, 400.f, 200.f, 0.f), 50);
	TestEqual(TEXT("above that stays at 50"), UWLProfile::WattPointsForKm(1, 800.f, 200.f, 0.f), 50);
	TestEqual(TEXT("FTP 0 is treated as 1 W"), UWLProfile::WattPointsForKm(1, 100.f, 0.f, 0.f), 50);
	TestEqual(TEXT("elevation gain adds to it"), UWLProfile::WattPointsForKm(2, 200.f, 200.f, 12.6f), 73);
	// broken config: equipped without ownership and without default falls back
	Profile->OwnedGear = { TEXT("kit_rot") };
	Profile->EquippedBike = TEXT("bike_carbon");
	Profile->EquippedWheels = TEXT("bike_carbon"); // correct item, wrong slot
	Profile->EquippedKit = TEXT("kit_rot");
	Profile->EquippedHelmet = TEXT("kit_rot");     // jersey as helmet
	Profile->BikeKg = 6.9f;
	Profile->Clamp();
	TestTrue(TEXT("default bike comes back"), Profile->Owns(TEXT("bike_standard")));
	TestTrue(TEXT("blue jersey comes back"), Profile->Owns(TEXT("kit_blau")));
	TestEqual(TEXT("unowned bike is not ridden"), Profile->EquippedBike, FString(TEXT("bike_standard")));
	TestEqual(TEXT("default bike restores its weight"), Profile->BikeKg, 8.f);
	TestEqual(TEXT("owned jersey stays worn"), Profile->EquippedKit, FString(TEXT("kit_rot")));
	TestEqual(TEXT("wrong slot falls back to default wheels"), Profile->EquippedWheels, FString(TEXT("wheels_standard")));
	TestEqual(TEXT("wrong slot falls back to default helmet"), Profile->EquippedHelmet, FString(TEXT("helm_weiss")));
	Profile->EquippedBike = TEXT("kit_rot"); // owned, but not a bike
	Profile->Clamp();
	TestEqual(TEXT("jersey is not a bike"), Profile->EquippedBike, FString(TEXT("bike_standard")));
	// 20.1: every frame in the catalog names its own model stem under /Game/Bikes
	const TMap<FString, FString> Models = {
		{ TEXT("bike_standard"), TEXT("bike_steel") }, { TEXT("bike_alu"), TEXT("bike_alu") },
		{ TEXT("bike_carbon"), TEXT("bike_aeroad") }, { TEXT("bike_aero"), TEXT("bike_aeroad") },
		{ TEXT("bike_tt"), TEXT("bike_tt") }, { TEXT("bike_damen"), TEXT("bike_damen") },
		{ TEXT("bike_trekking"), TEXT("bike_trekking") }, { TEXT("bike_bmx"), TEXT("bike_bmx") } };
	for (const FWLGearItem& Item : WLGear::Catalog())
	{
		if (Item.Slot == EWLGearSlot::Frame)
		{
			const FString* Expected = Models.Find(Item.Id);
			TestTrue(FString::Printf(TEXT("%s has an expected bike model"), Item.Id), Expected != nullptr);
			if (Expected)
			{
				TestEqual(Item.Id, WLGear::BikeModel(Item.Id), *Expected);
			}
		}
	}
	TestEqual(TEXT("unknown frame falls back to the Aeroad"), WLGear::BikeModel(TEXT("bike_unknown")), FString(TEXT("bike_aeroad")));
	// 20.2: bots pick frame and wheels from the catalog by name, always the same ones for the same name
	for (const TCHAR* Name : { TEXT("Pacer 2.0 W/kg"), TEXT("Gruppenleiter"), TEXT("Rennfahrer 3"), TEXT("Mitfahrer 2") })
	{
		const FWLGearItem* Frame = WLGear::Find(WLGear::BotItem(Name, EWLGearSlot::Frame));
		const FWLGearItem* Wheels = WLGear::Find(WLGear::BotItem(Name, EWLGearSlot::Wheels));
		TestTrue(FString::Printf(TEXT("%s rides a catalog frame"), Name), Frame && Frame->Slot == EWLGearSlot::Frame);
		TestTrue(FString::Printf(TEXT("%s rides catalog wheels"), Name), Wheels && Wheels->Slot == EWLGearSlot::Wheels);
	}
	// the mapping is fixed, not just stable: bot "Rennfahrer 3" rides the aero frame
	TestEqual(TEXT("Rennfahrer 3 rides the aero frame"), WLGear::BotItem(TEXT("Rennfahrer 3"), EWLGearSlot::Frame), FString(TEXT("bike_aero")));
	TSet<FString> BotFrames;
	for (int32 Index = 0; Index < 8; ++Index)
	{
		BotFrames.Add(WLGear::BotItem(FString::Printf(TEXT("Rennfahrer %d"), Index + 1), EWLGearSlot::Frame));
	}
	TestTrue(TEXT("a race field rides mixed frames"), BotFrames.Num() > 1);
	// 20.3: at least eight jersey designs, plain and patterned, sold in the garage and worn by the bots
	TArray<FString> Kits;
	int32 Plain = 0;
	int32 Patterned = 0;
	for (const FWLGearItem& Item : WLGear::Catalog())
	{
		if (Item.Slot == EWLGearSlot::Jersey)
		{
			Kits.Add(Item.Id);
			(Item.Dots > 0.f ? Patterned : Plain)++;
			TestTrue(FString::Printf(TEXT("%s has a usable dot grid"), Item.Id),
				Item.Spacing > 0.f && Item.Radius > 0.f && Item.Radius <= 0.5f);
		}
	}
	TestTrue(TEXT("at least eight jersey designs"), Kits.Num() >= 8);
	const TSet<FString> UniqueKits(Kits);
	TestEqual(TEXT("every jersey design has its own id"), UniqueKits.Num(), Kits.Num());
	TestTrue(TEXT("plain and patterned jerseys"), Plain > 0 && Patterned > 0);
	TestTrue(TEXT("the group leader's yellow jersey is in the catalog"), UniqueKits.Contains(TEXT("kit_gelb")));
	TSet<FString> BotKits;
	for (int32 Index = 0; Index < 8; ++Index)
	{
		BotKits.Add(WLGear::BotItem(FString::Printf(TEXT("Rennfahrer %d"), Index + 1), EWLGearSlot::Jersey));
	}
	TestTrue(TEXT("a race field wears mixed jerseys"), BotKits.Num() > 1);
	// the mapping is fixed, not just stable: Rennfahrer 3 wears the black jersey
	TestEqual(TEXT("Rennfahrer 3 wears the black jersey"), WLGear::BotItem(TEXT("Rennfahrer 3"), EWLGearSlot::Jersey), FString(TEXT("kit_schwarz")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPowerUpTest, "Wattlands.PowerUp.Catalog",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPowerUpTest::RunTest(const FString& Parameters)
{
	const TArray<float>& Fractions = WLPowerUp::GateFractions();
	TestEqual(TEXT("four arches per lap"), Fractions.Num(), 4);
	bool bSorted = true;
	for (int32 i = 0; i < Fractions.Num(); ++i)
	{
		bSorted &= Fractions[i] > 0.f && Fractions[i] < 1.f && (i == 0 || Fractions[i] > Fractions[i - 1]);
	}
	TestTrue(TEXT("fractions increasing between 0 and 1"), bSorted);
	for (int32 i = 0; i < Fractions.Num(); ++i)
	{
		TestTrue(TEXT("arch gives a power-up"), WLPowerUp::ForGate(i) != EWLPowerUp::None);
		TestTrue(TEXT("power-up has a name"), FCString::Strlen(WLPowerUp::Name(WLPowerUp::ForGate(i))) > 0);
		TestTrue(TEXT("power-up lasts a while"), WLPowerUp::Duration(WLPowerUp::ForGate(i)) > 0.f);
	}
	// fixed order so the arches are predictable
	TestTrue(TEXT("arch 1 = feather"), WLPowerUp::ForGate(0) == EWLPowerUp::Feather);
	TestTrue(TEXT("arch 2 = aero helmet"), WLPowerUp::ForGate(1) == EWLPowerUp::Aero);
	TestTrue(TEXT("arch 3 = draft boost"), WLPowerUp::ForGate(2) == EWLPowerUp::Draft);
	TestTrue(TEXT("arch 4 = invisibility"), WLPowerUp::ForGate(3) == EWLPowerUp::Invisible);
	TestTrue(TEXT("no arch beyond the list"), WLPowerUp::ForGate(Fractions.Num()) == EWLPowerUp::None);
	TestTrue(TEXT("negative arch"), WLPowerUp::ForGate(-1) == EWLPowerUp::None);

	float Mass = 80.f, CdA = 0.35f;
	WLPowerUp::Apply(EWLPowerUp::None, Mass, CdA);
	TestEqual(TEXT("unchanged without power-up"), CdA, 0.35f);
	WLPowerUp::Apply(EWLPowerUp::Feather, Mass, CdA);
	TestNearlyEqual(TEXT("feather makes lighter"), Mass, 64.f, 0.01f);
	TestEqual(TEXT("feather does not change air drag"), CdA, 0.35f);
	Mass = 80.f;
	WLPowerUp::Apply(EWLPowerUp::Aero, Mass, CdA);
	TestNearlyEqual(TEXT("aero helmet lowers CdA by a quarter"), CdA, 0.2625f, 0.001f);
	TestEqual(TEXT("aero does not change mass"), Mass, 80.f);
	CdA = 0.35f;
	WLPowerUp::Apply(EWLPowerUp::Draft, Mass, CdA);
	TestNearlyEqual(TEXT("draft lowers CdA by 40 %"), CdA, 0.21f, 0.001f);
	CdA = 0.35f;
	WLPowerUp::Apply(EWLPowerUp::Invisible, Mass, CdA);
	TestEqual(TEXT("invisibility does not change the physics"), CdA, 0.35f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBadgesTest, "Wattlands.Profile.Badges",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBadgesTest::RunTest(const FString& Parameters)
{
	const TArray<FWLBadge>& Catalog = WLBadges::Catalog();
	TestTrue(TEXT("at least three badge types"), Catalog.Num() >= 3);
	bool bUnique = true;
	for (int32 i = 0; i < Catalog.Num(); ++i)
	{
		bUnique &= FCString::Strlen(Catalog[i].Id) > 0 && FCString::Strlen(Catalog[i].Name) > 0
			&& WLBadges::Find(Catalog[i].Id) == &Catalog[i];
		for (int32 j = 0; j < i; ++j)
		{
			bUnique &= FString(Catalog[i].Id) != Catalog[j].Id;
		}
	}
	TestTrue(TEXT("IDs and names unique, Find returns the entry"), bUnique);
	TestTrue(TEXT("unknown badge"), WLBadges::Find(TEXT("gibtsnicht")) == nullptr);
	TestEqual(TEXT("route ID"), WLBadges::RouteId(TEXT("Jungle/Runde")), FString(TEXT("route:Jungle/Runde")));
	TestTrue(TEXT("route ID recognized"), WLBadges::IsRoute(TEXT("route:Jungle/Runde")));
	TestFalse(TEXT("route ID without route"), WLBadges::IsRoute(TEXT("route:Jungle")));
	TestFalse(TEXT("route ID without map part"), WLBadges::IsRoute(TEXT("route:/Runde")));
	TestFalse(TEXT("route ID without route part"), WLBadges::IsRoute(TEXT("route:Jungle/")));
	TestFalse(TEXT("no route badge"), WLBadges::IsRoute(TEXT("gibtsnicht")));

	const FWLBadge* Km100 = WLBadges::Find(TEXT("km100"));
	const FWLBadge* Km1000 = WLBadges::Find(TEXT("km1000"));
	const FWLBadge* Kom1 = WLBadges::Find(TEXT("kom1"));
	const FWLBadge* Kom10 = WLBadges::Find(TEXT("kom10"));
	const FWLBadge* Routen = WLBadges::Find(TEXT("routen"));
	TestTrue(TEXT("badges for 100 km, 1000 km, KOM, ten KOMs, routes present"),
		Km100 && Km1000 && Kom1 && Kom10 && Routen);
	if (!Km100 || !Km1000 || !Kom1 || !Kom10 || !Routen)
	{
		return false;
	}
	TestFalse(TEXT("99 km is not enough"), WLBadges::Met(*Km100, 99, 0, 0, 0));
	TestTrue(TEXT("100 km is enough"), WLBadges::Met(*Km100, 100, 0, 0, 0));
	TestFalse(TEXT("999 km is not enough"), WLBadges::Met(*Km1000, 999, 0, 0, 0));
	TestTrue(TEXT("1000 km is enough"), WLBadges::Met(*Km1000, 1000, 0, 0, 0));
	TestFalse(TEXT("without KOM"), WLBadges::Met(*Kom1, 0, 0, 0, 0));
	TestTrue(TEXT("first KOM"), WLBadges::Met(*Kom1, 0, 1, 0, 0));
	TestFalse(TEXT("nine KOMs are not enough"), WLBadges::Met(*Kom10, 0, 9, 0, 0));
	TestTrue(TEXT("ten KOMs"), WLBadges::Met(*Kom10, 0, 10, 0, 0));
	TestFalse(TEXT("2 of 3 routes are not enough"), WLBadges::Met(*Routen, 0, 0, 2, 3));
	TestTrue(TEXT("all routes"), WLBadges::Met(*Routen, 0, 0, 3, 3));
	TestFalse(TEXT("no routes"), WLBadges::Met(*Routen, 0, 0, 0, 0));

	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->Badges.Reset();
	Profile->RidesDone.Reset();
	TestFalse(TEXT("none at the start"), Profile->HasBadge(TEXT("km100")));
	TestTrue(TEXT("newly awarded"), Profile->AwardBadge(TEXT("km100")));
	TestFalse(TEXT("not a second time"), Profile->AwardBadge(TEXT("km100")));
	TestFalse(TEXT("unknown ID is not awarded"), Profile->AwardBadge(TEXT("gibtsnicht")));
	TestEqual(TEXT("one of five"), Profile->BadgeCount(), 1);
	TestFalse(TEXT("route not ridden yet"), Profile->HasRide(TEXT("Jungle/Runde")));
	TestTrue(TEXT("route remembered"), Profile->MarkRide(TEXT("Jungle/Runde")));
	TestFalse(TEXT("route not twice"), Profile->MarkRide(TEXT("Jungle/Runde")));
	TestEqual(TEXT("route stored only once"), Profile->RidesDone.Num(), 1);
	TestTrue(TEXT("route ridden"), Profile->HasRide(TEXT("Jungle/Runde")));
	TestTrue(TEXT("route badge new"), Profile->AwardBadge(WLBadges::RouteId(TEXT("Jungle/Runde"))));
	TestFalse(TEXT("route badge not twice"), Profile->AwardBadge(WLBadges::RouteId(TEXT("Jungle/Runde"))));
	TestFalse(TEXT("route ID without route is not awarded"), Profile->AwardBadge(TEXT("route:")));
	TestFalse(TEXT("route ID without map part is not awarded"), Profile->AwardBadge(TEXT("route:/Runde")));
	TestEqual(TEXT("badge plus route"), Profile->BadgeCount(), 2);
	Profile->TotalKm = -5;
	Profile->Koms = -2;
	Profile->Badges.Add(TEXT("quatsch"));
	Profile->Badges.Add(TEXT("route:quatsch"));
	Profile->Badges.Add(WLBadges::RouteId(TEXT("Jungle/Runde"))); // duplicate collapses
	Profile->Clamp();
	TestEqual(TEXT("kilometers not negative"), Profile->TotalKm, 0);
	TestEqual(TEXT("KOMs not negative"), Profile->Koms, 0);
	TestEqual(TEXT("unknown badges do not count"), Profile->BadgeCount(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPowerCurveTest, "Wattlands.Physics.PowerCurve",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPowerCurveTest::RunTest(const FString& Parameters)
{
	WLPhysics::FPowerCurve Curve;
	TestTrue(TEXT("window still empty"), Curve.Best(5) < 0.f);
	TestFalse(TEXT("duration 0 does not count"), Curve.Add(0.f, 100.f));
	WLPhysics::FPowerCurve Half;
	TestFalse(TEXT("half a second is not enough"), Half.Add(0.5f, 100.f));
	TestFalse(TEXT("0.9 s is not enough"), Half.Add(0.4f, 100.f));
	TestTrue(TEXT("1.9 s yields one value"), Half.Add(1.f, 100.f));
	TestEqual(TEXT("one one-second sample"), Half.Samples.Num(), 1);
	// 10 s at 100 W, then 1 s at 400 W
	for (int32 i = 0; i < 10; ++i)
	{
		Curve.Add(1.f, 100.f);
	}
	TestEqual(TEXT("ten one-second values"), Curve.Samples.Num(), 10);
	TestEqual(TEXT("5 s constant 100 W"), Curve.Best(5), 100.f, 0.01f);
	TestTrue(TEXT("one full second"), Curve.Add(1.f, 400.f));
	TestNearlyEqual(TEXT("5 s with sprint at the end"), Curve.Best(5), 160.f, 0.01f);
	TestNearlyEqual(TEXT("11 s: ten seconds 100 W plus 400 W"), Curve.Best(11), 1400.f / 11.f, 0.01f);
	TestTrue(TEXT("20 min not full yet"), Curve.Best(1200) < 0.f);
	TestEqual(TEXT("four windows"), WLPhysics::FPowerCurve::Windows().Num(), 4);
	TestEqual(TEXT("name 5 s"), WLPhysics::FPowerCurve::WindowName(5), FString(TEXT("5 s")));
	TestEqual(TEXT("name 1 min"), WLPhysics::FPowerCurve::WindowName(60), FString(TEXT("1 min")));
	TestEqual(TEXT("name 20 min"), WLPhysics::FPowerCurve::WindowName(1200), FString(TEXT("20 min")));
	// A frame longer than one second is averaged into a one-second value (ponytail: leftover time is dropped)
	WLPhysics::FPowerCurve LongFrame;
	TestTrue(TEXT("1.5 s yields one value"), LongFrame.Add(1.5f, 200.f));
	TestEqual(TEXT("long frames yield one value"), LongFrame.Samples.Num(), 1);
	TestEqual(TEXT("long frames count as 200 W"), LongFrame.Best(1), 200.f, 0.01f);
	// NaN must not poison the curve
	WLPhysics::FPowerCurve Poison;
	Poison.Add(1.f, FMath::Sqrt(-1.f));
	Poison.Add(1.f, 100.f);
	TestEqual(TEXT("NaN counts as 0 W"), Poison.Best(2), 50.f, 0.01f);
	// average since clearing, for the 20-minute test
	WLPhysics::FPowerCurve Avg;
	TestEqual(TEXT("empty curve has no average"), Avg.Average(), 0.f);
	Avg.Add(1.f, 100.f);
	Avg.Add(1.f, 300.f);
	TestEqual(TEXT("average of the one-second values"), Avg.Average(), 200.f, 0.01f);
	// The curve remembers the whole ride: the best 20 min must not be only the last window
	for (int32 i = 0; i < 1300; ++i)
	{
		Curve.Add(1.f, 100.f);
	}
	TestEqual(TEXT("all seconds are kept"), Curve.Samples.Num(), 1311);
	WLPhysics::FPowerCurve Hour;
	for (int32 i = 0; i < 1200; ++i)
	{
		Hour.Add(1.f, 200.f);
	}
	for (int32 i = 0; i < 600; ++i)
	{
		Hour.Add(1.f, 0.f);
	}
	TestNearlyEqual(TEXT("best 20 min from the whole ride"), Hour.Best(1200), 200.f, 0.01f);
	TestNearlyEqual(TEXT("average of the whole ride"), Hour.Average(), 200.f * 1200.f / 1800.f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPowerAverageTest, "Wattlands.Physics.PowerAverage",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPowerAverageTest::RunTest(const FString& Parameters)
{
	WLPhysics::FPowerAverage Average;
	TestEqual(TEXT("empty = 0"), Average.Get(), 0.f);
	for (int32 i = 0; i < 60; ++i)
	{
		Average.Add(0.05f, 100.f); // 3 s at 100 W
	}
	TestEqual(TEXT("constant"), Average.Get(), 100.f, 0.01f);
	for (int32 i = 0; i < 30; ++i)
	{
		Average.Add(0.05f, 400.f); // 1.5 s at 400 W
	}
	TestEqual(TEXT("half 100, half 400"), Average.Get(), 250.f, 1.f);
	Average.Add(3.f, 200.f); // a long frame displaces everything before it
	TestEqual(TEXT("long frame"), Average.Get(), 200.f, 0.01f);
	Average.Add(0.f, 9999.f);
	TestEqual(TEXT("duration 0 does not count"), Average.Get(), 200.f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLOncomingStepTest, "Wattlands.Physics.OncomingStep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLOncomingStepTest::RunTest(const FString& Parameters)
{
	// 75.1: an oncoming rider counts its lap distance down and wraps at the start of the lap
	constexpr float Lap = 5164000.f;
	TestEqual(TEXT("back by the step"), WLPhysics::OncomingStepCm(100000.f, 800.f, Lap), 99200.f, 0.5f);
	TestEqual(TEXT("wraps at the lap start"), WLPhysics::OncomingStepCm(400.f, 800.f, Lap), 5163600.f, 1.f);
	TestEqual(TEXT("wraps back from before the start"), WLPhysics::OncomingStepCm(100.f, 800.f, Lap), 5163300.f, 1.f);
	TestEqual(TEXT("a step of a whole lap stays in place"), WLPhysics::OncomingStepCm(1234.f, Lap, Lap), 1234.f, 1.f);
	TestEqual(TEXT("a step past a whole lap still lands"), WLPhysics::OncomingStepCm(400.f, Lap + 800.f, Lap),
		5163600.f, 1.f);
	TestEqual(TEXT("several laps back still land"), WLPhysics::OncomingStepCm(100.f, 3.f * Lap + 800.f, Lap),
		5163300.f, 1.f);
	TestEqual(TEXT("without a lap nothing moves"), WLPhysics::OncomingStepCm(400.f, 800.f, 0.f), 400.f);
	// A step that overflows to infinite must not move the rider to an undefined spot
	const float Broken = std::numeric_limits<float>::infinity();
	TestEqual(TEXT("a broken step keeps the spot"), WLPhysics::OncomingStepCm(400.f, Broken, Lap), 400.f);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPhysicsSteerTest, "Wattlands.Physics.Steer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPhysicsSteerTest::RunTest(const FString& Parameters)
{
	// 86.1: steering by hand in the road frame
	const float Dt = 1.f / 60.f;
	const auto Ride = [Dt](FSteerState& State, float Speed, float Input, float Curvature, float Half, float Seconds,
		bool bStopAtKerb, FSteerResult& Last)
	{
		float Ds = 0.f;
		for (float T = 0.f; T < Seconds; T += Dt)
		{
			Last = SteerStep(State, Speed, Input, Curvature, Half, Dt);
			Ds += Last.DsM;
			if (bStopAtKerb && Last.bKerb)
			{
				break;
			}
		}
		return Ds;
	};
	FSteerResult Last;

	// Straight road, no input: 10 s at 10 m/s go 100 m ahead and stay in the lane
	FSteerState Straight;
	TestNearlyEqual(TEXT("straight ahead"), Ride(Straight, 10.f, 0.f, 0.f, 3.f, 10.f, false, Last), 100.f, 0.5f);
	TestNearlyEqual(TEXT("lane kept"), Straight.LaneM, 0.f, 1e-4f);
	TestNearlyEqual(TEXT("heading kept"), Straight.HeadingDeg, 0.f, 1e-4f);

	// A right bend with R = 50 m and no input: the bike runs on straight, drifts to the outer (left) edge after
	// about sqrt(2 · 50 · 3) = 17 m and bounces off there
	FSteerState Bend;
	const float ToKerb = Ride(Bend, 10.f, 0.f, 1.f / 50.f, 3.f, 5.f, true, Last);
	TestTrue(FString::Printf(TEXT("kerb after about 17 m (%.1f)"), ToKerb), ToKerb > 15.f && ToKerb < 20.f);
	TestTrue(TEXT("hit the outer edge"), Last.bKerb && Bend.LaneM == -3.f);
	TestTrue(TEXT("heading parallel after the hit"), Bend.HeadingDeg == 0.f);
	TestTrue(TEXT("kerb costs speed"), Last.SpeedFactor < 1.f && Last.SpeedFactor > 0.6f);

	// The mirror image: a left bend sends the bike to the right edge after the same distance
	FSteerState LeftBend;
	const float ToRightKerb = Ride(LeftBend, 10.f, 0.f, -1.f / 50.f, 3.f, 5.f, true, Last);
	TestNearlyEqual(TEXT("left bend mirrors the right one"), ToRightKerb, ToKerb, 0.2f);
	TestTrue(TEXT("hit the right edge"), Last.bKerb && LeftBend.LaneM == 3.f);

	// On the inner lane of a right bend (d = +2 m, R = 50 m) the edge passes faster: 1 / (1 - 2/50) = 1.042
	FSteerState Inner{ 0.f, 2.f, 0.f };
	TestNearlyEqual(TEXT("inner lane gains"), SteerStep(Inner, 10.f, SteerMinRadiusM / 50.f, 1.f / 50.f, 3.f, 0.01f).DsM, 0.1f / 0.96f, 0.002f);

	// Pushing into the kerb for seconds: the bike scrapes along, stays on the road and only slows down
	FSteerState Scrape{ 0.f, 2.9f, 0.f };
	float Speed = 6.f;
	bool bInside = true;
	for (float T = 0.f; T < 3.f; T += Dt)
	{
		const FSteerResult R = SteerStep(Scrape, Speed, 1.f, 0.f, 3.f, Dt);
		Speed *= R.SpeedFactor;
		bInside &= FMath::Abs(Scrape.LaneM) <= 3.f && FMath::IsFinite(Scrape.HeadingDeg);
	}
	TestTrue(FString::Printf(TEXT("scraping slows down, stays inside (%.2f m/s)"), Speed), bInside && Speed < 6.f && Speed > 0.f);

	// A rider who steers with the bend and corrects lane and heading stays in the lane for 60 m of it; the
	// bar's lag alone would let the bike drift, as a real one does
	FSteerState Follow;
	bool bAnyKerb = false;
	float MaxLane = 0.f;
	for (float T = 0.f; T < 6.f; T += Dt)
	{
		const float Input = SteerMinRadiusM / 50.f - 0.3f * Follow.LaneM - FMath::DegreesToRadians(Follow.HeadingDeg);
		bAnyKerb |= SteerStep(Follow, 10.f, Input, 1.f / 50.f, 3.f, Dt).bKerb;
		MaxLane = FMath::Max(MaxLane, FMath::Abs(Follow.LaneM));
	}
	TestTrue(FString::Printf(TEXT("held through the bend (at most %.2f m off)"), MaxLane), MaxLane < 0.5f && !bAnyKerb);

	// Full lock to the right at 3 m/s on a wide square: half a circle with R = 3 m turns the bike round and puts
	// it about 2 R = 6 m to the right; from then on it rides along the road backwards
	FSteerState Turn;
	float Lane180 = 0.f;
	for (float T = 0.f; T < 6.f && FMath::Abs(Turn.HeadingDeg) < 179.f; T += Dt)
	{
		Last = SteerStep(Turn, 3.f, 1.f, 0.f, 20.f, Dt);
		Lane180 = Turn.LaneM;
	}
	TestTrue(FString::Printf(TEXT("turned round (%.1f°)"), Turn.HeadingDeg), FMath::Abs(Turn.HeadingDeg) >= 179.f);
	TestTrue(FString::Printf(TEXT("U-turn about 6 m wide (%.2f)"), Lane180), Lane180 > 5.5f && Lane180 < 7.5f);
	TestTrue(TEXT("backwards along the edge"), Last.DsM < 0.f);

	// Grip: at 15 m/s full lock gives no more than 4.5 / 15² = 0.02 1/m, the bike runs wide
	FSteerState Fast;
	Ride(Fast, 15.f, 1.f, 0.f, 50.f, 1.f, false, Last);
	TestTrue(FString::Printf(TEXT("grip limits the curvature (%.4f)"), Fast.Curvature1pm), Fast.Curvature1pm <= 0.02f + 1e-5f && Fast.Curvature1pm > 0.019f);

	// Kerb head-on at 30° right, and riding backwards into the left edge: both end parallel, inside the road
	FSteerState Hit{ 30.f, 2.95f, 0.f };
	FSteerResult HitResult = SteerStep(Hit, 10.f, 0.f, 0.f, 3.f, 0.1f);
	TestTrue(TEXT("kerb hit"), HitResult.bKerb && Hit.LaneM == 3.f && Hit.HeadingDeg == 0.f);
	TestTrue(FString::Printf(TEXT("loss about 0.4 · sin 30° (%.2f)"), HitResult.SpeedFactor), FMath::IsNearlyEqual(HitResult.SpeedFactor, 0.8f, 0.01f));
	FSteerState Back{ -150.f, -2.95f, 0.f };
	HitResult = SteerStep(Back, 10.f, 0.f, 0.f, 3.f, 0.1f);
	TestTrue(TEXT("backwards kerb"), HitResult.bKerb && Back.LaneM == -3.f && FMath::Abs(Back.HeadingDeg) == 180.f);
	// Pointing away from the edge it is no hit
	FSteerState Away{ -30.f, 3.f, 0.f };
	TestFalse(TEXT("leaving the edge is free"), SteerStep(Away, 10.f, 0.f, 0.f, 3.f, 0.1f).bKerb);

	// Backwards: heading 180 goes 5 m back in a second at 5 m/s
	FSteerState Reverse{ 180.f, 0.f, 0.f };
	TestNearlyEqual(TEXT("backwards"), SteerStep(Reverse, 5.f, 0.f, 0.f, 3.f, 1.f).DsM, -5.f, 0.01f);

	// Standing still: the bar still turns the bike (pushing it), but it does not move
	FSteerState Stand;
	Ride(Stand, 0.f, 1.f, 0.f, 3.f, 1.f, false, Last);
	TestTrue(TEXT("turns on the spot"), Stand.HeadingDeg > 5.f && Stand.LaneM == 0.f && Last.DsM == 0.f);

	// One long frame equals many short ones (substeps)
	FSteerState Long, Short;
	const float LongDs = SteerStep(Long, 8.f, 0.5f, 0.01f, 3.f, 0.5f).DsM;
	const float ShortDs = Ride(Short, 8.f, 0.5f, 0.01f, 3.f, 0.5f - Dt / 2, false, Last);
	TestNearlyEqual(TEXT("long frame like short ones"), LongDs, ShortDs, 0.1f);
	TestNearlyEqual(TEXT("same heading"), Long.HeadingDeg, Short.HeadingDeg, 1.f);

	// 86.3: the test-run autopilot holds the right lane through a bend, turns round on a wide road and then
	// holds the right lane of the other direction (lane −2 m)
	FSteerState Pilot;
	bool bPilotKerb = false;
	for (float T = 0.f; T < 8.f; T += Dt)
	{
		bPilotKerb |= SteerStep(Pilot, 8.f, SteerAutopilot(Pilot, 1.f / 60.f, 0.f, 3.f), 1.f / 60.f, 3.f, Dt).bKerb;
	}
	TestTrue(FString::Printf(TEXT("autopilot keeps right in the bend (%.2f m)"), Pilot.LaneM), !bPilotKerb && FMath::IsNearlyEqual(Pilot.LaneM, 2.f, 0.3f));
	// on the 6 m road of the game, from the right lane: 6 m is just the turning circle, so the turn may brush
	// the far edge once, not more
	FSteerState Round{ 0.f, 2.f, 0.f };
	int32 RoundKerbs = 0;
	bool bWasKerb = false;
	for (float T = 0.f; T < 15.f; T += Dt)
	{
		const bool bKerb = SteerStep(Round, 3.f, SteerAutopilot(Round, 0.f, 180.f, 3.f), 0.f, 3.f, Dt).bKerb;
		RoundKerbs += bKerb && !bWasKerb;
		bWasKerb = bKerb;
	}
	TestTrue(FString::Printf(TEXT("U-turn brushes the kerb at most once (%d)"), RoundKerbs), RoundKerbs <= 1);
	// 94.10: on the 14 m boulevard of the City the demo clip turns twice, the second back again, and draws a
	// figure eight without touching a kerb (the start of each turn sits a turning circle inside the road)
	FSteerState Eight{ 0.f, 2.f, 0.f };
	int32 EightKerbs = 0;
	float LowLane = 0.f;
	float HighLane = 0.f;
	float FirstKerbT = -1.f;
	bWasKerb = false;
	for (float T = 0.f; T < 20.f; T += Dt)
	{
		const float TurnTo = T < 4.f || T >= 11.f ? 0.f : 180.f;
		// 6 m each side: what MaxLaneOffsetM() gives the City's 14 m road
		const bool bKerb = SteerStep(Eight, 3.06f, SteerAutopilot(Eight, 0.f, TurnTo, 6.f), 0.f, 6.f, Dt).bKerb;
		if (bKerb && !bWasKerb && FirstKerbT < 0.f)
		{
			FirstKerbT = T;
		}
		EightKerbs += bKerb && !bWasKerb;
		bWasKerb = bKerb;
		LowLane = FMath::Min(LowLane, Eight.LaneM);
		HighLane = FMath::Max(HighLane, Eight.LaneM);
	}
	TestTrue(FString::Printf(TEXT("figure eight keeps off both kerbs (%d, %.1f to %.1f m, first at %.1f s)"),
		EightKerbs, LowLane, HighLane, FirstKerbT),
		EightKerbs == 0 && LowLane > -5.8f && HighLane < 5.8f);
	TestTrue(FString::Printf(TEXT("figure eight ends facing the road (%.0f°)"), Eight.HeadingDeg),
		FMath::Abs(FMath::UnwindDegrees(Eight.HeadingDeg)) < 25.f);
	TestTrue(FString::Printf(TEXT("autopilot turned round (%.0f°, %.2f m)"), Round.HeadingDeg, Round.LaneM),
		FMath::Abs(Round.HeadingDeg) > 170.f && FMath::IsNearlyEqual(Round.LaneM, -2.f, 0.3f));

	// Broken numbers change nothing
	FSteerState Broken{ 10.f, 1.f, 0.f };
	const FSteerResult None = SteerStep(Broken, NAN, 1.f, 0.f, 3.f, Dt);
	TestTrue(TEXT("NaN speed"), None.DsM == 0.f && !None.bKerb && Broken.HeadingDeg == 10.f && Broken.LaneM == 1.f);
	TestEqual(TEXT("no time"), SteerStep(Broken, 5.f, 1.f, 0.f, 3.f, 0.f).DsM, 0.f);
	TestEqual(TEXT("no grip value"), SteerStep(Broken, 5.f, 1.f, 0.f, 3.f, Dt, 0.f).DsM, 0.f);
	// A long hitch rides at most a second
	FSteerState Hitch;
	TestNearlyEqual(TEXT("hitch capped"), SteerStep(Hitch, 10.f, 0.f, 0.f, 3.f, 1e9f).DsM, 10.f, 0.01f);
	return true;
}

#endif
