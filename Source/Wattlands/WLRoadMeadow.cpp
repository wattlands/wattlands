#include "WLRoad.h"

#include "WLDetail.h"
#include "WLFields.h"
#include "WLMeadow.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Misc/CommandLine.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

// 107.3: the meadow ring (WLMeadow.h). The scanned grass of the ground cover layers does not carry it: those clumps are
// a dozen thin stalks, and 30,000 of them in the colour of the ground were invisible. So the ring has its own tuft of
// real blades, opaque and without a mask, on M_Meadow (setup_materials.py).
namespace
{
	constexpr int32 TuftsPerCell = 90;      // in 5 x 5 m
	constexpr int32 BladesPerTuft = 40;     // together about 140 blades per m²
	constexpr float TuftRadiusCm = 38.f;
	constexpr int32 MeadowCellsPerTick = 3; // at 60 km/h the ring needs about 1.5 new cells a frame

	// Blades 18 to 36 cm tall. Vertex colour: R height along the blade, G the blade's own shade; the build stores them
	// as sRGB, so the shader sees 0.55 as 0.77. All normals point up, so the meadow is lit like the ground it stands
	// on
	UStaticMesh* BuildTuft(UObject* Outer)
	{
		FMeshDescription Desc;
		FStaticMeshAttributes Attributes(Desc);
		Attributes.Register();
		const FPolygonGroupID Group = Desc.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Grass");
		FRandomStream Rng(107);
		for (int32 b = 0; b < BladesPerTuft; ++b)
		{
			const float Out = TuftRadiusCm * FMath::Sqrt(Rng.FRand());
			const float Around = Rng.FRandRange(0.f, UE_TWO_PI);
			const FVector Foot(Out * FMath::Cos(Around), Out * FMath::Sin(Around), 0.f);
			const float Facing = Rng.FRandRange(0.f, UE_TWO_PI);
			const FVector Side(FMath::Cos(Facing), FMath::Sin(Facing), 0.f);
			const FVector Bend(-Side.Y, Side.X, 0.f);
			const float Tall = Rng.FRandRange(18.f, 36.f);
			const float Lean = Rng.FRandRange(0.15f, 0.7f) * Tall;
			const float Half = Rng.FRandRange(0.5f, 0.9f);
			const float Shade = Rng.FRand();
			auto Corner = [&](float Along, float Across)
			{
				const FVertexID Vertex = Desc.CreateVertex();
				Attributes.GetVertexPositions()[Vertex] = FVector3f(Foot + Bend * Lean * Along * Along + Side * Half * Across
					+ FVector(0.f, 0.f, Tall * Along));
				const FVertexInstanceID Instance = Desc.CreateVertexInstance(Vertex);
				Attributes.GetVertexInstanceNormals()[Instance] = FVector3f::UpVector;
				Attributes.GetVertexInstanceTangents()[Instance] = FVector3f::ForwardVector;
				Attributes.GetVertexInstanceBinormalSigns()[Instance] = 1.f;
				Attributes.GetVertexInstanceColors()[Instance] = FVector4f(Along, Shade, 0.f, 1.f);
				return Instance;
			};
			const FVertexInstanceID V[5] = { Corner(0.f, -1.f), Corner(0.f, 1.f), Corner(0.55f, -0.8f), Corner(0.55f, 0.8f), Corner(1.f, 0.f) };
			Desc.CreateTriangle(Group, { V[0], V[1], V[2] });
			Desc.CreateTriangle(Group, { V[2], V[1], V[3] });
			Desc.CreateTriangle(Group, { V[2], V[3], V[4] });
		}
		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, TEXT("Grass")));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true; // the only way outside the editor
		Params.bBuildSimpleCollision = false;
		Mesh->BuildFromMeshDescriptions({ &Desc }, Params);
		return Mesh;
	}
}

