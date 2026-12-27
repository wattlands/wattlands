#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "WLAnimals.h"
#include "WLDesert.h"
#include "WLRoad.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLDesertGroundTest, "Wattlands.Desert.Ground",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLDesertGroundTest::RunTest(const FString& Parameters)
{
	const FVector2D Half(15000.0, 11000.0);
	TestEqual(TEXT("level in the middle"), WLDesert::FlatMask(FVector2D::ZeroVector, Half, 3000.f), 1.f);
	TestEqual(TEXT("level at the edge"), WLDesert::FlatMask(FVector2D(0.0, 11000.0), Half, 3000.f), 1.f);
	TestEqual(TEXT("untouched behind the rim"), WLDesert::FlatMask(FVector2D(0.0, 14100.0), Half, 3000.f), 0.f);

	TestEqual(TEXT("canyon: nothing over the road"), WLDesert::CanyonMask(25000.f, 0.f, 50000.f, 1000.f, 350.f), 0.f);
	TestEqual(TEXT("canyon: all of it 25 m out"), WLDesert::CanyonMask(25000.f, 0.f, 50000.f, -2500.f, 350.f), 1.f);
	TestEqual(TEXT("canyon: nothing before it"), WLDesert::CanyonMask(-10.f, 0.f, 50000.f, 2500.f, 350.f), 0.f);
	TestEqual(TEXT("canyon: nothing far out"), WLDesert::CanyonMask(25000.f, 0.f, 50000.f, 14000.f, 350.f), 0.f);

	const TArray<FVector> Soil = { FVector(0.0, 0.2, 0.3), FVector(0.2, 1.0, 1.5) };
	TestEqual(TEXT("soil: own share inside a section"), WLDesert::SoilFactor(Soil, 0.1f, 1.14e6f), 0.3f, 0.001f);
	TestEqual(TEXT("soil: half way at a border"), WLDesert::SoilFactor(Soil, 0.2f, 1.14e6f), 0.9f, 0.001f);
	TestEqual(TEXT("soil: no jump at the start"), WLDesert::SoilFactor(Soil, 0.f, 1.14e6f), WLDesert::SoilFactor(Soil, 1.f, 1.14e6f), 0.001f);
	TestEqual(TEXT("soil: red hollow"), WLDesert::SoilWeight(0.2f, 1.f, 0.f, 1e6f), 0.9f, 0.001f);
	TestEqual(TEXT("soil: sand on the crest"), WLDesert::SoilWeight(0.9f, 1.f, 0.f, 1e6f), 0.f);
	TestEqual(TEXT("soil: none on the pan"), WLDesert::SoilWeight(0.2f, 1.f, 1.f, 1e6f), 0.f);
	TestEqual(TEXT("soil: damp bank"), WLDesert::SoilWeight(0.9f, 0.f, 0.f, 300.f), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLDesertLifeTest, "Wattlands.Desert.Life",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLDesertLifeTest::RunTest(const FString& Parameters)
{
	// A gentle bend of 600 m; its right side is the inner one
	TArray<FVector2D> Road, Rights;
	for (double A = 0.0; A < 0.4; A += 0.0033)
	{
		Road.Add(FVector2D(FMath::Sin(A), 1.0 - FMath::Cos(A)) * 150000.0);
		Rights.Add(FVector2D(-FMath::Sin(A), FMath::Cos(A)));
	}
	for (const double Offset : { 4500.0, -4500.0 })
	{
		const TArray<FVector2D> Track = WLAnimals::Track(Road, Rights, Offset, 4500.0, 500.0);
		bool bSpaced = Track.Num() > 200, bClear = true;
		for (int32 i = 0; i < Track.Num(); ++i)
		{
			const double Step = FVector2D::Distance(Track[i], Track[(i + 1) % Track.Num()]); // the last one closes it
			bSpaced = bSpaced && Step > 400.0 && Step < 600.0;
			for (const FVector2D& P : Road)
			{
				bClear = bClear && FVector2D::Distance(Track[i], P) > 4200.0;
			}
		}
		TestTrue(TEXT("caravan: closed, 4 to 6 m from point to point"), bSpaced);
		TestTrue(TEXT("caravan: stays off the road"), bClear);
	}
	const TArray<FVector> Square = { FVector(0, 0, 0), FVector(500, 0, 0), FVector(500, 500, 0), FVector(0, 500, 0) };
	TestEqual(TEXT("caravan: half way"), WLAnimals::OnTrack(Square, 250.0, 500.0), FVector(250, 0, 0), 0.01f);
	TestEqual(TEXT("caravan: home again"), WLAnimals::OnTrack(Square, 1999.99, 500.0), FVector(0, 0, 0), 0.1f);

	for (const double Seed : { 0.1, 0.5, 0.93 })
	{
		FVector2D Before = WLAnimals::Tumble(0.0, Seed, 6700.0);
		bool bSmooth = true;
		int32 Passes = 0;
		for (double T = 0.02; T < 120.0; T += 0.02)
		{
			const FVector2D Now = WLAnimals::Tumble(T, Seed, 6700.0);
			if (Now.X < Before.X - 0.5)
			{
				++Passes;
				bSmooth = bSmooth && Before.Y < 0.01 && Now.Y < 0.01; // jumps back only while it cannot be seen
			}
			else
			{
				bSmooth = bSmooth && Now.X >= Before.X && Now.X - Before.X < 0.002;
			}
			Before = Now;
		}
		TestTrue(TEXT("tumbleweed: rolls on without a jump"), bSmooth);
		TestTrue(TEXT("tumbleweed: comes again"), Passes >= 2);
	}
	return true;
}

// 123.1: the lap as build_desert() makes it: how steep the climb is and what the places do to the ground
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLDesertRoadTest, "Wattlands.Desert.Road",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLDesertRoadTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLDesertRoadTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	const auto Make = [&](TFunctionRef<void(AWLRoad&)> Change)
	{
		AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		Road->Seed = 33;
		Road->LengthKm = 12.f;
		Road->LoopAspect = 0.8f;
		Road->HillHeightM = 45.f;
		Road->HillFrequency = 3.f;
		Road->HillAmplitudeM = 4.f;
		Road->DuneHeightM = 14.f;
		Road->DuneScaleM = 180.f;
		Road->Curviness = 0.28f;
		Road->RoadWidthM = 7.f;
		Road->FlatWidthM = 2.f;
		Road->BlendWidthM = 60.f;
		Road->ClimbHeightM = 80.f;
		Road->ClimbRadiusM = 1400.f;
		Road->ClimbTopFraction = 0.541f;
		Road->bBranch = false;
		Change(*Road);
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		return Road;
	};
	const AWLRoad* Plain = Make([](AWLRoad&) {});
	const USplineComponent* Lap = Plain->GetSpline();
	const float Length = Lap->GetSplineLength();
	const auto Road = [&](float D) { return Lap->GetLocationAtDistanceAlongSpline(FMath::Fmod(D, Length), ESplineCoordinateSpace::Local); };
	const auto Beside = [&](float Fraction, float OffsetM)
	{
		return FVector2D(Road(Fraction * Length)
			+ Lap->GetRightVectorAtDistanceAlongSpline(Fraction * Length, ESplineCoordinateSpace::Local).GetSafeNormal2D() * OffsetM * 100.f);
	};

	double Steepest = 0.0, Climbed = 0.0;
	for (float D = 0.f; D < Length; D += 1000.f)
	{
		const FVector Step = Road(D + 1000.f) - Road(D);
		Steepest = FMath::Max(Steepest, FMath::Abs(Step.Z) / Step.Size2D() * 100.0);
		Climbed += FMath::Max(Step.Z, 0.0) / 100.0;
	}
	TestTrue(FString::Printf(TEXT("nowhere steeper than 10 %%: %.2f"), Steepest), Steepest > 8.5 && Steepest < 10.0);
	TestTrue(FString::Printf(TEXT("a lap of 115 to 135 m of climbing: %.0f"), Climbed), Climbed > 115.0 && Climbed < 135.0);
	const float Rise = (Road(0.5627f * Length).Z - Road(0.45f * Length).Z) / 100.f;
	TestTrue(FString::Printf(TEXT("the climb rises about 89 m: %.1f"), Rise), Rise > 85.f && Rise < 93.f);

	const AWLRoad* Built = Make([](AWLRoad& R)
	{
		R.DuneBaseM = 7.f;
		FWLPathSite Oasis;
		Oasis.Fraction = 0.775f;
		Oasis.OffsetM = -28.f;
		Oasis.RadiusM = 32.f;
		Oasis.DropM = 1.2f;
		Oasis.BlendM = 7.f;
		R.OasisSites = { Oasis };
		FWLFlatSpot Pan;
		Pan.Fraction = 0.826f;
		Pan.OffsetM = 135.f;
		Pan.HalfAlongM = 150.f;
		Pan.HalfAcrossM = 110.f;
		Pan.RimM = 30.f;
		Pan.LevelM = -0.4f;
		R.FlatSpots = { Pan };
		R.CanyonStartFraction = 0.478f;
		R.CanyonEndFraction = 0.522f;
	});
	int32 Moved = 0, Based = 0, Compared = 0;
	for (int32 i = 0; i < 500; ++i)
	{
		const float At = i / 500.f;
		// 5.4 m: the end of the level strip beside the road
		Moved += FMath::Abs(Plain->TerrainHeight(Beside(At, i % 2 ? 5.4f : -5.4f)) - Built->TerrainHeight(Beside(At, i % 2 ? 5.4f : -5.4f))) > 0.5f;
		if (At < 0.44f)
		{
			++Compared;
			const FVector2D Out = Beside(At, -90.f);
			Based += FMath::Abs(Plain->TerrainHeight(Out) - Built->TerrainHeight(Out) - 700.f) < 0.5f;
		}
	}
	TestEqual(TEXT("the road and its verge stay"), Moved, 0);
	TestEqual(TEXT("the dunes are 7 m lower everywhere else"), Based, Compared);

	const float PanZ = Road(0.826f * Length).Z - 40.f;
	for (const float Off : { 40.f, 135.f, 230.f })
	{
		TestEqual(FString::Printf(TEXT("the pan is level %.0f m beside the road"), Off), Built->TerrainHeight(Beside(0.826f, Off)), PanZ, 0.5f);
	}
	TestTrue(TEXT("the plateau of the canyon"), Built->TerrainHeight(Beside(0.5f, 25.f)) >= Road(0.5f * Length).Z + 1950.f);
	const FVector2D Pond = Beside(0.775f, -28.f);
	const float Surface = Road(0.775f * Length).Z - 120.f - WLPondWaterCm;
	TestTrue(TEXT("the pond is deep in the middle"), Built->TerrainHeight(Pond) < Surface - 120.f);
	const double Slab = 3200.0 * 0.46;
	for (int32 Deg = 0; Deg < 360; Deg += 5)
	{
		const double A = FMath::DegreesToRadians(double(Deg));
		TestTrue(TEXT("land before the slab of the pond ends"), Built->TerrainHeight(Pond + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Slab) > Surface + 2.f);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
