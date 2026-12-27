#pragma once

#include "CoreMinimal.h"

// 117: pure logic of the Neon world: its quarters along the lap, the colours of its light, the signs and the light that
// runs along the kerbs. AWLRoad::AddNeon and TickNeon build and drive it.
namespace WLNeon
{
	// 117.1: in riding order; AWLRoad::NeonQuarters holds where the first four end
	enum class EQuarter : uint8 { Canyon, Market, Railway, Canal, Harbour };

	inline EQuarter Quarter(float Fraction, TConstArrayView<float> Ends)
	{
		const float At = FMath::Frac(Fraction);
		for (int32 i = 0; i < FMath::Min(Ends.Num(), 4); ++i)
		{
			if (At < Ends[i])
			{
				return EQuarter(i);
			}
		}
		return EQuarter::Harbour;
	}

	// Share of the parking spots that are taken: none in the light canyon (kerb and glass stay clear) and along
	// the canal; the last stretch before the finish counts as harbour
	inline float ParkedShare(EQuarter Quarter)
	{
		switch (Quarter)
		{
		case EQuarter::Market: return 1.f;
		case EQuarter::Railway:
		case EQuarter::Harbour: return 0.5f;
		default: return 0.f;
		}
	}

	// Pink, cyan, coral, violet, mint. No yellow (user)
	constexpr int32 Colors = 5;
	inline const FLinearColor Palette[Colors] = { FLinearColor(1.f, 0.08f, 0.65f), FLinearColor(0.05f, 0.85f, 1.f),
		FLinearColor(1.f, 0.22f, 0.16f), FLinearColor(0.55f, 0.1f, 1.f), FLinearColor(0.08f, 1.f, 0.55f) };

	// 117.2: one sign of the atlas neon_signs.png (make_neon_signs.py, M_NeonSign)
	constexpr int32 Motifs = 24;      // 8 columns, 3 rows
	constexpr int32 FlickerEvery = 12;
	struct FSign
	{
		int32 Motif = 0;
		int32 Color = 0;
		float Flicker = 0.f; // seed of a sign with a loose contact, 0 = steady
	};
	// Previous: the motif before it in the same row (INDEX_NONE at the start), which never comes twice in a row
	inline FSign Sign(uint32 Index, int32 Previous)
	{
		const uint32 Hash = MurmurFinalize32(Index + 0x117u);
		FSign Out;
		Out.Motif = Previous < 0 ? Hash % Motifs : (Previous + 1 + Hash % (Motifs - 1)) % Motifs;
		Out.Color = (Hash >> 8) % Colors;
		Out.Flicker = (Hash >> 16) % FlickerEvery == 0 ? 0.1f + ((Hash >> 24) & 0xFF) / 300.f : 0.f;
		return Out;
	}
	// 117.3: Share 0..1 runs through the palette once, for the rings of the tunnel and the tower
	inline FLinearColor Fade(float Share)
	{
		const float At = FMath::Clamp(Share, 0.f, 1.f) * (Colors - 1);
		const int32 i = FMath::Min(FMath::FloorToInt(At), Colors - 2);
		return FMath::Lerp(Palette[i], Palette[i + 1], At - i);
	}
	// 117.3: the lap fraction at which a ring of the tower lights up, from below; the last one before the finish
	constexpr int32 TowerRings = 24;
	inline float RingAt(int32 Ring)
	{
		return (Ring + 0.5f) / TowerRings;
	}
	// 117.4: the airship goes to and fro over a stretch of road. At: cm from its start; TurnDeg: against the direction of the road,
	// half a turn within TurnCm of either end
	struct FShuttle { float At, TurnDeg; };
	inline FShuttle Shuttle(double TimeS, float SpanCm, float CmPerS, float TurnCm = 4000.f)
	{
		const float Way = float(FMath::Fmod(TimeS * CmPerS, 2.0 * SpanCm));
		const float There = FMath::SmoothStep(SpanCm - TurnCm, SpanCm + TurnCm, Way);
		const float Back = Way < TurnCm ? FMath::SmoothStep(-TurnCm, TurnCm, Way) + 1.f
			: There + FMath::SmoothStep(2.f * SpanCm - TurnCm, 2.f * SpanCm + TurnCm, Way);
		return { Way < SpanCm ? Way : 2.f * SpanCm - Way, FMath::Fmod(Back * 180.f, 360.f) };
	}

	// 117.3: signs stand every 45 m from 15 m on, light posts every 30 m from 22.5 m on: never closer than 7.5 m
	constexpr float SignStartCm = 1500.f, SignStepCm = 4500.f;
	constexpr float PostStartCm = 2250.f, PostStepCm = 3000.f;

	// Side -1 left, 1 right: the deck of the railway hangs over the left kerb, the canal lies on the right
	inline bool SignFits(EQuarter Quarter, float Side)
	{
		return !(Quarter == EQuarter::Railway && Side < 0.f) && !(Quarter == EQuarter::Canal && Side > 0.f);
	}

	// 117.2: the light that runs along the kerbs (M_NeonLine): a whole number of waves per lap, so there is no seam at the
	// start line. AWLRoad::TickNeon moves the phase, faster when the rider pushes harder
	constexpr float WaveCm = 6000.f;
	constexpr float FastFactor = 2.f; // on a sprint segment the light runs ahead of the rider
	inline int32 Waves(float LengthCm)
	{
		return FMath::Max(1, FMath::RoundToInt(LengthCm / WaveCm));
	}
	// Effort: power / FTP
	inline float PulseMps(float Effort)
	{
		return FMath::Lerp(8.f, 24.f, FMath::Clamp(Effort / 1.2f, 0.f, 1.f));
	}
	inline float Advance(float Phase, float Mps, float DeltaSeconds, float LengthCm)
	{
		return FMath::Frac(Phase + Mps * 100.f * DeltaSeconds * Waves(LengthCm) / FMath::Max(LengthCm, 1.f));
	}
}
