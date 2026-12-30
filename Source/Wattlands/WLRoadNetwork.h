#pragma once

#include "CoreMinimal.h"
#include "Algo/BinarySearch.h"
#include "Algo/Reverse.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// Nodes and edges of the road network. The geometry comes from the spline, the edges carry
// length and neighborhood for routes and branches (phase 3.2).
struct FWLRoadEdge
{
	int32 From = INDEX_NONE;
	int32 To = INDEX_NONE;
	float LengthM = 0.f;
};

// 104.5: the next edge of a route list. A lap wraps, an open course ends (INDEX_NONE). The list is what a
// network rides, so a node passed twice (figure-eight, the same bridge both ways) needs no node lookup
inline int32 WLNextRouteEdgeIndex(int32 Index, int32 Num, bool bLap)
{
	if (Num <= 0 || Index == INDEX_NONE)
	{
		return INDEX_NONE;
	}
	if (Index + 1 < Num)
	{
		return Index + 1;
	}
	return bLap ? 0 : INDEX_NONE;
}

// Named route: closed lap plus lead-in from the start to the lap start
struct FWLRoute
{
	FString Name;
	TArray<int32> Lap;
	TArray<int32> LeadIn;
	float LengthM = 0.f;
	float ElevationM = 0.f;
	int32 Laps = 1; // how often the lap is ridden for the full course (city: 2 for ≥ 50 km)
	bool bFree = false; // explore: without lead-in, length and elevation over all paths
	bool bPointToPoint = false; // open course: start and finish are different gates, the ride ends at the last edge
	int32 Revision = 0; // 125.1: of the road it runs over, for the key of its best time (0 = the key as ever)
};

struct FWLRoadNetwork
{
	TArray<FVector> Nodes;
	TArray<FWLRoadEdge> Edges;

	int32 AddNode(const FVector& Location)
	{
		return Nodes.Add(Location);
	}

	int32 AddEdge(int32 From, int32 To, float LengthM)
	{
		check(From != To);
		return Edges.Add({ From, To, FMath::Max(LengthM, 0.f) });
	}

	// All edges at a node, regardless of the direction in which they are entered
	TArray<int32> EdgesAt(int32 Node) const
	{
		TArray<int32> Result;
		for (int32 i = 0; i < Edges.Num(); ++i)
		{
			if (Edges[i].From == Node || Edges[i].To == Node)
			{
				Result.Add(i);
			}
		}
		return Result;
	}

	float RouteLengthM(const TArray<int32>& Route) const
	{
		float Sum = 0.f;
		for (const int32 Index : Route)
		{
			if (Edges.IsValidIndex(Index))
			{
				Sum += Edges[Index].LengthM;
			}
		}
		return Sum;
	}

