#include "WLNeon.h"
#include "WLAmbience.h"
#include "WLRoad.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNeonQuartersTest, "Wattlands.Neon.Quarters",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNeonQuartersTest::RunTest(const FString& Parameters)
{
	using namespace WLNeon;
	const TArray<float>& Ends = GetDefault<AWLRoad>()->NeonQuarters;
	TestEqual(TEXT("four borders"), Ends.Num(), 4);
	auto Is = [&](const TCHAR* What, float Fraction, EQuarter Expected) { TestTrue(What, Quarter(Fraction, Ends) == Expected); };
	Is(TEXT("start"), 0.f, EQuarter::Canyon);
	Is(TEXT("end of the canyon"), 0.179f, EQuarter::Canyon);
	Is(TEXT("a border belongs to the next one"), Ends[0], EQuarter::Market);
	Is(TEXT("railway"), 0.41f, EQuarter::Railway);
	Is(TEXT("canal"), 0.6f, EQuarter::Canal);
	Is(TEXT("harbour"), 0.8f, EQuarter::Harbour);
	Is(TEXT("before the finish"), 0.999f, EQuarter::Harbour);
	Is(TEXT("the finish is the start"), 1.f, EQuarter::Canyon);
	Is(TEXT("before the start"), -0.01f, EQuarter::Harbour);

	TestEqual(TEXT("no car in the canyon"), ParkedShare(EQuarter::Canyon), 0.f);
	TestEqual(TEXT("none along the canal"), ParkedShare(EQuarter::Canal), 0.f);
	TestEqual(TEXT("the market is full"), ParkedShare(EQuarter::Market), 1.f);
	TestEqual(TEXT("half under the railway"), ParkedShare(EQuarter::Railway), 0.5f);
	TestEqual(TEXT("half at the harbour"), ParkedShare(EQuarter::Harbour), 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNeonPaletteTest, "Wattlands.Neon.Palette",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNeonPaletteTest::RunTest(const FString& Parameters)
{
	using namespace WLNeon;
	for (const FLinearColor& Color : Palette)
	{
		const float Hue = Color.LinearRGBToHSV().R;
		TestFalse(FString::Printf(TEXT("hue %.0f is yellow"), Hue), Hue > 40.f && Hue < 70.f);
	}

	int32 Previous = INDEX_NONE, Flickering = 0;
	TSet<int32> Seen, Paints;
	for (uint32 i = 0; i < 600; ++i)
	{
		const FSign Next = Sign(i, Previous);
		TestTrue(TEXT("motif in the atlas"), Next.Motif >= 0 && Next.Motif < Motifs);
		TestTrue(TEXT("colour in the palette"), Next.Color >= 0 && Next.Color < Colors);
		TestNotEqual(TEXT("never twice in a row"), Next.Motif, Previous);
		TestTrue(TEXT("flicker seed"), Next.Flicker >= 0.f && Next.Flicker <= 1.f);
		Flickering += Next.Flicker > 0.f;
		Seen.Add(Next.Motif);
		Paints.Add(Next.Color);
		Previous = Next.Motif;
	}
	TestEqual(TEXT("all motifs"), Seen.Num(), Motifs);
	TestEqual(TEXT("all colours"), Paints.Num(), Colors);
	TestTrue(FString::Printf(TEXT("about one in twelve flickers (%d of 600)"), Flickering), Flickering > 25 && Flickering < 80);

	// 117.3
	TestEqual(TEXT("the tunnel begins pink"), Fade(0.f), Palette[0]);
	TestTrue(TEXT("and ends mint"), Fade(1.f).Equals(Palette[Colors - 1], 0.001f));
	for (int32 i = 0; i <= 40; ++i)
	{
		const FLinearColor Hsv = Fade(i / 40.f).LinearRGBToHSV();
		TestFalse(TEXT("no yellow on the way"), Hsv.R > 40.f && Hsv.R < 70.f && Hsv.G > 0.3f);
	}
	TestTrue(TEXT("the first ring waits for the start"), RingAt(0) > 0.f);
	TestTrue(TEXT("the last one lights before the finish"), RingAt(TowerRings - 1) < 1.f);
	for (int32 i = 0; i < 6; ++i)
	{
		const float Off = FMath::Fmod(PostStartCm + i * PostStepCm - SignStartCm + SignStepCm, SignStepCm);
		TestTrue(TEXT("light posts clear of the signs"), FMath::Min(Off, SignStepCm - Off) >= 600.f);
	}

	TestFalse(TEXT("no sign under the railway"), SignFits(EQuarter::Railway, -1.f));
	TestTrue(TEXT("but opposite"), SignFits(EQuarter::Railway, 1.f));
	TestFalse(TEXT("no sign on the canal side"), SignFits(EQuarter::Canal, 1.f));
	TestTrue(TEXT("but opposite the canal"), SignFits(EQuarter::Canal, -1.f));
	TestTrue(TEXT("both sides in the canyon"), SignFits(EQuarter::Canyon, -1.f) && SignFits(EQuarter::Canyon, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNeonPulseTest, "Wattlands.Neon.Pulse",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNeonPulseTest::RunTest(const FString& Parameters)
{
	using namespace WLNeon;
	TestEqual(TEXT("at rest"), PulseMps(0.f), 8.f);
	TestEqual(TEXT("coasting backwards"), PulseMps(-1.f), 8.f);
	TestEqual(TEXT("at 120 % of FTP"), PulseMps(1.2f), 24.f);
	TestEqual(TEXT("in a sprint"), PulseMps(4.f), 24.f);
	TestTrue(TEXT("harder is faster"), PulseMps(0.9f) > PulseMps(0.5f));

	const float Lap = 1536000.f; // cm
	TestEqual(TEXT("waves per lap"), Waves(Lap), 256);
	TestEqual(TEXT("a short lap has one"), Waves(100.f), 1);
	// One wave length in one second at that speed is one full turn
	const float WaveM = Lap / Waves(Lap) / 100.f;
	TestEqual(TEXT("half a wave"), Advance(0.f, WaveM * 0.5f, 1.f, Lap), 0.5f, 1e-3f);
	TestEqual(TEXT("wraps"), Advance(0.75f, WaveM * 0.5f, 1.f, Lap), 0.25f, 1e-3f);
	TestEqual(TEXT("no time, no move"), Advance(0.3f, 24.f, 0.f, Lap), 0.3f, 1e-6f);

	// 117.4: the airship over 1 km of road at 10 m/s
	const FShuttle There = Shuttle(50.0, 100000.f, 1000.f), Back = Shuttle(150.0, 100000.f, 1000.f);
	TestEqual(TEXT("half way there"), There.At, 50000.f, 1.f);
	TestEqual(TEXT("nose ahead"), There.TurnDeg, 0.f, 0.01f);
	TestEqual(TEXT("half way back"), Back.At, 50000.f, 1.f);
	TestEqual(TEXT("nose back"), Back.TurnDeg, 180.f, 0.01f);
	float Before = Shuttle(0.0, 100000.f, 1000.f).TurnDeg;
	for (float T = 0.1f; T < 400.f; T += 0.1f)
	{
		const float Now = Shuttle(T, 100000.f, 1000.f).TurnDeg;
		TestTrue(TEXT("it turns without a jump"), FMath::Abs(FMath::FindDeltaAngleDegrees(Before, Now)) < 5.f);
		Before = Now;
	}
	return true;
}

// 117.3: canal, tunnel without a hill, tower and stalls on a short road
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNeonRoadTest, "Wattlands.Neon.Road",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNeonRoadTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLNeonRoadTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	auto Make = [&](bool bTunnel)
	{
		AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		Road->LengthKm = 5.f;
		Road->bBranch = false;
		Road->bSidewalks = true;
		Road->RoadWidthM = 12.f;
		Road->bNeonWorld = true;
		Road->bTunnel = bTunnel;
		Road->bTunnelHill = false;
		Road->TunnelFraction = 0.9f;
		Road->bCanal = true;
		Road->RiverWidthM = 20.f;
		Road->RiverOffsetM = 24.f;
		Road->RiverStartFraction = 0.57f;
		Road->RiverEndFraction = 0.75f;
		Road->NeonTowerSite = FVector2D(0.66f, 300.f);
		Road->CrowdScenes = { 0.23f, 0.3f };
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		return Road;
	};
	AWLRoad* With = Make(true);
	AWLRoad* Without = Make(false);
	const float Length = With->GetSpline()->GetSplineLength();
	auto Beside = [&](float Fraction, float RightM)
	{
		return With->GetSpline()->GetLocationAtDistanceAlongSpline(Fraction * Length, ESplineCoordinateSpace::Local)
			+ With->GetSpline()->GetRightVectorAtDistanceAlongSpline(Fraction * Length, ESplineCoordinateSpace::Local).GetSafeNormal2D() * RightM * 100.f;
	};
	const FVector2D Hill(Beside(0.9f, 12.f));
	TestEqual(TEXT("no hill beside the tunnel"), With->TerrainHeight(Hill), Without->TerrainHeight(Hill), 0.1f);
	const FVector Bed = Beside(0.66f, 24.f);
	TestTrue(TEXT("the canal has its bed"), With->TerrainHeight(FVector2D(Bed)) < Bed.Z - 120.f);
	With->TickNeon(0.1f, 1.f, 0.5f);
	// 117.4: a canal sounds like a harbour, not like a river
	int32 Edge = INDEX_NONE;
	float Along = 0.f;
	With->LocateOnLap(0.66f * Length, Edge, Along);
	TArray<WLAmbience::FPlace> Places;
	With->SoundPlaces(Beside(0.66f, 0.f), Edge, Along, Places);
	auto Heard = [&](WLAmbience::ELoop Loop) { return Places.ContainsByPredicate([Loop](const WLAmbience::FPlace& Place) { return Place.Loop == Loop; }); };
	TestTrue(TEXT("the canal laps"), Heard(WLAmbience::ELoop::Harbor));
	TestFalse(TEXT("and does not run"), Heard(WLAmbience::ELoop::River));
	TestTrue(TEXT("a sign hums"), Heard(WLAmbience::ELoop::Hum));

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
