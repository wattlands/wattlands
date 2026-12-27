#include "WLRoad.h"
#include "WLWorlds.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Everything the road puts along the spline is a spline mesh: asphalt, markings, shoulder, rails, walls
	int32 CountSplineMeshes(AWLRoad* Road)
	{
		TInlineComponentArray<USplineMeshComponent*> Meshes(Road);
		return Meshes.Num();
	}

	// 70.6: how far the spline strays from the course it is built from, sampled every 5 m. A cusp swings about
	// ten metres past the point list; a road that follows its course stays within about three metres
	float MaxDeviationCm(USplineComponent* Spline, const TArray<FVector>& Course, bool bClosed)
	{
		const int32 Count = Course.Num();
		const int32 Segments = bClosed ? Count : Count - 1;
		float Worst = 0.f;
		const float Span = Spline->GetSplineLength();
		for (float Along = 0.f; Along < Span; Along += 500.f)
		{
			const FVector Point = Spline->GetLocationAtDistanceAlongSpline(Along, ESplineCoordinateSpace::Local);
			float Best = TNumericLimits<float>::Max();
			for (int32 i = 0; i < Segments; ++i)
			{
				const FVector A = Course[i];
				const FVector AB = Course[(i + 1) % Count] - A;
				const float Len2 = AB.SizeSquared();
				const float T = Len2 > KINDA_SMALL_NUMBER
					? FMath::Clamp(FVector::DotProduct(Point - A, AB) / Len2, 0.f, 1.f) : 0.f;
				Best = FMath::Min(Best, FVector::Dist(Point, A + AB * T));
			}
			Worst = FMath::Max(Worst, Best);
		}
		return Worst;
	}
}

// Heading summed over 40 m round a place of the course, positive on a right turn
static float BendWinding(const USplineComponent* Spline, float Apex)
{
	float Winding = 0.f;
	for (float D = Apex - 2000.f; D < Apex + 2000.f; D += 500.f)
	{
		Winding += FVector::CrossProduct(Spline->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local),
			Spline->GetDirectionAtDistanceAlongSpline(D + 500.f, ESplineCoordinateSpace::Local)).Z;
	}
	return Winding;
}

// 112.3: the bends of a route file against the spline built from its points: WLHairpinTurn has to give the direction
// each of them really takes in the game (UE: X forward, Y right, so a positive winding turns right)
static int32 WrongHairpins(const USplineComponent* Spline, const FJsonObject& Root, int32& OutNum)
{
	const TArray<TSharedPtr<FJsonValue>>* Hairpins = nullptr;
	OutNum = 0;
	if (!Root.TryGetArrayField(TEXT("hairpins"), Hairpins))
	{
		return 0;
	}
	int32 Wrong = 0;
	for (const TSharedPtr<FJsonValue>& Value : *Hairpins)
	{
		const TSharedPtr<FJsonObject> Hairpin = Value->AsObject();
		const FVector2D At(Hairpin->GetNumberField(TEXT("x")) * 100.0, Hairpin->GetNumberField(TEXT("y")) * 100.0);
		// The nearest point on the ground plane: the records carry no height for every bend
		int32 Nearest = 0;
		for (int32 i = 1; i < Spline->GetNumberOfSplinePoints(); ++i)
		{
			const auto Distance = [&](int32 k)
			{
				return FVector2D::DistSquared(At, FVector2D(Spline->GetLocationAtSplinePoint(k, ESplineCoordinateSpace::Local)));
			};
			Nearest = Distance(i) < Distance(Nearest) ? i : Nearest;
		}
		const float Winding = BendWinding(Spline, Spline->GetDistanceAlongSplineAtSplinePoint(Nearest));
		Wrong += Winding * WLHairpinTurn(static_cast<int32>(Hairpin->GetNumberField(TEXT("side")))) > 0.f ? 0 : 1;
		++OutNum;
	}
	return Wrong;
}

// 120.1: the generated pass of the Alps, as build_alps sets it, in a world of its own
namespace
{
	struct FPassWorld
	{
		UWorld* World = nullptr;
		AWLRoad* Road = nullptr;