	// Next edge of the default route from a node; INDEX_NONE if none starts there
	int32 DefaultNextEdge(int32 Node, const TArray<int32>& Route) const
	{
		for (const int32 Index : Route)
		{
			if (Edges.IsValidIndex(Index) && Edges[Index].From == Node)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	// 86.3: riding backwards. The edges that end at a node, and among them the one of the route — the edge a
	// rider riding the route backwards comes onto; INDEX_NONE if none ends there
	TArray<int32> EdgesInto(int32 Node) const
	{
		TArray<int32> Result;
		for (int32 i = 0; i < Edges.Num(); ++i)
		{
			if (Edges[i].To == Node)
			{
				Result.Add(i);
			}
		}
		return Result;
	}

	int32 DefaultPrevEdge(int32 Node, const TArray<int32>& Route) const
	{
		for (const int32 Index : Route)
		{
			if (Edges.IsValidIndex(Index) && Edges[Index].To == Node)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	// Does the edge sequence follow without gaps and close into a lap? A route across a junction that
	// does not meet this would jump at the shared node and stays out.
	bool IsClosedWalk(const TArray<int32>& Walk) const
	{
		if (Walk.Num() < 2)
		{
			return false;
		}
		for (const int32 Index : Walk)
		{
			if (!Edges.IsValidIndex(Index))
			{
				return false;
			}
		}
		for (int32 i = 0; i < Walk.Num(); ++i)
		{
			if (Edges[Walk[i]].To != Edges[Walk[(i + 1) % Walk.Num()]].From)
			{
				return false;
			}
		}
		return true;
	}

	// Loop across a junction: side road A to the junction, there onto B, and the lap from B's end back to the
	// start of A. The ring begins at the start of A so the lead-in ends exactly there (as with the side road).
	// From/To are lap points; edge i belongs to node i -> i+1.
	bool ComposeCrossingLap(const TArray<int32>& Ring, int32 From, int32 To, const TArray<int32>& InEdges,
		const TArray<int32>& OutEdges, TArray<int32>& OutLap) const
	{
		if (From < 0 || To < 0 || !Ring.IsValidIndex(From) || !Ring.IsValidIndex(To) || InEdges.IsEmpty()
			|| OutEdges.IsEmpty())
		{
			return false;
		}
		OutLap.Reset();
		OutLap.Append(InEdges);
		OutLap.Append(OutEdges);
		if (To > From)
		{
			// around the lap end; To < From instead takes the piece in between, otherwise it would come twice
			for (int32 i = To; i < Ring.Num(); ++i)
			{
				OutLap.Add(Ring[i]);
			}
			for (int32 i = 0; i < From; ++i)
			{
				OutLap.Add(Ring[i]);
			}
		}
		else
		{
			for (int32 i = To; i < From; ++i)
			{
				OutLap.Add(Ring[i]);
			}
		}
		return IsClosedWalk(OutLap);
	}

	// First edge from a node that does not belong to the default route (branch)
	int32 BranchEdgeAt(int32 Node, const TArray<int32>& Route) const
	{
		for (int32 i = 0; i < Edges.Num(); ++i)
		{
			if (Edges[i].From == Node && !Route.Contains(i))
			{
				return i;
			}
		}
		return INDEX_NONE;
	}

	// Shortest way from one node to another in the direction of travel (Dijkstra over the edge lengths), as edge
	// indices. Start == End gives an empty path. False if a node does not exist or cannot be reached.
	bool FindPath(int32 Start, int32 End, TArray<int32>& OutEdges) const
	{
		OutEdges.Reset();
		if (!Nodes.IsValidIndex(Start) || !Nodes.IsValidIndex(End))
		{
			return false;
		}
		if (Start == End)
		{
			return true;
		}
		TArray<TArray<int32>> Outgoing;
		Outgoing.SetNum(Nodes.Num());
		for (int32 i = 0; i < Edges.Num(); ++i)
		{
			if (Nodes.IsValidIndex(Edges[i].From) && Nodes.IsValidIndex(Edges[i].To))
			{
				Outgoing[Edges[i].From].Add(i);
			}
		}
		// Open list as a heap of (cost, node); the first time a node is taken its cost is final
		auto Less = [](const TPair<float, int32>& X, const TPair<float, int32>& Y) { return X.Key < Y.Key; };
		TArray<TPair<float, int32>> Open;
		TArray<float> Cost;
		TArray<int32> PreviousEdge;
		TArray<bool> Done;
		Cost.Init(TNumericLimits<float>::Max(), Nodes.Num());
		PreviousEdge.Init(INDEX_NONE, Nodes.Num());
		Done.Init(false, Nodes.Num());
		Cost[Start] = 0.f;
		Open.HeapPush({ 0.f, Start }, Less);
		while (!Open.IsEmpty())
		{
			TPair<float, int32> Current;
			Open.HeapPop(Current, Less);
			if (Done[Current.Value])
			{
				continue;
			}
			Done[Current.Value] = true;
			if (Current.Value == End)
			{
				break;
			}
			for (const int32 Index : Outgoing[Current.Value])
			{
				const int32 Next = Edges[Index].To;
				const float NewCost = Cost[Current.Value] + Edges[Index].LengthM;
				if (NewCost < Cost[Next])
				{
					Cost[Next] = NewCost;
					PreviousEdge[Next] = Index;
					Open.HeapPush({ NewCost, Next }, Less);
				}
			}
		}
		if (PreviousEdge[End] == INDEX_NONE)
		{
			return false;
		}
		for (int32 Node = End; Node != Start; Node = Edges[PreviousEdge[Node]].From)
		{
			OutEdges.Add(PreviousEdge[Node]);
		}
		Algo::Reverse(OutEdges);
		return true;
	}

	// Route through waypoints (network nodes), each leg the shortest way in the direction of travel. The last
	// waypoint need not be the first: then the route ends there (point to point). Nodes may repeat (figure eight).
	// The bike picks its next edge by node, so a route that leaves the same node twice cannot be followed; the
	// caller has to check that (see BuildRoutes).
	bool ComposeWaypointRoute(const TArray<int32>& Waypoints, TArray<int32>& OutEdges, FString& OutError) const
	{
		OutEdges.Reset();
		OutError.Reset();
		if (Waypoints.Num() < 2)
		{
			OutError = TEXT("at least two waypoints are needed");
			return false;
		}
		for (const int32 Waypoint : Waypoints)
		{
			if (!Nodes.IsValidIndex(Waypoint))
			{
				OutError = FString::Printf(TEXT("waypoint %d does not exist"), Waypoint);
				return false;
			}
		}
		for (int32 i = 0; i + 1 < Waypoints.Num(); ++i)
		{
			TArray<int32> Leg;
			if (!FindPath(Waypoints[i], Waypoints[i + 1], Leg))
			{
				OutError = FString::Printf(TEXT("waypoint %d cannot be reached from waypoint %d"),
					Waypoints[i + 1], Waypoints[i]);
				return false;
			}
			OutEdges.Append(Leg);
		}
		if (OutEdges.IsEmpty())
		{
			OutError = TEXT("route without edges");
			return false;
		}
		return true;
	}

	// Valid nodes, no loops or duplicate edges, everything connected. 104.8: a network may run two roads
	// between the same nodes (the dunes and the ridge of the pine island), so it allows parallel edges
	bool Validate(FString& OutError, bool bAllowParallel = false) const
	{
		if (Nodes.IsEmpty())
		{
			OutError = TEXT("no nodes");
			return false;
		}
		TSet<uint64> Directions;
		Directions.Reserve(Edges.Num());
		for (int32 i = 0; i < Edges.Num(); ++i)
		{
			const FWLRoadEdge& Edge = Edges[i];
			if (!Nodes.IsValidIndex(Edge.From) || !Nodes.IsValidIndex(Edge.To))
			{
				OutError = FString::Printf(TEXT("Edge %d points to a missing node"), i);
				return false;
			}
			if (Edge.From == Edge.To)
			{
				OutError = FString::Printf(TEXT("Edge %d is a loop"), i);
				return false;
			}
			if (!(Edge.LengthM > 0.f))
			{
				OutError = FString::Printf(TEXT("Edge %d has no length"), i);
				return false;
			}
			// One key per direction: the same connection may exist both ways (a two-way road), but not twice
			const uint64 Key = (static_cast<uint64>(static_cast<uint32>(Edge.From)) << 32)
				| static_cast<uint32>(Edge.To);
			if (Directions.Contains(Key) && !bAllowParallel)
			{
				OutError = FString::Printf(TEXT("Edge %d is duplicated"), i);
				return false;
			}
			Directions.Add(Key);
		}

		TArray<bool> Seen;
		Seen.Init(false, Nodes.Num());
		TArray<int32> Queue{ 0 };
		Seen[0] = true;
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			for (const int32 Index : EdgesAt(Queue[Head]))
			{
				const int32 Next = Edges[Index].From == Queue[Head] ? Edges[Index].To : Edges[Index].From;
				if (!Seen[Next])
				{
					Seen[Next] = true;
					Queue.Add(Next);
				}
			}
		}
		if (Seen.Contains(false))
		{
			OutError = TEXT("Network is not connected");
			return false;
		}
		OutError.Reset();
		return true;
	}
};

// 122: a route with the start of each of its edges. The lap of a pass has 12 400 edges, and the bikes, the gradient strips
// and the map asked for its length and for places on it hundreds of times per frame, each time over the whole list
struct FWLRouteTable
{
	TArray<int32> Edges;
	TArray<float> StartCm; // one more than Edges: the last entry is the end
	TMap<int32, int32> FirstIndex; // edge -> its first place in the list
	float LengthM = 0.f;

	template <typename FEdgeCm>
	void Build(const FWLRoadNetwork& Network, const TArray<int32>& Route, const FEdgeCm& EdgeCm)
	{
		Edges = Route;
		LengthM = Network.RouteLengthM(Route);
		StartCm.Reset(Route.Num() + 1);
		FirstIndex.Reset();
		FirstIndex.Reserve(Route.Num());
		float Cm = 0.f;
		for (int32 i = 0; i < Route.Num(); ++i)
		{
			StartCm.Add(Cm);
			Cm += EdgeCm(Route[i]);
			if (!FirstIndex.Contains(Route[i]))
			{
				FirstIndex.Add(Route[i], i);
			}
		}
		StartCm.Add(Cm);
	}

	// Edge and distance on it for a place on the route; a place before the start or behind the end runs round
	void Locate(float Cm, int32& OutEdge, float& OutAlongCm) const
	{
		OutEdge = INDEX_NONE;
		OutAlongCm = 0.f;
		const float Total = LengthM * 100.f;
		if (Total <= 0.f || Edges.IsEmpty())
		{
			return;
		}
		Cm = FMath::Fmod(FMath::Fmod(Cm, Total) + Total, Total);
		// The first edge that ends at Cm or behind it
		const int32 i = FMath::Min(static_cast<int32>(Algo::LowerBound(MakeArrayView(StartCm).RightChop(1), Cm)), Edges.Num() - 1);
		OutEdge = Edges[i];
		OutAlongCm = FMath::Min(Cm, StartCm[i + 1]) - StartCm[i];
	}

	// Place on the route of a point on an edge, < 0 beside the route. Index: which pass over the edge, INDEX_NONE for the first
	float PositionCm(int32 Edge, float AlongCm, int32 Index = INDEX_NONE) const
	{
		if (Index == INDEX_NONE)
		{
			const int32* First = FirstIndex.Find(Edge);
			Index = First ? *First : INDEX_NONE;
		}
		return Edges.IsValidIndex(Index) && Edges[Index] == Edge ? StartCm[Index] + AlongCm : -1.f;
	}
};

// 106.3: the nodes where more than one road meets — the mouths where something laid on the asphalt edge would
// lie on the tarmac of the crossing road. Neighbours, not edges: a directed pair of edges (both ways, 104.7) and a
// lap corner have one or two neighbours, a T-junction has three
inline TArray<FVector> WLJunctionSpots(const FWLRoadNetwork& Network)
{
	TArray<FVector> Spots;
	for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
	{
		TArray<int32> Neighbours;
		for (const FWLRoadEdge& Edge : Network.Edges)
		{
			const int32 Other = Edge.From == Node ? Edge.To : Edge.To == Node ? Edge.From : INDEX_NONE;
			if (Other != INDEX_NONE && !Neighbours.Contains(Other))
			{
				Neighbours.Add(Other);
			}
		}
		if (Neighbours.Num() > 2)
		{
			Spots.Add(Network.Nodes[Node]);
		}
	}
	return Spots;
}

// Crossing of two roads in top view: intersection point of two segments, T and U are the positions
// on the two segments (0..1). Parallel or outside -> false. Without height: roads cross each other
// even if their splines are a few centimeters apart.
inline bool WLSegmentsCross(const FVector2D& A0, const FVector2D& A1, const FVector2D& B0, const FVector2D& B1,
	float& OutT, float& OutU)
{
	const FVector2D R = A1 - A0;
	const FVector2D S = B1 - B0;
	const float Denom = R.X * S.Y - R.Y * S.X;
	if (FMath::Abs(Denom) < 1e-3f)
	{
		return false;
	}
	const FVector2D Delta = B0 - A0;
	OutT = (Delta.X * S.Y - Delta.Y * S.X) / Denom;
	OutU = (Delta.X * R.Y - Delta.Y * R.X) / Denom;
	return OutT >= 0.f && OutT <= 1.f && OutU >= 0.f && OutU <= 1.f;
}

// Junction area of two roads in top view: farthest corner of the overlap along road A (cm) and the
// side on which road B lies (+1 right of A, -1 left). HalfCm is half the road width, MaxEdgeCm the
// upper bound for shallow angles. Tangents are directions, a backwards-running spline does not matter.
inline float WLJunctionEdge(const FVector2D& TA, const FVector2D& TB, float HalfCm, float MaxEdgeCm, float& OutSign)
{
	// Flip a backwards-running tangent first: otherwise the parallelogram silently mirrors at the axis of A
	const FVector2D B = FVector2D::DotProduct(TA, TB) < 0.f ? -TB : TB;
	const float Cross = TA.X * B.Y - TA.Y * B.X;
	const float Sin = FMath::Max(FMath::Abs(Cross), 0.2f);
	const float Cos = FMath::Clamp(FVector2D::DotProduct(TA, B), 0.f, 1.f);
	OutSign = Cross >= 0.f ? 1.f : -1.f;
	return FMath::Min(HalfCm * (1.f + Cos) / Sin, MaxEdgeCm);
}

// The four corners of the junction area in the axis system of road A (x along, y across, both cm): road A itself
// lies at y = ±HalfCm, the farthest corner of A at x = ±EdgeCm, the obtuse ones across at ±Half²/Edge. Sign is the
// sign of the cross product of the two directions of travel; it decides on which side of A road B lies.
inline void WLJunctionCorners(float HalfCm, float EdgeCm, float Sign, FVector2D (&OutCorners)[4])
{
	const float Short = HalfCm * HalfCm / FMath::Max(EdgeCm, 1.f);
	OutCorners[0] = FVector2D(-Short, HalfCm * Sign);
	OutCorners[1] = FVector2D(EdgeCm, HalfCm * Sign);
	OutCorners[2] = FVector2D(Short, -HalfCm * Sign);
	OutCorners[3] = FVector2D(-EdgeCm, -HalfCm * Sign);
}

// 113.1: how far from the road's middle (cm) the centre of a road decal may lie so that the whole patch stays inside
// the white edge line, whose inner edge runs 0.56 m inside the asphalt edge (AWLRoad::Build). SizeCm holds the half
// extents across and along the road at YawRad 0, BendCm how far the road swings to a side over the patch's length
inline float WLDecalRoomCm(float RoadWidthM, const FVector2D& SizeCm, float YawRad, float BendCm)
{
	const float Across = SizeCm.X * FMath::Abs(FMath::Cos(YawRad)) + SizeCm.Y * FMath::Abs(FMath::Sin(YawRad));
	return FMath::Max(0.f, RoadWidthM * 50.f - 60.f - Across - FMath::Abs(BendCm));
}

// Ring side path (lollipop) between two points of the lap, all in cm: a connector out to a ring elsewhere, once
// around the ring and a connector back onto the lap. The near edge of the ring lies BulgeM behind the chord,
// so the ring never touches the lap; the lap's start and end stay the first and last point of the line.
// Both connectors meet the ring at the point nearest to the chord: one stem, and the ring is ridden all the way round.
inline TArray<FVector2D> WLLoopBranchLine(const FVector2D& A, const FVector2D& B, float BulgeM, float RadiusM, float SpacingCm)
{
	TArray<FVector2D> Line;
	const FVector2D Mid = (A + B) * 0.5f;
	// Outward of the lap centre; a chord right through the centre has no direction there, take the normal of AB
	FVector2D Out = Mid.GetSafeNormal();
	if (Out.IsNearlyZero())
	{
		Out = FVector2D(-(B - A).Y, (B - A).X).GetSafeNormal();
	}
	if (Out.IsNearlyZero())
	{
		Out = FVector2D(0.f, 1.f); // degenerate input (A == B at the origin): any direction will do
	}
	const float RadiusCm = FMath::Max(RadiusM, 1.f) * 100.f;
	// A negative bulge puts the ring on the other side of the chord (coast: into the land, not into the sea)
	const FVector2D Centre = Mid + Out * (BulgeM < 0.f ? -1.f : 1.f) * (FMath::Abs(BulgeM) * 100.f + RadiusCm);
	const FVector2D Gate = Centre + (Mid - Centre).GetSafeNormal() * RadiusCm;
	const float GateAngle = FMath::Atan2(Gate.Y - Centre.Y, Gate.X - Centre.X);
	auto RingPoint = [&Centre, RadiusCm](float Angle)
	{
		return Centre + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RadiusCm;
	};
	// Connector as a flat Bézier with the control point halfway: a link road, not a bend
	const float Spacing = FMath::Max(SpacingCm, 100.f);
	auto Connector = [&Line, Spacing](const FVector2D& From, const FVector2D& To, bool bIncludeStart)
	{
		const FVector2D Half = (From + To) * 0.5f;
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(FVector2D::Distance(From, To) / Spacing), 4, 256);
		for (int32 i = bIncludeStart ? 0 : 1; i <= Steps; ++i)
		{
			const float T = float(i) / Steps;
			Line.Add(From * FMath::Square(1.f - T) + Half * (2.f * (1.f - T) * T) + To * FMath::Square(T));
		}
	};
	Connector(A, Gate, true);
	// ponytail: at most 512 points per ring; a very large ring gets coarser than Spacing, the terrain there is smooth anyway
	const int32 RingSteps = FMath::Clamp(FMath::CeilToInt(UE_TWO_PI * RadiusCm / Spacing), 8, 512);
	for (int32 i = 1; i <= RingSteps; ++i)
	{
		Line.Add(RingPoint(GateAngle + UE_TWO_PI * i / RingSteps));
	}
	Connector(Gate, B, false);
	return Line;
}

// Marks and laps on a lap position (86.4: here instead of WLRoad.h, so AWLBike can hold the lap gate and the
// segment clocks by value)
// Mark on the lap crossed between two frames? Positions in cm, negative = not on the lap
inline bool WLCrossedLapMark(float PrevCm, float NowCm, float MarkCm, float LapLengthCm)
{
	if (PrevCm < 0.f || NowCm < 0.f || LapLengthCm <= 0.f)
	{
		return false;
	}
	// Lap wrap: the mark lies behind the old or ahead of the new position
	return NowCm < PrevCm ? (MarkCm > PrevCm || MarkCm <= NowCm) : (PrevCm < MarkCm && MarkCm <= NowCm);
}

// 84.1 Lap position as seen from a start point: the chosen place reads 0, the seam moves onto it (the lap
// still wraps once per lap, but there), so the clock and the badge start where the rider started. Positions in cm
inline float WLLapPositionFromStart(float LapCm, float StartCm, float LapLengthCm)
{
	if (LapCm < 0.f || StartCm <= 0.f || LapLengthCm <= 0.f)
	{
		return LapCm;
	}
	const float Shifted = FMath::Fmod(LapCm - StartCm, LapLengthCm);
	return Shifted < 0.f ? Shifted + LapLengthCm : Shifted;
}

// 86.4: a lap at the gate needs most of a lap of road ridden forward since the lap began (course metres, signed:
// riding back counts against it), so circling on the gate or rocking across it makes no lap. Positions in cm
inline bool WLLapRidden(float CourseCm, float LapFromCourseCm, float LapLengthCm)
{
	return LapLengthCm > 0.f && CourseCm - LapFromCourseCm >= 0.9f * LapLengthCm;
}

// 86.4: the start gate of a lap route as AWLBike::TickBadges sees it, frame by frame. It keeps where the lap counts
// from in course cm (signed, AWLBike::CourseM): the last counted gate or, placed mid-lap, the gate behind the rider.
// A side path (Cm < 0) keeps it, the course grows on along the detour: riding off, turning and coming back behind
// the gate makes no lap. A bike facing back passes PrevCm = -1, its crossings do not count. Positions in cm
struct FWLLapGate
{
	TOptional<float> FromCourseCm;

	// True when this frame's crossing is a lap. The same for an automatic rider: steering can be switched off
	// mid-lap, behind the gate. A jump (-wlstartkm, a respawn, a new route) resets the gate (ResetSegments), which
	// then anchors at the gate behind the rider, so the jump costs no lap
	bool Tick(float PrevCm, float Cm, float LapLengthCm, float CourseCm)
	{
		if (Cm < 0.f)
		{
			return false;
		}
		if (!FromCourseCm.IsSet())
		{
			FromCourseCm = CourseCm - Cm;
		}
		if (!WLCrossedLapMark(PrevCm, Cm, 0.f, LapLengthCm) || !WLLapRidden(CourseCm, *FromCourseCm, LapLengthCm))
		{
			return false;
		}
		FromCourseCm = CourseCm;
		return true;
	}
};

// One segment's clock, frame by frame, positions in cm on the lap (negative = off it): it starts at its start mark
// crossed forward (a lap segment also on entering the lap at the gate), is void off the lap and finishes at its
// end mark. 86.4: a bike facing back calls Void() and passes PrevCm = -1 from then on, so a segment counts only
// ridden forward from its start to its end in one go; circling on a mark can start one, never finish it
struct FWLSegmentClock
{
	float Elapsed = 0.f;
	bool bRunning = false;

	void Void() { bRunning = false; }
	// True at the finish; Elapsed holds the time then
	bool Tick(float PrevCm, float Cm, float StartCm, float EndCm, bool bLap, float LapLengthCm, float DeltaSeconds)
	{
		if (!bRunning)
		{
			// The lap starts at the start gate even if it wasn't crossed there (not after a jump into the middle of the lap)
			if ((bLap && PrevCm < 0.f && Cm >= 0.f && Cm < 500.f) || WLCrossedLapMark(PrevCm, Cm, StartCm, LapLengthCm))
			{
				Elapsed = 0.f;
				bRunning = true;
			}
			return false;
		}
		if (Cm < 0.f)
		{
			bRunning = false; // off the lap: the time is discarded
			return false;
		}
		Elapsed += DeltaSeconds;
		// ponytail: marks below 1 s of ride time don't exist; shorter segments would need a lap check
		return Elapsed > 1.f && WLCrossedLapMark(PrevCm, Cm, EndCm, LapLengthCm);
	}
};

// 86.4: where the elevation profile samples the course, OffsetCm on in riding order (negative riding back). A lap
// wraps at its end to its start, not back through the lead-in, and backwards at its start to its end; the lead-in
// ridden back stops at its start, a point-to-point course at both ends. Positions in cm, LapCm > 0
inline float WLProfileSampleCm(float CourseCm, float OffsetCm, float LeadCm, float LapCm, bool bClosed)
{
	const float D = CourseCm + OffsetCm;
	if (!bClosed)
	{
		return FMath::Clamp(D, 0.f, LeadCm + LapCm);
	}
	if (D >= LeadCm || CourseCm >= LeadCm)
	{
		return LeadCm + FMath::Fmod(FMath::Fmod(D - LeadCm, LapCm) + LapCm, LapCm);
	}
	return FMath::Max(D, 0.f);
}

// Count a completed lap; true once the route (all laps) is complete
inline bool WLCountedLap(int32 Laps, int32& Done)
{
	Done = FMath::Min(Done + 1, FMath::Max(Laps, 1));
	return Done >= FMath::Max(Laps, 1);
}

// PLAN 104.3: the island coast is one road network read from Scripts/coast_network.json (Scripts/coast_plan.py
// writes it): roads between named nodes, each with its own point list, routes as edge sequences with a direction.
struct FWLNetworkEdgeDef
{
	FString Id;
	FString Name;
	int32 Stage = 1;
	FString Bridge;      // "", "beam", "suspension", "deck", "causeway"
	FString Surface;     // 105.10: "" or "asphalt", or "sand" (the tracks of the sand island)
	// 104.29: the stretches a bridge edge really spans water ([from, to] in metres along the edge); the rest
	// of the edge is road on the islands
	TArray<FVector2D> Water;
	FString FromNode;    // node ids of the first and last point
	FString ToNode;
	float LengthM = 0.f;
	float ClimbM = 0.f;
	TArray<FVector> Points; // local space, cm
};

struct FWLNetworkRouteEdge
{
	FString Id;
	bool bReverse = false;
};

struct FWLNetworkRouteDef
{
	FString Id;
	FString Name;
	FString Kind;        // "loop" or "open" (point to point)
	FString StartNode;
	FString EndNode;
	int32 Revision = 0;  // 125.1: raised when the roads changed, best times then start anew
	TArray<FWLNetworkRouteEdge> Edges;
};

struct FWLNetworkLandDef
{
	FString Name;
	TArray<FVector2D> Points; // closed outline, metres
	bool bSand = false;       // 105.10: the whole island is sand (ground layer "Sand", palms only)
};

// 105.10: whether a location (cm) lies on a sand island — even-odd test over the outlines marked sand
inline bool WLSandGroundAt(const TArray<FWLNetworkLandDef>& Land, const FVector2D& LocationCm)
{
	const FVector2D P = LocationCm / 100.f;
	for (const FWLNetworkLandDef& Def : Land)
	{
		if (!Def.bSand)
		{
			continue;
		}
		bool bIn = false;
		for (int32 i = 0, j = Def.Points.Num() - 1; i < Def.Points.Num(); j = i++)
		{
			const FVector2D& A = Def.Points[i];
			const FVector2D& B = Def.Points[j];
			if ((A.Y > P.Y) != (B.Y > P.Y) && P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X)
			{
				bIn = !bIn;
			}
		}
		if (bIn)
		{
			return true;
		}
	}
	return false;
}

// 125.1: what the sand islands cover, in cm: rejects the other 99 % of the ground before the outlines are walked
inline FBox2D WLSandBounds(const TArray<FWLNetworkLandDef>& Land)
{
	FBox2D Bounds(ForceInit);
	for (const FWLNetworkLandDef& Def : Land)
	{
		for (const FVector2D& Point : Def.Points)
		{
			if (Def.bSand)
			{
				Bounds += Point * 100.f;
			}
		}
	}
	return Bounds;
}

struct FWLNetworkIsletDef
{
	FVector2D Centre = FVector2D::ZeroVector; // metres
	float Rx = 0.f;
	float Ry = 0.f;
};

struct FWLNetworkBeachDef
{
	FString Name;
	FString Kind; // "sand", "shingle", "lava", "cliff"
	FString Style; // 125.1: "" = lidos, "surf" = board racks instead of parasols
	TArray<FVector2D> Points; // along the shore, metres
};

// 104.17: the hill field the coast data designs the roads from (Scripts/coast_plan.py): a land base, hills
// whose tallest wins, and flattened places. The ground has to follow it, otherwise a road on 900 m stands
// on a 900 m wall.
struct FWLNetworkHillDef
{
	FVector2D Centre = FVector2D::ZeroVector; // metres
	float PeakM = 0.f;
	float SigmaM = 0.f;
};

struct FWLNetworkFlatDef
{
	FVector2D Centre = FVector2D::ZeroVector; // metres
	float HeightM = 0.f;
	float RadiusM = 0.f;
};

// 104.25: how much of a cliff this coast is — 1 near a "cliff" shore section, 0 near a beach, blended over
// 240 m so the land does not step 55 m at a section boundary. Mirrors cliff_weight() in Scripts/coast_plan.py,
// which designs the road heights with the same rule; the plateau ends 600 to 1200 m inland and leaves the hills.
// 105.1: it also ends 600 to 1200 m from the nearest cliff section — a shore far from every section is a
// beach, not the cliff that happens to be nearer than the next sand section
// 106.17: the weight from the distances to the nearest cliff and the nearest non-cliff section, so a caller
// that already has them (AWLRoad::ShoreAt, from the shore segment grid) does not walk the sections again
inline float WLCliffSectionFromDistances(float Cliff, float Beach, float InlandCm)
{
	if (Cliff >= TNumericLimits<float>::Max())
	{
		return 0.f;
	}
	const float W = Beach >= TNumericLimits<float>::Max() ? 1.f
		: FMath::Clamp(0.5f + (Beach - Cliff) / 24000.f, 0.f, 1.f);
	if (W <= 0.f)
	{
		return 0.f;
	}
	const float Reach = FMath::Clamp(1.f - FMath::Max(0.f, Cliff - 60000.f) / 60000.f, 0.f, 1.f);
	return W * Reach * FMath::Clamp(1.f - FMath::Max(0.f, InlandCm - 60000.f) / 60000.f, 0.f, 1.f);
}

inline float WLCliffSectionWeight(const TArray<FWLNetworkBeachDef>& Beaches, const FVector2D& LocationCm,
	float InlandCm)
{
	float Cliff = TNumericLimits<float>::Max();
	float Beach = TNumericLimits<float>::Max();
	for (const FWLNetworkBeachDef& Section : Beaches)
	{
		const bool bCliff = Section.Kind == TEXT("cliff");
		for (int32 i = 0; i + 1 < Section.Points.Num(); ++i)
		{
			const FVector2D A = Section.Points[i] * 100.f;
			const FVector2D B = Section.Points[i + 1] * 100.f;
			const FVector2D AB = B - A;
			const float Raw = FVector2D::DotProduct(LocationCm - A, AB) / FMath::Max(AB.SizeSquared(), 1.f);
			const float D = static_cast<float>(FVector2D::Distance(LocationCm, A + AB * FMath::Clamp(Raw, 0.f, 1.f)));
			if (bCliff)
			{
				Cliff = FMath::Min(Cliff, D);
			}
			else
			{
				Beach = FMath::Min(Beach, D);
			}
		}
	}
	return WLCliffSectionFromDistances(Cliff, Beach, InlandCm);
}

// The ground height of the network design at a location, in cm: land base plus the tallest hill (fading
// towards the shore over the first 50 to 550 m inland), the cliff coast lift (104.25, before the flats so a
// harbour stays level), then the flat places. The sea side is the caller's business — AWLRoad::TerrainHeight
// clamps it with the beach and cliff profile.
inline float WLNetworkGroundCm(const TArray<FWLNetworkHillDef>& Hills, const TArray<FWLNetworkFlatDef>& Flats,
	float BaseM, const FVector2D& LocationCm, float InlandCm, float CliffLiftCm = 0.f, float Cliffness = 0.f,
	float CliffFadeCm = 4000.f)
{
	float Fade = FMath::Clamp((InlandCm * 0.01f - 50.f) / 500.f, 0.f, 1.f);
	Fade = Fade * Fade * (3.f - 2.f * Fade);
	float Crest = 0.f;
	for (const FWLNetworkHillDef& Hill : Hills)
	{
		if (Hill.SigmaM <= 0.f)
		{
			continue;
		}
		const float D2 = FVector2D::DistSquared(LocationCm, Hill.Centre * 100.f) * 1e-4f; // cm² -> m²
		const float Sigma2 = FMath::Square(Hill.SigmaM);
		Crest = FMath::Max(Crest, Hill.PeakM * FMath::Exp(-D2 / (2.f * Sigma2)));
	}
	float Z = (BaseM + Crest * Fade) * 100.f;
	// 104.25: the cliff coast rises from the waterline to full height within CliffFadeCm and stays there; the
	// flats after it keep a harbour or a village level even where its bay is a cliff
	Z += CliffLiftCm * Cliffness * FMath::SmoothStep(0.f, CliffFadeCm, InlandCm);
	for (const FWLNetworkFlatDef& Flat : Flats)
	{
		if (Flat.RadiusM <= 0.f)
		{
			continue;
		}
		float W = 1.f - FVector2D::Distance(LocationCm, Flat.Centre * 100.f) * 0.01f / Flat.RadiusM;
		W = FMath::Clamp(W, 0.f, 1.f);
		Z += (Flat.HeightM * 100.f - Z) * (W * W * (3.f - 2.f * W));
	}
	return Z;
}

// 105.2: the shore profile of a network coast, in cm above the sea: the beach rises at 2 % over BeachCm, then
// the land climbs at 35 % (a cliff at 150 %); out to sea the bed falls at 1.2 % over the first 300 m, so a sandy
// shallows of 1 to 4 m lies in front of every beach, then at 5 % (a cliff at 100 %) to at most 30 m.
// LandCm is the signed distance to the shoreline, > 0 inland; Cliff 0 is a beach, 1 a cliff.
inline float WLShoreProfileCm(float LandCm, float BeachCm, float Cliff)
{
	constexpr float ShallowsCm = 30000.f;
	const float Inland = FMath::Max(LandCm, 0.f);
	const float Sea = FMath::Max(-LandCm, 0.f);
	const float Rise = FMath::Min(Inland, BeachCm) * 0.02f
		+ FMath::Max(Inland - BeachCm, 0.f) * FMath::Lerp(0.35f, 1.5f, Cliff);
	const float Shallow = FMath::Lerp(0.012f, 1.f, Cliff);
	const float Depth = FMath::Min(Sea, ShallowsCm) * Shallow
		+ FMath::Max(Sea - ShallowsCm, 0.f) * FMath::Lerp(0.05f, 1.f, Cliff);
	return Rise - FMath::Min(Depth, 3000.f);
}

// 104.14b: the kind weights BakeLandscape writes into the "Shingle"/"Lava" landscape layers. Full coverage
// within FullCm of the section, fading to 0 at FadeCm; past the section ends the kind fades over EndCm, as
// the beach width does in AWLRoad::ShoreAt.
struct FWLBeachWeights
{
	float Shingle = 0.f;
	float Lava = 0.f;
};

inline FWLBeachWeights WLBeachWeightsAt(const TArray<FWLNetworkBeachDef>& Beaches, const FVector2D& LocationCm)
{
	constexpr float FullCm = 2000.f;
	constexpr float FadeCm = 15000.f;
	constexpr float EndCm = 3000.f;
	FWLBeachWeights Out;
	for (const FWLNetworkBeachDef& Beach : Beaches)
	{
		float* Weight = Beach.Kind == TEXT("shingle") ? &Out.Shingle : (Beach.Kind == TEXT("lava") ? &Out.Lava : nullptr);
		if (!Weight)
		{
			continue;
		}
		for (int32 i = 0; i + 1 < Beach.Points.Num(); ++i)
		{
			const FVector2D A = Beach.Points[i] * 100.f;
			const FVector2D B = Beach.Points[i + 1] * 100.f;
			const FVector2D AB = B - A;
			const float Length = FMath::Max(AB.Size(), 1.f);
			const float Raw = FVector2D::DotProduct(LocationCm - A, AB) / (Length * Length);
			const float Dist = FVector2D::Distance(LocationCm, A + AB * FMath::Clamp(Raw, 0.f, 1.f));
			const float Band = FMath::Clamp(1.f - (Dist - FullCm) / (FadeCm - FullCm), 0.f, 1.f);
			const float Beyond = FMath::Max(FMath::Max(-Raw, Raw - 1.f), 0.f) * Length;
			const float Ends = FMath::Clamp(1.f - Beyond / EndCm, 0.f, 1.f);
			*Weight = FMath::Max(*Weight, Band * Ends);
		}
	}
	return Out;
}

// 105.7: the beach life of one shore section — a lido every SpacingCm along a sand beach (every second one on
// shingle, parasols and loungers only): two rows of six parasols with a lounger either side, and on sand a
// lifeguard tower, a volleyball net and a beach hut. 125.1: no two lidos alike: a third of the stations stays empty, the
// others have 1 to 3 rows of 4 to 8 parasols with gaps, their tower, net and hut change places. A beach of the style "surf"
// has a rack of boards, a hut and driftwood instead. The props are placed from the waterline inland: LandCm
// is AWLRoad::LandDistanceCm (positive inland, negative at sea). Lava and cliff sections stay empty.
enum class EWLBeachProp : uint8 { Parasol, Lounger, Hut, Tower, Volley, Rack, Board, Driftwood, Num };
struct FWLBeachProp
{
	EWLBeachProp Kind = EWLBeachProp::Parasol;
	FVector2D LocationCm = FVector2D::ZeroVector;
	FVector2D SeaDir = FVector2D(1.f, 0.f); // unit, towards the water
	int32 Cluster = 0;                      // the lido it belongs to: picks its canopy colour
	float Turn = 0.f;                       // 125.1: degrees away from the sea (boards on the sand, driftwood)
	int32 Colour = 0;                       // 125.1: of a board, 0..3 as the canopies
};

inline void WLBeachProps(const FWLNetworkBeachDef& Beach, TFunctionRef<float(const FVector2D&)> LandCm,
	TArray<FWLBeachProp>& Out, int32& Cluster, float SpacingCm = 30000.f)
{
	const bool bSand = Beach.Kind == TEXT("sand");
	if (!bSand && Beach.Kind != TEXT("shingle"))
	{
		return;
	}
	const float Spacing = bSand ? SpacingCm : 2.f * SpacingCm;
	constexpr float EndsCm = 10000.f; // 100 m clear of the section ends, where the sand fades out
	float Total = 0.f;
	for (int32 i = 0; i + 1 < Beach.Points.Num(); ++i)
	{
		Total += FVector2D::Distance(Beach.Points[i], Beach.Points[i + 1]) * 100.f;
	}
	float Arc = 0.f;
	float Next = EndsCm;
	for (int32 i = 0; i + 1 < Beach.Points.Num(); ++i)
	{
		const FVector2D A = Beach.Points[i] * 100.f;
		const FVector2D B = Beach.Points[i + 1] * 100.f;
		const float Len = FVector2D::Distance(A, B);
		const FVector2D T = (B - A) / FMath::Max(Len, 1.f);
		for (; Next <= Arc + Len && Next <= Total - EndsCm; Next += Spacing, ++Cluster)
		{
			const FVector2D P = A + T * (Next - Arc);
			if (FMath::Abs(LandCm(P)) > 20000.f)
			{
				continue; // off the land field (-1e6) or far from the shore: no waterline to measure from
			}
			FVector2D N(-T.Y, T.X);
			if (LandCm(P + N * 2000.f) > LandCm(P - N * 2000.f))
			{
				N = -N; // N points to the sea
			}
			// The waterline: two steps along the signed distance settle a curved shore
			FVector2D W = P + N * LandCm(P);
			W += N * LandCm(W);
			auto Add = [&](EWLBeachProp Kind, float Along, float Inland)
			{
				Out.Add({ Kind, W + T * Along - N * Inland, N, Cluster });
			};
			// Its own stream per lido, from the number of the lido alone: the same beach every time
			FRandomStream Rng(Cluster * 7919 + 125);
			auto Pick = [&Rng](int32 From, int32 To) { return Rng.RandRange(From, To); };
			if (Beach.Style == TEXT("surf"))
			{
				const float Flip = Pick(0, 1) ? 1.f : -1.f;
				Add(EWLBeachProp::Rack, 0.f, 1900.f);
				const int32 Boards = Pick(5, 7);
				for (int32 k = 0; k < Boards; ++k)
				{
					Add(EWLBeachProp::Board, (k - 3.f) * 55.f, 1900.f);
					Out.Last().Colour = Pick(0, 3);
				}
				Add(EWLBeachProp::Hut, Flip * 900.f, 2500.f);
				for (const float Along : { -Flip * 420.f, -Flip * 640.f })
				{
					Add(EWLBeachProp::Board, Along, 1100.f);
					Out.Last().Turn = 90.f + static_cast<float>(Pick(-35, 35)); // lying: any turn but 0
					Out.Last().Colour = Pick(0, 3);
				}
				Add(EWLBeachProp::Driftwood, -Flip * static_cast<float>(Pick(1400, 2600)), static_cast<float>(Pick(700, 2200)));
				Out.Last().Turn = static_cast<float>(Pick(20, 160));
				continue;
			}
			if (Pick(0, 2) == 0)
			{
				continue; // an empty stretch of sand
			}
			const int32 Rows = Pick(1, 3), Columns = Pick(4, 8);
			const float Step = static_cast<float>(Pick(340, 420));
			const float Half = 0.5f * (Columns - 1) * Step;
			for (int32 Row = 0; Row < Rows; ++Row)
			{
				for (int32 k = 0; k < Columns; ++k)
				{
					if (Pick(0, 7) == 0)
					{
						continue;
					}
					const float Along = k * Step - Half + (Row % 2) * Step * 0.5f;
					const float Inland = 1200.f + Row * 700.f;
					Add(EWLBeachProp::Parasol, Along, Inland);
					Add(EWLBeachProp::Lounger, Along - 110.f, Inland);
					Add(EWLBeachProp::Lounger, Along + 110.f, Inland);
				}
			}
			if (bSand)
			{
				const float Flip = Pick(0, 1) ? 1.f : -1.f, Far = Pick(0, 1) ? 1.f : -1.f;
				Add(EWLBeachProp::Tower, Flip * (Half + 750.f), 800.f);
				Add(EWLBeachProp::Hut, -Flip * (Half + 1000.f), 2600.f);
				Add(EWLBeachProp::Volley, Far * (Half + 2500.f), 1700.f);
			}
		}
		Arc += Len;
	}
}

struct FWLNetworkSegmentDef
{
	FString Name;
	FString Edge;      // data edge id the mark lies on
	float FromM = 0.f; // metres along that edge
	float ToM = 0.f;
	FString Kind;      // "sprint" or "climb"
	int32 Revision = 0; // 125.1: as FWLSegmentDef::Revision
};

struct FWLNetworkPlaceDef
{
	FString Name;
	FString Kind;        // town, village, harbour, lighthouse, cape, pass, summit
	FString Node;
	FVector Location = FVector::ZeroVector; // cm
};

struct FWLNetworkData
{
	TArray<FWLNetworkEdgeDef> Edges;
	TArray<FWLNetworkRouteDef> Routes;
	TArray<FWLNetworkPlaceDef> Places;
	TArray<FWLNetworkSegmentDef> Segments;
	TArray<FWLNetworkLandDef> Land;
	TArray<FWLNetworkIsletDef> Islets;
	TArray<FWLNetworkBeachDef> Beaches;
	TArray<FWLNetworkHillDef> Hills;
	TArray<FWLNetworkFlatDef> Flats;
	float BaseM = 10.f;
	// 104.25: how high the cliff coast stands above the sea and how far inland it reaches full height
	float CliffLiftM = 0.f;
	float CliffFadeM = 40.f;
	// 125.2: the grid of the salt pans: its middle (metres) and the direction of its rows; absent = no pans
	bool bSaltPans = false;
	FVector2D SaltPans = FVector2D::ZeroVector;
	float SaltPansYaw = 0.f;
	TMap<FString, FVector> Nodes; // node id -> location, cm
	float StepM = 4.f;

	const FWLNetworkEdgeDef* EdgeById(const FString& Id) const
	{
		return Edges.FindByPredicate([&Id](const FWLNetworkEdgeDef& Edge) { return Edge.Id == Id; });
	}
};

// 127.1: a thing standing on the road's slope (parked car, bench), along the road or turned round to face it: turned
// round, the climb of the road is a descent
inline FRotator WLParkedRotation(const FRotator& Along, bool bTurned)
{
	return FRotator(bTurned ? -Along.Pitch : Along.Pitch, Along.Yaw + (bTurned ? 180.f : 0.f), 0.f);
}

// 127.1: how far a straight road piece from Start to End lies off the line it follows at most, probed at least every 2 m (cm).
// The slope at the two ends does not tell: a bridge ramp that drops 2 m between two level ends looked flat to them
template <typename FHeightAt>
float WLChordSagCm(FHeightAt HeightAt, float Start, float End)
{
	const int32 Steps = FMath::Max(4, FMath::CeilToInt((End - Start) / 200.f)); // 4: a short piece can bend both ways
	const float Z0 = HeightAt(Start), Z1 = HeightAt(End);
	float Sag = 0.f;
	for (int32 i = 1; i < Steps; ++i)
	{
		const float U = static_cast<float>(i) / Steps;
		Sag = FMath::Max(Sag, FMath::Abs(HeightAt(FMath::Lerp(Start, End, U)) - FMath::Lerp(Z0, Z1, U)));
	}
	return Sag;
}

// 125.1: height of a suspension cable over the deck, U 0..1 from one tower top to the next: a parabola with its lowest
// point in the middle. The half from 0.5 to 1 is the side cable from its anchor up to a tower
inline float WLCableZ(float U, float TopCm, float SagCm)
{
	return SagCm + (TopCm - SagCm) * FMath::Square(2.f * U - 1.f);
}

inline bool WLIsTown(const FWLNetworkPlaceDef& Place)
{
	return Place.Kind == TEXT("town") || Place.Kind == TEXT("village") || Place.Kind == TEXT("harbour");
}

// 125.1: the name boards of the towns: on every edge that starts or ends at a town, 330 m before it (just outside its
// house rows), none over the water of a bridge
struct FWLPlaceBoard
{
	int32 Edge = 0;
	int32 Place = 0;
	float AlongM = 0.f;
	bool bTownAtStart = false; // the town lies towards the start of the edge: its visitors ride the edge backwards
};

inline TArray<FWLPlaceBoard> WLPlaceBoards(const TArray<FWLNetworkEdgeDef>& Edges, const TArray<FWLNetworkPlaceDef>& Places)
{
	constexpr float ReachCm = 40000.f;
	TArray<FWLPlaceBoard> Out;
	for (int32 p = 0; p < Places.Num(); ++p)
	{
		for (int32 e = 0; WLIsTown(Places[p]) && e < Edges.Num(); ++e)
		{
			const FWLNetworkEdgeDef& Edge = Edges[e];
			for (const bool bStart : { true, false })
			{
				const float Before = FMath::Min(330.f, Edge.LengthM * 0.4f);
				const float At = bStart ? Before : Edge.LengthM - Before;
				if (Edge.Points.Num() > 1
					&& FVector2D::Distance(FVector2D(bStart ? Edge.Points[0] : Edge.Points.Last()), FVector2D(Places[p].Location)) < ReachCm
					&& !Edge.Water.ContainsByPredicate([At](const FVector2D& Run) { return At > Run.X - 10.f && At < Run.Y + 10.f; })
					&& !Out.ContainsByPredicate([&](const FWLPlaceBoard& B) { return B.Edge == e && FMath::Abs(B.AlongM - At) < 50.f; }))
				{
					Out.Add({ e, p, At, bStart });
				}
			}
		}
	}
	return Out;
}

// 125.1: where a signpost says an arm of a junction leads: the place at its far end, otherwise the nearest one on the roads
// beyond it (never back over the arm itself). Empty without any place
inline FString WLArmDestination(const TArray<FWLNetworkEdgeDef>& Edges, const TArray<FWLNetworkPlaceDef>& Places, int32 Arm, const FString& FromNode)
{
	TMap<FString, float> Way;
	Way.Add(Edges[Arm].FromNode == FromNode ? Edges[Arm].ToNode : Edges[Arm].FromNode, 0.f);
	bool bMoved = true;
	for (int32 Round = 0; bMoved && Round < Edges.Num(); ++Round)
	{
		bMoved = false;
		for (int32 e = 0; e < Edges.Num(); ++e)
		{
			for (const bool bForward : { true, false })
			{
				const float* Before = e == Arm ? nullptr : Way.Find(bForward ? Edges[e].FromNode : Edges[e].ToNode);
				if (!Before)
				{
					continue;
				}
				const float Total = *Before + Edges[e].LengthM; // read before the map can grow
				const FString& Next = bForward ? Edges[e].ToNode : Edges[e].FromNode;
				const float* Known = Way.Find(Next);
				if (Next != FromNode && (!Known || Total < *Known - 0.1f))
				{
					Way.Add(Next, Total);
					bMoved = true;
				}
			}
		}
	}
	FString Name;
	float Best = TNumericLimits<float>::Max();
	for (const FWLNetworkPlaceDef& Place : Places)
	{
		const float* Total = Way.Find(Place.Node);
		if (Total && *Total < Best)
		{
			Best = *Total;
			Name = Place.Name;
		}
	}
	return Name;
}

// Reads the JSON that Scripts/coast_plan.py writes; false and a reason for anything it cannot use
inline bool ParseNetworkJson(const FString& Json, FWLNetworkData& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		Error = TEXT("not a JSON object");
		return false;
	}
	Out = FWLNetworkData();
	Root->TryGetNumberField(TEXT("step_m"), Out.StepM);

	const TArray<TSharedPtr<FJsonValue>>* JNodes = nullptr;
	if (!Root->TryGetArrayField(TEXT("nodes"), JNodes) || !JNodes)
	{
		Error = TEXT("no nodes");
		return false;
	}
	auto Number = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field) -> float
	{
		double Value = 0.0;
		Obj->TryGetNumberField(Field, Value);
		return static_cast<float>(Value);
	};
	for (const TSharedPtr<FJsonValue>& Value : *JNodes)
	{
		const TSharedPtr<FJsonObject> Node = Value->AsObject();
		if (!Node.IsValid())
		{
			continue;
		}
		FString Id;
		Node->TryGetStringField(TEXT("id"), Id);
		Out.Nodes.Add(Id, FVector(Number(Node, TEXT("x")), Number(Node, TEXT("y")), Number(Node, TEXT("z"))) * 100.f);
	}

