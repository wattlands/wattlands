#include "WLAnimals.h"
#include "WLCanopy.h"
#include "WLRoad.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// 119.2: the crowns over the road
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCanopyTest, "Wattlands.Canopy.Crowns",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCanopyTest::RunTest(const FString& Parameters)
{
	// Bounds of tree_small_02: the wide side lies towards +Y
	TestEqual(TEXT("lean of tree_small_02"), WLCanopy::LeanYaw(FVector(15.f, 76.f, 225.f)), 79.f, 1.f);
	TestTrue(TEXT("a big tree clears the road"), WLCanopy::ClearsRoad(3.7f));
	TestFalse(TEXT("a small one does not"), WLCanopy::ClearsRoad(3.4f));
	TestEqual(TEXT("45 cm of trunk at scale 4"), WLCanopy::TrunkCm(4.f), 45.f, 0.1f);

	// A liana of 6 m from a crown 10.8 m up
	const float OverRoad = WLCanopy::HangScale(1080.f, 0.f, true, 600.f);
	TestEqual(TEXT("whole where there is room"), OverRoad, 1.f);
	const float Short = WLCanopy::HangScale(900.f, 0.f, true, 600.f);
	TestTrue(TEXT("shortened, and then exactly 4.2 m stay free"), Short < 1.f && FMath::IsNearlyEqual(900.f - 600.f * Short, 420.f, 0.1f));
	TestEqual(TEXT("none where it would hang in the way"), WLCanopy::HangScale(700.f, 0.f, true, 600.f), 0.f);
	TestEqual(TEXT("beside the road it may hang lower"), WLCanopy::HangScale(700.f, 0.f, false, 500.f), 1.f);
	return true;
}

// 119.4: parrots on the verge and butterflies
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLFlutterTest, "Wattlands.Animals.Flutter",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLFlutterTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("they start where they sit"), WLAnimals::Flush(0.f).IsNearlyZero());
	FVector2D Last = FVector2D::ZeroVector;
	for (float T = 0.1f; T <= WLAnimals::FlushSeconds; T += 0.1f)
	{
		const FVector2D At = WLAnimals::Flush(T);
		TestTrue(TEXT("up and away from the road, never back"), At.X >= Last.X && At.Y >= Last.Y);
		Last = At;
	}
	TestTrue(TEXT("high up at the end"), Last.Y > 890.f && Last.X > 2100.f);

	// The box moves with the rider, the butterfly stays where it is as long as it is inside
	const FVector Seed(0.31, 0.72, 0.44);
	const FVector Base(100000.0, -50000.0, 800.0);
	const FVector At = WLAnimals::Butterfly(Seed, 12.0, Base);
	int32 Stays = 0;
	for (double Step = -300.0; Step <= 300.0; Step += 50.0)
	{
		Stays += FVector::Dist2D(WLAnimals::Butterfly(Seed, 12.0, Base + FVector(Step, 0.0, 0.0)), At) < 1.0 ? 1 : 0;
	}
	TestTrue(TEXT("stays in the world when the rider moves"), Stays >= 6);
	TestTrue(TEXT("inside the box"), FMath::Abs(At.X - Base.X) < 1220.0 && FMath::Abs(At.Y - Base.Y) < 1220.0);
	TestTrue(TEXT("over the road"), At.Z > Base.Z + 30.0 && At.Z < Base.Z + 220.0);
	for (const float Side : { -1.f, 1.f })
	{
		const FVector Tip = WLAnimals::WingTurn(Side, 30.f).RotateVector(FVector(0.f, 1.f, 0.f));
		TestTrue(TEXT("the wing lies on its side, tip up"), Tip.Y * Side > 0.8f && Tip.Z > 0.4f);
	}
	return true;
}

