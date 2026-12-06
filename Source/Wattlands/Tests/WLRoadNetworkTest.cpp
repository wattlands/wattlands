#include "WLRoadNetwork.h"
#include "WLRoad.h"
#include "WLWorlds.h"
#include "Misc/AutomationTest.h"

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
	Duplicate.Edges.Add({ 3, 2, 10.f });
	TestFalse(TEXT("duplicate edge"), Duplicate.Validate(Error));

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

#endif
