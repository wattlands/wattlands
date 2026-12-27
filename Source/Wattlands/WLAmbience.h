#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "WLAmbience.generated.h"

class UAudioComponent;

// 108: how the worlds sound. A bed of loops per world (stereo, all around) and places that are heard from where
// they are (mono): sea, river, falls, harbour, spectators, animals. The loops are field recordings, all equally
// loud (Scripts/make_ambience.py), so the gains in Mix and PlaceDefs are the whole balance.
namespace WLAmbience
{
	enum class ELoop : uint8
	{
		JungleDay, JungleNight, Crickets, Cicadas, Birds, Farm, Cowbells, MountainWind, DesertWind, IceWind, City, Neon,
		Station, Rain,
		Sea, River, Waterfall, Harbor, Crowd, Monkeys, Camel, // the places
		Market, Train, Hum, Bar, // 117.4: Neon
		IceLake, // 118.4
		ChurchBell, Rooster, // 121.5: the Villages
		Reactor, Ship, // 124: the space station
		Count
	};
	inline constexpr int32 NumLoops = static_cast<int32>(ELoop::Count);
	inline constexpr int32 FirstPlace = static_cast<int32>(ELoop::Sea);

	// File name in Assets/Ambience and asset name in /Game/Ambience
	inline const TCHAR* Name(int32 Loop)
	{
		static const TCHAR* Names[NumLoops] = { TEXT("jungle_day"), TEXT("jungle_night"), TEXT("crickets"), TEXT("cicadas"),
			TEXT("birds"), TEXT("farm"), TEXT("cowbells"), TEXT("mountain_wind"), TEXT("desert_wind"), TEXT("ice_wind"),
			TEXT("city"), TEXT("neon"), TEXT("station"), TEXT("rain"),
			TEXT("sea"), TEXT("river"), TEXT("waterfall"), TEXT("harbor"), TEXT("crowd"), TEXT("monkeys"), TEXT("camel"),
			TEXT("market"), TEXT("train"), TEXT("hum"), TEXT("bar"),
			TEXT("ice_lake"),
			TEXT("church_bell"), TEXT("rooster"),
			TEXT("reactor"), TEXT("ship") };
		return Names[Loop];
	}
	inline FString AssetPath(int32 Loop) { return FString::Printf(TEXT("/Game/Ambience/%s.%s"), Name(Loop), Name(Loop)); }

	// A place: loudness close by, full within NearCm, gone at FarCm
	struct FPlaceDef
	{
		float Gain, NearCm, FarCm;
	};
	inline const FPlaceDef& PlaceDef(int32 Loop)
	{
		static const FPlaceDef Defs[NumLoops - FirstPlace] = {
			{ 1.0f, 1500.f, 30000.f },  // sea
			{ 0.8f, 800.f, 10000.f },   // river
			{ 1.2f, 1500.f, 25000.f },  // waterfall
			{ 0.8f, 3000.f, 25000.f },  // harbour
			{ 0.9f, 500.f, 7000.f },    // spectators
			{ 0.8f, 1000.f, 15000.f },  // monkeys
			{ 0.8f, 800.f, 8000.f },    // camels
			{ 0.7f, 800.f, 7000.f },    // night market
			{ 1.0f, 1500.f, 20000.f },  // the train overhead
			{ 0.25f, 200.f, 1500.f },   // a neon tube
			{ 0.5f, 300.f, 3500.f },   // music behind a wall
			{ 0.8f, 2000.f, 30000.f },  // booms of the frozen lake (118.4)
			{ 0.7f, 2500.f, 35000.f },  // church bell
			{ 0.6f, 600.f, 9000.f },    // rooster
			{ 0.9f, 1500.f, 20000.f },  // hum of a reactor (124)
			{ 1.0f, 1500.f, 25000.f } }; // the ship that lands
		return Defs[Loop - FirstPlace];
	}

	// One audible place near the rider, world space; Gain 0..1 on top of the table (the size of a crowd)
	struct FPlace
	{
		ELoop Loop = ELoop::Sea;
		FVector Location = FVector::ZeroVector;
		float Gain = 1.f;
	};

