#include "WLStation.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStationTaperTest, "Wattlands.Station.Taper",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStationTaperTest::RunTest(const FString& Parameters)
{
	using namespace WLStation;
	TestEqual(TEXT("bridge"), DeckWidthM(0.f, 2.5f, 30.f, 30.f), 2.5f);
	TestEqual(TEXT("half way"), DeckWidthM(15.f, 2.5f, 30.f, 30.f), 16.25f);
	TestEqual(TEXT("full deck"), DeckWidthM(30.f, 2.5f, 30.f, 30.f), 30.f);
	TestEqual(TEXT("and further"), DeckWidthM(500.f, 2.5f, 30.f, 30.f), 30.f);
	// The pieces along the edge share their end points, so their widths may not jump
	float Before = DeckWidthM(0.f, 2.5f, 30.f, 30.f);
	for (int32 i = 1; i <= 48; ++i)
	{
		const float Width = DeckWidthM(i * 0.625f, 2.5f, 30.f, 30.f);
		TestTrue(TEXT("grows, by less than 60 cm a piece"), Width > Before && Width - Before < 0.6f);
		Before = Width;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStationPlacesTest, "Wattlands.Station.Places",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStationPlacesTest::RunTest(const FString& Parameters)
{
	using namespace WLStation;
	// The wide spans of the lap as the log prints them ('WL station wide deck')
	const TArray<FVector2D> Spans { FVector2D(2215.0, 2825.0), FVector2D(5072.0, 6421.0), FVector2D(8704.0, 9791.0) };
	auto Clear = [&](const TCHAR* What, float Share, float KeepM, bool bOuterDeck)
	{
		const float D = SpanDistance(Share, Spans);
		const bool bInside = Spans.ContainsByPredicate([&](const FVector2D& S) { return D >= S.X + KeepM && D <= S.Y - KeepM; });
		TestTrue(FString::Printf(TEXT("%s at %.2f (%.0f m) stands clear of the tapers"), What, Share, D), bInside);
		if (bOuterDeck)
		{
			for (const float Off : { -KeepM, 0.f, KeepM })
			{
				TestFalse(FString::Printf(TEXT("%s at %.2f stands on glass"), What, Share), OnGlassDeck(Share + Off / 3046.f));
			}
		}
	};
	for (const float Share : ReactorShares)
	{
		Clear(TEXT("reactor"), Share, 8.f, true);
	}
	for (const float Share : LorryShares)
	{
		Clear(TEXT("lorry"), Share, 8.f, false);
	}
	for (const float Share : OutpostShares)
	{
		Clear(TEXT("outpost"), Share, 14.f, true);
	}
	Clear(TEXT("hangar"), HangarShare, 23.f, false);
	Clear(TEXT("freighter"), FreighterShare, 80.f, true);
	TestEqual(TEXT("start of the first span"), SpanDistance(0.f, Spans), 2215.f);
	TestEqual(TEXT("end of the last span"), SpanDistance(1.f, Spans), 9791.f);
	TestEqual(TEXT("over the gap between two spans"), FMath::RoundToInt(SpanDistance(620.f / 3046.f, Spans)), 5082);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStationClearanceTest, "Wattlands.Station.Clearance",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStationClearanceTest::RunTest(const FString& Parameters)
{
	using namespace WLStation;
	// 400 m out along X and 400 m back the same way 17 m higher, as the passes of a dive cross
	TArray<FVector> Lap;
	for (int32 i = 0; i < 80; ++i)
	{
		Lap.Emplace(i * 500.0, 0.0, 0.0);
	}
	for (int32 i = 0; i < 80; ++i)
	{
		Lap.Emplace((79 - i) * 500.0, 0.0, 1700.0);
	}
	TestFalse(TEXT("a ring does not fit between passes 17 m apart"), IsClear(Lap, 500.f, Lap[20], 10000.f, 15000.f, 2200.f, 3000.f));
	TestTrue(TEXT("the tube does"), IsClear(Lap, 500.f, Lap[20], 10000.f, 15000.f, 2200.f, 1600.f));
	TestTrue(TEXT("beside them there is room"), IsClear(Lap, 500.f, FVector(10000.0, 2500.0, 0.0), 0.f, 0.f, 2200.f, 3000.f));
	TestFalse(TEXT("not on the road itself"), IsClear(Lap, 500.f, FVector(10000.0, 700.0, 0.0), 0.f, 0.f, 780.f, 600.f));
	// The lap is closed: sample 0 and the last one are neighbours
	TestTrue(TEXT("own road across the start line"), IsClear(Lap, 500.f, Lap[0], 0.f, 15000.f, 2200.f, 3000.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStationDriftTest, "Wattlands.Station.Drift",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStationDriftTest::RunTest(const FString& Parameters)
{
	using namespace WLStation;
	const FVector Nobody(1e7, 0.0, 0.0);
	float Pushed = 0.f, Jump = 0.f;
	for (int32 Seed = 0; Seed < 72; ++Seed)
	{
		const FVector Home(0.0, (Seed % 2 ? -1.0 : 1.0) * (850.0 + 10.0 * Seed), 50.0 + 7.0 * Seed);
		FVector Before = DriftPose(Seed, 0.f, Home, FVector(-3000.0, 0.0, 0.0)).Offset;
		for (int32 Step = 0; Step < 600; ++Step)
		{
			const float Time = Step / 60.f;
			const FVector Calm = DriftPose(Seed, Time, Home, Nobody).Offset;
			TestTrue(TEXT("sways by 40 cm an axis at most"), Calm.GetAbsMax() <= 40.01);
			const FVector Rider(-3000.0 + 1000.0 * Time, 0.0, 0.0); // passes at 36 km/h
			const FVector Now = DriftPose(Seed, Time, Home, Rider).Offset;
			TestTrue(TEXT("stays outside the parapet, on its side"), FMath::Abs(Home.Y + Now.Y) >= DriftKeepCm - 0.01 && (Home.Y + Now.Y) * Home.Y > 0.0);
			if (FVector::Dist(Home, Rider) > DriftReachCm)
			{
				TestTrue(TEXT("no push from afar"), Now.Equals(Calm, 0.01));
			}
			Pushed = FMath::Max(Pushed, (Now - Calm).Size());
			Jump = FMath::Max(Jump, (Now - Before).Size());
			Before = Now;
		}
		TestTrue(TEXT("a rotation"), DriftPose(Seed, 77.f, Home, Nobody).Spin.IsNormalized());
	}
	TestTrue(FString::Printf(TEXT("gives way a little, %.1f cm"), Pushed), Pushed > 50.f && Pushed <= DriftPushCm);
	TestTrue(FString::Printf(TEXT("without a jump, %.1f cm a frame"), Jump), Jump < 5.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStationCabinsTest, "Wattlands.Station.Cabins",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStationCabinsTest::RunTest(const FString& Parameters)
{
	using namespace WLStation;
	float Low = 1e9f, High = -1e9f;
	for (int32 Step = 0; Step < 3600; ++Step)
	{
		const float Time = Step / 60.f;
		for (int32 Cabin = 0; Cabin < 3; ++Cabin)
		{
			const float Z = CabinZ(Time, Cabin);
			TestTrue(TEXT("4 m/s at most"), FMath::Abs(CabinZ(Time + 1.f / 60.f, Cabin) - Z) < 6.7f);
			Low = FMath::Min(Low, Z);
			High = FMath::Max(High, Z);
		}
		TestTrue(TEXT("never all at one height"), FMath::Abs(CabinZ(Time, 0) - CabinZ(Time, 1)) + FMath::Abs(CabinZ(Time, 1) - CabinZ(Time, 2)) > 100.f);
	}
	TestTrue(TEXT("lowest stop"), FMath::IsNearlyEqual(Low, -500.f, 1.f));
	TestTrue(TEXT("highest stop"), FMath::IsNearlyEqual(High, 3600.f, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStationDockingTest, "Wattlands.Station.Docking",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStationDockingTest::RunTest(const FString& Parameters)
{
	using namespace WLStation;
	const FVector In(0.0, 1.0, 0.0), Along(1.0, 0.0, 0.0);
	for (const bool bLeaving : { false, true })
	{
		const FDock Pad = DockPose(1.f, bLeaving, In, Along, 20.f);
		TestTrue(TEXT("ends on the pad"), Pad.Offset.IsNearlyZero(0.1) && FMath::Abs(FMath::FindDeltaAngleDegrees(Pad.YawDeg, 20.f)) < 0.1f);
		TestTrue(TEXT("begins 450 m out"), DockPose(0.f, bLeaving, In, Along, 20.f).Offset.Equals(FVector(20000.0, -45000.0, 9000.0), 1.0));
		FDock Before = DockPose(0.f, bLeaving, In, Along, 20.f);
		for (int32 Step = 1; Step <= 2400; ++Step) // 40 s at 60 frames
		{
			const FDock Now = DockPose(Step / 2400.f, bLeaving, In, Along, 20.f);
			TestTrue(TEXT("no jump"), FVector::Dist(Now.Offset, Before.Offset) < 100.0);
			TestTrue(TEXT("no spin"), FMath::Abs(FMath::FindDeltaAngleDegrees(Now.YawDeg, Before.YawDeg)) < 1.5f);
			// The road lies 36 m before the pad, its deck from 71 m to 17 m
			if (Now.Offset.Y > -7100.0 && Now.Offset.Y < -1700.0)
			{
				TestTrue(TEXT("high over the road"), Now.Offset.Z >= 3000.0);
			}
			TestTrue(TEXT("never below the pad, never past it"), Now.Offset.Z >= -0.1 && Now.Offset.Y <= 1.0);
			Before = Now;
		}
	}
	bool bBack = false, bWorks = false;
	TestEqual(TEXT("patrol on its way out"), Patrol(500.f, 2000.f, bBack), 500.f);
	TestFalse(TEXT("out"), bBack);
	TestEqual(TEXT("patrol on its way back"), Patrol(2500.f, 2000.f, bBack), 1500.f);
	TestTrue(TEXT("back"), bBack);
	TestEqual(TEXT("a drone after 4 s"), DroneWayCm(4.f, bWorks), 1200.f);
	TestFalse(TEXT("flies"), bWorks);
	TestEqual(TEXT("stands while it welds"), DroneWayCm(11.f, bWorks), 2400.f);
	TestTrue(TEXT("welds"), bWorks);
	TestEqual(TEXT("goes on where it stood"), DroneWayCm(12.f, bWorks), 2400.f);
	return true;
}

#endif
