#include "WLDayNight.h"

#include "WLAurora.h"
#include "WLDevCycle.h"
#include "WLLook.h"
#include "WLProfile.h"
#include "WLWeather.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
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
			TWeakObjectPtr<UDirectionalLightComponent> Fill; // 124
			float FillIntensity = 0.f;
			TWeakObjectPtr<USkyLightComponent> Sky;
			TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
			float SunIntensity = 1.f;
			FLinearColor SunColor = FLinearColor::White;
			float SunYaw = 0.f;
			float SkyIntensity = 1.f;
			float FogDensity = 0.f;
			FLinearColor FogColor = FLinearColor::Black;
			// 118.3
			FLinearColor SkyColor = FLinearColor::White;
			TWeakObjectPtr<UStaticMeshComponent> Aurora;
			TWeakObjectPtr<UMaterialInstanceDynamic> AuroraMID;
			bool bAuroraTried = false;
		};
		FCache Cache;

		constexpr float MinSunDeg = 7.f;

		// Night level of the last Apply, for the exposure of the camera
		float AppliedNight = 0.f;
		float AppliedDay = 1.f; // 126.2
		float AppliedHour = 12.f; // 120.1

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

		// 124: -wlstar=1200 puts the star of the station that many seconds ahead (1200 = dark), for pictures
		float DevStar()
		{
			static const float Value = []
			{
				float Seconds = 0.f;
				FParse::Value(FCommandLine::Get(), TEXT("wlstar="), Seconds);
				return FMath::Max(Seconds, 0.f);
			}();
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
					if (It->GetActorRotation().Pitch > 5.f) // 124: shines upwards, the light of the planet below the station
					{
						Cache.Fill = Light;
						Cache.FillIntensity = Light->Intensity;
					}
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
					Cache.SkyColor = Light->GetLightColor();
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

		// 118.3: strength of the northern lights now, or of the stars (123.4); -wlaurora=0..2 scales it (0 = off, to measure their cost)
		float AuroraStrength(const FString& Map, float Night)
		{
			static const float DevScale = []
			{
				float Value = 1.f;
				FParse::Value(FCommandLine::Get(), TEXT("wlaurora="), Value);
				return FMath::Clamp(Value, 0.f, 2.f);
			}();
			const int32 Weather = WLWeather::EffectiveMode(UWLProfile::Get().Weather);
			// fog hides the sky as well, but it counts as no cloud cover
			const float Cover = WLWeather::FogExtra(Weather) > 0.f ? 1.f : WLWeather::Cloudiness(Weather);
			return DevScale * (WLLook::HasStars(Map) ? WLLook::Stars(Map, Night, Cover) : WLAurora::Strength(Map, Night, Cover)); // 123.4
		}

		// The curtains: the engine sphere with a radius of 6 km around the camera, made when first needed
		void UpdateAurora(UWorld* World, float Strength)
		{
			if (Strength > 0.f && !Cache.bAuroraTried)
			{
				Cache.bAuroraTried = true;
				UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
				UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, WLLook::HasStars(World->GetMapName())
					? TEXT("/Game/Materials/M_NightSky.M_NightSky") : TEXT("/Game/Materials/M_Aurora.M_Aurora")); // 123.4
				AActor* Actor = Sphere && Mat ? World->SpawnActor<AActor>() : nullptr;
				if (Actor)
				{
					UStaticMeshComponent* Dome = NewObject<UStaticMeshComponent>(Actor);
					Dome->SetMobility(EComponentMobility::Movable);
					Dome->SetStaticMesh(Sphere);
					Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Dome->SetCastShadow(false);
					Dome->bAffectDistanceFieldLighting = false;
					Dome->bAffectDynamicIndirectLighting = false;
					Dome->bVisibleInRayTracing = false;
					Dome->SetWorldScale3D(FVector(12000.0));
					Actor->SetRootComponent(Dome);
					Dome->RegisterComponent();
					Cache.Aurora = Dome;
					Cache.AuroraMID = Dome->CreateDynamicMaterialInstance(0, Mat);
				}
				UE_LOG(LogTemp, Display, TEXT("WL %s: %s"), WLLook::HasStars(World->GetMapName()) ? TEXT("stars") : TEXT("aurora"),
					Actor ? TEXT("on") : TEXT("material missing, run setup_materials.py"));
			}
			UStaticMeshComponent* Dome = Cache.Aurora.Get();
			if (!Dome)
			{
				return;
			}
			Dome->SetVisibility(Strength > 0.f);
			if (Strength <= 0.f)
			{
				return;
			}
			if (const APlayerController* PC = World->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
			{
				Dome->SetWorldLocation(PC->PlayerCameraManager->GetCameraLocation());
			}
			if (UMaterialInstanceDynamic* MID = Cache.AuroraMID.Get())
			{
				MID->SetScalarParameterValue(TEXT("Strength"), Strength);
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

	bool IsAlwaysNight(const FString& Map)
	{
		return Map.Contains(TEXT("Neon"));
	}

	float WorldHour(int32 Mode, const FString& Map, double TimeSeconds)
	{
		// 117.1: signs and wet road only work in the dark, so the menu does not count here (user decision 26.12.2026)
		if (IsAlwaysNight(Map))
		{
			return 22.f;
		}
		// 26.1 The space station has no day: the star stands still at a fixed hour (about 60° above the deck)
		if (Mode == 0 && Map.Contains(TEXT("Station")))
		{
			return 10.f;
		}
		return Hour(Mode, TimeSeconds);
	}

	FStar StationStar(double TimeSeconds)
	{
		const float T = static_cast<float>(FMath::Fmod(TimeSeconds, 1500.0) / 1500.0);
		FStar Star;
		Star.ElevationDeg = T < 0.7f ? FMath::Lerp(60.f, 35.f, T / 0.7f)
			: T < 0.775f ? FMath::Lerp(35.f, -12.f, (T - 0.7f) / 0.075f)
			: T < 0.885f ? -12.f : FMath::Lerp(-12.f, 60.f, (T - 0.885f) / 0.115f);
		Star.Day = FMath::Clamp((Star.ElevationDeg + 1.f) / 8.f, 0.f, 1.f);
		return Star;
	}

	float Elevation(float HourOfDay)
	{
		// noon +70°, midnight −70°, sunrise and sunset at 0° at 6 and 18 o'clock
		return -70.f * FMath::Cos(2.f * PI * HourOfDay / 24.f);
	}

	float SunHeight(const FString& Map, float ElevationDeg)
	{
		// Calculated on the baked height grid: at 16° three quarters of the lap still see the sun over the day
		return ElevationDeg > 0.f && Map.Contains(TEXT("Ice")) ? ElevationDeg * 16.f / 70.f : ElevationDeg;
	}

	float NightFactor(float HourOfDay)
	{
		return 1.f - FMath::Clamp((Elevation(HourOfDay) + 2.f) / 8.f, 0.f, 1.f);
	}

	float LowSun(float ElevationDeg)
	{
		return FMath::Clamp((ElevationDeg + 6.f) / 6.f, 0.f, 1.f) * (1.f - FMath::Clamp((ElevationDeg - MinSunDeg) / 18.f, 0.f, 1.f));
	}

	float CurrentNight()
	{
		return AppliedNight;
	}

	float CurrentDay()
	{
		return AppliedDay;
	}

	FVector ToSun()
	{
		const ADirectionalLight* Sun = Cache.Sun.Get();
		return Sun ? -Sun->GetActorForwardVector() : FVector::ZeroVector;
	}

	float CurrentHour()
	{
		return AppliedHour;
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
		const FString Map = World->GetMapName();
		float Hours = WorldHour(Mode, Map, World->GetTimeSeconds());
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
		// 124: only the menu's real time lets the star of the station move; every fixed hour keeps its light
		const bool bStation = Map.Contains(TEXT("Station"));
		const bool bStar = bStation && Mode == 0 && Cycle.From < 0 && DevHour() < 0.f;
		const FStar Star = StationStar(World->GetTimeSeconds() + DevStar());
		const float Elev = bStar ? Star.ElevationDeg : Elevation(Hours);
		const float SunDeg = SunHeight(World->GetMapName(), Elev); // 118.1: only for the shadows and the fill light
		// Dusk: 0 at −6°, 1 from +10°; this keeps the sun warm and visible while it sets
		const float Day = bStar ? Star.Day : FMath::Clamp((Elev + 6.f) / 16.f, 0.f, 1.f);
		const float Night = bStar ? 1.f - Star.Day : NightFactor(Hours);
		AppliedNight = Night;
		AppliedDay = Day;
		AppliedHour = Hours;
		const WLLook::FNight Look = WLLook::Night(Map); // 117.1
		const WLLook::FEvening Evening = WLLook::Evening(Map); // 125.1
		const float Aurora = AuroraStrength(World->GetMapName(), Night);
		UpdateAurora(World, Aurora);
		const float Glow = WLLook::HasStars(Map) ? 0.f : Aurora; // 123.4: the stars light nothing

		const FRotator StarRotation(-Elev, Cache.SunYaw + 120.f * (Hours - 12.f) / 12.f, 0.f);
		if (ADirectionalLight* Sun = Cache.Sun.Get())
		{
			if (bStar)
			{
				Sun->SetActorRotation(StarRotation);
				if (UDirectionalLightComponent* Light = Sun->FindComponentByClass<UDirectionalLightComponent>())
				{
					Light->SetLightColor(Cache.SunColor);
					Light->SetIntensity(Cache.SunIntensity * Day);
				}
			}
			else if (Elev < -6.f)
			{
				// at night the same lamp acts as the moon: slanted from above, faint and bluish
				Sun->SetActorRotation(FRotator(-45.f, Cache.SunYaw, 0.f));
				if (UDirectionalLightComponent* Light = Sun->FindComponentByClass<UDirectionalLightComponent>())
				{
					Light->SetLightColor(Look.Moon);
					Light->SetIntensity(Look.MoonLux < 0.f ? Cache.SunIntensity * 0.18f : Look.MoonLux);
				}
			}
			else
			{
				// 107.1: at least 7° high (20° before): long shadows and real evening light. The light that a
				// grazing sun no longer brings onto the road comes from the sky light below
				Sun->SetActorRotation(FRotator(-FMath::Max(SunDeg, MinSunDeg), Cache.SunYaw + 120.f * (Hours - 12.f) / 12.f, 0.f));
				if (UDirectionalLightComponent* Light = Sun->FindComponentByClass<UDirectionalLightComponent>())
				{
					// warm in the morning and evening, the map's light at noon. 107.1: nearly white, because the
					// atmosphere already reddens a low sun; the old (1, 0.45, 0.22) on top turned it all brown
					Light->SetLightColor(FMath::Lerp(Evening.Sun, Cache.SunColor, FMath::Clamp(Elev / 20.f, 0.f, 1.f)));
					Light->SetIntensity(Cache.SunIntensity * Day);
				}
			}
		}
		if (USkyLightComponent* Sky = Cache.Sky.Get())
		{
			// some sky light remains at night, otherwise bike and road would be black
			// 107.1: a low sun leaves the road to the sky, up to half as much again
			Sky->SetIntensity(bStar ? Cache.SkyIntensity * (0.45f + 0.55f * Day)
				: Cache.SkyIntensity * (0.35f + 0.65f * Day) * (1.f + 0.5f * LowSun(SunDeg)) * WLAurora::SkyGain(Glow));
			Sky->SetLightColor(WLAurora::SkyColor(Cache.SkyColor, Glow)); // 118.3: skips an unchanged colour
		}
		if (UExponentialHeightFogComponent* Fog = Cache.Fog.Get())
		{
			Fog->SetFogDensity(Cache.FogDensity * (1.f + (Look.FogFactor - 1.f) * Night));
			Fog->SetFogInscatteringColor(FMath::Lerp(FMath::Lerp(Cache.FogColor, Evening.Fog, Evening.FogShare * LowSun(SunDeg)), Look.Fog, Night)); // 125.1
		}

		if (bStation)
		{
			if (UDirectionalLightComponent* Fill = Cache.Fill.Get())
			{
				Fill->SetIntensity(Cache.FillIntensity * (bStar ? 0.35f + 0.65f * Day : 1.f));
			}
			// M_Sky lights the planet from here
			static TWeakObjectPtr<UMaterialParameterCollection> StationCollection;
			static bool bStationSearched = false;
			if (!StationCollection.IsValid() && !bStationSearched)
			{
				StationCollection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Station.MPC_Station"));
				bStationSearched = !StationCollection.IsValid();
			}
			if (StationCollection.IsValid())
			{
				UKismetMaterialLibrary::SetVectorParameterValue(World, StationCollection.Get(), TEXT("StarDir"), FLinearColor(-StarRotation.Vector()));
			}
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
			// 122: a content folder of before has no Glow; asking for it anyway would log an error per tick
			if (Collection->GetScalarParameterByName(TEXT("Glow")))
			{
				UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Glow"), WLLook::RockGlow(World->GetMapName(), LowSun(Elev), Night));
			}
		}
	}
}