		explicit FPassWorld(const TCHAR* Name)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, Name);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
			if (Road)
			{
				Road->Seed = 11;
				Road->bPassRoad = true;
				Road->PassHeightM = 960.f;
				Road->PassGradePct = 8.f;
				Road->bBranch = false;
				Road->RoadWidthM = 6.5f;
				Road->FlatWidthM = 2.25f;
				Road->BlendWidthM = 7.f;
				Road->HillAmplitudeM = 4.f;
				Road->HillScaleM = 300.f;
				Road->FinishSpawning(FTransform::Identity);
				Road->Build(); // game worlds build in BeginPlay; these tests have none
			}
		}
		~FPassWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
		// A point beside the road, metres to the right of its centre
		FVector2D Beside(float DistanceCm, float RightM) const
		{
			const USplineComponent* Spline = Road->GetSpline();
			return FVector2D(Spline->GetLocationAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local)
				+ Spline->GetRightVectorAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::Local).GetSafeNormal2D() * RightM * 100.f);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLPassHairpinsTest, "Wattlands.Road.PassHairpins",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLPassHairpinsTest::RunTest(const FString& Parameters)
{
	const FPassWorld Pass(TEXT("WLPassHairpinsTest"));
	if (!TestNotNull(TEXT("pass spawned"), Pass.Road))
	{
		return false;
	}
	const USplineComponent* Spline = Pass.Road->GetSpline();
	TestEqual(TEXT("the course of the Alps has not moved: spline points"), Spline->GetNumberOfSplinePoints(), 5171);
	const TArray<FWLHairpin>& Bends = Pass.Road->Bends();
	if (!TestEqual(TEXT("23 bends on either side"), Bends.Num(), 46))
	{
		return false;
	}
	float Before = 0.f;
	for (int32 i = 0; i < Bends.Num(); ++i)
	{
		const FWLHairpin& Bend = Bends[i];
		TestEqual(TEXT("1 at the bottom of either side"), Bend.Number, i < 23 ? i + 1 : 46 - i);
		TestEqual(TEXT("of 23"), Bend.Of, 23);
		const float Apex = Spline->GetDistanceAlongSplineAtSplineInputKey(Spline->FindInputKeyClosestToWorldLocation(Bend.At));
		TestTrue(TEXT("in lap order"), Apex > Before);
		Before = Apex;
		const FVector On = Spline->GetLocationAtDistanceAlongSpline(Apex, ESplineCoordinateSpace::Local);
		TestTrue(FString::Printf(TEXT("bend %d lies on the road: %.0f cm off"), i, FVector::Dist(On, Bend.At)), FVector::Dist(On, Bend.At) < 60.f);
		TestTrue(FString::Printf(TEXT("bend %d turns as WLHairpinTurn says"), i),
			BendWinding(Spline, Apex) * WLHairpinTurn(Bend.Side) > 1.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTerracesTest, "Wattlands.Road.Terraces",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTerracesTest::RunTest(const FString& Parameters)
{
	const FPassWorld Pass(TEXT("WLTerracesTest"));
	if (!TestNotNull(TEXT("pass spawned"), Pass.Road))
	{
		return false;
	}
	constexpr float Fraction = 0.265f, RightM = 45.f, RadiusM = 16.f;
	const float At = Fraction * Pass.Road->GetSpline()->GetSplineLength();
	const FVector2D Center = Pass.Beside(At, RightM);
	// Every 4 m round the shelf, out to 60 m
	TArray<FVector2D> Points;
	for (float X = -60.f; X <= 60.f; X += 4.f)
	{
		for (float Y = -60.f; Y <= 60.f; Y += 4.f)
		{
			Points.Add(Center + FVector2D(X, Y) * 100.0);
		}
	}
	const auto Heights = [&]()
	{
		TArray<float> Out;
		for (const FVector2D& P : Points)
		{
			Out.Add(Pass.Road->TerrainHeight(P));
		}
		return Out;
	};
	const TArray<float> Plain = Heights();
	const float RoadZ = Pass.Road->TerrainHeight(Pass.Beside(At, 0.f));
	Pass.Road->Terraces = { FVector(Fraction, RightM, RadiusM) };
	Pass.Road->Build();
	const TArray<float> Shelf = Heights();
	const float Flat = Pass.Road->TerrainHeight(Center);
	int32 Outside = 0, Bumps = 0, Moved = 0;
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		const double Out = FVector2D::Distance(Points[i], Center) / 100.0;
		Outside += Out > RadiusM + 26.5 && Shelf[i] != Plain[i] ? 1 : 0;
		Bumps += Out < RadiusM - 0.5 && FMath::Abs(Shelf[i] - Flat) > 1.f ? 1 : 0;
		Moved += FMath::Abs(Shelf[i] - Plain[i]) > 100.f ? 1 : 0;
	}
	TestEqual(TEXT("nothing moves outside radius + 26 m"), Outside, 0);
	TestEqual(TEXT("the shelf is level"), Bumps, 0);
	TestTrue(TEXT("and cut into the slope"), Moved > 20);
	TestEqual(TEXT("the ground under the road stays"), Pass.Road->TerrainHeight(Pass.Beside(At, 0.f)), RoadZ);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLSlopeWaveTest, "Wattlands.Road.SlopeWave",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLSlopeWaveTest::RunTest(const FString& Parameters)
{
	const FPassWorld Pass(TEXT("WLSlopeWaveTest"));
	if (!TestNotNull(TEXT("pass spawned"), Pass.Road))
	{
		return false;
	}
	const float Length = Pass.Road->GetSpline()->GetSplineLength();
	// The corridor ends 12.5 m from the middle of the road. The summit has open ground on both sides: no other leg within 40 m
	const auto Heights = [&](float RightM)
	{
		TArray<float> Out;
		for (float Fraction = 0.46f; Fraction < 0.48f; Fraction += 0.001f)
		{
			Out.Add(Pass.Road->TerrainHeight(Pass.Beside(Fraction * Length, RightM)));
		}
		return Out;
	};
	const TArray<float> Near = Heights(12.f), Off = Heights(-40.f);
	Pass.Road->SlopeWaveM = 5.f;
	TestTrue(TEXT("nothing inside the road corridor"), Heights(12.f) == Near);
	const TArray<float> Waves = Heights(-40.f);
	float Largest = 0.f;
	for (int32 i = 0; i < Off.Num(); ++i)
	{
		Largest = FMath::Max(Largest, FMath::Abs(Waves[i] - Off[i]));
	}
	TestTrue(FString::Printf(TEXT("bumps beside it: %.0f cm"), Largest), Largest > 50.f && Largest <= 500.f);
	Pass.Road->SlopeWaveM = 0.f;
	TestTrue(TEXT("off is the old height bit for bit"), Heights(-40.f) == Off);
	return true;
}

// 60.2: the Stelvio world is built from a point list instead of the seeded loop. The list is the ascent;
// out and back appends it reversed, and only the ascent half gets road, so the way back rides the same asphalt.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadShapeTest, "Wattlands.Road.Shape",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadShapeTest::RunTest(const FString& Parameters)
{
	// A straight hundred-point course, one point per 10 m, rising a metre per point
	TArray<FVector> Course;
	for (int32 i = 0; i < 100; ++i)
	{
		Course.Add(FVector(i * 1000.f, 0.f, i * 100.f));
	}
	TestEqual(TEXT("no shape without points"), AWLRoad::ShapeSpline({}, true).Num(), 0);
	TestEqual(TEXT("one point is no shape"), AWLRoad::ShapeSpline({ FVector::ZeroVector }, true).Num(), 0);
	TestEqual(TEXT("a one-way shape keeps its points"), AWLRoad::ShapeSpline(Course, false).Num(), 100);

	const TArray<FVector> Back = AWLRoad::ShapeSpline(Course, true);
	TestEqual(TEXT("out and back leaves out summit and start"), Back.Num(), 198);
	TestTrue(TEXT("the summit appears once"), Back[99].Equals(Course[99]));
	TestTrue(TEXT("the way back starts below the summit"), Back[100].Equals(Course[98]));
	TestTrue(TEXT("the way back ends one segment short of the start"), Back.Last().Equals(Course[1]));

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadShapeTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	// A shaped course is its own spline: one spline point per shape point, closed like the seeded loop, so
	// the closing segment carries the last piece of road back to the start and every edge has a length
	AWLRoad* Shaped = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (TestNotNull(TEXT("shaped road spawned"), Shaped))
	{
		Shaped->ShapePoints = Course;
		Shaped->bShapeIsOutAndBack = true;
		Shaped->ShapeRoadHalf = 0.5f;
		Shaped->bBranch = false;
		Shaped->HillAmplitudeM = 0.f; // the ground test below is about the shelf, not the hills on top
		Shaped->FinishSpawning(FTransform::Identity);
		Shaped->Build(); // game worlds build in BeginPlay; these tests have none
		USplineComponent* Spline = Shaped->GetSpline();
		TestEqual(TEXT("one spline point per shape point"), Spline->GetNumberOfSplinePoints(), 198);
		TestTrue(TEXT("the shaped course is a closed loop"), Spline->IsClosedLoop());
		TestNearlyEqual(TEXT("spline length is the course"), Spline->GetSplineLength(), 198.f * 1000.f,
			198.f * 1000.f * 0.03f);
		// The lap runs out and back: ascent, descent and the closing segment home
		TestNearlyEqual(TEXT("lap length"), Shaped->GetRouteLengthM(), 198.f * 10.f, 198.f * 10.f * 0.03f);
		// Both seams have the same place before and behind them; without a tangent of their own the road
		// there has no direction and the start gate is built from a zero vector
		const float Half = Spline->GetSplineLength() * 0.5f;
		const float Seams[] = { 0.f, Half };
		const TCHAR* Names[] = { TEXT("start"), TEXT("summit") };
		for (int32 k = 0; k < 2; ++k)
		{
			TestTrue(FString::Printf(TEXT("a direction at the %s"), Names[k]),
				Spline->GetTangentAtDistanceAlongSpline(Seams[k], ESplineCoordinateSpace::Local).Size() > 0.5f);
		}
		// The geometry ends 10 cm before the summit seam. Which side of it the seam itself falls on is a float
		// coin flip, so the last piece asks for a tangent where only the ascent's can be answered
		TestTrue(TEXT("the geometry ends facing up the road"),
			Spline->GetTangentAtDistanceAlongSpline(Half - 10.f, ESplineCoordinateSpace::Local).GetSafeNormal().X > 0.9f);
		// 60.3: a shaped course climbs a real pass, so the ground beside it takes the road's height instead of
		// lying on a plate at sea level. 200 m off the road the blend is done; 900 m further along the course,
		// which climbs one metre in ten, the ground lies 90 m higher. The smoothed anchor borrows some height
		// from the rest of the course, so the step is a little under 90 m: without the change the ground is
		// the flat plate here, the step 0 m
		const float StartZ = Shaped->TerrainHeight(FVector2D(0.f, 20000.f), false);
		const float LaterZ = Shaped->TerrainHeight(FVector2D(90000.f, 20000.f), false);
		TestTrue(TEXT("the ground follows a shaped course uphill"), LaterZ - StartZ > 5000.f);
	}

	// The way back lies on the way out, so only half of the course may carry geometry
	AWLRoad* Whole = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (TestNotNull(TEXT("whole road spawned"), Whole))
	{
		Whole->ShapePoints = Course;
		Whole->bShapeIsOutAndBack = true;
		Whole->ShapeRoadHalf = 1.f;
		Whole->bBranch = false;
		Whole->FinishSpawning(FTransform::Identity);
		Whole->Build(); // game worlds build in BeginPlay; these tests have none
		if (Shaped)
		{
			TestTrue(TEXT("half the course carries the geometry"),
				CountSplineMeshes(Shaped) < CountSplineMeshes(Whole) * 0.75f);
		}
	}

	// Two points are one segment, and a network needs three: the seeded loop is built instead
	AWLRoad* TooShort = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (TestNotNull(TEXT("short road spawned"), TooShort))
	{
		TooShort->ShapePoints = { FVector::ZeroVector, FVector(1000.f, 0.f, 0.f) };
		TooShort->bShapeIsOutAndBack = true;
		TooShort->ShapeRoadHalf = 0.5f;
		TooShort->LengthKm = 8.f;
		TooShort->bBranch = false;
		TooShort->FinishSpawning(FTransform::Identity);
		TooShort->Build(); // game worlds build in BeginPlay; these tests have none
		USplineComponent* Spline = TooShort->GetSpline();
		TestEqual(TEXT("two points fall back to the seeded loop"), Spline->GetNumberOfSplinePoints(), 80);
		TestTrue(TEXT("the fallback is a lap"), TooShort->GetRouteLengthM() > 0.f);
	}

	// Without a shape the seeded loop is built exactly as before: one point per 100 m, closed, about LengthKm long
	AWLRoad* Seeded = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (TestNotNull(TEXT("seeded road spawned"), Seeded))
	{
		Seeded->LengthKm = 8.f;
		Seeded->bBranch = false;
		Seeded->FinishSpawning(FTransform::Identity);
		Seeded->Build(); // game worlds build in BeginPlay; these tests have none
		USplineComponent* Spline = Seeded->GetSpline();
		TestEqual(TEXT("one point per 100 m"), Spline->GetNumberOfSplinePoints(), 80);
		TestTrue(TEXT("the seeded loop is closed"), Spline->IsClosedLoop());
		TestTrue(TEXT("the seeded loop is about 8 km long"),
			Spline->GetSplineLength() > 700000.f && Spline->GetSplineLength() < 950000.f);
	}

	// 60.4: the lap of the Stelvio world is the real route out and back, and the segment fractions refer to
	// that lap. The route file is what the builder reads, so the test reads the shipped file instead of a
	// copy of its numbers: 6 219 points every 4 m, 24.9 km up (the hairpins opened and rounded to 5 m, the line
	// straightened, see gpx_route.py), 49.8 km as a lap; the spline through it runs a little longer than the list
	FString RouteJson;
	if (TestTrue(TEXT("the Stelvio route file is there"), FFileHelper::LoadFileToString(RouteJson,
		*(FPaths::ProjectDir() / TEXT("Scripts/stelvio_route.json")))))
	{
		TArray<FVector> Route;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RouteJson);
		if (TestTrue(TEXT("the route file reads as JSON"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid()))
		{
			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			if (Root->TryGetArrayField(TEXT("points"), Points))
			{
				for (const TSharedPtr<FJsonValue>& Point : *Points)
				{
					const TArray<TSharedPtr<FJsonValue>>& XYZ = Point->AsArray();
					if (XYZ.Num() >= 3) // a broken point fails the count below instead of indexing into nothing
					{
						Route.Add(FVector(XYZ[0]->AsNumber(), XYZ[1]->AsNumber(), XYZ[2]->AsNumber()) * 100.0);
					}
				}
			}
		}
		TestTrue(TEXT("the route brings its points"), Route.Num() > 600);

		// The point list is the real thing: 24.9 km up and 49.8 km as a lap. The spline rounds its corners and
		// runs a little longer, so it is compared with the list, not with a constant
		float PolylineCm = 0.f;
		for (int32 i = 1; i < Route.Num(); ++i)
		{
			PolylineCm += FVector::Dist(Route[i - 1], Route[i]);
		}
		TestNearlyEqual(TEXT("the point list is 49.8 km as a lap"), 2.f * PolylineCm / 100.f, 49835.f, 100.f);
		if (Route.Num() >= 3)
		{
			AWLRoad* Stelvio = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
			if (TestNotNull(TEXT("Stelvio road spawned"), Stelvio))
			{
				Stelvio->ShapePoints = Route;
				Stelvio->bShapeIsOutAndBack = true;
				Stelvio->ShapeRoadHalf = 0.5f;
				Stelvio->bBranch = false;
				Stelvio->FinishSpawning(FTransform::Identity);
				Stelvio->Build(); // game worlds build in BeginPlay; these tests have none
				USplineComponent* Spline = Stelvio->GetSpline();
				const float Lap = Stelvio->GetRouteLengthM();
				const float ListLap = 2.f * PolylineCm / 100.f;
				TestTrue(TEXT("the lap is the point list out and back"), Lap > ListLap && Lap < ListLap * 1.03f);

				// Ascent, summit, descent: the seam in the middle of the lap is the top of the pass
				const float SummitZ = Spline->GetLocationAtDistanceAlongSpline(Lap * 100.f * 0.5f, ESplineCoordinateSpace::Local).Z;
				TestNearlyEqual(TEXT("the summit lies in the middle of the lap"), SummitZ / 100.f, 2751.f, 5.f);

				// The KOM runs from the start of the hairpins (km 9.0) to the top: 16 km and 1 350 m of
				// climbing, which is why the segment is a climb and not a sprint. The fractions are the ones
				// build_stelvio() sets; the test cannot read them from the map
				const float KomStartZ = Spline->GetLocationAtDistanceAlongSpline(Lap * 100.f * 0.18f, ESplineCoordinateSpace::Local).Z;
				TestTrue(TEXT("the KOM climbs to the summit"), SummitZ - KomStartZ > 120000.f);

				// 70.6: the hairpins of the recording are tight, but the spline still follows the course
				const float Deviation = MaxDeviationCm(Spline, Route, false);
				// Before the cap the spline strayed 10.8 m at the hairpins, after it 2.0 m; the limit sits between
				AddInfo(FString::Printf(TEXT("Stelvio deviation %.2f m"), Deviation / 100.f));
				TestTrue(FString::Printf(TEXT("the Stelvio follows its course (%.2f m off)"), Deviation / 100.f),
					Deviation < 500.f);

				// 112.3: signs and arrows of the switchbacks follow the turn in the game, not the one on the map
				int32 Bends = 0;
				TestEqual(TEXT("every hairpin turns as WLHairpinTurn says"), Root.IsValid() ? WrongHairpins(Spline, *Root, Bends) : -1, 0);
				TestEqual(TEXT("all hairpins of the route checked"), Bends, 48);
			}
		}
	}

	// 70.3: the Sella Ronda is a closed ring built from the recording, without an out-and-back half. The
	// test reads the shipped point list, as the builder does: 12 418 points every 4 m, 49.64 km since 74.5
	// cleaned the recording's knots and rounded its hairpins and 102.1 straightened the straight stretches,
	// and the seam closes over the 9 m between the junction and the return ride
	FString SellaJson;
	if (TestTrue(TEXT("the Sella route file is there"), FFileHelper::LoadFileToString(SellaJson,
		*(FPaths::ProjectDir() / TEXT("Scripts/sella_route.json")))))
	{
		TArray<FVector> Route;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(SellaJson);
		if (TestTrue(TEXT("the Sella route reads as JSON"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid()))
		{
			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			if (Root->TryGetArrayField(TEXT("points"), Points))
			{
				for (const TSharedPtr<FJsonValue>& Point : *Points)
				{
					const TArray<TSharedPtr<FJsonValue>>& XYZ = Point->AsArray();
					if (XYZ.Num() >= 3)
					{
						Route.Add(FVector(XYZ[0]->AsNumber(), XYZ[1]->AsNumber(), XYZ[2]->AsNumber()) * 100.0);
					}
				}
			}
		}
		TestTrue(TEXT("the Sella route brings its points"), Route.Num() > 1500);

		// Horizontal distance, as Scripts/gpx_loop.py measures the list; the climb of 6 m over a 10 m step
		// would add another 100 m over the whole ring
		float PolylineCm = 0.f;
		for (int32 i = 1; i < Route.Num(); ++i)
		{
			PolylineCm += FVector2D::Distance(FVector2D(Route[i - 1]), FVector2D(Route[i]));
		}
		TestNearlyEqual(TEXT("the Sella point list is 49.64 km"), PolylineCm / 100.f, 49636.f, 100.f);
		// A closed ring may not take a shortcut: start and end are one road width apart, not kilometres
		if (Route.Num() >= 2)
		{
			TestTrue(TEXT("the ring closes over a short seam"),
				FVector::Dist(Route[0], Route.Last()) < 5000.f);
		}
		if (Route.Num() >= 3)
		{
			AWLRoad* Sella = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
			if (TestNotNull(TEXT("Sella road spawned"), Sella))
			{
				Sella->ShapePoints = Route;
				Sella->bShapeIsOutAndBack = false;
				Sella->bBranch = false;
				Sella->FinishSpawning(FTransform::Identity);
				Sella->Build(); // game worlds build in BeginPlay; these tests have none
				USplineComponent* Spline = Sella->GetSpline();
				TestEqual(TEXT("one spline point per Sella shape point"), Spline->GetNumberOfSplinePoints(), Route.Num());
				TestTrue(TEXT("the Sella ring is a closed loop"), Spline->IsClosedLoop());
				const float Lap = Sella->GetRouteLengthM();
				const float ListLap = PolylineCm / 100.f;
				TestTrue(TEXT("the ring is the point list, rounded by the spline"),
					Lap > ListLap && Lap < ListLap * 1.03f);

				// The seam carries the levelling of the barometer drift (70.5): the ring ends where it
				// begins. Sample 2 m before the seam, because at the seam itself the closed loop returns
				// point 0 and the check could not fail
				const float StartZ = Spline->GetLocationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local).Z;
				const float NearSeamZ = Spline->GetLocationAtDistanceAlongSpline(Lap * 100.f - 200.f, ESplineCoordinateSpace::Local).Z;
				TestNearlyEqual(TEXT("the seam is level"), NearSeamZ, StartZ, 100.f);

				// 70.6: no fold. Since 74.5 the point list stands every 4 m, so the spline no longer has to
				// swing past short neighbours; before, its spacing jumped from 3 m to 70 m and it looped at
				// the hairpins, and the ribbon folded into an unmarked asphalt plate (ScreenShot00140, km 2.6)
				const float Deviation = MaxDeviationCm(Spline, Route, true);
				// 8.7 m at the tightest hairpin before the tangent cap, 2.9 m after; the limit sits between
				AddInfo(FString::Printf(TEXT("Sella deviation %.2f m"), Deviation / 100.f));
				TestTrue(FString::Printf(TEXT("the ring follows its course (%.2f m off)"), Deviation / 100.f),
					Deviation < 500.f);

				// 112.3: signs and arrows of the switchbacks follow the turn in the game, not the one on the map
				int32 Bends = 0;
				TestEqual(TEXT("every hairpin turns as WLHairpinTurn says"), Root.IsValid() ? WrongHairpins(Spline, *Root, Bends) : -1, 0);
				TestEqual(TEXT("all hairpins of the route checked"), Bends, 91);

				// The four climbs as build_sella() cuts them: Sella 1.53-5.33 km, Gardena 10.52-16.07,
				// Campolongo 25.11-31.12, Pordoi 34.99-43.72 of the 49.80 km lap the marks were measured on
				// (SELLA_MARK_LAP_KM; scaling them onto today's lap is 18 m off at most). The gains are lower
				// bounds well under the measured climbs (308/249/333/615 m), so a window that misses its
				// climb fails. The route file lists the pass tops in the same order, and each arch has to sit
				// on its top
				const float Kilometres = 49.7958f;
				const struct { const TCHAR* Name; float From; float To; float GainM; } Climbs[] = {
					{ TEXT("Sella"), 1.53f, 5.33f, 290.f },
					{ TEXT("Gardena"), 10.52f, 16.07f, 230.f },
					{ TEXT("Campolongo"), 25.11f, 31.12f, 320.f },
					{ TEXT("Pordoi"), 34.99f, 43.72f, 600.f },
				};
				const TArray<TSharedPtr<FJsonValue>>* Passes = nullptr;
				const bool bPasses = Root->TryGetArrayField(TEXT("passes"), Passes)
					&& Passes->Num() == (int32)UE_ARRAY_COUNT(Climbs);
				TestTrue(TEXT("the route file lists a top for each climb"), bPasses);
				for (int32 k = 0; k < (int32)UE_ARRAY_COUNT(Climbs); ++k)
				{
					const float FromZ = Spline->GetLocationAtDistanceAlongSpline(
						Lap * 100.f * (Climbs[k].From / Kilometres), ESplineCoordinateSpace::Local).Z;
					const float ToZ = Spline->GetLocationAtDistanceAlongSpline(
						Lap * 100.f * (Climbs[k].To / Kilometres), ESplineCoordinateSpace::Local).Z;
					TestTrue(FString::Printf(TEXT("the %s KOM climbs its pass"), Climbs[k].Name),
						ToZ - FromZ > Climbs[k].GainM * 100.f);
					if (bPasses)
					{
						const float PassZ = (*Passes)[k]->AsObject()->GetNumberField(TEXT("z"));
						TestNearlyEqual(FString::Printf(TEXT("the %s KOM ends on its pass"), Climbs[k].Name),
							ToZ / 100.f, PassZ, 10.f);
						// 102.1: the start points are kilometres of the built lap, so a new route file moves them
						const TArray<FWLStartPoint>& Starts = WLStartPoints(TEXT("Sella"));
						const float PassKm = (*Passes)[k]->AsObject()->GetNumberField(TEXT("km")) * Lap / ListLap;
						if (TestTrue(TEXT("a start point for each pass"), Starts.IsValidIndex(k + 1)))
						{
							TestNearlyEqual(FString::Printf(TEXT("the start point stands on the %s"), Climbs[k].Name),
								Starts[k + 1].Km, PassKm, 0.03f);
						}
					}
				}
			}
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 60.6: on a pass the guard rail stands on both sides of the road, except on the inside of a turn — there the
// ground 40 m to the side is the spur under the next switchback and a rail would stand against the slope. The
// sign of the rule is the whole card: with the other one every hairpin gets its rail on the wrong side
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRailSideTest, "Wattlands.Road.RailSide",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRailSideTest::RunTest(const FString& Parameters)
{
	// AlongDot is the tangent ahead against the one behind (1 = straight), Winding the heading summed over
	// 50 m (positive = right turn, UE: X forward, Y right), Side +1 to the right of travel
	TestTrue(TEXT("a straight keeps the rail on both sides"),
		WLGuardRailOnSide(1.f, 0.f, 1.f) && WLGuardRailOnSide(1.f, 0.f, -1.f));
	TestTrue(TEXT("the outside of a right turn keeps its rail"), WLGuardRailOnSide(0.f, 1.f, -1.f));
	TestFalse(TEXT("the inside of a right turn has none"), WLGuardRailOnSide(0.f, 1.f, 1.f));
	TestTrue(TEXT("the outside of a left turn keeps its rail"), WLGuardRailOnSide(0.f, -1.f, 1.f));
	TestFalse(TEXT("the inside of a left turn has none"), WLGuardRailOnSide(0.f, -1.f, -1.f));
	// The summit seam of an out-and-back course: the tangent behind already points downhill, the course is
	// straight through the seam (60.6: a 0 here took the rail off both sides for the last 25 m at the top)
	TestTrue(TEXT("the summit seam keeps both sides"), WLGuardRailOnSide(-1.f, 0.f, 1.f));
	// 112.2: only a real drop gets a rail, and none inside a place
	TestFalse(TEXT("a gentle slope has no rail"), WLRailNeeded(200.f, false));
	TestFalse(TEXT("4 m is not enough"), WLRailNeeded(400.f, false));
	TestTrue(TEXT("more than 4 m is"), WLRailNeeded(401.f, false));
	TestFalse(TEXT("a place has none"), WLRailNeeded(450.f, true));
	// Stelvio km 21.1: 21 m down to the leg below, but the mean over 80 m of ramp is negligible
	TestTrue(TEXT("a deep drop at the point keeps its rail"), WLRailNeeded(WLRailDropCm(40.f, 2100.f), false));
	TestFalse(TEXT("a bump on a gentle slope makes none"), WLRailNeeded(WLRailDropCm(300.f, 500.f), false));
	TestEqual(TEXT("a rail begins where the parapet does"), WLWallKind(-4.01f), 4);
	return true;
}

// 113.1: a road decal lies wholly between the edge lines (inner edge 0.56 m inside the asphalt), however it is turned:
// checked at the four corners of the smallest, the largest and a long patch, on the narrowest and the widest road
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLDecalRoomTest, "Wattlands.Road.DecalRoom",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLDecalRoomTest::RunTest(const FString& Parameters)
{
	for (const float WidthM : { 6.5f, 14.f })
	{
		for (const FVector2D& Size : { FVector2D(80.f, 80.f), FVector2D(160.f, 160.f), FVector2D(80.f, 160.f) })
		{
			for (int32 Deg = 0; Deg < 360; Deg += 15)
			{
				const float Yaw = FMath::DegreesToRadians(float(Deg));
				const float Room = WLDecalRoomCm(WidthM, Size, Yaw, 0.f);
				float Outermost = 0.f;
				for (const float U : { -1.f, 1.f })
				{
					for (const float V : { -1.f, 1.f })
					{
						Outermost = FMath::Max(Outermost, float(U * Size.X * FMath::Cos(Yaw) + V * Size.Y * FMath::Sin(Yaw)));
					}
				}
				TestTrue(FString::Printf(TEXT("%.1f m road, patch turned by %d: some room"), WidthM, Deg), Room > 0.f);
				TestTrue(FString::Printf(TEXT("%.1f m road, patch turned by %d: off the line"), WidthM, Deg),
					Room + Outermost < WidthM * 50.f - 56.f);
			}
		}
	}
	TestEqual(TEXT("a bend takes its share"), WLDecalRoomCm(14.f, FVector2D(100.f, 100.f), 0.f, -20.f), 520.f);
	TestEqual(TEXT("never negative"), WLDecalRoomCm(3.f, FVector2D(160.f, 160.f), 0.f, 0.f), 0.f);
	return true;
}

// 71.2: the stone walls of the Sella roadside. The thresholds are the whole card: a rise of the ground 20 m to the
// side picks one of three heights, the smallest rise a dry stone border, a real drop the parapet, and everything
// between stays a plain verge
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWallKindTest, "Wattlands.Road.WallKind",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWallKindTest::RunTest(const FString& Parameters)
{
	// Ground 20 m to the side in metres above the road: rises become walls, a gentle fall nothing
	TestEqual(TEXT("a steep rise gets the high wall"), WLWallKind(5.f), 3);
	TestEqual(TEXT("the high wall starts at 3.5 m"), WLWallKind(3.5f), 3);
	TestEqual(TEXT("just below it the mid wall"), WLWallKind(3.49f), 2);
	TestEqual(TEXT("2 m is still mid"), WLWallKind(2.f), 2);
	TestEqual(TEXT("just under 2 m is low"), WLWallKind(1.99f), 1);
	TestEqual(TEXT("1 m is low"), WLWallKind(1.f), 1);
	TestEqual(TEXT("just under 1 m is dry stone"), WLWallKind(0.99f), 0);
	TestEqual(TEXT("0.35 m is still dry stone"), WLWallKind(0.35f), 0);
	TestEqual(TEXT("a flat verge has no wall"), WLWallKind(0.34f), -1);
	TestEqual(TEXT("a gentle fall has no wall either"), WLWallKind(-3.9f), -1);
	TestEqual(TEXT("a real drop gets the parapet"), WLWallKind(-4.f), 4);
	// Three heights for the ashlar walls, the dry stone border lower, the parapet below the rail's 0.75 m
	TestEqual(TEXT("dry stone is 45 cm"), WLWallHeightM(0), 0.45f);
	TestEqual(TEXT("the low wall is 60 cm"), WLWallHeightM(1), 0.6f);
	TestEqual(TEXT("the mid wall is 1 m"), WLWallHeightM(2), 1.f);
	TestEqual(TEXT("the high wall is 1.5 m"), WLWallHeightM(3), 1.5f);
	TestTrue(TEXT("the parapet stays below the guard rail"), WLWallHeightM(4) < 0.75f);
	return true;
}

// 74.4: the concrete parapet of the Pordoi stands on the valley side, and its red-white band alternates
// in 1 m blocks. A level cross-section keeps the right side, so the parapet does not break into stubs
// where the ground dips first one way and then the other. The values are centimetres, as the terrain
// hands them over; the band index may be negative and keeps its pattern
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLParapetSideTest, "Wattlands.Road.ParapetSide",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLParapetSideTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a drop on the left puts the parapet left"), WLParapetSide(-800.f, -100.f), -1.f);
	TestEqual(TEXT("a drop on the right puts it right"), WLParapetSide(-100.f, -800.f), 1.f);
	TestEqual(TEXT("a level cross-section keeps the right side"), WLParapetSide(-200.f, -200.f), 1.f);
	TestTrue(TEXT("the first block is red"), WLBandRed(0));
	TestFalse(TEXT("the second is white"), WLBandRed(1));
	TestTrue(TEXT("the third is red again"), WLBandRed(2));
	TestFalse(TEXT("a negative index keeps the pattern"), WLBandRed(-1));
	return true;
}

// 71.3: a switchback's sign stands on the outside of the bend, so opposite the direction the road turns in the
// game (+1 to the right)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHairpinSideTest, "Wattlands.Road.HairpinSide",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHairpinSideTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a right-hand bend puts the sign on the left"), WLHairpinOutside(1), -1.f);
	TestEqual(TEXT("a left-hand bend puts it on the right"), WLHairpinOutside(-1), 1.f);
	return true;
}

// 71.5: a zone's layers stand only between its marks, while the lap-wide layers stay everywhere — the tree line
// of the Sella is such a zone, and its wood must not thin the meadow layers outside it
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadZoneTest, "Wattlands.Road.Zones",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadZoneTest::RunTest(const FString& Parameters)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!TestNotNull(TEXT("cube mesh"), Cube) || !TestNotNull(TEXT("sphere mesh"), Sphere)
		|| !TestNotNull(TEXT("cone mesh"), Cone) || !TestNotNull(TEXT("cylinder mesh"), Cylinder))
	{
		return false;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadZoneTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	FWLScatterLayer Everywhere;
	Everywhere.Meshes = { Cube };
	Everywhere.SpacingM = 40.f;
	Everywhere.MinOffsetM = 2.f;
	Everywhere.MaxOffsetM = 6.f;
	FWLScatterLayer Dense = Everywhere;
	Dense.SpacingM = 2.f; // enough instances that the count in a 200 m band is not a coin toss
	// Two zones share the mark at 0.25 with the same 5 % fade: the outgoing ramp thins while the incoming one
	// thickens, so the two add up to the middle's density — the cross-fade at a tree line
	FWLRoadsideZone ZoneA;
	ZoneA.StartFraction = 0.1f;
	ZoneA.EndFraction = 0.25f;
	ZoneA.FadeFraction = 0.05f;
	ZoneA.bFadeIn = false; // at full density from its mark on, like the first zone at the start gate
	ZoneA.Layers = { Dense };
	ZoneA.Layers[0].Meshes = { Cone };
	FWLRoadsideZone ZoneB;
	ZoneB.StartFraction = 0.25f;
	ZoneB.EndFraction = 0.5f;
	ZoneB.FadeFraction = 0.05f;
	ZoneB.Layers = { Dense };
	ZoneB.Layers[0].Meshes = { Sphere };
	// The last zone of a lap may end at or just past its finish and not fade out, or the start/finish gate would
	// stand in a clearing
	FWLScatterLayer AtTheEnd = Dense;
	AtTheEnd.Meshes = { Cylinder };
	AtTheEnd.SpacingM = 5.f;
	FWLRoadsideZone EndZone;
	EndZone.StartFraction = 0.95f;
	EndZone.EndFraction = 1.0015f;
	EndZone.FadeFraction = 0.02f;
	EndZone.bFadeOut = false;
	EndZone.Layers = { AtTheEnd };

	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("road spawned"), Road))
	{
		return false;
	}
	Road->LengthKm = 4.f;
	Road->bBranch = false;
	Road->ScatterLayers = { Everywhere };
	Road->RoadsideZones = { ZoneA, ZoneB, EndZone };
	Road->FinishSpawning(FTransform::Identity);
	Road->Build(); // game worlds build in BeginPlay; these tests have none

	// Distance along the lap of every instance of a mesh, found in the components the scatter made
	auto Distances = [Road](UStaticMesh* Mesh, TArray<float>& Out)
	{
		TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Components(Road);
		const float Length = Road->GetSpline()->GetSplineLength();
		for (UHierarchicalInstancedStaticMeshComponent* Comp : Components)
		{
			if (Comp->GetStaticMesh() != Mesh)
			{
				continue;
			}
			for (int32 i = 0; i < Comp->GetInstanceCount(); ++i)
			{
				FTransform Instance;
				Comp->GetInstanceTransform(i, Instance, false);
				Out.Add(Road->GetSpline()->GetDistanceAlongSplineAtLocation(Instance.GetLocation(), ESplineCoordinateSpace::Local) / Length);
			}
		}
	};

	TArray<float> ConeDistances;
	TArray<float> SphereDistances;
	TArray<float> LapDistances;
	TArray<float> EndDistances;
	Distances(Cone, ConeDistances);
	Distances(Sphere, SphereDistances);
	Distances(Cube, LapDistances);
	Distances(Cylinder, EndDistances);
	auto Count = [](const TArray<float>& At, float From, float To)
	{
		int32 Num = 0;
		for (const float D : At)
		{
			Num += D >= From && D < To;
		}
		return Num;
	};

	TestTrue(TEXT("the zones scatter their own layers"), ConeDistances.Num() > 200 && SphereDistances.Num() > 200);

	// The outgoing zone fades out over the same band in which the incoming one fades in, both 5 % of the lap.
	// In the middle of the lap the incoming zone stands at full density; the band before its mark holds half.
	const float BandFrom = ZoneA.EndFraction - ZoneA.FadeFraction;
	const float BandMid = ZoneA.EndFraction - ZoneA.FadeFraction * 0.5f;
	const int32 Middle = Count(SphereDistances, 0.3f, 0.35f);
	const int32 OutBand = Count(ConeDistances, BandFrom, ZoneA.EndFraction);
	const int32 InBand = Count(SphereDistances, BandFrom, ZoneB.StartFraction);
	TestTrue(TEXT("the outgoing zone thins through the shared band"),
		Count(ConeDistances, BandFrom, BandMid) > Count(ConeDistances, BandMid, ZoneA.EndFraction));
	TestTrue(TEXT("the incoming zone thickens through the shared band"),
		Count(SphereDistances, BandFrom, BandMid) < Count(SphereDistances, BandMid, ZoneB.StartFraction));
	// A linear ramp leaves about half the density in the band; the two neighbours add up to the middle's. The
	// quarter margin covers the seeded scatter.
	TestTrue(TEXT("the outgoing zone has thinned before its mark"), OutBand * 3 < Middle * 2);
	TestTrue(TEXT("both ramps add up to the middle's density"),
		(OutBand + InBand) * 4 > Middle * 3 && (OutBand + InBand) * 4 < Middle * 5);

	// The incoming zone already stands in the band before its mark — that is the cross-fade into the outgoing one
	bool bCrossFade = false;
	bool bInside = true;
	for (const float At : SphereDistances)
	{
		bCrossFade |= At < ZoneB.StartFraction;
		bInside &= At >= ZoneB.StartFraction - ZoneB.FadeFraction && At <= ZoneB.EndFraction;
	}
	TestTrue(TEXT("the zone already stands in the cross-fade band before its mark"), bCrossFade);
	TestTrue(TEXT("every instance stands between the fade band and the end mark"), bInside);

	// Without the fade-in a zone stands at full density from its mark on and nowhere before it
	bool bFromMark = true;
	for (const float At : ConeDistances)
	{
		bFromMark &= At >= ZoneA.StartFraction - 0.0005f && At <= ZoneA.EndFraction + 0.0005f;
	}
	TestTrue(TEXT("a zone without fade-in stands only from its mark on"), bFromMark);
	TestTrue(TEXT("a zone without fade-in starts at full density"),
		Count(ConeDistances, ZoneA.StartFraction, ZoneA.StartFraction + ZoneA.FadeFraction) * 4 > Middle * 3);

	// The zone's own fade-out thins it before the end mark, where no neighbour takes over
	TestTrue(TEXT("the zone thins before its end mark"),
		Count(SphereDistances, ZoneB.EndFraction - ZoneB.FadeFraction, ZoneB.EndFraction) * 3 < Middle * 2);

	// A zone that ends at the finish (or just past it) reaches the last metre of the lap
	bool bEndInside = EndDistances.Num() > 10;
	float Farthest = 0.f;
	for (const float At : EndDistances)
	{
		bEndInside &= At >= EndZone.StartFraction - EndZone.FadeFraction && At <= 1.f;
		Farthest = FMath::Max(Farthest, At);
	}
	TestTrue(TEXT("a zone past the finish still places instances on the lap"), bEndInside);
	TestTrue(TEXT("the zone reaches the last stretch of the lap"), Farthest > 0.99f);

	// The lap-wide layer is not cut by the zones: instances stand inside them and outside them
	bool bBefore = false;
	bool bInZone = false;
	bool bAfter = false;
	for (const float At : LapDistances)
	{
		bBefore |= At < ZoneA.StartFraction;
		bInZone |= At >= ZoneA.StartFraction && At <= ZoneB.EndFraction;
		bAfter |= At > ZoneB.EndFraction;
	}
	TestTrue(TEXT("the lap-wide layer stands before, inside and after the zones"), bBefore && bInZone && bAfter);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 79.4: a layer's bBranches=false keeps it on the lap. Its section is a fraction of whichever path it runs
// along, so without that a village style would repeat its houses on every ring of the world.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadBranchLayerTest, "Wattlands.Road.BranchLayers",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadBranchLayerTest::RunTest(const FString& Parameters)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (!TestNotNull(TEXT("cube mesh"), Cube) || !TestNotNull(TEXT("sphere mesh"), Sphere)
		|| !TestNotNull(TEXT("cone mesh"), Cone))
	{
		return false;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadBranchLayerTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	FWLScatterLayer OnTheLap;
	OnTheLap.Meshes = { Cube };
	OnTheLap.SpacingM = 10.f;
	OnTheLap.MinOffsetM = 2.f;
	OnTheLap.MaxOffsetM = 6.f;
	OnTheLap.bBranches = false;
	FWLScatterLayer Everywhere = OnTheLap;
	Everywhere.Meshes = { Sphere };
	Everywhere.bBranches = true; // the copy above hands the flag of the lap-only layer on

	// 79.4: an aligned row is spaced by its largest piece. A spacing far below the cone's own size would put
	// every second cone inside its neighbour if the step still measured only the piece just placed; the mixed
	// scales make a small piece alternate with a large one
	FWLScatterLayer Row;
	Row.Meshes = { Cone };
	Row.SpacingM = 2.f;
	Row.MinOffsetM = 40.f;
	Row.MaxOffsetM = 40.f;
	Row.MinScale = 1.f;
	Row.MaxScale = 2.f;
	Row.bAlignToRoad = true;
	Row.bBranches = false;

	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("road spawned"), Road))
	{
		return false;
	}
	Road->LengthKm = 4.f;
	Road->bBranch = true;
	Road->BranchStartFractions = { 0.1f };
	Road->BranchEndFractions = { 0.4f };
	Road->BranchBulgesM = { 120.f };
	Road->BranchLoopRadiiM = { 0.f };
	Road->bScatterBranches = true;
	Road->ScatterLayers = { OnTheLap, Everywhere, Row };
	Road->FinishSpawning(FTransform::Identity);
	Road->Build(); // game worlds build in BeginPlay; these tests have none
	USplineComponent* Spline = Road->GetSpline();

	// How far the farthest instance of a mesh stands from the lap: the side path bulges 120 m out, so a piece
	// of it shows up there while a lap-only layer keeps within the road width and its offsets
	auto FarthestFromLap = [Road, Spline](UStaticMesh* Mesh, int32& OutCount)
	{
		float Farthest = 0.f;
		OutCount = 0;
		TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Components(Road);
		for (UHierarchicalInstancedStaticMeshComponent* Comp : Components)
		{
			if (Comp->GetStaticMesh() != Mesh)
			{
				continue;
			}
			for (int32 i = 0; i < Comp->GetInstanceCount(); ++i)
			{
				FTransform Instance;
				Comp->GetInstanceTransform(i, Instance, false);
				const FVector Closest = Spline->FindLocationClosestToWorldLocation(
					Instance.GetLocation(), ESplineCoordinateSpace::World);
				Farthest = FMath::Max(Farthest, FVector::Dist2D(Closest, Instance.GetLocation()));
				++OutCount;
			}
		}
		return Farthest;
	};
	// 107.4: nothing of the layer that dresses the side path too may stand on that path's own asphalt. The path
	// carries a ring here, whose legs come close to each other where they meet
	{
		AWLRoad* Ring = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		Ring->LengthKm = 4.f;
		Ring->bBranch = true;
		Ring->BranchStartFractions = { 0.1f };
		Ring->BranchEndFractions = { 0.4f };
		Ring->BranchBulgesM = { 120.f };
		Ring->BranchLoopRadiiM = { 60.f };
		Ring->bScatterBranches = true;
		FWLScatterLayer Shrubs;
		Shrubs.Meshes = { Sphere };
		Shrubs.SpacingM = 0.5f;
		Shrubs.MinOffsetM = 1.f;
		Shrubs.MaxOffsetM = 40.f;
		Ring->ScatterLayers = { Shrubs };
		Ring->FinishSpawning(FTransform::Identity);
		Ring->Build();
		TInlineComponentArray<USplineComponent*> Splines(Ring);
		TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Parts(Ring);
		int32 Total = 0, OnAsphalt = 0;
		for (UHierarchicalInstancedStaticMeshComponent* Comp : Parts)
		{
			for (int32 i = 0; Comp->GetStaticMesh() == Sphere && i < Comp->GetInstanceCount(); ++i)
			{
				FTransform Instance;
				Comp->GetInstanceTransform(i, Instance, true);
				const FVector At = Instance.GetLocation();
				++Total;
				OnAsphalt += Splines.ContainsByPredicate([&](const USplineComponent* Path)
				{
					return FVector::Dist2D(At, Path->FindLocationClosestToWorldLocation(At, ESplineCoordinateSpace::World)) < Ring->RoadWidthM * 50.f;
				}) ? 1 : 0;
			}
		}
		TestTrue(TEXT("the ring is dressed"), Total > 1000);
		TestEqual(FString::Printf(TEXT("pieces on asphalt out of %d"), Total), OnAsphalt, 0);
		Ring->Destroy();
	}
	int32 LapCount = 0;
	int32 BranchCount = 0;
	const float LapReach = FarthestFromLap(Cube, LapCount);
	const float BranchReach = FarthestFromLap(Sphere, BranchCount);
	TestTrue(TEXT("the lap layer stands along the lap"), LapCount > 100);
	TestTrue(TEXT("a lap-only layer stays beside the asphalt"), LapReach < 2000.f);
	TestTrue(TEXT("the other layer also dresses the side path"), BranchCount > LapCount);
	TestTrue(TEXT("a piece of the side path stands out in the bulge"), BranchReach > 4000.f);

	// 79.4: the row stands at least the gap of its largest piece apart — the step of each side, measured along
	// the spline, never drops to the 2 m spacing the layer asks for
	TArray<float> LeftD;
	TArray<float> RightD;
	TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Components(Road);
	for (UHierarchicalInstancedStaticMeshComponent* Comp : Components)
	{
		if (Comp->GetStaticMesh() != Cone)
		{
			continue;
		}
		for (int32 i = 0; i < Comp->GetInstanceCount(); ++i)
		{
			FTransform Instance;
			Comp->GetInstanceTransform(i, Instance, false);
			const FVector Location = Instance.GetLocation();
			const float Along = Spline->GetDistanceAlongSplineAtLocation(Location, ESplineCoordinateSpace::World);
			const FVector Closest = Spline->GetLocationAtDistanceAlongSpline(Along, ESplineCoordinateSpace::World);
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(Along, ESplineCoordinateSpace::World);
			((Location - Closest).Dot(Right) > 0.f ? RightD : LeftD).Add(Along);
		}
	}
	LeftD.Sort();
	RightD.Sort();
	auto ClosestStep = [](const TArray<float>& Side)
	{
		float Closest = TNumericLimits<float>::Max();
		for (int32 i = 1; i < Side.Num(); ++i)
		{
			Closest = FMath::Min(Closest, Side[i] - Side[i - 1]);
		}
		return Closest;
	};
	const FBoxSphereBounds ConeBounds = Cone->GetBounds();
	const float ConeHalf = FMath::Max(FMath::Abs(ConeBounds.Origin.X) + ConeBounds.BoxExtent.X,
		FMath::Abs(ConeBounds.Origin.Y) + ConeBounds.BoxExtent.Y) * Row.MaxScale;
	const float ConeGap = ConeHalf * 2.f + 200.f;
	TestTrue(TEXT("the aligned row is populated"), LeftD.Num() > 100 && RightD.Num() > 100);
	TestTrue(FString::Printf(TEXT("aligned pieces keep the gap of their largest piece (%.0f and %.0f of %.0f)"),
		ClosestStep(LeftD), ClosestStep(RightD), ConeGap),
		ClosestStep(LeftD) > ConeGap * 0.98f && ClosestStep(RightD) > ConeGap * 0.98f);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 109.1: the GPU scene packs a component's three scales with one shared exponent and 15 bits of mantissa. An axis
