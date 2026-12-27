#pragma once

#include "CoreMinimal.h"
#include "WLCrowd.h"
#include "WLRoadNetwork.h"

// 125: the pure part of what only the island coast has: the paved strips of its towns, the people on its beaches, the
// flight of its gulls
namespace WLCoast
{
	// 125.4: the street of a town: the first SpanM metres of every road that starts or ends within 400 m of it, bridges left out
	struct FStrip
	{
		int32 Edge = 0;
		int32 Place = 0;
		bool bAtStart = false; // the town lies at the start of the edge
		float LengthM = 0.f;
		// Metres along the spline (its length goes over the hills, LengthM of the edge is the flat one) Away metres from the town
		float AlongM(float SplineM, float Away) const { return bAtStart ? Away : SplineM - Away; }
	};

	inline TArray<FStrip> TownStrips(const TArray<FWLNetworkEdgeDef>& Edges, const TArray<FWLNetworkPlaceDef>& Places, float SpanM = 320.f)
	{
		TArray<FStrip> Out;
		for (int32 p = 0; p < Places.Num(); ++p)
		{
			for (int32 e = 0; WLIsTown(Places[p]) && e < Edges.Num(); ++e)
			{
				for (const bool bStart : { true, false })
				{
					if (Edges[e].Bridge.IsEmpty() && Edges[e].Points.Num() > 1 && FVector2D::Distance(
						FVector2D(bStart ? Edges[e].Points[0] : Edges[e].Points.Last()), FVector2D(Places[p].Location)) < 40000.f)
					{
						Out.Add({ e, p, bStart, FMath::Min(SpanM, 0.5f * Edges[e].LengthM) });
					}
				}
			}
		}
		return Out;
	}

	// What stands on the paving, in metres from the town and from the asphalt edge. The pattern repeats every 60 m: a lamp every
	// 30, a bench, palms every 30 between them. Tables only on the first 60 m
	constexpr float StripWidthM = 3.5f;
	enum class EPiece : uint8 { Lamp, Bench, Palm, Table };
	struct FPiece { EPiece Kind; float AwayM; float OutM; };
	inline TArray<FPiece> StripPieces(float LengthM)
	{
		TArray<FPiece> Out;
		for (float Base = 12.f; Base < LengthM; Base += 60.f)
		{
			for (const FPiece& Piece : { FPiece{ EPiece::Lamp, 0.f, 3.f }, FPiece{ EPiece::Bench, 5.f, 2.9f }, FPiece{ EPiece::Palm, 14.f, 2.7f },
				FPiece{ EPiece::Table, 21.f, 2.2f }, FPiece{ EPiece::Lamp, 30.f, 3.f }, FPiece{ EPiece::Palm, 44.f, 2.7f }, FPiece{ EPiece::Table, 51.f, 2.2f } })
			{
				if (Base + Piece.AwayM < LengthM && (Piece.Kind != EPiece::Table || Base < 60.f))
				{
					Out.Add({ Piece.Kind, Base + Piece.AwayM, Piece.OutM });
				}
			}
		}
		return Out;
	}
	// Groups of people stand in the gaps of that pattern near the middle of the town, cars park farther out
	inline const float GroupsAwayM[] = { 21.5f, 48.f, 82.f }; // 9.5, 36 and 70 m into the pattern
	constexpr float GroupOutM = 1.9f;
	constexpr float CarsFromM = 95.f;

	// 125.5: who stands on the beach: two or three at the edge of the water and up to three in front of the hut of each
	// lido. Face is the direction they look; the first group watches the sea, the second one talks in pairs
	struct FPerson
	{
		FVector2D At = FVector2D::ZeroVector;
		FVector2D Face = FVector2D(1.f, 0.f);
		WLCrowd::ELoop Loop = WLCrowd::ELoop::Idle;
		bool bListener = false;
		int32 Cluster = 0;
	};
	inline TArray<FPerson> BeachPeople(const TArray<FWLBeachProp>& Props)
	{
		TArray<FPerson> Out;
		for (const FWLBeachProp& Hut : Props)
		{
			if (Hut.Kind != EWLBeachProp::Hut)
			{
				continue;
			}
			FRandomStream Rng(Hut.Cluster * 6551 + 17);
			const FVector2D Sea = Hut.SeaDir, Along(-Sea.Y, Sea.X);
			auto Inland = [&](float FromHutCm, float Side) { return Hut.LocationCm + Sea * FromHutCm + Along * Side; };
			const int32 Wading = Rng.RandRange(2, 3), AtHut = Rng.RandRange(1, 3);
			const float Shift = Rng.FRandRange(-500.f, 500.f);
			static constexpr WLCrowd::ELoop Calm[] = { WLCrowd::ELoop::Peer, WLCrowd::ELoop::Idle, WLCrowd::ELoop::Point };
			for (int32 k = 0; k < Wading; ++k)
			{
				const float Turn = FMath::DegreesToRadians(Rng.FRandRange(-35.f, 35.f));
				const float Deep = Rng.FRandRange(-60.f, 60.f);
				Out.Add({ Inland(2050.f + Deep, Shift + (k - 1) * 130.f), Sea * FMath::Cos(Turn) + Along * FMath::Sin(Turn), Calm[k], false, Hut.Cluster });
			}
			for (int32 k = 0; k < AtHut; ++k)
			{
				// Two face each other over 1.1 m, a third waits at the counter
				const bool bPair = AtHut > 1 && k < 2;
				Out.Add({ Inland(k == 2 ? 290.f : 430.f, k == 2 ? 120.f : (k - 0.5f) * 110.f), bPair ? Along * (k ? -1.f : 1.f) : -Sea,
					bPair ? WLCrowd::ELoop::Talk : WLCrowd::ELoop::Idle, bPair && k == 1, Hut.Cluster });
			}
		}
		return Out;
	}

	// 125.5: angle of a gull's wings in degrees at an angle of its circle: it beats them through one circle of three and
	// glides through the other two, wings a little raised. Continuous: the beat grows out of the glide and back into it
	inline float GullFlapDeg(float CircleRad, double TimeS, float Phase)
	{
		const float Of3 = FMath::Frac(CircleRad / (3.f * UE_TWO_PI));
		const float Beat = FMath::SmoothStep(0.f, 0.04f, Of3) * (1.f - FMath::SmoothStep(0.29f, 0.33f, Of3));
		return 9.f + Beat * 24.f * FMath::Sin(static_cast<float>(FMath::Fmod(TimeS, 1000.0)) * 9.f + Phase);
	}
}
