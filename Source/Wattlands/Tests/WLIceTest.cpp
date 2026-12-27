#include "WLPhysics.h"
#include "WLRoad.h"
#include "Components/SplineComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLIceTest, "Wattlands.Ice.Grip",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLIceTest::RunTest(const FString& Parameters)
{
	using WLPhysics::ESurface;
	// 23.4: grip falls from dry asphalt over the rough surfaces down to ice; nothing is fully slippery
	TestEqual(TEXT("asphalt grips fully"), WLPhysics::Grip(ESurface::Asphalt), 1.f, 0.001f);
	TestTrue(TEXT("cobbles grip less"), WLPhysics::Grip(ESurface::Cobbles) < WLPhysics::Grip(ESurface::Asphalt));
	TestTrue(TEXT("gravel grips less than cobbles"), WLPhysics::Grip(ESurface::Gravel) < WLPhysics::Grip(ESurface::Cobbles));
	TestTrue(TEXT("grass grips less than gravel"), WLPhysics::Grip(ESurface::Grass) < WLPhysics::Grip(ESurface::Gravel));
	TestTrue(TEXT("snow grips less than grass"), WLPhysics::Grip(ESurface::Snow) < WLPhysics::Grip(ESurface::Grass));
	TestTrue(TEXT("ice grips least"), WLPhysics::Grip(ESurface::Ice) < WLPhysics::Grip(ESurface::Snow));
	TestTrue(TEXT("ice still grips a little"), WLPhysics::Grip(ESurface::Ice) > 0.1f);

	// The same corner allows far less speed on ice: the limit scales with the square root of the grip.
	// 50 m radius on asphalt = 54 km/h, on ice with a quarter of the lateral force half of that
	const float R50 = 0.02f;
	TestNearlyEqual(TEXT("asphalt corner"), WLPhysics::CurveSpeedLimit(R50) * 3.6f, 54.f, 0.2f);
	TestNearlyEqual(TEXT("ice corner"), WLPhysics::CurveSpeedLimit(R50, 4.5f * WLPhysics::Grip(ESurface::Ice)) * 3.6f, 27.f, 0.2f);
	TestTrue(TEXT("ice brakes earlier than gravel"),
		WLPhysics::CurveSpeedLimit(R50, 4.5f * WLPhysics::Grip(ESurface::Ice))
			< WLPhysics::CurveSpeedLimit(R50, 4.5f * WLPhysics::Grip(ESurface::Gravel)));
	return true;
}

