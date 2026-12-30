// 125: what only the island coast has: paved streets in its towns, salt pans, the quay of its harbours, boats under way.
// The models come from Scripts/make_coast_props.py; build_maps.py hands them over in WildProps and HarborProps, one that is
// missing is left out
#include "WLRoad.h"
#include "WLCoast.h"
#include "WLNeon.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

void AWLRoad::AddPropLayers(const TMap<UStaticMesh*, TArray<FTransform>>& Props, float CullMeters)
{
	for (const TPair<UStaticMesh*, TArray<FTransform>>& Pair : Props)
	{
		if (!Pair.Key || Pair.Value.IsEmpty())
		{
			continue;
		}
		UHierarchicalInstancedStaticMeshComponent* Pieces = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Pieces->SetStaticMesh(Pair.Key);
		Pieces->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Pieces->SetCullDistances(static_cast<int32>(CullMeters * 80.f), static_cast<int32>(CullMeters * 100.f));
		Pieces->SetupAttachment(RootComponent);
		Pieces->RegisterComponent();
		Pieces->AddInstances(Pair.Value, false);
		LightLamps(Pieces, Pair.Value);
	}
}

void AWLRoad::AddPropParts(TMap<UStaticMesh*, TArray<FTransform>>& Out, const TCHAR* Name, const FTransform& At) const
{
	for (const TArray<TObjectPtr<UStaticMesh>>* List : { &HarborProps, &WildProps })
	{
		for (UStaticMesh* Mesh : *List)
		{
			if (Mesh && Mesh->GetName().StartsWith(Name))
			{
				Out.FindOrAdd(Mesh).Add(At);
			}
		}
	}
}

USplineComponent* AWLRoad::NetworkSpline(int32 DataEdge) const
{
	return DataEdge == 0 ? Spline.Get() : BranchSplines.IsValidIndex(DataEdge - 1) ? BranchSplines[DataEdge - 1].Get() : nullptr;
}

bool AWLRoad::TownPavingAt(const WLCoast::FStrip& Strip, float AwayM, float Side, float OutM, FTransform& Out) const
{
	const USplineComponent* S = NetworkSpline(Strip.Edge);
	if (!S)
	{
		return false;
	}
	const float D = Strip.AlongM(S->GetSplineLength() / 100.f, AwayM) * 100.f;
	const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	const FVector Right = S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
	// The lido has its promenade on the sea side; everywhere the slabs end where another road comes near
	if (NetworkEdgeIds[Strip.Edge] == TEXT("lido") && Side == SeaSideOf(S))
	{
		return false;
	}
	for (const float Lateral : { 0.4f, WLCoast::StripWidthM })
	{
		if (FindNearest(FVector2D(P + Right * Side * (RoadWidthM * 0.5f + Lateral) * 100.f)).Distance < RoadWidthM * 50.f + 20.f)
		{
			return false;
		}
	}
	if (NearJunction(P, RoadWidthM * 50.f + 600.f))
	{
		return false;
	}
	// Local X along the road and its slope, Y away from it on the right side and towards it on the left. 127.1: with the
	// slope, a level car or bench has one end in the slabs and the other in the air; what stands upright takes the yaw alone
	const FRotator Along = S->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
	Out = FTransform(FRotator(Along.Pitch, Along.Yaw, 0.f),
		P + Right * Side * (RoadWidthM * 0.5f + OutM) * 100.f + FVector(0.f, 0.f, 8.f));
	return true;
}

