#pragma once

#include "CoreMinimal.h"
#include "Algo/Reverse.h"

// Nodes and edges of the road network. The geometry comes from the spline, the edges carry
// length and neighborhood for routes and branches (phase 3.2).
struct FWLRoadEdge
{
	int32 From = INDEX_NONE;
	int32 To = INDEX_NONE;
	float LengthM = 0.f;
};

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

	// Valid nodes, no loops or duplicate edges, everything connected
	bool Validate(FString& OutError) const
	{
		if (Nodes.IsEmpty())
		{
			OutError = TEXT("no nodes");
			return false;
		}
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
			// ponytail: O(n²) on every build (Alps: 5171 edges); index pairs if the build noticeably slows down
			for (int32 j = 0; j < i; ++j)
			{
				const FWLRoadEdge& Other = Edges[j];
				if ((Other.From == Edge.From && Other.To == Edge.To) || (Other.From == Edge.To && Other.To == Edge.From))
				{
					OutError = FString::Printf(TEXT("Edges %d and %d are duplicated"), j, i);
					return false;
				}
			}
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