// thinner than 1/32768 of the longest becomes 0 and takes the surface normal with it: the sea lay unlit for months
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadScaleRangeTest, "Wattlands.Road.ScaleRange",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadScaleRangeTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadScaleRangeTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("road spawned"), Road))
	{
		return false;
	}
	Road->LengthKm = 2.f;
	Road->bBranch = false;
	Road->SeaClearanceM = 5.f;
	Road->FinishSpawning(FTransform::Identity);
	Road->Build(); // game worlds build in BeginPlay; these tests have none
	float Widest = 0.f;
	TInlineComponentArray<UStaticMeshComponent*> Components(Road);
	for (UStaticMeshComponent* Comp : Components)
	{
		const FVector Scale = Comp->GetRelativeScale3D().GetAbs();
		Widest = FMath::Max(Widest, float(Scale.GetMax()));
		if (Scale.GetMin() * 32768.0 < Scale.GetMax())
		{
			AddError(FString::Printf(TEXT("%s: scale %s does not fit the GPU scene"), *Comp->GetName(), *Scale.ToString()));
		}
	}
	TestTrue(TEXT("the sea is among the pieces"), Widest >= 40000.f);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 109.3: the current in M_Water is worked out per ribbon piece from its custom primitive data: a piece has to start
// where the one before it ended, or the pattern jumps at every joint. A stone is known to every piece its wake touches
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadRiverTest, "Wattlands.Road.River",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadRiverTest::RunTest(const FString& Parameters)
{
	UMaterialInterface* Water = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Water.M_Water"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("water material"), Water) || !TestNotNull(TEXT("cube mesh"), Cube))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadRiverTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("road spawned"), Road))
	{
		return false;
	}
	Road->LengthKm = 3.f;
	Road->bBranch = false;
	Road->WaterMaterial = Water;
	Road->RiverWidthM = 14.f;
	Road->RiverOffsetM = 24.f;
	Road->RiverStartFraction = 0.1f;
	Road->RiverEndFraction = 0.6f;
	Road->RiverRocks = { Cube };
	Road->FinishSpawning(FTransform::Identity);
	Road->Build(); // game worlds build in BeginPlay; these tests have none

	TArray<TArray<float>> Pieces;
	TInlineComponentArray<USplineMeshComponent*> Meshes(Road);
	for (USplineMeshComponent* Mesh : Meshes)
	{
		if (Mesh->GetMaterial(0) && Mesh->GetMaterial(0)->GetBaseMaterial() == Water->GetBaseMaterial())
		{
			Pieces.Add(Mesh->GetCustomPrimitiveData().Data);
			TestEqual(TEXT("values per piece"), Pieces.Last().Num(), 13);
		}
	}
	TestTrue(TEXT("the river has pieces"), Pieces.Num() > 50);
	Pieces.RemoveAll([](const TArray<float>& P) { return P.Num() != 13; });
	Pieces.Sort([](const TArray<float>& A, const TArray<float>& B) { return A[8] < B[8]; });
	TSet<float> Stones;
	for (const TArray<float>& P : Pieces)
	{
		if (P[12] > 0.f)
		{
			Stones.Add(P[10]);
		}
	}
	for (int32 i = 0; i < Pieces.Num(); ++i)
	{
		const TArray<float>& P = Pieces[i];
		if (P[12] > 0.f)
		{
			TestTrue(TEXT("stone within reach of its piece"), P[10] > P[8] - 2.01f && P[10] < P[9] + 12.01f);
			TestTrue(TEXT("stone inside the river"), FMath::Abs(P[11]) < 7.f);
		}
		for (const float Stone : Stones)
		{
			if (Stone > P[8] - 1.99f && Stone < P[9] + 11.99f)
			{
				TestTrue(TEXT("piece knows the stone whose wake touches it"), P[12] > 0.f && P[10] == Stone);
			}
		}
		if (i > 0)
		{
			const TArray<float>& Q = Pieces[i - 1];
			TestEqual(TEXT("way along the river joins"), P[8], Q[9], 0.02f);
			TestEqual(TEXT("place joins"), float(FVector2D::Distance(FVector2D(P[0], P[1]), FVector2D(Q[2], Q[3]))), 0.f, 0.02f);
			TestEqual(TEXT("direction joins"), P[4] * Q[6] + P[5] * Q[7], 1.f, 0.001f);
		}
	}
	TestTrue(TEXT("stones in the river"), Stones.Num() >= 5);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 109.3: the pond of an oasis lies in a hollow: deep in the middle, and the ground is above the water all round before the
// slab of water ends, whatever its bank line
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadPondTest, "Wattlands.Road.Pond",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadPondTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("the waterline is where the bed crosses the water"), WLPondBedCm(0.f), WLPondWaterCm, 2.f);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Water = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Water.M_Water"));
	if (!TestNotNull(TEXT("cube mesh"), Cube) || !TestNotNull(TEXT("water material"), Water))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadPondTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("road spawned"), Road))
	{
		return false;
	}
	Road->LengthKm = 4.f;
	Road->bBranch = false;
	Road->WaterMaterial = Water;
	Road->bOases = true;
	Road->OasisTrees = { Cube };
	Road->FlatWidthM = 2.f; // the verge of the Desert: a wider one would reach into the pond
	Road->BlendWidthM = 25.f;
	Road->FinishSpawning(FTransform::Identity);
	Road->Build(); // game worlds build in BeginPlay; these tests have none
	int32 Ponds = 0;
	TInlineComponentArray<UStaticMeshComponent*> Components(Road);
	for (UStaticMeshComponent* Comp : Components)
	{
		if (Comp->IsA<USplineMeshComponent>() || !Comp->GetMaterial(0)
			|| Comp->GetMaterial(0)->GetBaseMaterial() != Water->GetBaseMaterial())
		{
			continue;
		}
		++Ponds;
		const FVector At = Comp->GetRelativeLocation();
		const float Surface = At.Z + Comp->GetRelativeScale3D().Z * 50.f;
		const float Half = Comp->GetRelativeScale3D().X * 50.f;
		TestTrue(TEXT("deep in the middle"), Road->TerrainHeight(FVector2D(At), false) < Surface - 120.f);
		for (int32 Deg = 0; Deg < 360; Deg += 5)
		{
			const FVector2D Dir(FMath::Cos(FMath::DegreesToRadians(Deg)), FMath::Sin(FMath::DegreesToRadians(Deg)));
			TestTrue(TEXT("land before the slab ends"), Road->TerrainHeight(FVector2D(At) + Dir * Half, false) > Surface + 2.f);
		}
	}
	TestEqual(TEXT("every oasis has its pond"), Ponds, 3);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 75.3: a clearing the map builder asks for stays free of the scatter, the roadside around it does not; low ground
