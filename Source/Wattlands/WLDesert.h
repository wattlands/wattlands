#pragma once

#include "CoreMinimal.h"

// 123: pure functions of the Desert: level places, canyon and red soil of the ground, the names WLRoadDesert.cpp and
// AWLRoad::TerrainHeight share. Lengths in cm
namespace WLDesert
{
	// Level place: 1 inside the ellipse with these half axes, 0 from RimCm outside it on
	inline float FlatMask(const FVector2D& Local, const FVector2D& HalfCm, float RimCm)
	{
		const double E = FMath::Sqrt(FMath::Square(Local.X / HalfCm.X) + FMath::Square(Local.Y / HalfCm.Y));
		return 1.f - FMath::SmoothStep(0.f, FMath::Max(RimCm, 1.f), static_cast<float>((E - 1.0) * HalfCm.GetMin()));
	}

	// How far the ground beside the road is lifted to the plateau of the canyon: over 60 m at both ends, from 7 m beside the
	// asphalt to 15 m, and out again from 60 to 140 m off the middle of the road
	inline float CanyonMask(float AlongCm, float StartCm, float EndCm, float SignedCm, float HalfRoadCm)
	{
		const float Side = FMath::Abs(SignedCm);
		return FMath::SmoothStep(0.f, 6000.f, AlongCm - StartCm) * FMath::SmoothStep(0.f, 6000.f, EndCm - AlongCm)
			* FMath::SmoothStep(HalfRoadCm + 700.f, HalfRoadCm + 1500.f, Side) * (1.f - FMath::SmoothStep(6000.f, 14000.f, Side));
	}

	// Share of red soil by section of the lap (X from, Y to, Z how much), blended over 150 m at the borders and at the start
	inline float SoilFactor(const TArray<FVector>& Sections, float Fraction, float LapCm)
	{
		const double Half = 7500.0 / FMath::Max(LapCm, 1.f);
		double Factor = 0.0;
		for (const FVector& S : Sections)
		{
			for (const double Lap : { -1.0, 0.0, 1.0 })
			{
				const double At = Fraction + Lap;
				Factor += S.Z * (FMath::SmoothStep(S.X - Half, S.X + Half, At) - FMath::SmoothStep(S.Y - Half, S.Y + Half, At));
			}
		}
		return static_cast<float>(Factor);
	}

	// Red soil in the hollows between the dunes (Crest2: square of the crest line, 1 on top), none on a salt pan (Pan 0..1),
	// damp and closed at the bank of a pond (BankCm from the waterline, negative in the water)
	inline float SoilWeight(float Crest2, float Factor, float Pan, float BankCm)
	{
		const float Dry = FMath::Clamp(0.9f * (1.f - FMath::SmoothStep(0.35f, 0.75f, Crest2)) * Factor, 0.f, 1.f) * (1.f - Pan);
		return FMath::Max(Dry, 1.f - FMath::SmoothStep(400.f, 700.f, BankCm));
	}
}
