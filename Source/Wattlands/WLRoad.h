#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WLRoadNetwork.h"
#include "WLPhysics.h"
#include "WLCrowd.h"
#include "WLRoad.generated.h"

class USplineComponent;
class UStaticMesh;
class UMaterialInterface;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UAnimSequence;
class UMaterialInstanceDynamic;

// 51.4: height of the terrain next to a side path. The side path gets the same flat corridor as the lap,
// but it only applies outside the lap's own corridor (MainBlend, see WLBranchCorridorBlend, is 0 in there):
// a side path lies 2 cm above the lap so the two asphalts do not flicker, and its corridor must not lift the
// terrain over the lap and bury its asphalt.
inline float WLBranchCorridorZ(float Z, float MainBlend, float BranchFlatZ, float BranchBlend)
{
	return FMath::Lerp(Z, BranchFlatZ, (1.f - BranchBlend) * MainBlend);
}

// 98.8: the MainBlend to pass to WLBranchCorridorZ. The lap's blend alone shut the side path's corridor out of the
// whole blend band (25 m beside the lap's flat strip), and a side path leaving the lap at a shallow angle runs there
// for a hundred metres or more: in Desert the dune bank beside the lap buried it. In the band a point nearer to the
// side path than to the lap belongs to the side path (smooth over one half road width). The lap's flat strip
// (EdgeCm from the centre line, 82 m to each side in City) stays the lap's: the gate opens over the half road
// width before its edge.
inline float WLBranchCorridorBlend(float MainBlend, float LapDistance, float BranchDistance, float HalfRoadCm, float EdgeCm)
{
	const float Nearer = FMath::SmoothStep(-HalfRoadCm, HalfRoadCm, LapDistance - BranchDistance);
	return FMath::Max(MainBlend, Nearer * FMath::SmoothStep(EdgeCm - HalfRoadCm, EdgeCm, LapDistance));
}

// 60.6: which side of a shaped course keeps its guard rail. Along a straight both sides do (AlongDot is the
// tangent 25 m ahead against the one 25 m behind). In a turn only the outside does: on the inside the ground
// 40 m to the side is the spur under the next switchback, and a rail there would stand against the slope.
// Winding is the heading summed over 50 m, positive on a right turn (UE: X forward, Y right); Side is +1 to
// the right of travel, so the inside of a right turn is Side +1 and loses its rail.
inline bool WLGuardRailOnSide(float AlongDot, float Winding, float Side)
{
	// A gentle bend has no spur under it either (0.2 rad over 50 m, a radius beyond 250 m), and at the summit
	// seam of an out-and-back course the tangent behind already points downhill: both keep the rail
	return AlongDot > 0.75f || FMath::Abs(Winding) < 0.2f || Side * Winding < 0.f;
}

// 71.2: which stone wall stands on a verge, given the ground 20 m to the side in metres above the road (it falls
// away at 35 % beside a shaped course, so a positive value is the spur above a switchback). -1 none, 0 dry stone,
// 1 low, 2 mid, 3 high, 4 parapet. The three heights are the card's; a gentle fall keeps its grass verge the way
// every other world does, and only a real drop gets the parapet
inline int32 WLWallKind(float GroundM)
{
	if (GroundM >= 3.5f) { return 3; }
	if (GroundM >= 2.f) { return 2; }
	if (GroundM >= 1.f) { return 1; }
	if (GroundM >= 0.35f) { return 0; }
	return GroundM <= -4.f ? 4 : -1;
}

// Height of that wall above the road in metres. The builder reaches 1.5 m below the road under it, so no foot floats
inline float WLWallHeightM(int32 Kind)
{
	static const float Heights[] = { 0.45f, 0.6f, 1.f, 1.5f, 0.55f };
	return Heights[FMath::Clamp(Kind, 0, 4)];
}

// 74.4: which side a concrete parapet stands on, given the ground to each side in the callers' unit
// (TerrainHeight, centimetres); only the comparison matters. The lower side is the valley; a level
// cross-section keeps the right one, so a stretch does not break into stubs where the two sides swap
inline float WLParapetSide(float LeftGround, float RightGround)
{
	return LeftGround < RightGround ? -1.f : 1.f;
}

// 74.4: the red-white band of that parapet alternates in 1 m blocks; true = red
inline bool WLBandRed(int32 Index)
{
	return ((Index % 2) + 2) % 2 == 0;
}

// 71.3: the side of the road a switchback's signs stand on — the outside of the bend, opposite its turn direction
inline float WLHairpinOutside(int32 Turn)
{
	return Turn > 0 ? -1.f : 1.f;
}

// 51.4: height factor of a side path along a crossing: 0 inside the junction area (there the road takes the
// shared crossing height), 1 beyond the ramp (its own height). Both roads of a crossing use it, so the
// higher one no longer hangs over the lower one across the junction.
inline float WLBranchLevelKeep(float AlongCm, float HalfCm, float RampCm)
{
	return FMath::SmoothStep(HalfCm, HalfCm + FMath::Max(RampCm, 0.f), AlongCm);
}

// 51.4: nearest side path: distance (cm) and the height of its asphalt there, interpolated between the
// 10 m samples. Distance to the lap is not enough: the flat corridor has to follow the side path itself.
struct FWLBranchNear
{
	float Distance = TNumericLimits<float>::Max();
	float RoadZ = 0.f;
};

// Samples are the side paths' points, Ranges the [start, count] span of each path in them. Coarse every
// 5 samples (50 m), then only the segments near the best coarse hit: the same trick as AWLRoad::FindNearest,
// so a bake does not test every segment at every vertex. A location beyond the coarse window is still found:
// the window grows with the distance to the nearest coarse sample.
inline FWLBranchNear WLBranchNearest(const TArray<FVector>& Samples, const TArray<FIntPoint>& Ranges, const FVector2D& Location)
{
	FWLBranchNear Result;
	if (Samples.Num() < 2)
	{
		return Result;
	}
	constexpr int32 Coarse = 5;
	float BestCoarse = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Samples.Num(); i += Coarse)
	{
		BestCoarse = FMath::Min(BestCoarse, FVector2D::DistSquared(Location, FVector2D(Samples[i])));
	}
	const float Limit = FMath::Square(FMath::Sqrt(BestCoarse) + 5000.f); // a segment lies at most 50 m from a coarse point
	float Best = TNumericLimits<float>::Max();
	for (const FIntPoint& Range : Ranges)
	{
		for (int32 i = Range.X; i + 1 < Range.X + Range.Y; ++i)
		{
			if (FVector2D::DistSquared(Location, FVector2D(Samples[i])) > Limit
				&& FVector2D::DistSquared(Location, FVector2D(Samples[i + 1])) > Limit)
			{
				continue;
			}
			const FVector2D A(Samples[i]);
			const FVector2D AB = FVector2D(Samples[i + 1]) - A;
			const float Length2 = AB.SizeSquared();
			const float T = Length2 > 0.f ? FMath::Clamp(FVector2D::DotProduct(Location - A, AB) / Length2, 0.f, 1.f) : 0.f;
			const float D = FVector2D::DistSquared(Location, A + AB * T);
			if (D < Best)
			{
				Best = D;
				Result.RoadZ = FMath::Lerp(Samples[i].Z, Samples[i + 1].Z, T);
			}
		}
	}
	if (Best < TNumericLimits<float>::Max())
	{
		Result.Distance = FMath::Sqrt(Best);
	}
	return Result;
}