// cover (the grass of a pasture) still grows in it
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadClearingTest, "Wattlands.Road.Clearings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadClearingTest::RunTest(const FString& Parameters)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (!TestNotNull(TEXT("cube mesh"), Cube) || !TestNotNull(TEXT("plane mesh"), Plane))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadClearingTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	FWLScatterLayer Dense;
	Dense.Meshes = { Cube };
	Dense.SpacingM = 2.f;
	Dense.MinOffsetM = 2.f;
	Dense.MaxOffsetM = 30.f;
	FWLScatterLayer Grass = Dense;
	Grass.Meshes = { Plane };
	Grass.bGroundCover = true;
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("road spawned"), Road))
	{
		return false;
	}
	Road->LengthKm = 4.f;
	Road->bBranch = false;
	Road->ScatterLayers = { Dense, Grass };
	// The clearing has to lie where the road will run: the seeded lap is built once without it to find the spot
	Road->FinishSpawning(FTransform::Identity);
	Road->Build(); // game worlds build in BeginPlay; these tests have none
	const float At = Road->GetSpline()->GetSplineLength() * 0.5f;
	const FVector Spot = Road->GetSpline()->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local)
		+ Road->GetSpline()->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D() * 1800.f;
	const float Radius = 1500.f;
	auto Near = [&](float Within, UStaticMesh* Mesh = nullptr)
	{
		Mesh = Mesh ? Mesh : Cube;
		int32 Num = 0;
		TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Components(Road);
		for (UHierarchicalInstancedStaticMeshComponent* Comp : Components)
		{
			for (int32 i = 0; Comp->GetStaticMesh() == Mesh && i < Comp->GetInstanceCount(); ++i)
			{
				FTransform Instance;
				Comp->GetInstanceTransform(i, Instance, false);
				Num += FVector2D::Distance(FVector2D(Instance.GetLocation()), FVector2D(Spot)) < Within;
			}
		}
		return Num;
	};
	const int32 Before = Near(Radius);
	const int32 AroundBefore = Near(Radius * 2.f) - Before;
	Road->Clearings = { FVector(Spot.X, Spot.Y, Radius) };
	Road->Build();
	TestTrue(TEXT("the scatter stands where the clearing will be before it is asked for"), Before > 5);
	TestEqual(TEXT("nothing stands in the clearing"), Near(Radius), 0);
	TestTrue(TEXT("the ring around the clearing keeps its scatter"), Near(Radius * 2.f) > AroundBefore / 2);
	TestTrue(TEXT("the grass still grows in the clearing"), Near(Radius, Plane) > 0);

	// 92.9: a second Build() from the same seed and the same properties gives the same world. A random
	// source or an unordered map in the geometry would show here.
	auto Snapshot = [&]()
	{
		TArray<FTransform> All;
		// Both kinds: HISM is a subclass, so this covers scatter, guard-rail posts and parapet blocks
		TInlineComponentArray<UInstancedStaticMeshComponent*> Components(Road);
		for (UInstancedStaticMeshComponent* Comp : Components)
		{
			for (int32 i = 0; i < Comp->GetInstanceCount(); ++i)
			{
				FTransform Instance;
				Comp->GetInstanceTransform(i, Instance, false);
				All.Add(Instance);
			}
		}
		return All;
	};
	const TArray<FTransform> First = Snapshot();
	Road->Build();
	const TArray<FTransform> Second = Snapshot();
	bool bSame = First.Num() == Second.Num();
	TestEqual(TEXT("a rebuild has the same number of instances"), Second.Num(), First.Num());
	for (int32 i = 0; bSame && i < First.Num(); ++i)
	{
		bSame = First[i].Equals(Second[i], 0.1f);
	}
	TestTrue(TEXT("a rebuild gives the same world"), bSame);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 92.9: the tunnel cutting follows MirrorToAscent, like the tunnel itself. On an out-and-back course the raw