	const TArray<TSharedPtr<FJsonValue>>* JEdges = nullptr;
	if (!Root->TryGetArrayField(TEXT("edges"), JEdges) || !JEdges)
	{
		Error = TEXT("no edges");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *JEdges)
	{
		const TSharedPtr<FJsonObject> JEdge = Value->AsObject();
		if (!JEdge.IsValid())
		{
			continue;
		}
		FWLNetworkEdgeDef Edge;
		JEdge->TryGetStringField(TEXT("id"), Edge.Id);
		JEdge->TryGetStringField(TEXT("name"), Edge.Name);
		JEdge->TryGetStringField(TEXT("bridge"), Edge.Bridge);
		JEdge->TryGetStringField(TEXT("surface"), Edge.Surface);
		// 104.29: the water runs of a bridge edge, in metres along it
		const TArray<TSharedPtr<FJsonValue>>* JWater = nullptr;
		if (JEdge->TryGetArrayField(TEXT("water"), JWater) && JWater)
		{
			for (const TSharedPtr<FJsonValue>& RunValue : *JWater)
			{
				const TArray<TSharedPtr<FJsonValue>>& Run = RunValue->AsArray();
				if (Run.Num() >= 2)
				{
					Edge.Water.Add(FVector2D(Run[0]->AsNumber(), Run[1]->AsNumber()));
				}
			}
		}
		JEdge->TryGetStringField(TEXT("from_node"), Edge.FromNode);
		JEdge->TryGetStringField(TEXT("to_node"), Edge.ToNode);
		int32 StageValue = 1;
		JEdge->TryGetNumberField(TEXT("stage"), StageValue);
		Edge.Stage = StageValue;
		Edge.LengthM = Number(JEdge, TEXT("length_m"));
		Edge.ClimbM = Number(JEdge, TEXT("climb_m"));
		const TArray<TSharedPtr<FJsonValue>>* JPoints = nullptr;
		if (JEdge->TryGetArrayField(TEXT("points"), JPoints) && JPoints)
		{
			for (const TSharedPtr<FJsonValue>& PointValue : *JPoints)
			{
				const TArray<TSharedPtr<FJsonValue>>& Point = PointValue->AsArray();
				if (Point.Num() < 3)
				{
					continue;
				}
				Edge.Points.Add(FVector(Point[0]->AsNumber(), Point[1]->AsNumber(), Point[2]->AsNumber()) * 100.f);
			}
		}
		if (!Out.Nodes.Contains(Edge.FromNode) || !Out.Nodes.Contains(Edge.ToNode))
		{
			Error = FString::Printf(TEXT("edge %s starts or ends on a node that is not there"), *Edge.Id);
			return false;
		}
		// A self loop would hit AddEdge's check() and stop the editor; a duplicate id would quietly ride the
		// wrong road, because the lookup takes the first match
		if (Edge.FromNode == Edge.ToNode)
		{
			Error = FString::Printf(TEXT("edge %s is a loop"), *Edge.Id);
			return false;
		}
		if (Out.EdgeById(Edge.Id))
		{
			Error = FString::Printf(TEXT("edge id %s appears twice"), *Edge.Id);
			return false;
		}
		if (Edge.Points.Num() < 2)
		{
			Error = FString::Printf(TEXT("edge %s has %d point(s)"), *Edge.Id, Edge.Points.Num());
			return false;
		}
		Out.Edges.Add(Edge);
	}

