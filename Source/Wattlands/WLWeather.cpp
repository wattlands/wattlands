#include "WLWeather.h"

#include "WLDevCycle.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace WLWeather
{
	namespace
	{
		// Cached actor values per world; re-searched on map change (new world)
		struct FCache
		{
			TWeakObjectPtr<UWorld> World;
			TWeakObjectPtr<UDirectionalLightComponent> Sun;
			TWeakObjectPtr<USkyLightComponent> Sky;
			TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
			float FogFalloff = 0.2f; // the map's own height falloff, restored when the fog clears
			TWeakObjectPtr<AActor> Cloud;
		};
		FCache Cache;

		// Rain: drops as thin streaks in a box around the rider, without collision
		constexpr int32 NumDrops = 2400;
		// ponytail: box 30 x 30 x 20 m and 9 m/s fall speed; more density only costs instances
		constexpr float BoxSize = 3000.f; // 30 m (Unreal works in cm)
		constexpr float BoxHeight = 2000.f;
		constexpr float FallSpeed = 900.f; // 9 m/s
		// thin streaks instead of bars: 6 mm wide, 1 m long; thicker drops looked like snow poles
		const FVector DropScale(0.006f, 0.006f, 1.f);
		TWeakObjectPtr<UInstancedStaticMeshComponent> RainComp;
		TWeakObjectPtr<AActor> RainHolder; // separate actor for the rain box
		TWeakObjectPtr<AActor> RainFocus;  // bike the box follows
		TArray<FVector> DropSeeds;
		bool bRainUnavailable = false; // material or mesh missing: don't reload every frame

		// Fog: the density a step of -wlcycle= adds on top of the map's own haze. Stelvio keeps the air nearly
		// clear (0.0004), so a factor would leave its fog invisible
		constexpr float FogDensityPerStep = 0.0012f;

		// -wlweather=2 forces a fixed mode (screenshots, check run)
		int32 DevMode()
		{
			static bool bParsed = false;
			static int32 Value = -1;
			if (!bParsed)
			{
				bParsed = true;
				if (!FParse::Value(FCommandLine::Get(), TEXT("wlweather="), Value))
				{
					Value = -1;
				}
			}
			return Value;
		}

		void CacheWorld(UWorld* World)
		{
			Cache = FCache();
			Cache.World = World;
			for (TActorIterator<ADirectionalLight> It(World); It; ++It)
			{
				if (UDirectionalLightComponent* Light = It->FindComponentByClass<UDirectionalLightComponent>())
				{
					Cache.Sun = Light;
					break;
				}
			}
			for (TActorIterator<ASkyLight> It(World); It; ++It)
			{
				if (USkyLightComponent* Light = It->FindComponentByClass<USkyLightComponent>())
				{
					Cache.Sky = Light;
					break;
				}
			}
			for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
			{
				if (UExponentialHeightFogComponent* Component = It->FindComponentByClass<UExponentialHeightFogComponent>())
				{
					Cache.Fog = Component;
					Cache.FogFalloff = Component->FogHeightFalloff;
					break;
				}
			}
			for (TActorIterator<AVolumetricCloud> It(World); It; ++It)
			{
				if (It->FindComponentByClass<UVolumetricCloudComponent>())
				{
					Cache.Cloud = *It;
					break;
				}
			}
		}

		// Position in the box around the rider, relative to the box center
		FVector DropLocal(int32 Index, double TimeSeconds)
		{
			const FVector& Seed = DropSeeds[Index];
			// top to bottom through the box, with a slight wind offset toward +X
			const float Drop = FMath::Fmod(Seed.Z * BoxHeight + static_cast<float>(TimeSeconds) * FallSpeed, BoxHeight);
			return FVector(Seed.X * BoxSize - BoxSize * 0.5f + Drop * 0.15f,
				Seed.Y * BoxSize - BoxSize * 0.5f, BoxHeight * 0.8f - Drop);
		}

		void CreateRain(AActor* Focus)
		{
			if (AActor* OldHolder = RainHolder.Get())
			{
				OldHolder->Destroy(); // otherwise the old box (other world or other bike) stays with all its instances
			}
			RainComp = nullptr;
			RainHolder = nullptr;
			RainFocus = nullptr;
			DropSeeds.Reset();
			UWorld* World = Focus ? Focus->GetWorld() : nullptr;
			if (!World)
			{
				return;
			}
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			UMaterialInterface* Rain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Rain.M_Rain"));
			if (!Cube || !Rain)
			{
				bRainUnavailable = true;
				return; // no material, no rain (materials are created in setup_materials.py)
			}
			// separate actor: the bike itself is heavily scaled, its ComponentToWorld would distort the drops
			AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Focus->GetActorLocation()));
			if (!Holder)
			{
				bRainUnavailable = true;
				return;
			}
			USceneComponent* Root = NewObject<USceneComponent>(Holder);
			Holder->SetRootComponent(Root);
			Root->RegisterComponent();
			UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(Holder);
			Comp->SetStaticMesh(Cube);
			// own material instance: thin streaks need less opacity, otherwise they look like white scratches
			UMaterialInstanceDynamic* RainDrop = UMaterialInstanceDynamic::Create(Rain, Holder);
			RainDrop->SetScalarParameterValue(TEXT("Opacity"), 0.25f);
			RainDrop->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.5f, 0.55f, 0.62f));
			Comp->SetMaterial(0, RainDrop);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetupAttachment(Root);
			Comp->RegisterComponent();
			FRandomStream Random(42);
			for (int32 i = 0; i < NumDrops; ++i)
			{
				DropSeeds.Add(FVector(Random.FRand(), Random.FRand(), Random.FRand()));
				Comp->AddInstance(FTransform(FRotator::ZeroRotator, DropLocal(i, 0.0), DropScale), false);
			}
			Comp->UpdateBounds();
			RainHolder = Holder;
			RainComp = Comp;
			RainFocus = Focus;
		}

		void UpdateRain(UWorld* World, AActor* Focus, bool bRain)
		{
			if (bRainUnavailable)
			{
				return;
			}
			if (!bRain)
			{
				// in sun and fog create no instances at all, just hide existing ones
				if (UInstancedStaticMeshComponent* Hidden = RainComp.Get())
				{
					Hidden->SetVisibility(false);
				}
				return;
			}
			if (!RainComp.IsValid() || RainFocus.Get() != Focus)
			{
				CreateRain(Focus);
			}
			UInstancedStaticMeshComponent* Comp = RainComp.Get();
			AActor* Holder = RainHolder.Get();
			if (!Comp || !Holder)
			{
				return;
			}
			Comp->SetVisibility(true);
			const FVector Base = Focus->GetActorLocation();
			Holder->SetActorLocation(Base);
			const double T = World->GetTimeSeconds();
			// shrink drops right in front of the camera (don't pull them away): otherwise a white blob covers the screen
			FVector Camera = Base;
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (PC->PlayerCameraManager)
				{
					Camera = PC->PlayerCameraManager->GetCameraLocation();
				}
			}
			TArray<FTransform> Transforms;
			Transforms.SetNumUninitialized(NumDrops);
			for (int32 i = 0; i < NumDrops; ++i)
			{
				const FVector Local = DropLocal(i, T);
				const bool bTooClose = FVector::DistSquared(Base + Local, Camera) < 250.f * 250.f;
				Transforms[i] = FTransform(FRotator::ZeroRotator, Local, bTooClose ? FVector(0.0001f) : DropScale);
			}
			Comp->BatchUpdateInstancesTransforms(0, Transforms, false, false); // transforms only, no proxy rebuild per frame
		}
	}

	const TCHAR* Name(int32 Mode)
	{
		static const TCHAR* const Names[NumModes] = { TEXT("Sonne"), TEXT("Bewölkt"), TEXT("Regen"), TEXT("Nebel") };
		return Names[FMath::Clamp(Mode, 0, NumModes - 1)];
	}

	float Cloudiness(int32 Mode)
	{
		switch (Mode)
		{
		case 1: return 1.f;
		case 2: return 1.f;
		default: return 0.f;
		}
	}

	int32 EffectiveMode(int32 ProfileMode)
	{
		// 80.2 the demo cycle wins, its step comes from the ride clock of this frame
		const WLDevCycle::FBlend Cycle = WLDevCycle::Current();
		if (Cycle.From >= 0)
		{
			return WLDevCycle::Weather(Cycle.Alpha < 0.5f ? Cycle.From : Cycle.To);
		}
		const int32 Dev = DevMode();
		return FMath::Clamp(Dev >= 0 ? Dev : ProfileMode, 0, NumModes - 1);
	}

	float Wetness(int32 Mode)
	{
		return Mode == 2 ? 1.f : 0.f;
	}

	float FogExtra(int32 Mode)
	{
		return Mode == 3 ? 6.f : 0.f;
	}

	void Apply(UWorld* World, int32 Mode, AActor* Focus)
	{
		if (!World)
		{
			return;
		}
		if (!Cache.World.IsValid() || Cache.World.Get() != World)
		{
			CacheWorld(World);
		}
		Mode = EffectiveMode(Mode);
		if (World->GetMapName().Contains(TEXT("Station")))
		{
			// 26.1 No weather inside the station: rain and snow would fall into space
			Mode = 0;
		}
		// 80.2 while the demo cycle changes the weather, its two states are blended: clouds build up
		// before the rain starts instead of switching over
		float Cloud = Cloudiness(Mode);
		float Wet = Wetness(Mode);
		float Fog = FogExtra(Mode);
		const WLDevCycle::FBlend Cycle = WLDevCycle::Current();
		if (Cycle.From >= 0 && !World->GetMapName().Contains(TEXT("Station")))
		{
			const int32 From = WLDevCycle::Weather(Cycle.From);
			const int32 To = WLDevCycle::Weather(Cycle.To);
			Cloud = FMath::Lerp(Cloudiness(From), Cloudiness(To), Cycle.Alpha);
			Wet = FMath::Lerp(Wetness(From), Wetness(To), Cycle.Alpha);
			Fog = FMath::Lerp(FogExtra(From), FogExtra(To), Cycle.Alpha);
		}

		if (AActor* CloudActor = Cache.Cloud.Get())
		{
			CloudActor->SetActorHiddenInGame(Cloud <= 0.f);
		}
		if (UDirectionalLightComponent* Light = Cache.Sun.Get())
		{
			// WLDayNight set the daytime values; only the cloud dimming is added here
			const float Dim = FMath::Clamp(0.55f * Cloud + 0.04f * Fog, 0.f, 0.85f);
			Light->SetIntensity(Light->Intensity * (1.f - Dim));
			if (Dim > 0.f)
			{
				Light->SetLightColor(FMath::Lerp(Light->GetLightColor(), FLinearColor(0.75f, 0.78f, 0.82f, 1.f), 0.6f * Dim));
			}
		}
		if (USkyLightComponent* Sky = Cache.Sky.Get())
		{
			// a solid cloud cover scatters the light more evenly: a bit more sky light instead of sun
			Sky->SetIntensity(Sky->Intensity * (1.f + 0.2f * Cloud));
		}
		if (UExponentialHeightFogComponent* FogComp = Cache.Fog.Get())
		{
			// fog adds density instead of scaling the map's haze: a mountain map keeps its air clear, and the
			// weather has to be visible there too (the rain still just thickens the haze a little)
			FogComp->SetFogDensity(FogComp->FogDensity * (1.f + 0.4f * Wet) + Fog * FogDensityPerStep);
			// The maps' fog actors stand at the world origin, the pass roads hundreds of meters above them:
			// the layer's falloff would keep that air clear however thick the fog gets. With fog the layer is
			// stretched over the whole valley, without it the map's own falloff comes back.
			FogComp->SetFogHeightFalloff(Fog > 0.f ? 0.0001f : Cache.FogFalloff);
			if (Fog > 0.f)
			{
				FogComp->SetFogInscatteringColor(FMath::Lerp(FogComp->FogInscatteringLuminance,
					FLinearColor(0.55f, 0.57f, 0.6f, 1.f), 0.7f));
			}
		}

		static TWeakObjectPtr<UMaterialParameterCollection> WetCollection;
		static bool bSearched = false;
		if (!WetCollection.IsValid() && !bSearched)
		{
			bSearched = true;
			WetCollection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Weather.MPC_Weather"));
		}
		if (UMaterialParameterCollection* Collection = WetCollection.Get())
		{
			UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Wet"), Wet);
		}

		UpdateRain(World, Focus, Wet > 0.f);
	}
}
