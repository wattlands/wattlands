#include "WLAudio.h"
#include "WLAmbience.h"
#include "WLRoad.h"
#include "WLWorlds.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Sound/SoundWave.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAudioTest, "Wattlands.Audio.Mix",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAudioTest::RunTest(const FString& Parameters)
{
	using WLPhysics::ESurface;

	// Wind: silent at standstill, louder with speed, capped at the top
	TestEqual(TEXT("wind at 0"), WLAudio::WindGain(0.f), 0.f);
	TestTrue(TEXT("wind increases"), WLAudio::WindGain(35.f) > WLAudio::WindGain(20.f));
	TestTrue(TEXT("wind capped"), WLAudio::WindGain(200.f) <= 0.30f * 1.5f * 1.5f + 0.001f);

	// Tires: gravel louder than cobbles, which is louder than asphalt; silent at standstill
	TestTrue(TEXT("gravel > cobbles"), WLAudio::TireGain(ESurface::Gravel, 30.f) > WLAudio::TireGain(ESurface::Cobbles, 30.f));
	TestTrue(TEXT("cobbles > asphalt"), WLAudio::TireGain(ESurface::Cobbles, 30.f) > WLAudio::TireGain(ESurface::Asphalt, 30.f));
	TestEqual(TEXT("tires at standstill"), WLAudio::TireGain(ESurface::Gravel, 0.f), 0.f);

	// Chain: two links per crank revolution
	TestEqual(TEXT("chain 60/min"), WLAudio::ChainClicksPerSecond(60.f), 2.f);
	TestEqual(TEXT("chain at standstill"), WLAudio::ChainClicksPerSecond(0.f), 0.f);

	// Buffer limit: NumSamples are interleaved floats (frames × channels), not frames.
	// A guard behind the buffer reveals an overflow.
	for (int32 Channels = 1; Channels <= 2; ++Channels)
	{
		constexpr int32 NumSamples = 512;
		TArray<float> Buffer;
		Buffer.Init(0.f, NumSamples + 1);
		Buffer[NumSamples] = 1234.5f; // guard

		WLAudio::FMixer Mixer;
		Mixer.SpeedKmh = 30.f;
		Mixer.Cadence = 85.f;
		Mixer.Surface = ESurface::Gravel;
		const int32 Written = Mixer.Generate(Buffer.GetData(), NumSamples, Channels, 48000);

		TestEqual(FString::Printf(TEXT("%d channels: return value"), Channels), Written, NumSamples);
		TestEqual(FString::Printf(TEXT("%d channels: guard intact"), Channels), Buffer[NumSamples], 1234.5f);
		float Peak = 0.f;
		for (int32 i = 0; i < NumSamples; ++i)
		{
			Peak = FMath::Max(Peak, FMath::Abs(Buffer[i]));
		}
		TestTrue(FString::Printf(TEXT("%d channels: audible"), Channels), Peak > 0.001f);
	}
	// Volume per channel: "Sound: Off" is always silent, 0–100 % becomes 0..1
	TestEqual(TEXT("sound off"), WLAudio::ChannelVolume(false, 80), 0.f);
	TestEqual(TEXT("channel 0 %"), WLAudio::ChannelVolume(true, 0), 0.f);
	TestEqual(TEXT("channel 50 %"), WLAudio::ChannelVolume(true, 50), 0.5f);
	TestEqual(TEXT("channel above 100 %"), WLAudio::ChannelVolume(true, 150), 1.f);

	return true;
}

// 56.3: the recorded music is imported, loops and is the 3:19 recording; its own test, so a fresh clone
// without the import does not hide a mixer regression in Wattlands.Audio.Mix
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAudioMusicTest, "Wattlands.Audio.Music",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAudioMusicTest::RunTest(const FString& Parameters)
{
	const USoundWave* Track = LoadObject<USoundWave>(nullptr, WLAudio::MusicPath);
	if (!TestNotNull(TEXT("music asset imported (Scripts/import_music.py)"), Track))
	{
		return false;
	}
	TestTrue(TEXT("music loops"), Track->bLooping);
	TestTrue(FString::Printf(TEXT("music is the recording (%.1f s)"), Track->Duration), Track->Duration > 190.f && Track->Duration < 210.f);
	TestTrue(TEXT("music keeps its place when silent"), Track->VirtualizationMode == EVirtualizationMode::PlayWhenSilent);
	return true;
}

