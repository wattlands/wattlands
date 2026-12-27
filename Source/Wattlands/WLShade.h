#pragma once

#include "CoreMinimal.h"

// 126.3: is a point of the road in the shade? Nothing AWLRoad builds has a collision, so a line trace finds neither trees nor
// houses; instead their hulls lie in a grid of cells and a ray towards the sun is tested against those on its way.
// ponytail: hulls instead of leaves and walls: a crown is an ellipsoid of even density, a stepped tower its box, and what moves is left
// out; a trace against distance fields if a place reads wrong
namespace WLShade
{
	constexpr float CellCm = 3200.f;
	constexpr float MinRadiusCm = 150.f;    // smaller things throw no shade a rider rides in
	constexpr float MaxRadiusCm = 30000.f;  // the backdrop mountains: their box says nothing about their slopes
	constexpr float ReachCm = 40000.f;      // how far away the caster of a shadow may stand
	constexpr float CrownWidth = 0.8f;      // of the box of a tree: the crown, and the share of the height it takes from the top
	constexpr float CrownHeight = 0.65f;
	constexpr float DenseCm = 800.f;        // this much crown on the way to the sun makes shade: two firs in a row, or the middle of a big tree

	struct FCaster
	{
		FVector3f Center;
		FQuat4f Rotation;
		FVector3f Half;
		bool bCrown = false;
	};

	struct FCasters
	{
		TArray<FCaster> Casters;
		TMap<FIntPoint, TArray<int32>> Cells;
		float TopZ = -UE_BIG_NUMBER;

		void Reset() { *this = FCasters(); }

		static FIntPoint Cell(double X, double Y) { return FIntPoint(FMath::FloorToInt32(X / CellCm), FMath::FloorToInt32(Y / CellCm)); }

		// Box: the bounds of the mesh, At: where the instance stands. bCrown: a tree
		void Add(const FBox& Box, const FTransform& At, bool bCrown)
		{
			FVector Half = Box.GetExtent() * At.GetScale3D().GetAbs();
			const double Radius = Half.Size();
			if (Radius < MinRadiusCm || Radius > MaxRadiusCm)
			{
				return;
			}
			FVector Center = At.TransformPosition(Box.GetCenter());
			if (bCrown)
			{
				Center += At.GetRotation().GetUpVector() * Half.Z * (1.f - CrownHeight);
				Half *= FVector(CrownWidth, CrownWidth, CrownHeight);
			}
			const FBox World = FBox(-Half, Half).TransformBy(FTransform(At.GetRotation(), Center));
			TopZ = FMath::Max(TopZ, float(World.Max.Z));
			const int32 Index = Casters.Add({ FVector3f(Center), FQuat4f(At.GetRotation()), FVector3f(Half), bCrown });
			const FIntPoint From = Cell(World.Min.X, World.Min.Y), To = Cell(World.Max.X, World.Max.Y);
			for (int32 X = From.X; X <= To.X; ++X)
			{
				for (int32 Y = From.Y; Y <= To.Y; ++Y)
				{
					Cells.FindOrAdd(FIntPoint(X, Y)).Add(Index);
				}
			}
		}

		// How much of the ray (Dir normalized) runs through the caster, in cm; a wall counts as DenseCm
		static float Depth(const FCaster& Caster, const FVector& From, const FVector& Dir)
		{
			// in units of the half size: the hull is the unit cube or the unit ball
			const FVector3f P = Caster.Rotation.UnrotateVector(FVector3f(From - FVector(Caster.Center))) / Caster.Half;
			const FVector3f D = Caster.Rotation.UnrotateVector(FVector3f(Dir)) / Caster.Half;
			if (Caster.bCrown)
			{
				const float A = D.SizeSquared(), B = FVector3f::DotProduct(P, D), C = P.SizeSquared() - 1.f;
				const float Root = B * B - A * C;
				if (Root <= 0.f)
				{
					return 0.f;
				}
				const float Enter = (-B - FMath::Sqrt(Root)) / A, Leave = (-B + FMath::Sqrt(Root)) / A;
				return FMath::Max(Leave - FMath::Max(Enter, 0.f), 0.f);
			}
			float Near = -UE_BIG_NUMBER, Far = UE_BIG_NUMBER;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				if (FMath::Abs(D[Axis]) < 1e-9f)
				{
					if (FMath::Abs(P[Axis]) > 1.f)
					{
						return 0.f;
					}
					continue;
				}
				const float T0 = (-1.f - P[Axis]) / D[Axis], T1 = (1.f - P[Axis]) / D[Axis];
				Near = FMath::Max(Near, FMath::Min(T0, T1));
				Far = FMath::Min(Far, FMath::Max(T0, T1));
			}
			// From inside the box: a gate, a bridge tower, a yard. Its hull is hollow there and says nothing
			return Near > 0.f && Near <= Far ? DenseCm : 0.f;
		}

		// ToSun: from the ground towards the sun, normalized
		bool Blocked(const FVector& From, const FVector& ToSun) const
		{
			if (Casters.IsEmpty() || ToSun.Z <= 0.f || From.Z >= TopZ)
			{
				return false;
			}
			const FVector2D Flat(ToSun);
			const double Slope = Flat.Size(); // way over ground per cm of the ray
			const double Reach = FMath::Min(double(ReachCm), (TopZ - From.Z) / ToSun.Z * Slope);
			FIntPoint At = Cell(From.X, From.Y);
			// The cells the ray crosses, one after the other: way over ground to the next line in X and in Y
			const FVector2D Dir = Slope > 1e-6 ? Flat / Slope : FVector2D(1.0, 0.0);
			const auto ToLine = [](double P, int32 C, double D)
			{
				return FMath::Abs(D) < 1e-9 ? double(UE_BIG_NUMBER) : ((D > 0.0 ? C + 1 : C) * double(CellCm) - P) / D;
			};
			double NextX = ToLine(From.X, At.X, Dir.X), NextY = ToLine(From.Y, At.Y, Dir.Y);
			const double StepX = CellCm / FMath::Max(FMath::Abs(Dir.X), 1e-9), StepY = CellCm / FMath::Max(FMath::Abs(Dir.Y), 1e-9);
			float Crown = 0.f;
			TArray<int32, TInlineAllocator<16>> Counted; // a crown can lie in several cells
			for (double Way = 0.0; Way <= Reach;)
			{
				if (const TArray<int32>* Here = Cells.Find(At))
				{
					for (const int32 Index : *Here)
					{
						const float Through = Depth(Casters[Index], From, ToSun);
						if (Through > 0.f && !Counted.Contains(Index))
						{
							Counted.Add(Index);
							Crown += Through;
							if (Crown >= DenseCm)
							{
								return true;
							}
						}
					}
				}
				if (NextX < NextY)
				{
					Way = NextX;
					NextX += StepX;
					At.X += Dir.X > 0.0 ? 1 : -1;
				}
				else
				{
					Way = NextY;
					NextY += StepY;
					At.Y += Dir.Y > 0.0 ? 1 : -1;
				}
			}
			return false;
		}
	};
}