// fraction sits on the way back while the tunnel stands on the way out, so the slope appeared mirrored.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadTunnelMaskTest, "Wattlands.Road.TunnelMask",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadTunnelMaskTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadTunnelMaskTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	auto Make = [&](bool bTunnel)
	{
		AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		if (!Road)
		{
			return static_cast<AWLRoad*>(nullptr);
		}
		Road->LengthKm = 4.f;
		Road->bBranch = false;
		Road->bShapeIsOutAndBack = true;
		Road->bTunnel = bTunnel;
		Road->TunnelFraction = 0.7f; // the tunnel sits on the way out, at 30 % of the lap
		Road->TunnelLengthM = 80.f;
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		return Road;
	};
	AWLRoad* With = Make(true);
	AWLRoad* Without = Make(false);
	if (!TestNotNull(TEXT("road with tunnel"), With) || !TestNotNull(TEXT("road without"), Without))
	{
		return false;
	}
	const float Length = With->GetSpline()->GetSplineLength();
	// the tunnel stands on the way out: MirrorToAscent of its fraction (private, so folded here)
	const float Center = FMath::Min(With->TunnelFraction * Length, Length - With->TunnelFraction * Length);
	const float Half = With->TunnelLengthM * 50.f;
	auto Sample = [](AWLRoad* Road, float D)
	{
		const FVector P = Road->GetSpline()->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector R = Road->GetSpline()->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		return FVector2D(P + R * 1000.f); // 10 m beside the road, inside the side mask
	};
	// One physical point beside the tunnel, asked of both roads: the mask has to cut it. With the raw
	// fraction no cut existed at all, because Near.Along never leaves the way out on this lap shape.
	const FVector2D Beside = Sample(With, Center);
	TestTrue(TEXT("the cutting stands under the tunnel"),
		With->TerrainHeight(Beside, false) > Without->TerrainHeight(Beside, false) + 200.f);
	// Far beyond the mask the two roads have the same ground
	const FVector2D Far = Sample(With, Center + Half + 6000.f);
	TestEqual(TEXT("far outside the mask Z is unchanged"),
		With->TerrainHeight(Far, false), Without->TerrainHeight(Far, false), 1.f);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 113.5: the climb hill of the City: smooth at top and foot, and outside its reach nothing moves
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadClimbHillTest, "Wattlands.Road.ClimbHill",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadClimbHillTest::RunTest(const FString& Parameters)
{
	// The values of build_city(): 25 m within 1,300 m, one step every 10 m
	TestEqual(TEXT("full height at the top"), WLClimbHillCm(0.f, 2500.f, 130000.f), 2500.f);
	TestEqual(TEXT("nothing at the foot"), WLClimbHillCm(130000.f, 2500.f, 130000.f), 0.f);
	TestEqual(TEXT("nothing beyond"), WLClimbHillCm(500000.f, 2500.f, 130000.f), 0.f);
	float Steepest = 0.f, Kink = 0.f, Before = 0.f;
	for (float D = 0.f; D < 140000.f; D += 1000.f)
	{
		const float Grade = (WLClimbHillCm(D, 2500.f, 130000.f) - WLClimbHillCm(D + 1000.f, 2500.f, 130000.f)) / 10.f; // %
		TestTrue(TEXT("falls all the way"), Grade >= 0.f);
		Steepest = FMath::Max(Steepest, Grade);
		Kink = FMath::Max(Kink, FMath::Abs(Grade - Before));
		Before = Grade;
	}
	TestTrue(FString::Printf(TEXT("under 3 %%: %.2f"), Steepest), Steepest > 2.8f && Steepest < 2.9f);
	TestTrue(FString::Printf(TEXT("no kink: %.3f %% per 10 m"), Kink), Kink < 0.1f);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadClimbHillTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	auto Make = [&](float HeightM)
	{
		AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		Road->LengthKm = 8.f;
		Road->bBranch = false;
		Road->ClimbHeightM = HeightM;
		Road->ClimbRadiusM = 800.f;
		Road->ClimbTopFraction = 0.4f;
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		return Road;
	};
	const AWLRoad* Flat = Make(0.f);
	const AWLRoad* Hill = Make(20.f);
	const USplineComponent* A = Flat->GetSpline();
	const USplineComponent* B = Hill->GetSpline();
	const FVector2D Top(A->GetLocationAtSplinePoint(32, ESplineCoordinateSpace::Local));
	const float Reach = (800.f + Hill->RoadWidthM * 0.5f + Hill->FlatWidthM + Hill->BlendWidthM) * 100.f + 11000.f; // the tangents carry it one point further
	int32 Moved = 0, Wrong = 0, Ground = 0;
	for (float Key = 0.f; Key < 80.f; Key += 0.1f)
	{
		const FVector P = A->GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::Local);
		const FVector Q = B->GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::Local);
		Moved += FVector2D::Distance(FVector2D(P), FVector2D(Q)) > 0.01 ? 1 : 0;
		Wrong += FMath::Abs(Q.Z - P.Z - WLClimbHillCm(FVector2D::Distance(FVector2D(P), Top), 2000.f, 80000.f)) > 20.f ? 1 : 0;
		const FVector2D Beside = FVector2D(P) * 1.2; // out in the natural ground
		if (FVector2D::Distance(Beside, Top) > Reach && FVector2D::Distance(FVector2D(P), Top) > Reach)
		{
			++Ground;
			// 1 cm: the lap is some centimetres longer, so its 2 m samples sit elsewhere on the same curve
			TestEqual(TEXT("ground outside the hill"), Hill->TerrainHeight(Beside), Flat->TerrainHeight(Beside), 1.f);
			TestEqual(TEXT("road outside the hill"), static_cast<float>(Q.Z), static_cast<float>(P.Z), 0.01f);
		}
	}
	TestEqual(TEXT("the plan view stays"), Moved, 0);
	TestEqual(TEXT("the road follows the hill"), Wrong, 0);
	TestTrue(TEXT("points outside compared"), Ground > 300);
	// The ground carries the hill, the road does not run on a dam: 400 m beside the top it still stands high
	const FVector2D Off = Top + Top.GetSafeNormal() * 40000.0;
	TestEqual(TEXT("the ground rises too"), Hill->TerrainHeight(Off) - Flat->TerrainHeight(Off), WLClimbHillCm(40000.f, 2000.f, 80000.f), 5.f);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
