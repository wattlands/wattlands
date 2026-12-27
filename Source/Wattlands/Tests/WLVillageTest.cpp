// 121.4, 121.5: the villages: rows of houses with their pivot off the middle, on the lap and on one side path, what keeps off
// them, ponds at given places, the tractor's round, the people and the loudness of the places
#include "WLRoad.h"

#include "WLAmbience.h"
#include "WLCrowd.h"
#include "WLFields.h"
#include "WLHouseRow.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHouseRowFootprintTest, "Wattlands.HouseRow.Footprint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHouseRowFootprintTest::RunTest(const FString& Parameters)
{
	const FVector2D X(1.0, 0.0), Slant(FMath::Sqrt(0.5), FMath::Sqrt(0.5)), Half(500.0, 300.0);
	const FVector2D Zero = FVector2D::ZeroVector;
	TestTrue(TEXT("the same spot"), WLHouseRow::Overlap(Zero, X, Half, FVector2D(100.0, 0.0), X, Half));
	TestFalse(TEXT("side by side"), WLHouseRow::Overlap(Zero, X, Half, FVector2D(1001.0, 0.0), X, Half));
	TestFalse(TEXT("behind each other"), WLHouseRow::Overlap(Zero, X, Half, FVector2D(0.0, 601.0), X, Half));
	// The turned one reaches 566 cm either way, its corner points past the first house's corner
	TestTrue(TEXT("a corner inside"), WLHouseRow::Overlap(Zero, X, Half, FVector2D(0.0, 800.0), Slant, Half));
	TestFalse(TEXT("apart on the slant"), WLHouseRow::Overlap(Zero, X, Half, FVector2D(1000.0, 850.0), FVector2D(Slant.X, -Slant.Y), FVector2D(700.0, 100.0)));
	TestEqual(TEXT("inside"), WLHouseRow::Distance(FVector2D(499.0, -299.0), Zero, X, Half), 0.f);
	TestEqual(TEXT("beside"), WLHouseRow::Distance(FVector2D(600.0, 0.0), Zero, X, Half), 100.f, 0.01f);
	TestEqual(TEXT("off the corner"), WLHouseRow::Distance(FVector2D(530.0, 340.0), Zero, X, Half), 50.f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadHousesTest, "Wattlands.Road.HousesKeepOut",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadHousesTest::RunTest(const FString& Parameters)
{
	// The courtyard: its front on -Y and its pivot 2.5 m off its middle
	UStaticMesh* House = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Villages/Houses/clay_courtyard/StaticMeshes/clay_courtyard.clay_courtyard"));
	UStaticMesh* Tree = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Post = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (!TestNotNull(TEXT("house"), House) || !TestNotNull(TEXT("tree"), Tree) || !TestNotNull(TEXT("post"), Post))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadHousesTest"));
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (TestNotNull(TEXT("road spawned"), Road))
	{
		Road->LengthKm = 5.f;
		Road->HillAmplitudeM = 0.f;
		Road->bScatterBranches = true;
		Road->bHousesKeepOut = true;
		Road->BranchStartFractions = { 0.2f, 0.6f };
		Road->BranchEndFractions = { 0.35f, 0.75f };
		Road->BranchBulgesM = { 100.f, 100.f };
		FWLScatterLayer Front;
		Front.Meshes = { House };
		Front.bClosedRow = Front.bAlignToRoad = true;
		Front.bBranches = false;
		Front.FrontYawDeg = 180.f;
		Front.RowGapM = 3.f;
		Front.MinOffsetM = 3.f;
		Front.MaxOffsetM = 5.f;
		Front.StartFraction = 0.02f;
		Front.EndFraction = 0.5f;
		FWLScatterLayer Behind = Front;
		Behind.MinOffsetM = 21.f;
		Behind.MaxOffsetM = 26.f;
		Behind.EndFraction = 0.15f; // before the side path leaves
		FWLScatterLayer Side = Front;
		Side.OnlyBranch = 1;
		Side.StartFraction = 0.3f;
		Side.EndFraction = 0.7f;
		FWLScatterLayer Trees;
		Trees.Meshes = { Tree };
		Trees.SpacingM = 4.f;
		Trees.MinOffsetM = 1.f;
		Trees.MaxOffsetM = 40.f;
		FWLScatterLayer Posts = Trees;
		Posts.Meshes = { Post };
		Posts.OnlyBranch = 0;
		Road->ScatterLayers = { Trees, Posts, Front, Behind, Side };
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none

		TInlineComponentArray<USplineComponent*> Splines(Road);
		const USplineComponent* Lap = Road->GetSpline();
		const auto Off = [](const USplineComponent* Path, const FVector& At)
		{
			return FVector::Dist2D(Path->FindLocationClosestToWorldLocation(At, ESplineCoordinateSpace::World), At);
		};
		struct FPrint { FVector2D Middle, Axis, Half; };
		TArray<FPrint> Prints;
		TArray<FVector> Pieces, Cones;
		int32 Turned = 0, OnRoad = 0, TooFar = 0, OnSide = 0;
		const FBoxSphereBounds Bounds = House->GetBounds();
		TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Layers(Road);
		for (const UHierarchicalInstancedStaticMeshComponent* Layer : Layers)
		{
			for (int32 i = 0; i < Layer->GetInstanceCount(); ++i)
			{
				FTransform T;
				Layer->GetInstanceTransform(i, T);
				if (Layer->GetStaticMesh() == Tree)
				{
					Pieces.Add(T.GetLocation());
				}
				if (Layer->GetStaticMesh() == Post)
				{
					Cones.Add(T.GetLocation());
				}
				if (Layer->GetStaticMesh() != House)
				{
					continue;
				}
				const FVector Middle = T.TransformPosition(FVector(Bounds.Origin.X, Bounds.Origin.Y, 0.0));
				Prints.Add({ FVector2D(Middle), FVector2D(T.GetUnitAxis(EAxis::X)), FVector2D(Bounds.BoxExtent.X, Bounds.BoxExtent.Y) });
				const USplineComponent* Near = Lap;
				for (const USplineComponent* Path : Splines)
				{
					Near = Off(Path, Middle) < Off(Near, Middle) - 1.f ? Path : Near;
				}
				OnSide += Near != Lap ? 1 : 0;
				const FVector FrontMiddle = Middle - T.GetUnitAxis(EAxis::Y) * Bounds.BoxExtent.Y;
				const float Setback = Off(Near, FrontMiddle) - Road->RoadWidthM * 50.f;
				if (Setback < 230.f) // a straight house in a bend: a little less than its 2.5 m
				{
					++OnRoad;
					AddInfo(FString::Printf(TEXT("front %.0f cm from the asphalt, %.0f m along %s"), Setback, Near->GetDistanceAlongSplineAtLocation(Middle, ESplineCoordinateSpace::World) / 100.f, Near == Lap ? TEXT("the lap") : TEXT("a side path")));
				}
				TooFar += Setback > 550.f && Setback < 2000.f ? 1 : 0; // between the two rows
				const FVector ToRoad = (Near->FindLocationClosestToWorldLocation(Middle, ESplineCoordinateSpace::World) - Middle).GetSafeNormal2D();
				Turned += FVector::DotProduct(-T.GetUnitAxis(EAxis::Y), ToRoad) < 0.9 && Setback < 600.f ? 1 : 0;
			}
		}
		TestTrue(FString::Printf(TEXT("houses: %d"), Prints.Num()), Prints.Num() > 80);
		TestTrue(FString::Printf(TEXT("some on the side path: %d"), OnSide), OnSide > 5);
		TestEqual(TEXT("the front row looks at the road"), Turned, 0);
		TestEqual(TEXT("no front at the asphalt"), OnRoad, 0);
		TestEqual(TEXT("the pivot does not push a house back"), TooFar, 0);
		int32 Inside = 0, Trees2 = 0;
		for (int32 i = 0; i < Prints.Num(); ++i)
		{
			for (int32 k = 0; k < i; ++k)
			{
				Inside += WLHouseRow::Overlap(Prints[i].Middle, Prints[i].Axis, Prints[i].Half, Prints[k].Middle, Prints[k].Axis, Prints[k].Half) ? 1 : 0;
			}
			for (const FVector& Piece : Pieces)
			{
				Trees2 += WLHouseRow::Distance(FVector2D(Piece), Prints[i].Middle, Prints[i].Axis, Prints[i].Half) < 45.f ? 1 : 0; // the reach of the cylinder is 50 cm
			}
		}
		TestEqual(TEXT("no house in another"), Inside, 0);
		TestTrue(TEXT("trees stand"), Pieces.Num() > 500);
		TestEqual(TEXT("and none in a house"), Trees2, 0);
		int32 Strays = 0;
		for (const FVector& Cone : Cones)
		{
			float Best = TNumericLimits<float>::Max();
			for (const USplineComponent* Path : Splines)
			{
				Best = Path == Lap ? Best : FMath::Min(Best, static_cast<float>(Off(Path, Cone)));
			}
			Strays += Best > 5000.f ? 1 : 0;
		}
		TestTrue(TEXT("posts on their side path"), Cones.Num() > 20);
		TestEqual(TEXT("and nowhere else"), Strays, 0);
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadPondSitesTest, "Wattlands.Road.PondSites",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadPondSitesTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLRoadPondSitesTest"));
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	const auto Make = [&](bool bPonds)
	{
		AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
		Road->LengthKm = 5.f;
		Road->bBranch = false;
		Road->FlatWidthM = 12.f;
		Road->BlendWidthM = 40.f;
		if (bPonds)
		{
			FWLPathSite Good, OnRoad;
			Good.Fraction = 0.3f;
			Good.OffsetM = 62.f;
			OnRoad.Fraction = 0.6f;
			OnRoad.OffsetM = 30.f;
			Road->PondSites = { Good, OnRoad };
			AddExpectedError(TEXT("WL pond skipped"), EAutomationExpectedErrorFlags::Contains, 0);
		}
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		return Road;
	};
	const AWLRoad* Dry = Make(false);
	const AWLRoad* Wet = Make(true);
	const USplineComponent* Lap = Dry->GetSpline();
	const float D = 0.3f * Lap->GetSplineLength();
	const FVector Road = Lap->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FVector2D Pond(Road + Lap->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * 6200.0);
	TestTrue(TEXT("a pond beside the road"), Wet->TerrainHeight(Pond) < Road.Z - 200.f);
	int32 Moved = 0, Checked = 0;
	for (float X = -40000.f; X <= 40000.f; X += 2100.f)
	{
		for (float Y = -40000.f; Y <= 40000.f; Y += 2100.f)
		{
			const FVector2D P = Pond + FVector2D(X, Y);
			if (FVector2D::Distance(P, Pond) > 5500.0)
			{
				++Checked;
				Moved += FMath::Abs(Wet->TerrainHeight(P) - Dry->TerrainHeight(P)) > 0.01f ? 1 : 0;
			}
		}
	}
	TestTrue(TEXT("ground compared"), Checked > 1000);
	TestEqual(TEXT("nothing changes outside basin and rim"), Moved, 0);
	const float D2 = 0.6f * Lap->GetSplineLength();
	const FVector2D Refused(Lap->GetLocationAtDistanceAlongSpline(D2, ESplineCoordinateSpace::Local)
		+ Lap->GetRightVectorAtDistanceAlongSpline(D2, ESplineCoordinateSpace::Local).GetSafeNormal2D() * 3000.0);
	TestEqual(TEXT("none too near to the road"), Wet->TerrainHeight(Refused), Dry->TerrainHeight(Refused), 0.01f);
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLFieldsRoundTest, "Wattlands.Fields.Tractor",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLFieldsRoundTest::RunTest(const FString& Parameters)
{
	constexpr float Run = 9000.f, Radius = 400.f;
	const float Lap = 2.f * (Run + UE_PI * Radius);
	WLFields::FRound Last = WLFields::RoundAt(0.f, Run, Radius);
	int32 Jumps = 0, Twists = 0, Sideways = 0;
	for (float D = 10.f; D <= Lap * 1.5f; D += 10.f)
	{
		const WLFields::FRound At = WLFields::RoundAt(D, Run, Radius);
		const FVector2D Step(At.Along - Last.Along, At.Across - Last.Across);
		Jumps += FMath::Abs(Step.Size() - 10.0) > 0.1 ? 1 : 0;
		Twists += FMath::Abs(FRotator::NormalizeAxis(At.YawDeg - Last.YawDeg)) > 2.f ? 1 : 0;
		const FVector2D Nose(FMath::Cos(FMath::DegreesToRadians(At.YawDeg)), FMath::Sin(FMath::DegreesToRadians(At.YawDeg)));
		Sideways += FVector2D::DotProduct(Step.GetSafeNormal(), Nose) < 0.99 ? 1 : 0;
		Last = At;
	}
	TestEqual(TEXT("even pace"), Jumps, 0);
	TestEqual(TEXT("no sudden turn"), Twists, 0);
	TestEqual(TEXT("it drives where it looks"), Sideways, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdVillageTest, "Wattlands.Crowd.VillageSpots",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdVillageTest::RunTest(const FString& Parameters)
{
	const TArray<FVector2D> Sections = { FVector2D(0.045, 0.135), FVector2D(0.38, 0.5), FVector2D(0.79, 0.9) };
	const TArray<float> Squares = { 95000.f };
	FRandomStream One(77), Two(77);
	const TArray<WLCrowd::FVillageSpot> Spots = WLCrowd::VillageSpots(1256000.f, Sections, Squares, One);
	const TArray<WLCrowd::FVillageSpot> Again = WLCrowd::VillageSpots(1256000.f, Sections, Squares, Two);
	TestTrue(FString::Printf(TEXT("few enough that two people each stay below the 80 of AddSpectators: %d"), Spots.Num()), Spots.Num() > 12 && Spots.Num() < 37);
	for (const FVector2D& Section : Sections)
	{
		TestTrue(TEXT("somebody in every village"), Spots.ContainsByPredicate([&](const WLCrowd::FVillageSpot& S)
			{ return S.Cm > Section.X * 1256000.f && S.Cm < Section.Y * 1256000.f; }));
	}
	TestEqual(TEXT("the same every time"), Spots.Num(), Again.Num());
	int32 AtSquare = 0, Outside = 0;
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		TestEqual(TEXT("the same place"), Spots[i].Cm, Again[i].Cm);
		const float At = Spots[i].Cm / 1256000.f;
		AtSquare += FMath::Abs(Spots[i].Cm - Squares[0]) < 1000.f ? 1 : 0;
		Outside += Sections.ContainsByPredicate([At](const FVector2D& S) { return At >= S.X && At <= S.Y; }) ? 0 : 1;
	}
	TestEqual(TEXT("one on both sides of the square"), AtSquare, 2);
	TestEqual(TEXT("only in the villages"), Outside, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAudioPlacesTest, "Wattlands.Audio.Places",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAudioPlacesTest::RunTest(const FString& Parameters)
{
	using namespace WLAmbience;
	for (int32 i = 0; i < NumLoops; ++i)
	{
		TestTrue(TEXT("every loop has a name"), Name(i) && FCString::Strlen(Name(i)) > 0);
		if (i >= FirstPlace)
		{
			TestTrue(FString::Printf(TEXT("%s: a place with a reach"), Name(i)), PlaceDef(i).Gain > 0.f && PlaceDef(i).FarCm > PlaceDef(i).NearCm);
		}
	}
	TestEqual(TEXT("the bell by day"), SiteGain(0, 1.f, false), 1.f);
	TestEqual(TEXT("softly at night"), SiteGain(0, 0.f, false), 0.3f);
	TestEqual(TEXT("the rooster sleeps"), SiteGain(1, 0.f, false), 0.f);
	TestTrue(TEXT("an empty market in the rain"), SiteGain(2, 1.f, true) < 0.4f * SiteGain(2, 1.f, false));
	return true;
}

#endif
