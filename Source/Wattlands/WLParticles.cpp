#include "WLParticles.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"

namespace WLParticles
{
	float DustRate(float SpeedKmh)
	{
		// ponytail: fixed rates, finer only if the cloud looks too coarse
		return FMath::Clamp((SpeedKmh - 8.f) / 3.f, 0.f, 35.f);
	}

	EFall FallForMap(const FString& Map)
	{
		// 82.4: the jungle falls nothing; its insects run on their own (bJungle in Apply)
		if (Map.Contains(TEXT("Ice")))
		{
			return EFall::Snow;
		}
		if (Map.Contains(TEXT("Neon")))
		{
			return EFall::Stars;
		}
		if (Map.Contains(TEXT("Desert")))
		{
			return EFall::Sand;
		}
		return EFall::None;
	}

	float FallRate(EFall Kind)
	{
		return Kind == EFall::Stars ? 6.f : 0.f; // 117.2: a few slow sparks; 15 white ones read as snow
	}

	FSnowfall Snowfall(int32 WeatherMode)
	{
		switch (WeatherMode)
		{
		case 1: return { 450, FVector(40.f, 20.f, -120.f), 1.f, 0.5f };
		case 2: return { 900, FVector(380.f, 160.f, -180.f), 1.f, 1.f };
		case 3: return { 250, FVector(15.f, 8.f, -60.f), 1.f, 0.f };
		default: return { 120, FVector(10.f, 5.f, -30.f), 0.5f, 0.f }; // a little glitter in the sun
		}
	}

	FSandstorm Sandstorm(int32 WeatherMode)
	{
		return WeatherMode == 3 ? FSandstorm{ 220, 1400.f, 900.f } : WeatherMode == 2 ? FSandstorm() : FSandstorm{ 0, 0.f, 400.f };
	}

	float NearCameraScale(float DistanceCm)
	{
		const float T = FMath::Clamp((DistanceCm - 30.f) / 170.f, 0.f, 1.f);
		return T * T;
	}

	FQuat FaceCamera(const FVector& At, const FVector& Camera, const FVector& Along)
	{
		// The engine plane lies in XY with its normal along +Z
		const FVector Normal = (Camera - At).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		return Along.IsNearlyZero() ? FRotationMatrix::MakeFromZ(Normal).ToQuat()
			: FRotationMatrix::MakeFromXZ(Along, Normal).ToQuat(); // the streak stays exact, the quad turns round it
	}

	float LifeFade(float Age)
	{
		const float A = FMath::Clamp(Age, 0.f, 1.f);
		return FMath::Min(A / 0.15f, 1.f) * (1.f - A);
	}

	namespace
	{
		// A grain of sand, insect or drop in the space around the bike (world coordinates relative to the holder)
		struct FItem
		{
			FVector Pos = FVector::ZeroVector;
			FVector Vel = FVector::ZeroVector;
			float Life = 0.f;
			float MaxLife = 0.f; // life at birth, for the fade (dust, spray)
			float Phase = 0.f; // insects: orbit angle
			float Radius = 0.f;
			float Height = 0.f;
		};

		struct FSet
		{
			TWeakObjectPtr<UInstancedStaticMeshComponent> Comp;
			TArray<FItem> Items;
			float Accu = 0.f; // accumulated spawn rate
			FVector Scale = FVector::OneVector;
		};

		// ponytail: one holder per process; two worlds running at once (multi-client PIE) would tear the holder from each other
		FSet Dust, Fall, Insects, Spray;
		FSet Flakes, Drift; // 118.1: snow, hangs in the world; Drift lies flat over the road
		TWeakObjectPtr<AActor> SnowHolder; // its own holder, which never turns with the bike
		TArray<FVector> SnowSeeds;
		EFall FallKind = EFall::None;
		TWeakObjectPtr<AActor> Holder;
		TWeakObjectPtr<AActor> Focus;
		FRandomStream Random(11);
		bool bUnavailable = false;

		constexpr int32 MaxDust = 90;
		constexpr int32 MaxInsects = 60;
		constexpr int32 MaxSpray = 110;
		constexpr int32 MaxFlakes = 900;
		constexpr int32 MaxDrift = 40;
		constexpr int32 MaxStreaks = 220; // 123.4
		constexpr int32 MaxVeils = 12;

