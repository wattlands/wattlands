#include "WLRoadNetwork.h"
#include "WLRoad.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/SplineMeshComponent.h"
#include "WLWorlds.h"
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadNetworkTest, "Wattlands.Road.Network",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadNetworkTest::RunTest(const FString& Parameters)
{
	// Square with diagonal: 100/200/100/50 m, shortcut 1-3
	FWLRoadNetwork Net;
	for (int32 i = 0; i < 4; ++i)
	{
		Net.AddNode(FVector(i * 100.f, 0.f, 0.f));
	}
	const int32 A = Net.AddEdge(0, 1, 100.f);
	const int32 B = Net.AddEdge(1, 2, 200.f);
	const int32 C = Net.AddEdge(2, 3, 100.f);
	const int32 D = Net.AddEdge(3, 0, 50.f);
	const int32 Shortcut = Net.AddEdge(1, 3, 141.f);
	FString Error;
	TestTrue(TEXT("network valid"), Net.Validate(Error));
	TestTrue(TEXT("no error text"), Error.IsEmpty());
	TestEqual(TEXT("node 0: corner"), Net.EdgesAt(0).Num(), 2);
	TestEqual(TEXT("node 1: junction"), Net.EdgesAt(1).Num(), 3);
	TestEqual(TEXT("lap"), Net.RouteLengthM({ A, B, C, D }), 450.f);
	TestEqual(TEXT("shortcut"), Net.RouteLengthM({ A, Shortcut, D }), 291.f);
	TestEqual(TEXT("unknown edge does not count"), Net.RouteLengthM({ A, 99 }), 100.f);
	{
		// 122: edges that make one line on the map
		const FWLRoadEdgePath First{ nullptr, 0.f, 400.f }, Second{ nullptr, 400.f, 800.f }, Gap{ nullptr, 900.f, 1000.f };
		const FWLRoadEdgePath Back{ nullptr, 400.f, 800.f, 0.f, WLPhysics::ESurface::Asphalt, true }, Gravel{ nullptr, 400.f, 800.f, 0.f, WLPhysics::ESurface::Gravel };
		TestTrue(TEXT("one line"), First.GoesOnIn(Second));
		TestFalse(TEXT("not over a gap, on another surface or against the spline"), First.GoesOnIn(Gap) || First.GoesOnIn(Gravel) || First.GoesOnIn(Back) || Second.GoesOnIn(First));
	}
	{
		// 122: the table of a route says what a walk over its list says. A is ridden twice
		FWLRouteTable Table;
		Table.Build(Net, { A, B, C, D, A }, [&Net](int32 Edge) { return Net.Edges[Edge].LengthM * 100.f; });
		int32 Edge = INDEX_NONE;
		float Along = 0.f;
		const auto Locate = [&](float Cm) { Table.Locate(Cm, Edge, Along); return Edge; };
		TestEqual(TEXT("length of the table"), Table.LengthM, 550.f);
		TestEqual(TEXT("the start"), Locate(0.f), A);
		TestEqual(TEXT("a node still belongs to the edge before it"), Locate(10000.f), A);
		TestEqual(TEXT("on the second edge"), Locate(15000.f), B);
		TestEqual(TEXT("50 m along it"), Along, 5000.f);
		TestEqual(TEXT("round the end"), Locate(55000.f + 31000.f), C);
		TestEqual(TEXT("before the start"), Locate(-5000.f), A);
		TestEqual(TEXT("and back again"), Table.PositionCm(C, 1000.f), 31000.f);
		TestEqual(TEXT("the first pass"), Table.PositionCm(A, 100.f), 100.f);
		TestEqual(TEXT("the second pass"), Table.PositionCm(A, 100.f, 4), 45100.f);
		TestEqual(TEXT("not on the route"), Table.PositionCm(Shortcut, 100.f), -1.f);
		Table = FWLRouteTable();
		TestEqual(TEXT("an empty route has no place"), Locate(100.f), int32(INDEX_NONE));
	}
	TestEqual(TEXT("default edge from node 1"), Net.DefaultNextEdge(1, { A, B, C, D }), B);
	TestEqual(TEXT("branch from node 1"), Net.BranchEdgeAt(1, { A, B, C, D }), Shortcut);
	TestEqual(TEXT("no branch from node 3"), Net.BranchEdgeAt(3, { A, B, C, D }), INDEX_NONE);
	// 86.3: backwards — node 3 is reached by the lap and by the shortcut, the route's edge into it is C
	TestEqual(TEXT("edges into node 3"), Net.EdgesInto(3), TArray<int32>({ C, Shortcut }));
	TestEqual(TEXT("route edge into node 3"), Net.DefaultPrevEdge(3, { A, B, C, D }), C);
	TestEqual(TEXT("nothing ends at an unknown node"), Net.DefaultPrevEdge(7, { A, B, C, D }), INDEX_NONE);
	{
		// Forward over the shortcut, then turned round: the way back leaves the shortcut onto the route edge
		// into node 1 (A) and goes on round the lap backwards (D, C)
		const TArray<int32> Lap{ A, B, C, D };
		TArray<int32> Ahead{ A };
		Ahead.Add(Net.BranchEdgeAt(Net.Edges[Ahead.Last()].To, Lap));
		Ahead.Add(Net.DefaultNextEdge(Net.Edges[Ahead.Last()].To, Lap));
		TestEqual(TEXT("forward over the shortcut"), Ahead, TArray<int32>({ A, Shortcut, D }));
		TArray<int32> Back{ Shortcut };
		for (int32 Step = 0; Step < 3; ++Step)
		{
			Back.Add(Net.DefaultPrevEdge(Net.Edges[Back.Last()].From, Lap));
		}
		TestEqual(TEXT("backwards off the shortcut and round the lap"), Back, TArray<int32>({ Shortcut, A, D, C }));
	}

	// 51.4: the side path flattens the terrain into its own corridor, but never inside the lap's corridor
	TestNearlyEqual(TEXT("side path corridor flattens the verge"), WLBranchCorridorZ(1000.f, 1.f, 900.f, 0.f), 900.f, 0.01f);
	TestNearlyEqual(TEXT("side path corridor keeps the lap height under the lap"),
		WLBranchCorridorZ(1000.f, 0.f, 1200.f, 0.f), 1000.f, 0.01f);
	TestNearlyEqual(TEXT("side path corridor fades into the natural ground"),
		WLBranchCorridorZ(1000.f, 1.f, 900.f, 1.f), 1000.f, 0.01f);
	TestNearlyEqual(TEXT("side path corridor halfway"), WLBranchCorridorZ(1000.f, 0.5f, 900.f, 0.f), 950.f, 0.01f);
	// 98.8: in the lap's blend band the side path's corridor holds in full where the side path is nearer (Desert:
	// half road 350, flat strip 550)
	TestNearlyEqual(TEXT("corridor blend: on the side path in the lap's band"), WLBranchCorridorBlend(0.2f, 1500.f, 0.f, 350.f, 550.f), 1.f, 0.001f);
	TestNearlyEqual(TEXT("corridor blend: lap protected while the side path is a half road away"),
		WLBranchCorridorBlend(0.f, 0.f, 350.f, 350.f, 550.f), 0.f, 0.001f);
	TestNearlyEqual(TEXT("corridor blend: halfway between the two roads"), WLBranchCorridorBlend(0.2f, 1000.f, 1000.f, 350.f, 550.f), 0.5f, 0.001f);
	TestNearlyEqual(TEXT("corridor blend: beyond the band the lap's blend"), WLBranchCorridorBlend(1.f, 0.f, 5000.f, 350.f, 550.f), 1.f, 0.001f);
	TestNearlyEqual(TEXT("corridor blend: the lap's wide flat strip stays the lap's (City)"),
		WLBranchCorridorBlend(0.f, 4000.f, 0.f, 700.f, 8200.f), 0.f, 0.001f);
	{
		// 106.3: the side path's distance to the lap alone (its shoulder and fringe stay clear of the junction).
		// A ring of samples every 2 degrees at radius 1000 cm
		TArray<FVector> Ring;
		for (int32 i = 0; i < 180; ++i)
		{
			const float Angle = UE_TWO_PI * i / 180.f;
			Ring.Add(FVector(1000.f * FMath::Cos(Angle), 1000.f * FMath::Sin(Angle), 0.f));
		}
		TestNearlyEqual(TEXT("lap distance on the ring"), WLSampleDistanceCm(Ring, FVector2D(1000.f, 0.f)), 0.f, 2.f);
		TestNearlyEqual(TEXT("lap distance in the middle"), WLSampleDistanceCm(Ring, FVector2D(0.f, 0.f)), 1000.f, 2.f);
		TestNearlyEqual(TEXT("lap distance halfway out"), WLSampleDistanceCm(Ring, FVector2D(0.f, 500.f)), 500.f, 2.f);
		// between the last sample and the first: the nearest one (179, 15 cm away) lies 20 cm off the exact ring,
		// so the answer is the chord to that sample, not the 20 cm of the point to the ring
		TestNearlyEqual(TEXT("lap distance at the seam"), WLSampleDistanceCm(Ring, FVector2D(1000.f, -20.f)), 14.9f, 0.5f);
		TestTrue(TEXT("no samples, no distance"), WLSampleDistanceCm(TArray<FVector>(), FVector2D::ZeroVector) > 1e30f);
	}
	{
		// 106.3: the mouths where another road meets (the fringe over the asphalt edge stops there). Node 1 and
		// node 3 of the square carry the shortcut, nodes 0 and 2 are plain corners
		const TArray<FVector> Spots = WLJunctionSpots(Net);
		TestEqual(TEXT("junction spots: the two T-junctions"), Spots.Num(), 2);
		TestTrue(TEXT("junction spot at node 1"), Spots.Contains(FVector(100.f, 0.f, 0.f)));
		TestTrue(TEXT("junction spot at node 3"), Spots.Contains(FVector(300.f, 0.f, 0.f)));
	}
	// The Desert case: dune bank 3 m over the lap 15 m out, the side path at lap height is cut out of it
	TestNearlyEqual(TEXT("side path cuts through the bank beside the lap"),
		WLBranchCorridorZ(1300.f, WLBranchCorridorBlend(0.32f, 1500.f, 0.f, 350.f, 550.f), -13.f, 0.f), -13.f, 0.01f);
	// 51.4: both roads of a crossing take the shared height inside the junction and ramp back to their own
	TestNearlyEqual(TEXT("crossing keeps the shared height"), WLBranchLevelKeep(500.f, 1000.f, 1200.f), 0.f, 0.001f);
	TestNearlyEqual(TEXT("crossing returns to its own height beyond the ramp"), WLBranchLevelKeep(3000.f, 1000.f, 1200.f), 1.f, 0.001f);
	TestNearlyEqual(TEXT("crossing ramps halfway"), WLBranchLevelKeep(1600.f, 1000.f, 1200.f), 0.5f, 0.01f);
	TestNearlyEqual(TEXT("crossing without a ramp steps"), WLBranchLevelKeep(1001.f, 1000.f, 0.f), 1.f, 0.001f);
	TestNearlyEqual(TEXT("crossing: edge of the junction area"), WLBranchLevelKeep(1000.f, 1000.f, 1200.f), 0.f, 0.001f);
	TestNearlyEqual(TEXT("crossing: edge of the ramp"), WLBranchLevelKeep(2200.f, 1000.f, 1200.f), 1.f, 0.001f);
	// 51.4: the corridor follows the nearest side path — distance and height between its 10 m samples
	{
		TArray<FVector> Path;
		Path.Add(FVector(0.f, 0.f, 100.f));
		Path.Add(FVector(1000.f, 0.f, 300.f));
		Path.Add(FVector(2000.f, 0.f, 300.f));
		const TArray<FIntPoint> Ranges{ FIntPoint(0, 3) };
		const FWLBranchNear Middle = WLBranchNearest(Path, Ranges, FVector2D(500.f, 400.f));
		TestEqual(TEXT("side path: distance"), Middle.Distance, 400.f, 0.5f);
		TestEqual(TEXT("side path: height interpolated"), Middle.RoadZ, 200.f, 0.5f);
		// Beyond the coarse window the true nearest is still found (the window grows with the distance)
		const FWLBranchNear Far = WLBranchNearest(Path, Ranges, FVector2D(50000.f, 0.f));
		TestEqual(TEXT("side path: far beyond the window"), Far.Distance, 48000.f, 1.f);
		TestEqual(TEXT("side path: far height at the end"), Far.RoadZ, 300.f, 0.5f);
		// A path without a segment (one sample in its range) has no height; the corridor stays off
		TestEqual(TEXT("side path: range without a segment"), WLBranchNearest(Path, { FIntPoint(0, 1) }, FVector2D(0.f, 0.f)).Distance,
			TNumericLimits<float>::Max(), 0.f);
		// Several paths share one sample array; the nearest one anywhere in it counts, not just the first range
		TArray<FVector> TwoPaths;
		TwoPaths.Add(FVector(0.f, 0.f, 500.f));
		TwoPaths.Add(FVector(1000.f, 0.f, 500.f));
		TwoPaths.Add(FVector(0.f, 5000.f, 100.f));
		TwoPaths.Add(FVector(1000.f, 5000.f, 100.f));
		const FWLBranchNear Second = WLBranchNearest(TwoPaths, { FIntPoint(0, 2), FIntPoint(2, 2) }, FVector2D(500.f, 4500.f));
		TestEqual(TEXT("side path: second range"), Second.Distance, 500.f, 0.5f);
		TestEqual(TEXT("side path: height from the second range"), Second.RoadZ, 100.f, 0.5f);
	}
	TestEqual(TEXT("no default edge from node 9"), Net.DefaultNextEdge(9, { A, B, C, D }), INDEX_NONE);

	// Side path as a chain like in the real network: intermediate node without default edge, it continues on the side path there
	FWLRoadNetwork Chain;
	for (int32 i = 0; i < 3; ++i)
	{
		Chain.AddNode(FVector(i * 100.f, 0.f, 0.f));
	}
	const int32 M0 = Chain.AddEdge(0, 1, 100.f);
	const int32 M1 = Chain.AddEdge(1, 2, 100.f);
	const int32 M2 = Chain.AddEdge(2, 0, 100.f);
	Chain.AddNode(FVector(150.f, 100.f, 0.f));
	const int32 In = Chain.AddEdge(1, 3, 50.f);
	const int32 Out = Chain.AddEdge(3, 2, 50.f);
	const TArray<int32> Round{ M0, M1, M2 };
	TestEqual(TEXT("chain: branch from node 1"), Chain.BranchEdgeAt(1, Round), In);
	TestEqual(TEXT("chain: no default path at the intermediate node"), Chain.DefaultNextEdge(3, Round), INDEX_NONE);
	TestEqual(TEXT("chain: side path continues at the intermediate node"), Chain.BranchEdgeAt(3, Round), Out);
	TestEqual(TEXT("chain: rejoin from node 2"), Chain.DefaultNextEdge(2, Round), M2);

	// Route over the side path
	const TArray<int32> Detour{ In, Out, M2, M0 };
	TestEqual(TEXT("route with side path"), Chain.RouteLengthM(Detour), 300.f);
	TestEqual(TEXT("route takes the side path"), Chain.DefaultNextEdge(1, Detour), In);
	// On the side-path lap the main road is the branch the other way round
	TestEqual(TEXT("main road becomes the alternative"), Chain.BranchEdgeAt(1, Detour), M1);
	// Point-to-point course (17.3): start on the lap, finish in the middle of the side path
	TArray<int32> ToPlace;
	TestTrue(TEXT("way to the place"), Chain.ComposeWaypointRoute({ 0, 3 }, ToPlace, Error));
	TestEqual(TEXT("way to the place: edges"), ToPlace, TArray<int32>({ M0, In }));
	TestEqual(TEXT("way to the place: length"), Chain.RouteLengthM(ToPlace), 150.f);
	TestEqual(TEXT("way to the place: open course"), Chain.IsClosedWalk(ToPlace), false);

	// Lap 0-1-2-3-4-5, two side paths crossing in the middle (13.8): a loop takes one
	// to the junction and the other from there back to the lap
	FWLRoadNetwork Cross;
	for (int32 i = 0; i < 6; ++i)
	{
		Cross.AddNode(FVector(i * 100.f, 0.f, 0.f));
	}
	TArray<int32> Hex;
	for (int32 i = 0; i < 6; ++i)
	{
		Hex.Add(Cross.AddEdge(i, (i + 1) % 6, 100.f));
	}
	const int32 Junction = Cross.AddNode(FVector(150.f, 100.f, 0.f));
	const int32 A0 = Cross.AddEdge(1, Junction, 80.f);
	const int32 A1 = Cross.AddEdge(Junction, 4, 80.f);
	const int32 B0 = Cross.AddEdge(2, Junction, 80.f);
	const int32 B1 = Cross.AddEdge(Junction, 5, 80.f);
	TestTrue(TEXT("lap closes"), Cross.IsClosedWalk(Hex));
	TestFalse(TEXT("open sequence"), Cross.IsClosedWalk({ Hex[0], Hex[2] }));
	TestFalse(TEXT("edge missing"), Cross.IsClosedWalk({ Hex[0], 99 }));
	TArray<int32> CrossLap;
	TestTrue(TEXT("loop A to B"), Cross.ComposeCrossingLap(Hex, 1, 5, { A0 }, { B1 }, CrossLap));
	TestTrue(TEXT("loop is closed"), Cross.IsClosedWalk(CrossLap));
	TestTrue(TEXT("loop: first A and B, then back along the lap"),
		CrossLap == TArray<int32>({ A0, B1, Hex[5], Hex[0] }));
	TestEqual(TEXT("loop: length"), Cross.RouteLengthM(CrossLap), 360.f);
	TestEqual(TEXT("loop: entry at the branch"), Cross.DefaultNextEdge(1, CrossLap), A0);
	TestTrue(TEXT("loop B to A"), Cross.ComposeCrossingLap(Hex, 2, 4, { B0 }, { A1 }, CrossLap));
	TestEqual(TEXT("loop B to A: two shortcuts and four lap pieces"), CrossLap.Num(), 6);
	TestEqual(TEXT("loop B to A: end at the lap piece"), CrossLap.Last(), Hex[1]);
	// Crossing with exit before entry: then the piece of the lap in between instead of over the lap end
	const int32 Chord = Cross.AddEdge(5, 1, 50.f);
	TArray<int32> Short;
	TestTrue(TEXT("loop backwards along the lap"), Cross.ComposeCrossingLap(Hex, 4, 1, { Hex[4] }, { Chord }, Short));
	TestTrue(TEXT("short way instead of almost the whole lap"), Short == TArray<int32>({ Hex[4], Chord, Hex[1], Hex[2], Hex[3] }));
	TSet<int32> Unique;
	for (const int32 Edge : Short)
	{
		Unique.Add(Edge);
	}
	TestEqual(TEXT("no edge twice"), Unique.Num(), Short.Num());
	TestFalse(TEXT("without side path piece"), Cross.ComposeCrossingLap(Hex, 1, 5, {}, { B1 }, CrossLap));
	TestFalse(TEXT("edge outside the lap"), Cross.ComposeCrossingLap(Hex, 1, 5, { A0 }, { 99 }, CrossLap));

	// Path search and routes from waypoints (17.2): each leg the shortest way in the direction of travel
	TArray<int32> Path;
	TestTrue(TEXT("path to the far corner"), Net.FindPath(0, 3, Path));
	TestTrue(TEXT("path takes the shortcut"), Path == TArray<int32>({ A, Shortcut }));
	TestEqual(TEXT("path length"), Net.RouteLengthM(Path), 241.f);
	TestTrue(TEXT("path along the lap"), Net.FindPath(0, 2, Path));
	TestTrue(TEXT("path along the lap: two edges"), Path == TArray<int32>({ A, B }));
	TestTrue(TEXT("path against the shortcut direction"), Net.FindPath(3, 1, Path));
	TestTrue(TEXT("path against the shortcut direction: round the lap start"), Path == TArray<int32>({ D, A }));
	TestTrue(TEXT("path to itself"), Net.FindPath(1, 1, Path));
	TestTrue(TEXT("path to itself is empty"), Path.IsEmpty());
	TestFalse(TEXT("path to an unknown node"), Net.FindPath(0, 9, Path));
	TestFalse(TEXT("path from an unknown node"), Net.FindPath(9, 0, Path));

	TArray<int32> Composed;
	FString RouteError;
	TestTrue(TEXT("out and back"), Net.ComposeWaypointRoute({ 0, 3, 0 }, Composed, RouteError));
	TestTrue(TEXT("out and back: back the short way"), Composed == TArray<int32>({ A, Shortcut, D }));
	TestTrue(TEXT("out and back closes"), Net.IsClosedWalk(Composed));
	TestEqual(TEXT("out and back: length"), Net.RouteLengthM(Composed), 291.f);
	TestTrue(TEXT("point to point"), Net.ComposeWaypointRoute({ 3, 1 }, Composed, RouteError));
	TestTrue(TEXT("point to point: open route"), Composed == TArray<int32>({ D, A }));
	TestFalse(TEXT("point to point is no lap"), Net.IsClosedWalk(Composed));
	TestFalse(TEXT("one waypoint is no route"), Net.ComposeWaypointRoute({ 0 }, Composed, RouteError));
	TestTrue(TEXT("message asks for two waypoints"), RouteError.Contains(TEXT("two waypoints")));
	TestFalse(TEXT("unknown waypoint"), Net.ComposeWaypointRoute({ 0, 99 }, Composed, RouteError));
	TestTrue(TEXT("message names the unknown waypoint"), RouteError.Contains(TEXT("99")));
	TestFalse(TEXT("both waypoints in one place"), Net.ComposeWaypointRoute({ 0, 0 }, Composed, RouteError));
	TestTrue(TEXT("message: without edges"), RouteError.Contains(TEXT("edges")));

	// Figure eight: two loops through one node, the shared node is passed twice
	FWLRoadNetwork Eight;
	for (int32 i = 0; i < 5; ++i)
	{
		Eight.AddNode(FVector(0.f, i * 100.f, 0.f));
	}
	const int32 L1 = Eight.AddEdge(0, 1, 100.f);
	const int32 L2 = Eight.AddEdge(1, 2, 100.f);
	const int32 L3 = Eight.AddEdge(2, 0, 100.f);
	const int32 R1 = Eight.AddEdge(0, 3, 100.f);
	const int32 R2 = Eight.AddEdge(3, 4, 100.f);
	const int32 R3 = Eight.AddEdge(4, 0, 100.f);
	TestTrue(TEXT("figure eight"), Eight.ComposeWaypointRoute({ 0, 2, 0, 4, 0 }, Composed, RouteError));
	TestTrue(TEXT("figure eight: both loops in order"), Composed == TArray<int32>({ L1, L2, L3, R1, R2, R3 }));
	TestTrue(TEXT("figure eight closes"), Eight.IsClosedWalk(Composed));
	TestEqual(TEXT("figure eight: length"), Eight.RouteLengthM(Composed), 600.f);

	// A road that may only be ridden one way: back is not found, the route stops with a message
	FWLRoadNetwork OneWay;
	for (int32 i = 0; i < 3; ++i)
	{
		OneWay.AddNode(FVector(i * 100.f, 0.f, 0.f));
	}
	OneWay.AddEdge(0, 1, 100.f);
	OneWay.AddEdge(1, 2, 100.f);
	TestFalse(TEXT("no way back"), OneWay.FindPath(2, 0, Path));
	TestFalse(TEXT("out and back on a one-way road"), OneWay.ComposeWaypointRoute({ 0, 2, 0 }, Composed, RouteError));
	TestTrue(TEXT("message names the unreachable waypoint"), RouteError.Contains(TEXT("waypoint 0")));

	// Ring side path (17.1): out to a ring behind the chord, once around it, back onto the lap
	{
		// A realistic lollipop: a 1.2 km chord 290 m from the ring centre (70 m bulge + 220 m radius)
		const FVector2D From2D(-60000.f, 0.f);
		const FVector2D To2D(60000.f, 0.f);
		const TArray<FVector2D> Line = WLLoopBranchLine(From2D, To2D, 70.f, 220.f, 5000.f);
		TestTrue(TEXT("loop: points"), Line.Num() > 20);
		TestTrue(TEXT("loop: starts on the lap"), Line[0] == From2D);
		TestTrue(TEXT("loop: ends on the lap"), Line.Last() == To2D);
		const FVector2D Centre(0.f, 29000.f);
		float MaxY = 0.f;
		float MinDistance = TNumericLimits<float>::Max();
		float Length = 0.f;
		bool bFinite = true;
		for (int32 i = 0; i < Line.Num(); ++i)
		{
			MaxY = FMath::Max(MaxY, Line[i].Y);
			MinDistance = FMath::Min(MinDistance, FVector2D::Distance(Line[i], Centre));
			bFinite = bFinite && !Line[i].ContainsNaN();
			if (i > 0)
			{
				Length += FVector2D::Distance(Line[i - 1], Line[i]);
			}
		}
		TestTrue(TEXT("loop: finite"), bFinite);
		TestTrue(TEXT("loop: rides around the far side"), MaxY > 50800.f);
		TestTrue(TEXT("loop: never cuts inside the ring"), MinDistance > 21900.f);
		// One stem plus a full ring: the ring alone is 2*pi*R, the two connectors add roughly 1.2 km.
		// A partial ring (the old behaviour) stays below 1.6 * 2*pi*R.
		TestTrue(TEXT("loop: a whole lap around the ring"), Length > UE_TWO_PI * 22000.f * 1.6f);
		// Negative bulge: the ring lies on the same side of the chord as the lap centre, i.e. below the chord
		const TArray<FVector2D> Inland = WLLoopBranchLine(From2D, To2D, -70.f, 220.f, 5000.f);
		float MinY = TNumericLimits<float>::Max();
		for (const FVector2D& Point : Inland)
		{
			MinY = FMath::Min(MinY, Point.Y);
		}
		TestTrue(TEXT("loop: negative bulge turns the ring around"), MinY < -50000.f);
		// A chord right through the centre has no outward direction; the normal of AB takes over
		const TArray<FVector2D> Through = WLLoopBranchLine(FVector2D(-100000.f, 0.f), FVector2D(100000.f, 0.f), 100.f, 300.f, 5000.f);
		TestTrue(TEXT("through the centre: points"), Through.Num() > 20);
		TestTrue(TEXT("through the centre: no NaN"), Through[Through.Num() / 2].ContainsNaN() == false);
		// Degenerate input: both ends in one place, both ends in one place at the origin (no direction at all),
		// and a ring without a radius
		auto bAllFinite = [](const TArray<FVector2D>& Points)
		{
			for (const FVector2D& Point : Points)
			{
				if (Point.ContainsNaN())
				{
					return false;
				}
			}
			return Points.Num() > 20;
		};
		TestTrue(TEXT("same ends: still a ring"), bAllFinite(WLLoopBranchLine(From2D, From2D, 100.f, 300.f, 5000.f)));
		TestTrue(TEXT("same ends at the origin: still a ring"), bAllFinite(WLLoopBranchLine(FVector2D(0.f, 0.f), FVector2D(0.f, 0.f), 100.f, 300.f, 5000.f)));
		TestTrue(TEXT("no radius and no spacing: still a line"), bAllFinite(WLLoopBranchLine(From2D, To2D, 10.f, 0.f, 0.f)));
	}

	FWLRoadNetwork Dangling = Net;
	Dangling.Edges.Add({ 0, 9, 10.f });
	TestFalse(TEXT("edge into nowhere"), Dangling.Validate(Error));
	TestTrue(TEXT("message names the edge"), Error.Contains(TEXT("Edge 5")));

	FWLRoadNetwork Loop = Net;
	Loop.Edges.Add({ 2, 2, 10.f });
	TestFalse(TEXT("self loop"), Loop.Validate(Error));

	FWLRoadNetwork Zero = Net;
	Zero.AddEdge(0, 2, 0.f);
	TestFalse(TEXT("edge without length"), Zero.Validate(Error));

	FWLRoadNetwork Negative = Net;
	TestEqual(TEXT("negative length is clamped"), Negative.AddEdge(0, 2, -5.f), 5);
	TestEqual(TEXT("length is 0"), Negative.Edges[5].LengthM, 0.f);

	FWLRoadNetwork Duplicate = Net;
	Duplicate.Edges.Add({ 2, 3, 10.f });
	TestFalse(TEXT("duplicate edge"), Duplicate.Validate(Error));
	// 104.3: the other direction is the same road built both ways, which the island coast needs everywhere
	FWLRoadNetwork TwoWay = Net;
	TwoWay.Edges.Add({ 3, 2, 10.f });
	TestTrue(TEXT("both directions are no duplicate"), TwoWay.Validate(Error));

	FWLRoadNetwork Split;
	Split.AddNode(FVector::ZeroVector);
	Split.AddNode(FVector(10.f, 0.f, 0.f));
	Split.AddNode(FVector(1000.f, 0.f, 0.f));
	Split.AddNode(FVector(1010.f, 0.f, 0.f));
	Split.AddEdge(0, 1, 10.f);
	Split.AddEdge(2, 3, 10.f);
	TestFalse(TEXT("two separate parts"), Split.Validate(Error));

	FWLRoadNetwork Empty;
	TestFalse(TEXT("empty network"), Empty.Validate(Error));

	// Two roads crossing each other in plan view (13.6): only the position counts, not the height
	float T = 0.f, U = 0.f;
	TestTrue(TEXT("crossing detected"), WLSegmentsCross(FVector2D(0.f, 0.f), FVector2D(100.f, 0.f),
		FVector2D(50.f, -50.f), FVector2D(50.f, 50.f), T, U));
	TestEqual(TEXT("position on the first segment"), T, 0.5f);
	TestEqual(TEXT("position on the second segment"), U, 0.5f);
	TestFalse(TEXT("past each other"), WLSegmentsCross(FVector2D(0.f, 0.f), FVector2D(100.f, 0.f),
		FVector2D(50.f, 1.f), FVector2D(50.f, 50.f), T, U));
	TestFalse(TEXT("parallel"), WLSegmentsCross(FVector2D(0.f, 0.f), FVector2D(100.f, 0.f),
		FVector2D(0.f, 20.f), FVector2D(100.f, 20.f), T, U));
	TestTrue(TEXT("ends touch"), WLSegmentsCross(FVector2D(0.f, 0.f), FVector2D(100.f, 0.f),
		FVector2D(100.f, 0.f), FVector2D(100.f, 50.f), T, U));

	// Corners of the junction area (13.7): at a right angle all four are equally far, skewed the parallelogram
	// gets longer, and the sign of the angle mirrors the side of road B
	FVector2D Corners[4];
	WLJunctionCorners(500.f, 500.f, 1.f, Corners);
	TestEqual(TEXT("right angle: corner back right"), Corners[0], FVector2D(-500.f, 500.f));
	TestEqual(TEXT("right angle: corner front right"), Corners[1], FVector2D(500.f, 500.f));
	TestEqual(TEXT("right angle: corner front left"), Corners[2], FVector2D(500.f, -500.f));
	TestEqual(TEXT("right angle: corner back left"), Corners[3], FVector2D(-500.f, -500.f));
	WLJunctionCorners(500.f, 1250.f, 1.f, Corners);
	TestEqual(TEXT("skewed: farthest corner"), Corners[1], FVector2D(1250.f, 500.f));
	TestEqual(TEXT("skewed: obtuse corner at Half²/Edge"), Corners[2], FVector2D(200.f, -500.f));
	WLJunctionCorners(500.f, 1250.f, -1.f, Corners);
	TestEqual(TEXT("mirrored: farthest corner"), Corners[1], FVector2D(1250.f, -500.f));
	TestEqual(TEXT("mirrored: obtuse corner"), Corners[2], FVector2D(200.f, 500.f));

	// Extent of the area from the angle: at a right angle half the width, acute longer, capped at the top; and the side
	// of road B follows the cross product, regardless of which way the spline of B runs
	float Sign = 0.f;
	TestEqual(TEXT("right angle"), WLJunctionEdge(FVector2D(1.f, 0.f), FVector2D(0.f, 1.f), 500.f, 2500.f, Sign), 500.f);
	TestEqual(TEXT("right angle: B right"), Sign, 1.f);
	TestEqual(TEXT("right angle: B left"), WLJunctionEdge(FVector2D(1.f, 0.f), FVector2D(0.f, -1.f), 500.f, 2500.f, Sign), 500.f);
	TestEqual(TEXT("left: sign"), Sign, -1.f);
	const FVector2D Forward44(0.7193f, 0.6947f); // 44°, like the city junction
	const float ForwardEdge = WLJunctionEdge(FVector2D(1.f, 0.f), Forward44, 700.f, 2500.f, Sign);
	const float BackSign = Sign;
	const float BackEdge = WLJunctionEdge(FVector2D(1.f, 0.f), -Forward44, 700.f, 2500.f, Sign);
	TestEqual(TEXT("same extent backwards"), BackEdge, ForwardEdge, 1.f);
	TestEqual(TEXT("same sign backwards"), Sign, BackSign);
	TestEqual(TEXT("44° wider than half the width"), ForwardEdge, 1732.f, 2.f); // 700·1.7193/0.6947
	TestEqual(TEXT("obtuse angle: sign"), WLJunctionEdge(FVector2D(1.f, 0.f), FVector2D(-0.5f, 0.866f), 700.f, 2500.f, Sign), 1212.f, 2.f);
	TestEqual(TEXT("obtuse angle: B left"), Sign, -1.f);
	TestEqual(TEXT("very acute: capped at the top"), WLJunctionEdge(FVector2D(1.f, 0.f), FVector2D(1.f, 0.1f), 700.f, 2500.f, Sign), 2500.f);

	// Segment marks: crossed between two frames, also across the lap wrap at 0
	TestTrue(TEXT("mark ahead crossed"), WLCrossedLapMark(100.f, 400.f, 300.f, 1000.f));
	TestFalse(TEXT("mark not reached yet"), WLCrossedLapMark(100.f, 200.f, 300.f, 1000.f));
	TestTrue(TEXT("mark hit exactly"), WLCrossedLapMark(100.f, 300.f, 300.f, 1000.f));
	TestTrue(TEXT("start gate at the lap wrap"), WLCrossedLapMark(900.f, 50.f, 0.f, 1000.f));
	TestTrue(TEXT("mark behind the wrap"), WLCrossedLapMark(900.f, 50.f, 950.f, 1000.f));
	TestFalse(TEXT("mark before the new position"), WLCrossedLapMark(900.f, 50.f, 100.f, 1000.f));
	TestFalse(TEXT("not on the lap"), WLCrossedLapMark(-1.f, 50.f, 0.f, 1000.f));
	TestFalse(TEXT("lap without length"), WLCrossedLapMark(100.f, 400.f, 300.f, 0.f));

	// 84.1 Start points: the chosen place reads 0, and the lap counts its one seam there, not at the route's gate
	TestEqual(TEXT("no start point leaves the lap"), WLLapPositionFromStart(400.f, 0.f, 1000.f), 400.f);
	TestEqual(TEXT("start point is 0"), WLLapPositionFromStart(300.f, 300.f, 1000.f), 0.f);
	TestEqual(TEXT("ahead of the start point"), WLLapPositionFromStart(400.f, 300.f, 1000.f), 100.f);
	TestEqual(TEXT("behind it counts to the end"), WLLapPositionFromStart(200.f, 300.f, 1000.f), 900.f);
	TestEqual(TEXT("across the lap seam"), WLLapPositionFromStart(50.f, 900.f, 1000.f), 150.f);
	TestEqual(TEXT("not on the lap"), WLLapPositionFromStart(-1.f, 300.f, 1000.f), -1.f);
	TestEqual(TEXT("lap without length"), WLLapPositionFromStart(400.f, 300.f, 0.f), 400.f);
	TestFalse(TEXT("no crossing at the route's own gate"),
		WLCrossedLapMark(WLLapPositionFromStart(999.f, 300.f, 1000.f), WLLapPositionFromStart(1.f, 300.f, 1000.f), 0.f, 1000.f));
	TestTrue(TEXT("one crossing at the start point"),
		WLCrossedLapMark(WLLapPositionFromStart(299.f, 300.f, 1000.f), WLLapPositionFromStart(301.f, 300.f, 1000.f), 0.f, 1000.f));

	// The recorded courses offer start points, the seeded worlds do not; they run in riding order from 0
	TestTrue(TEXT("seeded world has no start points"), WLStartPoints(TEXT("Jungle")).IsEmpty());
	const TCHAR* const Recorded[] = { TEXT("Stelvio"), TEXT("Sella") };
	for (const TCHAR* Map : Recorded)
	{
		const TArray<FWLStartPoint>& Starts = WLStartPoints(Map);
		TestTrue(TEXT("recorded course has start points"), Starts.Num() > 1);
		if (Starts.Num() < 2)
		{
			continue; // no indexing below; the assertion above has already failed
		}
		TestEqual(TEXT("starts at the start gate"), Starts[0].Km, 0.f);
		for (int32 i = 1; i < Starts.Num(); ++i)
		{
			TestTrue(TEXT("start points in riding order"), Starts[i].Km > Starts[i - 1].Km);
		}
	}

	// Multi-lap routes: only the last lap counts the route as ridden
	FWLRoute Route;
	TestEqual(TEXT("route is single-lap"), Route.Laps, 1);
	int32 LapsDone = 0;
	TestFalse(TEXT("first of two laps"), WLCountedLap(2, LapsDone));
	TestEqual(TEXT("one lap counted"), LapsDone, 1);
	TestTrue(TEXT("second lap complete"), WLCountedLap(2, LapsDone));
	TestEqual(TEXT("counter stays at two"), LapsDone, 2);
	TestTrue(TEXT("third lap does not overcount"), WLCountedLap(2, LapsDone));
	TestEqual(TEXT("counter stays at two"), LapsDone, 2);
	int32 OneLap = 0;
	TestTrue(TEXT("single-lap route is complete after one lap"), WLCountedLap(0, OneLap));
	TestEqual(TEXT("at least one lap"), OneLap, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadSteerLapsTest, "Wattlands.Road.SteerLaps",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadSteerLapsTest::RunTest(const FString& Parameters)
{
	// 86.4: what the lap count and the race see of a self-steered rider on a straight 1 km lap: the course metres
	// are signed (race progress), the gate counts only facing forward (riding back voids the last position, 86.3,
	// AWLBike::TickBadges), and FWLLapGate makes a crossing a lap only after most of a lap ridden
	constexpr float LapCm = 100000.f;
	struct FRide
	{
		float CourseCm = 0.f;
		float OdometerCm = 0.f;
		float PrevLapCm = -1.f;
		FWLLapGate Gate;
		int32 Crossings = 0;
		int32 Laps = 0;
	};
	const auto Ride = [LapCm](FRide& R, WLPhysics::FSteerState& State, float StartLapCm, float Input, float Seconds)
	{
		constexpr float Dt = 1.f / 60.f;
		constexpr float SpeedMps = 3.f;
		for (float T = 0.f; T < Seconds; T += Dt)
		{
			R.CourseCm += WLPhysics::SteerStep(State, SpeedMps, Input, 0.f, 4.f, Dt).DsM * 100.f;
			R.OdometerCm += SpeedMps * Dt * 100.f;
			const float Lap = FMath::Fmod(FMath::Fmod(StartLapCm + R.CourseCm, LapCm) + LapCm, LapCm);
			if (FMath::Cos(FMath::DegreesToRadians(State.HeadingDeg)) < 0.f)
			{
				R.PrevLapCm = -1.f;
				continue;
			}
			R.Crossings += WLCrossedLapMark(R.PrevLapCm, Lap, 0.f, LapCm) ? 1 : 0;
			R.Laps += R.Gate.Tick(R.PrevLapCm, Lap, LapCm, R.CourseCm) ? 1 : 0;
			R.PrevLapCm = Lap;
		}
	};

	// Circling at full lock 2 m before the gate, R = 3 m in an 8 m road: every circle runs over the gate and back
	FRide Circle; // placed 2 m before the gate: the lap counts from the gate behind
	WLPhysics::FSteerState Circling;
	Circling.LaneM = -3.f;
	Ride(Circle, Circling, 99800.f, 1.f, 30.f);
	AddInfo(FString::Printf(TEXT("circling: %.0f m on the clock, %.2f m along the course, %d gate crossings"),
		Circle.OdometerCm / 100.f, Circle.CourseCm / 100.f, Circle.Crossings));
	TestTrue(TEXT("the circles cross the gate forwards again and again"), Circle.Crossings >= 3);
	TestEqual(TEXT("the first crossing ends the lap ridden to the gate, circling on it makes no more"), Circle.Laps, 1);
	TestTrue(TEXT("circling gains no race progress"), FMath::Abs(Circle.CourseCm) < 700.f && Circle.OdometerCm > 8000.f);

	// Riding on along the road, the same rider makes two whole laps out of 1020 m
	FRide Straight;
	WLPhysics::FSteerState Ahead;
	Ride(Straight, Ahead, 99800.f, 0.f, 340.f);
	TestEqual(TEXT("riding the lap counts every lap"), Straight.Laps, 2);
	TestNearlyEqual(TEXT("and the course is the road ridden"), Straight.CourseCm, Straight.OdometerCm, 100.f);

	TestFalse(TEXT("no lap length, no lap"), WLLapRidden(1e6f, 0.f, 0.f));
	TestTrue(TEXT("a lap ridden back and forth counts by its net metres"), WLLapRidden(60000.f + 40000.f - 10000.f + 20000.f, 0.f, LapCm));
	TestFalse(TEXT("back over the gate and on again is no lap"), WLLapRidden(500.f - 1000.f + 1000.f, 0.f, LapCm));

	// Off over the gate, onto a side path at 50 m, turned there and back the same way, back over the gate and
	// forward again: the side path keeps where the lap counts from, so this loop makes no lap
	FWLLapGate Side;
	TestFalse(TEXT("placed 2 m before the gate"), Side.Tick(-1.f, 99800.f, LapCm, 0.f));
	TestTrue(TEXT("the first crossing ends the lap ridden to the gate"), Side.Tick(99900.f, 100.f, LapCm, 300.f));
	TestFalse(TEXT("on along the lap"), Side.Tick(100.f, 5000.f, LapCm, 5200.f));
	TestFalse(TEXT("onto the side path"), Side.Tick(5000.f, -1.f, LapCm, 5300.f));
	// riding back (no Tick facing back) down the side path and the lap to 10 m behind the gate: course -800 cm
	TestFalse(TEXT("facing forward again behind the gate"), Side.Tick(-1.f, 99000.f, LapCm, -800.f));
	TestFalse(TEXT("over the gate again: no lap"), Side.Tick(99900.f, 200.f, LapCm, 400.f));
	// A jump resets the gate (AWLBike::ResetSegments): the fresh gate anchors behind the rider and keeps the lap;
	// crossing twice without the road in between counts once, for an automatic rider too (steering can be
	// switched off behind the gate)
	FWLLapGate Jumped;
	Jumped.Tick(-1.f, 99800.f, LapCm, 50000.f);
	TestTrue(TEXT("a jump keeps the lap ridden to the gate"), Jumped.Tick(99900.f, 100.f, LapCm, 50300.f));
	TestFalse(TEXT("crossing again without a lap ridden is no lap"), Jumped.Tick(99900.f, 100.f, LapCm, 50600.f));

	// A sprint from 200 to 300 m: started, turned round on it (the bike voids it and its last position), back and
	// forward again over the end gives no time; ridden from its start in one go it does
	constexpr float Dt = 0.1f;
	FWLSegmentClock Sprint;
	float Pos = 19000.f, Prev = -1.f;
	const auto Run = [&](float ToCm, float StepCm)
	{
		for (; Pos < ToCm; Pos += StepCm)
		{
			if (Sprint.Tick(Prev, Pos, 20000.f, 30000.f, false, LapCm, Dt))
			{
				return true;
			}
			Prev = Pos;
		}
		return false;
	};
	TestFalse(TEXT("into the sprint"), Run(25000.f, 100.f));
	TestTrue(TEXT("its start mark starts the clock"), Sprint.bRunning);
	Sprint.Void();
	Prev = -1.f;
	Pos = 24000.f; // turned round and ridden back 10 m, facing forward again here
	TestFalse(TEXT("over the end after turning round: no time"), Run(31000.f, 100.f));
	Pos = 19000.f;
	Prev = -1.f;
	TestTrue(TEXT("from the start to the end in one go: a time"), Run(31000.f, 100.f));
	TestTrue(TEXT("ten seconds for 100 m in 1 m steps"), FMath::IsNearlyEqual(Sprint.Elapsed, 10.f, 0.15f));

	// The profile samples in riding order: forward a lap wraps at its end to its start, backwards at its start to
	// its end; the lead-in (here 200 m) ridden back stops at the start, a point-to-point course at both ends
	constexpr float Lead = 20000.f;
	TestEqual(TEXT("forward over the lap's end"), WLProfileSampleCm(Lead + 95000.f, 10000.f, Lead, LapCm, true), Lead + 5000.f);
	TestEqual(TEXT("back over the lap's start"), WLProfileSampleCm(Lead + 5000.f, -10000.f, Lead, LapCm, true), Lead + 95000.f);
	TestEqual(TEXT("from the lead-in into the lap"), WLProfileSampleCm(15000.f, 10000.f, Lead, LapCm, true), 25000.f);
	TestEqual(TEXT("back down the lead-in stops at its start"), WLProfileSampleCm(15000.f, -20000.f, Lead, LapCm, true), 0.f);
	TestEqual(TEXT("point to point stops at its end"), WLProfileSampleCm(Lead + 95000.f, 10000.f, Lead, LapCm, false), Lead + LapCm);
	TestEqual(TEXT("and backwards at its start"), WLProfileSampleCm(5000.f, -10000.f, Lead, LapCm, false), 0.f);
	return true;
}


// 103.1: the grade cap of the side paths (WLLimitGrade): a 150 W rider stalled on a 37 % side path in Coast
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadBranchGradeTest, "Wattlands.Road.BranchGrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWLRoadBranchGradeTest::RunTest(const FString& Parameters)
{
	// Points every 10 m, Z in cm
	auto Line = [](const TArray<float>& Z)
	{
		TArray<FVector> Points;
		for (int32 i = 0; i < Z.Num(); ++i)
		{
			Points.Add(FVector(i * 1000.f, 0.f, Z[i]));
		}
		return Points;
	};
	auto Steepest = [](const TArray<FVector>& Points)
	{
		float Grade = 0.f;
		for (int32 i = 1; i < Points.Num(); ++i)
		{
			Grade = FMath::Max(Grade, FMath::Abs(Points[i].Z - Points[i - 1].Z) / FVector::Dist2D(Points[i - 1], Points[i]));
		}
		return Grade;
	};

	// A 40 % hump between two junctions on the lap: capped at 15 %, the ends keep their height, the top comes down
	// to what 15 % reaches from both ends (50 m at 15 % = 7.5 m)
	TArray<float> Hump;
	for (int32 i = 0; i <= 10; ++i)
	{
		Hump.Add(400.f * FMath::Min(i, 10 - i));
	}
	TArray<FVector> Points = Line(Hump);
	TArray<bool> Ends;
	Ends.Init(false, Points.Num());
	Ends[0] = Ends.Last() = true;
	WLLimitGrade(Points, Ends, 0.15f);
	TestTrue(TEXT("hump: at most 15 %"), Steepest(Points) <= 0.15f + 1e-4f);
	TestEqual(TEXT("hump: start keeps the lap's height"), float(Points[0].Z), 0.f, 0.01f);
	TestEqual(TEXT("hump: end keeps the lap's height"), float(Points.Last().Z), 0.f, 0.01f);
	TestEqual(TEXT("hump: top as high as 15 % reaches"), float(Points[5].Z), 750.f, 0.5f);

	// Without pins cut and fill balance: a 30 m step is spread, each side moves by at most half of it
	const TArray<float> Step{ 0.f, 0.f, 0.f, 0.f, 0.f, 3000.f, 3000.f, 3000.f, 3000.f, 3000.f };
	Points = Line(Step);
	WLLimitGrade(Points, {}, 0.15f);
	TestTrue(TEXT("step: at most 15 %"), Steepest(Points) <= 0.15f + 1e-4f);
	TestTrue(TEXT("step: the foot is raised"), Points[4].Z > 1.f);
	TestTrue(TEXT("step: the top is cut"), Points[5].Z < 2999.f);
	float Moved = 0.f;
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		Moved = FMath::Max(Moved, FMath::Abs(Points[i].Z - Step[i]));
	}
	TestTrue(TEXT("step: nothing moves more than half the step"), Moved <= 1500.f + 0.5f);

	// A pinned point in the middle (a crossing) keeps its height
	Points = Line(Hump);
	TArray<bool> Middle;
	Middle.Init(false, Points.Num());
	Middle[0] = Middle[5] = Middle.Last() = true;
	Points[5].Z = 600.f;
	WLLimitGrade(Points, Middle, 0.15f);
	TestEqual(TEXT("pinned crossing keeps its height"), float(Points[5].Z), 600.f, 0.01f);
	TestTrue(TEXT("pinned crossing: at most 15 %"), Steepest(Points) <= 0.15f + 1e-4f);

	// A ring side path passes its gate twice: out along x, round a square and back to the gate, then on to the lap.
	// The two copies of the gate get one height, though they lie at different distances from the two ends
	{
		TArray<FVector> Ring{ FVector(0, 0, 0), FVector(1000, 0, 0), FVector(2000, 0, 3000), FVector(3000, 0, 3000),
			FVector(3000, 1000, 3000), FVector(2000, 1000, 3000), FVector(2000, 0, 3000), FVector(2000, -1000, 3000),
			FVector(2000, -2000, 600), FVector(2000, -3000, 600) };
		TArray<bool> RingEnds;
		RingEnds.Init(false, Ring.Num());
		RingEnds[0] = RingEnds.Last() = true;
		TestEqual(TEXT("ring: no conflict"), WLLimitGrade(Ring, RingEnds, 0.15f), 0);
		TestEqual(TEXT("ring: both copies of the gate at one height"), float(Ring[2].Z), float(Ring[6].Z), 0.01f);
		TestTrue(TEXT("ring: at most 15 %"), Steepest(Ring) <= 0.15f + 1e-4f);
	}

	// A path that crosses itself (the Hinterland ring over its own connector, 2 m apart in Coast) gets one height
	// there when the link reaches a road width; with only the exact spot linked the two passes stay apart
	{
		TArray<FVector> Cross{ FVector(0, 0, 0), FVector(1000, 0, 200), FVector(2000, 0, 400), FVector(3000, 0, 600),
			FVector(3000, 1000, 600), FVector(2000, 1000, 600), FVector(2000, 200, 1500), FVector(2000, -800, 1500),
			FVector(2000, -1800, 1500) };
		TArray<bool> Start;
		Start.Init(false, Cross.Num());
		Start[0] = true;
		TArray<FVector> Apart = Cross;
		WLLimitGrade(Apart, Start, 0.15f);
		TestTrue(TEXT("self crossing: without the link the passes differ"), FMath::Abs(Apart[2].Z - Apart[6].Z) > 50.f);
		WLLimitGrade(Cross, Start, 0.15f, 700.f);
		TestEqual(TEXT("self crossing: one height with the link"), float(Cross[2].Z), float(Cross[6].Z), 0.01f);
		TestTrue(TEXT("self crossing: at most 15 %"), Steepest(Cross) <= 0.15f + 1e-4f);
	}

	// Two junctions 10 m apart and 3 m apart in height cannot be joined at 15 %: both keep their height and the
	// conflict is counted for the caller to log
	{
		TArray<FVector> Close = Line({ 0.f, 300.f, 300.f, 300.f });
		TArray<bool> Both;
		Both.Init(false, Close.Num());
		Both[0] = Both[1] = true;
		TestTrue(TEXT("conflicting pins are counted"), WLLimitGrade(Close, Both, 0.15f) > 0);
		TestEqual(TEXT("conflicting pin keeps its height"), float(Close[0].Z), 0.f, 0.01f);
		TestEqual(TEXT("the other conflicting pin too"), float(Close[1].Z), 300.f, 0.01f);
	}

	// A gentle path and a cap of 0 stay as they are
	const TArray<float> Gentle{ 0.f, 50.f, 100.f, 120.f, 80.f, 30.f };
	Points = Line(Gentle);
	WLLimitGrade(Points, {}, 0.15f);
	TestEqual(TEXT("gentle path unchanged"), float(Points[3].Z), 120.f, 0.01f);
	Points = Line(Hump);
	WLLimitGrade(Points, Ends, 0.f);
	TestEqual(TEXT("no cap: unchanged"), float(Points[5].Z), 2000.f, 0.01f);
	return true;
}

#endif

// 104.3: the network file of the island coast (Scripts/coast_plan.py) as the road reads it
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRoadGraphTest, "Wattlands.Road.Graph",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRoadGraphTest::RunTest(const FString& Parameters)
{
	const FString Small = TEXT(R"({
		"nodes": [{"id": "a", "x": 0, "y": 0, "z": 10}, {"id": "b", "x": 1000, "y": 0, "z": 20}],
		"edges": [{"id": "road", "name": "Road", "stage": 1, "bridge": null, "from_node": "a", "to_node": "b",
			"length_m": 1000, "climb_m": 10, "points": [[0, 0, 10], [1000, 0, 20]]}],
		"routes": [{"id": "out", "name": "Out", "kind": "open", "start": "a", "end": "b",
			"edges": [{"id": "road", "reverse": false}]}],
		"places": [{"name": "Town", "kind": "town", "x": 0, "y": 0, "node": "a"}]
	})");
	FWLNetworkData Data;
	FString Error;
	TestTrue(TEXT("small network parses"), ParseNetworkJson(Small, Data, Error));
	TestTrue(TEXT("no parse error"), Error.IsEmpty());
	TestEqual(TEXT("two nodes"), Data.Nodes.Num(), 2);
	TestEqual(TEXT("node in cm"), Data.Nodes[TEXT("b")].X, 100000.0);
	TestEqual(TEXT("one edge"), Data.Edges.Num(), 1);
	TestEqual(TEXT("points in cm"), Data.Edges[0].Points.Last().Z, 2000.0);
	TestTrue(TEXT("no bridge"), Data.Edges[0].Bridge.IsEmpty());
	TestEqual(TEXT("one route"), Data.Routes.Num(), 1);
	TestEqual(TEXT("open route"), Data.Routes[0].Kind, TEXT("open"));
	TestEqual(TEXT("one place"), Data.Places.Num(), 1);
	TestEqual(TEXT("no land in the small network"), Data.Land.Num(), 0);
	TestEqual(TEXT("no marks in the small network"), Data.Segments.Num(), 0);

	// 104.5: the route list decides, so a node may be passed twice; a lap wraps, an open course ends
	TestEqual(TEXT("next edge"), WLNextRouteEdgeIndex(0, 3, true), 1);
	TestEqual(TEXT("a lap wraps"), WLNextRouteEdgeIndex(2, 3, true), 0);
	TestEqual(TEXT("an open course ends"), WLNextRouteEdgeIndex(2, 3, false), INDEX_NONE);
	TestEqual(TEXT("no index"), WLNextRouteEdgeIndex(INDEX_NONE, 3, true), INDEX_NONE);
	TestEqual(TEXT("empty list"), WLNextRouteEdgeIndex(0, 0, true), INDEX_NONE);

	// anything the road cannot use stops with a reason instead of building half a world
	FWLNetworkData Broken;
	TestFalse(TEXT("missing nodes"), ParseNetworkJson(TEXT(R"({"edges": []})"), Broken, Error));
	TestFalse(TEXT("error text"), Error.IsEmpty());
	TestFalse(TEXT("edge on a missing node"), ParseNetworkJson(
		TEXT(R"({"nodes": [{"id": "a", "x": 0, "y": 0, "z": 0}], "edges": [{"id": "r", "from_node": "a",
		"to_node": "zz", "points": [[0, 0, 0], [10, 0, 0]]}]})"), Broken, Error));
	TestFalse(TEXT("duplicate edge id"), ParseNetworkJson(
		TEXT(R"({"nodes": [{"id": "a", "x": 0, "y": 0, "z": 0}, {"id": "b", "x": 10, "y": 0, "z": 0}],
		"edges": [{"id": "r", "from_node": "a", "to_node": "b", "points": [[0, 0, 0], [10, 0, 0]]},
			{"id": "r", "from_node": "b", "to_node": "a", "points": [[10, 0, 0], [0, 0, 0]]}]})"), Broken, Error));
	TestFalse(TEXT("mark past the edge"), ParseNetworkJson(
		TEXT(R"({"nodes": [{"id": "a", "x": 0, "y": 0, "z": 0}, {"id": "b", "x": 600, "y": 0, "z": 0}],
		"edges": [{"id": "r", "from_node": "a", "to_node": "b", "length_m": 600, "points": [[0, 0, 0], [600, 0, 0]]}],
		"segments": [{"name": "S", "edge": "r", "from_m": 500, "to_m": 900, "kind": "sprint"}]})"), Broken, Error));
	TestFalse(TEXT("mark with a wrong kind"), ParseNetworkJson(
		TEXT(R"({"nodes": [{"id": "a", "x": 0, "y": 0, "z": 0}, {"id": "b", "x": 600, "y": 0, "z": 0}],
		"edges": [{"id": "r", "from_node": "a", "to_node": "b", "length_m": 600, "points": [[0, 0, 0], [600, 0, 0]]}],
		"segments": [{"name": "S", "edge": "r", "from_m": 100, "to_m": 200, "kind": "kom"}]})"), Broken, Error));
	TestFalse(TEXT("two marks with one name"), ParseNetworkJson(
		TEXT(R"({"nodes": [{"id": "a", "x": 0, "y": 0, "z": 0}, {"id": "b", "x": 600, "y": 0, "z": 0}],
		"edges": [{"id": "r", "from_node": "a", "to_node": "b", "length_m": 600, "points": [[0, 0, 0], [600, 0, 0]]}],
		"segments": [{"name": "S", "edge": "r", "from_m": 100, "to_m": 200, "kind": "sprint"},
			{"name": "S", "edge": "r", "from_m": 300, "to_m": 400, "kind": "climb"}]})"), Broken, Error));
	TestFalse(TEXT("self loop"), ParseNetworkJson(
		TEXT(R"({"nodes": [{"id": "a", "x": 0, "y": 0, "z": 0}],
		"edges": [{"id": "r", "from_node": "a", "to_node": "a", "points": [[0, 0, 0], [10, 0, 0]]}]})"),
		Broken, Error));
	TestFalse(TEXT("route on a missing edge"), ParseNetworkJson(
		TEXT(R"({"nodes": [{"id": "a", "x": 0, "y": 0, "z": 0}, {"id": "b", "x": 10, "y": 0, "z": 0}],
		"edges": [{"id": "r", "from_node": "a", "to_node": "b", "points": [[0, 0, 0], [10, 0, 0]]}],
		"routes": [{"id": "x", "kind": "loop", "edges": [{"id": "nope", "reverse": false}]}]})"), Broken, Error));

	// the real file of the island coast, as long as the checkout has it
	const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("Scripts/coast_network.json"));
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		AddWarning(TEXT("no Scripts/coast_network.json, the real network is not checked"));
		return true;
	}
	FWLNetworkData Coast;
	TestTrue(TEXT("coast network parses"), ParseNetworkJson(Json, Coast, Error));
	TestEqual(TEXT("coast edge count"), Coast.Edges.Num(), 21);
	TestEqual(TEXT("coast routes"), Coast.Routes.Num(), 12);
	TestEqual(TEXT("coast marks"), Coast.Segments.Num(), 4);
	TestEqual(TEXT("coast outlines"), Coast.Land.Num(), 4);
	TestEqual(TEXT("coast islets"), Coast.Islets.Num(), 2);
	TestEqual(TEXT("coast beaches"), Coast.Beaches.Num(), 13); // 105.1: a beach along every coastal road, cliffs at the two capes
	// 104.17: the hill field must arrive, or TerrainHeight silently falls back to flat noise
	TestEqual(TEXT("coast hills"), Coast.Hills.Num(), 13); // 105.1: five low hills on the plains and islands (105.10 dropped the dune ridge)
	TestEqual(TEXT("coast flats"), Coast.Flats.Num(), 12); // 104.29: bridge landings on top of the six places; 105.1: the Faro landing went; 125.2: three for the salt pans
	// 125.1: the bends made every road new: a revision for all best times, the surf beach, the salt pans
	TestFalse(TEXT("every route has its revision"), Coast.Routes.ContainsByPredicate([](const FWLNetworkRouteDef& R) { return R.Revision != 2; }));
	TestFalse(TEXT("every mark has its revision, the unchanged bridge the old one"), Coast.Segments.ContainsByPredicate([](const FWLNetworkSegmentDef& S) { return S.Revision != (S.Name.StartsWith(TEXT("Ponte")) ? 0 : 2); }));
	TestEqual(TEXT("one surf beach"), Coast.Beaches.FilterByPredicate([](const FWLNetworkBeachDef& B) { return B.Style == TEXT("surf"); }).Num(), 1);
	TestTrue(TEXT("the salt pans have a place"), Coast.bSaltPans && !Coast.SaltPans.IsZero());
	TestNearlyEqual(TEXT("coast land base"), Coast.BaseM, 5.f, 0.01f);
	// 105.10: a typo in a field name would leave the sand island green and its tracks asphalt
	{
		TArray<FString> SandLands, SandEdges;
		for (const FWLNetworkLandDef& Land : Coast.Land)
		{
			if (Land.bSand)
			{
				SandLands.Add(Land.Name);
			}
		}
		for (const FWLNetworkEdgeDef& Edge : Coast.Edges)
		{
			if (Edge.Surface == TEXT("sand"))
			{
				SandEdges.Add(Edge.Id);
			}
		}
		SandEdges.Sort();
		TestEqual(TEXT("one sand island"), SandLands, TArray<FString>{TEXT("isola_pini")});
		TestEqual(TEXT("its two sand tracks"), SandEdges, TArray<FString>{TEXT("piniost"), TEXT("piniwest")});
		const FWLNetworkEdgeDef* Track = Coast.Edges.FindByPredicate([](const FWLNetworkEdgeDef& E) { return E.Id == TEXT("piniost"); });
		if (TestNotNull(TEXT("piniost"), Track) && Track->Points.Num() > 2)
		{
			const FVector Mid = Track->Points[Track->Points.Num() / 2];
			TestTrue(TEXT("the track lies on the sand island"), WLSandGroundAt(Coast.Land, FVector2D(Mid)));
		}
	}
	// 104.25: a typo in the field name would leave the lift at 0 and put the ground 55 m under the roads
	TestNearlyEqual(TEXT("coast cliff lift"), Coast.CliffLiftM, 55.f, 0.01f);
	TestNearlyEqual(TEXT("coast cliff fade"), Coast.CliffFadeM, 40.f, 0.01f);
	// 104.29: a typo in the field name would make every bridge sample a road sample, and the decks sink into
	// the ground they cross
	{
		int32 Bridges = 0, WithWater = 0;
		for (const FWLNetworkEdgeDef& Edge : Coast.Edges)
		{
			if (Edge.Bridge.IsEmpty())
			{
				continue;
			}
			++Bridges;
			if (!Edge.Water.IsEmpty())
			{
				++WithWater;
				TestTrue(TEXT("water run inside the edge"), Edge.Water[0].X >= 0.f && Edge.Water[0].Y <= Edge.LengthM);
				TestTrue(TEXT("water run has a length"), Edge.Water[0].Y > Edge.Water[0].X);
			}
		}
		TestEqual(TEXT("coast bridges"), Bridges, 4);
		TestEqual(TEXT("coast bridges with water"), WithWater, 4);
	}
	if (Coast.Hills.Num() == 8)
	{
		TestNearlyEqual(TEXT("summit height"), Coast.Hills[0].PeakM, 900.f, 0.1f);
		TestNearlyEqual(TEXT("summit spread"), Coast.Hills[0].SigmaM, 4266.7f, 1.f);
		TestNearlyEqual(TEXT("summit x"), static_cast<float>(Coast.Hills[0].Centre.X), -16800.f, 1.f);
	}
	if (Coast.Segments.Num() == 4)
	{
		TestEqual(TEXT("first mark kind"), Coast.Segments[0].Kind, TEXT("sprint"));
		TestEqual(TEXT("last mark kind"), Coast.Segments[3].Kind, TEXT("climb"));
	}
	TestTrue(TEXT("coast places"), Coast.Places.Num() >= 8);
	float NetM = 0.f;
	float Steepest = 0.f;
	int32 Bridges = 0;
	for (const FWLNetworkEdgeDef& Edge : Coast.Edges)
	{
		NetM += Edge.LengthM;
		Bridges += Edge.Bridge.IsEmpty() ? 0 : 1;
		for (int32 i = 1; i < Edge.Points.Num(); ++i)
		{
			const float Run = FVector::Dist2D(Edge.Points[i - 1], Edge.Points[i]);
			if (Run > 1.f)
			{
				Steepest = FMath::Max(Steepest, FMath::Abs(Edge.Points[i].Z - Edge.Points[i - 1].Z) / Run);
			}
		}
	}
	TestTrue(TEXT("coast net over 200 km"), NetM > 200000.f);
	TestEqual(TEXT("four bridges"), Bridges, 4);
	TestTrue(TEXT("no edge steeper than 12 %"), Steepest <= 0.121f);
	// the figure-eight rides the suspended bridge twice, which only an edge list can express
	const FWLNetworkRouteDef* Inselacht = Coast.Routes.FindByPredicate(
		[](const FWLNetworkRouteDef& Route) { return Route.Id == TEXT("acht"); });
	TestNotNull(TEXT("the figure-eight route"), Inselacht);
	if (Inselacht)
	{
		TSet<FString> Once;
		int32 Twice = 0;
		for (const FWLNetworkRouteEdge& RouteEdge : Inselacht->Edges)
		{
			if (Once.Contains(RouteEdge.Id))
			{
				++Twice;
			}
			Once.Add(RouteEdge.Id);
		}
		TestTrue(TEXT("an edge is ridden twice"), Twice >= 1);
	}
	for (const FWLNetworkRouteDef& Route : Coast.Routes)
	{
		for (const FWLNetworkRouteEdge& RouteEdge : Route.Edges)
		{
			if (!Coast.EdgeById(RouteEdge.Id))
			{
				AddError(FString::Printf(TEXT("route %s uses a missing edge %s"), *Route.Name, *RouteEdge.Id));
			}
		}
		if (!Coast.Nodes.Contains(Route.StartNode) || !Coast.Nodes.Contains(Route.EndNode))
		{
			AddError(FString::Printf(TEXT("route %s starts or ends off the network"), *Route.Name));
		}
	}
	return true;
}

// 104.3: a road that builds itself from a network file — edge splines, both directions per edge, the routes
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetworkRoadTest, "Wattlands.Road.GraphBuild",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetworkRoadTest::RunTest(const FString& Parameters)
{
	// Two edges in a V; the file lives in Saved so no test asset has to be checked in
	const FString Tiny = TEXT(R"({
		"nodes": [{"id": "a", "x": 0, "y": 0, "z": 10}, {"id": "b", "x": 600, "y": 0, "z": 14},
			{"id": "c", "x": 600, "y": 600, "z": 18}, {"id": "d", "x": 1200, "y": 600, "z": 18}, {"id": "e", "x": 1200, "y": 700, "z": 16.59}],
		"edges": [
			{"id": "ab", "name": "A to B", "stage": 1, "from_node": "a", "to_node": "b", "length_m": 600,
				"climb_m": 4, "points": [[0, 0, 10], [300, 0, 12], [600, 0, 14]]},
			{"id": "bc", "name": "B to C", "stage": 1, "from_node": "b", "to_node": "c", "length_m": 600,
				"climb_m": 4, "points": [[600, 0, 14], [600, 300, 16], [600, 600, 18]]},
			{"id": "cd", "name": "Bridge", "stage": 2, "bridge": "beam", "water": [[0, 600]],
				"from_node": "c", "to_node": "d",
				"length_m": 600, "climb_m": 0, "points": [[600, 600, 18], [900, 600, 18], [1200, 600, 18]]},
			{"id": "de", "name": "Ramp", "stage": 2, "from_node": "d", "to_node": "e",
				"length_m": 100, "climb_m": 0, "points": [[1200, 600, 18], [1200, 604, 18], [1200, 608, 18], [1200, 612, 18], [1200, 616, 18], [1200, 620, 18], [1200, 624, 18],
					[1200, 628, 18], [1200, 632, 17.53], [1200, 636, 17.06], [1200, 640, 16.59], [1200, 644, 16.59], [1200, 648, 16.59], [1200, 652, 16.59],
					[1200, 656, 16.59], [1200, 660, 16.59], [1200, 664, 16.59], [1200, 668, 16.59], [1200, 672, 16.59], [1200, 676, 16.59], [1200, 680, 16.59],
					[1200, 684, 16.59], [1200, 688, 16.59], [1200, 692, 16.59], [1200, 696, 16.59], [1200, 700, 16.59]]}],
		"routes": [{"id": "abc", "name": "A to C", "kind": "open", "start": "a", "end": "c",
			"edges": [{"id": "ab", "reverse": false}, {"id": "bc", "reverse": false}]},
			{"id": "ba", "name": "B to A", "kind": "open", "start": "b", "end": "a",
			"edges": [{"id": "ab", "reverse": true}]},
			{"id": "broken", "name": "Jump", "kind": "open", "start": "a", "end": "c",
			"edges": [{"id": "bc", "reverse": false}, {"id": "ab", "reverse": false}]}],
		"segments": [{"name": "B Sprint", "edge": "bc", "from_m": 100, "to_m": 400, "kind": "sprint"},
			{"name": "Back Climb", "edge": "ab", "from_m": 0, "to_m": 600, "kind": "climb"}],
		"land": [{"name": "shore", "points": [[-2000, -2000], [2000, -2000], [2000, 2000], [-2000, 2000]]}],
		"beaches": [{"name": "sand", "kind": "sand", "points": [[2000, -500], [2000, 500]]}],
		"places": [{"name": "Port", "kind": "town", "node": "a", "x": 300, "y": 0}]
	})");
	const FString Path = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("NetworkRoadTest.json")));
	TestTrue(TEXT("test network written"), FFileHelper::SaveStringToFile(Tiny, *Path));

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLNetworkRoadTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	AWLRoad* Road = World->SpawnActorDeferred<AWLRoad>(AWLRoad::StaticClass(), FTransform::Identity);
	if (TestNotNull(TEXT("road spawned"), Road))
	{
		Road->NetworkJson = Path;
		Road->bBranch = false;
		Road->HillAmplitudeM = 0.f; // the ground assertions below are about the road, not the noise on top
		UStaticMesh* const Bench = LoadObject<UStaticMesh>(nullptr,
			TEXT("/Game/PolyHaven/Models/painted_wooden_bench/StaticMeshes/painted_wooden_bench.painted_wooden_bench"));
		if (Bench)
		{
			Road->HarborProps.Add(Bench); // 127.1: the town strips take their benches from here
		}
		Road->FinishSpawning(FTransform::Identity);
		Road->Build(); // game worlds build in BeginPlay; these tests have none
		// one spline per edge, the second one a component of its own
		TestEqual(TEXT("spline points of the first edge"), Road->GetSpline()->GetNumberOfSplinePoints(), 3);
		// the two usable routes plus the free ride; "Jump" does not join up and is left out
		const TArray<FWLRoute>& Routes = Road->GetRoutes();
		TestEqual(TEXT("routes from the file plus Erkunden"), Routes.Num(), 3);
		if (Routes.Num() == 3)
		{
			TestEqual(TEXT("route name"), Routes[0].Name, TEXT("A to C"));
			TestTrue(TEXT("point to point"), Routes[0].bPointToPoint);
			TestEqual(TEXT("route length in edges"), Routes[0].Lap.Num(), 2);
			TestNearlyEqual(TEXT("route length"), Routes[0].LengthM, 1200.f, 30.f);
			// the way back uses the twin of the same spline: positive length, ridden against the spline
			TestEqual(TEXT("reverse route"), Routes[1].Name, TEXT("B to A"));
			TestEqual(TEXT("reverse route edge"), Routes[1].Lap.Num(), 1);
			TestTrue(TEXT("reverse twin is the second edge"), Routes[1].Lap[0] == 1);
			TestNearlyEqual(TEXT("reverse edge length"), Road->GetEdgeLengthCm(Routes[1].Lap[0]), 60000.f, 30.f);
			TestTrue(TEXT("free ride last"), Routes[2].bFree);
		}
		TestEqual(TEXT("the start route is the first one"), Road->GetDefaultRoute().Num(), 2);
		// 104.6: A to C rides bc from 600 m; the mark at 100..400 m lies at 700..1000 m of 1200 m
		const TArray<FWLSegmentDef>& Marks = Road->GetSegments();
		TestEqual(TEXT("both marks on the first route"), Marks.Num(), 2);
		if (Marks.Num() == 2)
		{
			TestEqual(TEXT("mark name"), Marks[0].Name, TEXT("B Sprint"));
			TestNearlyEqual(TEXT("mark start"), Marks[0].StartFraction, 700.f / 1200.f, 0.01f);
			TestNearlyEqual(TEXT("mark end"), Marks[0].EndFraction, 1000.f / 1200.f, 0.01f);
			TestNearlyEqual(TEXT("first-edge mark"), Marks[1].EndFraction, 600.f / 1200.f, 0.01f);
		}
		Road->SetActiveRoute(1); // B to A rides ab backwards: the mark runs the other way
		const TArray<FWLSegmentDef>& Back = Road->GetSegments();
		TestEqual(TEXT("one mark on the way back"), Back.Num(), 1);
		if (Back.Num() == 1)
		{
			TestNearlyEqual(TEXT("reverse mark start"), Back[0].StartFraction, 0.f, 0.01f);
			TestNearlyEqual(TEXT("reverse mark end"), Back[0].EndFraction, 1.f, 0.01f);
		}
		Road->SetActiveRoute(0);
		// 104.7: land from the outline, sea beyond it
		TestEqual(TEXT("one land outline"), Road->GetNetworkData().Land.Num(), 1);
		TestEqual(TEXT("one beach"), Road->GetNetworkData().Beaches.Num(), 1);
		// off the road on the land (the corridor would answer the previous case whatever the field says)
		TestTrue(TEXT("land off the road"), Road->TerrainHeight(FVector2D(0.f, 100000.f)) > 50.f);
		// sea inside the field (the far point only tests the field's rim) and beyond it
		TestTrue(TEXT("sea inside the field"), Road->TerrainHeight(FVector2D(400000.f, -300000.f)) < 0.f);
		TestTrue(TEXT("sea outside the field"), Road->TerrainHeight(FVector2D(500000.f, 0.f)) < 0.f);
		// 104.4: the grid answers for every road, not only the first edge — the ground under the second
		// edge is at its height, 50 m beside the first it is lower
		TestNearlyEqual(TEXT("ground on the second edge"), Road->TerrainHeight(FVector2D(60000.f, 30000.f)),
			1600.f, 80.f);
		TestTrue(TEXT("ground beside the first edge is lower"),
			Road->TerrainHeight(FVector2D(30000.f, 5000.f)) < Road->TerrainHeight(FVector2D(30000.f, 0.f)) - 100.f);
		// 104.10: the bridge kind comes with the data, and a bridge edge keeps the ground under its deck at
		// the terrain's own height instead of lifting it to the road: 2 m beside the deck the corridor of the
		// plain road 300 m away has faded, so this is the natural 100 cm and not the deck's 18 m
		TestEqual(TEXT("bridge kind parsed"), Road->GetNetworkData().Edges[2].Bridge, TEXT("beam"));
		TestNearlyEqual(TEXT("no road corridor under a bridge"), Road->TerrainHeight(FVector2D(90000.f, 60200.f)),
			100.f, 30.f);
		// 104.12: the town place becomes one harbour basin (no marina), dug to -6 m beside the road
		TestEqual(TEXT("one network harbour"), Road->GetHarborSpots().Num(), 1);
		if (Road->GetHarborSpots().Num() == 1)
		{
			const auto& Spot = Road->GetHarborSpots()[0];
			TestTrue(TEXT("town harbour is no marina"), !Spot.bMarina);
			TestNearlyEqual(TEXT("basin half width"), static_cast<float>(Spot.Half.Y), 3000.f, 10.f);
			TestTrue(TEXT("basin dug below the sea"), Road->TerrainHeight(FVector2D(30000.f, 4050.f)) < -300.f);
		}
		// 127.1: the asphalt lies on the line the bike rides, also on a ramp between two level ends (the end of a bridge)
		const USplineComponent* Ramp = Road->GetEdgePaths()[6].Spline;
		TArray<USplineMeshComponent*> Pieces;
		Road->GetComponents(Pieces);
		int32 OnRamp = 0;
		float WorstCm = 0.f;
		for (const USplineMeshComponent* Piece : Pieces)
		{
			const FVector A = Piece->GetStartPosition(), B = Piece->GetEndPosition();
			if (!FMath::IsNearlyEqual(Piece->GetStartScale().X, Road->RoadWidthM, 0.01f) || A.X < 119900.f || A.X > 120100.f || B.Y - A.Y < 1.f)
			{
				continue;
			}
			++OnRamp;
			for (float U = 0.1f; U < 0.95f; U += 0.1f)
			{
				const FVector P = FMath::Lerp(A, B, U);
				WorstCm = FMath::Max(WorstCm, FMath::Abs(P.Z - Ramp->FindLocationClosestToWorldLocation(FVector(P.X, P.Y, P.Z), ESplineCoordinateSpace::Local).Z));
			}
		}
		TestTrue(TEXT("asphalt on the ramp"), OnRamp > 4);
		TestTrue(*FString::Printf(TEXT("the asphalt follows the ramp (%.1f cm off)"), WorstCm), WorstCm < 4.f);
		// a car on the slope: its nose climbs with the road, turned round it points down
		TestEqual(TEXT("parked uphill"), WLParkedRotation(FRotator(6.f, 30.f, 0.f), false), FRotator(6.f, 30.f, 0.f));
		TestTrue(TEXT("parked downhill"), WLParkedRotation(FRotator(6.f, 30.f, 0.f), true).Vector().Equals(-FRotator(6.f, 30.f, 0.f).Vector(), 0.001f));
		// the benches of the town strips stand on edges climbing 2 m in 300 (0.38 degrees): with the slope, not level
		TArray<UInstancedStaticMeshComponent*> Layers;
		Road->GetComponents(Layers);
		int32 Benches = 0;
		float Tilt = 0.f;
		for (const UInstancedStaticMeshComponent* Layer : Layers)
		{
			if (!Layer->GetStaticMesh() || !Layer->GetStaticMesh()->GetName().Contains(TEXT("painted_wooden_bench")))
			{
				continue;
			}
			for (int32 i = 0; i < Layer->GetInstanceCount(); ++i)
			{
				FTransform At;
				Layer->GetInstanceTransform(i, At);
				Tilt = FMath::Max(Tilt, static_cast<float>(FMath::Abs(At.Rotator().Pitch)));
				++Benches;
			}
		}
		if (!Bench)
		{
			AddWarning(TEXT("no bench mesh in Content, the slope of the benches is not checked"));
		}
		else
		{
			TestTrue(TEXT("benches on the town strips"), Benches > 0);
			TestNearlyEqual(TEXT("benches lie on the slope of the road"), Tilt, 0.38f, 0.05f);
		}
		const FBox2D Bounds = Road->LandscapeBounds();
		// edge 0 alone ends at 600 m + margin; asking for the last edge plus the margin tests the union
		TestTrue(TEXT("bounds reach the last edge"), Bounds.Max.Y >= 60000.f + Road->TerrainMarginM * 100.f);
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBeachWeightsTest, "Wattlands.Road.BeachWeights",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBeachWeightsTest::RunTest(const FString& Parameters)
{
	// 104.14b: the shingle section runs along x = 0 from y 0 to 10 km (metres in the data, cm in the test);
	// full coverage within 20 m, fading to 0 at 150 m, and 30 m past the ends
	FWLNetworkBeachDef Shingle;
	Shingle.Kind = TEXT("shingle");
	Shingle.Points = {FVector2D(0.f, 0.f), FVector2D(0.f, 10000.f)};
	FWLNetworkBeachDef Lava;
	Lava.Kind = TEXT("lava");
	Lava.Points = {FVector2D(20000.f, 0.f), FVector2D(20000.f, 2000.f)};
	const TArray<FWLNetworkBeachDef> Beaches = {Shingle, Lava};
	const FVector2D OnShore(0.f, 500000.f);
	TestNearlyEqual(TEXT("on the shoreline"), WLBeachWeightsAt(Beaches, OnShore).Shingle, 1.f, 0.01f);
	TestNearlyEqual(TEXT("10 m inland still full"), WLBeachWeightsAt(Beaches, OnShore + FVector2D(1000.f, 0.f)).Shingle, 1.f, 0.01f);
	TestNearlyEqual(TEXT("100 m inland fades"), WLBeachWeightsAt(Beaches, OnShore + FVector2D(10000.f, 0.f)).Shingle,
		1.f - (100.f - 20.f) / (150.f - 20.f), 0.01f);
	TestNearlyEqual(TEXT("180 m inland is sand"), WLBeachWeightsAt(Beaches, OnShore + FVector2D(18000.f, 0.f)).Shingle, 0.f, 0.01f);
	TestNearlyEqual(TEXT("50 m past the end is sand"), WLBeachWeightsAt(Beaches, FVector2D(0.f, 1005000.f)).Shingle, 0.f, 0.01f);
	TestNearlyEqual(TEXT("20 m past the end fades"), WLBeachWeightsAt(Beaches, FVector2D(0.f, 1002000.f)).Shingle,
		1.f - 20.f / 30.f, 0.01f);
	TestNearlyEqual(TEXT("shingle stays off the lava section"), WLBeachWeightsAt(Beaches, FVector2D(2000000.f, 100000.f)).Shingle, 0.f, 0.01f);
	TestNearlyEqual(TEXT("lava section is lava"), WLBeachWeightsAt(Beaches, FVector2D(2000000.f, 100000.f)).Lava, 1.f, 0.01f);
	TestNearlyEqual(TEXT("no beach, no weight"), WLBeachWeightsAt(Beaches, FVector2D(500000.f, 500000.f)).Shingle, 0.f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBeachPropsTest, "Wattlands.Road.BeachProps",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBeachPropsTest::RunTest(const FString& Parameters)
{
	// 105.7: a 1 km sand beach along y = 0 (metres in the data), land at +y: three lidos (at 100, 400 and 700 m,
	// the next one would fall into the last 100 m). 125.1: every lido is of its own size, one in three stays empty
	auto LandCm = [](const FVector2D& P) { return P.Y; };
	FWLNetworkBeachDef Sand;
	Sand.Kind = TEXT("sand");
	Sand.Points = {FVector2D(0.f, 0.f), FVector2D(400.f, 0.f), FVector2D(1000.f, 0.f)};
	TArray<FWLBeachProp> Props;
	int32 Cluster = 0;
	WLBeachProps(Sand, LandCm, Props, Cluster);
	auto Count = [&Props](EWLBeachProp Kind)
	{
		return Props.FilterByPredicate([Kind](const FWLBeachProp& P) { return P.Kind == Kind; }).Num();
	};
	TestEqual(TEXT("three lidos"), Cluster, 3);
	TestEqual(TEXT("two loungers per parasol"), Count(EWLBeachProp::Lounger), 2 * Count(EWLBeachProp::Parasol));
	TestTrue(TEXT("a tower, a net and a hut per lido"), Count(EWLBeachProp::Tower) > 0
		&& Count(EWLBeachProp::Tower) == Count(EWLBeachProp::Hut) && Count(EWLBeachProp::Tower) == Count(EWLBeachProp::Volley));
	{
		// 125.1: 20 lidos: the same every time, of many sizes, together 45 to 80 % of the 12 parasols each had
		FWLNetworkBeachDef Long = Sand;
		Long.Points = { FVector2D(0.f, 0.f), FVector2D(6000.f, 0.f) };
		TArray<FWLBeachProp> A, B;
		int32 ClustersA = 0, ClustersB = 0;
		WLBeachProps(Long, LandCm, A, ClustersA);
		WLBeachProps(Long, LandCm, B, ClustersB);
		TestEqual(TEXT("20 lidos"), ClustersA, 20);
		bool bSame = A.Num() == B.Num();
		TMap<int32, int32> Sizes;
		int32 Parasols = 0;
		for (int32 i = 0; i < A.Num(); ++i)
		{
			bSame &= A[i].LocationCm == B[i].LocationCm && A[i].Kind == B[i].Kind;
			Parasols += A[i].Kind == EWLBeachProp::Parasol ? 1 : 0;
			Sizes.FindOrAdd(A[i].Cluster) += A[i].Kind == EWLBeachProp::Parasol ? 1 : 0;
		}
		TestTrue(TEXT("the same beach every time"), bSame);
		TSet<int32> Different;
		for (const TPair<int32, int32>& Size : Sizes)
		{
			Different.Add(Size.Value);
		}
		TestTrue(TEXT("lidos of different sizes"), Different.Num() >= 3);
		TestTrue(TEXT("some stay empty"), Sizes.Num() < 20);
		TestTrue(*FString::Printf(TEXT("%d parasols are 45 to 80 %% of 240"), Parasols), Parasols > 108 && Parasols < 192);
		// The surf beach: boards, no parasols
		Long.Style = TEXT("surf");
		TArray<FWLBeachProp> Surf;
		int32 SurfClusters = 0;
		WLBeachProps(Long, LandCm, Surf, SurfClusters);
		auto SurfCount = [&Surf](EWLBeachProp Kind) { return Surf.FilterByPredicate([Kind](const FWLBeachProp& P) { return P.Kind == Kind; }).Num(); };
		TestEqual(TEXT("no parasols on the surf beach"), SurfCount(EWLBeachProp::Parasol), 0);
		TestEqual(TEXT("a rack at every station"), SurfCount(EWLBeachProp::Rack), 20);
		TestTrue(TEXT("with its boards"), SurfCount(EWLBeachProp::Board) >= 20 * 7);
	}
	bool bOnSand = true, bSeaward = true;
	for (const FWLBeachProp& P : Props)
	{
		bSeaward &= P.SeaDir.Equals(FVector2D(0.f, -1.f), 0.001f);
		if (P.Kind == EWLBeachProp::Parasol)
		{
			bOnSand &= P.LocationCm.Y >= 1199.f && P.LocationCm.Y <= 2601.f;
		}
	}
	TestTrue(TEXT("parasols 12-26 m from the waterline"), bOnSand);
	TestTrue(TEXT("every prop faces the sea"), bSeaward);
	// The same beach drawn the other way round faces the same sea
	FWLNetworkBeachDef Reversed = Sand;
	Algo::Reverse(Reversed.Points);
	TArray<FWLBeachProp> Back;
	int32 BackCluster = 0;
	WLBeachProps(Reversed, LandCm, Back, BackCluster);
	TestTrue(TEXT("reversed: props too"), Back.Num() > 0);
	TestFalse(TEXT("reversed: still facing the sea"), Back.ContainsByPredicate(
		[](const FWLBeachProp& P) { return !P.SeaDir.Equals(FVector2D(0.f, -1.f), 0.001f); }));
	// Shingle: every second station, parasols and loungers only; lava and cliff: nothing
	FWLNetworkBeachDef Shingle = Sand;
	Shingle.Kind = TEXT("shingle");
	TArray<FWLBeachProp> Pebbles;
	int32 PebbleCluster = 0;
	WLBeachProps(Shingle, LandCm, Pebbles, PebbleCluster);
	TestEqual(TEXT("shingle: two lidos, 600 m apart"), PebbleCluster, 2);
	TestFalse(TEXT("shingle: parasols and loungers only"), Pebbles.ContainsByPredicate([](const FWLBeachProp& P)
		{ return P.Kind != EWLBeachProp::Parasol && P.Kind != EWLBeachProp::Lounger; }));
	// The section drawn 5 m inland of the water: the props still measure from the waterline (y = 0)
	FWLNetworkBeachDef Inland = Sand;
	for (FVector2D& Point : Inland.Points)
	{
		Point.Y = 5.f;
	}
	TArray<FWLBeachProp> Moved;
	int32 MovedCluster = 0;
	WLBeachProps(Inland, LandCm, Moved, MovedCluster);
	TestEqual(TEXT("inland section: as many props"), Moved.Num(), Props.Num());
	TestFalse(TEXT("inland section: parasols 12-26 m from the waterline"), Moved.ContainsByPredicate([](const FWLBeachProp& P)
		{ return P.Kind == EWLBeachProp::Parasol && (P.LocationCm.Y < 1199.f || P.LocationCm.Y > 2601.f); }));
	// Off the land field (-1e6): no station
	TArray<FWLBeachProp> Lost;
	int32 LostCluster = 0;
	WLBeachProps(Sand, [](const FVector2D&) { return -1e6f; }, Lost, LostCluster);
	TestEqual(TEXT("off the land field: nothing"), Lost.Num(), 0);
	FWLNetworkBeachDef Lava = Sand;
	Lava.Kind = TEXT("lava");
	TArray<FWLBeachProp> None;
	int32 NoneCluster = 0;
	WLBeachProps(Lava, LandCm, None, NoneCluster);
	TestEqual(TEXT("lava stays empty"), None.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetworkGroundTest, "Wattlands.Road.NetworkGround",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetworkGroundTest::RunTest(const FString& Parameters)
{
	// 104.17: a 900 m summit at 5 km with a 2 km spread, a flat harbour at 22 m, land base 10 m. Positions in
	// metres in the data, cm in the call; InlandCm is the distance to the shore
	FWLNetworkHillDef Summit;
	Summit.Centre = FVector2D(5000.f, 0.f);
	Summit.PeakM = 900.f;
	Summit.SigmaM = 2000.f;
	FWLNetworkFlatDef Harbour;
	Harbour.Centre = FVector2D(-5000.f, 0.f);
	Harbour.HeightM = 22.f;
	Harbour.RadiusM = 1200.f;
	const TArray<FWLNetworkHillDef> Hills = {Summit};
	const TArray<FWLNetworkFlatDef> Flats = {Harbour};

	const float SummitCm = WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(500000.f, 0.f), 1000000.f);
	TestNearlyEqual(TEXT("summit peak"), SummitCm, 91000.f, 1.f);
	const float Halfway = WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(700000.f, 0.f), 1000000.f);
	TestNearlyEqual(TEXT("hill falls off with its spread"), Halfway, (10.f + 900.f * FMath::Exp(-0.5f)) * 100.f, 1.f);
	// the hills fade within the first 50 to 550 m inland
	TestNearlyEqual(TEXT("at the shore the hills are gone"), WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(500000.f, 0.f), 5000.f), 1000.f, 5.f);
	TestNearlyEqual(TEXT("full crest from 550 m inland"), WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(500000.f, 0.f), 55000.f), 91000.f, 50.f);
	TestNearlyEqual(TEXT("harbour flat"), WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(-500000.f, 0.f), 100000.f), 2200.f, 1.f);
	TestNearlyEqual(TEXT("flat blends out at its radius"), WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(-620000.f, 0.f), 100000.f), 1000.f, 1.f);
	TestNearlyEqual(TEXT("land base far from everything"), WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(0.f, 2000000.f), 100000.f), 1000.f, 1.f);
	// the tallest hill wins instead of the hills adding up
	FWLNetworkHillDef Ridge = Summit;
	Ridge.PeakM = 300.f;
	const TArray<FWLNetworkHillDef> Two = {Summit, Ridge};
	TestNearlyEqual(TEXT("tallest hill wins"), WLNetworkGroundCm(Two, Flats, 10.f, FVector2D(500000.f, 0.f), 1000000.f), 91000.f, 1.f);
	// half way through the shore fade: 300 m inland
	TestNearlyEqual(TEXT("half faded at 300 m inland"), WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(500000.f, 0.f), 30000.f), 46000.f, 100.f);
	// 104.25: the cliff coast lift rises to full height within 80 m of the waterline and the flats still win
	TestNearlyEqual(TEXT("no cliff, no lift"), WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(2000000.f, 2000000.f), 6000.f),
		1000.f, 1.f);
	TestNearlyEqual(TEXT("cliff lift at the waterline is zero"),
		WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(2000000.f, 2000000.f), 0.f, 5500.f, 1.f), 1000.f, 1.f);
	TestNearlyEqual(TEXT("cliff lift full 80 m inland"),
		WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(2000000.f, 2000000.f), 8000.f, 5500.f, 1.f, 8000.f), 6500.f, 1.f);
	TestNearlyEqual(TEXT("cliff lift half at 40 m"),
		WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(2000000.f, 2000000.f), 4000.f, 5500.f, 1.f, 8000.f), 3750.f, 1.f);
	TestNearlyEqual(TEXT("a flat stays level on a cliff coast"),
		WLNetworkGroundCm(Hills, Flats, 10.f, FVector2D(-500000.f, 0.f), 8000.f, 5500.f, 1.f), 2200.f, 1.f);

	// the nearest shore section decides which coasts are cliffs; the plateau ends inland
	FWLNetworkBeachDef SeaCliff;
	SeaCliff.Kind = TEXT("cliff");
	SeaCliff.Points = {FVector2D(0.f, 0.f), FVector2D(20000.f, 0.f)};
	FWLNetworkBeachDef SeaSand;
	SeaSand.Kind = TEXT("sand");
	SeaSand.Points = {FVector2D(0.f, 200.f), FVector2D(20000.f, 200.f)}; // 105.1: within the cliff's reach
	const TArray<FWLNetworkBeachDef> Shore = {SeaCliff, SeaSand};
	TestNearlyEqual(TEXT("a cliff section lifts its coast"), WLCliffSectionWeight(Shore, FVector2D(500000.f, 1000.f), 5000.f), 1.f, 0.01f);
	TestNearlyEqual(TEXT("a sand section does not lift"), WLCliffSectionWeight(Shore, FVector2D(500000.f, 5000000.f), 5000.f), 0.f, 0.01f);
	// halfway between the two sections the weight is 0.5, so the land does not step at a section boundary
	TestNearlyEqual(TEXT("blend halfway between cliff and beach"),
		WLCliffSectionWeight(Shore, FVector2D(500000.f, 10000.f), 5000.f), 0.5f, 0.05f);
	TestNearlyEqual(TEXT("the plateau ends 600 to 1200 m inland"),
		WLCliffSectionWeight(Shore, FVector2D(500000.f, 1000.f), 120000.f), 0.f, 0.01f);
	TestNearlyEqual(TEXT("halfway to the inland end"),
		WLCliffSectionWeight(Shore, FVector2D(500000.f, 1000.f), 90000.f), 0.5f, 0.01f);
	// 105.1: a section reaches 600 to 1200 m — a far shore with no section of its own is a beach, not a cliff
	const TArray<FWLNetworkBeachDef> CliffOnly = {SeaCliff};
	TestNearlyEqual(TEXT("a cliff reaches 600 m in full"),
		WLCliffSectionWeight(CliffOnly, FVector2D(500000.f, 60000.f), 5000.f), 1.f, 0.01f);
	TestNearlyEqual(TEXT("halfway to the end of its reach"),
		WLCliffSectionWeight(CliffOnly, FVector2D(500000.f, 90000.f), 5000.f), 0.5f, 0.01f);
	TestNearlyEqual(TEXT("no cliff beyond 1200 m"),
		WLCliffSectionWeight(CliffOnly, FVector2D(500000.f, 500000.f), 5000.f), 0.f, 0.01f);

	// a degenerate hill must not divide by zero
	FWLNetworkHillDef FlatHill = Summit;
	FlatHill.SigmaM = 0.f;
	TestNearlyEqual(TEXT("no spread, no hill"), WLNetworkGroundCm({FlatHill}, Flats, 10.f, FVector2D(500000.f, 0.f), 1000000.f), 1000.f, 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLSandGroundTest, "Wattlands.Road.SandGround",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLSandGroundTest::RunTest(const FString& Parameters)
{
	// 105.10: a 100 m sand square beside an ordinary island; only the square counts as sand ground
	FWLNetworkLandDef Sand;
	Sand.bSand = true;
	Sand.Points = {FVector2D(0.f, 0.f), FVector2D(100.f, 0.f), FVector2D(100.f, 100.f), FVector2D(0.f, 100.f)};
	FWLNetworkLandDef Green;
	Green.Points = {FVector2D(200.f, 0.f), FVector2D(300.f, 0.f), FVector2D(300.f, 100.f), FVector2D(200.f, 100.f)};
	const TArray<FWLNetworkLandDef> Land = {Sand, Green};
	TestTrue(TEXT("inside the sand island"), WLSandGroundAt(Land, FVector2D(5000.f, 5000.f)));
	TestFalse(TEXT("inside the green island"), WLSandGroundAt(Land, FVector2D(25000.f, 5000.f)));
	TestFalse(TEXT("at sea"), WLSandGroundAt(Land, FVector2D(15000.f, 5000.f)));
	TestFalse(TEXT("no sand island, no sand"), WLSandGroundAt({Green}, FVector2D(25000.f, 5000.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLShoreProfileTest, "Wattlands.Road.ShoreProfile",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLShoreProfileTest::RunTest(const FString& Parameters)
{
	// 105.2: a 90 m sand beach rises to 1.8 m, the land behind it at 35 %; a cliff rises at 150 % after 3 m
	TestNearlyEqual(TEXT("waterline at sea level"), WLShoreProfileCm(0.f, 9000.f, 0.f), 0.f, 0.1f);
	TestNearlyEqual(TEXT("top of a 90 m beach"), WLShoreProfileCm(9000.f, 9000.f, 0.f), 180.f, 0.1f);
	TestNearlyEqual(TEXT("10 m behind the beach"), WLShoreProfileCm(10000.f, 9000.f, 0.f), 180.f + 350.f, 0.1f);
	TestNearlyEqual(TEXT("cliff 10 m inland"), WLShoreProfileCm(1000.f, 300.f, 1.f), 6.f + 700.f * 1.5f, 0.1f);
	// the shallows: 1.2 % over the first 300 m, so 100 m out the water is 1.2 m deep over sand
	TestNearlyEqual(TEXT("100 m out"), WLShoreProfileCm(-10000.f, 9000.f, 0.f), -120.f, 0.1f);
	TestNearlyEqual(TEXT("end of the shallows"), WLShoreProfileCm(-30000.f, 9000.f, 0.f), -360.f, 0.1f);
	TestNearlyEqual(TEXT("deeper at 5 % beyond"), WLShoreProfileCm(-40000.f, 9000.f, 0.f), -860.f, 0.1f);
	TestNearlyEqual(TEXT("at most 30 m deep"), WLShoreProfileCm(-500000.f, 9000.f, 0.f), -3000.f, 0.1f);
	TestNearlyEqual(TEXT("a cliff drops straight away"), WLShoreProfileCm(-1000.f, 300.f, 1.f), -1000.f, 0.1f);
	// TerrainHeight skips the section search beyond 900 m out and takes a sand bed (Cliff 0): sand and cliff beds
	// must both lie on the 30 m cap there, or the sea floor steps along that ring
	TestNearlyEqual(TEXT("sand and cliff bed meet at the far-sea shortcut"), WLShoreProfileCm(-90000.f, 9000.f, 0.f),
		WLShoreProfileCm(-90000.f, 300.f, 1.f), 1.f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBridgeWaterTest, "Wattlands.Road.BridgeWater",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBridgeWaterTest::RunTest(const FString& Parameters)
{
	// 106.22: on a bridge edge the water runs are deck, half-open [start, end) in cm along the edge (runs in
	// metres): the shoulder and fringe ribbons stop exactly at the deck start and start again at its end
	const TArray<FVector2D> Runs = {FVector2D(356.f, 3608.f), FVector2D(4000.f, 4100.5f)};
	TestFalse(TEXT("before the first run is land"), WLOnBridgeWater(Runs, 35590.f));
	TestTrue(TEXT("the deck starts at the run start"), WLOnBridgeWater(Runs, 35600.f));
	TestTrue(TEXT("inside the run is deck"), WLOnBridgeWater(Runs, 100000.f));
	TestFalse(TEXT("the deck ends at the run end"), WLOnBridgeWater(Runs, 360800.f));
	TestTrue(TEXT("a second run is deck too"), WLOnBridgeWater(Runs, 410000.f));
	TestFalse(TEXT("past the second run is land"), WLOnBridgeWater(Runs, 410050.f));
	// A run boundary with 0.1 m steps (Coast's laguna edge): the same cm value that the walk steps use ends the deck
	const TArray<FVector2D> Coast = {FVector2D(2463.8f, 5983.5f)};
	TestTrue(TEXT("deck at a 0.1 m run start"), WLOnBridgeWater(Coast, static_cast<float>(2463.8f) * 100.f));
	TestTrue(TEXT("1 cm before a 0.1 m run end"), WLOnBridgeWater(Coast, static_cast<float>(5983.5f) * 100.f - 1.f));
	TestFalse(TEXT("deck ends at a 0.1 m run end"), WLOnBridgeWater(Coast, static_cast<float>(5983.5f) * 100.f));
	// An empty list holds no run; OnBridgeDeck turns a bridge edge without runs into deck over its whole length
	TestFalse(TEXT("an empty run list holds no place"), WLOnBridgeWater(TArray<FVector2D>(), 0.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBridgeSpanTest, "Wattlands.Road.BridgeSpan",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBridgeSpanTest::RunTest(const FString& Parameters)
{
	// 106.24: the widest water run in cm; before, the whole edge 0..L always won, so the suspension bridge's
	// cable anchored at the edge ends on land and its hangers ran on over the land parts
	const TArray<FVector2D> Sospeso = {FVector2D(356.0, 3608.0)};
	const FVector2D Span = WLWidestWaterRunCm(&Sospeso, 414150.f);
	TestTrue(TEXT("sospeso span starts at the water run"), Span.X == 35600.0 && Span.Y == 360800.0);
	// Coast's laguna edge: three runs, the last is the widest (4123.8 m)
	const TArray<FVector2D> Laguna = {FVector2D(528.0, 2463.8), FVector2D(4227.6, 5983.5), FVector2D(7531.3, 11655.1)};
	const FVector2D Wide = WLWidestWaterRunCm(&Laguna, 1220350.f);
	TestTrue(TEXT("laguna picks its widest run"),
		Wide.X == static_cast<double>(WLWaterRunCm(7531.3)) && Wide.Y == static_cast<double>(WLWaterRunCm(11655.1)));
	// Order does not matter: a longer first run wins, a shorter second one does not
	const TArray<FVector2D> First = {FVector2D(100.0, 900.0), FVector2D(1000.0, 1100.0)};
	const FVector2D Kept = WLWidestWaterRunCm(&First, 500000.f);
	TestTrue(TEXT("the first, longer run is kept"), Kept.X == 10000.0 && Kept.Y == 90000.0);
	const TArray<FVector2D> Second = {FVector2D(1000.0, 1100.0), FVector2D(100.0, 900.0)};
	const FVector2D Later = WLWidestWaterRunCm(&Second, 500000.f);
	TestTrue(TEXT("a later, longer run replaces the first"), Later.X == 10000.0 && Later.Y == 90000.0);
	// No run list: an all-bridge edge keeps the whole edge (0..L), like OnBridgeDeck
	const FVector2D Whole = WLWidestWaterRunCm(nullptr, 414150.f);
	TestTrue(TEXT("no list falls back to the whole edge"), Whole.X == 0.0 && Whole.Y == 414150.0);
	const TArray<FVector2D> NoRuns;
	const FVector2D Empty = WLWidestWaterRunCm(&NoRuns, 123400.f);
	TestTrue(TEXT("an empty list falls back to the whole edge"), Empty.X == 0.0 && Empty.Y == 123400.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCausewayArchTest, "Wattlands.Road.CausewayArch",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCausewayArchTest::RunTest(const FString& Parameters)
{
	// 106.29: the Faro causeway's opening: 40 m wide, 4.5 m from the springing to the crown
	const TArray<FWLArchPiece> Ring = WLArchRing(2000.f, 450.f, 16);
	TestEqual(TEXT("one piece per step"), Ring.Num(), 16);
	float X = -2000.f, Z = 0.f, Highest = 0.f;
	bool bJoined = true;
	for (const FWLArchPiece& Piece : Ring)
	{
		// every piece starts where the one before ended, and the walls on top leave no gap along the road
		const float DX = FMath::Cos(FMath::DegreesToRadians(Piece.PitchDeg)) * Piece.Length;
		const float DZ = FMath::Sin(FMath::DegreesToRadians(Piece.PitchDeg)) * Piece.Length;
		bJoined &= FMath::IsNearlyEqual(Piece.X - DX * 0.5f, X, 0.5f) && FMath::IsNearlyEqual(Piece.Z - DZ * 0.5f, Z, 0.5f)
			&& FMath::IsNearlyEqual(Piece.Width, DX, 0.5f);
		X += DX;
		Z += DZ;
		Highest = FMath::Max(Highest, Z);
	}
	TestTrue(TEXT("the pieces join"), bJoined);
	TestEqual(TEXT("ends at the other side"), X, 2000.f, 1.f);
	TestEqual(TEXT("ends at the springing"), Z, 0.f, 1.f);
	TestEqual(TEXT("crown at the full rise"), Highest, 450.f, 1.f);
	// The Faro causeway: deck 4.46 m over the sea, bed 30 m down. The old arch stood on the bed, its crown under water
	const FVector2D Faro = WLArchHeightsCm(446.f, -3000.f, 75.f);
	TestTrue(TEXT("springs just below the water line"), Faro.X == -50.0);
	TestTrue(TEXT("open by more than 3 m over the water"), Faro.Y - 37.5 > 300.0);
	TestTrue(TEXT("crown stays under the deck"), Faro.Y + 37.5 <= 426.0);
	TestTrue(TEXT("on dry ground it springs from the ground"), WLArchHeightsCm(900.f, 120.f, 75.f).X == 120.0);
	return true;
}