// 108: every world has its bed, and weather, season, night and roof change it the way the table says
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAmbienceMixTest, "Wattlands.Audio.Ambience",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAmbienceMixTest::RunTest(const FString& Parameters)
{
	using namespace WLAmbience;
	const auto Of = [](const FGains& Gains, ELoop Loop) { return Gains[static_cast<int32>(Loop)]; };
	const auto Total = [](const FGains& Gains)
	{
		float Sum = 0.f;
		for (const float Gain : Gains)
		{
			Sum += Gain;
		}
		return Sum;
	};
	for (const FWLWorld& World : WLWorlds::Builtin())
	{
		const bool bStation = World.Map == TEXT("Station");
		FSetting Scene;
		Scene.Map = World.Map;
		const FGains Day = Mix(Scene);
		TestTrue(World.Map + TEXT(": a bed by day"), Total(Day) > 0.3f);
		TestEqual(World.Map + TEXT(": no rain in the sun"), Of(Day, ELoop::Rain), 0.f);
		for (int32 i = FirstPlace; i < NumLoops; ++i)
		{
			TestEqual(World.Map + TEXT(": places are no bed"), Day[i], 0.f);
		}
		Scene.bRoof = true;
		TestTrue(World.Map + TEXT(": quieter under a roof"), bStation ? Total(Mix(Scene)) > 0.5f * Total(Day) && Total(Mix(Scene)) < 0.7f * Total(Day) : Total(Mix(Scene)) < 0.5f * Total(Day));
		Scene.bRoof = false;
		Scene.Night = 1.f;
		const FGains Night = Mix(Scene);
		TestTrue(World.Map + TEXT(": a bed at night"), Total(Night) > 0.3f);
		for (const ELoop Loop : { ELoop::JungleDay, ELoop::Birds, ELoop::Farm, ELoop::Cowbells, ELoop::Cicadas })
		{
			TestEqual(World.Map + TEXT(": the day's animals sleep"), Of(Night, Loop), 0.f);
		}
		Scene.bRain = true;
		TestEqual(World.Map + TEXT(": rain is heard, not on the station"), Of(Mix(Scene), ELoop::Rain) > 0.f, !bStation);
		TestEqual(World.Map + TEXT(": no crickets in the rain"), Of(Mix(Scene), ELoop::Crickets), 0.f);
		Scene.bRain = false;
		Scene.bWinter = true;
		TestEqual(World.Map + TEXT(": no crickets in winter"), Of(Mix(Scene), ELoop::Crickets), 0.f);
		Scene.Night = 0.f;
		for (const ELoop Loop : { ELoop::Birds, ELoop::JungleDay })
		{
			TestTrue(World.Map + TEXT(": few birds in winter"), Of(Mix(Scene), Loop) <= 0.2f * Of(Day, Loop));
			FSetting Wet;
			Wet.Map = World.Map;
			Wet.bRain = true;
			TestTrue(World.Map + TEXT(": fewer birds in the rain"), Of(Mix(Wet), Loop) <= 0.5f * Of(Day, Loop));
		}
		TestEqual(World.Map + TEXT(": no cicadas in winter"), Of(Mix(Scene), ELoop::Cicadas), 0.f);
		TestEqual(World.Map + TEXT(": no cowbells in winter"), Of(Mix(Scene), ELoop::Cowbells), 0.f);
	}
	FSetting Menu;
	Menu.Map = WLStartMap;
	TestEqual(TEXT("the start map is silent"), Total(Mix(Menu)), 0.f);
	FSetting Unknown;
	Unknown.Map = TEXT("Somewhere");
	TestTrue(TEXT("a downloaded world gets open country"), Of(Mix(Unknown), ELoop::Birds) > 0.f);
	return true;
}

