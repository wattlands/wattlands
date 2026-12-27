#pragma once

#include "CoreMinimal.h"

// 122: the ground under and between the legs of a recorded pass, on the grid of the baked landscape. The landscape is a net
// of triangles 4 m wide: a grid point beside the road can lie metres higher on a steep slope, and the triangle from there
// down to the shelf cut through the asphalt. So the corners of every triangle that reaches under the road take their
// height from the road and not from the slope. Pure logic; AWLRoad::TerrainHeight asks it first, so everything that is
// placed by TerrainHeight stands on the same ground that is baked.
struct FWLRoadBed
{
	// The triangle of the baked landscape over a point: grid points and their weights. The diagonal of a quad runs from
	// (0,0) to (1,1), see AWLRoad::LandscapeHeight
	struct FTriangle
	{
		FIntPoint Corner[3];
		double Weight[3];
	};

	static FTriangle Triangle(const FVector2D& Location, const FVector2D& Origin, double Quad)
	{
		const FVector2D Grid = (Location - Origin) / Quad;
		const FIntPoint Key(FMath::FloorToInt32(Grid.X), FMath::FloorToInt32(Grid.Y));
		const double U = Grid.X - Key.X, V = Grid.Y - Key.Y;
		const bool bRight = U >= V;
		return { { Key, FIntPoint(Key.X + (bRight ? 1 : 0), Key.Y + (bRight ? 0 : 1)), FIntPoint(Key.X + 1, Key.Y + 1) },
			{ 1.0 - FMath::Max(U, V), FMath::Abs(U - V), FMath::Min(U, V) } };
	}

	FVector2D OriginCm = FVector2D(0.0, 0.0);
	double QuadCm = 400.0;
	TMap<FIntPoint, float> Points; // the grid points the road holds and their height in cm
	TArray<FVector> Road;          // samples of the road about 2 m apart
	TMap<FIntPoint, TArray<int32>> Cells; // and which of them lie in a cell
	static constexpr double CellCm = 2000.0;

	void SetRoad(const TArray<FVector>& Samples, const FVector2D& Origin, double Quad)
	{
		Road = Samples;
		OriginCm = Origin;
		QuadCm = Quad;
		Points.Reset();
		Cells.Reset();
		for (int32 i = 0; i < Road.Num(); ++i)
		{
			Cells.FindOrAdd(FIntPoint(FMath::FloorToInt32(Road[i].X / CellCm), FMath::FloorToInt32(Road[i].Y / CellCm))).Add(i);
		}
	}

	FVector2D Location(const FIntPoint& Point) const { return OriginCm + FVector2D(Point.X, Point.Y) * QuadCm; }

