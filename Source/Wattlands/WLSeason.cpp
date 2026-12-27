#include "WLSeason.h"

#include "WLDevCycle.h"
#include "Engine/World.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace WLSeason
{
	namespace
	{
		// -wlseason=3 forces a fixed mode (screenshots, check run)
		int32 DevMode()
		{
			static bool bParsed = false;
			static int32 Value = -1;
			if (!bParsed)
			{
				bParsed = true;
				if (!FParse::Value(FCommandLine::Get(), TEXT("wlseason="), Value))
				{
					Value = -1;
				}
			}
			return Value;
		}

		// Automatic: the city in autumn, the others stay summery (120: the Alps too, a touch of autumn turned their meadow ochre), desert bare
		float AutomaticLeaf(const FString& Map)
		{
			if (Map.Contains(TEXT("City")))
			{
				return 0.85f; // leaves in the city
			}
			if (Map.Contains(TEXT("Desert")) || Map.Contains(TEXT("Neon")) || Map.Contains(TEXT("Station")))
			{
				return 0.f;   // nothing that could carry leaves
			}
			return 0.1f;
		}
	}

	const TCHAR* Name(int32 Mode)
	{
		static const TCHAR* Names[NumModes] = { TEXT("Automatisch"), TEXT("Sommer"), TEXT("Herbst"), TEXT("Winter") };
		return Names[FMath::Clamp(Mode, 0, NumModes - 1)];
	}

	float Leaf(int32 Mode, const FString& Map)
	{
		switch (Mode)
		{
		case 1: return 0.05f; // summer: hardly any discoloration
		case 2: return 0.9f;
		case 3: return 0.15f; // winter: brown first, then overlaid by the wintry gray
		default: return AutomaticLeaf(Map);
		}
	}

	int32 EffectiveMode(int32 ProfileMode)
	{
		// 80.2 the demo cycle wins, its step comes from the ride clock of this frame
		const WLDevCycle::FBlend Cycle = WLDevCycle::Current();
		if (Cycle.From >= 0)
		{
			return WLDevCycle::Season(Cycle.Alpha < 0.5f ? Cycle.From : Cycle.To);
		}
		const int32 Dev = DevMode();
		return FMath::Clamp(Dev >= 0 ? Dev : ProfileMode, 0, NumModes - 1);
	}

	float Snow(int32 Mode)
	{
		// only winter snows down into the valley; the Alpine peaks carry their snow above the snow line anyway
		return Mode == 3 ? 1.f : 0.f;
	}

	float Snow(int32 Mode, const FString& Map)
	{
		// 119.1: nor in the rainforest
		if (Map.Contains(TEXT("Coast")) || Map.Contains(TEXT("Jungle")))
		{
			return 0.f; // its ground knows sand instead of snow, and the plants would stand white on it
		}
		return Map.Contains(TEXT("Ice")) ? 1.f : Snow(Mode);
	}

	void Apply(UWorld* World, int32 Mode, const FString& Map)
	{
		if (!World)
		{
			return;
		}
		// 80.2 while the demo cycle changes the season, its two states are blended, so autumn turns into
		// winter instead of cutting over
		float LeafValue;
		float SnowValue;
		const WLDevCycle::FBlend Cycle = WLDevCycle::Current();
		if (Cycle.From >= 0)
		{
			const int32 From = WLDevCycle::Season(Cycle.From);
			const int32 To = WLDevCycle::Season(Cycle.To);
			LeafValue = FMath::Lerp(Leaf(From, Map), Leaf(To, Map), Cycle.Alpha);
			SnowValue = FMath::Lerp(Snow(From, Map), Snow(To, Map), Cycle.Alpha);
		}
		else
		{
			Mode = EffectiveMode(Mode);
			LeafValue = Leaf(Mode, Map);
			SnowValue = Snow(Mode, Map);
		}

		static TWeakObjectPtr<UMaterialParameterCollection> SeasonCollection;
		static bool bSearched = false;
		if (!SeasonCollection.IsValid() && !bSearched)
		{
			bSearched = true;
			SeasonCollection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Season.MPC_Season"));
		}
		if (UMaterialParameterCollection* Collection = SeasonCollection.Get())
		{
			// 26.1 The station has no season either: a winter setting must not lay snow on the deck
			const bool bStation = Map.Contains(TEXT("Station"));
			UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Leaf"), bStation ? 0.f : LeafValue);
			UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Snow"), bStation ? 0.f : SnowValue);
		}
	}
}