// 108.3: where the sea and a moving place are heard, without a world
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAmbiencePlaceTest, "Wattlands.Audio.AmbiencePlaces",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAmbiencePlaceTest::RunTest(const FString& Parameters)
{
	using namespace WLAmbience;
	// A shore along Y at X = 5000 cm, the sea beyond it; then a round island of 200 m
	const auto Straight = [](const FVector2D& P) { return float(P.X) - 5000.f; };
	const auto Island = [](const FVector2D& P) { return float(P.Size()) - 20000.f; };
	FVector2D P(-3000.f, 700.f);
	TestTrue(TEXT("shore in reach"), ToWaterline(Straight, P, 30000.f));
	TestTrue(TEXT("straight to the waterline"), P.Equals(FVector2D(5000.f, 700.f), 150.f));
	P = FVector2D(0.f, -12000.f);
	TestTrue(TEXT("island shore in reach"), ToWaterline(Island, P, 30000.f));
	TestTrue(TEXT("the near side of the island"), P.Equals(FVector2D(0.f, -20000.f), 150.f));
	P = FVector2D(-40000.f, 0.f);
	TestFalse(TEXT("too far inland"), ToWaterline(Straight, P, 30000.f));
	P = FVector2D(9000.f, 0.f);
	TestTrue(TEXT("over the water"), ToWaterline(Straight, P, 30000.f));
	TestTrue(TEXT("the sea is right below"), P.Equals(FVector2D(9000.f, 0.f)));

	const int32 River = static_cast<int32>(ELoop::River);
	float Level = 0.f;
	FVector Location = FVector::ZeroVector;
	const FVector First(1000.f, 0.f, 0.f), Far(50000.f, 0.f, 0.f);
	Step(River, Level, 1.f, Location, First, 0.1f);
	TestTrue(TEXT("starts at its place, quietly"), Location.Equals(First) && Level > 0.f && Level <= 0.06f);
	Level = 1.f;
	Step(River, Level, 1.f, Location, First + FVector(300.f, 0.f, 0.f), 0.1f);
	TestTrue(TEXT("glides a short way"), Location.X > First.X && Location.X < First.X + 300.f && Level == 1.f);
	for (int32 i = 0; i < 100 && Level > 0.f; ++i)
	{
		Step(River, Level, 1.f, Location, Far, 0.1f);
		TestTrue(TEXT("a jump is never heard"), Level <= 0.f || Location.X < 2000.f);
	}
	Step(River, Level, 1.f, Location, Far, 0.1f);
	TestTrue(TEXT("and comes back at the new place"), Location.Equals(Far) && Level > 0.f);
	return true;
}

