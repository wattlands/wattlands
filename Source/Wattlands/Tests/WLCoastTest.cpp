#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "WLCoast.h"
#include "WLNeon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool LoadCoast(FWLNetworkData& Out)
	{
		FString Json, Error;
		return FFileHelper::LoadFileToString(Json, *FPaths::Combine(FPaths::ProjectDir(), TEXT("Scripts/coast_network.json")))
			&& ParseNetworkJson(Json, Out, Error);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCoastCableTest, "Wattlands.Coast.Cable",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCoastCableTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("left tower"), WLCableZ(0.f, 6500.f, 300.f), 6500.f);
	TestEqual(TEXT("right tower"), WLCableZ(1.f, 6500.f, 300.f), 6500.f);
	TestEqual(TEXT("sag"), WLCableZ(0.5f, 6500.f, 300.f), 300.f);
	TestNearlyEqual(TEXT("symmetric"), WLCableZ(0.2f, 6500.f, 300.f), WLCableZ(0.8f, 6500.f, 300.f), 0.1f);
	for (float U = 0.f; U <= 1.f; U += 0.05f)
	{
		TestTrue(TEXT("every hanger has a length"), WLCableZ(U, 6500.f, 300.f) > 115.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCoastSignsTest, "Wattlands.Coast.Signs",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCoastSignsTest::RunTest(const FString& Parameters)
{
	FWLNetworkData Coast;
	if (!TestTrue(TEXT("coast network"), LoadCoast(Coast)))
	{
		return false;
	}
	const TArray<FWLPlaceBoard> Boards = WLPlaceBoards(Coast.Edges, Coast.Places);
	for (int32 p = 0; p < Coast.Places.Num(); ++p)
	{
		for (int32 e = 0; e < Coast.Edges.Num(); ++e)
		{
			const FWLNetworkEdgeDef& Edge = Coast.Edges[e];
			const bool bHere = WLIsTown(Coast.Places[p]) && Edge.Bridge.IsEmpty()
				&& (Edge.FromNode == Coast.Places[p].Node || Edge.ToNode == Coast.Places[p].Node);
			const int32 Here = Boards.FilterByPredicate([&](const FWLPlaceBoard& B) { return B.Edge == e && B.Place == p; }).Num();
			TestTrue(*FString::Printf(TEXT("%s has a board on %s"), *Coast.Places[p].Name, *Edge.Id), !bHere || Here == 1);
		}
	}
	for (int32 i = 0; i < Boards.Num(); ++i)
	{
		const FWLNetworkEdgeDef& Edge = Coast.Edges[Boards[i].Edge];
		TestTrue(TEXT("inside its edge"), Boards[i].AlongM > 0.f && Boards[i].AlongM < Edge.LengthM);
		for (const FVector2D& Run : Edge.Water)
		{
			TestFalse(TEXT("none over the water"), Boards[i].AlongM > Run.X && Boards[i].AlongM < Run.Y);
		}
		for (int32 k = 0; k < i; ++k)
		{
			TestTrue(TEXT("none twice"), Boards[k].Edge != Boards[i].Edge || FMath::Abs(Boards[k].AlongM - Boards[i].AlongM) > 50.f);
		}
	}
	auto Leads = [&](const TCHAR* Edge, const TCHAR* From)
	{
		return WLArmDestination(Coast.Edges, Coast.Places, Coast.Edges.IndexOfByPredicate([Edge](const FWLNetworkEdgeDef& E) { return E.Id == Edge; }), From);
	};
	TestEqual(TEXT("the Lungomare ends at Marina Serena"), Leads(TEXT("lido"), TEXT("16_13")), TEXT("Marina Serena"));
	TestEqual(TEXT("and leads back to Portavela"), Leads(TEXT("lido"), TEXT("14.5_25")), TEXT("Portavela"));
	TestEqual(TEXT("past a node without a place"), Leads(TEXT("nord1"), TEXT("16_13")), TEXT("Calafonda"));
	TestEqual(TEXT("over the long bridge"), Leads(TEXT("ponte"), TEXT("16_13")), TEXT("Porto Isola"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCoastTownsTest, "Wattlands.Coast.Towns",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCoastTownsTest::RunTest(const FString& Parameters)
{
	FWLNetworkData Coast;
	if (!TestTrue(TEXT("coast network"), LoadCoast(Coast)))
	{
		return false;
	}
	const TArray<WLCoast::FStrip> Strips = WLCoast::TownStrips(Coast.Edges, Coast.Places);
	for (int32 p = 0; p < Coast.Places.Num(); ++p)
	{
		const int32 Here = Strips.FilterByPredicate([p](const WLCoast::FStrip& S) { return S.Place == p; }).Num();
		TestTrue(*FString::Printf(TEXT("%s has %d paved streets"), *Coast.Places[p].Name, Here), WLIsTown(Coast.Places[p]) ? Here >= 1 : Here == 0);
	}
	for (const WLCoast::FStrip& Strip : Strips)
	{
		TestTrue(TEXT("no paving on a bridge"), Coast.Edges[Strip.Edge].Bridge.IsEmpty());
		TestTrue(TEXT("inside the edge"), Strip.LengthM <= 0.5f * Coast.Edges[Strip.Edge].LengthM);
	}
	// Nothing on the paving stands in something else, all of it on the 3.5 m of slabs
	TArray<FVector2D> Places;
	for (const WLCoast::FPiece& Piece : WLCoast::StripPieces(320.f))
	{
		TestTrue(TEXT("on the slabs"), Piece.OutM > 0.3f && Piece.OutM < WLCoast::StripWidthM - 0.3f);
		Places.Add(FVector2D(Piece.AwayM, Piece.OutM));
	}
	for (const float Away : WLCoast::GroupsAwayM)
	{
		Places.Add(FVector2D(Away, WLCoast::GroupOutM));
	}
	for (int32 i = 0; i < Places.Num(); ++i)
	{
		for (int32 k = 0; k < i; ++k)
		{
			TestTrue(*FString::Printf(TEXT("%.1f m clear of %.1f m"), Places[i].X, Places[k].X), FVector2D::Distance(Places[i], Places[k]) > 2.4f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCoastPeopleTest, "Wattlands.Coast.BeachPeople",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCoastPeopleTest::RunTest(const FString& Parameters)
{
	// 6 km of sand along y = 0, land at +y
	FWLNetworkBeachDef Sand;
	Sand.Kind = TEXT("sand");
	Sand.Points = { FVector2D(0.f, 0.f), FVector2D(6000.f, 0.f) };
	TArray<FWLBeachProp> Props;
	int32 Clusters = 0;
	WLBeachProps(Sand, [](const FVector2D& P) { return P.Y; }, Props, Clusters);
	const TArray<WLCoast::FPerson> People = WLCoast::BeachPeople(Props);
	TMap<int32, int32> PerLido;
	for (const WLCoast::FPerson& Who : People)
	{
		TestTrue(TEXT("between the water and the dune"), Who.At.Y > 300.f && Who.At.Y < 3000.f);
		TestTrue(TEXT("looks somewhere"), FMath::IsNearlyEqual(static_cast<float>(Who.Face.Size()), 1.f, 0.01f));
		for (const FWLBeachProp& Prop : Props)
		{
			TestTrue(TEXT("not in a parasol"), Prop.Kind != EWLBeachProp::Parasol || FVector2D::Distance(Prop.LocationCm, Who.At) > 120.f);
		}
		++PerLido.FindOrAdd(Who.Cluster);
	}
	for (const TPair<int32, int32>& Lido : PerLido)
	{
		TestTrue(TEXT("three to six per lido"), Lido.Value >= 3 && Lido.Value <= 6);
	}
	TestTrue(TEXT("on most lidos"), PerLido.Num() >= 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCoastMotionTest, "Wattlands.Coast.Motion",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCoastMotionTest::RunTest(const FString& Parameters)
{
	// The boats go to and fro like the airship of Neon: never beyond the ends, no jump, 40 m to turn round
	WLNeon::FShuttle Before = WLNeon::Shuttle(0.0, 30000.f, 300.f, 2000.f);
	bool bInside = true, bSmooth = true;
	for (double T = 0.0; T < 500.0; T += 0.1)
	{
		const WLNeon::FShuttle Now = WLNeon::Shuttle(T, 30000.f, 300.f, 2000.f);
		const float Turned = FMath::Abs(FMath::FindDeltaAngleDegrees(Before.TurnDeg, Now.TurnDeg));
		bInside &= Now.At >= 0.f && Now.At <= 30000.f;
		bSmooth &= FMath::Abs(Now.At - Before.At) < 31.f && Turned < 4.f;
		Before = Now;
	}
	TestTrue(TEXT("a boat stays on its course"), bInside);
	TestTrue(TEXT("and never jumps"), bSmooth);
	// A gull beats its wings for a third of the time and nothing snaps in between
	int32 Beating = 0, Steps = 0;
	float Last = WLCoast::GullFlapDeg(0.f, 0.0, 1.f);
	bool bContinuous = true;
	for (double T = 0.0; T < 90.0; T += 0.01, ++Steps)
	{
		const float Flap = WLCoast::GullFlapDeg(static_cast<float>(T) * 0.35f, T, 1.f);
		bContinuous &= FMath::Abs(Flap - Last) < 4.f;
		Beating += FMath::Abs(Flap - 9.f) > 0.5f ? 1 : 0;
		Last = Flap;
	}
	TestTrue(TEXT("wings move without a snap"), bContinuous);
	TestTrue(TEXT("two thirds of the flight are gliding"), Beating > Steps / 6 && Beating < Steps / 2);
	return true;
}

#endif
