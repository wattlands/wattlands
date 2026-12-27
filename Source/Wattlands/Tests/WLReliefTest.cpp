#include "WLHairpins.h"
#include "WLLook.h"
#include "WLRelief.h"
#include "WLRoad.h"
#include "WLRoadBed.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// A straight pass road of 2 km out and back that climbs 1 in 10 along X
	AWLRoad* WLReliefRoad(UWorld* World, TFunctionRef<void(AWLRoad&)> Set)
	{
		AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		for (int32 i = 0; i <= 200; ++i)
		{
			Road->ShapePoints.Add(FVector(i * 1000.f, 0.f, 100000.f + i * 100.f));
		}
		Road->bShapeIsOutAndBack = true;
		Road->ShapeRoadHalf = 0.5f;
		Road->bBranch = false;
		Road->BlendWidthM = 25.f;
		Road->FlatWidthM = 1.f;
		Set(*Road);
		Road->FinishSpawning(FTransform::Identity);
		Road->Build();
		return Road;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLReliefTest, "Wattlands.Road.Relief",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLReliefTest::RunTest(const FString& Parameters)
{
	// 3 x 2 points of 20 m from (100, 50) m on
	const TArray<int32> Dm = { 0, 100, 200, 1000, 1100, 1200 };
	const FVector2D Origin(100.0, 50.0);
	const auto At = [&](double Xm, double Ym) { return WLRelief::HeightCm(Dm, 3, Origin, 20.f, FVector2D(Xm, Ym) * 100.0); };
	TestNearlyEqual(TEXT("a grid point"), At(120.0, 50.0), 1000.f, 0.1f);
	TestNearlyEqual(TEXT("between four points"), At(110.0, 60.0), 5500.f, 0.1f);
	TestNearlyEqual(TEXT("clamped outside"), At(900.0, 900.0), 12000.f, 0.1f);
	TestEqual(TEXT("no grid"), WLRelief::HeightCm({}, 0, Origin, 20.f, FVector2D::ZeroVector), 0.f);
	TestEqual(TEXT("no sink beside the road"), WLRelief::SinkCm(200.f, 250.f, 450.f), 0.f);
	TestEqual(TEXT("40 m under the backdrop"), WLRelief::SinkCm(500.f, 250.f, 450.f), 4000.f);
	TestEqual(TEXT("whole map without a fade"), WLRelief::Weight(6, 3, Origin, 20.f, 0.f, FVector2D::ZeroVector), 1.f);
	TestEqual(TEXT("a patch ends at its edge"), WLRelief::Weight(6, 3, Origin, 20.f, 5.f, FVector2D(10000.0, 6000.0)), 0.f);
	TestEqual(TEXT("and is whole in the middle"), WLRelief::Weight(6, 3, Origin, 20.f, 5.f, FVector2D(12000.0, 6000.0)), 1.f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLReliefTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	// The relief: a side slope of 1 in 2 across the road (up towards +Y), 30 m under the road all along
	const AWLRoad* Plain = WLReliefRoad(World, [](AWLRoad&) {});
	const AWLRoad* Road = WLReliefRoad(World, [](AWLRoad& R)
	{
		R.ReliefColumns = 121;
		R.ReliefStepM = 20.f;
		R.ReliefOriginM = FVector2D(-200.0, -600.0);
		for (int32 Row = 0; Row <= 60; ++Row)
		{
			for (int32 Column = 0; Column < 121; ++Column)
			{
				const float X = -200.f + Column * 20.f, Y = -600.f + Row * 20.f;
				R.ReliefDm.Add(FMath::RoundToInt32((1000.f - 30.f + 0.1f * X + 0.5f * Y) * 10.f));
			}
		}
	});
	if (TestNotNull(TEXT("roads"), Plain) && TestNotNull(TEXT("roads"), Road))
	{
		const auto Over = [](const AWLRoad& R, float Ym) { return (R.TerrainHeight(FVector2D(100000.f, Ym * 100.f), false) - 110000.f) * 0.01f; };
		TestNearlyEqual(TEXT("the shelf is the same with a relief"), Over(*Road, 3.f), Over(*Plain, 3.f), 0.15f); // the bed climbs evenly, the plain shelf in steps of 2 m
		TestTrue(TEXT("the hill rises on one side"), Over(*Road, 60.f) > 24.f && Over(*Road, 60.f) < 36.f);
		TestTrue(TEXT("and falls on the other"), Over(*Road, -60.f) < -24.f && Over(*Road, -60.f) > -36.f);
		// 122: what stands on the shoulder stands on the baked triangles
		const FBox2D Baked = Road->LandscapeBounds();
		float Gap = 0.f;
		for (int32 i = 0; i < 200; ++i)
		{
			const FVector2D Spot(20000.0 + i * 733.0, (i % 11 - 5) * 90.0);
			Gap = FMath::Max(Gap, FMath::Abs(Road->TerrainHeight(Spot) - Road->LandscapeHeight(Spot, Baked)));
		}
		TestTrue(FString::Printf(TEXT("placed on the baked ground: %.2f cm off"), Gap), Gap < 1.f);
		TestTrue(TEXT("without it both sides fall"), Over(*Plain, 60.f) < -10.f && Over(*Plain, -60.f) < -10.f);
	}

	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadBedTest, "Wattlands.Road.RoadBed",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadBedTest::RunTest(const FString& Parameters)
{
	const FWLRoadBed::FTriangle Under = FWLRoadBed::Triangle(FVector2D(700.0, 100.0), FVector2D::ZeroVector, 400.0);
	TestTrue(TEXT("the triangle right of the diagonal"), Under.Corner[0] == FIntPoint(1, 0) && Under.Corner[1] == FIntPoint(2, 0) && Under.Corner[2] == FIntPoint(2, 1));
	TestNearlyEqual(TEXT("mostly its second corner"), Under.Weight[1], 0.5, 1e-9);
	TestTrue(TEXT("and the one left of it"), FWLRoadBed::Triangle(FVector2D(500.0, 300.0), FVector2D::ZeroVector, 400.0).Corner[1] == FIntPoint(1, 1));
	TestNearlyEqual(TEXT("weights make one"), Under.Weight[0] + Under.Weight[1] + Under.Weight[2], 1.0, 1e-9);

	// A leg along X, 1 in 10 uphill, askew to the grid; the hill beside it rises 2 in 1 from the end of the verge on
	TArray<FVector> Leg;
	for (int32 i = 0; i <= 100; ++i)
	{
		Leg.Add(FVector(i * 200.0, 1130.0 + i * 37.0, 50000.0 + i * 20.0));
	}
	const auto Beside = [&Leg](const FVector2D& At)
	{
		const FVector2D Way = FVector2D(200.0, 37.0).GetSafeNormal();
		const FVector2D Rel = At - FVector2D(Leg[0]);
		const double Right = -Way.Y * Rel.X + Way.X * Rel.Y;
		return 50000.0 + FVector2D::DotProduct(Rel, Way) * 20.0 / FVector2D(200.0, 37.0).Size() - 15.0 + 2.0 * FMath::Max(Right - 475.0, 0.0);
	};
	FWLRoadBed Bed;
	Bed.SetRoad(Leg, FVector2D(-4000.0, -4000.0), 400.0);
	const auto Baked = [&](const FVector2D& At)
	{
		const FWLRoadBed::FTriangle T = FWLRoadBed::Triangle(At, Bed.OriginCm, Bed.QuadCm);
		double Z = 0.0;
		for (int32 i = 0; i < 3; ++i)
		{
			float Held = 0.f;
			const FVector2D Corner = Bed.Location(T.Corner[i]);
			Z += T.Weight[i] * (Bed.Height(Corner, Beside, Held) ? Held : Beside(Corner));
		}
		return Z;
	};
	TestTrue(TEXT("the hill cuts through the road without a bed"), FWLRoadGround::Measure(Leg, 325.0, Baked).Over > 5);
	Bed.Hold(335.0, 15.0);
	Bed.Hold(475.0, 15.0);
	const FWLRoadGround Ground = FWLRoadGround::Measure(Leg, 325.0, Baked);
	TestEqual(TEXT("not with it"), Ground.Over, 0);
	TestTrue(TEXT("and the road is carried everywhere"), Ground.DeepestCm < 20.f && Ground.Deep == 0);
	float Placed = 0.f;
	const FVector2D Verge = FVector2D(Leg[50]) + FVector2D(-70.0, 390.0);
	TestTrue(TEXT("a figure on the verge"), Bed.Height(Verge, Beside, Placed));
	TestNearlyEqual(TEXT("stands on the baked ground"), static_cast<double>(Placed), Baked(Verge), 0.1);
	float Far = 0.f;
	TestFalse(TEXT("the slope further off is its own"), Bed.Height(FVector2D(Leg[50]) + FVector2D(0.0, 2500.0), Beside, Far));

	// Two legs 24 m apart, one 8 m higher: the lower and the upper at their edges, the mean in the middle
	TArray<FVector> Pair;
	for (int32 i = 0; i <= 100; ++i)
	{
		Pair.Add(FVector(i * 200.0, 0.0, 0.0));
	}
	for (int32 i = 100; i >= 0; --i)
	{
		Pair.Add(FVector(i * 200.0, 2400.0, 800.0));
	}
	Bed.SetRoad(Pair, FVector2D::ZeroVector, 400.0);
	const auto Between = [&Bed](double Y) { return Bed.LegHeight(FVector2D(10000.0, Y), 475.0, 2975.0, 0.f); };
	TestNearlyEqual(TEXT("at the lower leg"), Between(480.0), 0.f, 1.f);
	TestNearlyEqual(TEXT("in the middle"), Between(1200.0), 400.f, 1.f);
	TestNearlyEqual(TEXT("at the upper leg"), Between(1920.0), 800.f, 1.f);

	// Edges 1.5 m apart, 5 m of height: they share triangles, and the lower leg wins them
	TArray<FVector> Low, Stack;
	for (int32 i = 0; i <= 100; ++i)
	{
		Low.Add(FVector(i * 200.0, 0.0, 0.0));
		Stack.Add(FVector(i * 200.0, 800.0, 500.0));
	}
	Stack.Add(FVector(20000.0, 100000.0, 500.0)); // far away and back, so that the legs are one course
	Stack.Add(FVector(0.0, 100000.0, 0.0));
	Stack.Append(Low);
	Bed.SetRoad(Stack, FVector2D(-4000.0, -4100.0), 400.0);
	Bed.Hold(335.0, 15.0);
	const auto Flat = [](const FVector2D&) { return 500.0; };
	const auto Stacked = [&](const FVector2D& At) { float Z = 500.f; Bed.Height(At, Flat, Z); return Z; };
	TestEqual(TEXT("the lower leg wins"), FWLRoadGround::Measure(Low, 325.0, Stacked).Over, 0);
	const FWLRoadGround Upper = FWLRoadGround::Measure(TArray<FVector>(Stack.GetData(), 101), 325.0, Stacked);
	TestTrue(TEXT("the upper one hangs there, which is what the support walls are for"), Upper.Over == 0 && Upper.Deep > 50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLLevelPadTest, "Wattlands.Road.LevelPad",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLLevelPadTest::RunTest(const FString& Parameters)
{
	const FVector2D Half(1000.0, 300.0);
	TestEqual(TEXT("on the pad"), WLRelief::PadMask(FVector2D(990.0, 0.0), FVector2D::ZeroVector, 0.f, Half, 600.f), 1.f);
	TestEqual(TEXT("off it"), WLRelief::PadMask(FVector2D(0.0, 901.0), FVector2D::ZeroVector, 0.f, Half, 600.f), 0.f);
	TestEqual(TEXT("a turned pad turns"), WLRelief::PadMask(FVector2D(0.0, 990.0), FVector2D::ZeroVector, 90.f, Half, 600.f), 1.f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLLevelPadTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	const AWLRoad* Plain = WLReliefRoad(World, [](AWLRoad&) {});
	const AWLRoad* Road = WLReliefRoad(World, [](AWLRoad& R)
	{
		FWLLevelPad& Square = R.LevelPads.AddDefaulted_GetRef();
		Square.At = FVector(50000.0, 2000.0, 105500.0);
		Square.HalfM = FVector2D(10.0, 8.0);
		FWLLevelPad& Farm = R.LevelPads.AddDefaulted_GetRef();
		Farm.At = FVector(100000.0, 4000.0, 0.0);
		Farm.bGroundHeight = true;
	});
	if (TestNotNull(TEXT("roads"), Plain) && TestNotNull(TEXT("roads"), Road))
	{
		const auto At = [](const AWLRoad& R, float X, float Y) { return R.TerrainHeight(FVector2D(X, Y), false); };
		TestNearlyEqual(TEXT("the pad has its height"), At(*Road, 50000.f, 2000.f), 105500.f, 0.1f);
		TestNearlyEqual(TEXT("level to its corner"), At(*Road, 50900.f, 2700.f), 105500.f, 0.1f);
		TestEqual(TEXT("untouched beyond its edge"), At(*Road, 51710.f, 2000.f), At(*Plain, 51710.f, 2000.f));
		TestNearlyEqual(TEXT("the pad leaves the road alone"), At(*Road, 50000.f, 200.f), At(*Plain, 50000.f, 200.f), 15.f);
		TestNearlyEqual(TEXT("a farm keeps the height of its middle"), At(*Road, 100000.f, 4000.f), At(*Plain, 100000.f, 4000.f), 0.1f);
	}

	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHairpinTextTest, "Wattlands.Road.HairpinText",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHairpinTextTest::RunTest(const FString& Parameters)
{
	// Two climbs with a descent between them, whose numbers rise; out of order on purpose
	TArray<WLHairpins::FBend> Bends;
	const auto Add = [&Bends](float Km, int32 Number, bool bUphill) { Bends.Add({ Km * 100000.f, Number, bUphill }); };
	Add(2.f, 2, true);
	Add(1.f, 3, true);
	Add(3.f, 1, true);
	Add(4.f, 1, false);
	Add(5.f, 2, false);
	Add(6.f, 2, true);
	Add(7.f, 1, true);
	WLHairpins::Group(Bends);
	TestEqual(TEXT("sorted"), Bends[0].Number, 3);
	TestEqual(TEXT("three bends in the first climb"), Bends[1].Count, 3);
	TestEqual(TEXT("its last one"), Bends[0].Last, 2);
	TestEqual(TEXT("none on the way down"), Bends[3].Count + Bends[4].Count, 0);
	TestEqual(TEXT("two in the second"), Bends[6].Count, 2);
	TArray<WLHairpins::FBend> Valley = { { 100000.f, 18, true }, { 200000.f, 3, true }, { 300000.f, 2, true }, { 400000.f, 1, true } };
	WLHairpins::Group(Valley);
	TestEqual(TEXT("the bend on the valley floor stays out"), Valley[0].Count, 1);
	TestEqual(TEXT("and the climb has its three"), Valley[1].Count, 3);
	const float Mark = 100000.f - WLHairpins::AheadCm;
	TestEqual(TEXT("40 m before the bend"), WLHairpins::Passed(Bends, Mark - 10.f, Mark + 10.f), 0);
	TestEqual(TEXT("once"), WLHairpins::Passed(Bends, Mark + 10.f, Mark + 30.f), int32(INDEX_NONE));
	TestEqual(TEXT("not on the way down"), WLHairpins::Passed(Bends, 400000.f - WLHairpins::AheadCm - 10.f, 400000.f - WLHairpins::AheadCm + 10.f), int32(INDEX_NONE));
	TestEqual(TEXT("not over a jump"), WLHairpins::Passed(Bends, 0.f, 150000.f), int32(INDEX_NONE));

	// The mist lies in the valley only, and the rock glows by a low sun only in these two worlds
	TestTrue(TEXT("mist in the morning"), WLLook::ValleyMist(TEXT("Stelvio"), 7.f) > 0.9f && WLLook::ValleyMist(TEXT("Stelvio"), 12.f) == 0.f);
	TestEqual(TEXT("no glow at night"), WLLook::RockGlow(TEXT("Sella"), 1.f, 1.f), 0.f);
	TestEqual(TEXT("none elsewhere"), WLLook::RockGlow(TEXT("Alps"), 1.f, 0.f), 0.f);

	// A lift cable of 10 + 10 m: half way round is the corner, a full turn the start
	const TArray<FVector> Cable = { FVector::ZeroVector, FVector(1000.0, 0.0, 0.0), FVector(1000.0, 1000.0, 0.0) };
	TestTrue(TEXT("a cabin at the corner"), WLCableCabin(Cable, 1000.f, 0.f).GetLocation().Equals(FVector(1000.0, 0.0, 0.0), 0.1));
	TestTrue(TEXT("half a line further"), WLCableCabin(Cable, 500.f, 0.5f).GetLocation().Equals(FVector(1000.0, 500.0, 0.0), 0.1));
	TestTrue(TEXT("round again"), WLCableCabin(Cable, 2100.f, 0.f).GetLocation().Equals(FVector(100.0, 0.0, 0.0), 0.1));
	return true;
}

#endif