// 125.4: the streets of the towns: 3.5 m of light slabs along both sides with lamps, benches, palms and a few tables.
// Knobs: the 320 m of WLCoast::TownStrips, the pattern of WLCoast::StripPieces
void AWLRoad::AddNetworkTowns()
{
	TownPaving = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Town_Paving_Coast.M_Town_Paving_Coast"));
	if (!TownPaving)
	{
		TownPaving = ColorMaterial(FLinearColor(0.42f, 0.42f, 0.42f), 0.85f);
	}
	TMap<UStaticMesh*, TArray<FTransform>> Props;
	float PavedCm = 0.f;
	int32 Runs = 0, Tables = 0, TablePlace = INDEX_NONE;
	for (const WLCoast::FStrip& Strip : WLCoast::TownStrips(NetworkData.Edges, NetworkData.Places))
	{
		const USplineComponent* S = NetworkSpline(Strip.Edge);
		if (!S)
		{
			continue;
		}
		const float Length = S->GetSplineLength();
		Tables = Strip.Place == TablePlace ? Tables : 0;
		TablePlace = Strip.Place;
		for (const float Side : { -1.f, 1.f })
		{
			FTransform At;
			float From = -1.f;
			for (float Away = 0.f;; Away += 1.f)
			{
				const bool bPaved = Away < Strip.LengthM && TownPavingAt(Strip, Away, Side, 0.5f * WLCoast::StripWidthM, At);
				if (bPaved)
				{
					From = From < 0.f ? Away : From;
					if (static_cast<int32>(Away) % 2 == 0) // a circle of 2 m every 2 m covers the strip
					{
						MeadowKeepOut.Add(FVector(At.GetLocation().X, At.GetLocation().Y, 200.f)); // no grass through the slabs
					}
				}
				else if (From >= 0.f)
				{
					if (Away - From > 4.f)
					{
						const float A = Strip.AlongM(Length / 100.f, From) * 100.f, B = Strip.AlongM(Length / 100.f, Away - 1.f) * 100.f;
						// 60 cm thick: on a slope the outer edge still reaches the ground
						AddRibbon(WLCoast::StripWidthM, 0.6f, 0.08f, TownPaving, 20.f, false, Side * (RoadWidthM * 0.5f + 0.5f * WLCoast::StripWidthM),
							FMath::Min(A, B) / Length, FMath::Max(A, B) / Length, S, NetworkCullM(1500.f));
						PavedCm += FMath::Abs(B - A);
						++Runs;
					}
					From = -1.f;
				}
				if (Away >= Strip.LengthM)
				{
					break;
				}
			}
			for (const WLCoast::FPiece& Piece : WLCoast::StripPieces(Strip.LengthM))
			{
				if (!TownPavingAt(Strip, Piece.AwayM, Side, Piece.OutM, At))
				{
					continue;
				}
				// What has a front turns it to the road
				const FTransform Front(FRotator(0.f, At.Rotator().Yaw + (Side > 0.f ? 180.f : 0.f), 0.f), At.GetLocation());
				switch (Piece.Kind)
				{
				case WLCoast::EPiece::Lamp:
					AddPropParts(Props, TEXT("street_lamp_01"), Front);
					break;
				case WLCoast::EPiece::Bench:
					AddPropParts(Props, TEXT("painted_wooden_bench"), FTransform(WLParkedRotation(At.Rotator(), Side > 0.f), At.GetLocation()));
					break;
				case WLCoast::EPiece::Palm:
					AddPropParts(Props, static_cast<int32>(Piece.AwayM) % 4 < 2 ? TEXT("palm_date") : TEXT("palm_coconut"),
						FTransform(FRotator(0.f, Piece.AwayM * 137.f, 0.f), At.GetLocation() - FVector(0.f, 0.f, 10.f), FVector(0.6f + 0.02f * (static_cast<int32>(Piece.AwayM) % 9))));
					break;
				case WLCoast::EPiece::Table:
					if (Tables < 3)
					{
						AddPropParts(Props, TEXT("outdoor_table_chair_set_01"), At);
						++Tables;
					}
					break;
				}
				KeepOut.Add(FVector(At.GetLocation().X, At.GetLocation().Y, 80.f));
			}
		}
	}
	AddPropLayers(Props, 600.f);
	UE_LOG(LogTemp, Display, TEXT("WL towns: %.2f km of paving in %d pieces"), PavedCm / 100000.f, Runs);
}