// Geometry of a network edge: the spline and the span on it where the edge lies
struct FWLRoadEdgePath
{
	USplineComponent* Spline = nullptr;
	float StartCm = 0.f;
	float EndCm = 0.f;
	float WidthM = 0.f;
	WLPhysics::ESurface Surface = WLPhysics::ESurface::Asphalt;
};

// One kind of roadside decor, e.g. palm trees or high-rises
USTRUCT(BlueprintType)
struct FWLScatterLayer
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	// 23.4: material for every instance of this layer (nullptr = the mesh's own), e.g. ice on a plain cube.
	// ponytail: one material per mesh, so the last layer with this mesh wins and a material-less layer
	// with the same mesh inherits it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	TObjectPtr<UMaterialInterface> Material;

	// Average spacing along the course in m (randomized to 0.5x to 1.5x)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float SpacingM = 20.f;

	// Distance from the road edge in m, in addition to half the object width
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MinOffsetM = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MaxOffsetM = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MinScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float MaxScale = 1.f;

	// Stretch the height additionally (min, max), e.g. cubes into high-rises
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	FVector2D HeightStretch = FVector2D(1.f, 1.f);

	// Grass and undergrowth: density and view distance follow the detail level. Trees and buildings always stay visible.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bGroundCover = false;

	// Buildings stand parallel to the road instead of randomly rotated
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bAlignToRoad = false;

	// 78.1: long pieces (cars, barriers, fence panels) follow the road direction exactly — bAlignToRoad still
	// turns square footprints by a random quarter turn, and it spaces aligned pieces 2 m apart for buildings.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bAlongRoad = false;

	// 78.1: a run is laid piece by piece (fence panels, barriers) with SpacingM as the exact step, so the pieces
	// meet — the 0.5-1.5 jitter and the liveliness factor would open gaps or overlap them. Use with bAlongRoad.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bRun = false;

	// 79.4: decorate the side paths too. A layer's section is a fraction of whichever path it runs along, so a
	// layer that stays on the lap keeps its own stretch there instead of repeating it on every ring.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bBranches = true;

	// 87.5: only the right side of the road (the direction of travel's right), for a single row such as a power line
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bOneSide = false;

	// 73.3: the tree line. A piece whose ground lies below MinHeightM or above MaxHeightM metres does not
	// stand — 1 900 m keeps the wood off the crests above it, where only rock and cushions grow. 0 = no limit.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float MinHeightM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter", meta = (ClampMin = "0"))
	float MaxHeightM = 0.f;

	// Section of the lap (0 = start, 1 = finish), e.g. city center 0 to 0.55
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float EndFraction = 1.f;
};

// 71.5: a decoration zone of the lap with its own layers. The Sella Ronda rings four passes, so one set of
// layers cannot dress it: larches and meadow up to the tree line, bare scree above it. The builder gives the
// zone in route kilometres; here it is the same lap fraction the layers and segments use.
USTRUCT(BlueprintType)
struct FWLRoadsideZone
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float EndFraction = 1.f;

	// The zone's own decor; each layer's own section still applies inside it
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	TArray<FWLScatterLayer> Layers;

	// The density ramps up over this section of the lap *before* StartFraction and down over it before
	// EndFraction. Neighbouring zones cross-fade that way: the wood thins while the scree grows, instead of both
	// ending on the same straight seam. Neighbours must use the same fade for their ramps to add up to one.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	float FadeFraction = 0.f;

	// The lap's first zone must not fade in at the start/finish gate, its last one must not fade out there
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bFadeIn = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scatter")
	bool bFadeOut = true;
};

// Kind of a segment; the color returns in the HUD, on the map and on the arches
UENUM(BlueprintType)
enum class EWLSegmentKind : uint8
{
	Sprint, // green
	Climb,  // red, mountain classification (KOM)
	Lap,    // orange, one full lap
};

// Timing on the lap: start and finish arch at StartFraction and EndFraction (0 = start gate, 1 = start gate again).
// The lap has its finish arch at the start gate.
USTRUCT(BlueprintType)
struct FWLSegmentDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment")
	EWLSegmentKind Kind = EWLSegmentKind::Sprint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment", meta = (ClampMin = "0", ClampMax = "1"))
	float StartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Segment", meta = (ClampMin = "0", ClampMax = "1"))
	float EndFraction = 1.f;

	FLinearColor Color() const;
};

// 71.3 Sella: a switchback of the recorded route, given by its point on the track. Not by the route's kilometre:
// the spline's length and the track's differ by up to 0.15 km over the lap, so a kilometre would land at another bend
USTRUCT(BlueprintType)
struct FWLHairpin
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FVector At = FVector::ZeroVector;

	// Turn direction of the bend: +1 to the right, -1 to the left. The sign stands on the outside, so opposite
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Side = 1;

	// The route's count, 1 at the bottom of the climb (92 on the Sella Ronda)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Number = 0;
};

// 71.4 Sella: what a sign of the route says, which sets its board, its colours and the size of its text
UENUM(BlueprintType)
enum class EWLRoadSignKind : uint8
{
	Pass,      // summit sign: white board in a green frame, the pass and its height
	Town,      // town entrance: white board, black frame and text
	Direction, // blue board with white destination lines
	Info,      // green information board with white text
};

// 71.4 Sella: one signpost of the ring, given by its point on the track like the switchbacks
USTRUCT(BlueprintType)
struct FWLRoadSign
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FVector At = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	EWLRoadSignKind Kind = EWLRoadSignKind::Town;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FString Text;

	// Second line in smaller type: the altitude of a pass, the destinations of a direction board. Empty elsewhere
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	FString Detail;
};

