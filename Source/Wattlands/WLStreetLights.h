#pragma once

#include "CoreMinimal.h"

// 113.4: the light of the street lamps at night. The lamps are instances of the scatter (some 2,500 in the City), so
// a few point lights without shadows stand in the nearest ones ahead of the rider and fade over as he passes.
// Pure selection and fading; AWLRoad::UpdateLampLights drives the light components.
namespace WLStreetLights
{
	constexpr int32 PoolSize = 8;         // the knob for the cost: lights on screen
	constexpr float Candela = 150.f;      // about 14 lux under the lamp, the moonlight of WLDayNight is 1.6
	constexpr float RadiusCm = 1400.f;    // to the middle of the 14 m road and across the front of the houses
	constexpr float ReachCm = 7000.f;     // a pool of light 70 m ahead is a thin strip, its fade does not show
	constexpr float BehindCm = 1800.f;    // the camera rides behind the bike and still sees the pool of a passed lamp
	constexpr float KeepCm = 600.f;       // a lamp that has a light keeps it until another one is this much nearer
	constexpr float FadeS = 0.8f;
	constexpr float HeadShare = 0.84f;    // where the bulb sits in the height of street_lamp_01 (3.26 of 3.87 m)
	constexpr float RoadwardsCm = 70.f;   // from the post towards the road, or the light would burn out its own lantern
	inline const FLinearColor Color(1.f, 0.6f, 0.42f); // the warm windows and the panes (setup_materials.py LAMP_TINT)

	// The bulb in the space of the mesh
	inline FVector Head(const FBoxSphereBounds& Bounds)
	{
		return Bounds.Origin + FVector(0.f, 0.f, Bounds.BoxExtent.Z * (2.f * HeadShare - 1.f));
	}

	struct FSlot
	{
		int32 Lamp = INDEX_NONE;
		float Level = 0.f; // 0 dark .. 1 full
		bool bWanted = false;
		float Power() const { return Level * Level * (3.f - 2.f * Level); }
	};

	struct FPool
	{
		FSlot Slots[PoolSize];

		// Which lamps get a light: the nearest ones ahead (and just behind). A slot changes its lamp only while it is
		// dark, so no light ever jumps; one that is still fading out makes a new lamp wait for the next match.
		// ponytail: a scan over every lamp four times a second (2,500 distances); a grid if a world gets far more
		void Match(TConstArrayView<FVector> Lamps, const FVector& Player, const FVector& Forward, bool bOn)
		{
			const FVector2D At(Player);
			const FVector2D Ahead = FVector2D(Forward).GetSafeNormal();
			TArray<TPair<double, int32>, TInlineAllocator<64>> Near;
			for (int32 i = 0; bOn && i < Lamps.Num(); ++i)
			{
				const FVector2D To = FVector2D(Lamps[i]) - At;
				const double Distance = To.Size();
				if (Distance < ReachCm && FVector2D::DotProduct(To, Ahead) > -BehindCm)
				{
					const bool bHeld = MakeArrayView(Slots).ContainsByPredicate([i](const FSlot& Slot) { return Slot.Lamp == i; });
					Near.Emplace(Distance - (bHeld ? KeepCm : 0.f), i);
				}
			}
			Near.Sort();
			Near.SetNum(FMath::Min(Near.Num(), PoolSize));
			for (FSlot& Slot : Slots)
			{
				const int32 Found = Near.IndexOfByPredicate([&Slot](const TPair<double, int32>& Lamp) { return Lamp.Value == Slot.Lamp; });
				Slot.bWanted = Found != INDEX_NONE;
				if (Slot.bWanted)
				{
					Near.RemoveAt(Found);
				}
			}
			for (FSlot& Slot : Slots)
			{
				if (!Slot.bWanted && Slot.Level <= 0.f && !Near.IsEmpty())
				{
					Slot.Lamp = Near[0].Value;
					Slot.bWanted = true;
					Near.RemoveAt(0);
				}
			}
		}

		void Fade(float DeltaSeconds)
		{
			for (FSlot& Slot : Slots)
			{
				Slot.Level = FMath::Clamp(Slot.Level + (Slot.bWanted ? DeltaSeconds : -DeltaSeconds) / FadeS, 0.f, 1.f);
			}
		}
	};
}