// 125.4: the salt works beside the Strada delle Saline: shallow basins in white, rose and turquoise between low walls of
// earth, heaps of salt, a sluice and two groups of flamingos. No water simulation. Knobs: Columns, Rows, Flock
void AWLRoad::AddNetworkSaltPans()
{
	if (!NetworkData.bSaltPans)
	{
		return;
	}
	constexpr int32 Columns = 4, Rows = 8;
	constexpr float AcrossCm = 3100.f, AlongCm = 4600.f;
	const FRotator Rot(0.f, NetworkData.SaltPansYaw, 0.f); // local X along the road
	const FVector Middle(NetworkData.SaltPans * 100.f, 0.f);
	UInstancedStaticMeshComponent* Surface[] = { AddCubeLayer(ColorMaterial(FLinearColor(0.78f, 0.78f, 0.77f), 0.15f), 2500.f),
		AddCubeLayer(ColorMaterial(FLinearColor(0.62f, 0.33f, 0.36f), 0.15f), 2500.f), AddCubeLayer(ColorMaterial(FLinearColor(0.16f, 0.45f, 0.46f), 0.15f), 2500.f) };
	UInstancedStaticMeshComponent* Earth = AddCubeLayer(ColorMaterial(FLinearColor(0.2f, 0.165f, 0.13f), 0.95f), 1500.f);
	UInstancedStaticMeshComponent* Wood = AddCubeLayer(ColorMaterial(FLinearColor(0.24f, 0.19f, 0.15f), 0.9f), 500.f);
	if (!Surface[0] || !Surface[1] || !Surface[2] || !Earth || !Wood)
	{
		return;
	}
	auto At = [&](float Along, float Across, float Z)
	{
		const FVector P = Middle + Rot.RotateVector(FVector(Along, Across, 0.f));
		return FVector(P.X, P.Y, Z);
	};
	FRandomStream Rng(125);
	TMap<UStaticMesh*, TArray<FTransform>> Props;
	TArray<FVector> Shallow; // the turquoise and rose basins, for the flamingos
	int32 Basins = 0, Birds125 = 0;
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			const float U = (Row - 0.5f * (Rows - 1)) * AlongCm, V = (Column - 0.5f * (Columns - 1)) * AcrossCm;
			float Low = TNumericLimits<float>::Max(), High = -Low;
			bool bRoad = false;
			for (const float SU : { -0.5f, 0.5f })
			{
				for (const float SV : { -0.5f, 0.5f })
				{
					const FVector2D Corner(At(U + SU * AlongCm, V + SV * AcrossCm, 0.f));
					const float Z = TerrainHeight(Corner);
					Low = FMath::Min(Low, Z);
					High = FMath::Max(High, Z);
					bRoad |= FindNearest(Corner).Distance < RoadWidthM * 50.f + 1200.f;
				}
			}
			if (bRoad || High - Low > 40.f || Low < 30.f)
			{
				continue;
			}
			const int32 Paint = (Row * 2 + Column) % 3;
			const FVector Centre = At(U, V, High);
			Surface[Paint]->AddInstance(FTransform(Rot, Centre + FVector(0.f, 0.f, 0.f), FVector(45.f, 30.f, 0.2f)));
			for (const float Sgn : { -1.f, 1.f })
			{
				Earth->AddInstance(FTransform(Rot, At(U, V + Sgn * AcrossCm * 0.5f, High + 10.f), FVector(47.f, 1.f, 0.6f)));
				Earth->AddInstance(FTransform(Rot, At(U + Sgn * AlongCm * 0.5f, V, High + 9.f), FVector(1.f, 31.f, 0.6f)));
			}
			KeepOut.Add(FVector(At(U - 1150.f, V, 0.f).X, At(U - 1150.f, V, 0.f).Y, 2000.f));
			KeepOut.Add(FVector(At(U + 1150.f, V, 0.f).X, At(U + 1150.f, V, 0.f).Y, 2000.f));
			if (Paint == 0 && Basins % 2 == 0) // about a heap in every other white basin, on its wall
			{
				AddPropParts(Props, TEXT("salt_heap"), FTransform(FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f),
					At(U + 1500.f, V + Rng.FRandRange(-900.f, 900.f), High + 5.f), FVector(Rng.FRandRange(0.8f, 1.2f))));
			}
			if (Paint != 0)
			{
				Shallow.Add(FVector(U, V, High + 10.f));
			}
			++Basins;
		}
	}
	if (Basins > 0)
	{
		// The sluice in the wall towards the road: two posts, a beam and the gate
		const FVector Gate = At(0.f, 0.5f * AcrossCm, 0.f);
		const float Z = TerrainHeight(FVector2D(Gate));
		for (const float Sgn : { -1.f, 1.f })
		{
			Wood->AddInstance(FTransform(Rot, FVector(Gate.X, Gate.Y, Z + 90.f) + Rot.RotateVector(FVector(Sgn * 90.f, 0.f, 0.f)), FVector(0.2f, 0.2f, 2.4f)));
		}
		Wood->AddInstance(FTransform(Rot, FVector(Gate.X, Gate.Y, Z + 205.f), FVector(2.2f, 0.25f, 0.2f)));
		Wood->AddInstance(FTransform(Rot, FVector(Gate.X, Gate.Y, Z + 70.f), FVector(1.7f, 0.08f, 1.f)));
		Wood->AddInstance(FTransform(Rot, FVector(Gate.X, Gate.Y, Z + 150.f), FVector(0.08f, 0.08f, 1.1f)));
	}
	for (int32 Group = 0; Group < 2 && Shallow.Num() > 1; ++Group)
	{
		const FVector Spot = Shallow[Group == 0 ? Shallow.Num() / 3 : Shallow.Num() * 2 / 3];
		const int32 Flock = Rng.RandRange(8, 12);
		for (int32 k = 0; k < Flock; ++k)
		{
			const float R = 130.f * FMath::Sqrt(k + 0.5f), Turn = k * 2.4f; // a sunflower pattern: none stands in another
			AddPropParts(Props, k % 3 ? TEXT("flamingo_stand") : TEXT("flamingo_feed"), FTransform(FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f),
				At(Spot.X + R * FMath::Cos(Turn), Spot.Y + R * FMath::Sin(Turn), Spot.Z), FVector(Rng.FRandRange(0.9f, 1.1f))));
			++Birds125;
		}
	}
	AddPropLayers(Props, 700.f);
	UE_LOG(LogTemp, Display, TEXT("WL salt pans: %d basins, %d flamingos"), Basins, Birds125);
}

