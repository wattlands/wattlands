#include "WLParticles.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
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
		return EFall::None;
	}

	float FallRate(EFall Kind)
	{
		switch (Kind)
		{
		case EFall::Snow: return 250.f;
		case EFall::Stars: return 15.f;
		default: return 0.f;
		}
	}

	float NearCameraScale(float DistanceCm)
	{
		const float T = FMath::Clamp((DistanceCm - 30.f) / 170.f, 0.f, 1.f);
		return T * T;
	}

	namespace
	{
		// A grain of sand, insect or drop in the space around the bike (world coordinates relative to the holder)
		struct FItem
		{
			FVector Pos = FVector::ZeroVector;
			FVector Vel = FVector::ZeroVector;
			float Life = 0.f;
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
			bool bTumble = false;
		};

		// ponytail: one holder per process; two worlds running at once (multi-client PIE) would tear the holder from each other
		FSet Dust, Fall, Insects, Spray;
		EFall FallKind = EFall::None;
		TWeakObjectPtr<AActor> Holder;
		TWeakObjectPtr<AActor> Focus;
		FRandomStream Random(11);
		bool bUnavailable = false;

		constexpr int32 MaxDust = 90;
		constexpr int32 MaxInsects = 60;
		constexpr int32 MaxSpray = 110;

		const FVector GrainScale(0.04f, 0.04f, 0.04f);  // 4 cm
		const FVector InsectScale(0.02f, 0.02f, 0.02f); // 2 cm: dots only, no cubes
		const FVector SprayScale(0.03f, 0.03f, 0.15f);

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
			}
			Comp->SetVisibility(false);
			Set.Comp = Comp;
		}

		// One falling set per world: snow and stars are scaled cubes
		void CreateFall(AActor* Owner, USceneComponent* Root, UStaticMesh* Cube, EFall Kind)
		{
			Fall = FSet();
			FallKind = Kind;
			switch (Kind)
			{
			case EFall::Snow:
				Fall.Scale = FVector(0.045f, 0.045f, 0.045f);
				CreateSet(Fall, Owner, Root, Cube, TEXT("/Game/Materials/MI_Particle_Snow.MI_Particle_Snow"), 600);
				break;
			case EFall::Stars:
				Fall.Scale = FVector(0.045f, 0.045f, 0.045f);
				Fall.bTumble = true;
				CreateSet(Fall, Owner, Root, Cube, TEXT("/Game/Materials/MI_Particle_Star.MI_Particle_Star"), 300);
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
			Holder = nullptr;
			Focus = nullptr;
			bUnavailable = false;
			Dust = FSet();
			Fall = FSet();
			FallKind = EFall::None;
			Insects = FSet();
			Spray = FSet();
			UWorld* World = InFocus ? InFocus->GetWorld() : nullptr;
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!World || !Cube)
			{
				bUnavailable = true;
				return;
			}
			// separate actor: the bike is heavily scaled, its ComponentToWorld would distort the particles
			AActor* NewHolder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(InFocus->GetActorLocation()));
			if (!NewHolder)
			{
				bUnavailable = true;
				return;
			}
			USceneComponent* Root = NewObject<USceneComponent>(NewHolder);
			NewHolder->SetRootComponent(Root);
			Root->RegisterComponent();
			CreateSet(Dust, NewHolder, Root, Cube, TEXT("/Game/Materials/MI_Particle_Dust.MI_Particle_Dust"), MaxDust);
			CreateFall(NewHolder, Root, Cube, Kind);
			CreateSet(Insects, NewHolder, Root, Cube, TEXT("/Game/Materials/MI_Particle_Insect.MI_Particle_Insect"), MaxInsects);
			CreateSet(Spray, NewHolder, Root, Cube, TEXT("/Game/Materials/MI_Particle_Spray.MI_Particle_Spray"), MaxSpray);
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

		void UpdateSet(FSet& Set, float DeltaSeconds, const FVector& Scale, const FVector& Gravity,
			bool bTumble = false, const FVector* ViewWorld = nullptr)
		{
			UInstancedStaticMeshComponent* Comp = Set.Comp.Get();
			if (!Comp || Set.Items.Num() == 0)
			{
				return;
			}
			// item positions are relative to the holder; the camera is in world space
			const FTransform ToWorld = ViewWorld && Holder.IsValid() ? Holder->GetActorTransform() : FTransform::Identity;
			bool bAny = false;
			TArray<FTransform> Transforms;
			Transforms.Reserve(Set.Items.Num());
			for (FItem& Item : Set.Items)
			{
				if (Item.Life > 0.f)
				{
					Item.Life -= DeltaSeconds;
					Item.Vel += Gravity * DeltaSeconds;
					Item.Pos += Item.Vel * DeltaSeconds;
					bAny = true;
					// the stars tumble: a fixed tilt that differs per star instead of flat plates
					const FRotator Rot = bTumble ? FRotator(Item.Phase * 40.f, Item.Phase * 57.f, Item.Phase * 23.f)
						: FRotator::ZeroRotator;
					FVector ItemScale = Scale;
					if (ViewWorld)
					{
						ItemScale *= NearCameraScale(FVector::Dist(ToWorld.TransformPosition(Item.Pos), *ViewWorld));
					}
					Transforms.Add(FTransform(Rot, Item.Pos, ItemScale));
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
	}

	void Apply(UWorld* World, AActor* InFocus, float DeltaSeconds, float SpeedKmh, WLPhysics::ESurface Surface,
		bool bWet, bool bJungle, EFall Kind, const FVector& ViewLocation)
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
				Item->Life = Random.FRandRange(0.6f, 1.2f);
			}
		}

		// falling set: snow drops fast in the ice world, stars drift slowly in neon; every other world
		// falls nothing (FallRate is 0 there, and no set exists)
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
				if (Kind == EFall::Snow)
				{
					Item->Pos = FVector(Random.FRandRange(-1200.f, 1200.f), Random.FRandRange(-1200.f, 1200.f),
						Random.FRandRange(200.f, 1400.f));
					Item->Vel = FVector(Random.FRandRange(-40.f, 40.f), Random.FRandRange(-40.f, 40.f),
						Random.FRandRange(-650.f, -450.f));
					Item->Life = 4.f;
					Item->Phase = Random.FRandRange(0.f, 6.28f);
				}
				else
				{
					Item->Pos = FVector(Random.FRandRange(-1200.f, 1200.f), Random.FRandRange(-1200.f, 1200.f),
						Random.FRandRange(200.f, 1400.f));
					Item->Vel = FVector(Random.FRandRange(-15.f, 15.f), Random.FRandRange(-15.f, 15.f),
						Random.FRandRange(-50.f, -25.f));
					Item->Life = Random.FRandRange(10.f, 18.f);
					Item->Phase = Random.FRandRange(0.f, 6.28f);
				}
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
		UpdateSet(Insects, DeltaSeconds, InsectScale, FVector::ZeroVector);

		// spray: when wet behind the bike like dust, only brighter and flying longer
		Spray.Accu += (bWet ? DustRate(Speed) * 0.8f : 0.f) * DeltaSeconds;
		for (; Spray.Accu >= 1.f; Spray.Accu -= 1.f)
		{
			if (FItem* Item = FreeSlot(Spray))
			{
				Item->Pos = FVector(Random.FRandRange(-40.f, 40.f), Random.FRandRange(-25.f, 25.f), 20.f);
				Item->Vel = FVector(-Speed * 3.f + Random.FRandRange(-50.f, 50.f), Random.FRandRange(-50.f, 50.f),
					Random.FRandRange(90.f, 180.f));
				Item->Life = Random.FRandRange(0.3f, 0.6f);
			}
		}

		UpdateSet(Dust, DeltaSeconds, GrainScale, FVector(0.f, 0.f, -180.f));
		UpdateSet(Fall, DeltaSeconds, Fall.Scale, FVector::ZeroVector, Fall.bTumble, &ViewLocation);
		UpdateSet(Spray, DeltaSeconds, SprayScale, FVector(0.f, 0.f, -600.f));
	}
}
