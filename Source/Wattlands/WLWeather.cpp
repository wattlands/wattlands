#include "WLWeather.h"

#include "WLDetail.h"
#include "WLDayNight.h"
#include "WLLook.h"
#include "WLParticles.h"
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
			TWeakObjectPtr<UVolumetricCloudComponent> CloudComp;
			// 105.12: the map's own cloud layer, restored as the cover closes over the fair-weather cumulus
			float FullBottom = 5.f;
			float FullHeight = 10.f;
			float FullMaxDist = 50.f;
			float FullViewScale = 1.f;
			float FullReflScale = 1.f;
			float FullCoverage = 0.f;
			TWeakObjectPtr<UMaterialInstanceDynamic> FairMID;
			bool bFairTried = false;
		};
		FCache Cache;

		// Rain (107.2): streaks on camera-facing quads in a box around the rider, and rings where drops hit the road.
		// The drops hang in the world and the box moves over them; a streak shows the way a drop moves against the
		// camera, so the rain comes towards a fast rider instead of falling like bars.
		constexpr int32 NumDrops = 3000;
		constexpr int32 NumSplashes = 160;
		// ponytail: box 30 x 30 x 20 m; more density only costs instances
		constexpr float BoxSize = 3000.f; // cm
		constexpr float BoxHeight = 2000.f;
		const FVector FallVelocity(130.f, 60.f, -900.f); // cm/s, with a little wind
		constexpr float ShutterSeconds = 1.f / 40.f;     // a streak is as long as the drop moves in this time
		constexpr float DropWidth = 0.012f;              // of the 1 m plane; the soft rim shows about half of it
		constexpr float SplashSeconds = 0.25f;
		constexpr float SplashRadius = 700.f;
		TWeakObjectPtr<UInstancedStaticMeshComponent> RainComp;
		TWeakObjectPtr<UInstancedStaticMeshComponent> SplashComp;
		FVector LastCamera = FVector::ZeroVector;  // camera of the last rain frame, for its velocity
		FVector CameraVelocity = FVector::ZeroVector;
		double LastRainTime = -1.0;
		bool bRainBounds = false;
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
					// 107.1: clouds draw moving shadows on the slopes. No setter, so the flag needs a new proxy
					if (WLLook::HasCloudShadows(World->GetMapName()) && !Light->bCastCloudShadows)
					{
						Light->bCastCloudShadows = true;
						Light->CloudShadowStrength = 0.45f; // at 0.7 a pass under a cloud looked overcast
						Light->CloudShadowExtent = 12.f; // km around the camera; the default 150 blurs single clouds
						Light->MarkRenderStateDirty();
					}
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
				if (UVolumetricCloudComponent* Comp = It->FindComponentByClass<UVolumetricCloudComponent>())
				{
					Cache.Cloud = *It;
					Cache.CloudComp = Comp;
					Cache.FullBottom = Comp->LayerBottomAltitude;
					Cache.FullHeight = Comp->LayerHeight;
					Cache.FullMaxDist = Comp->TracingMaxDistance;
					Cache.FullViewScale = Comp->ViewSampleCountScale;
					Cache.FullReflScale = Comp->ReflectionViewSampleCountScaleValue;
					break;
				}
			}
		}

		// 105.12 Fair-weather cumulus (Coast, "Sunny"): the engine cloud material's coverage parameter
		FName CoverageParam()
		{
			static const FName Name(TEXT("Cloud_GlobalCoverage"));
			return Name;
		}

		// Cloud_GlobalCoverage is an offset (positive = more cover, the engine material's default is -0.2): the fair
		// clouds add this much to it on their thin low layer, which keeps them sparse. -wlfaircloud=0.13 tunes it
		// without a rebuild, 0 turns them off.
		// ponytail: one value picked on a screenshot for the engine material; a Coast cloud material if it never fits
		float FairCoverage()
		{
			static const float Value = []
			{
				float Parsed = 0.13f;
				FParse::Value(FCommandLine::Get(), TEXT("wlfaircloud="), Parsed);
				return FMath::Clamp(Parsed, 0.f, 1.f);
			}();
			return Value;
		}

		// Wraps the cloud material in a MID once per world; null when the material has no coverage parameter
		// (then the sunny sky stays empty as before)
		UMaterialInstanceDynamic* FairClouds()
		{
			if (UMaterialInstanceDynamic* Existing = Cache.FairMID.Get())
			{
				return Existing;
			}
			if (Cache.bFairTried)
			{
				return nullptr;
			}
			Cache.bFairTried = true;
			UVolumetricCloudComponent* Comp = Cache.CloudComp.Get();
			UMaterialInterface* Base = Comp ? Comp->GetMaterial() : nullptr; // loaded in OnRegister
			if (!Base || !Base->GetScalarParameterValue(FHashedMaterialParameterInfo(CoverageParam()), Cache.FullCoverage))
			{
				UE_LOG(LogTemp, Warning, TEXT("WL weather: cloud material has no %s, no fair-weather clouds"), *CoverageParam().ToString());
				return nullptr;
			}
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Comp->GetOwner());
			Comp->SetMaterial(MID); // the component's MaterialLifetimePtr keeps the MID alive
			Cache.FairMID = MID;
			UE_LOG(LogTemp, Display, TEXT("WL weather: fair clouds, coverage %.2f (the map's %.2f)"),
				Cache.FullCoverage + FairCoverage(), Cache.FullCoverage);
			return MID;
		}

		// Position of a drop relative to the rider at Base: fixed in the world, wrapped into the box around it
		FVector DropLocal(const FVector& Seed, double TimeSeconds, const FVector& Base)
		{
			return WLParticles::WrapLocal(Seed, TimeSeconds, FallVelocity, Base, BoxSize, BoxHeight);
		}

		UInstancedStaticMeshComponent* RainQuads(AActor* Holder, UStaticMesh* Quad, UMaterialInterface* Material, int32 Count)
		{
			UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(Holder);
			Comp->SetStaticMesh(Quad);
			Comp->SetNumCustomDataFloats(2); // fade and shape seed, see M_Rain
			Comp->SetMaterial(0, Material);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetupAttachment(Holder->GetRootComponent());
			Comp->RegisterComponent();
			for (int32 i = 0; i < Count; ++i)
			{
				Comp->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), false);
				Comp->SetCustomDataValue(i, 0, 1.f);
			}
			return Comp;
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
			UStaticMesh* Quad = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
			UMaterialInterface* Rain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Particle_Rain.MI_Particle_Rain"));
			UMaterialInterface* Splash = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Particle_Splash.MI_Particle_Splash"));
			if (!Quad || !Rain || !Splash)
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
			FRandomStream Random(42);
			for (int32 i = 0; i < NumDrops; ++i)
			{
				DropSeeds.Add(FVector(Random.FRand(), Random.FRand(), Random.FRand()));
			}
			RainHolder = Holder;
			RainComp = RainQuads(Holder, Quad, Rain, NumDrops);
			SplashComp = RainQuads(Holder, Quad, Splash, NumSplashes);
			LastCamera = FVector::ZeroVector;
			LastRainTime = -1.0;
			bRainBounds = false;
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
				if (UInstancedStaticMeshComponent* Hidden = SplashComp.Get())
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
			UInstancedStaticMeshComponent* Splashes = SplashComp.Get();
			if (!Comp || !Splashes || !Holder)
			{
				return;
			}
			Comp->SetVisibility(true);
			Splashes->SetVisibility(true);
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
			const double Dt = T - LastRainTime;
			if (LastRainTime >= 0.0 && Dt > UE_SMALL_NUMBER)
			{
				const FVector Moved = Camera - LastCamera;
				// a camera cut is no movement: keep the last velocity
				CameraVelocity = Moved.Size() < 3000.0 * Dt ? Moved / Dt : CameraVelocity;
			}
			LastCamera = Camera;
			LastRainTime = T;
			const FVector Relative = FallVelocity - CameraVelocity;
			const FVector Along = Relative.GetSafeNormal();
			const FVector DropScale(FMath::Min(Relative.Size() * ShutterSeconds, 60.0) / 100.0, DropWidth, 1.0);
			const FVector LocalCamera = Camera - Base;
			TArray<FTransform> Transforms;
			Transforms.SetNumUninitialized(NumDrops);
			for (int32 i = 0; i < NumDrops; ++i)
			{
				const FVector Local = DropLocal(DropSeeds[i], T, Base);
				const bool bTooClose = FVector::DistSquared(Local, LocalCamera) < 120.f * 120.f;
				Transforms[i] = FTransform(WLParticles::FaceCamera(Local, LocalCamera, Along), Local, bTooClose ? FVector::ZeroVector : DropScale);
			}
			Comp->BatchUpdateInstancesTransforms(0, Transforms, false, false); // transforms only, no proxy rebuild per frame

			// Rings on the plane the bike stands on; each one lives a quarter second at a new place.
			// ponytail: the plane of the bike, so rings beside a crowned or bending road hang a few cm off;
			// the depth fade hides that within the 7 m circle
			const FTransform Ground(Focus->GetActorQuat(), FVector::ZeroVector);
			TArray<FTransform> Rings;
			Rings.SetNumUninitialized(NumSplashes);
			for (int32 i = 0; i < NumSplashes; ++i)
			{
				const double Clock = T / SplashSeconds + double(i) / NumSplashes;
				const double Age = FMath::Frac(Clock);
				FRandomStream Place(int32(FMath::FloorToDouble(Clock)) * NumSplashes + i);
				const FVector2D Spot(Place.FRandRange(-SplashRadius, SplashRadius), Place.FRandRange(-SplashRadius, SplashRadius));
				Rings[i] = FTransform(Ground.GetRotation(), Ground.TransformPosition(FVector(Spot, 1.5)), FVector(0.02 + 0.09 * Age));
				Splashes->SetCustomDataValue(i, 0, float(1.0 - Age), false);
			}
			Splashes->BatchUpdateInstancesTransforms(0, Rings, false, false);
			if (!bRainBounds)
			{
				bRainBounds = true; // made at size zero; the box around the rider keeps its size from here on
				Comp->UpdateBounds();
				Comp->MarkRenderTransformDirty();
				Splashes->UpdateBounds();
				Splashes->MarkRenderTransformDirty();
			}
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

	bool IsSandstorm(int32 Mode, const FString& Map)
	{
		return Mode == 3 && Map.Contains(TEXT("Desert"));
	}

	const TCHAR* Name(int32 Mode, const FString& Map)
	{
		return IsSandstorm(Mode, Map) ? TEXT("Sandsturm") : Name(Mode);
	}

	FLinearColor FogColor(const FString& Map)
	{
		return Map.Contains(TEXT("Desert")) ? FLinearColor(0.6f, 0.46f, 0.36f, 1.f) : FLinearColor(0.55f, 0.57f, 0.6f, 1.f);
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

	float StandingWet(const FString& Map)
	{
		static const bool bDry = FParse::Param(FCommandLine::Get(), TEXT("wldry")); // to measure what the wet road costs
		return bDry ? 0.f : WLLook::RoadWet(Map) * (WLDetail::Get() >= 1 ? 1.f : 0.5f);
	}

	float Wetness(int32 Mode, const FString& Map)
	{
		return Map.Contains(TEXT("Ice")) ? 0.f : Wetness(Mode);
	}

	float FogExtra(int32 Mode)
	{
		return Mode == 3 ? 6.f : 0.f;
	}

	static float AppliedSunDim = 0.f;
	static float AppliedSkyGain = 1.f;

	float SunDim()
	{
		return AppliedSunDim;
	}

	float SkyGain()
	{
		return AppliedSkyGain;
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
		float Wet = Wetness(Mode); // the light of a rainy sky, also where it falls as snow
		float WetRoad = Wetness(Mode, World->GetMapName()); // 118.1
		float Fog = FogExtra(Mode);
		const WLDevCycle::FBlend Cycle = WLDevCycle::Current();
		if (Cycle.From >= 0 && !World->GetMapName().Contains(TEXT("Station")))
		{
			const int32 From = WLDevCycle::Weather(Cycle.From);
			const int32 To = WLDevCycle::Weather(Cycle.To);
			Cloud = FMath::Lerp(Cloudiness(From), Cloudiness(To), Cycle.Alpha);
			Wet = FMath::Lerp(Wetness(From), Wetness(To), Cycle.Alpha);
			WetRoad = FMath::Lerp(Wetness(From, World->GetMapName()), Wetness(To, World->GetMapName()), Cycle.Alpha);
			Fog = FMath::Lerp(FogExtra(From), FogExtra(To), Cycle.Alpha);
		}

		// 105.12 "Sunny" keeps a few fair-weather cumulus instead of an empty gradient (107.1: in the worlds
		// of WLLook::FairCloudBaseKm, before that on the Coast alone): the same cloud layer, low and thin, sparse and traced with a third
		// of the samples (ViewSampleCountScale 0.5 cost 2 fps at the bridge spot). Cloud (0 sun .. 1 cover) blends
		// back to the map's own layer, so cloudy looks as before and rain a little denser; fog empties the sky
		// (coverage -1), it hides the sky anyway.
		const float FairBaseKm = WLLook::FairCloudBaseKm(World->GetMapName());
		const float Fair = FairBaseKm > 0.f
			? 1.f - FMath::Clamp(Fog / FogExtra(3), 0.f, 1.f) : 0.f;
		// 123.4: at night they would only hide the stars, and they cost 2 to 3 ms
		const bool bStars = WLLook::HasStars(World->GetMapName()) && WLDayNight::CurrentNight() > 0.5f;
		const bool bFair = Fair > 0.f && !bStars && FairCoverage() > 0.f && FairClouds() != nullptr;
		if (AActor* CloudActor = Cache.Cloud.Get())
		{
			CloudActor->SetActorHiddenInGame(Cloud <= 0.f && !bFair);
		}
		UVolumetricCloudComponent* CloudComp = Cache.CloudComp.Get();
		if (UMaterialInstanceDynamic* FairMID = Cache.FairMID.Get(); FairMID && CloudComp)
		{
			// all setters skip unchanged values, so this costs nothing per frame outside a blend
			const float FairCover = FMath::Lerp(-1.f, Cache.FullCoverage + FairCoverage(), Fair);
			FairMID->SetScalarParameterValue(CoverageParam(), FMath::Lerp(FairCover, Cache.FullCoverage + 0.15f * Wet, Cloud));
			CloudComp->SetLayerBottomAltitude(FMath::Lerp(FairBaseKm, Cache.FullBottom, Cloud));
			CloudComp->SetLayerHeight(FMath::Lerp(2.5f, Cache.FullHeight, Cloud));
			CloudComp->SetTracingMaxDistance(FMath::Lerp(25.f, Cache.FullMaxDist, Cloud));
			CloudComp->SetViewSampleCountScale(FMath::Lerp(0.35f, Cache.FullViewScale, Cloud)); // 34 instead of 96 samples
			CloudComp->SetReflectionViewSampleCountScale(FMath::Lerp(0.15f, Cache.FullReflScale, Cloud)); // sky capture
		}
		AppliedSunDim = FMath::Clamp(0.55f * Cloud + 0.38f * Wet + 0.04f * Fog, 0.f, 0.93f);
		AppliedSkyGain = 1.f + 0.2f * Cloud + 0.5f * Wet;
		if (UDirectionalLightComponent* Light = Cache.Sun.Get())
		{
			// WLDayNight set the daytime values; only the cloud dimming is added here
			const float Dim = AppliedSunDim;
			Light->SetIntensity(Light->Intensity * (1.f - Dim));
			if (Dim > 0.f)
			{
				Light->SetLightColor(FMath::Lerp(Light->GetLightColor(), FLinearColor(0.75f, 0.78f, 0.82f, 1.f), 0.6f * Dim));
			}
		}
		if (USkyLightComponent* Sky = Cache.Sky.Get())
		{
			// a solid cloud cover scatters the light more evenly: a bit more sky light instead of sun
			Sky->SetIntensity(Sky->Intensity * AppliedSkyGain); // 107.2: under rain clouds hardly a shadow is left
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
			// The second layer is the morning mist: in the valley of the Alps half as dense every 100 m up (120.1), over the
			// river of the Jungle every 40 m (119.4). 0 on the other maps, set on every one so that no value is carried over
			const float Valley = WLLook::ValleyMist(World->GetMapName(), WLDayNight::CurrentHour());
			const float Mist = WLLook::Mist(World->GetMapName(), WLDayNight::CurrentHour());
			const float Sea = WLLook::SeaMist(World->GetMapName(), WLDayNight::CurrentHour()); // 125.1
			FogComp->SetSecondFogHeightFalloff(Sea > 0.f ? WLLook::SeaMistFalloff : Mist > 0.f ? 0.25f : 0.1f);
			FogComp->SetSecondFogHeightOffset(WLLook::ValleyMistBaseCm(World->GetMapName())); // 122
			FogComp->SetSecondFogDensity(FMath::Max3(0.008f * Valley, 0.03f * Mist, WLLook::SeaMistDensity * Sea) * (1.f - 0.5f * Cloud));
			if (Fog > 0.f)
			{
				FogComp->SetFogInscatteringColor(FMath::Lerp(FogComp->FogInscatteringLuminance,
					FogColor(World->GetMapName()) * (World->GetMapName().Contains(TEXT("Desert"))
						? FMath::Lerp(1.f, 0.12f, WLDayNight::CurrentNight()) : 1.f), 0.7f)); // 123.4: dust does not glow at night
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
			UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Wet"),
				FMath::Max(WetRoad, StandingWet(World->GetMapName()))); // 117.1: the road only, light, haze and rain keep the weather
		}

		UpdateRain(World, Focus, WetRoad > 0.f);
	}
}