// Procedural loop course: seed -> spline with elevation profile -> road, terrain, decor.
UCLASS()
class AWLRoad : public AActor
{
	GENERATED_BODY()

public:
	AWLRoad();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	USplineComponent* GetSpline() const { return Spline; }
	// Road network: nodes at the spline points, edges between them; the default route follows the lap
	const FWLRoadNetwork& GetNetwork() const { return Network; }
	const TArray<int32>& GetDefaultRoute() const { return DefaultRoute; }
	float GetRouteLengthM() const { return Network.RouteLengthM(DefaultRoute); }
	// Does the route run the lap (also multi-lap variants like "Große Runde")? Segments, power-ups and
	// jerseys follow this; side-path laps and "Erkunden" do not have their marks. Loops at
	// junctions replace a piece of the lap with two side paths and start at the branch, while the
	// segment marks count from the start gate: different edges, different length, different start.
	bool IsLapRoute(int32 Index) const
	{
		return Routes.IsValidIndex(Index) && !Routes[Index].bFree && Routes[Index].Lap == Routes[0].Lap;
	}
	// Open course: start and finish are different gates, the ride ends at the last edge of the lap
	bool IsPointToPointRoute(int32 Index) const
	{
		return Routes.IsValidIndex(Index) && Routes[Index].bPointToPoint;
	}
	// Edge geometry for the rider: which spline, which span, how long
	const TArray<FWLRoadEdgePath>& GetEdgePaths() const { return EdgePaths; }
	// 23.9: surface under a rider. The edge's own surface, or the soft stretch of this world that covers
	// the spot (sand, snow, grass on the lap). Side paths keep their own surface. MapName is the rider's
	// cached world name, so no name is built per frame.
	WLPhysics::ESurface SurfaceAt(int32 Edge, float EdgeDistanceCm, const FString& MapName) const;
	const FWLRoadEdge& GetEdge(int32 Index) const { return Network.Edges[Index]; }
	float GetEdgeLengthCm(int32 Index) const;
	// Default edge or branch from a node
	int32 DefaultEdgeAt(int32 Node) const { return Network.DefaultNextEdge(Node, DefaultRoute); }
	int32 BranchEdgeAt(int32 Node) const { return Network.BranchEdgeAt(Node, DefaultRoute); }
	int32 DefaultPrevEdgeAt(int32 Node) const { return Network.DefaultPrevEdge(Node, DefaultRoute); } // 86.3
	// +1: branch to the right, -1: left, measured at the end of the incoming edge
	float GetBranchSide(int32 IncomingEdge, int32 BranchEdge) const;
	// Convert a position on the default route into edge and distance along it
	void LocateOnDefaultRoute(float RouteCm, int32& OutEdge, float& OutAlongCm) const;
	// Same for the lap (route 0), independent of the selected route: segments refer to that
	void LocateOnLap(float LapCm, int32& OutEdge, float& OutAlongCm) const;
	// Same for the whole course of the active route: lead-in first, then the lap
	void LocateOnCourse(float CourseCm, int32& OutEdge, float& OutAlongCm) const;
	// Named routes of the world; the active route provides DefaultRoute (lap) and LeadInRoute (feeder)
	const TArray<FWLRoute>& GetRoutes() const { return Routes; }
	int32 GetActiveRoute() const { return ActiveRoute; }
	bool IsFreeRide() const { return Routes.IsValidIndex(ActiveRoute) && Routes[ActiveRoute].bFree; }
	void SetActiveRoute(int32 Index);
	const TArray<int32>& GetLeadIn() const { return LeadInRoute; }
	float GetLeadInLengthM() const { return Network.RouteLengthM(LeadInRoute); }
	// Segments of the world (sprint, KOM, lap), fractions refer to the lap
	const TArray<FWLSegmentDef>& GetSegments() const { return Segments; }
	// Length of the lap (not of the selected route): the segment fractions apply to the lap
	float GetLapLengthCm() const { return Routes.IsValidIndex(0) ? Network.RouteLengthM(Routes[0].Lap) * 100.f : 0.f; }
	// 60.2 Spline points of a shaped course; empty without a shape. Out and back appends the points reversed
	// without the summit and without the start, so the closed loop runs that last piece of road home. Both
	// seams get a tangent of their own in BuildSpline: before and behind them lies the same place.
	static TArray<FVector> ShapeSpline(const TArray<FVector>& Points, bool bOutAndBack);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	int32 Seed = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float LengthKm = 8.f;

	// Time segments of the world: arches at start and finish, live timer and best time in the HUD
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FWLSegmentDef> Segments;

	// 71.3 Sella: the switchbacks of the recorded route, one numbered sign and the curve arrows each
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FWLHairpin> HairpinSigns;

	// 71.4 Sella: pass summits, town entrances, direction and information boards of the recorded route
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FWLRoadSign> RoadSigns;

	// Maximum height difference of the hills in m
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float HillHeightM = 40.f;