		// 107.2: soft quads (M_Rain), so a puff may be far larger than the hard grain it replaces
		const FVector GrainScale(0.35f, 0.35f, 1.f);
		const FVector InsectScale(0.03f, 0.03f, 1.f);
		const FVector SprayScale(0.14f, 0.14f, 1.f);

		void CreateSet(FSet& Set, AActor* Owner, USceneComponent* Root, UStaticMesh* Mesh, const TCHAR* Material,
			int32 Count)
		{
			UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, Material);
			if (!Mesh || !Mat)
			{
				bUnavailable = true;
				return;
			}
			UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(Owner);
			Comp->SetStaticMesh(Mesh);
			Comp->SetNumCustomDataFloats(2); // fade and shape seed, see M_Rain
			Comp->SetMaterial(0, Mat);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetupAttachment(Root);
			Comp->RegisterComponent();
			Set.Items.SetNum(Count);
			for (int32 i = 0; i < Count; ++i)
			{
				// start invisible; live particles make their instance visible
				Comp->AddInstance(FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector), false);
				Comp->SetCustomDataValue(i, 0, 1.f);
				Comp->SetCustomDataValue(i, 1, Random.FRand());
			}
			Comp->SetVisibility(false);
			Set.Comp = Comp;
		}

		// separate actor: the bike is heavily scaled, its ComponentToWorld would distort the particles
		AActor* SpawnHolder(UWorld* World, const FVector& At)
		{
			AActor* Actor = World ? World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(At)) : nullptr;
			if (Actor)
			{
				USceneComponent* Root = NewObject<USceneComponent>(Actor);
				Actor->SetRootComponent(Root);
				Root->RegisterComponent();
			}
			return Actor;
		}

		// One falling set per world
		void CreateFall(AActor* Owner, USceneComponent* Root, UStaticMesh* Quad, EFall Kind)
		{
			Fall = FSet();
			FallKind = Kind;
			switch (Kind)
			{
			case EFall::Snow:
			case EFall::Sand: // 123.4: the same two sets, with sand in them
				if (AActor* Still = SpawnHolder(Owner->GetWorld(), Owner->GetActorLocation()))
				{
					const bool bSand = Kind == EFall::Sand;
					SnowHolder = Still;
					CreateSet(Flakes, Still, Still->GetRootComponent(), Quad, bSand ? TEXT("/Game/Materials/MI_Particle_SandStreak.MI_Particle_SandStreak")
						: TEXT("/Game/Materials/MI_Particle_Snow.MI_Particle_Snow"), bSand ? MaxStreaks : MaxFlakes);
					CreateSet(Drift, Still, Still->GetRootComponent(), Quad, bSand ? TEXT("/Game/Materials/MI_Particle_SandVeil.MI_Particle_SandVeil")
						: TEXT("/Game/Materials/MI_Particle_Drift.MI_Particle_Drift"), bSand ? MaxVeils : MaxDrift);
					SnowSeeds.Reset(MaxFlakes);
					for (int32 i = 0; i < MaxFlakes; ++i)
					{
						SnowSeeds.Add(FVector(Random.FRand(), Random.FRand(), Random.FRand()));
					}
					for (const FSet* Set : { &Flakes, &Drift })
					{
						if (UInstancedStaticMeshComponent* Comp = Set->Comp.Get())
						{
							Comp->SetBoundsScale(4.f); // the box runs ahead of the camera, which may stand far from the bike
						}
					}
				}
				break;
			case EFall::Stars:
				Fall.Scale = FVector(0.022f, 0.022f, 1.f);
				CreateSet(Fall, Owner, Root, Quad, TEXT("/Game/Materials/MI_Particle_Star.MI_Particle_Star"), 110);
				break;
			default:
				break;
			}
		}

		void Create(AActor* InFocus, EFall Kind)
		{
			if (AActor* Old = Holder.Get())
			{
				Old->Destroy(); // otherwise the previous world's holder stays with all its instances
			}
			if (AActor* Old = SnowHolder.Get())
			{
				Old->Destroy();
			}
			Holder = nullptr;
			SnowHolder = nullptr;
			Focus = nullptr;
			bUnavailable = false;
			Dust = FSet();
			Fall = FSet();
			FallKind = EFall::None;
			Insects = FSet();
			Spray = FSet();
			Flakes = FSet();
			Drift = FSet();
			UWorld* World = InFocus ? InFocus->GetWorld() : nullptr;
			UStaticMesh* Quad = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
			if (!World || !Quad)
			{
				bUnavailable = true;
				return;
			}
			AActor* NewHolder = SpawnHolder(World, InFocus->GetActorLocation());
			if (!NewHolder)
			{
				bUnavailable = true;
				return;
			}
			USceneComponent* Root = NewHolder->GetRootComponent();
			CreateSet(Dust, NewHolder, Root, Quad, TEXT("/Game/Materials/MI_Particle_Dust.MI_Particle_Dust"), MaxDust);
			CreateFall(NewHolder, Root, Quad, Kind);
			CreateSet(Insects, NewHolder, Root, Quad, TEXT("/Game/Materials/MI_Particle_Insect.MI_Particle_Insect"), MaxInsects);
			CreateSet(Spray, NewHolder, Root, Quad, TEXT("/Game/Materials/MI_Particle_Spray.MI_Particle_Spray"), MaxSpray);
			Holder = NewHolder;
			Focus = InFocus;
		}

		// put an empty instance into a dead slot, otherwise the spawn is dropped
		FItem* FreeSlot(FSet& Set)
		{
			for (FItem& Item : Set.Items)
			{
				if (Item.Life <= 0.f)
				{
					return &Item;
				}
			}
			return nullptr;
		}

		// Growth: a puff swells to this many times its size over its life and fades out (LifeFade); 1 = a flake or
		// dot that keeps size and opacity
		void UpdateSet(FSet& Set, float DeltaSeconds, const FVector& Scale, const FVector& Gravity,
			const FVector& ViewWorld, float Growth = 1.f)
		{
			UInstancedStaticMeshComponent* Comp = Set.Comp.Get();
			if (!Comp || Set.Items.Num() == 0)
			{
				return;
			}
			// item positions are relative to the holder; the camera is in world space
			const FTransform ToWorld = Holder.IsValid() ? Holder->GetActorTransform() : FTransform::Identity;
			const FVector View = ToWorld.InverseTransformPosition(ViewWorld);
			bool bAny = false;
			TArray<FTransform> Transforms;
			Transforms.Reserve(Set.Items.Num());
			for (int32 i = 0; i < Set.Items.Num(); ++i)
			{
				FItem& Item = Set.Items[i];
				if (Item.Life > 0.f)
				{
					Item.Life -= DeltaSeconds;
					Item.Vel += Gravity * DeltaSeconds;
					Item.Pos += Item.Vel * DeltaSeconds;
					bAny = true;
					FVector ItemScale = Scale * NearCameraScale(FVector::Dist(Item.Pos, View));
					if (Growth > 1.f)
					{
						const float Age = 1.f - Item.Life / FMath::Max(Item.MaxLife, 0.01f);
						ItemScale *= FMath::Lerp(1.f, Growth, FMath::Clamp(Age, 0.f, 1.f));
						Comp->SetCustomDataValue(i, 0, LifeFade(Age), false);
					}
					Transforms.Add(FTransform(FaceCamera(Item.Pos, View), Item.Pos, ItemScale));
				}
				else
				{
					Transforms.Add(FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector));
				}
			}
			// bMarkRenderStateDirty=false: TransformChanged per instance is enough, otherwise the renderer rebuilds every frame
			Comp->BatchUpdateInstancesTransforms(0, Transforms, false, false);
			Comp->SetVisibility(bAny);
		}

		// 123.4: sand in the wind. Streaks in a flat box round the camera while the storm blows; veils that glide over the
		// ground 10 to 70 m ahead at any other time, each on the ground below it
		void UpdateSand(UWorld* World, const AActor* Bike, int32 WeatherMode, const FVector& View)
		{
			UInstancedStaticMeshComponent* StreakComp = Flakes.Comp.Get();
			UInstancedStaticMeshComponent* VeilComp = Drift.Comp.Get();
			AActor* Still = SnowHolder.Get();
			if (!StreakComp || !VeilComp || !Still)
			{
				return;
			}
			const FSandstorm Sand = Sandstorm(WeatherMode);
			const double T = World->GetTimeSeconds();
			const FVector At = Bike->GetActorLocation();
			const FVector Wind = FRotator(0.f, 40.f, 0.f).Vector();
			Still->SetActorLocation(At);
			TArray<FTransform> Transforms;
			StreakComp->SetVisibility(Sand.Streaks > 0);
			if (Sand.Streaks > 0)
			{
				FVector Ahead = Bike->GetActorForwardVector();
				if (const APlayerController* PC = World->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
				{
					Ahead = PC->PlayerCameraManager->GetCameraRotation().Vector();
				}
				const FVector Centre = View + Ahead * 600.f;
				for (int32 i = 0; i < MaxStreaks; ++i)
				{
					const FVector& Seed = SnowSeeds[i];
					const FVector Pos = Centre + WrapLocal(Seed, T, Wind * Sand.StreakCmS * (0.9 + 0.2 * FMath::Frac(Seed.X * 97.0)), Centre, 2400.0, 400.0);
					const double Size = NearCameraScale(FVector::Dist(Pos, View));
					Transforms.Add(FTransform(FaceCamera(Pos, View, Wind), Pos - At, FVector(1.3 * Size, 0.025 * Size, 1.0)));
				}
				StreakComp->BatchUpdateInstancesTransforms(0, Transforms, false, false);
			}
			VeilComp->SetVisibility(Sand.VeilCmS > 0.f);
			if (Sand.VeilCmS > 0.f)
			{
				constexpr double Box = 6000.0;
				const FVector Centre = At + Bike->GetActorForwardVector().GetSafeNormal2D() * 4000.0;
				Transforms.Reset();
				for (int32 i = 0; i < MaxVeils; ++i)
				{
					const FVector Local = WrapLocal(SnowSeeds[i], T, Wind * Sand.VeilCmS, Centre, Box, 1000.0);
					const double ToEdge = 0.5 * Box - FMath::Max(FMath::Abs(Local.X), FMath::Abs(Local.Y));
					FVector Pos(Centre.X + Local.X, Centre.Y + Local.Y, At.Z);
					FHitResult Hit;
					// The landscape lies 15 cm below the asphalt: 27 cm over it is 12 cm over the road. None on a bank or a rock,
					// where seven metres of veil would cut into the ground
					const bool bGround = World->LineTraceSingleByChannel(Hit, Pos + FVector(0.0, 0.0, 1000.0), Pos - FVector(0.0, 0.0, 1000.0), ECC_WorldStatic);
					Pos.Z = (bGround ? Hit.ImpactPoint.Z : At.Z) + 27.0;
					const FQuat Flat = FRotationMatrix::MakeFromZX(bGround ? FVector(Hit.ImpactNormal) : FVector::UpVector, Wind).ToQuat();
					Transforms.Add(FTransform(Flat, Pos - At, FVector(7.0, 1.0, 1.0)));
					VeilComp->SetCustomDataValue(i, 0, !bGround || Hit.ImpactNormal.Z < 0.97 ? 0.f : float(FMath::Clamp(ToEdge / 1200.0, 0.0, 1.0)), false);
				}
				VeilComp->BatchUpdateInstancesTransforms(0, Transforms, false, false);
			}
			for (UInstancedStaticMeshComponent* Comp : { StreakComp, VeilComp })
			{
				if (Comp->IsVisible() && Comp->Bounds.SphereRadius < 1000.f) // made at size zero, as the flakes
				{
					Comp->UpdateBounds();
					Comp->MarkRenderTransformDirty();
				}
			}
		}

		// 118.1: snow that hangs in the world like the rain, so at 35 km/h it comes towards the rider. Before, the
		// flakes were tied to the bike and rode along with it
		void UpdateSnow(UWorld* World, const AActor* Bike, int32 WeatherMode, const FVector& View)
		{
			UInstancedStaticMeshComponent* FlakeComp = Flakes.Comp.Get();
			UInstancedStaticMeshComponent* DriftComp = Drift.Comp.Get();
			AActor* Still = SnowHolder.Get();
			if (!FlakeComp || !DriftComp || !Still)
			{
				return;
			}
			const FSnowfall Snow = Snowfall(WeatherMode);
			const double T = World->GetTimeSeconds();
			const FVector At = Bike->GetActorLocation();
			Still->SetActorLocation(At);

			// Flakes in a box of 24 x 24 x 10 m, 6 m ahead of the camera
			FVector Ahead = Bike->GetActorForwardVector();
			if (const APlayerController* PC = World->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
			{
				Ahead = PC->PlayerCameraManager->GetCameraRotation().Vector();
			}
			const FVector Centre = View + Ahead * 600.f;
			TArray<FTransform> Transforms;
			Transforms.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), MaxFlakes);
			for (int32 i = 0; i < Snow.Count; ++i)
			{
				const FVector& Seed = SnowSeeds[i];
				const double Phase = 2.0 * UE_DOUBLE_PI * FMath::Frac(Seed.X * 97.0);
				const FVector Pos = Centre + WrapLocal(Seed, T, Snow.Velocity, Centre, 2400.0, 1000.0)
					+ FVector(15.0 * FMath::Sin(T + Phase), 15.0 * FMath::Cos(0.8 * T + Phase), 0.0);
				const double Size = FMath::Lerp(0.015, 0.025, FMath::Frac(Seed.Y * 89.0)) * Snow.Size
					* NearCameraScale(FVector::Dist(Pos, View));
				Transforms[i] = FTransform(FaceCamera(Pos, View), Pos - At, FVector(Size, Size, 1.0));
			}
			FlakeComp->BatchUpdateInstancesTransforms(0, Transforms, false, false);

			// Drift: 3 m long streaks close over the road, along the wind of the snowfall (4 m/s).
			// ponytail: the plane the bike stands on, as for the splashes of the rain; a bend of the ground within 15 m
			// buries or lifts them a little
			DriftComp->SetVisibility(Snow.Drift > 0.f);
			if (Snow.Drift > 0.f)
			{
				constexpr double Box = 3000.0;
				const FVector Wind = Snowfall(2).Velocity * FVector(1.f, 1.f, 0.f);
				const FVector Up = Bike->GetActorUpVector();
				const FQuat Flat = FRotationMatrix::MakeFromZX(Up, Wind).ToQuat();
				Transforms.SetNum(MaxDrift);
				for (int32 i = 0; i < MaxDrift; ++i)
				{
					FVector Pos = WrapLocal(SnowSeeds[i], T, Wind, At, Box, 1000.0);
					const double ToEdge = 0.5 * Box - FMath::Max(FMath::Abs(Pos.X), FMath::Abs(Pos.Y));
					Pos.Z = 6.0 - (Up.X * Pos.X + Up.Y * Pos.Y) / FMath::Max(Up.Z, 0.5);
					Transforms[i] = FTransform(Flat, Pos, FVector(3.0, 0.5, 1.0));
					DriftComp->SetCustomDataValue(i, 0, Snow.Drift * float(FMath::Clamp(ToEdge / 300.0, 0.0, 1.0)), false);
				}
				DriftComp->BatchUpdateInstancesTransforms(0, Transforms, false, false);
			}

			if (!FlakeComp->IsVisible())
			{
				// made at size zero; the moving holder keeps the bounds up to date from here on, except at a standstill
				FlakeComp->SetVisibility(true);
				for (UInstancedStaticMeshComponent* Comp : { FlakeComp, DriftComp })
				{
					Comp->UpdateBounds();
					Comp->MarkRenderTransformDirty();
				}
			}
		}
	}

	void Apply(UWorld* World, AActor* InFocus, float DeltaSeconds, float SpeedKmh, WLPhysics::ESurface Surface,
		bool bWet, bool bJungle, EFall Kind, const FVector& ViewLocation, int32 WeatherMode)
	{
		if (!World || !InFocus || DeltaSeconds <= 0.f)
		{
			return;
		}
		if (!Holder.IsValid() || Focus.Get() != InFocus || FallKind != Kind)
		{
			Create(InFocus, Kind);
		}
		if (bUnavailable)
		{
			return;
		}
		if (AActor* H = Holder.Get())
		{
			// with the rotation: otherwise dust and spray always point along world X instead of behind the bike
			H->SetActorLocationAndRotation(InFocus->GetActorLocation(), InFocus->GetActorRotation());
		}
		const double Now = World->GetTimeSeconds();
		const float Speed = FMath::Max(0.f, SpeedKmh);

		// dust: behind the rear wheel, rises and falls slowly; on gravel, sand and grass (23.9 surfaces)
		const bool bDusty = Surface == WLPhysics::ESurface::Gravel || Surface == WLPhysics::ESurface::Sand
			|| Surface == WLPhysics::ESurface::Grass;
		Dust.Accu += DustRate(Speed) * DeltaSeconds * (bDusty ? 1.f : 0.f);
		for (; Dust.Accu >= 1.f; Dust.Accu -= 1.f)
		{
			if (FItem* Item = FreeSlot(Dust))
			{
				Item->Pos = FVector(Random.FRandRange(-40.f, 40.f), Random.FRandRange(-25.f, 25.f), 15.f);
				Item->Vel = FVector(-Speed * 2.5f + Random.FRandRange(-30.f, 30.f), Random.FRandRange(-40.f, 40.f),
					Random.FRandRange(60.f, 150.f));
				Item->Life = Item->MaxLife = Random.FRandRange(0.6f, 1.2f);
			}
		}

		// falling set: stars drift slowly in neon; every other world falls nothing here (FallRate is 0 there, and no
		// set exists), the snow of the ice world has its own way (UpdateSnow)
		Fall.Accu += FallRate(Kind) * DeltaSeconds;
		for (FItem& Item : Fall.Items)
		{
			if (Item.Life <= 0.f)
			{
				continue;
			}
			if (Item.Pos.Z < 5.f)
			{
				Item.Life = 0.f; // leaving them on the ground would be a second set; fresh ones simply keep falling
			}
		}
		for (; Fall.Accu >= 1.f; Fall.Accu -= 1.f)
		{
			if (FItem* Item = FreeSlot(Fall))
			{
				Item->Pos = FVector(Random.FRandRange(-1200.f, 1200.f), Random.FRandRange(-1200.f, 1200.f),
					Random.FRandRange(200.f, 1400.f));
				Item->Vel = FVector(Random.FRandRange(-15.f, 15.f), Random.FRandRange(-15.f, 15.f),
					Random.FRandRange(-50.f, -25.f));
				Item->Life = Random.FRandRange(10.f, 18.f);
				Item->Phase = Random.FRandRange(0.f, 6.28f);
			}
		}

		// insects: swarm in a cloud around the rider, jungle only
		for (int32 i = 0; i < Insects.Items.Num(); ++i)
		{
			FItem& Item = Insects.Items[i];
			if (!Insects.Comp.IsValid())
			{
				break;
			}
			if (bJungle && Item.Radius <= 0.f)
			{
				Item.Radius = Random.FRandRange(120.f, 450.f);
				Item.Height = Random.FRandRange(20.f, 180.f);
				Item.Phase = Random.FRandRange(0.f, 6.28f);
				Item.Life = 1000000.f; // permanent; the cloud lives as long as the jungle does
			}
			if (Item.Radius > 0.f)
			{
				const float Angle = Item.Phase + static_cast<float>(Now) * (1.2f + 0.3f * FMath::Sin(Item.Phase * 3.f));
				Item.Pos = FVector(FMath::Cos(Angle) * Item.Radius,
					FMath::Sin(Angle) * Item.Radius,
					Item.Height + FMath::Sin(static_cast<float>(Now) * 3.f + Item.Phase) * 25.f);
				if (!bJungle)
				{
					Item.Life = 0.f;
					Item.Radius = 0.f;
				}
			}
		}
		UpdateSet(Insects, DeltaSeconds, InsectScale, FVector::ZeroVector, ViewLocation);

		// spray: when wet behind the bike like dust, only brighter and flying longer
		Spray.Accu += (bWet ? DustRate(Speed) * 0.8f : 0.f) * DeltaSeconds;
		for (; Spray.Accu >= 1.f; Spray.Accu -= 1.f)
		{
			if (FItem* Item = FreeSlot(Spray))
			{
				Item->Pos = FVector(Random.FRandRange(-40.f, 40.f), Random.FRandRange(-25.f, 25.f), 20.f);
				Item->Vel = FVector(-Speed * 3.f + Random.FRandRange(-50.f, 50.f), Random.FRandRange(-50.f, 50.f),
					Random.FRandRange(90.f, 180.f));
				Item->Life = Item->MaxLife = Random.FRandRange(0.3f, 0.6f);
			}
		}

		UpdateSet(Dust, DeltaSeconds, GrainScale, FVector(0.f, 0.f, -180.f), ViewLocation, 3.f);
		UpdateSet(Fall, DeltaSeconds, Fall.Scale, FVector::ZeroVector, ViewLocation);
		if (Kind == EFall::Sand)
		{
			UpdateSand(World, InFocus, WeatherMode, ViewLocation);
		}
		else
		{
			UpdateSnow(World, InFocus, WeatherMode, ViewLocation);
		}
		UpdateSet(Spray, DeltaSeconds, SprayScale, FVector(0.f, 0.f, -600.f), ViewLocation, 2.5f);
	}
}