// 118.2: the shore of the Ice world and the snowed side path over its lake
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLIceCausewayTest, "Wattlands.Road.IceCauseway",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLIceCausewayTest::RunTest(const FString& Parameters)
{
	// The shore limit as it was up to 300 m inland and under water, and none from 900 m on
	TestEqual(TEXT("beach at 30 m"), WLLapShoreCm(3000.f, 0.f, 0.f), 90.f, 0.1f);
	TestEqual(TEXT("beach at 300 m"), WLLapShoreCm(30000.f, 0.f, 0.f), 90.f + 27000.f * 0.35f, 1.f);
	TestEqual(TEXT("cliff at 300 m"), WLLapShoreCm(30000.f, 0.f, 1.f), 9.f + 29700.f * 1.5f, 1.f);
	TestEqual(TEXT("shallow bed"), WLLapShoreCm(0.f, 10000.f, 0.f), -500.f, 0.1f);
	TestEqual(TEXT("deepest bed"), WLLapShoreCm(0.f, 100000.f, 1.f), -3000.f, 0.1f);
	TestTrue(TEXT("no limit at 1,000 m"), WLLapShoreCm(100000.f, 0.f, 0.f) > 200000.f);

	TestTrue(TEXT("inside a section"), WLInSections({ FVector2D(0.1, 0.2), FVector2D(0.5, 0.6) }, 0.55f));
	TestFalse(TEXT("between two sections"), WLInSections({ FVector2D(0.1, 0.2), FVector2D(0.5, 0.6) }, 0.3f));
	TestFalse(TEXT("no sections"), WLInSections({}, 0.3f));

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLIceCausewayTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	// The course of build_ice() with its third side path alone
	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	Road->Seed = 41;
	Road->LengthKm = 16.f;
	Road->LoopAspect = 0.75f;
	Road->HillHeightM = 35.f;
	Road->HillFrequency = 3.f;
	Road->HillAmplitudeM = 7.f;
	Road->HillScaleM = 380.f;
	Road->Curviness = 0.22f;
	Road->MountainHeightM = 900.f;
	Road->MountainStartM = 300.f;
	Road->RoadWidthM = 7.f;
	Road->FlatWidthM = 2.f;
	Road->BlendWidthM = 25.f;
	Road->SeaClearanceM = 3.f;
	Road->CoastOffsetM = 60.f;
	Road->BranchStartFractions = { 0.89f };
	Road->BranchEndFractions = { 0.985f };
	Road->BranchBulgesM = { 300.f };
	Road->BranchSnow = { true };
	Road->BranchMaxGradePct = 9.f;
	FWLSegmentDef& Sprint = Road->Segments.AddDefaulted_GetRef(); // 113.7
	Sprint.Name = TEXT("Eis-Sprint");
	Sprint.StartFraction = 0.025f;
	Sprint.EndFraction = 0.055f;
	Road->FinishSpawning(FTransform::Identity);
	Road->Build(); // game worlds build in BeginPlay; these tests have none

	// 113.7: start, both ends of the sprint and four power-ups, each with its words on both faces and inside the plate
	int32 Written = 0;
	TInlineComponentArray<UTextRenderComponent*> Texts(Road);
	for (const UTextRenderComponent* Text : Texts)
	{
		if (Text->ComponentHasTag(TEXT("Arch")))
		{
			++Written;
			TestFalse(TEXT("an arch has words"), Text->Text.IsEmpty());
			// Each text faces away from its arch: its twin stands behind it
			const bool bTwin = Texts.ContainsByPredicate([Text](const UTextRenderComponent* Other)
			{
				const FVector Off = Text->GetComponentLocation() - Other->GetComponentLocation();
				return Other != Text && Other->ComponentHasTag(TEXT("Arch")) && Off.Size() < 100.f && (Off.GetSafeNormal() | Text->GetForwardVector()) > 0.99f;
			});
			TestTrue(TEXT("the words face outwards"), bTwin);
			TestTrue(FString::Printf(TEXT("'%s' fits its plate"), *Text->Text.ToString()), Text->GetTextLocalSize().Y <= Road->RoadWidthM * 100.f);
		}
	}
	TestEqual(TEXT("written faces of the arches"), Written, 14);

	const USplineComponent* Lap = Road->GetSpline();
	TArray<USplineComponent*> Splines;
	Road->GetComponents<USplineComponent>(Splines);
	const USplineComponent* Path = nullptr;
	for (const USplineComponent* Spline : Splines)
	{
		Path = Spline != Lap && Spline->GetNumberOfSplinePoints() > 2 ? Spline : Path;
	}
	if (TestNotNull(TEXT("the side path exists"), Path))
	{
		const float Length = Path->GetSplineLength();
		float Lowest = TNumericLimits<float>::Max(), Steepest = 0.f, Buried = -TNumericLimits<float>::Max(), Floating = -TNumericLimits<float>::Max();
		int32 OverLake = 0;
		for (float D = 0.f; D <= Length; D += 500.f)
		{
			const FVector P = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector T = Path->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			Lowest = FMath::Min(Lowest, static_cast<float>(P.Z));
			Steepest = FMath::Max(Steepest, static_cast<float>(FMath::Abs(T.Z) / FMath::Max(T.Size2D(), 0.01)) * 100.f);
			const float Ground = Road->TerrainHeight(FVector2D(P)) - static_cast<float>(P.Z);
			Buried = FMath::Max(Buried, Ground);
			Floating = FMath::Max(Floating, -Ground);
			OverLake += P.Z < 125.f ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("never below 1 m: %.0f cm"), Lowest), Lowest > 100.f);
		TestTrue(FString::Printf(TEXT("not steeper than 9.5 %%: %.1f"), Steepest), Steepest < 9.5f);
		TestTrue(FString::Printf(TEXT("the ground stays under it, as check_placement.py allows: %.0f cm"), Buried), Buried < 25.f);
		TestTrue(FString::Printf(TEXT("and carries it: %.0f cm"), Floating), Floating < 40.f);
		TestTrue(FString::Printf(TEXT("at least 700 m of it low over the lake: %d m"), OverLake * 5), OverLake * 5 > 700);
		for (const float D : { 0.f, Length })
		{
			const FVector End = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::World);
			TestTrue(TEXT("joins the lap within 5 cm"),
				FVector::Dist(End, Lap->FindLocationClosestToWorldLocation(End, ESplineCoordinateSpace::World)) < 5.0);
		}
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
