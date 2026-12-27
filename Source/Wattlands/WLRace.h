#pragma once

#include "CoreMinimal.h"

// Race (8.4): one lap against bots. State and finishes live process-wide so that bots, HUD and
// player can read them without going through the game mode.
// ponytail: one race at a time and one starting grid; multiple heats only once the routes can
// support them.
struct FWLRace
{
	enum class EState : uint8 { None, Countdown, Racing, Finished };

	struct FResult
	{
		FString Name;
		float TimeS = 0.f;
		bool bPlayer = false;
	};

	static constexpr float CountdownS = 5.f;
	// The field (22.1): 1 to 20 bots spread evenly around the chosen strength, never beyond 2.7 to 3.9 W/kg
	static constexpr int32 MaxBots = 20;
	static constexpr float MinBotWkg = 2.7f;
	static constexpr float MaxBotWkg = 3.9f;
	static float BotWkgAt(int32 Index, int32 Count, float StrengthWkg)
	{
		if (Count <= 1)
		{
			return FMath::Clamp(StrengthWkg, MinBotWkg, MaxBotWkg);
		}
		// At most 0.15 W/kg per place, so a big field uses the whole range instead of piling on the ends
		const float Step = FMath::Min(0.15f, (MaxBotWkg - MinBotWkg) / (Count - 1));
		const float Center = FMath::Clamp(StrengthWkg, MinBotWkg, MaxBotWkg);
		return FMath::Clamp(Center + (Index - (Count - 1) * 0.5f) * Step, MinBotWkg, MaxBotWkg);
	}

	EState State = EState::None;
	// 11.5: an online race. The relay sets the gun and counts the finishes, so the client only shows its
	// result list and records none of its own
	bool bRelay = false;
	float GoAt = 0.f;     // world time of the start signal
	float LengthM = 0.f;  // one lap
	int32 Racers = 0;     // riders who started, for "place 2 of 6"

	// Finishes only, in finishing order (same time: the one entered first stays ahead)
	TArray<FResult> Results;

	static FWLRace& Get()
	{
		static FWLRace Race;
		return Race;
	}

	void Start(float Now, float LapLengthM)
	{
		State = EState::Countdown;
		GoAt = Now + CountdownS;
		LengthM = FMath::Max(LapLengthM, 1.f);
		Racers = 1; // the player; the bots add themselves during the grid setup
		Results.Reset();
	}

	void Tick(float Now)
	{
		if (State == EState::Countdown && Now >= GoAt)
		{
			State = EState::Racing;
		}
	}

	// Record a finish, returns the place (1 = winner)
	int32 Finish(const FString& Name, float TimeS, bool bPlayer)
	{
		int32 Place = 0;
		while (Place < Results.Num() && Results[Place].TimeS <= TimeS)
		{
			++Place;
		}
		Results.Insert({ Name, TimeS, bPlayer }, Place);
		return Place + 1;
	}

	// Player place among the finishes; 0 = not finished yet
	int32 PlayerPlace() const
	{
		for (int32 i = 0; i < Results.Num(); ++i)
		{
			if (Results[i].bPlayer)
			{
				return i + 1;
			}
		}
		return 0;
	}
};
