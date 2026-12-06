#include "WLDayNight.h"

#include "WLDevCycle.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace WLDayNight
{
	namespace
	{
		// One day in 24 minutes: one hour per minute so a ride sees the sun move
		constexpr double DayLengthS = 24.0 * 60.0;

		// Cached actor values per world; re-searched on map change (new world)
		struct FCache
		{
			TWeakObjectPtr<UWorld> World;
			TWeakObjectPtr<ADirectionalLight> Sun;
			TWeakObjectPtr<USkyLightComponent> Sky;
			TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
			float SunIntensity = 1.f;
			FLinearColor SunColor = FLinearColor::White;
			float SunYaw = 0.f;
			float SkyIntensity = 1.f;
			float FogDensity = 0.f;
			FLinearColor FogColor = FLinearColor::Black;
		};
		FCache Cache;

		// The step whose line was already written, so -wlcycle= logs one line per change
		int32 LastCycleStep = -1;

		// -wlhour=18.5 forces a fixed hour (screenshots, check run)
		float DevHour()
		{
			static bool bParsed = false;
			static float Value = -1.f;
			if (!bParsed)
			{
				bParsed = true;
				if (!FParse::Value(FCommandLine::Get(), TEXT("wlhour="), Value))
				{
					Value = -1.f;
				}
			}
			return Value;
		}

		void CacheWorld(UWorld* World)
		{
			int32 CachedPriority = MIN_int32;
			Cache = FCache();
			Cache.World = World;
			// The star is the light with the highest forward shading priority; a fill light next to it (the
			// space station has one) keeps 0, so the iteration order no longer decides which light is the sun
			for (TActorIterator<ADirectionalLight> It(World); It; ++It)
			{
				if (UDirectionalLightComponent* Light = It->FindComponentByClass<UDirectionalLightComponent>())
				{
					if (Light->ForwardShadingPriority <= CachedPriority)
					{
						continue;
					}
					CachedPriority = Light->ForwardShadingPriority;
					Cache.Sun = *It;
					Cache.SunIntensity = Light->Intensity;
					Cache.SunColor = Light->GetLightColor();
					Cache.SunYaw = It->GetActorRotation().Yaw;
				}
			}
			for (TActorIterator<ASkyLight> It(World); It; ++It)
			{
				if (USkyLightComponent* Light = It->FindComponentByClass<USkyLightComponent>())
				{
					Cache.Sky = Light;
					Cache.SkyIntensity = Light->Intensity;
					break;
				}
			}
			for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
			{
				if (UExponentialHeightFogComponent* Fog = It->FindComponentByClass<UExponentialHeightFogComponent>())
				{
					Cache.Fog = Fog;
					Cache.FogDensity = Fog->FogDensity;
					Cache.FogColor = Fog->FogInscatteringLuminance;
					break;
				}
			}
		}
	}

	const TCHAR* Name(int32 Mode)
	{
		static const TCHAR* const Names[NumModes] = { TEXT("Echtzeit"), TEXT("Morgen"), TEXT("Mittag"), TEXT("Abend"), TEXT("Nacht") };
		return Names[FMath::Clamp(Mode, 0, NumModes - 1)];
	}

	float Hour(int32 Mode, double TimeSeconds)
	{
		switch (Mode)
		{
		case 1: return 6.f;
		case 2: return 12.f;
		case 3: return 18.f;
		case 4: return 0.f;
		default: return static_cast<float>(FMath::Fmod(8.0 + TimeSeconds / DayLengthS * 24.0, 24.0));
		}
	}

	float Elevation(float HourOfDay)
	{
		// noon +70°, midnight −70°, sunrise and sunset at 0° at 6 and 18 o'clock
		return -70.f * FMath::Cos(2.f * PI * HourOfDay / 24.f);
	}

	float NightFactor(float HourOfDay)
	{
		return 1.f - FMath::Clamp((Elevation(HourOfDay) + 2.f) / 8.f, 0.f, 1.f);
	}

	void Apply(UWorld* World, int32 Mode)
	{
		if (!World)
		{
			return;
		}
		if (!Cache.World.IsValid() || Cache.World.Get() != World)
		{
			CacheWorld(World);
		}
		float Hours = Hour(Mode, World->GetTimeSeconds());
		// The Neon world is a night map: its default time of day stays at night, an explicit
		// time of day (morning, noon, ...) still wins.
		if (Mode == 0 && World->GetMapName().Contains(TEXT("Neon")))
		{
			Hours = 22.f;
		}
		// 26.1 The space station has no day: the star stands still at a fixed hour (about 60° above the deck)
		if (Mode == 0 && World->GetMapName().Contains(TEXT("Station")))
		{
			Hours = 10.f;
		}
		// 80.2 The demo cycle wins over -wlhour=; the bike sets the step on the ride clock, the season and
		// weather read it from there too. The hour slides into the next step instead of jumping
		const WLDevCycle::FBlend Cycle = WLDevCycle::Current();
		if (Cycle.From >= 0)
		{
			if (Cycle.From != LastCycleStep)
			{
				LastCycleStep = Cycle.From;
				UE_LOG(LogTemp, Display, TEXT("WL Dev: cycle %d/%d, hour %.0f, season %d, weather %d"),
					Cycle.From + 1, WLDevCycle::NumSteps, WLDevCycle::Hour(Cycle.From),
					WLDevCycle::Season(Cycle.From), WLDevCycle::Weather(Cycle.From));
			}
			Hours = WLDevCycle::Hour(Cycle);
		}
		else if (DevHour() >= 0.f)
		{
			Hours = FMath::Fmod(DevHour(), 24.f);
		}
		const float Elev = Elevation(Hours);
		// Dusk: 0 at −6°, 1 from +10°; this keeps the sun warm and visible while it sets
		const float Day = FMath::Clamp((Elev + 6.f) / 16.f, 0.f, 1.f);
		const float Night = NightFactor(Hours);

		if (ADirectionalLight* Sun = Cache.Sun.Get())
		{
			if (Elev < -6.f)
			{
				// at night the same lamp acts as the moon: slanted from above, faint and bluish
				Sun->SetActorRotation(FRotator(-45.f, Cache.SunYaw, 0.f));
				if (UDirectionalLightComponent* Light = Sun->FindComponentByClass<UDirectionalLightComponent>())
				{
					Light->SetLightColor(FLinearColor(0.45f, 0.55f, 0.9f, 1.f));
					Light->SetIntensity(Cache.SunIntensity * 0.18f);
				}
			}
			else
			{
				// at least 20° high: otherwise the light only grazes the ground at sunset and the road stays black
				Sun->SetActorRotation(FRotator(-FMath::Max(Elev, 20.f), Cache.SunYaw + 120.f * (Hours - 12.f) / 12.f, 0.f));
				if (UDirectionalLightComponent* Light = Sun->FindComponentByClass<UDirectionalLightComponent>())
				{
					// warm in the morning and evening, the map's light at noon
					const FLinearColor Warm(1.f, 0.45f, 0.22f, 1.f);
					Light->SetLightColor(FMath::Lerp(Warm, Cache.SunColor, FMath::Clamp(Elev / 20.f, 0.f, 1.f)));
					Light->SetIntensity(Cache.SunIntensity * Day);
				}
			}
		}
		if (USkyLightComponent* Sky = Cache.Sky.Get())
		{
			// some sky light remains at night, otherwise bike and road would be black
			Sky->SetIntensity(Cache.SkyIntensity * (0.35f + 0.65f * Day));
		}
		if (UExponentialHeightFogComponent* Fog = Cache.Fog.Get())
		{
			Fog->SetFogDensity(Cache.FogDensity * (1.f + 2.f * Night));
			Fog->SetFogInscatteringColor(FMath::Lerp(Cache.FogColor, FLinearColor(0.015f, 0.02f, 0.04f, 1.f), Night));
		}

		// windows and street lamps read the same night level via a material parameter collection
		static TWeakObjectPtr<UMaterialParameterCollection> NightCollection;
		static bool bSearched = false;
		if (!NightCollection.IsValid() && !bSearched)
		{
			bSearched = true;
			NightCollection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Night.MPC_Night"));
		}
		if (UMaterialParameterCollection* Collection = NightCollection.Get())
		{
			UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Night"), Night);
		}
	}
}