// 108.3: what a built lap reports: the river on its right, the falls at its end, the harbour, the tunnel
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadSoundTest, "Wattlands.Audio.RoadPlaces",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadSoundTest::RunTest(const FString& Parameters)
{
	using namespace WLAmbience;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadSoundTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (TestNotNull(TEXT("road spawned"), Road))
	{
		Road->bBranch = false;
		Road->HillAmplitudeM = 0.f;
		Road->RiverWidthM = 14.f;
		Road->RiverOffsetM = 40.f;
		Road->RiverStartFraction = 0.1f;
		Road->RiverEndFraction = 0.4f;
		Road->WaterfallRock = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		Road->HarborFraction = 0.8f;
		Road->bTunnel = true;
		Road->TunnelFraction = 0.6f;
		Road->bSidewalks = true; // passers-by along the whole lap
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		USplineComponent* Spline = Road->GetSpline();
		const float Length = Spline->GetSplineLength();
		// The places heard at a fraction of the lap
		const auto Hear = [&](float Fraction, bool& bRoof)
		{
			int32 Edge = INDEX_NONE;
			float Along = 0.f;
			Road->LocateOnLap(Fraction * Length, Edge, Along);
			bRoof = Road->IsUnderRoof(Edge, Along);
			TArray<FPlace> Places;
			Road->SoundPlaces(Spline->GetLocationAtDistanceAlongSpline(Fraction * Length, ESplineCoordinateSpace::World), Edge, Along, Places);
			return Places;
		};
		const auto Find = [](const TArray<FPlace>& Places, ELoop Loop)
		{
			return Places.FindByPredicate([Loop](const FPlace& Place) { return Place.Loop == Loop; });
		};
		bool bRoof = false;
		const TArray<FPlace> ByRiver = Hear(0.25f, bRoof);
		TestFalse(TEXT("open sky at the river"), bRoof);
		if (const FPlace* River = Find(ByRiver, ELoop::River); TestNotNull(TEXT("river beside the road"), River))
		{
			const FVector Side = River->Location - Spline->GetLocationAtDistanceAlongSpline(0.25f * Length, ESplineCoordinateSpace::World);
			TestNearlyEqual(TEXT("river 40 m to the right"), float(FVector::DotProduct(Side,
				Spline->GetRightVectorAtDistanceAlongSpline(0.25f * Length, ESplineCoordinateSpace::World))), 4000.f, 100.f);
		}
		TestNotNull(TEXT("the falls at the river's end"), Find(Hear(0.4f, bRoof), ELoop::Waterfall));
		TestNotNull(TEXT("the harbour"), Find(Hear(0.8f, bRoof), ELoop::Harbor));
		// 113.2: the basin is dug beside the road only, so moving it along the lap leaves the road and its verge alone
		const auto DugCm = [&](float Along, float RightM) // the ground without the harbour minus the ground with it
		{
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(Along, ESplineCoordinateSpace::Local);
			const FVector2D At(P + Spline->GetRightVectorAtDistanceAlongSpline(Along, ESplineCoordinateSpace::Local) * RightM * 100.f);
			const float With = Road->TerrainHeight(At);
			const TGuardValue<float> NoHarbor(Road->HarborFraction, -1.f);
			return Road->TerrainHeight(At) - With;
		};
		const float Quay = Road->RoadWidthM * 0.5f + 10.f;
		TestTrue(TEXT("a basin is dug"), DugCm(0.8f * Length, Quay + 1.f) > 300.f);
		for (const float RightM : { 0.f, Quay - 1.f, Quay + 61.f, -Quay - 30.f })
		{
			TestEqual(FString::Printf(TEXT("ground left alone %.0f m beside the road"), RightM), DugCm(0.8f * Length, RightM), 0.f);
		}
		TestEqual(TEXT("and past the end of the basin"), DugCm(0.8f * Length + 5500.f, Quay + 30.f), 0.f);
		const TArray<FPlace> InTunnel = Hear(0.6f, bRoof);
		TestTrue(TEXT("a roof in the tunnel"), bRoof);
		// Passers-by do not cheer; the same people do once the road has spectators, so they were there
		const auto Cheers = [&]()
		{
			int32 Count = 0;
			for (float Fraction = 0.05f; Fraction < 1.f; Fraction += 0.05f)
			{
				Count += Find(Hear(Fraction, bRoof), ELoop::Crowd) ? 1 : 0;
			}
			return Count;
		};
		TestEqual(TEXT("passers-by do not cheer"), Cheers(), 0);
		Road->SpectatorGradePct = 1.f; // read by SoundPlaces, nothing is rebuilt
		TestTrue(TEXT("spectators do"), Cheers() > 0);
		// The gallery and its underpass, likewise read from the numbers alone
		Road->GalleryFraction = 0.7f;
		Road->GalleryLengthM = 60.f;
		Road->UnderpassLengthM = 20.f;
		const auto RoofPast = [&](float Metres) { Hear(0.7f + Metres * 100.f / Length, bRoof); return bRoof; };
		TestFalse(TEXT("open before the gallery"), RoofPast(-5.f));
		TestTrue(TEXT("a roof in the gallery"), RoofPast(30.f));
		TestTrue(TEXT("a roof in the underpass"), RoofPast(70.f));
		TestFalse(TEXT("open behind it"), RoofPast(90.f));
		TestNull(TEXT("no sea in an inland world"), Find(InTunnel, ELoop::Sea));
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 108.1: the recordings are imported, loop, and the places are mono, or they would have no direction. Its own test
// for the same reason as the music's
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAmbienceAssetTest, "Wattlands.Audio.AmbienceAssets",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAmbienceAssetTest::RunTest(const FString& Parameters)
{
	for (int32 i = 0; i < WLAmbience::NumLoops; ++i)
	{
		const FString Name = WLAmbience::Name(i);
		const USoundWave* Wave = LoadObject<USoundWave>(nullptr, *WLAmbience::AssetPath(i));
		if (!TestNotNull(Name + TEXT(" imported (Scripts/import_music.py)"), Wave))
		{
			continue;
		}
		TestTrue(Name + TEXT(" loops"), Wave->bLooping);
		TestEqual(Name + TEXT(" channels"), Wave->NumChannels, i >= WLAmbience::FirstPlace ? 1 : 2);
		TestTrue(Name + TEXT(" is long enough not to nag"), Wave->Duration >= 20.f);
	}
	return true;
}

#endif
