#pragma once

#include "CoreMinimal.h"

// 113.2: closed rows of houses (FWLScatterLayer::bClosedRow), the pure geometry behind AWLRoad::Scatter
struct WLHouseRow
{
	// Distance along the road at which the front line lies WantCm away from where it is at FromCm, measured straight:
	// on the inside of a bend the fronts are shorter than the road's middle and on the outside longer, so houses set
	// by the road's own distance would overlap or gape. FrontAt(DistanceCm) gives the front line as FVector2D.
	template <typename FrontType>
	static float Ahead(const FrontType& FrontAt, float FromCm, float WantCm)
	{
		const FVector2D From = FrontAt(FromCm);
		float Step = WantCm;
		for (int32 i = 0; i < 4; ++i) // the error shrinks with the bend per house, four rounds end below a centimetre
		{
			Step *= WantCm / FMath::Max(FVector2D::Distance(From, FrontAt(FromCm + Step)), 1.0);
		}
		return FromCm + Step;
	}

	// Does a keep-out circle reach into the house? Center in the house's frame: X along the row, Y towards the street.
	// Circles centred in front of the house belong to the kerb (crowd, boards, lamps) and the front stays clear of them
	// by its offset; a tree gives way to them, a house would leave a gap in the row at every group of spectators
	static bool Blocked(const FVector2D& Center, float RadiusCm, const FVector2D& Half)
	{
		return Center.Y <= Half.Y
			&& FVector2D(FMath::Max(FMath::Abs(Center.X) - Half.X, 0.0), FMath::Max(FMath::Abs(Center.Y) - Half.Y, 0.0)).Size() < RadiusCm;
	}

	// 121.4: do two houses stand in each other? Turned rectangles: middle, unit vector of the X side, half sizes
	static bool Overlap(const FVector2D& MiddleA, const FVector2D& AxisA, const FVector2D& HalfA,
		const FVector2D& MiddleB, const FVector2D& AxisB, const FVector2D& HalfB)
	{
		const FVector2D Between = MiddleB - MiddleA;
		const FVector2D SideA(-AxisA.Y, AxisA.X), SideB(-AxisB.Y, AxisB.X);
		for (const FVector2D& Axis : { AxisA, SideA, AxisB, SideB }) // apart along one of the four sides = apart
		{
			const auto Reach = [&](const FVector2D& X, const FVector2D& Y, const FVector2D& Half)
			{
				return Half.X * FMath::Abs(FVector2D::DotProduct(X, Axis)) + Half.Y * FMath::Abs(FVector2D::DotProduct(Y, Axis));
			};
			if (FMath::Abs(FVector2D::DotProduct(Between, Axis)) >= Reach(AxisA, SideA, HalfA) + Reach(AxisB, SideB, HalfB))
			{
				return false;
			}
		}
		return true;
	}

	// 121.4: how far a point lies outside a turned rectangle, 0 inside
	static float Distance(const FVector2D& Point, const FVector2D& Middle, const FVector2D& Axis, const FVector2D& Half)
	{
		const FVector2D Rel = Point - Middle;
		return FVector2D(FMath::Max(FMath::Abs(FVector2D::DotProduct(Rel, Axis)) - Half.X, 0.0),
			FMath::Max(FMath::Abs(FVector2D::CrossProduct(Axis, Rel)) - Half.Y, 0.0)).Size();
	}
};