	// 121.5: loudness of a sound site (FWLPathSite::Kind: 0 church bell, 1 poultry yard, 2 market), Day 0..1
	inline float SiteGain(int32 Kind, float Day, bool bRain)
	{
		return Kind == 0 ? FMath::Lerp(0.3f, 1.f, Day) : Kind == 1 ? Day : 0.35f * Day * (bRain ? 0.3f : 1.f);
	}

	struct FSetting
	{
		FString Map;
		float Night = 0.f; // 0 day .. 1 night
		bool bRain = false;
		bool bStorm = false; // 123.4: sandstorm
		bool bWinter = false;
		bool bRoof = false; // tunnel, gallery
	};

	// How much of the outside comes through under a roof (the low-pass comes on top)
	inline constexpr float RoofGain = 0.35f;
	inline constexpr float StationTubeGain = 0.6f; // 124: the station has no outside, its glass tube is only quieter

	using FGains = TStaticArray<float, NumLoops>;

	// A place moves with the rider's nearest point: a short way it glides, a jump further than this fades out, moves
	// and fades in. The middle of a crowd wanders more than a shore, so it may glide further;
	// the train comes along by itself (117.4), and so does the ship (124)
	inline float JumpCm(int32 Loop)
	{
		return Loop == static_cast<int32>(ELoop::Train) || Loop == static_cast<int32>(ELoop::Ship) ? 20000.f : Loop == static_cast<int32>(ELoop::Crowd) ? 10000.f : 4000.f;
	}

	// One frame of a loop's fade, full scale in 2 s; for a place Location follows At by the rule above
	inline void Step(int32 Loop, float& Level, float Wanted, FVector& Location, const FVector& At, float DeltaSeconds)
	{
		if (Loop >= FirstPlace && Wanted > 0.f)
		{
			if (Level <= 0.f)
			{
				Location = At;
			}
			else if (FVector::DistSquared(Location, At) > FMath::Square(JumpCm(Loop)))
			{
				Wanted = 0.f;
			}
			else
			{
				Location = FMath::VInterpTo(Location, At, DeltaSeconds, 3.f);
			}
		}
		Level = FMath::FInterpConstantTo(Level, Wanted, DeltaSeconds, 0.5f);
	}

	// Walks from P down a distance field (> 0 seaward) to the waterline; false if it lies beyond ReachCm. On the water
	// (a bridge) P stays, the sea is right below
	inline bool ToWaterline(TFunctionRef<float(const FVector2D&)> Distance, FVector2D& P, float ReachCm)
	{
		float Sea = Distance(P);
		if (Sea < -ReachCm)
		{
			return false;
		}
		for (int32 i = 0; i < 4 && Sea < -100.f; ++i)
		{
			const FVector2D Slope(Distance(P + FVector2D(1000.f, 0.f)) - Distance(P - FVector2D(1000.f, 0.f)),
				Distance(P + FVector2D(0.f, 1000.f)) - Distance(P - FVector2D(0.f, 1000.f)));
			P += Slope.GetSafeNormal() * -Sea;
			Sea = Distance(P);
		}
		return Sea > -1000.f;
	}

	// The bed: gain per loop, 0 for the places. An unknown world (downloaded) sounds like open country.
	FGains Mix(const FSetting& Scene);
}

/** Plays the ambience of the player's world. The bike feeds it every frame; see Update. */
UCLASS()
class UWLAmbienceComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	// Runs on while the world is paused: the engine itself holds these sounds in the menu, only the volume follows.
	// Refresh is called four times a second for the scene and the places
	void Update(float DeltaSeconds, float Volume, TFunctionRef<void(WLAmbience::FSetting&, TArray<WLAmbience::FPlace>&)> Refresh);

private:
	UAudioComponent* Player(int32 Loop);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Players; // per loop, created when it is first heard
	uint32 Missing = 0; // bit per loop without an asset, so it is asked for and reported once
	float Level[WLAmbience::NumLoops] = {};
	float Target[WLAmbience::NumLoops] = {};
	FVector Place[WLAmbience::NumLoops] = {};   // where a place sounds now
	FVector PlaceAt[WLAmbience::NumLoops] = {}; // where it should
	float Roof = 0.f; // 0 open sky .. 1 under a roof, faded
	bool bRoof = false;
	float RefreshIn = 0.f;
	uint32 LoggedLoops = 0;
	bool bLoggedRoof = false;
};
