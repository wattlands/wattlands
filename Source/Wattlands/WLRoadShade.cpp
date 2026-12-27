// 126.3: what stands between the road and the sun (WLShade.h), for the lights of the bikes
#include "WLRoad.h"

#include "Algo/AnyOf.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/Material.h"

void AWLRoad::BuildShade()
{
	Shade.Reset();
	if (!GetWorld() || !GetWorld()->IsGameWorld())
	{
		return; // the editor builds the road for the bake, nobody rides there
	}
	const double Start = FPlatformTime::Seconds();
	// The sky and the backdrops of the map have a collision, and the road runs inside some of them
	Backdrops.Reset();
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		Backdrops.Add(*It);
	}
	TSet<const UObject*> Moving;
	const auto Leave = [&Moving](const UObject* Comp) { Moving.Add(Comp); };
	for (const UStaticMeshComponent* Car : RailCars) { Leave(Car); }
	for (const FCar& Car : Cars) { Leave(Car.Body); }
	for (const FWLShip& Ship : OrbitShips) { Leave(Ship.Mesh); }
	for (const FWLRover& Rover : DeckRovers) { Leave(Rover.Mesh); }
	for (const FWLDrone& Drone : StationDrones) { Leave(Drone.Mesh); }
	for (const FWLDrift& Drift : StationDrift) { Leave(Drift.Comp); }
	for (const FSailing& Boat : Sailing)
	{
		for (const UStaticMeshComponent* Part : Boat.Parts) { Leave(Part); }
	}
	for (const UObject* Comp : TArray<const UObject*>{ WheelRotor.Get(), WheelCabins.Get(), LiftCabins.Get(), CamelBodies.Get(), Airship.Get(), StationShip.Get(),
		Tractor.Get(), Plough.Get(), StationCabins[0].Get(), StationCabins[1].Get(), StationCabins[2].Get() })
	{
		Leave(Comp);
	}
	for (const UHierarchicalInstancedStaticMeshComponent* Ground : GroundScatterComponents)
	{
		Leave(Ground); // grass and ferns, up to three million
	}
	TInlineComponentArray<UStaticMeshComponent*> Comps(this);
	for (const UStaticMeshComponent* Comp : Comps)
	{
		const UStaticMesh* Mesh = Comp->GetStaticMesh();
		// Ribbons (road, walls, the tube of the tunnel) are long bent pieces, a box says nothing; IsUnderRoof knows the roofs
		if (!Mesh || !Comp->CastShadow || !Comp->IsVisible() || Comp->IsA<USplineMeshComponent>() || Moving.Contains(Comp)
			|| (Comp->GetAttachParent() && Moving.Contains(Comp->GetAttachParent())))
		{
			continue;
		}
		// Trees by name ("tree" alone is in "street" too): some have M_Foliage, the firs sit on the plain M_Gltf
		static const TCHAR* const Trees[] = { TEXT("_tree"), TEXT("tree_"), TEXT("fir_"), TEXT("pine"), TEXT("palm"), TEXT("sapling"), TEXT("larch"), TEXT("jacaranda"),
			TEXT("spruce"), TEXT("birch"), TEXT("cypress"), TEXT("olive") };
		const FString Name = Mesh->GetName();
		bool bCrown = Algo::AnyOf(Trees, [&Name](const TCHAR* Tree) { return Name.Contains(Tree); });
		for (int32 Slot = 0; Slot < Comp->GetNumMaterials() && !bCrown; ++Slot)
		{
			const UMaterialInterface* Material = Comp->GetMaterial(Slot);
			const UMaterial* Base = Material ? Material->GetMaterial() : nullptr;
			bCrown = Base && Base->GetName().Contains(TEXT("Foliage"));
		}
		const FBox Box = Mesh->GetBoundingBox();
		if (const UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Comp))
		{
			for (int32 i = 0; i < Instanced->GetInstanceCount(); ++i)
			{
				FTransform At;
				if (Instanced->GetInstanceTransform(i, At, true))
				{
					Shade.Add(Box, At, bCrown);
				}
			}
		}
		else
		{
			Shade.Add(Box, Comp->GetComponentTransform(), bCrown);
		}
	}
	int32 Crowns = 0;
	for (const WLShade::FCaster& Caster : Shade.Casters)
	{
		Crowns += Caster.bCrown ? 1 : 0;
	}
	UE_LOG(LogTemp, Display, TEXT("WL shade: %d casters (%d crowns) in %d cells, %.0f ms"), Shade.Casters.Num(), Crowns, Shade.Cells.Num(),
		(FPlatformTime::Seconds() - Start) * 1000.0);
}

bool AWLRoad::IsInShade(const FVector& At, const FVector& ToSun) const
{
	return Shade.Blocked(At, ToSun);
}

bool AWLRoad::IsBehindMountain(const FVector& At, const FVector& ToSun) const
{
	// Beside the backdrops only the landscape has a collision
	FCollisionQueryParams Params(FName(TEXT("WLShade")), false);
	for (const TWeakObjectPtr<AActor>& Backdrop : Backdrops)
	{
		Params.AddIgnoredActor(Backdrop.Get());
	}
	FHitResult Hit;
	return ToSun.Z > 0.f && GetWorld()->LineTraceSingleByObjectType(Hit, At, At + ToSun * 300000.f,
		FCollisionObjectQueryParams(ECC_WorldStatic), Params);
}