	const TArray<TSharedPtr<FJsonValue>>* JRoutes = nullptr;
	if (Root->TryGetArrayField(TEXT("routes"), JRoutes) && JRoutes)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JRoutes)
		{
			const TSharedPtr<FJsonObject> JRoute = Value->AsObject();
			if (!JRoute.IsValid())
			{
				continue;
			}
			FWLNetworkRouteDef Route;
			JRoute->TryGetStringField(TEXT("id"), Route.Id);
			JRoute->TryGetStringField(TEXT("name"), Route.Name);
			JRoute->TryGetStringField(TEXT("kind"), Route.Kind);
			JRoute->TryGetStringField(TEXT("start"), Route.StartNode);
			JRoute->TryGetStringField(TEXT("end"), Route.EndNode);
			JRoute->TryGetNumberField(TEXT("revision"), Route.Revision);
			const TArray<TSharedPtr<FJsonValue>>* JRouteEdges = nullptr;
			if (JRoute->TryGetArrayField(TEXT("edges"), JRouteEdges) && JRouteEdges)
			{
				for (const TSharedPtr<FJsonValue>& EdgeValue : *JRouteEdges)
				{
					const TSharedPtr<FJsonObject> JEdge = EdgeValue->AsObject();
					if (!JEdge.IsValid())
					{
						continue;
					}
					FWLNetworkRouteEdge RouteEdge;
					JEdge->TryGetStringField(TEXT("id"), RouteEdge.Id);
					JEdge->TryGetBoolField(TEXT("reverse"), RouteEdge.bReverse);
					if (!Out.EdgeById(RouteEdge.Id))
					{
						Error = FString::Printf(TEXT("route %s uses a missing edge %s"), *Route.Id, *RouteEdge.Id);
						return false;
					}
					Route.Edges.Add(RouteEdge);
				}
			}
			if (Route.Edges.IsEmpty())
			{
				continue;
			}
			Out.Routes.Add(Route);
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* JPlaces = nullptr;
	if (Root->TryGetArrayField(TEXT("places"), JPlaces) && JPlaces)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JPlaces)
		{
			const TSharedPtr<FJsonObject> JPlace = Value->AsObject();
			if (!JPlace.IsValid())
			{
				continue;
			}
			FWLNetworkPlaceDef Place;
			JPlace->TryGetStringField(TEXT("name"), Place.Name);
			JPlace->TryGetStringField(TEXT("kind"), Place.Kind);
			JPlace->TryGetStringField(TEXT("node"), Place.Node);
			Place.Location = FVector(Number(JPlace, TEXT("x")), Number(JPlace, TEXT("y")), 0.f) * 100.f;
			Out.Places.Add(Place);
		}
	}

	// Land outlines, islets and beach sections: what the terrain is shaped from in network mode
	const TArray<TSharedPtr<FJsonValue>>* JLand = nullptr;
	if (Root->TryGetArrayField(TEXT("land"), JLand) && JLand)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JLand)
		{
			const TSharedPtr<FJsonObject> JPoly = Value->AsObject();
			if (!JPoly.IsValid())
			{
				continue;
			}
			FWLNetworkLandDef Land;
			JPoly->TryGetStringField(TEXT("name"), Land.Name);
			JPoly->TryGetBoolField(TEXT("sand"), Land.bSand);
			const TArray<TSharedPtr<FJsonValue>>* JPoints = nullptr;
			if (JPoly->TryGetArrayField(TEXT("points"), JPoints) && JPoints)
			{
				for (const TSharedPtr<FJsonValue>& PointValue : *JPoints)
				{
					const TArray<TSharedPtr<FJsonValue>>& Point = PointValue->AsArray();
					if (Point.Num() >= 2)
					{
						Land.Points.Add(FVector2D(Point[0]->AsNumber(), Point[1]->AsNumber()));
					}
				}
			}
			if (Land.Points.Num() >= 3)
			{
				Out.Land.Add(Land);
			}
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* JIslets = nullptr;
	if (Root->TryGetArrayField(TEXT("islets"), JIslets) && JIslets)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JIslets)
		{
			const TSharedPtr<FJsonObject> JIslet = Value->AsObject();
			if (!JIslet.IsValid())
			{
				continue;
			}
			FWLNetworkIsletDef Islet;
			Islet.Centre = FVector2D(Number(JIslet, TEXT("x")), Number(JIslet, TEXT("y")));
			Islet.Rx = Number(JIslet, TEXT("rx"));
			Islet.Ry = Number(JIslet, TEXT("ry"));
			if (Islet.Rx > 0.f && Islet.Ry > 0.f)
			{
				Out.Islets.Add(Islet);
			}
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* JBeaches = nullptr;
	if (Root->TryGetArrayField(TEXT("beaches"), JBeaches) && JBeaches)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JBeaches)
		{
			const TSharedPtr<FJsonObject> JBeach = Value->AsObject();
			if (!JBeach.IsValid())
			{
				continue;
			}
			FWLNetworkBeachDef Beach;
			JBeach->TryGetStringField(TEXT("name"), Beach.Name);
			JBeach->TryGetStringField(TEXT("kind"), Beach.Kind);
			JBeach->TryGetStringField(TEXT("style"), Beach.Style);
			const TArray<TSharedPtr<FJsonValue>>* JPoints = nullptr;
			if (JBeach->TryGetArrayField(TEXT("points"), JPoints) && JPoints)
			{
				for (const TSharedPtr<FJsonValue>& PointValue : *JPoints)
				{
					const TArray<TSharedPtr<FJsonValue>>& Point = PointValue->AsArray();
					if (Point.Num() >= 2)
					{
						Beach.Points.Add(FVector2D(Point[0]->AsNumber(), Point[1]->AsNumber()));
					}
				}
			}
			if (Beach.Kind != TEXT("sand") && Beach.Kind != TEXT("shingle") && Beach.Kind != TEXT("lava")
				&& Beach.Kind != TEXT("cliff"))
			{
				Error = FString::Printf(TEXT("beach %s: kind %s is unknown"), *Beach.Name, *Beach.Kind);
				return false;
			}
			if (Beach.Points.Num() >= 2)
			{
				Out.Beaches.Add(Beach);
			}
		}
	}
	// 104.17: the hill field the roads were designed from (see WLNetworkGroundCm)
	Root->TryGetNumberField(TEXT("base_m"), Out.BaseM);
	// 104.25: cliff coasts — absent in the older data, then nothing is lifted
	Root->TryGetNumberField(TEXT("cliff_lift_m"), Out.CliffLiftM);
	Root->TryGetNumberField(TEXT("cliff_fade_m"), Out.CliffFadeM);
	const TSharedPtr<FJsonObject>* JPans = nullptr;
	if (Root->TryGetObjectField(TEXT("salt_pans"), JPans) && JPans)
	{
		Out.bSaltPans = true;
		Out.SaltPans = FVector2D(Number(*JPans, TEXT("x")), Number(*JPans, TEXT("y")));
		Out.SaltPansYaw = Number(*JPans, TEXT("yaw"));
	}
	const TArray<TSharedPtr<FJsonValue>>* JHills = nullptr;
	if (Root->TryGetArrayField(TEXT("hills"), JHills) && JHills)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JHills)
		{
			const TSharedPtr<FJsonObject> JHill = Value->AsObject();
			if (!JHill.IsValid())
			{
				continue;
			}
			FWLNetworkHillDef Hill;
			double X = 0.0;
			double Y = 0.0;
			JHill->TryGetNumberField(TEXT("x"), X);
			JHill->TryGetNumberField(TEXT("y"), Y);
			Hill.Centre = FVector2D(X, Y);
			JHill->TryGetNumberField(TEXT("peak_m"), Hill.PeakM);
			JHill->TryGetNumberField(TEXT("sigma_m"), Hill.SigmaM);
			if (Hill.PeakM > 0.f && Hill.SigmaM > 0.f)
			{
				Out.Hills.Add(Hill);
			}
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* JFlats = nullptr;
	if (Root->TryGetArrayField(TEXT("flats"), JFlats) && JFlats)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JFlats)
		{
			const TSharedPtr<FJsonObject> JFlat = Value->AsObject();
			if (!JFlat.IsValid())
			{
				continue;
			}
			FWLNetworkFlatDef Flat;
			double X = 0.0;
			double Y = 0.0;
			JFlat->TryGetNumberField(TEXT("x"), X);
			JFlat->TryGetNumberField(TEXT("y"), Y);
			Flat.Centre = FVector2D(X, Y);
			JFlat->TryGetNumberField(TEXT("height_m"), Flat.HeightM);
			JFlat->TryGetNumberField(TEXT("radius_m"), Flat.RadiusM);
			if (Flat.RadiusM > 0.f)
			{
				Out.Flats.Add(Flat);
			}
		}
	}

	// Timed marks: name, edge, metres along it, sprint or climb
	const TArray<TSharedPtr<FJsonValue>>* JSegments = nullptr;
	if (Root->TryGetArrayField(TEXT("segments"), JSegments) && JSegments)
	{
		for (const TSharedPtr<FJsonValue>& Value : *JSegments)
		{
			const TSharedPtr<FJsonObject> JSeg = Value->AsObject();
			if (!JSeg.IsValid())
			{
				continue;
			}
			FWLNetworkSegmentDef Segment;
			JSeg->TryGetStringField(TEXT("name"), Segment.Name);
			JSeg->TryGetStringField(TEXT("edge"), Segment.Edge);
			JSeg->TryGetStringField(TEXT("kind"), Segment.Kind);
			JSeg->TryGetNumberField(TEXT("revision"), Segment.Revision);
			Segment.FromM = Number(JSeg, TEXT("from_m"));
			Segment.ToM = Number(JSeg, TEXT("to_m"));
			const FWLNetworkEdgeDef* Marked = Out.EdgeById(Segment.Edge);
			if (!Marked || !(Segment.FromM >= 0.f && Segment.ToM > Segment.FromM) || Segment.ToM > Marked->LengthM + 1.f)
			{
				Error = FString::Printf(TEXT("segment %s: no edge, no run or past its end"), *Segment.Name);
				return false;
			}
			if (Segment.Kind != TEXT("sprint") && Segment.Kind != TEXT("climb"))
			{
				Error = FString::Printf(TEXT("segment %s: kind %s is neither sprint nor climb"),
					*Segment.Name, *Segment.Kind);
				return false;
			}
			if (Segment.Name.IsEmpty()
				|| Out.Segments.ContainsByPredicate([&Segment](const FWLNetworkSegmentDef& S) { return S.Name == Segment.Name; }))
			{
				Error = FString::Printf(TEXT("segment name %s is empty or used twice"), *Segment.Name);
				return false;
			}
			Out.Segments.Add(Segment);
		}
	}

	if (Out.Edges.IsEmpty())
	{
		Error = TEXT("no usable edges");
		return false;
	}
	return true;
}
