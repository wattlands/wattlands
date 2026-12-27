#pragma once

#include "CoreMinimal.h"

// 121.2: the field pattern of the Villages. Estates are square cells of 220 m, each turned by an angle of its own and
// cut into straight strips and plots with grass borders. The ground material draws the same pattern: its twin in HLSL
// is Scripts/ground_fields.py. Only integer hashes, so both sides agree everywhere. Change both together; the points
// in Tests/WLFieldsTest.cpp are read by the selftest of the script.
namespace WLFields
{
	enum class EKind : uint8 { Meadow, Ploughed, Young, Harvested, Maize };

	inline constexpr float EstateM = 220.f;
	inline constexpr float BorderM = 2.f; // a plot starts this far behind its edge, in between grows grass

	struct FPlot
	{
		EKind Kind = EKind::Meadow; // of the whole plot; its border is meadow, see Soil()
		float EdgeM = 0.f;          // to the nearest edge of the plot
		float U = 0.f;              // m across the strips from the middle of the estate
		float V = 0.f;              // m along them
		float WidthM = 0.f;         // of the strip, and the length of the plot
		float LengthM = 0.f;
		FVector2D Along = FVector2D(1.f, 0.f); // direction of the furrows
		FVector2D Middle = FVector2D::ZeroVector; // of the plot in cm; may lie beyond the edge of the estate

		// Is there no meadow here: bare soil, or a crop that is no grass (bBare also counts the young crop as cut)
		bool Bare(bool bCut) const
		{
			return EdgeM > BorderM && Kind != EKind::Meadow && (bCut || Kind != EKind::Young);
		}
	};

	inline uint32 Mix(uint32 H)
	{
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

	inline uint32 Hash(int32 X, int32 Y)
	{
		return Mix(static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u);
	}

	inline FPlot At(const FVector2D& Cm)
	{
		const FVector2D M = Cm * 0.01;
		const int32 IX = FMath::FloorToInt32(M.X / EstateM), IY = FMath::FloorToInt32(M.Y / EstateM);
		const uint32 H = Hash(IX, IY);
		const float Angle = (H & 255u) / 255.f * UE_PI;
		const float C = FMath::Cos(Angle), S = FMath::Sin(Angle);
		const FVector2D Centre((IX + 0.5) * EstateM, (IY + 0.5) * EstateM);
		const FVector2f L(M - Centre);
		FPlot Plot;
		Plot.U = L.X * C + L.Y * S;
		Plot.V = L.Y * C - L.X * S;
		Plot.WidthM = 34.f + 24.f * ((H >> 8) & 255u) / 255.f;
		Plot.LengthM = 90.f + 70.f * ((H >> 16) & 255u) / 255.f;
		const float Us = Plot.U / Plot.WidthM, Vs = Plot.V / Plot.LengthM;
		const float Strip = FMath::FloorToFloat(Us), Part = FMath::FloorToFloat(Vs);
		const uint32 K = Mix(H + static_cast<uint32>(static_cast<int32>(Strip)) * 374761393u
			+ static_cast<uint32>(static_cast<int32>(Part)) * 668265263u) % 100u;
		Plot.Kind = K < 46u ? EKind::Meadow : K < 64u ? EKind::Ploughed : K < 82u ? EKind::Young : K < 92u ? EKind::Harvested : EKind::Maize;
		Plot.EdgeM = FMath::Min3((0.5f - FMath::Abs(Us - Strip - 0.5f)) * Plot.WidthM, (0.5f - FMath::Abs(Vs - Part - 0.5f)) * Plot.LengthM,
			0.5f * EstateM - FMath::Max(FMath::Abs(L.X), FMath::Abs(L.Y)));
		Plot.Along = FVector2D(-S, C);
		Plot.Middle = (Centre + FVector2D(C, S) * ((Strip + 0.5f) * Plot.WidthM) + Plot.Along * ((Part + 0.5f) * Plot.LengthM)) * 100.0;
		return Plot;
	}

	// The rows of the young crop stand on multiples of RowM across the strip
	inline constexpr float RowM = 0.5f;
	inline FVector2D OnRow(const FPlot& Plot, const FVector2D& Cm)
	{
		const float Off = FMath::RoundToFloat(Plot.U / RowM) * RowM - Plot.U;
		return Cm + FVector2D(Plot.Along.Y, -Plot.Along.X) * (Off * 100.f);
	}

	// 121.4: the round of the tractor: up the plot, a half circle, back beside it, a half circle. Along runs from
	// -RunCm/2 to RunCm/2 on the straights, the two of them lie 2 * RadiusCm apart
	struct FRound
	{
		float Along = 0.f, Across = 0.f, YawDeg = 0.f;
	};

	inline FRound RoundAt(float DistanceCm, float RunCm, float RadiusCm)
	{
		const float Turn = UE_PI * RadiusCm;
		float D = FMath::Fmod(DistanceCm, 2.f * (RunCm + Turn));
		D += D < 0.f ? 2.f * (RunCm + Turn) : 0.f;
		const bool bBack = D >= RunCm + Turn;
		D -= bBack ? RunCm + Turn : 0.f;
		FRound At;
		const float Angle = FMath::Max(D - RunCm, 0.f) / RadiusCm;
		At.Along = FMath::Min(D, RunCm) - 0.5f * RunCm + RadiusCm * FMath::Sin(Angle);
		At.Across = -RadiusCm * FMath::Cos(Angle);
		At.YawDeg = FMath::RadiansToDegrees(Angle);
		return bBack ? FRound{ -At.Along, -At.Across, At.YawDeg + 180.f } : At;
	}
}