// 119.2: the river bank, the hill behind the falls, the clearing of the pyramid and the bed of the trails change the ground
// only where they lie
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadRiverBankTest, "Wattlands.Road.RiverBank",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadRiverBankTest::RunTest(const FString& Parameters)
{
	float Least = 1e9f, Most = -1e9f;
	for (float D = 0.f; D < 300000.f; D += 250.f)
	{
		const float Bank = WLRiverBankCm(D, 1.f, 700.f);
		Least = FMath::Min(Least, Bank);
		Most = FMath::Max(Most, Bank);
	}
	TestTrue(TEXT("bays and points of up to 3 m"), Least >= 400.f && Most <= 1000.f && Most - Least > 200.f);
	TestEqual(TEXT("straight where it has to be"), WLRiverBankCm(12345.f, -1.f, 700.f, 0.f), 700.f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadRiverBankTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	AWLRoad* Roads[2] = { nullptr, nullptr }; // plain, natural
	for (int32 i = 0; i < 2; ++i)
	{
		AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		if (!TestNotNull(TEXT("road spawned"), Road))
		{
			return false;
		}
		Road->LengthKm = 4.f;
		Road->bBranch = true;
		Road->bBranchTrail = true;
		Road->BranchStartFractions = { 0.65f };
		Road->BranchEndFractions = { 0.85f };
		Road->RiverWidthM = 14.f;
		Road->RiverOffsetM = 24.f;
		Road->RiverStartFraction = 0.1f;
		Road->RiverEndFraction = 0.5f;
		Road->WaterfallRock = Cube;
		if (i == 1)
		{
			Road->bNaturalBank = true;
			Road->WaterfallHillM = 8.5f;
			Road->bRuins = true;
			Road->RuinsFraction = 0.3f;
		}
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		Roads[i] = Road;
	}
	const USplineComponent* Spline = Roads[0]->GetSpline();
	const float Length = Spline->GetSplineLength();
	auto Spot = [&](float Fraction, float RightM)
	{
		const float D = Fraction * Length;
		return FVector2D(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * RightM * 100.f);
	};
	auto RoadZ = [&](float Fraction) { return float(Spline->GetLocationAtDistanceAlongSpline(Fraction * Length, ESplineCoordinateSpace::Local).Z); };
	int32 Changed = 0;
	for (float F = 0.f; F < 1.f; F += 0.013f)
	{
		for (const float RightM : { -120.f, -40.f, -12.f, -3.f, 0.f, 3.f })
		{
			Changed += Roads[0]->TerrainHeight(Spot(F, RightM)) != Roads[1]->TerrainHeight(Spot(F, RightM)) ? 1 : 0;
		}
	}
	for (float F = 0.6f; F < 0.95f; F += 0.013f)
	{
		for (const float RightM : { 12.f, 30.f, 60.f })
		{
			Changed += Roads[0]->TerrainHeight(Spot(F, RightM)) != Roads[1]->TerrainHeight(Spot(F, RightM)) ? 1 : 0;
		}
	}
	TestEqual(TEXT("not one point changed on the road, left of it and away from the river"), Changed, 0);

	const AWLRoad* Natural = Roads[1];
	int32 Moved = 0;
	for (float F = 0.105f; F < 0.495f; F += 0.004f)
	{
		for (const float Side : { -1.f, 1.f })
		{
			TestTrue(TEXT("the ground is above the water where its ribbon ends"), Natural->TerrainHeight(Spot(F, 24.f + 11.f * Side)) > RoadZ(F) - 40.f);
			Moved += FMath::Abs(Natural->TerrainHeight(Spot(F, 24.f + 7.f * Side)) - Roads[0]->TerrainHeight(Spot(F, 24.f + 7.f * Side))) > 30.f ? 1 : 0;
		}
		TestTrue(TEXT("deep in the middle"), Natural->TerrainHeight(Spot(F, 24.f)) < RoadZ(F) - 140.f);
	}
	TestTrue(TEXT("the bank wanders"), Moved > 40);
	TestTrue(TEXT("the hill behind the falls"), Natural->TerrainHeight(Spot(0.5f + 2000.f / Length, 35.f)) > RoadZ(0.5f) + 650.f);
	TestEqual(TEXT("level ground under the pyramid"), Natural->TerrainHeight(Spot(0.3f, 39.f + 24.f)), RoadZ(0.3f) + 50.f, 5.f);

	// The bed of the trail: only near it, and never on the lap
	int32 Bed = 0, OnLap = 0;
	for (float F = 0.6f; F < 0.9f; F += 0.0007f)
	{
		OnLap += FMath::Abs(Natural->TerrainHeight(Spot(F, 0.f), true) - Natural->TerrainHeight(Spot(F, 0.f), false)) > 0.1f ? 1 : 0;
		for (float RightM = -110.f; RightM <= 110.f; RightM += 4.f)
		{
			Bed += FMath::Abs(RightM) < 14.f ? 0 : Natural->TerrainHeight(Spot(F, RightM), true) != Natural->TerrainHeight(Spot(F, RightM), false) ? 1 : 0;
		}
	}
	TestEqual(TEXT("the lap keeps its ground"), OnLap, 0);
	TestTrue(FString::Printf(TEXT("the trail has a bed, a narrow one (%d points)"), Bed), Bed > 50 && Bed < 2500);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