	// Lays the road with HalfCm to each side on the grid, BelowCm under the asphalt. Every spot of the road is a plane that
	// climbs along it, and a grid point takes the lowest plane of the spots in its triangles: between the points the ground
	// is then nowhere above the road. Where two legs share a triangle the lower one wins. Points an earlier call holds
	// stay, so call it for the asphalt first and for the verge after it
	void Hold(double HalfCm, double BelowCm)
	{
		TMap<FIntPoint, float> Found;
		const int32 Across = FMath::Max(1, FMath::CeilToInt32(HalfCm / 50.0));
		for (int32 i = 0; i + 1 < Road.Num(); ++i)
		{
			const FVector2D From(Road[i]);
			const FVector2D Way = FVector2D(Road[i + 1]) - From;
			const double Length = Way.Size();
			if (Length < 1.0)
			{
				continue;
			}
			const FVector2D Along = Way / Length;
			const FVector2D Right(-Along.Y, Along.X);
			const double Climb = (Road[i + 1].Z - Road[i].Z) / Length;
			const int32 Steps = FMath::CeilToInt32(Length / 100.0);
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				for (int32 Lane = -Across; Lane <= Across; ++Lane)
				{
					const FVector2D Spot = From + Along * (Length * Step / Steps) + Right * (HalfCm * Lane / Across);
					const FTriangle Under = Triangle(Spot, OriginCm, QuadCm);
					for (const FIntPoint& Corner : Under.Corner)
					{
						if (!Points.Find(Corner))
						{
							const float Z = static_cast<float>(Road[i].Z - BelowCm + Climb * FVector2D::DotProduct(Location(Corner) - From, Along));
							float& Point = Found.FindOrAdd(Corner, Z);
							Point = FMath::Min(Point, Z);
						}
					}
				}
			}
		}
		for (const auto& Point : Found)
		{
			Points.Add(Point.Key, Point.Value);
		}
	}

	// Height of the baked triangle over a point if the road holds one of its corners. Slope(Location) is the ground at a
	// corner the road does not hold
	template <typename FSlope>
	bool Height(const FVector2D& At, const FSlope& Slope, float& OutZ) const
	{
		if (Points.IsEmpty())
		{
			return false;
		}
		const FTriangle Over = Triangle(At, OriginCm, QuadCm);
		const float* Held[3] = { Points.Find(Over.Corner[0]), Points.Find(Over.Corner[1]), Points.Find(Over.Corner[2]) };
		if (!Held[0] && !Held[1] && !Held[2])
		{
			return false;
		}
		double Z = 0.0;
		for (int32 i = 0; i < 3; ++i)
		{
			// The bake asks for the grid points themselves: one weight of 1, two of about 0
			Z += Over.Weight[i] < 1e-7 ? 0.0 : Over.Weight[i] * (Held[i] ? *Held[i] : Slope(Location(Over.Corner[i])));
		}
		OutZ = static_cast<float>(Z);
		return true;
	}

	// Height of the road for the slope between EdgeCm and ReachCm beside it: the nearest leg at its edge, between two legs a
	// mean that passes from one to the other. With the nearest sample alone the ground jumped by metres in the middle
	float LegHeight(const FVector2D& At, double EdgeCm, double ReachCm, float NearestZ) const
	{
		const int32 Ring = FMath::CeilToInt32(ReachCm / CellCm);
		const FIntPoint Middle(FMath::FloorToInt32(At.X / CellCm), FMath::FloorToInt32(At.Y / CellCm));
		double SumW = 0.0, SumZ = 0.0;
		for (int32 X = -Ring; X <= Ring; ++X)
		{
			for (int32 Y = -Ring; Y <= Ring; ++Y)
			{
				if (const TArray<int32>* Cell = Cells.Find(FIntPoint(Middle.X + X, Middle.Y + Y)))
				{
					for (const int32 i : *Cell)
					{
						const double D = FVector2D::Distance(At, FVector2D(Road[i]));
						if (D < ReachCm)
						{
							const double W = FMath::Square(FMath::Square((ReachCm - D) / FMath::Max(D - EdgeCm, 1.0)));
							SumW += W;
							SumZ += W * Road[i].Z;
						}
					}
				}
			}
		}
		return SumW > 0.0 ? static_cast<float>(SumZ / SumW) : NearestZ;
	}
};

// 122: how the baked ground lies to a road: at the middle and both edges of the asphalt, every sample
struct FWLRoadGround
{
	static constexpr float DeepCm = 100.f; // so much air under an edge shows
	int32 Num = 0, Over = 0;     // samples, and those with the ground above the asphalt
	int32 EdgeNum = 0, Deep = 0; // edges, and those with more than DeepCm of air under them
	float WorstOverCm = -1e9f, WorstOverAtCm = 0.f, DeepestCm = -1e9f, DeepestAtCm = 0.f;

	// GroundAt(Location) is the height of the baked landscape
	template <typename FGround>
	static FWLRoadGround Measure(const TArray<FVector>& Road, double HalfCm, const FGround& GroundAt)
	{
		FWLRoadGround Out;
		double At = 0.0;
		for (int32 i = 0; i < Road.Num(); ++i)
		{
			const FVector2D Way = (FVector2D(Road[FMath::Min(i + 1, Road.Num() - 1)]) - FVector2D(Road[FMath::Max(i - 1, 0)])).GetSafeNormal();
			At += i > 0 ? (Road[i] - Road[i - 1]).Size() : 0.0;
			for (int32 Side = -1; Side <= 1; ++Side)
			{
				const float Above = static_cast<float>(GroundAt(FVector2D(Road[i]) + FVector2D(-Way.Y, Way.X) * (HalfCm * Side)) - Road[i].Z);
				++Out.Num;
				Out.Over += Above > 0.f ? 1 : 0;
				if (Above > Out.WorstOverCm)
				{
					Out.WorstOverCm = Above;
					Out.WorstOverAtCm = static_cast<float>(At);
				}
				if (Side != 0)
				{
					++Out.EdgeNum;
					Out.Deep += -Above > DeepCm ? 1 : 0;
					if (-Above > Out.DeepestCm)
					{
						Out.DeepestCm = -Above;
						Out.DeepestAtCm = static_cast<float>(At);
					}
				}
			}
		}
		return Out;
	}
};
