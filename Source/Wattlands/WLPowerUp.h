#pragma once

#include "CoreMinimal.h"

// Power-ups: picked up at arches, activated with the space bar, effect for a few seconds.
// ponytail: fixed order per arch instead of random; invisibility is only visual (the rider is hidden),
// bots and other riders do not react to it.
enum class EWLPowerUp : uint8
{
	None,
	Feather,      // lighter on climbs
	Aero,         // less air resistance
	Draft,        // strongest air-resistance bonus
	Invisible,    // rider hidden
	Count,
};

namespace WLPowerUp
{
	inline const TCHAR* Name(EWLPowerUp PowerUp)
	{
		switch (PowerUp)
		{
		case EWLPowerUp::Feather: return TEXT("Feder");
		case EWLPowerUp::Aero: return TEXT("Aero-Helm");
		case EWLPowerUp::Draft: return TEXT("Windschatten-Boost");
		case EWLPowerUp::Invisible: return TEXT("Unsichtbarkeit");
		default: return TEXT("");
		}
	}

	inline float Duration(EWLPowerUp PowerUp)
	{
		switch (PowerUp)
		{
		case EWLPowerUp::Feather: return 20.f;
		case EWLPowerUp::Aero: return 20.f;
		case EWLPowerUp::Draft: return 30.f;
		case EWLPowerUp::Invisible: return 10.f;
		default: return 0.f;
		}
	}

	inline FLinearColor Color(EWLPowerUp PowerUp)
	{
		switch (PowerUp)
		{
		case EWLPowerUp::Feather: return FLinearColor(0.55f, 0.85f, 1.f);
		case EWLPowerUp::Aero: return FLinearColor(0.15f, 0.4f, 1.f);
		case EWLPowerUp::Draft: return FLinearColor(1.f, 0.16f, 0.03f); // 113.1: was yellow
		case EWLPowerUp::Invisible: return FLinearColor(0.7f, 0.4f, 1.f);
		default: return FLinearColor::White;
		}
	}

	// Fractions of the lap where an arch stands (each arch gives a different kind)
	inline const TArray<float>& GateFractions()
	{
		static const TArray<float> Fractions = { 0.2f, 0.4f, 0.6f, 0.8f };
		return Fractions;
	}

	// Arch i gives the i-th kind in fixed order
	inline EWLPowerUp ForGate(int32 Index)
	{
		return Index >= 0 && Index < static_cast<int32>(EWLPowerUp::Count) - 1
			? static_cast<EWLPowerUp>(Index + 1) : EWLPowerUp::None;
	}

	// Effect on mass and air resistance; invisibility changes neither
	inline void Apply(EWLPowerUp PowerUp, float& MassKg, float& CdA)
	{
		switch (PowerUp)
		{
		case EWLPowerUp::Feather: MassKg *= 0.8f; break;
		case EWLPowerUp::Aero: CdA *= 0.75f; break;
		case EWLPowerUp::Draft: CdA *= 0.6f; break;
		default: break;
		}
	}
}
