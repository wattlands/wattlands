#pragma once

#include "CoreMinimal.h"

// 122: the real ground under a recorded pass (AWLRoad::ReliefDm, from Scripts/dem.py) and the level pads of its houses.
// Pure logic, TerrainHeight puts it together.
namespace WLRelief
{
	// Height in cm at a map point in cm, bilinear between the grid points and clamped at the edges of the grid
	inline float HeightCm(TConstArrayView<int32> Dm, int32 Columns, const FVector2D& OriginM, float StepM, const FVector2D& Location)
	{
		const int32 Rows = Columns > 1 ? Dm.Num() / Columns : 0;
		if (Rows < 2)
		{
			return 0.f;
		}
		const double X = FMath::Clamp((Location.X * 0.01 - OriginM.X) / StepM, 0.0, Columns - 1.0);
		const double Y = FMath::Clamp((Location.Y * 0.01 - OriginM.Y) / StepM, 0.0, Rows - 1.0);
		const int32 I = FMath::Min(static_cast<int32>(X), Columns - 2), J = FMath::Min(static_cast<int32>(Y), Rows - 2);
		const auto At = [&](int32 Column, int32 Row) { return static_cast<double>(Dm[Row * Columns + Column]); };
		return static_cast<float>(FMath::BiLerp(At(I, J), At(I + 1, J), At(I, J + 1), At(I + 1, J + 1), X - I, Y - J) * 10.0);
	}

	// Share of the relief at a point: 1 everywhere without a fade; with one the grid is a patch in the old ground, and the
	// share runs out from 1 to 0 over FadeM inside its edges
	inline float Weight(int32 Num, int32 Columns, const FVector2D& OriginM, float StepM, float FadeM, const FVector2D& Location)
	{
		if (FadeM <= 0.f || Columns < 2)
		{
			return 1.f;
		}
		const FVector2D In = Location * 0.01 - OriginM;
		const FVector2D Size((Columns - 1) * StepM, (Num / Columns - 1) * StepM);
		return FMath::SmoothStep(0.f, FadeM, static_cast<float>(FMath::Min(FMath::Min(In.X, Size.X - In.X), FMath::Min(In.Y, Size.Y - In.Y))));
	}

	// How deep the landscape sinks under the backdrop, which shows the same ground: 0 up to FromM beside the road, 40 m from ToM on
	inline float SinkCm(float DistanceM, float FromM, float ToM)
	{
		return 4000.f * FMath::SmoothStep(FromM, ToM, DistanceM);
	}

	// Weight of a road sample for the correction from the relief to the road, D2 in cm^2: as FindNearest smooths the road
	inline double SampleWeight(double D2)
	{
		return 1.0 / FMath::Square(D2 + 25000000.0);
	}
	// ... and of "no correction", so that it is gone about 400 m from every road
	inline double FarWeight()
	{
		return SampleWeight(40000.0 * 40000.0);
	}

	// Share of a level pad at a point: 1 on the box, 0 from EdgeCm outside it on
	inline float PadMask(const FVector2D& Location, const FVector2D& Middle, float YawDeg, const FVector2D& HalfCm, float EdgeCm)
	{
		const FVector2D Rel = (Location - Middle).GetRotated(-YawDeg);
		const float Over = static_cast<float>(FVector2D(FMath::Max(FMath::Abs(Rel.X) - HalfCm.X, 0.0), FMath::Max(FMath::Abs(Rel.Y) - HalfCm.Y, 0.0)).Size());
		return 1.f - FMath::SmoothStep(0.f, FMath::Max(EdgeCm, 1.f), Over);
	}
}