// 125.1: the quay of a network harbour, level with the road: slabs from the verge to the water, a stone coping, bollards,
// lamps and benches; the railing only at both ends, so the boats are in sight from the saddle. P lies on the road, T runs
// along it, R to the water. EdgeCm: from the middle of the road to the water's edge
void AWLRoad::AddNetworkQuay(const FVector& P, const FVector& T, const FVector& R, float EdgeCm, float WidthCm)
{
	UMaterialInterface* Paving = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Stone_Slabs_Coast.M_Stone_Slabs_Coast"));
	UMaterialInterface* Slabs = Paving ? Paving : ColorMaterial(FLinearColor(0.42f, 0.42f, 0.42f), 0.85f);
	UInstancedStaticMeshComponent* Floor = AddCubeLayer(Slabs, 1500.f);
	UInstancedStaticMeshComponent* Coping = AddCubeLayer(ColorMaterial(FLinearColor(0.5f, 0.49f, 0.47f), 0.85f), 1000.f);
	UInstancedStaticMeshComponent* Iron = AddCubeLayer(ColorMaterial(FLinearColor(0.04f, 0.04f, 0.04f), 0.5f), 400.f);
	UInstancedStaticMeshComponent* White = AddCubeLayer(ColorMaterial(FLinearColor(0.82f, 0.83f, 0.84f), 0.5f), 500.f);
	if (!Floor || !Coping || !Iron || !White)
	{
		return;
	}
	const FRotator Rot(0.f, T.Rotation().Yaw, 0.f);
	constexpr float HalfCm = 5600.f; // over the end walls of the basin
	auto Place = [&](float U, float V, float Z) { return FVector((P + T * U + R * V).X, (P + T * U + R * V).Y, P.Z + 10.f + Z); };
	// Tiles of 4 x 2 m: the road bends away from the straight quay, so each one asks for itself whether it lies free
	const float Verge = RoadWidthM * 50.f + 150.f;
	for (float U = -HalfCm + 200.f; U < HalfCm; U += 400.f)
	{
		for (float V = EdgeCm - 100.f; V > 0.f; V -= 200.f)
		{
			const FVector Tile = Place(U, V, -20.f);
			if (FindNearest(FVector2D(Tile)).Distance < Verge + 150.f)
			{
				break; // the road and all beyond it
			}
			Floor->AddInstance(FTransform(Rot, Tile, FVector(4.f, 2.f, 0.4f)));
			MeadowKeepOut.Add(FVector(Tile.X, Tile.Y, 230.f));
		}
	}
	Coping->AddInstance(FTransform(Rot, Place(0.f, EdgeCm - 15.f, 4.f), FVector(96.f, 0.4f, 0.25f)));
	for (float U = -4200.f; U <= 4200.f; U += 1200.f)
	{
		Iron->AddInstance(FTransform(Rot, Place(U, EdgeCm - 60.f, 25.f), FVector(0.3f, 0.3f, 0.5f)));
		Iron->AddInstance(FTransform(Rot, Place(U, EdgeCm - 60.f, 52.f), FVector(0.42f, 0.42f, 0.1f)));
	}
	for (const float Sgn : { -1.f, 1.f })
	{
		// The end walls of the basin: their tops are walks too, the railing stands on the outer side
		Floor->AddInstance(FTransform(Rot, Place(Sgn * 5200.f, EdgeCm + WidthCm * 0.5f, -20.f), FVector(8.f, WidthCm / 100.f, 0.4f)));
		for (const float Z : { 50.f, 100.f })
		{
			White->AddInstance(FTransform(Rot, Place(Sgn * 5560.f, EdgeCm + WidthCm * 0.5f, Z), FVector(0.05f, WidthCm / 100.f, 0.05f)));
		}
		for (float V = 0.f; V <= WidthCm; V += 300.f)
		{
			White->AddInstance(FTransform(Rot, Place(Sgn * 5560.f, EdgeCm + V, 52.f), FVector(0.07f, 0.07f, 1.04f)));
		}
	}
	for (float U = -HalfCm; U <= HalfCm; U += 700.f) // no house, tree or bush on the quay
	{
		const FVector Spot = Place(U, 0.5f * (EdgeCm + Verge), 0.f);
		KeepOut.Add(FVector(Spot.X, Spot.Y, 0.5f * (EdgeCm - Verge)));
	}
	TMap<UStaticMesh*, TArray<FTransform>> Props;
	const float Inward = (-R).Rotation().Yaw - 90.f; // the front of the props is +Y
	for (const float U : { -3600.f, -1200.f, 1200.f, 3600.f })
	{
		AddPropParts(Props, TEXT("street_lamp_01"), FTransform(FRotator(0.f, Inward, 0.f), Place(U + 150.f, EdgeCm - 160.f, 0.f)));
	}
	for (const float U : { -2400.f, 0.f, 2400.f })
	{
		AddPropParts(Props, TEXT("painted_wooden_bench"), FTransform(FRotator(0.f, Inward + 180.f, 0.f), Place(U + 120.f, EdgeCm - 260.f, 0.f)));
	}
	// 125.5: gulls that sit on the coping
	for (int32 k = 0; k < 4; ++k)
	{
		AddPropParts(Props, TEXT("gull_sitting"), FTransform(FRotator(0.f, Rot.Yaw + 90.f + 40.f * FMath::Sin(k * 2.1f), 0.f), Place(-3000.f + k * 1730.f, EdgeCm - 15.f, 16.f)));
	}
	AddPropLayers(Props, 600.f);
}