float AWLRoad::LawnAt(const FNearest& Near, const FVector2D& Location) const
{
	if (!bFields)
	{
		return WLMeadow::LawnWeight(Near.Along * 0.01f, Near.Distance * 0.01f, Spline->GetSplineLength() * 0.01f, LawnSection, PavedSections);
	}
	// 121.2: grass beside every road, all around the houses of a place, on clearings and pond banks
	const float LapM = Near.Distance * 0.01f;
	float Lawn = 1.f - FMath::SmoothStep(8.f, 12.f, LapM);
	if (IsInPlace(Near.Along))
	{
		Lawn = FMath::Max(Lawn, 1.f - FMath::SmoothStep(45.f, 55.f, LapM));
	}
	if (Lawn < 1.f && !BranchSamples.IsEmpty())
	{
		Lawn = FMath::Max(Lawn, 1.f - FMath::SmoothStep(8.f, 12.f, WLBranchNearest(BranchSamples, BranchSampleRanges, Location).Distance * 0.01f));
	}
	for (const FVector& Spot : LawnSpots)
	{
		Lawn = FMath::Max(Lawn, 1.f - static_cast<float>(FMath::SmoothStep(Spot.Z, Spot.Z + 400.0, FVector2D::Distance(Location, FVector2D(Spot)))));
	}
	return Lawn;
}

void AWLRoad::ResetMeadow()
{
	if (MeadowComponent)
	{
		MeadowComponent->DestroyComponent();
		MeadowComponent = nullptr;
	}
	MeadowRing.Reset();
	bMeadowTried = bMeadowFilled = false;
}

