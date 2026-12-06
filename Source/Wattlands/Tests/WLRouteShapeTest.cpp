#include "WLRoad.h"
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
		USplineComponent* Spline = Seeded->GetSpline();
		TestEqual(TEXT("one point per 100 m"), Spline->GetNumberOfSplinePoints(), 80);
		TestTrue(TEXT("the seeded loop is closed"), Spline->IsClosedLoop());
		TestTrue(TEXT("the seeded loop is about 8 km long"),
			Spline->GetSplineLength() > 700000.f && Spline->GetSplineLength() < 950000.f);
	}

	// 60.4: the lap of the Stelvio world is the real route out and back, and the segment fractions refer to
	// that lap. The route file is what the builder reads, so the test reads the shipped file instead of a
	// copy of its numbers: 6 259 points every 4 m, 25.0 km up (the hairpins opened and rounded to 5 m, see
	// gpx_route.py), 50.0 km as a lap; the spline through it runs a little longer than the list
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

		// The point list is the real thing: 25.0 km up and 50.0 km as a lap. The spline rounds its corners and
		// runs a little longer, so it is compared with the list, not with a constant
		float PolylineCm = 0.f;
		for (int32 i = 1; i < Route.Num(); ++i)
		{
			PolylineCm += FVector::Dist(Route[i - 1], Route[i]);
		}
		TestNearlyEqual(TEXT("the point list is 50.3 km as a lap"), 2.f * PolylineCm / 100.f, 50300.f, 503.f);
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
				USplineComponent* Spline = Stelvio->GetSpline();
				const float Lap = Stelvio->GetRouteLengthM();
				const float ListLap = 2.f * PolylineCm / 100.f;
				TestTrue(TEXT("the lap is the point list out and back"), Lap > ListLap && Lap < ListLap * 1.03f);

				// Ascent, summit, descent: the seam in the middle of the lap is the top of the pass
				const float SummitZ = Spline->GetLocationAtDistanceAlongSpline(Lap * 100.f * 0.5f, ESplineCoordinateSpace::Local).Z;
				TestNearlyEqual(TEXT("the summit lies in the middle of the lap"), SummitZ / 100.f, 2751.f, 5.f);

				// The KOM runs from the start of the hairpins (km 9.1) to the top: 16 km and 1 350 m of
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
			}
		}
	}

	// 70.3: the Sella Ronda is a closed ring built from the recording, without an out-and-back half. The
	// test reads the shipped point list, as the builder does: 12 458 points every 4 m, 49.80 km since 74.5
	// cleaned the recording's knots and rounded its hairpins, and the seam closes over the 9 m between
	// the junction and the return ride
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
		TestNearlyEqual(TEXT("the Sella point list is 49.80 km"), PolylineCm / 100.f, 49800.f, 200.f);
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

				// The four climbs as build_sella() cuts them: Sella 1.53-5.33 km, Gardena 10.52-16.07,
				// Campolongo 25.11-31.12, Pordoi 34.99-43.72 of the 49.80 km point list. The gains are lower
				// bounds well under the measured climbs (308/249/333/615 m), so a window that misses its
				// climb fails. The route file lists the pass tops in the same order, and each arch has to sit
				// on its top
				const float Kilometres = ListLap / 1000.f;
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

// 71.3: a switchback's sign stands on the outside of the bend, so opposite the direction the road turns. The route
// records a right-hand bend as +1, a left-hand one as -1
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

#endif
