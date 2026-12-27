#pragma once

#include "CoreMinimal.h"

// 107.3: the meadow ring, dense grass only around the camera. The world is cut into square cells; the ring keeps
// Side x Side of them, and a cell always lands in the same slot (its coordinates modulo Side). When the camera moves
// on, only the slots whose cell changed are filled anew, so nothing is added or removed. Pure logic, the road
// (WLRoadMeadow.cpp) turns it into instances.
namespace WLMeadow
{
	inline constexpr float CellCm = 500.f;

	// Radius in m per detail level, 0 = no ring
	inline float RadiusM(int32 Detail)
	{
		return Detail >= 4 ? 32.f : Detail == 3 ? 22.f : 0.f;
	}

	// The jungle has no frame time left (23 fps at level 4), the desert, the ice and the cities no meadow
	inline bool HasMeadow(const FString& Map)
	{
		for (const TCHAR* World : { TEXT("Alps"), TEXT("Stelvio"), TEXT("Sella"), TEXT("Villages"), TEXT("Coast") })
		{
			if (Map.Contains(World))
			{
				return true;
			}
		}
		return false;
	}

	// Rock and snow (or, on the coast, sand) are painted by the ground material: no grass there. SnowSign 1: snow above
	// SnowM, -1: sand below it
	inline bool Grows(float NormalZ, float HeightM, float RockZ, float SnowM, float SnowSign)
	{
		return NormalZ >= RockZ && (HeightM - SnowM) * SnowSign <= -1.f;
	}

	// 122: share of the tufts that stand high up, where the ground turns to scree: 1 below StartM, a quarter from StartM + BlendM on
	inline float HighShare(float HeightM, float StartM, float BlendM)
	{
		return 1.f - 0.75f * FMath::Clamp((HeightM - StartM) / FMath::Max(BlendM, 1.f), 0.f, 1.f);
	}

	// 113.2: share of lawn 0..1 for the baked "Lawn" layer of the City. The park is all lawn, the paved stretches have
	// none from the kerb to behind the houses, everywhere else patches cover about a quarter of the paving.
	// Sections are fractions of the lap; one that starts at 0 or ends at 1 runs through the start line without a fade
	inline float LawnWeight(float AlongM, float DistanceM, float LengthM, const FVector2D& Park, TConstArrayView<FVector2D> Paved)
	{
		const auto Inside = [&](const FVector2D& Section, float ReachM, float FadeM)
		{
			const float Begin = Section.X <= 0.f ? FadeM : AlongM - Section.X * LengthM;
			const float End = Section.Y >= 1.f ? FadeM : Section.Y * LengthM - AlongM;
			return FMath::SmoothStep(0.f, FadeM, FMath::Min(Begin, End)) * (1.f - FMath::SmoothStep(ReachM, ReachM + FadeM, DistanceM));
		};
		float Weight = 0.25f;
		for (const FVector2D& Section : Paved)
		{
			Weight *= 1.f - Inside(Section, 60.f, 30.f);
		}
		return FMath::Lerp(Weight, 1.f, Inside(Park, 350.f, 50.f));
	}

	struct FRing
	{
		int32 Side = 0;
		float RadiusCm = 0.f;
		TArray<FIntPoint> Cells; // the cell each slot shows; an empty slot holds MAX_int32

		void Init(float Radius)
		{
			RadiusCm = Radius * 100.f;
			Side = 2 * FMath::CeilToInt(Radius * 100.f / CellCm) + 1;
			Cells.Init(FIntPoint(MAX_int32, MAX_int32), Side * Side);
		}

		static FIntPoint CellAt(const FVector2D& At)
		{
			return FIntPoint(FMath::FloorToInt(At.X / CellCm), FMath::FloorToInt(At.Y / CellCm));
		}

		int32 Slot(const FIntPoint& Cell) const
		{
			const auto Mod = [this](int32 V) { return ((V % Side) + Side) % Side; };
			return Mod(Cell.X) * Side + Mod(Cell.Y);
		}

		bool Reaches(const FVector2D& At, const FIntPoint& Cell) const
		{
			const FVector2D Low = FVector2D(Cell) * CellCm;
			return FVector2D::DistSquared(At, FVector2D::Clamp(At, Low, Low + CellCm)) < FMath::Square(RadiusCm);
		}

		// The cells around At that are not in their slot yet, nearest first, at most MaxCells; they count as filled.
		// Only the disc counts, the corners of the square would be drawn sunk in the ground: Gone gets their slots
		TArray<FIntPoint> Claim(const FVector2D& At, int32 MaxCells, TArray<int32>& Gone)
		{
			TArray<FIntPoint> Missing;
			const FIntPoint Middle = CellAt(At);
			const int32 Half = Side / 2;
			for (int32 X = -Half; X <= Half; ++X)
			{
				for (int32 Y = -Half; Y <= Half; ++Y)
				{
					const FIntPoint Cell = Middle + FIntPoint(X, Y);
					FIntPoint& Shown = Cells[Slot(Cell)];
					if (!Reaches(At, Cell))
					{
						if (Shown.X != MAX_int32)
						{
							Gone.Add(Slot(Cell));
							Shown = FIntPoint(MAX_int32, MAX_int32);
						}
					}
					else if (Shown != Cell)
					{
						Missing.Add(Cell);
					}
				}
			}
			Missing.Sort([&Middle](const FIntPoint& A, const FIntPoint& B) { return (A - Middle).SizeSquared() < (B - Middle).SizeSquared(); });
			Missing.SetNum(FMath::Min(Missing.Num(), MaxCells));
			for (const FIntPoint& Cell : Missing)
			{
				Cells[Slot(Cell)] = Cell;
			}
			return Missing;
		}
	};
}