	// Mountain pass instead of a hill loop: in switchbacks up a mountain in the middle, mirrored back down, valley road out.
	// LengthKm, HillHeightM and Curviness then do not apply.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bPassRoad = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "50"))
	float PassHeightM = 960.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "1", ClampMax = "20"))
	float PassGradePct = 8.f;

	// 60.2 Course from a point list instead of the seeded loop, local coordinates in cm (x east, y north,
	// z height). Empty leaves the world exactly as it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FVector> ShapePoints;

	// The lap runs the shape out and back on the same road: the list is appended reversed, the summit
	// and the start are not repeated.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bShapeIsOutAndBack = false;

	// Share of the shaped course that gets road and furnishings. 0.5 builds the way out only: the way
	// back rides the same asphalt, and a second ribbon would only z-fight with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "0.1", ClampMax = "1"))
	float ShapeRoadHalf = 1.f;

	// Number of hill waves per lap (approximate)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float HillFrequency = 3.f;

	// 0 = circle, 0.4 = strongly winding
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float Curviness = 0.25f;

	// Lap squashed in X (0.5 = half as wide as long), e.g. so that one side runs along the coast for a long stretch.
	// The lap thereby becomes shorter than LengthKm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route", meta = (ClampMin = "0.1", ClampMax = "1"))
	float LoopAspect = 1.f;

	// 26.1 Space station: no landscape, a deck ring with hull and parapets instead of roadside furniture,
	// no advertising, signs, animals, birds or spectators
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	bool bStation = false;

	// Deck width outside and inside the road edge in m; the hull hangs this deep below the deck
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationDeckOuterM = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationDeckInnerM = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationHullDepthM = 22.f;

	// Plating of the deck, walkway and hull; without it a plain dark grey
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	TObjectPtr<UMaterialInterface> StationDeckMaterial;

	// Glass of the floor sections (26.2); the C++ decor loads it from /Game/Materials/M_Glass
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	TObjectPtr<UMaterialInterface> StationGlassMaterial;

	// Unlit glow (M_Neon instance): window band of the hull, edge strips, reactors
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	TObjectPtr<UMaterialInterface> StationGlowMaterial;

	// 26.4 Rideable ramp tower: the lap leaves the ring at the tower, climbs a helix next to it and comes
	// down again on a second one. 0 = flat ring only
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "0"))
	float StationRampHeightM = 34.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "1"))
	float StationRampTurns = 3.f;

	// Radius of the climbing and of the descending helix around the tower axis. The distance between the two
	// is the deck width on the ramps, so the turns never meet
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampRadiusUpM = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampRadiusDownM = 46.f;

	// Distance of the tower axis outside the centre line of the ring
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampGapM = 260.f;

	// 27.1 How often the lap dives from the rim through the middle of the station. Three is what the ring has
	// room for: every dive's own path is about 2 km, so a fourth one cuts into its neighbours
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "1", ClampMax = "3"))
	int32 StationDives = 3;

	// The reach of a dive towards the middle; each dive scales it by 0.55 to 1.25. Below 100 m the code's own
	// floor would win, above 500 m a dive would leave the ring's inner deck on the shipped 8 km ring
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (ClampMin = "100", ClampMax = "500"))
	float StationDiveRadiusM = 360.f;

	// Deck width beside the road on the ramps; the ring uses StationDeckOuterM/InnerM instead
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station")
	float StationRampDeckM = 2.5f;

	// Neon world: glowing arches over the road and vertical signs at the roadside
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bNeonWorld = false;

	// Side path between two points of the lap (branch); the default route stays the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bBranch = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float BranchStartFraction = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float BranchEndFraction = 0.8f;

	// Deflection of the side path from the chord, outward
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float BranchBulgeM = 80.f;

	// Several side paths: one branch per entry. Empty = the three values above apply to one side path.
	// Shorter lists are filled from the last value.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchStartFractions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchEndFractions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchBulgesM;

	// Side path as a ring elsewhere: radius of the ring in m, 0 (or missing) = the usual detour along the chord.
	// The ring centre lies beyond the chord by BranchBulgeM plus the radius, so the lap stays clear: ride out,
	// do a lap there, ride back onto the lap and continue.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<float> BranchLoopRadiiM;

	// Names of the side paths for the route list ("Hafenrunde"); missing entries fall back to "Nebenweg N"
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	TArray<FString> BranchNames;

	// Side path as a forest trail: narrow, without marking, surface TrailMaterial, rolling resistance like gravel
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	bool bBranchTrail = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Route")
	float TrailWidthM = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> TrailMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float RoadWidthM = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor RoadColor = FLinearColor(0.03f, 0.03f, 0.035f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bCenterLine = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bEdgeLines = true;

	// City: curb and sidewalk on both sides, drains at the right edge
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bSidewalks = false;

	// Guard rail at the river and wherever the terrain 40 m to the side of the road is more than 2 m lower
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bGuardRails = true;

	// 71.2 Sella: stone walls along the roadside — retaining walls of three heights and dry stone borders where
	// the ground rises, a stone parapet where it falls away and no guard rail stands
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bRoadsideWalls = false;

	// 71.3 Sella: the roadside of a pass — delineator posts and snow poles along the verge, and from HairpinSigns a
	// numbered sign and curve arrows at every switchback
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bPassFurniture = false;

	// Tunnel through a hill: closed box with portal and lamps
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bTunnel = false;

	// Position and length of the tunnel, as a section of the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float TunnelFraction = 0.72f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float TunnelLengthM = 80.f;

	// 74.4 Sella: the gallery on the Pordoi with its concrete portal and the underpass beneath the pass
	// shoulder. GalleryFraction is the entrance, the lengths are in metres, 0 = no gallery
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float GalleryFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float GalleryLengthM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float UnderpassLengthM = 20.f;

	// 74.4 Sella: a bridge crossing above the road; 0 = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float OverpassFraction = 0.f;

	// 74.4 Sella: concrete parapet with the red-white band over a section of the lap; equal = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float ParapetStartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float ParapetEndFraction = 0.f;

	// Start/finish arch at kilometer 0
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor GateColor = FLinearColor(1.f, 0.35f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FWLScatterLayer> ScatterLayers;

	// 71.5: decor that stands only in part of the lap, given by kilometre marks of the route
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TArray<FWLRoadsideZone> RoadsideZones;

	// Also scatter along the side paths: a world of places (ring per village) needs houses and trees there,
	// a world whose side paths are forest trails does not.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	bool bScatterBranches = false;

	// River to the right of the road, 0 = no river
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverWidthM = 0.f;

	// Distance from river center to road center
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverOffsetM = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverStartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverEndFraction = 1.f;

	// Water color; with WaterMaterial the scattering per meter of depth, otherwise the flat color
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	FLinearColor RiverColor = FLinearColor(0.02f, 0.12f, 0.15f);

	// Only with WaterMaterial: absorption per meter of depth, determines the hue (lots of blue gone = murky, brownish water)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	FLinearColor RiverAbsorption = FLinearColor(0.6f, 0.15f, 0.1f);

	// Water with waves and shore foam (M_Water); without a material flat in RiverColor
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	TObjectPtr<UMaterialInterface> WaterMaterial;

	// Stream crossing the road, with a bridge: straight bed across the road
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	bool bRiverCrossing = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverCrossingFraction = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	float RiverCrossingWidthM = 10.f;

	// Waterfall over a rock face at the end of the river; without a rock no waterfall
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	TObjectPtr<UStaticMesh> WaterfallRock;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "River")
	TObjectPtr<UMaterialInterface> WaterfallMaterial;

	// Temple ruin to the right of the road: stepped pyramid with stairs, column stumps, remains of walls; if it lies at
	// the river, an old stone bridge leads across. Built from RuinMesh (cubes with stone texture, size per instance for
	// M_Facade; ponytail comment in AddRuins).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ruins")
	bool bRuins = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ruins")
	float RuinsFraction = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ruins")
	TObjectPtr<UStaticMesh> RuinMesh;

	// City: cross streets with traffic lights and crosswalks, evenly distributed up to CrossStreetsEndFraction
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "0"))
	int32 CrossStreets = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float CrossStreetsEndFraction = 0.5f;

	// Square with fountain to the left of the road, < 0 = none; PlazaProps (e.g. benches) stand in a circle around the fountain
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float PlazaFraction = -1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<TObjectPtr<UStaticMesh>> PlazaProps;

	// 87.4: figure on the fountain's pedestal (scanned statue); empty = the old 3 m stone column
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TObjectPtr<UStaticMesh> PlazaStatue;

	// 87.4: manhole cover in the right lane every 60 m (sidewalk worlds); empty = the old black drain boxes at the kerb
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TObjectPtr<UStaticMesh> DrainMesh;

	// 91.3: without sidewalks, DrainMesh covers lie every 60-120 m inside these stretches of the lap (X from, Y to
	// as fractions): the villages
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<FVector2D> ManholeSections;

	// Harbor basin to the right of the road (100 x 60 m outside, water 96 x 56 m) with quay walls, bollards and HarborBoats, < 0 = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float HarborFraction = -1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	TArray<TObjectPtr<UStaticMesh>> HarborBoats;

	// Boats out on the open sea (23.8): ship parts like HarborBoats, set out seawards of the waterline
	// wherever the water is deep enough; only for worlds with a sea (SeaClearanceM > 0)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TArray<TObjectPtr<UStaticMesh>> SeaBoats;

	// 87.4: channel buoys a little off the shore, a pair at each sea boat's stretch of coast
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	TObjectPtr<UStaticMesh> SeaMark;

	// Elevated railway over the left half of the carriageway, section of the lap; equal = none
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float RailStartFraction = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float RailEndFraction = 0.f;

	// Spectators at the roadside where it climbs at least this steeply (%); 0 = none (except with bRaceCourse).
	// Every sixth group (every twentieth on the loop course) has a flag.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = "0"))
	float SpectatorGradePct = 0.f;

	// Bouncing material behind the spectators: the street figures hop through M_PersonSkin and M_PersonCloth,
	// this one dresses the Quaternius stand-in and any slot whose own material is missing (color via
	// BaseColorFactor); without it they stand still
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<UMaterialInterface> SpectatorMaterial;

	// Race course: dense crowd along the whole loop course instead of only on climbs, plus banners at the roadside
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bRaceCourse = false;

	// Flocks of birds circling high above the course
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = "0"))
	int32 BirdFlocks = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FLinearColor BirdColor = FLinearColor(0.03f, 0.03f, 0.03f);

	// 75.3: where the flocks circle, as fractions of the lap (the jackdaws over the rock walls of the Sella);
	// empty spreads BirdFlocks evenly over the lap
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<float> BirdFractions;

	// 75.3: clearings for what the map builder places itself after the bake (the herds of the Sella pastures):
	// X and Y in cm, Z the radius in cm. Only low ground cover grows inside one, as in a soft clearing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Decoration")
	TArray<FVector> Clearings;

	// Animals beside and on the road (23.7): 0 none, 1 jungle (monkeys, macaws, snakes), 2 desert (camels, lizards)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = "0", ClampMax = "2"))
	int32 AnimalSet = 0;

	// Asphalt; without a material flat in RoadColor
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TObjectPtr<UMaterialInterface> RoadMaterial;

	// Grid spacing of the landscape in m
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float LandscapeQuadM = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	TObjectPtr<UMaterialInterface> LandscapeMaterial;

	// This is how far the terrain reaches beyond the course
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float TerrainMarginM = 1500.f;

	// Flat strip next to the road edge (shoulder, sidewalk)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float FlatWidthM = 6.f;

	// Transition from the flat strip to the natural hills
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float BlendWidthM = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float HillAmplitudeM = 20.f;

	// Typical width of a hill
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float HillScaleM = 400.f;

	// Mountains grow from MountainStartM distance to the road, 0 = no mountains
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float MountainHeightM = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float MountainStartM = 500.f;

	// Dunes (23.3): ridged noise on top of the hills gives long crests instead of round hills, 0 = off
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain", meta = (ClampMin = "0"))
	float DuneHeightM = 0.f;

	// Crest-to-crest distance of the dunes
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain")
	float DuneScaleM = 150.f;

	// Oases (23.3): flat basin with a pond and trees a little way off the road
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	bool bOases = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	int32 OasisCount = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desert")
	TArray<TObjectPtr<UStaticMesh>> OasisTrees;

	// Sea in +X with water level at Z = 0: The course is raised until its lowest point lies SeaClearanceM above the
	// water (0 = no sea). The coast follows the outer edge of the lap, beaches and cliffs alternate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast", meta = (ClampMin = "0"))
	float SeaClearanceM = 0.f;

	// Minimum distance road–waterline, headlands come on top. Raised to at least the transition to the road
	// (CoastDistance), otherwise it would lift the shore above the water.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Coast")
	float CoastOffsetM = 50.f;

	// Terrain height (local, cm) at a location, for the analytic checks (drop, slope, lake depth, radius);
	// the decor places on LandscapeHeight, the grid the bake really has (81.1/81.3). bBranches = false while a side
	// path computes its own height: the corridor around the side paths flattens toward their height, so a
	// side path must not read its own corridor (51.4)
	float TerrainHeight(const FVector2D& Location, bool bBranches = true) const;

	// Builds a real landscape in the level from TerrainHeight (editor only, replaces a previous one)
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Terrain")
	void BakeLandscape();

	// 94.3: MPC_RVT.Blend for the props' ground blend, 0 where there is no landscape to sample (the station)
	void SetGroundBlend(bool bOn);

	// 81.1: the corner heights of one cell of the baked landscape. The scatter probes five points per piece
	// and a footprint shorter than a cell stays in one or two cells, so its probes share them.
	struct FLandscapeCell
	{
		FIntPoint Key = FIntPoint(-1, -1);
		float Corners[4] = { 0.f, 0.f, 0.f, 0.f };
	};
	// 81.1: the height the baked landscape really has at a location — TerrainHeight on the grid of
	// BakeLandscape, interpolated over the cell. Beside a cliff the landscape lies metres below
	// TerrainHeight, so the scatter places on this, otherwise a piece at the edge hangs in the air.
	// `Cells` is a scratch the caller keeps across its probes: a probe in a cell that is already there
	// costs no TerrainHeight call.
	float LandscapeHeight(const FVector2D& Location, const FBox2D& Bounds, FLandscapeCell* Cells = nullptr,
		int32 NumCells = 0) const;
	// The area BakeLandscape covers: the road plus TerrainMarginM
	FBox2D LandscapeBounds() const;

	// Rebuild road and decor, e.g. after changing the detail level
	void Build();