// 125.1: boats at the finger piers: a quarter of the berths stays empty, the others hold a sailing boat, now and then a motor
// cruiser or one of the dinghies, bow in or out. The meshes carry their waterline at z 0 and their bow at +X
void AWLRoad::MoorBoats(const TArray<FVector>& Berths, float AlongYaw)
{
	const TArray<TObjectPtr<UStaticMesh>>& Sail = HarborSailboats.IsEmpty() ? HarborFishingBoats : HarborSailboats;
	int32 Dinghies = 0;
	for (int32 i = 0; i < Berths.Num(); ++i)
	{
		const uint32 Hash = WLCrowd::CrowdHash(static_cast<uint32>(i) * 31u + 125u);
		const int32 Draw = static_cast<int32>(Hash % 16u);
		if (Draw < 4)
		{
			continue;
		}
		const bool bDinghy = Draw >= 13 && Dinghies < 3;
		Dinghies += bDinghy ? 1 : 0;
		const TArray<TObjectPtr<UStaticMesh>>& Parts = bDinghy ? HarborFishingBoats : Draw >= 11 ? HarborBoats : Sail;
		FBox Hull(ForceInit);
		for (const UStaticMesh* Part : Parts)
		{
			Hull += Part ? Part->GetBoundingBox() : FBox(ForceInit);
		}
		if (!Hull.IsValid)
		{
			continue;
		}
		// Z of the berth: which side of the pier it lies on; the stern or the bow keeps 60 cm from the boards
		const float Side = Berths[i].Z;
		const FVector Out = FRotator(0.f, AlongYaw, 0.f).Vector() * Side;
		const FRotator Rot(0.f, AlongYaw + ((Hash >> 8) % 2u ? 180.f : 0.f) + static_cast<float>((Hash >> 12) % 9u) - 4.f, 0.f);
		const FVector Centre = FVector(Berths[i].X, Berths[i].Y, 0.f) + Out * (Hull.GetSize().X * 0.5f + 160.f);
		const FVector Location = Centre - Rot.RotateVector(Hull.GetCenter() * FVector(1.f, 1.f, 0.f));
		for (UStaticMesh* Part : Parts)
		{
			if (Part)
			{
				Structures.FindOrAdd(Part).Add(FTransform(Rot, Location));
			}
		}
	}
}