void AWLRoad::TickMeadow(const FVector& View)
{
	const float RadiusM = WLMeadow::RadiusM(WLDetail::Get());
	static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("wlnomeadow")); // to measure what it costs
	const bool bLawn = LawnSection.Y > LawnSection.X; // 113.2: a park instead of a whole world of meadow
	if (bOff || RadiusM <= 0.f || !Spline || !HeightVertexCache || !(bLawn || WLMeadow::HasMeadow(GetWorld()->GetMapName())))
	{
		return;
	}
	if (!bMeadowTried)
	{
		bMeadowTried = true;
		MeadowRing = MakeShared<WLMeadow::FRing>();
		MeadowRing->Init(RadiusM);
		// The squares and car parks of the passes are placed actors, laid on the ground after the road was built.
		// ponytail: upright boxes, so a turned square keeps bare corners
		MeadowBoxes.Reset();
		for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
		{
			const UStaticMesh* Mesh = It->GetStaticMeshComponent() ? It->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
			if (Mesh && (Mesh->GetName().Contains(TEXT("pass_ground")) || Mesh->GetName().Contains(TEXT("parking"))
				|| Mesh->GetName().Contains(TEXT("village_square"))))
			{
				const FBox Box = It->GetComponentsBoundingBox(true).InverseTransformBy(GetActorTransform());
				MeadowBoxes.Add(FBox2D(FVector2D(Box.Min), FVector2D(Box.Max)).ExpandBy(TuftRadiusCm));
			}
		}
		// Rock and snow (or, on the coast, sand) are painted by the ground material: no grass there
		MeadowRockZ = 0.8f;
		MeadowSnowM = 100000.f;
		MeadowSnowSign = 1.f;
		MeadowHighM = 100000.f;
		MeadowHighBlendM = 1.f;
		FLinearColor Ground(0.5f, 0.64f, 0.34f); // tint of the world's grass texture
		if (LandscapeMaterial)
		{
			LandscapeMaterial->GetScalarParameterValue(FMaterialParameterInfo(TEXT("RockSlope")), MeadowRockZ);
			LandscapeMaterial->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SnowStartM")), MeadowSnowM);
			LandscapeMaterial->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SnowSign")), MeadowSnowSign);
			LandscapeMaterial->GetScalarParameterValue(FMaterialParameterInfo(TEXT("HighStartM")), MeadowHighM); // 122
			LandscapeMaterial->GetScalarParameterValue(FMaterialParameterInfo(TEXT("HighBlendM")), MeadowHighBlendM);
			LandscapeMaterial->GetVectorParameterValue(FMaterialParameterInfo(bLawn ? TEXT("BTint") : TEXT("ATint")), Ground); // 113.2: A is the paving there
		}
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Meadow.M_Meadow"));
		if (!Material)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL meadow: M_Meadow is missing, run setup_materials.py"));
			return;
		}
		UMaterialInstanceDynamic* Tinted = UMaterialInstanceDynamic::Create(Material, this);
		Tinted->SetVectorParameterValue(TEXT("Ground"), Ground);
		Tinted->SetScalarParameterValue(TEXT("RadiusCm"), RadiusM * 100.f);
		TArray<FTransform> Empty;
		Empty.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), MeadowRing->Cells.Num() * TuftsPerCell);
		MeadowComponent = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		MeadowComponent->SetStaticMesh(BuildTuft(this));
		MeadowComponent->SetMaterial(0, Tinted);
		MeadowComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		// ponytail: no shadows, the ring would redraw the shadow pages all the time; contact shadows if the grass floats
		MeadowComponent->SetCastShadow(false);
		MeadowComponent->SetMobility(EComponentMobility::Movable);
		MeadowComponent->SetupAttachment(RootComponent);
		MeadowComponent->RegisterComponent();
		MeadowComponent->AddInstances(Empty, false);
		UE_LOG(LogTemp, Display, TEXT("WL meadow: radius %.0f m, %d tufts"), RadiusM, Empty.Num());
	}
	if (!MeadowComponent)
	{
		return;
	}
	if (UMaterialInstanceDynamic* Tinted = Cast<UMaterialInstanceDynamic>(MeadowComponent->GetMaterial(0)))
	{
		Tinted->SetVectorParameterValue(TEXT("Centre"), FLinearColor(View));
	}
	// Under the full snow of the winter all blades are sunk anyway
	static TWeakObjectPtr<UMaterialParameterCollection> Season;
	if (!Season.IsValid())
	{
		Season = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Season.MPC_Season"));
	}
	const bool bSnowedIn = Season.IsValid() && UKismetMaterialLibrary::GetScalarParameterValue(this, Season.Get(), TEXT("Snow")) >= 1.f;
	// 121.2: the shader turns the young crop into harvested ground from the same value
	const bool bCut = bFields && Season.IsValid() && UKismetMaterialLibrary::GetScalarParameterValue(this, Season.Get(), TEXT("Leaf")) > 0.5f;
	if (bCut != bMeadowCut)
	{
		bMeadowCut = bCut;
		MeadowRing->Init(RadiusM);
		bMeadowFilled = false;
	}
	const FTransform& ToWorld = GetActorTransform();
	const FVector2D At(ToWorld.InverseTransformPosition(View));
	// 113.2: outside the park nothing is drawn. The ring wakes two radii before it and grows a few cells per frame there,
	// where it is still empty, so riding in costs no hitch
	bool bAway = false;
	if (bLawn)
	{
		const float Along = FindNearest(At).Along, Length = Spline->GetSplineLength(), Ahead = RadiusM * 200.f;
		bAway = Along < LawnSection.X * Length - Ahead || Along > LawnSection.Y * Length + Ahead;
		bMeadowFilled |= bAway;
	}
	MeadowComponent->SetVisibility(!bSnowedIn && !bAway);
	if (bSnowedIn || bAway)
	{
		return;
	}
	const FBox2D Terrain = LandscapeBounds();
	const FBox2D Sand = bNetworkMode ? WLSandBounds(NetworkData.Land) : FBox2D(ForceInit); // 125.1: no meadow on a sand island
	FLandscapeCell Cells[16];
	// the first call fills the whole ring; after a camera cut it grows back from the middle
	const int32 Budget = bMeadowFilled ? MeadowCellsPerTick : MeadowRing->Cells.Num();
	bMeadowFilled = true;
	const float RoadHalf = RoadWidthM * 50.f + (bLawn && bSidewalks ? 200.f : 0.f); // 113.2: up to the back of the sidewalk
	int32 Placed = 0, OnRoad = 0, Bare = 0, Blocked = 0; // what became of the tufts, logged for the first fill
	TArray<int32> Gone;
	const TArray<FIntPoint> Fresh = MeadowRing->Claim(At, Budget, Gone);
	if (!Gone.IsEmpty())
	{
		TArray<FTransform> Hidden;
		Hidden.Init(FTransform(FQuat::Identity, FVector(At, 0.f), FVector::ZeroVector), TuftsPerCell);
		for (const int32 Slot : Gone)
		{
			MeadowComponent->BatchUpdateInstancesTransforms(Slot * TuftsPerCell, Hidden, false, false, true);
		}
	}
	for (const FIntPoint& Cell : Fresh)
	{
		const FVector2D Corner = FVector2D(Cell) * WLMeadow::CellCm;
		const FVector2D Middle = Corner + 0.5f * WLMeadow::CellCm;
		const int32 First = MeadowRing->Slot(Cell) * TuftsPerCell;
		// Everything that is the same for a whole cell is asked once, with the cell's half diagonal as margin
		const float Diagonal = 0.71f * WLMeadow::CellCm;
		const bool bFree = !IsInCrossing(FVector(Middle, 0.f), Diagonal)
			&& (bNetworkMode || !NearBranch(FVector(Middle, 0.f), RoadHalf + 600.f + Diagonal))
			&& !KeepOut.ContainsByPredicate([&](const FVector& K) { return FVector2D::Distance(Middle, FVector2D(K)) < K.Z + Diagonal; });
		const TArray<FVector> Paved = MeadowKeepOut.FilterByPredicate([&](const FVector& K) { return FVector2D::Distance(Middle, FVector2D(K)) < K.Z + TuftRadiusCm + Diagonal; });
		// The nearest road sample costs a search over the whole lap: per tuft only where the cell comes near the road
		const FNearest CellNear = bFree ? FindNearest(Middle) : FNearest();
		const bool bNearRoad = CellNear.Distance < RoadHalf + 340.f + Diagonal;
		Blocked += bFree ? 0 : 1;
		const bool bSandNear = Sand.bIsValid && Sand.ExpandBy(Diagonal).IsInside(Middle);
		// 121.2: the baked grass weight at the corners of the cell, only asked where its plots carry no meadow
		float CellLawn[4] = { 1.f, 1.f, 1.f, 1.f };
		if (bFields && bFree)
		{
			for (int32 c = 0; c < 4; ++c)
			{
				const FVector2D Q = Corner + FVector2D(c & 1, c >> 1) * WLMeadow::CellCm;
				CellLawn[c] = LawnAt(bNearRoad || IsInPlace(CellNear.Along) ? FindNearest(Q) : CellNear, Q);
			}
		}
		FRandomStream Rng(HashCombine(GetTypeHash(Cell.X), GetTypeHash(Cell.Y)));
		TArray<FTransform> Tufts;
		Tufts.Init(FTransform(FQuat::Identity, FVector(Middle, 0.f), FVector::ZeroVector), TuftsPerCell);
		for (int32 i = 0; bFree && i < TuftsPerCell; ++i)
		{
			const FVector2D In(Rng.FRand(), Rng.FRand());
			FVector2D P = Corner + In * WLMeadow::CellCm;
			const float Yaw = Rng.FRandRange(0.f, 360.f);
			float Size = Rng.FRandRange(0.8f, 1.25f), Stand = 1.f;
			if (bFields && FMath::BiLerp(CellLawn[0], CellLawn[1], CellLawn[2], CellLawn[3], static_cast<float>(In.X), static_cast<float>(In.Y)) < 0.5f)
			{
				const WLFields::FPlot Plot = WLFields::At(P);
				if (Plot.Bare(bCut))
				{
					++Bare;
					continue;
				}
				if (Plot.Kind == WLFields::EKind::Young && Plot.EdgeM > WLFields::BorderM)
				{
					P = WLFields::OnRow(Plot, P); // the same tufts, slim and in rows, are the standing crop
					Size *= 0.45f;
					Stand = 0.85f / 0.45f;
				}
			}
			if (bSandNear && WLSandGroundAt(NetworkData.Land, P))
			{
				++Bare;
				continue;
			}
			const FNearest Near = bNearRoad ? FindNearest(P) : CellNear;
			// Free of the asphalt; the first tufts stand in the verge and stay low, as if mown
			const float Beside = Near.Distance - RoadHalf - 50.f - TuftRadiusCm;
			if (Beside < 0.f || Near.bBridge
				|| (bLawn && ((IsInTunnel(Near.Along) && Beside < 300.f) || LawnAt(Near, P) < Rng.FRandRange(0.4f, 0.9f)))
				|| Paved.ContainsByPredicate([&P](const FVector& K) { return FVector2D::Distance(P, FVector2D(K)) < K.Z + TuftRadiusCm; })
				|| MeadowBoxes.ContainsByPredicate([&P](const FBox2D& Box) { return Box.IsInside(P); }))
			{
				++OnRoad;
				continue;
			}
			const float Z = LandscapeHeight(P, Terrain, Cells, UE_ARRAY_COUNT(Cells));
			const float Dx = LandscapeHeight(P + FVector2D(50.f, 0.f), Terrain, Cells, UE_ARRAY_COUNT(Cells)) - Z;
			const float Dy = LandscapeHeight(P + FVector2D(0.f, 50.f), Terrain, Cells, UE_ARRAY_COUNT(Cells)) - Z;
			const FVector Normal = FVector(-Dx, -Dy, 50.f).GetSafeNormal();
			if (!WLMeadow::Grows(Normal.Z, Z * 0.01f, MeadowRockZ, MeadowSnowM, MeadowSnowSign)
				|| (Z * 0.01f > MeadowHighM && Rng.FRand() > WLMeadow::HighShare(Z * 0.01f, MeadowHighM, MeadowHighBlendM)))
			{
				++Bare;
				continue;
			}
			++Placed;
			const float Tall = Size * Stand * FMath::GetMappedRangeValueClamped(FVector2f(0.f, 250.f), FVector2f(0.4f, 1.f), Beside);
			// The tuft is wide, so its foot has to follow the slope; the blades stay a little more upright
			const FQuat Lean = FQuat::FindBetweenNormals(FVector::UpVector, FMath::Lerp(FVector::UpVector, Normal, 0.8f).GetSafeNormal());
			Tufts[i] = FTransform(Lean * FQuat(FRotator(0.f, Yaw, 0.f)), FVector(P, Z - 2.f), FVector(Size, Size, Tall));
		}
		MeadowComponent->BatchUpdateInstancesTransforms(First, Tufts, false, false, true);
	}
	if (Budget > MeadowCellsPerTick)
	{
		UE_LOG(LogTemp, Display, TEXT("WL meadow: first fill %d tufts, %d on road or paving, %d on rock, snow or sand (rock below %.2f, line %.0f m), %d cells blocked"),
			Placed, OnRoad, Bare, MeadowRockZ, MeadowSnowM, Blocked);
	}
	if (!Fresh.IsEmpty() || !Gone.IsEmpty())
	{
		// the batch update moves instances but not the bounds, and the ring would be culled where it no longer is
		MeadowComponent->UpdateBounds();
		MeadowComponent->MarkRenderTransformDirty();
	}
}