private:
	// 60.2 Share of the lap's own spline that gets ribbons; 1 unless a shaped course builds the way out only
	float GeometryEndFraction = 1.f;
	// 60.2 End of the geometry in cm of a spline of the given length — a hair short of the summit, see the body
	float GeometryEndCm(float Length) const;
	// 60.2 Distance on the lap folded into the way out: on an out and back course d and Length - d are one place
	float MirrorToAscent(float DistanceCm) const;
	// 26.4 Spline point where the ring ends and the ramp bridge leaves it; 0 for a flat ring
	int32 StationRingEndPoint = 0;
	// 26.4 First and last spline point of the level top turn: its pitch is close to level at the junctions, so
	// the deck width there has to follow the point range and not the pitch
	int32 StationTopStartPoint = 0;
	int32 StationTopEndPoint = 0;
	// 26.4 length and radius (cm) of the deck ring: reactors, hangar and ship orbits place themselves from it
	float StationRingLengthCm = 0.f;
	float StationRingRadiusCm = 0.f;
	// 27.1 Spline point indices of the elevated dives into the middle: narrow bridge, no hull, nothing beside it
	TArray<FIntPoint> StationDivePoints;
	// 27.1 Start and end of every full-width stretch of the ring, and their total length: glass arcs and decor
	// both place themselves as a share of these, so neither lands on a dive
	TArray<FVector2D> StationWideSpansCm;
	float StationWideCm = 0.f;

	void BuildSpline();
	void BuildPass();
	// 26.4 The station lap: a ring with a ramp tower instead of the plain circle; false for every other world
	bool BuildStationSpline();
	// Mountain height of the pass road (cm) over the distance to the mountain center, 0 without a pass
	float PassHeight(float RadiusCm) const;
	void BuildBranches();
	void BuildNetwork();
	void BuildRoutes();
	// Elevation gain of a sequence of edges: sum of the climbs, sampled every 10 m
	float ElevationGainM(const TArray<int32>& Edges) const;
	UMaterialInterface* ColorMaterial(const FLinearColor& Color, float Roughness = 0.9f);
	void AddRibbon(float WidthM, float ThicknessM, float TopOffsetM, UMaterialInterface* Material, float SegmentM, bool bDashed,
		float LateralOffsetM = 0.f, float StartFraction = 0.f, float EndFraction = 1.f, const USplineComponent* Path = nullptr);
	bool IsInRiver(float Distance, float Offset, float HalfSize) const;
	UStaticMeshComponent* AddBox(const FVector& Location, const FRotator& Rotation, const FVector& SizeM, const FLinearColor& Color);
	UStaticMeshComponent* AddBox(const FVector& Location, const FRotator& Rotation, const FVector& SizeM, UMaterialInterface* Material);
	// 92.9: one instanced component for repeated cubes (guard-rail posts, parapet blocks): thousands of
	// individual movable components were the cost, not the geometry
	UInstancedStaticMeshComponent* AddCubeLayer(UMaterialInterface* Material, float CullMeters);	// Shoulder, curb, guard rails, wear, bridge and tunnel
	void BuildRoadFurniture();
	void AddGuardRail(float StartFraction, float EndFraction, float Side);
	void AddBridge();
	void AddTunnel();

	// 74.4 Pordoi: open gallery with portal and underpass, bridge above the road, concrete parapet
	void AddGallery();
	void AddOverpass();
	// ForcedSide = -1 or 1 pins the parapet to that side (the gallery's open part), 0 follows the terrain
	void AddParapet(float FromFraction, float ToFraction, float ForcedSide = 0.f);
	// Asphalt material with a different brightness (wear, patches), keeps the texture
	UMaterialInterface* TintedRoadMaterial(float Tint);
	// 43.4: the verge texture of this world, plain gravel color where the world has none
	UMaterialInterface* ShoulderMaterial();
	// bSea: long waves, clear Mediterranean blue; otherwise river and stream in RiverColor
	UMaterialInterface* WaterSurface(bool bSea = false);
	// Sea: coastline (X per 10 m in Y) and distance to it, > 0 seaward
	TArray<float> CoastX;
	float CoastY0 = 0.f;
	float TerrainLift = 0.f; // how much higher the terrain lies because the course was lifted over the sea
	void BuildCoast();
	float CoastDistance(const FVector2D& Location) const;
	// Position of the crossing stream in local coordinates, set in BuildSpline
	FVector CrossingCenter = FVector::ZeroVector;
	FVector CrossingDir = FVector::ZeroVector;
	bool IsInCrossing(const FVector& Location, float HalfSize) const;
	bool IsInTunnel(float DistanceCm) const;

	// 74.4: true inside the Pordoi works (gallery, underpass, the parapet stretch and below the bridge),
	// where no stone wall or steel rail stands
	bool InPordoiWorks(float DistanceCm) const;
	// 74.4: how far those works reach sideways at that distance, in centimetres, so nothing scattered
	// grows through the deck, the gallery wall or the parapet; 0 elsewhere on the lap
	float PordoiClearanceCm(float DistanceCm) const;
	// Guard rail at this place and side (-1 left, 1 right)? No spectators stand there either
	bool NeedsGuardRail(float DistanceCm, float Side) const;
	// Bridge: half length with supports next to the water; Margin widens the area (guard rails end before)
	float BridgeHalfCm() const { return RiverCrossingWidthM * 50.f + 600.f; }
	bool IsInBridge(float DistanceCm, float MarginCm = 200.f) const;
	void AddStartGate();
	void AddSegmentGates();
	// Arch over the road at this place of the lap (posts, banner, white stripe)
	void AddLapGate(float LapCm, const FLinearColor& Color);
	// Power-up arches: one per lap for each kind, color from WLPowerUp.h
	void AddPowerUpGates();
	// Common core of LocateOnDefaultRoute and LocateOnLap
	void LocateOnRoute(const TArray<int32>& Route, float RouteCm, int32& OutEdge, float& OutAlongCm) const;
	void AddRuins();
	// Stone bridge over the parallel river at DistanceCm; returns the deck's far end plus 4 m in metres from the
	// road centre, 0 where no river runs or without a stone mesh
	float AddRiverBridge(float DistanceCm, UStaticMesh* Mesh);
	void AddWaterfall();
	// Desert oases (23.3): pond and trees in a flat basin; the spots are found before the landscape is
	// baked so TerrainHeight can flatten the basin
	struct FOasis { FVector2D Center; float FlatCm = 0.f; float RadiusCm = 0.f; };
	void FindOasisSpots();
	void AddOases();
	TArray<FOasis> OasisSpots;
	void AddCrossStreets();
	void AddPlaza();
	void AddHarbor();
	void AddElevatedRail();
	// Living world (WLRoadLife.cpp): spectators and passers-by, flags, birds, cars on cross streets and at the roadside; Tick moves them
	void AddSpectators();
	void AddRaceBanners();
	void AddBirds();
	void AddCrossTraffic();
	void AddParkedCars();
	void AddAnimals();
	// Start gate, segment or power-up arch within MarginCm of this place of the lap?
	bool NearGate(float DistanceCm, float MarginCm) const;
	// Wattlands advertising boards along both roadsides
	void AddAds();
	// Kilometre stones, direction signs at the junctions and place-name boards (23.8)
	void AddSigns();
	// 87.8: the imported traffic signs (no entry, give way, arrows) along the verge
	void AddTrafficSigns();
	// 94.2: Megascans/Fab decals on the road and verge, one per downloaded asset
	void AddDecals();
	// 95.3: boards and graffiti on the street-facing walls recorded by Scatter() — after it, so they hang on
	// real facades instead of a guessed offset
	void AddWallArt();
	// Boats on the open sea of the coast world (23.8)
	void AddSeaBoats();
	// Neon world: glowing arches and signs
	void AddNeon();
	// 26.1 Space station (WLRoadStation.cpp): deck ring with hull, glass floor and railings, ramp tower,
	// reactors, lasers, hangar and ships
	void AddStation();
	// 26.5/26.6 Fusion reactors with laser beams, deck edge lights, a hangar with parked ships and droids,
	// freight on the inner deck, and ships that circle the station
	void AddStationDecor(UMaterialInterface* Plating, UMaterialInterface* Glow);
	// 26.6/27.3 Moves the circling ships along their orbits and the rovers along the deck; called from Tick
	void PoseStationMoving();
	// One ship on a circular orbit over the station; Angle = Phase + LifeTime * SpeedRad
	struct FWLShip
	{
		UStaticMeshComponent* Mesh = nullptr;
		float RadiusCm = 0.f;
		float HeightCm = 0.f;
		float SpeedRad = 0.f;
		float Phase = 0.f;
	};
	TArray<FWLShip> OrbitShips;
	// 87.6 the spawned dock droids: Build() runs several times per map, so each run clears the last
	TArray<TWeakObjectPtr<AActor>> StationDroids;
	// 27.3 One rover patrolling a full-width stretch of the deck between two dives: out to the end of the
	// stretch and back again. LiftCm puts the mesh's lowest point on the deck
	struct FWLRover
	{
		UStaticMeshComponent* Mesh = nullptr;
		int32 Span = 0;
		float PhaseCm = 0.f;
		float SpeedCm = 0.f;
		float OutCm = 0.f;
		float LiftCm = 0.f;
		float HalfLengthCm = 0.f; // keeps the nose off the taper where the deck narrows and the parapet closes in
		float YawOffsetDeg = 0.f; // 90 when the kit mesh is modelled along Y instead of X
		FVector2D CenterCm = FVector2D::ZeroVector; // pivot to the model's box centre, in the model's own frame
	};
	TArray<FWLRover> DeckRovers;
	struct FBird { UStaticMeshComponent* Wings[2]; FVector Center; float Radius, Speed, Phase; };
	struct FFlag { TArray<UStaticMeshComponent*> Strips; FVector Top; float Phase; };
	// One vehicle model (25.5, table in WLRoadLife.cpp) per car; Ahead is the vehicle in front in the same lane (23.6)
	struct FCar { UStaticMeshComponent* Body; int32 Crossing; float Dir, S; float LengthCm = 0.f; int32 Ahead = 0; };
	// 23.7 One animal on its path (WLAnimals.h): a loop around Center with half axes Along (Forward) and Across
	// (Right), U in loops plus LifeTime * Speed; or with bCross the line Center +- Right * Across, U 0..1 walked
	// in Tick. Ground holds the ground height at GroundSamples points along the path; Lift raises flyers.
	struct FAnimal
	{
		TArray<UStaticMeshComponent*> Parts;
		int32 Kind = 0;
		bool bCross = false;
		FVector Center, Forward, Right;
		float Along = 0.f, Across = 0.f, Lift = 0.f, PathCm = 1.f, Speed = 0.f, U = 0.f, Dir = 1.f, RoadLo = 0.f, RoadHi = 0.f;
		TArray<float> Ground;
	};
	// 25.5 Vehicle models and car paints, loaded once and kept across Build() calls; false (with a warning)
	// while the models are not imported
	bool ReadyVehicles();
	UStaticMeshComponent* AddVehicle(int32 Model, UMaterialInterface* Paint);
	// Mesh and slot materials by slot name; Paint is used where the model has no paint of its own
	void DressVehicle(UStaticMeshComponent* Body, int32 Model, UMaterialInterface* Paint);
	// Paint for one vehicle: mostly a neutral color, sometimes a bright one
	UMaterialInterface* RandomPaint(FRandomStream& Rng);
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> VehicleMeshes;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> CarPaints;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> ModelPaints; // per model, nullptr = random car paint
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInterface>> SlotMaterials;
	TArray<FBird> Birds;
	TArray<FFlag> Flags;
	TArray<FCar> Cars;
	TArray<FAnimal> Animals;
	float LifeTime = 0.f;
	// Bring birds, flags, cars and animals to their pose at time LifeTime; with a player only near it
	void PoseLife(const FVector* Player);

	// 46.2 One spectator that can swap its baked pose for an animated figure near the rider. Hism and
	// Instance name the place it currently occupies (scale 0 while an animated figure stands there) and
	// Transform restores it. The twin does not copy the HISM's slot materials: it wears its own, tinted per
	// place in UpdateCrowd (CrowdSlotMaterials), so the figures around the rider differ in colour.
	struct FWSpectator
	{
		UHierarchicalInstancedStaticMeshComponent* Hism = nullptr;
		int32 Instance = 0;
		FTransform Transform;
		uint8 Loop = 0;  // a WLCrowd::ELoop, the index into CrowdLoopNames (WLRoadLife.cpp)
		// 96.2: how the baked pose meets the loop, which sets where the animated twin starts (WLCrowd::StartPhase)
		WLCrowd::EStart Start = WLCrowd::EStart::Rest;
		uint8 Figure = 0;  // 87.10: index into the figure set AddSpectators loaded (CrowdMeshes)
		// 46.3: a pedestrian walks a short stretch from its place instead of standing in its stride pose.
		// WalkDir is the pavement's direction at that place (the pose's own yaw is up to 20° off it).
		bool bWalk = false;
		FVector WalkDir = FVector::ForwardVector;
		int32 WalkGroup = INDEX_NONE; // 87.10: the sidewalk group this walker belongs to (shared walk clock)
		// 46.4: which of the three head shapes this figure wears (the code in the mesh's colour attribute:
		// 0.25 cap, 0.5 beanie, 0.75 long hair); the material hides the other two
		float Head = 1.f;
		// 96.3: a sign holder's card. While the animated twin stands here the card follows its hands
		// (MoveCrowd); CardRest is where it hangs at the baked pose (relative to the road), restored on release
		UStaticMeshComponent* Card = nullptr;
		FTransform CardRest;
	};
	TArray<FWSpectator> Spectators;
	// The spectators' places in one plain array: the search walks it every quarter second and has no use
	// for the rest of the record
	TArray<FVector> CrowdPlaces;
	// Pool of skeletal figures, one per place in reach; CrowdShown holds the spectator index each pool
	// slot currently stands in, INDEX_NONE while free. The loops and meshes are loaded once.
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> CrowdPool;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMesh>> CrowdMeshes; // one per figure: the nine Sketchfab ones or male, female (87.10)
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequence>> CrowdLoops;  // the first figure's loops (CrowdLoopNames), then the next's
	// 87.10: the Sketchfab figures' slot materials by slot name, shared by their baked poses and animated twins
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInterface>> PackMaterials;
	// Eight materials per pool slot (skin, shirt, trousers, shoes, hair, eye, iris, cap): a twin wears its own
	// colours instead of copying the pose mesh it replaced, which would give every figure of one pose the
	// same clothes
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> CrowdSlotMaterials;
	TArray<int32> CrowdShown;
	// 46.3: how far a figure has slid onto its stretch, 0 at the moment the pool takes its place. It starts where
	// the baked pose stood, so wherever the pool edge lies the swap is a short slide, never a jump
	TArray<float> CrowdFadeIn;
	// 96.4: each slot's anim time in the last frame (a smaller one now means the loop wrapped through its rest
	// frame, the seam where it may switch loops) and how far (deg) its body has turned from the baked heading
	// towards the rider
	TArray<float> CrowdLoopT;
	TArray<float> CrowdYaw;
	// Seconds since the crowd was last matched to the rider's place
	float CrowdClock = 0.f;
	// 87.10: seconds each pool slot's pedestrian has been walking since the pool took its place; drives its stretch
	// from half way along it to just short of its end, where it stands (MoveCrowd)
	TArray<float> CrowdWalkTime;
	// Distance at which the pool hands a place back (46.3): in a dense crowd it fills long before the full
	// reach, and a walker dropped there would jump the length of its stretch. Measured from the crowd of the
	// world once at build (AddSpectators); WLCrowd::ReachCm where the pool never fills.
	float CrowdReachCm = 0.f;
	// 53.2: figures taken into the pool since the last line, how many of those places came back within five
	// seconds (a flap — the figure the rider saw was replaced by itself), and when the line was written
	int32 CrowdSwaps = 0;
	int32 CrowdRetakes = 0;
	int32 CrowdSwitches = 0; // 96.4: loop switches at the seam since the last line (MoveCrowd)
	// When the pool last took each place (the time of the take, not of its release). A time stamp rather than
	// a set per window, so a place that was taken, released and taken again across a line boundary still
	// counts as the flap it is
	TMap<int32, double> CrowdTakenAt;
	double CrowdSwapLogAt = 0.0;
	// Puts animated figures in the pool where the rider is and hands the rest back (46.2); without a rider
	// (null) every place gets its baked pose. 96.4: Forward is the rider's heading (road space), for ReactLoop
	void UpdateCrowd(const FVector* Player, const FVector& Forward);
	// 46.3 Moves the walking twins along their stretch; runs every frame, the pool is matched only four
	// times a second (an update at that rate would show as stutter)
	void MoveCrowd(const FVector* Player, const FVector& Forward, float DeltaSeconds);
	// 46.3 How open a pedestrian's walk still is: 1 at the place, 0 where the baked pose takes over. The pool
	// hands a place back only at 0, so the swap is never a jump
	float CrowdWalkFade(const FVector& Place, const FVector& Player) const;
	// Cross street at this place of the lap (half width plus MarginCm)?
	bool IsAtCrossStreet(float DistanceCm, float MarginCm) const;
	float CrossStreetCm(int32 Index) const;
	// Harbor basin: position along the lap and laterally (cm, right > 0)
	static constexpr float HarborHalfCm = 5000.f;
	float HarborNearCm() const { return (RoadWidthM * 0.5f + 10.f) * 100.f; }
	float HarborFarCm() const { return HarborNearCm() + 6000.f; }
	// Fixed structures (ruin, rock) as instances, Scatter places them with the decor; KeepOut: (X, Y, radius) in cm without decor
	TMap<UStaticMesh*, TArray<FTransform>> Structures;
	TArray<FVector> KeepOut;
	// Same as KeepOut, but ground cover may still grow there: a clearing around a landmark loses trees and
	// shrubs, not the grass and ferns that make it read as a jungle gap instead of mown lawn
	TArray<FVector> SoftKeepOut;
	void Scatter();
	void BuildSamples();

	// 95.3: the street-facing face of a scattered building, as Scatter() placed it: the face centre on the
	// ground, the road's yaw (for a board's thin axis) and the face normal's yaw (for a decal's projection)
	struct FWLBuildingWall
	{
		FVector Face = FVector::ZeroVector;
		float RoadYaw = 0.f;
		float NormalYaw = 0.f;
	};
	TArray<FWLBuildingWall> BuildingWalls;

	// Nearest point of the road to a location (2D)
	struct FNearest
	{
		float Distance = 0.f;   // horizontal, cm
		float RoadZ = 0.f;      // road height there
		float SmoothZ = 0.f;    // 60.3 height without the jump at a nearest-sample border, = RoadZ unless shaped
		float Signed = 0.f;     // > 0 right of the road
		float Along = 0.f;      // position along the course, cm
	};
	FNearest FindNearest(const FVector2D& Location) const;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USplineComponent> Spline;

	// Road points every 2 m, for fast distance queries
	TArray<FVector> Samples;
	TArray<FVector> SampleRights;
	float SampleStep = 0.f;
	FVector2D NoiseOffset = FVector2D::ZeroVector;
	TArray<FVector2D> PassProfile; // (radius, height) in cm, ascending by radius

	// Network of spline points and edges; DefaultRoute is the lap of the active route
	FWLRoadNetwork Network;
	TArray<int32> DefaultRoute;
	TArray<int32> LeadInRoute;
	TArray<FWLRoute> Routes;
	int32 ActiveRoute = 0;
	TArray<FWLRoadEdgePath> EdgePaths; // parallel to Network.Edges

	// Side paths: one spline each, nodes of the ends in the main lap, points for decor exclusion
	UPROPERTY(Transient)
	TArray<TObjectPtr<USplineComponent>> BranchSplines;
	TArray<FIntPoint> BranchNodeIndices;
	TArray<int32> BranchEdgeStarts; // first network edge per side path, parallel to BranchSplines
	TArray<FString> BranchRouteNames; // route name per side path, parallel to BranchSplines (empty = "Nebenweg N")
	TArray<FVector> BranchSamples;
	TArray<FIntPoint> BranchSampleRanges; // (start, count) per side path in BranchSamples, parallel to BranchSplines

	// Crossing of two side paths: the intersection lies in both splines (same point, same height)
	// and becomes a shared node in the network where one can turn onto the other road
	struct FWLBranchCrossing
	{
		int32 BranchA = INDEX_NONE;
		int32 PointA = INDEX_NONE;
		int32 BranchB = INDEX_NONE;
		int32 PointB = INDEX_NONE;
		FVector Location = FVector::ZeroVector; // the same point in both splines so that the network has one node
	};
	TArray<FWLBranchCrossing> BranchCrossings;
	TArray<int32> BranchCrossingNodes; // shared network node per crossing, parallel to BranchCrossings
	// Half length of the junction area along road A, from the crossing angle
	float JunctionHalfCm(const FWLBranchCrossing& Crossing) const;
	// Crosswalks, curb and traffic lights at every junction
	void AddJunctionFurniture();
	// 87.4/91.3: one DrainMesh cover in the middle of the right lane at distance D, tilted with the grade, rim half a
	// centimetre proud of the asphalt; false (nothing placed) on a bridge
	bool AddManhole(float DistanceCm);
	// 91.4: paint and chalk on the asphalt up to EndCm: give-way teeth where a paved side path joins, bike
	// pictograms in the city lanes, chalked words on the climbs
	void AddRoadMarkings(float EndCm);
	// Decor clearance to the side paths; ExcludeBranch skips one road (scattering along that road itself) and
	// checks it with ExcludeRadiusCm instead, so only its asphalt is excluded.
	bool NearBranch(const FVector& Location, float RadiusCm, int32 ExcludeBranch = INDEX_NONE, float ExcludeRadiusCm = 0.f) const;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BaseMaterial;

	UPROPERTY(VisibleAnywhere, Category = "Terrain")
	TObjectPtr<AActor> Landscape;
};