// 125.1: does a boat that lies at Spot find a straight course of 600 to 250 m along the shore, with 60 m of water beside it and
// no bridge in the way? Then it goes to and fro on it (PoseBoats)
bool AWLRoad::LaunchBoat(TArray<TObjectPtr<UStaticMesh>> Parts, const FVector2D& Spot, const FVector2D& Along)
{
	if (Parts == HarborSailboats)
	{
		Parts.Add(WildProp(TEXT("sails_set"))); // 125.3: at the pier the sails are furled
	}
	FBox Hull(ForceInit);
	for (const UStaticMesh* Part : Parts)
	{
		Hull += Part ? Part->GetBoundingBox() : FBox(ForceInit);
	}
	for (float Span = 60000.f; Hull.IsValid && Span >= 25000.f; Span -= 7000.f)
	{
		const FVector2D From = Spot - Along * Span * 0.5f;
		bool bFree = true;
		for (float D = 0.f; bFree && D <= Span; D += 2000.f)
		{
			const FVector2D At = From + Along * D;
			bFree = CoastDistance(At) > 6000.f && FindNearest(At).Distance > 6000.f;
		}
		if (!bFree)
		{
			continue;
		}
		FSailing& Boat = Sailing.AddDefaulted_GetRef();
		Boat.From = From;
		Boat.Along = Along;
		Boat.SpanCm = Span;
		Boat.Speed = 200.f + 50.f * (Sailing.Num() % 5);
		Boat.Centre = Hull.GetCenter() * FVector(1.f, 1.f, 0.f);
		for (UStaticMesh* Part : Parts)
		{
			if (!Part)
			{
				continue;
			}
			UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Part);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetCullDistance(400000.f);
			Comp->SetupAttachment(RootComponent);
			Comp->RegisterComponent();
			Boat.Parts.Add(Comp);
		}
		return true;
	}
	return false;
}

void AWLRoad::PoseBoats(const FVector* Player)
{
	for (int32 i = 0; i < Sailing.Num(); ++i)
	{
		const FSailing& Boat = Sailing[i];
		if (Player && FVector2D::DistSquared(FVector2D(*Player), Boat.From + Boat.Along * Boat.SpanCm * 0.5f) > FMath::Square(300000.f))
		{
			continue;
		}
		const WLNeon::FShuttle Way = WLNeon::Shuttle(LifeTime + i * 37.0, Boat.SpanCm, Boat.Speed, 2000.f);
		const float Wave = static_cast<float>(FMath::Fmod(LifeTime, 1000.0 * UE_DOUBLE_TWO_PI)) + i;
		const FVector2D At = Boat.From + Boat.Along * Way.At;
		const FRotator Rot(0.8f * FMath::Sin(Wave * 0.9f), static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Boat.Along.Y, Boat.Along.X))) + Way.TurnDeg, 2.f * FMath::Sin(Wave * 0.7f));
		const FVector Location = FVector(At, 10.f * FMath::Sin(Wave)) - Rot.RotateVector(Boat.Centre);
		for (UStaticMeshComponent* Part : Boat.Parts)
		{
			Part->SetRelativeLocationAndRotation(Location, Rot);
		}
	}
}

void AWLRoad::CollectBeachProps(TArray<FWLBeachProp>& Out, int32& Clusters) const
{
	for (const FWLNetworkBeachDef& Beach : NetworkData.Beaches)
	{
		// The beach lines run along the outlines: any point inside the sand island marks its beach
		if (Beach.Points.ContainsByPredicate([this](const FVector2D& Q) { return WLSandGroundAt(NetworkData.Land, Q * 100.f); }))
		{
			continue; // Dune di Pini: the palm island stays wild
		}
		WLBeachProps(Beach, [this](const FVector2D& P) { return LandDistanceCm(P); }, Out, Clusters);
	}
}
