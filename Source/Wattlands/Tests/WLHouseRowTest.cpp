#include "WLHouseRow.h"
#include "WLRoad.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// 113.2: the fronts of a closed row meet corner to corner on a straight road and on both sides of a 100 m bend
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHouseRowStepTest, "Wattlands.City.HouseRow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWLHouseRowStepTest::RunTest(const FString& Parameters)
{
	const float RadiusCm = 10000.f, HalfA = 1083.f, HalfB = 483.f;
	for (const float FrontCm : { -1420.f, 0.f, 1420.f }) // outside, middle, inside of the bend
	{
		auto FrontAt = [&](float D)
		{
			return FVector2D(FMath::Cos(D / RadiusCm), FMath::Sin(D / RadiusCm)) * (RadiusCm - FrontCm);
		};
		const float A = 5000.f;
		const float B = WLHouseRow::Ahead(FrontAt, A, HalfA + HalfB);
		TestEqual(TEXT("fronts one house apart"), float(FVector2D::Distance(FrontAt(A), FrontAt(B))), HalfA + HalfB, 1.f);
		// The corners that meet: each front is the tangent at its house's middle
		auto Corner = [&](float D, float Along)
		{
			return FrontAt(D) + FVector2D(-FMath::Sin(D / RadiusCm), FMath::Cos(D / RadiusCm)) * Along;
		};
		TestTrue(TEXT("no gap between the corners"), FVector2D::Distance(Corner(A, HalfA), Corner(B, -HalfB)) < 60.0);
	}
	auto Straight = [](float D) { return FVector2D(D, 0.0); };
	TestEqual(TEXT("straight road"), WLHouseRow::Ahead(Straight, 100.f, 1500.f), 1600.f, 0.01f);

	// Keep-outs: the cross street beside the house counts, the crowd in front of it does not
	const FVector2D Half(900.0, 600.0);
	TestTrue(TEXT("side street too close"), WLHouseRow::Blocked(FVector2D(1700.0, 100.0), 890.f, Half));
	TestFalse(TEXT("side street clear"), WLHouseRow::Blocked(FVector2D(1800.0, 100.0), 890.f, Half));
	TestFalse(TEXT("crowd at the kerb"), WLHouseRow::Blocked(FVector2D(0.0, 700.0), 300.f, Half));
	TestTrue(TEXT("basin behind the house"), WLHouseRow::Blocked(FVector2D(0.0, -3000.0), 4000.f, Half));
	return true;
}

// 113.2: the row as Scatter builds it on a real road: fronts to the road, houses beside each other, cross streets open.
// Cylinders stand in for the houses: no other part of the road uses that mesh
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHouseRowScatterTest, "Wattlands.City.HouseRowScatter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWLHouseRowScatterTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLHouseRowTest"));
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	UStaticMesh* House = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (TestNotNull(TEXT("road spawned"), Road) && TestNotNull(TEXT("house mesh"), House))
	{
		Road->bBranch = false;
		Road->HillAmplitudeM = 0.f;
		Road->CrossStreets = 4;
		FWLScatterLayer Row;
		Row.Meshes = { House };
		Row.bClosedRow = Row.bAlignToRoad = true;
		Row.MinOffsetM = Row.MaxOffsetM = 7.2f;
		Row.MinScale = 9.f; // houses of 9 to 20 m
		Row.MaxScale = 20.f;
		Road->ScatterLayers = { Row };
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		USplineComponent* Spline = Road->GetSpline();
		const float Length = Spline->GetSplineLength();
		struct FHouse { float Along, HalfCm; FVector At, Front; };
		TArray<FHouse> Sides[2];
		int32 Turned = 0;
		TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Layers(Road);
		for (const UHierarchicalInstancedStaticMeshComponent* Layer : Layers)
		{
			for (int32 i = 0; Layer->GetStaticMesh() == House && i < Layer->GetInstanceCount(); ++i)
			{
				FTransform T;
				Layer->GetInstanceTransform(i, T);
				const float Along = Spline->GetDistanceAlongSplineAtLocation(T.GetLocation(), ESplineCoordinateSpace::Local);
				const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(Along, ESplineCoordinateSpace::Local).GetSafeNormal2D();
				const FVector ToRoad = (Spline->GetLocationAtDistanceAlongSpline(Along, ESplineCoordinateSpace::Local) - T.GetLocation()).GetSafeNormal2D();
				const FVector Front = T.GetUnitAxis(EAxis::Y);
				Turned += FVector::DotProduct(Front, ToRoad) < 0.95 ? 1 : 0;
				const float HalfCm = 50.f * T.GetScale3D().X;
				Sides[FVector::DotProduct(Right, ToRoad) < 0.0 ? 1 : 0].Add({ Along, HalfCm, T.GetLocation() + Front * HalfCm, Front });
			}
		}
		TestEqual(TEXT("every front faces the road"), Turned, 0);
		for (TArray<FHouse>& Side : Sides)
		{
			TestTrue(TEXT("a row on this side"), Side.Num() > 50);
			Side.Sort([](const FHouse& A, const FHouse& B) { return A.Along < B.Along; });
			int32 Overlaps = 0, Closed = 0, InStreet = 0;
			for (int32 i = 0; i < Side.Num(); ++i)
			{
				for (int32 k = 0; k < Road->CrossStreets; ++k) // half the side street's 9.8 m
				{
					InStreet += FMath::Abs(Side[i].Along - (k + 0.5f) / Road->CrossStreets * Road->CrossStreetsEndFraction * Length) < Side[i].HalfCm + 490.f ? 1 : 0;
				}
				if (i > 0)
				{
					const double Gap = FVector::Dist2D(Side[i].At, Side[i - 1].At) - Side[i].HalfCm - Side[i - 1].HalfCm;
					Overlaps += Gap < -60.0 ? 1 : 0;
					Closed += Gap < 60.0 ? 1 : 0;
				}
			}
			TestEqual(TEXT("no house inside its neighbour"), Overlaps, 0);
			TestEqual(TEXT("the cross streets stay open"), InStreet, 0);
			TestTrue(TEXT("most houses stand wall to wall"), Closed > Side.Num() * 3 / 4);
		}
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
