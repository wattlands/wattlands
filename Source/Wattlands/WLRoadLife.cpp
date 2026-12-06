// Living world: spectators at climbs or around the whole circuit (race course) with advertising boards,
// pedestrians on the city sidewalks, flags in the wind, circling birds, cars on the cross streets
// and at the road edge, animals in the jungle and the desert, roadside signs and boats on the sea
#include "WLRoad.h"
#include "WLAnimals.h"
#include "WLCrowd.h"
#include "WLDetail.h"
#include "WLLife.h"
#include "WLTraffic.h"
#include "WLPowerUp.h"
#include "WLWorlds.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/DecalComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	// Small roadside parts built from cubes (race banners, neon, ads, signs): one HISM per material, so a
	// material costs one draw call. Seen from up to 150 m, gone at 200 m.
	constexpr float PartCullStartCm = 15000.f;
	constexpr float PartCullEndCm = 20000.f;
	void AddCubeParts(AActor* Owner, USceneComponent* Root, UStaticMesh* Cube,
		const TMap<UMaterialInterface*, TArray<FTransform>>& Parts, bool bShadow)
	{
		for (const TPair<UMaterialInterface*, TArray<FTransform>>& Pair : Parts)
		{
			UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(Owner, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Cube);
			Comp->SetMaterial(0, Pair.Key);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(bShadow);
			Comp->SetCullDistances(PartCullStartCm, PartCullEndCm);
			Comp->SetupAttachment(Root);
			Comp->RegisterComponent();
			for (const FTransform& Part : Pair.Value)
			{
				Comp->AddInstance(Part);
			}
		}
	}

	constexpr float CarRangeCm = WLTraffic::RangeCm; // cross street extends 60 m to each side
	constexpr float WindYaw = 40.f;      // flags all blow in the same direction
	// 68.1 The imported figures look along their local -Y, not +X: measured on the hold pose, whose hands
	// held out for the card reach 44 cm to -Y against 16 cm to +Y. make_people_models.py builds them with
	// Blender's Y forward, while every yaw in this file names the direction to look along, so the mesh is
	// turned one quarter: with +90 the local -Y lands on the world direction the yaw names
	constexpr float FigureYawOffset = 90.f;
	// 46.2 The loops of the animated street figures, in the order make_people_models.py keys them; FWSpectator
	// and CrowdLoops are indexed by this. 46.4 adds the hold loop of the sign holders
	// 96.1: three loops beside the six of 46.2 — pointing at the rider, a fist pump and arms swinging with
	// the beat. 96.2: waiting (idle) and looking out for the rider (peer). The build scripts
	// (make_people_models.py ANIMS, import_assets.py PEOPLE_ANIMS) match these by name; the order is
	// WLCrowd::ELoop's, which Spectator.Loop holds. 96.3: signup, the card raised overhead
	const TCHAR* CrowdLoopNames[] = { TEXT("wave"), TEXT("cheer"), TEXT("clap"), TEXT("talk"), TEXT("walk"),
		TEXT("hold"), TEXT("point"), TEXT("fistpump"), TEXT("bounce"), TEXT("idle"), TEXT("peer"), TEXT("signup") };
	constexpr int32 CrowdLoopCount = UE_ARRAY_COUNT(CrowdLoopNames);
	static_assert(CrowdLoopCount == static_cast<int32>(WLCrowd::ELoop::Count), "CrowdLoopNames must follow WLCrowd::ELoop");
	// A loop's index into CrowdLoopNames, and so into each figure's run of CrowdLoops
	constexpr int32 LoopIndex(WLCrowd::ELoop Loop) { return static_cast<int32>(Loop); }
	// 87.10 The Sketchfab street figures (make_sketchfab_people.py, same names and order as PEOPLE there), put on
	// the own figures' rig, so they carry the same poses and loops (96.3: six and twelve). All or none: with one missing the
	// own two figures stand instead
	const TCHAR* SketchfabFigures[] = { TEXT("sf_man"), TEXT("sf_woman"), TEXT("sf_girl"), TEXT("sf_casual2"),
		TEXT("sf_casual5"), TEXT("sf_woman2"), TEXT("sf_woman3"), TEXT("sf_bearded"), TEXT("sf_ordinary") };
	const TCHAR* OwnFigures[] = { TEXT("male"), TEXT("female") };
	// 96.3: where each figure's baked pose holds its card: the middle of its grip points (ik_grip_l/r), ahead and up
	// from the feet in metres, figure space, as make_people_models.py prints them ("WL people grip <figure> <pose>").
	// The Sketchfab arms differ a lot (hold 0.16..0.38 m ahead), so one mean would float some cards off the hands.
	// ponytail: a hand copy of the near-LOD print; rebuilt figures with other arms drift off it silently. If the
	// figures change often, let people_lods_check.py compare the build log's prints with this table
	struct FCardGrip
	{
		const TCHAR* Figure;
		float HoldAhead, HoldUp, RaisedAhead, RaisedUp;
	};
	constexpr FCardGrip CardGrips[] = {
		{ TEXT("sf_man"), 0.240f, 1.403f, 0.130f, 1.787f }, { TEXT("sf_woman"), 0.223f, 1.343f, 0.129f, 1.691f },
		{ TEXT("sf_girl"), 0.207f, 1.278f, 0.114f, 1.697f }, { TEXT("sf_casual2"), 0.179f, 1.370f, 0.092f, 1.852f },
		{ TEXT("sf_casual5"), 0.163f, 1.326f, 0.081f, 1.790f }, { TEXT("sf_woman2"), 0.214f, 1.359f, 0.102f, 1.774f },
		{ TEXT("sf_woman3"), 0.189f, 1.289f, 0.099f, 1.716f }, { TEXT("sf_bearded"), 0.320f, 1.437f, 0.157f, 1.978f },
		{ TEXT("sf_ordinary"), 0.375f, 1.404f, 0.208f, 1.937f }, { TEXT("male"), 0.401f, 1.304f, 0.304f, 1.975f },
		{ TEXT("female"), 0.355f, 1.280f, 0.297f, 1.940f } };
	const FCardGrip& CardGrip(const TCHAR* Figure)
	{
		for (const FCardGrip& Grip : CardGrips)
		{
			if (FCString::Strcmp(Grip.Figure, Figure) == 0)
			{
				return Grip;
			}
		}
		return CardGrips[0];
	}
	// Their slots keep the pack's look: Atlas_<texture in /Game/People/Textures> or Color_RRGGBB (sRGB)
	bool IsPackSlot(const FName& Slot)
	{
		const FString Name = Slot.ToString();
		return Name.StartsWith(TEXT("Atlas_")) || Name.StartsWith(TEXT("Color_"));
	}
	// 25.5 Vehicle models (make_car_models.py, rgsdev CC0): front +X, origin on the ground in the middle, the
	// body color in the material slot "Paint" (alpha 0: a random car paint; the taxi stays yellow, the police
	// car has no paint slot). The van and the bus come last: cross traffic picks them by chance, parking takes
	// no bus (it would block the lane).
	struct FVehicleModel { const TCHAR* Name; FLinearColor Paint; };
	const FVehicleModel VehicleModels[] = { { TEXT("sedan"), {} }, { TEXT("hatchback"), {} }, { TEXT("suv"), {} },
		{ TEXT("sports"), {} }, { TEXT("pickup"), {} }, { TEXT("muscle"), {} }, { TEXT("taxi"), FLinearColor(0.85f, 0.6f, 0.03f) },
		{ TEXT("police_sedan"), {} }, { TEXT("van"), {} }, { TEXT("bus"), {} } };
	// The other slots by name, all on M_Color: the imported glTF materials may not be used on Nanite or
	// instanced meshes and would render as the default material. Color and roughness.
	struct FVehicleSlot { const TCHAR* Name; FLinearColor Color; float Roughness; };
	const FVehicleSlot VehicleSlots[] = { { TEXT("Trim"), FLinearColor(0.02f, 0.02f, 0.02f), 0.6f },
		{ TEXT("Tire"), FLinearColor(0.015f, 0.015f, 0.015f), 0.9f }, { TEXT("Window"), FLinearColor(0.03f, 0.04f, 0.06f), 0.1f },
		{ TEXT("Headlight"), FLinearColor(1.f, 0.87f, 0.55f), 0.1f }, { TEXT("Taillight"), FLinearColor(0.9f, 0.03f, 0.02f), 0.1f },
		{ TEXT("White"), FLinearColor(0.8f, 0.8f, 0.8f), 0.4f }, { TEXT("Rim"), FLinearColor(0.4f, 0.4f, 0.42f), 0.35f },
		{ TEXT("SirenBlue"), FLinearColor(0.02f, 0.1f, 0.9f), 0.2f }, { TEXT("SirenRed"), FLinearColor(0.9f, 0.02f, 0.02f), 0.2f } };
	// 87.9 Daniel Zhabotinsky's Sketchfab cars (make_sketchfab_cars.py, CC BY 4.0) in the same layout: eight cars,
	// the LCT 3000 as van, rgsdev's bus. The taxi carries its own textured livery (no Paint slot). Textured slots
	// are called Atlas_<texture> and get M_Color with /Game/Vehicles/Textures/<texture>. ReadyVehicles takes
	// this set when every mesh and texture is there, otherwise the whole rgsdev set above.
	const FVehicleModel SketchfabModels[] = { { TEXT("sf_ace"), {} }, { TEXT("sf_asti"), {} }, { TEXT("sf_compact"), {} },
		{ TEXT("sf_fairheaven"), {} }, { TEXT("sf_kiri"), {} }, { TEXT("sf_shvan"), {} }, { TEXT("sf_urban"), {} },
		{ TEXT("sf_taxi"), {} }, { TEXT("sf_lct"), {} }, { TEXT("bus"), {} } };
	constexpr int32 CarModels = 8, VanModel = 8, BusModel = 9;
	static_assert(UE_ARRAY_COUNT(VehicleModels) == BusModel + 1, "van and bus come last");
	static_assert(UE_ARRAY_COUNT(SketchfabModels) == BusModel + 1, "van and bus come last");
	// Car paints: the first NeutralPaints are the usual white, black, silver and grey, the rest some color;
	// RandomPaint takes two thirds from the neutral ones
	constexpr int32 NeutralPaints = 4;
	const FLinearColor CarColors[] = { FLinearColor(0.8f, 0.8f, 0.8f), FLinearColor(0.015f, 0.015f, 0.018f),
		FLinearColor(0.45f, 0.46f, 0.48f), FLinearColor(0.12f, 0.12f, 0.13f), FLinearColor(0.02f, 0.05f, 0.22f),
		FLinearColor(0.5f, 0.02f, 0.02f), FLinearColor(0.03f, 0.13f, 0.05f), FLinearColor(0.55f, 0.45f, 0.3f),
		FLinearColor(0.2f, 0.4f, 0.75f), FLinearColor(0.85f, 0.6f, 0.04f), FLinearColor(0.8f, 0.25f, 0.02f) };
	const FLinearColor Bright[] = { FLinearColor(0.8f, 0.03f, 0.02f), FLinearColor(0.9f, 0.7f, 0.02f), FLinearColor(0.03f, 0.15f, 0.7f),
		FLinearColor(0.05f, 0.5f, 0.1f), FLinearColor(0.85f, 0.85f, 0.85f), FLinearColor(0.9f, 0.3f, 0.02f), FLinearColor(0.8f, 0.2f, 0.45f) };
	// 46.2 Skin, trousers and hair of the street figures. The baked poses and their animated twins both
	// draw from these, so the near crowd shows the same range of colours as the mass behind it
	const FLinearColor SkinColors[] = { FLinearColor(0.55f, 0.38f, 0.27f), FLinearColor(0.75f, 0.58f, 0.42f),
		FLinearColor(0.32f, 0.2f, 0.13f) };
	const FLinearColor TrouserColors[] = { FLinearColor(0.03f, 0.03f, 0.05f), FLinearColor(0.08f, 0.1f, 0.2f),
		FLinearColor(0.25f, 0.22f, 0.18f) };
	const FLinearColor HairColors[] = { FLinearColor(0.05f, 0.035f, 0.02f), FLinearColor(0.16f, 0.09f, 0.04f),
		FLinearColor(0.42f, 0.3f, 0.14f), FLinearColor(0.55f, 0.5f, 0.45f) };
	const FLinearColor ShoeColor(0.05f, 0.05f, 0.06f);
	const FLinearColor EyeColor(0.86f, 0.84f, 0.8f);
	// The iris keeps the same base colour on every figure: eyes that change with the shirt look like a
	// halloween mask (the per-instance brightness still shades it slightly)
	const FLinearColor IrisColor(0.16f, 0.3f, 0.55f);
	// Number of material slots of an imported figure (make_people_models.py MATERIALS), and the colours of
	// those slots. A twin takes its hue from the place, so each one wears its own set and keeps it while
	// the rider passes, instead of sharing one colour with every figure of the same pose.
	constexpr int32 CrowdSlots = 8;
	// 46.4 The three head shapes a figure carries (cap, beanie, long hair), the codes the builder writes into
	// its colour attribute. Each instance wears one of them, and the material hides the other two; a mesh
	// without the shapes (the Quaternius stand-in) keeps 1, which matches no code.
	const float HeadCodes[] = { 0.25f, 0.5f, 0.75f };
	// The walk shrinks to a point over the last metres of reach, so the baked pose that takes over again
	// stands where the twin is: no jump at the edge of the pool
	constexpr float WalkFadeCm = 900.f;
	// Seconds a figure needs to slide from its baked pose onto its stretch when the pool takes its place: long
	// enough that the step onto the lap does not read as a jump, short enough that it is no glide
	constexpr float WalkFadeInS = 0.4f;
	using WLCrowd::CrowdHash; // 96.2: in WLCrowd.h, so Wattlands.Crowd.Loops draws the loops as the crowd does
	FLinearColor CrowdSlotColor(const FName& Slot, uint32 Hue)
	{
		if (Slot == TEXT("Person_Skin"))     return SkinColors[Hue % UE_ARRAY_COUNT(SkinColors)];
		if (Slot == TEXT("Person_Shirt"))    return Bright[(Hue >> 3) % UE_ARRAY_COUNT(Bright)];
		if (Slot == TEXT("Person_Trousers")) return TrouserColors[(Hue >> 5) % UE_ARRAY_COUNT(TrouserColors)];
		if (Slot == TEXT("Person_Shoes"))    return ShoeColor;
		if (Slot == TEXT("Person_Hair"))     return HairColors[(Hue >> 7) % UE_ARRAY_COUNT(HairColors)];
		if (Slot == TEXT("Person_Eye"))      return EyeColor;
		// 46.4 The cap slot also carries the beanie and the long hair, so it takes the muted hair colours: a
		// bright red here would give half the crowd neon hair
		if (Slot == TEXT("Person_Cap"))      return HairColors[(Hue >> 9) % UE_ARRAY_COUNT(HairColors)];
		return IrisColor;
	}
	// 23.7 Animal part: center above the ground (cm, X forward), size (m), color index, how it moves
	enum class EMotion : uint8 { Rigid, Leg, Wing, Wiggle };
	struct FAnimalPart { FVector Offset; FVector Size; int32 Color; EMotion Motion; };
	enum EAnimal : int32 { MonkeyKind, ParrotKind, SnakeKind, CamelKind, LizardKind };
	const FLinearColor AnimalColors[] = { FLinearColor(0.22f, 0.13f, 0.06f), FLinearColor(0.5f, 0.36f, 0.25f), // fur, face
		FLinearColor(0.75f, 0.04f, 0.03f), FLinearColor(0.9f, 0.7f, 0.05f), FLinearColor(0.03f, 0.15f, 0.65f),     // macaw
		FLinearColor(0.08f, 0.22f, 0.04f), FLinearColor(0.5f, 0.36f, 0.2f), FLinearColor(0.05f, 0.04f, 0.03f),       // snake, camel, tuft
		FLinearColor(0.08f, 0.08f, 0.05f) };                                                                         // lizard
	const TArray<FAnimalPart> AnimalParts[] = {
		{ // monkey, 0.7 m on all fours
			{ FVector(-2.f, 0.f, 40.f), FVector(0.32f, 0.24f, 0.36f), 0, EMotion::Rigid },
			{ FVector(14.f, 0.f, 66.f), FVector(0.2f, 0.2f, 0.18f), 0, EMotion::Rigid },
			{ FVector(25.f, 0.f, 64.f), FVector(0.02f, 0.13f, 0.1f), 1, EMotion::Rigid },   // face, 1 cm proud of the head
			{ FVector(8.f, -15.f, 17.f), FVector(0.08f, 0.08f, 0.34f), 0, EMotion::Leg },  // arms
			{ FVector(8.f, 15.f, 17.f), FVector(0.08f, 0.08f, 0.34f), 0, EMotion::Leg },
			{ FVector(-12.f, -9.f, 12.f), FVector(0.1f, 0.1f, 0.24f), 0, EMotion::Leg },   // legs
			{ FVector(-12.f, 9.f, 12.f), FVector(0.1f, 0.1f, 0.24f), 0, EMotion::Leg },
			{ FVector(-38.f, 0.f, 50.f), FVector(0.4f, 0.05f, 0.05f), 0, EMotion::Rigid }, // tail
		},
		{ // macaw, flying
			{ FVector(0.f, 0.f, 0.f), FVector(0.34f, 0.13f, 0.13f), 2, EMotion::Rigid },
			{ FVector(19.f, 0.f, 5.f), FVector(0.11f, 0.11f, 0.11f), 2, EMotion::Rigid },
			{ FVector(26.f, 0.f, 3.f), FVector(0.04f, 0.04f, 0.05f), 3, EMotion::Rigid },
			{ FVector(-30.f, 0.f, -2.f), FVector(0.28f, 0.08f, 0.02f), 4, EMotion::Rigid },
			{ FVector(0.f, -22.f, 2.f), FVector(0.18f, 0.3f, 0.02f), 4, EMotion::Wing },
			{ FVector(0.f, 22.f, 2.f), FVector(0.18f, 0.3f, 0.02f), 4, EMotion::Wing },
		},
		{ // snake, 1.6 m
			{ FVector(75.f, 0.f, 4.f), FVector(0.12f, 0.1f, 0.07f), 5, EMotion::Wiggle },
			{ FVector(55.f, 0.f, 3.f), FVector(0.22f, 0.09f, 0.06f), 5, EMotion::Wiggle },
			{ FVector(35.f, 0.f, 3.f), FVector(0.22f, 0.09f, 0.06f), 5, EMotion::Wiggle },
			{ FVector(15.f, 0.f, 3.f), FVector(0.22f, 0.09f, 0.06f), 5, EMotion::Wiggle },
			{ FVector(-5.f, 0.f, 3.f), FVector(0.22f, 0.09f, 0.06f), 5, EMotion::Wiggle },
			{ FVector(-25.f, 0.f, 3.f), FVector(0.22f, 0.08f, 0.05f), 5, EMotion::Wiggle },
			{ FVector(-45.f, 0.f, 3.f), FVector(0.22f, 0.07f, 0.05f), 5, EMotion::Wiggle },
			{ FVector(-65.f, 0.f, 3.f), FVector(0.22f, 0.05f, 0.04f), 5, EMotion::Wiggle },
		},
		{ // dromedary, 2.4 m from nose to tail
			{ FVector(55.f, -22.f, 62.f), FVector(0.12f, 0.12f, 1.2f), 6, EMotion::Leg },
			{ FVector(55.f, 22.f, 62.f), FVector(0.12f, 0.12f, 1.2f), 6, EMotion::Leg },
			{ FVector(-55.f, -22.f, 62.f), FVector(0.12f, 0.12f, 1.2f), 6, EMotion::Leg },
			{ FVector(-55.f, 22.f, 62.f), FVector(0.12f, 0.12f, 1.2f), 6, EMotion::Leg },
			{ FVector(0.f, 0.f, 150.f), FVector(1.6f, 0.6f, 0.6f), 6, EMotion::Rigid },
			{ FVector(-5.f, 0.f, 198.f), FVector(0.6f, 0.45f, 0.36f), 6, EMotion::Rigid },  // hump
			{ FVector(88.f, 0.f, 195.f), FVector(0.24f, 0.22f, 0.9f), 6, EMotion::Rigid },  // neck
			{ FVector(112.f, 0.f, 238.f), FVector(0.5f, 0.2f, 0.2f), 6, EMotion::Rigid },   // head
			{ FVector(-82.f, 0.f, 150.f), FVector(0.04f, 0.05f, 0.45f), 7, EMotion::Rigid }, // tail
		},
		{ // monitor lizard, 1.3 m, dark so it reads on sand and asphalt
			{ FVector(0.f, 0.f, 9.f), FVector(0.45f, 0.18f, 0.12f), 8, EMotion::Rigid },
			{ FVector(31.f, 0.f, 10.f), FVector(0.18f, 0.12f, 0.09f), 8, EMotion::Rigid },
			{ FVector(-47.f, 0.f, 6.f), FVector(0.5f, 0.07f, 0.06f), 8, EMotion::Wiggle },
			{ FVector(13.f, -13.f, 4.f), FVector(0.07f, 0.15f, 0.06f), 8, EMotion::Leg },
			{ FVector(13.f, 13.f, 4.f), FVector(0.07f, 0.15f, 0.06f), 8, EMotion::Leg },
			{ FVector(-13.f, -13.f, 4.f), FVector(0.07f, 0.15f, 0.06f), 8, EMotion::Leg },
			{ FVector(-13.f, 13.f, 4.f), FVector(0.07f, 0.15f, 0.06f), 8, EMotion::Leg },
		},
	};
}

bool AWLRoad::NearGate(float DistanceCm, float MarginCm) const
{
	// Start gate, segment and power-up arches have posts at the roadside
	const float Length = Spline->GetSplineLength();
	TArray<float> GateCm { 0.f };
	for (const FWLSegmentDef& Segment : Segments)
	{
		if (Segment.Kind != EWLSegmentKind::Lap)
		{
			GateCm.Add(Segment.StartFraction * Length);
			GateCm.Add(Segment.EndFraction * Length);
		}
	}
	for (const float Fraction : WLPowerUp::GateFractions())
	{
		GateCm.Add(Fraction * Length);
	}
	for (const float Mark : GateCm)
	{
		const float Delta = FMath::Abs(DistanceCm - Mark);
		if (FMath::Min(Delta, Length - Delta) < MarginCm)
		{
			return true;
		}
	}
	return false;
}

void AWLRoad::AddSpectators()
{
	// Race course: crowd around the whole circuit, even without a climb; pedestrians exist without spectators too
	if (SpectatorGradePct <= 0.f && !bRaceCourse && !bSidewalks)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	auto Height = [&](float D) { return Spline->GetLocationAtDistanceAlongSpline(FMath::Fmod(D + Length, Length), ESplineCoordinateSpace::Local).Z; };
	// 81.3: the decor stands on the surface the baked landscape really has, like the scatter since 81.1 — beside
	// a cliff TerrainHeight lies metres above the interpolated quads, and the figure would hang in the air
	const FBox2D TerrainB = LandscapeBounds();
	FRandomStream Rng(Seed * 31 + 12);
	const int32 Life = WLLife::Get();
	// All parts of one figure get the same phase (custom data 0) and jump height (1) so they hop together
	// One colour per figure part: an instance of the given material with BaseColorFactor. Without a
	// material of its own the spectator material steps in, which carries the hop; only a missing
	// SpectatorMaterial falls back to a flat colour, and then nothing hops.
	auto Tint = [&](UMaterialInterface* Base, const FLinearColor& Color) -> UMaterialInterface*
	{
		UMaterialInterface* Source = Base ? Base : SpectatorMaterial.Get();
		if (!Source)
		{
			return ColorMaterial(Color, 0.8f);
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Source, this);
		Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
		return Material;
	};
	// Flat tint for the Quaternius stand-in and for the rare case of a missing figure material
	auto Paint = [&](const FLinearColor& Color) { return Tint(nullptr, Color); };
	TArray<UMaterialInterface*> FlagColors;
	for (const FLinearColor& Color : Bright)
	{
		FlagColors.Add(ColorMaterial(Color, 0.7f));
	}
	UMaterialInterface* PoleMaterial = ColorMaterial(FLinearColor(0.3f, 0.3f, 0.3f), 0.5f);

	// Street figures (42.1): two figures from the rider's base meshes in six poses, imported to
	// /Game/People by import_assets.py. The near file carries the far level as LOD1, so the engine picks
	// the detail level by screen size; the poses below stand in for the occasions (cheering in a race,
	// waving on a climb, walking along the sidewalk).
	auto LoadFigure = [](const TCHAR* Figure, const TCHAR* Pose) -> UStaticMesh*
	{
		const FString Stem = FString::Printf(TEXT("people_%s_%s_near"), Figure, Pose);
		// Quiet: a missing Sketchfab figure is the normal case without the downloads, the caller logs the set
		return LoadObject<UStaticMesh>(nullptr,
			*FString::Printf(TEXT("/Game/People/%s/StaticMeshes/%s.%s"), *Stem, *Stem, *Stem), nullptr,
			LOAD_NoWarn | LOAD_Quiet);
	};
	TArray<UStaticMesh*> Stand, Wave, Cheer, Walk, Hold;
	TArray<const TCHAR*> Figures;
	const TCHAR* PoseNames[] = { TEXT("stand"), TEXT("wave"), TEXT("cheer"), TEXT("walk"), TEXT("hold") };
	TArray<FString> Missing;
	auto LoadSet = [&](TArrayView<const TCHAR* const> Set)
	{
		Figures = TArray<const TCHAR*>(Set.GetData(), Set.Num());
		Missing.Reset();
		TArray<UStaticMesh*>* Lists[] = { &Stand, &Wave, &Cheer, &Walk, &Hold };
		for (TArray<UStaticMesh*>* List : Lists)
		{
			List->Reset();
		}
		for (const TCHAR* Figure : Figures)
		{
			for (int32 i = 0; i < UE_ARRAY_COUNT(PoseNames); ++i)
			{
				UStaticMesh* Mesh = LoadFigure(Figure, PoseNames[i]);
				Lists[i]->Add(Mesh);
				if (!Mesh)
				{
					Missing.Add(FString::Printf(TEXT("people_%s_%s_near"), Figure, PoseNames[i]));
				}
			}
		}
	};
	// 87.10: the Sketchfab figures first, the own two when one of them is missing (no download, import not run)
	LoadSet(SketchfabFigures);
	if (!Missing.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("WL spectators: Sketchfab figures incomplete (%d missing, e.g. %s), own figures"),
			Missing.Num(), *Missing[0]);
		LoadSet(OwnFigures);
	}
	if (!Missing.IsEmpty())
	{
		// Say which one is missing: an import that failed for one pose would otherwise only show as comic
		// figures in the game, with nothing to go on
		UE_LOG(LogTemp, Warning, TEXT("WL spectators: %s missing, falling back to the Quaternius poses (run Scripts/import_assets.py)"),
			*FString::Join(Missing, TEXT(", ")));
		// Quaternius stand-in: the frozen poses of 23.8, fetched and imported by the same scripts, keep the
		// crowd alive when the figures are missing (fresh checkout, import not run)
		auto LoadPose = [](const TCHAR* Path) { return LoadObject<UStaticMesh>(nullptr, Path); };
		Stand = { LoadPose(TEXT("/Game/Quaternius/People/Male_Standing.Male_Standing")),
			LoadPose(TEXT("/Game/Quaternius/People/Female_Standing.Female_Standing")),
			LoadPose(TEXT("/Game/Quaternius/People/Male_Standing_Hips.Male_Standing_Hips")),
			LoadPose(TEXT("/Game/Quaternius/People/Female_Standing_Hips.Female_Standing_Hips")) };
		Wave = { LoadPose(TEXT("/Game/Quaternius/People/Male_Standing_Waving.Male_Standing_Waving")) };
		Cheer = { LoadPose(TEXT("/Game/Quaternius/People/Male_LookingUp.Male_LookingUp")),
			LoadPose(TEXT("/Game/Quaternius/People/Female_LookingUp.Female_LookingUp")) };
		Walk = { LoadPose(TEXT("/Game/Quaternius/People/Male_Walking.Male_Walking")),
			LoadPose(TEXT("/Game/Quaternius/People/Female_Walking.Female_Walking")),
			LoadPose(TEXT("/Game/Quaternius/People/Male_Running.Male_Running")),
			LoadPose(TEXT("/Game/Quaternius/People/Female_Running.Female_Running")) };
		// A pose missing from an older import is dropped instead of costing the whole crowd (23.8)
		for (TArray<UStaticMesh*>* List : { &Stand, &Wave, &Cheer, &Walk, &Hold })
		{
			List->RemoveAll([](const UStaticMesh* Mesh) { return Mesh == nullptr; });
		}
		if (Stand.IsEmpty() || Walk.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("WL spectators: figures missing, run Scripts/fetch_assets.py and Scripts/import_assets.py first"));
			return;
		}
		Wave = Wave.IsEmpty() ? Stand : Wave;
		Cheer = Cheer.IsEmpty() ? Stand : Cheer;
		Hold = Hold.IsEmpty() ? Stand : Hold;
	}
	// The figures are built at roughly their real height (1.75 m male, 1.73 m female), the Quaternius ones
	// are exported at twice the size; one factor from the standing male normalizes either and keeps the
	// relative heights of the poses
	// 87.10: the Sketchfab figures are made at their own heights (1.63 to 1.81 m), the first one (1.78 m) normalizes
	const float FigureHeight = Stand[0]->GetBounds().BoxExtent.Z * 2.f;
	// A failed import could come back without bounds; keep a usable scale instead of dividing by zero
	const float PersonScale = FigureHeight > 1.f ? 180.f / FigureHeight : 1.f;
	// Only the street figures have animated twins; the Quaternius stand-in has none
	const bool bImported = Missing.IsEmpty();
	// 96.3: the raised-card pose, for every figure or for none. Optional: an import from before 96.3 lacks it, and
	// it must never count as missing (that would put the whole crowd on the Quaternius poses); without it every
	// placard stays at the chest
	TArray<UStaticMesh*> SignUp;
	for (int32 i = 0; bImported && i < Figures.Num(); ++i)
	{
		SignUp.Add(LoadFigure(Figures[i], TEXT("signup")));
	}
	if (SignUp.Contains(nullptr))
	{
		UE_LOG(LogTemp, Display, TEXT("WL spectators: no signup pose, all placards at the chest (run Scripts/make_people_models.py and Scripts/import_assets.py)"));
		SignUp.Reset();
	}
	// 46.2 The animated figures: one skinned mesh per figure and the twelve loops of each, all from the same
	// export as the baked poses, so a figure swaps to the skinned twin without moving, changing height or
	// clothes. A missing anim asset leaves the crowd as it was.
	if (bImported)
	{
		for (const TCHAR* Figure : Figures)
		{
			const FString Stem = FString::Printf(TEXT("people_%s_anim"), Figure);
			CrowdMeshes.Add(LoadObject<USkeletalMesh>(nullptr,
				*FString::Printf(TEXT("/Game/People/%s/SkeletalMeshes/%s.%s"), *Stem, *Stem, *Stem)));
			for (const TCHAR* Loop : CrowdLoopNames)
			{
				const FString Name = FString::Printf(TEXT("%s_%s"), *Stem, Loop);
				CrowdLoops.Add(LoadObject<UAnimSequence>(nullptr,
					*FString::Printf(TEXT("/Game/People/%s/SkeletalMeshes/%s.%s"), *Stem, *Name, *Name)));
			}
			// 96.3: an import from before 96.3 lacks signup; it must not switch off the whole animated crowd. Its
			// slot plays hold, and no card goes up
			TObjectPtr<UAnimSequence>& Up = CrowdLoops[CrowdLoops.Num() - CrowdLoopCount + LoopIndex(WLCrowd::ELoop::SignUp)];
			if (!Up)
			{
				Up = CrowdLoops[CrowdLoops.Num() - CrowdLoopCount + LoopIndex(WLCrowd::ELoop::Hold)];
				SignUp.Reset();
			}
		}
		if (CrowdMeshes.Contains(nullptr) || CrowdLoops.Contains(nullptr))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL spectators: animated figures missing, the near crowd keeps its baked poses (run Scripts/make_people_models.py --anim and Scripts/import_assets.py)"));
			CrowdMeshes.Reset();
			CrowdLoops.Reset();
		}
	}
	const bool bAnimated = bImported && CrowdMeshes.Num() == Figures.Num()
		&& CrowdLoops.Num() == Figures.Num() * CrowdLoopCount;
	struct FPart { FTransform Transform; float Phase, Jump, Shade, Head; int32 Person; };
	// One HISM per figure and pose; its material slots (skin, shirt, pants, shoes, hair, eye, iris, cap) are set by
	// PoseMaterials
	TMap<UStaticMesh*, TArray<FPart>> Parts;
	int32 People = 0, Groups = 0;
	float FirstKm = -1.f;
	// Elevated railway: its supports stand on the left sidewalk, no spectators there
	const bool bRail = RailEndFraction > RailStartFraction;
	const float RailFrom = RailStartFraction * Length, RailTo = RailEndFraction * Length;
	// The street figures' slots wear two textured materials from the rider's maps — pores on the skin, the
	// knit weave on everything else — on top of the spectator hop, which lives in the material: a slot on the
	// imported mesh's own material would stay on the ground while the figure hops. Without these two every
	// slot keeps the flat spectator tints (M_Spectator), which still hop.
	UMaterialInterface* PersonSkin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_PersonSkin.M_PersonSkin"));
	UMaterialInterface* PersonCloth = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_PersonCloth.M_PersonCloth"));
	if (!PersonSkin || !PersonCloth)
	{
		// Textures of the rider are part of the card; a silent fallback to flat colour would hide that they are gone
		UE_LOG(LogTemp, Warning, TEXT("WL spectators: %s missing, the figures keep flat colours (run Scripts/setup_materials.py)"),
			!PersonSkin && !PersonCloth ? TEXT("M_PersonSkin and M_PersonCloth")
				: !PersonSkin ? TEXT("M_PersonSkin") : TEXT("M_PersonCloth"));
	}
	// Clothing per figure: one colour set per pose mesh, because a HISM wears one material per slot for all
	// its instances; colour and skin tone change with the pose so the row doesn't look uniform
	TMap<UStaticMesh*, TArray<UMaterialInterface*>> PoseMaterials;
	// 87.10: one material per pack slot name (IsPackSlot), kept for the animated twins as well (UpdateCrowd).
	// Without M_PersonAtlas the slot falls back to a flat tint of the spectator material, which still hops.
	UMaterialInterface* PersonAtlas = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_PersonAtlas.M_PersonAtlas"),
		nullptr, LOAD_NoWarn | LOAD_Quiet);
	PackMaterials.Reset();
	auto PackMaterial = [&](const FName& Slot) -> UMaterialInterface*
	{
		if (const TObjectPtr<UMaterialInterface>* Known = PackMaterials.Find(Slot))
		{
			return Known->Get();
		}
		const FString Name = Slot.ToString();
		const FString Key = Name.RightChop(6); // after "Atlas_" or "Color_"
		FLinearColor Color = FLinearColor::White;
		UTexture* Texture = nullptr;
		if (Name.StartsWith(TEXT("Color_")))
		{
			Color = FLinearColor(FColor::FromHex(Key));
		}
		else
		{
			Texture = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/People/Textures/%s.%s"), *Key, *Key));
			if (!Texture)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL spectators: texture %s missing, slot stays grey (run Scripts/import_assets.py)"), *Key);
				Color = FLinearColor(0.4f, 0.4f, 0.4f);
			}
		}
		UMaterialInterface* Result = nullptr;
		if (PersonAtlas)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(PersonAtlas, this);
			if (Texture)
			{
				Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
			}
			Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
			Result = Material;
		}
		else
		{
			Result = Paint(Texture ? FLinearColor(0.5f, 0.5f, 0.5f) : Color);
		}
		PackMaterials.Add(Slot, Result);
		return Result;
	};
	if (!PersonAtlas && Figures.Num() > 0 && Figures[0] == SketchfabFigures[0])
	{
		UE_LOG(LogTemp, Warning, TEXT("WL spectators: M_PersonAtlas missing, the Sketchfab figures wear flat colours (run Scripts/setup_materials.py)"));
	}
	auto Dress = [&](const TArray<UStaticMesh*>& Meshes, int32 Offset)
	{
		for (int32 i = 0; i < Meshes.Num(); ++i)
		{
			const FLinearColor Skin = SkinColors[(Offset + i) % UE_ARRAY_COUNT(SkinColors)];
			const FLinearColor Shirt = Bright[(Offset + i * 3) % UE_ARRAY_COUNT(Bright)];
			const FLinearColor Trousers = TrouserColors[(Offset + i) % UE_ARRAY_COUNT(TrouserColors)];
			const FLinearColor Hair = HairColors[(Offset + i) % UE_ARRAY_COUNT(HairColors)];
			const FLinearColor Cap = HairColors[(Offset + i * 2) % UE_ARRAY_COUNT(HairColors)];
			// 87.10: a Sketchfab figure keeps its own texture or colour per slot, shared by every pose of it
			const TArray<FStaticMaterial>& Own = Meshes[i]->GetStaticMaterials();
			if (Own.Num() > 0 && IsPackSlot(Own[0].MaterialSlotName))
			{
				TArray<UMaterialInterface*> Materials;
				for (const FStaticMaterial& Slot : Own)
				{
					Materials.Add(PackMaterial(Slot.MaterialSlotName));
				}
				PoseMaterials.Add(Meshes[i], Materials);
				continue;
			}
			if (Meshes[i]->GetStaticMaterials().Num() < 7)
			{
				// Quaternius stand-in: skin, shirt, pants, shoes — flat tints of the spectator material, which
				// carries the hop; the imported slots' own materials would not
				PoseMaterials.Add(Meshes[i], { Paint(Skin), Paint(Shirt), Paint(Trousers), Paint(ShoeColor) });
				continue;
			}
			TArray<UMaterialInterface*> Materials = { Tint(PersonSkin, Skin), Tint(PersonCloth, Shirt),
				Tint(PersonCloth, Trousers), Tint(PersonCloth, ShoeColor), Tint(PersonCloth, Hair),
				Tint(PersonCloth, EyeColor), Tint(PersonCloth, IrisColor) };
			// 46.4 the last slot carries the cap, the beanie and the long hair; a figure from an import before
			// that slot simply has none, and its instances keep the code that matches no shape
			if (Meshes[i]->GetStaticMaterials().Num() >= CrowdSlots)
			{
				Materials.Add(Tint(PersonCloth, Cap));
			}
			PoseMaterials.Add(Meshes[i], Materials);
		}
	};
	Dress(Stand, 0);
	Dress(Wave, 1);
	Dress(Cheer, 3);
	Dress(Walk, 2);
	Dress(Hold, 4);
	Dress(SignUp, 5);
	// Placards (23.8): a few spectators hold up a sign with a short slogan. Only from normal liveliness on,
	// and only one group per 500 m, so the route has a few of them instead of a pile at the start.
	// 96.3: these are the rolled ones; WLCrowd::SignMembers adds hashed ones to any group from liveliness 1 on
	const float SignChance = 0.07f * Life;
	const TCHAR* Slogans[] = { TEXT("Hopp hopp!"), TEXT("Weiter so!"), TEXT("Du schaffst das!"), TEXT("Kette rechts!"),
		TEXT("Bergziege!"), TEXT("Nicht aufgeben!"), TEXT("Gib Gas!"), TEXT("Fast geschafft!"), TEXT("Radel doch!"),
		TEXT("Beine wie Motoren!") };
	UMaterialInterface* PlacardMat = ColorMaterial(FLinearColor(0.95f, 0.94f, 0.89f), 0.8f);
	UMaterialInterface* CardPost = ColorMaterial(FLinearColor(0.36f, 0.28f, 0.19f), 0.75f);
	// 96.3: the printed cards, one instance of M_Placard per tile of the 4 x 4 atlas (make_placards.py). The slogans
	// and symbols there are world content like the place names, German and not translated. Without the material
	// the cards stay plain with today's text on them
	TArray<UMaterialInterface*> PlacardMats;
	if (UMaterialInterface* PlacardBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Placard.M_Placard"),
		nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		for (int32 Tile = 0; Tile < 16; ++Tile)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(PlacardBase, this);
			Mid->SetScalarParameterValue(TEXT("TileX"), static_cast<float>(Tile % 4));
			Mid->SetScalarParameterValue(TEXT("TileY"), static_cast<float>(Tile / 4));
			PlacardMats.Add(Mid);
		}
	}
	else
	{
		static bool bSaid = false;
		UE_LOG(LogTemp, Display, TEXT("WL spectators: M_Placard missing, placards fall back to text%s"),
			bSaid ? TEXT("") : TEXT(" (run Scripts/make_placards.py, Scripts/import_assets.py and Scripts/setup_materials.py)"));
		bSaid = true;
	}
	int32 Signs = 0, Pairs = 0, RaisedSigns = 0, GroupSeq = 0;
	TArray<FString> PlacardKm; // 96.3: the first few, for aiming a screenshot
	// Only one group per 500 m may hold a placard, so they spread over the route instead of piling up at the start
	bool bSignHere = false;
	// 96.3: this member of its group holds a card by the group's hash (WLCrowd::SignMembers), beside the rolled ones
	bool bHashSign = false;
	float SignKm = 0.f;
	int32 PersonSeq = 0;
	// Build a figure; hops along when Jump > 0 (world position offset in the material)
	enum class EPose : uint8 { Stand, Wave, Cheer, Walk };
	// 46.4: only the street figures carry the hold pose (hands at chest height for a card); the Quaternius
	// stand-in keeps the card on its post. Both figure sets have it, the import check above asked for every pose
	const bool bHoldPose = bImported;
	// ForcedLoop: 46.3, see the talking-pair call site; bListener: 96.2, the pair's second partner
	auto Person = [&](const FVector& Feet, const FRotator& Face, float Jump, EPose Pose, bool bWalk = false,
		int32 ForcedLoop = INDEX_NONE, bool bListener = false)
	{
		// 96.3: the person's own hash for its card (kind, tile, slogan): no draw from the random stream
		const uint32 PersonHash = CrowdHash(static_cast<uint32>(++PersonSeq) ^ 0xCA2Du);
		// Drawn before the mesh: the card comes before the figure in the random stream, so the same seed
		// always builds the same crowd. 96.3: this draw stays exactly as it was; the hashed signs come on top
		const bool bRolled = Pose != EPose::Walk && bSignHere && SignChance > 0.f && Rng.FRand() < SignChance;
		const bool bSign = bRolled || (bHashSign && Pose != EPose::Walk);
		const bool bHeld = bSign && bHoldPose;
		const bool bRaised = bHeld && !SignUp.IsEmpty() && WLCrowd::SignKind(PersonHash) == WLCrowd::EPlacard::Raised;
		// Every pose list holds one mesh per figure, so the draw below takes the same number either way
		const TArray<UStaticMesh*>& Choices = bHeld ? (bRaised ? SignUp : Hold)
			: Pose == EPose::Walk ? Walk : Pose == EPose::Cheer ? Cheer : Pose == EPose::Wave ? Wave : Stand;
		UStaticMesh* Mesh = Choices[Rng.RandRange(0, Choices.Num() - 1)];
		// A card in front of the chest or over the head, its print towards the road the figure faces. Held in both
		// hands with the street figures, on a post below it with the stand-in
		UStaticMeshComponent* Card = nullptr;
		if (bSign)
		{
			const FVector Out(FMath::Cos(FMath::DegreesToRadians(Face.Yaw)), FMath::Sin(FMath::DegreesToRadians(Face.Yaw)), 0.f);
			// 96.3: the card spans the hands of the pose, 6 cm beyond each (they stand 0.50 m apart), 3 cm in front of
			// them (WLCrowd::CardPose); the figures are scaled by PersonScale
			const FCardGrip& Grip = bHeld ? CardGrip(Figures[Choices.IndexOfByKey(Mesh) % Figures.Num()]) : CardGrips[0];
			const float Ahead = (bRaised ? Grip.RaisedAhead : Grip.HoldAhead) * 100.f * PersonScale + 3.f;
			const float GripUp = bRaised ? Grip.RaisedUp : Grip.HoldUp;
			const float Up = GripUp * 100.f * PersonScale + WLCrowd::CardLift(GripUp) * 100.f;
			const FVector CardCentre = Feet + Out * (bHeld ? Ahead : 32.f) + FVector(0.f, 0.f, bHeld ? Up : 128.f);
			UMaterialInterface* Print = PlacardMats.IsEmpty() ? PlacardMat : PlacardMats[(PersonHash >> 8) % PlacardMats.Num()];
			// The post card at the print's aspect (0.7 x 0.5) instead of 0.9 m wide, so the atlas tile is not stretched
			Card = AddBox(CardCentre, Face, bHeld ? FVector(0.02f, 0.62f, 0.44f) : FVector(0.04f, 0.7f, 0.5f), Print);
			Card->SetCastShadow(false); // 96.3: some 300 cards in the city; a 2 cm card's shadow is not worth it
			Card->SetCullDistance(12000.f);
			if (!bHeld)
			{
				// Post up to the lower edge of the card: it must not stand inside the thin card
				AddBox(CardCentre - FVector(0.f, 0.f, 52.5f), Face, FVector(0.04f, 0.06f, 0.55f), CardPost);
			}
			// The rolled sign keeps its slogan draw, used or not, so the stream stays as it was
			const int32 Slogan = bRolled ? Rng.RandRange(0, UE_ARRAY_COUNT(Slogans) - 1)
				: static_cast<int32>(PersonHash % UE_ARRAY_COUNT(Slogans));
			if (PlacardMats.IsEmpty())
			{
				UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
				Text->SetText(FText::FromString(Slogans[Slogan]));
				Text->SetTextRenderColor(FColor(22, 22, 24));
				Text->SetWorldSize(bHeld ? 6.5f : 9.f); // the held card is narrower than the posted one
				Text->SetHorizontalAlignment(EHTA_Center);
				Text->SetVerticalAlignment(EVRTA_TextCenter);
				// 96.3: on the card, so it follows the card into the hands; its own scale, not the card's 2 cm
				Text->SetupAttachment(Card);
				Text->SetUsingAbsoluteScale(true);
				Text->SetCastShadow(false);
				Text->SetCullDistance(6000.f);
				Text->RegisterComponent();
				Text->SetWorldLocationAndRotation(GetActorTransform().TransformPosition(CardCentre + Out * (bHeld ? 2.f : 3.f)),
					GetActorTransform().TransformRotation(Face.Quaternion()));
			}
			Jump = 0.f;
			if (bHeld)
			{
				// A sign holder keeps both hands on its card
				ForcedLoop = LoopIndex(bRaised ? WLCrowd::ELoop::SignUp : WLCrowd::ELoop::Hold);
			}
			++Signs;
			RaisedSigns += bRaised ? 1 : 0;
			if (PlacardKm.Num() < 8)
			{
				PlacardKm.Add(FString::Printf(TEXT("%.2f"), SignKm));
			}
		}
		// 46.4: one of the three head shapes per figure. The material hides the other two; a mesh from an
		// older import has none and keeps the code that matches no shape
		float Head = 1.f;
		if (Mesh->GetStaticMaterials().Num() >= CrowdSlots)
		{
			Head = HeadCodes[Rng.RandRange(0, UE_ARRAY_COUNT(HeadCodes) - 1)];
		}
		// 68.1: the baked figure and its animated twin stand one quarter further round than the card, the
		// post and the text, which are built facing the yaw itself. The Quaternius stand-in keeps its old
		// angle: its axis was never measured, and it only stands in when the figures are missing
		const FRotator Facing(0.f, Face.Yaw + (bImported ? FigureYawOffset : 0.f), 0.f);
		Parts.FindOrAdd(Mesh).Add({ FTransform(Facing, Feet, FVector(PersonScale)), Rng.FRand(), Jump, Rng.FRand(), Head,
			INDEX_NONE });
		// 46.2: the animated twin takes the same place when the rider comes near, playing the loop that fits
		// the occasion; a standing crowd draws from seven loops (WLCrowd::StandLoop) so a group is not all one
		// gesture
		if (bAnimated)
		{
			FPart& Part = Parts.FindChecked(Mesh).Last();
			Part.Person = Spectators.Num();
			FWSpectator& Spectator = Spectators.AddDefaulted_GetRef();
			Spectator.Transform = Part.Transform;
			// Every pose list holds the figures in the order of Figures (LoadSet above)
			Spectator.Figure = static_cast<uint8>(Choices.IndexOfByKey(Mesh) % Figures.Num());
			// 96.2: the standing crowd draws its loop by weight from a hash of its place (mostly waiting and
			// clapping, the loud gestures rarely), not from the random stream, so the layout stays as it was.
			// A figure baked with its arms up keeps the gesture of its pose and starts inside it (UpdateCrowd)
			const WLCrowd::ELoop Loop = Pose == EPose::Walk ? WLCrowd::ELoop::Walk
				: Pose == EPose::Cheer ? WLCrowd::ELoop::Cheer : Pose == EPose::Wave ? WLCrowd::ELoop::Wave
				: WLCrowd::StandLoopAt(static_cast<uint32>(Part.Person));
			Spectator.Loop = static_cast<uint8>(ForcedLoop != INDEX_NONE ? ForcedLoop : LoopIndex(Loop));
			Spectator.Start = bListener ? WLCrowd::EStart::Listener
				: ForcedLoop == INDEX_NONE && (Pose == EPose::Cheer || Pose == EPose::Wave) ? WLCrowd::EStart::ArmsUp
				: WLCrowd::EStart::Rest;
			Spectator.bWalk = bWalk;
			Spectator.Head = Part.Head;
			if (Card)
			{
				Spectator.Card = Card;
				Spectator.CardRest = Card->GetRelativeTransform();
			}
			CrowdPlaces.Add(Spectator.Transform.GetLocation());
		}
	};
	// Race course: a group every 12 m and denser, otherwise only at climbs every 20 m
	const float StepCm = bRaceCourse ? 1200.f : 2000.f;
	for (float D = 0.f; D < Length; D += StepCm)
	{
		// Without a climb threshold no spectators; pedestrians come further down regardless
		if (!bRaceCourse && (SpectatorGradePct <= 0.f || (Height(D + 2500.f) - Height(D - 2500.f)) / 50.f < SpectatorGradePct))
		{
			continue;
		}
		// 95.2: in the residential district only every third slot carries a group (36 m apart, ~30 m of room
		// between the rows), so the front yards and the street furniture behind the crowd can be seen from the
		// road; the crowd still lines the whole circuit elsewhere. The 0.6–0.95 are the sections of the house
		// and yard layers in build_city() — moving the district there has to move this range too. Flags count
		// placed groups and placards sit on 500 m slots, so both grow sparser here with the crowd
		if (bRaceCourse && D > 0.6f * Length && D < 0.95f * Length
			&& static_cast<int32>(D / StepCm) % 3 != 0)
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector Forward(Right.Y, -Right.X, 0.f);
		// On the 2 m verge (top edge 8 cm below the asphalt, road height at its own spot), on slopes on the
		// terrain; in the city the group stands on the sidewalk, whose slabs are 11 cm above the asphalt
		const float WalkZ = bSidewalks ? 11.f : -8.f;
		auto Ground = [&](const FVector& At)
		{
			return FMath::Max(LandscapeHeight(FVector2D(At), TerrainB), Height(D + FVector::DotProduct(At - P, Forward)) + WalkZ);
		};
		for (const float Side : { -1.f, 1.f })
		{
			const float Offset = (RoadWidthM * 0.5f + 1.f) * 100.f;
			const FVector Spot = P + Right * Side * Offset;
			// Not at the guard rail (river, slope), on bridges, in tunnels, where the terrain drops off right away,
			// on cross streets, at arches and railway supports or when another piece of road
			// (neighboring hairpin, side path) is closer (the sampling only overestimates)
			// 81.3: the drop test asks the baked surface, like the placement: the row stands on the verge at road
			// height, so where the landscape lies more than 75 cm below the road there is no verge to stand on
			if (Rng.FRand() < (bRaceCourse ? 0.05f : 0.25f) || IsInBridge(D) || IsInTunnel(D) || NeedsGuardRail(D, Side)
				|| LandscapeHeight(FVector2D(Spot), TerrainB) < P.Z - 75.f || IsAtCrossStreet(D, 300.f) || NearGate(D, 300.f)
				|| (bRail && Side < 0.f && D > RailFrom && D < RailTo)
				|| FindNearest(FVector2D(Spot)).Distance < Offset || IsInCrossing(Spot, 300.f)
				|| NearBranch(Spot, RoadWidthM * 50.f + 500.f))
			{
				continue;
			}
			const int32 Count = WLLife::Count(bRaceCourse ? Rng.RandRange(3, 6) : Rng.RandRange(1, 4), Life); // 23.5
			bSignHere = FMath::Fmod(D, 50000.f) < StepCm;
			// 46.3: in some standing groups two neighbours turn to each other and talk instead of all
			// facing the road. Not where a placard stands, whose card would then face the partner. On the
			// circuit too, where the crowd is: its sidewalk groups are the only ones in a city.
			const int32 PairStart = (!bRaceCourse || bSidewalks) && !bSignHere && Count >= 2 && Rng.FRand() < 0.5f
				? Rng.RandRange(0, Count - 2) : INDEX_NONE;
			// Both partners stand on the same line, otherwise the one further out would talk past the other
			const float PairOut = PairStart != INDEX_NONE ? Rng.FRandRange(0.f, bSidewalks ? 20.f : 80.f) : 0.f;
			Pairs += PairStart != INDEX_NONE ? 1 : 0;
			// 96.3: more placards without a single further draw: which members hold one comes from the group's hash
			const uint32 SignBits = WLCrowd::SignMembers(CrowdHash(static_cast<uint32>(++GroupSeq) ^ 0x51A6u), Count, Life, bRaceCourse);
			SignKm = D / 100000.f;
			for (int32 k = 0; k < Count; ++k)
			{
				// Draw random numbers one by one: evaluation order within an expression is unspecified
				const bool bTalking = PairStart != INDEX_NONE && (k == PairStart || k == PairStart + 1);
				bHashSign = k < 32 && ((SignBits >> k) & 1u) != 0u && !bTalking;
				// The row stands close to the curb on a sidewalk, where the pedestrians walk in the outer lane
				// and would otherwise pass through the crowd (46.3); on a verge there is room for a wider spread
				const float Out = bTalking ? PairOut : Rng.FRandRange(0.f, bSidewalks ? 20.f : 80.f);
				const float Spacing = Rng.FRandRange(70.f, 110.f);
				FVector Feet = Spot + Right * Side * Out + Forward * (k - (Count - 1) * 0.5f) * Spacing;
				Feet.Z = Ground(Feet);
				// The row runs along the sidewalk, so facing along it is facing the neighbour
				// Draw the random beforehand: in the arguments the evaluation order would be open
				const float Yaw = bTalking
					? Forward.Rotation().Yaw + (k == PairStart ? 0.f : 180.f) + Rng.FRandRange(-12.f, 12.f)
					: (-Right * Side).Rotation().Yaw + Rng.FRandRange(-25.f, 25.f);
				const float Jump = Rng.FRand() < 0.6f ? Rng.FRandRange(10.f, 30.f) : 0.f;
				// Occasion: a race crowd cheers the peloton, the crowd on a climb waves the riders up, the rest stands
				// (a talking pair stands: a waving arm next to its partner's ear looks wrong)
				const EPose Pose = bTalking ? EPose::Stand : bRaceCourse ? (Rng.FRand() < 0.65f ? EPose::Cheer : EPose::Stand)
					: (Rng.FRand() < 0.3f ? EPose::Wave : EPose::Stand);
				// 96.2: the second partner listens first, so the two take turns instead of talking at once
				Person(Feet, FRotator(0.f, Yaw, 0.f), bTalking ? 0.f : Jump, Pose, false,
					bTalking ? LoopIndex(WLCrowd::ELoop::Talk) : INDEX_NONE, bTalking && k == PairStart + 1);
				++People;
			}
			bHashSign = false;
			// ponytail: one keep-out per group (Alps ~460), scatter checks them linearly; grid needed if building gets noticeably slower
			KeepOut.Add(FVector(Spot.X, Spot.Y, 300.f * FMath::Max(1.f, WLLife::Factor(Life)))); // 23.5: lots means wider groups
			FirstKm = FirstKm < 0.f ? D / 100000.f : FirstKm;
			// Every sixth group (every twentieth on the circuit) waves a flag on a 3.2 m pole
			if (++Groups % (bRaceCourse ? 20 : 6) == 0)
			{
				// Base on the curb side of the row: further out the pole would stand in the pedestrians' lane
				FVector Base = Spot - Right * Side * 40.f - Forward * 150.f;
				Base.Z = Ground(Base);
				AddBox(Base + FVector(0.f, 0.f, 160.f), FRotator::ZeroRotator, FVector(0.04f, 0.04f, 3.2f), PoleMaterial);
				FFlag& Flag = Flags.AddDefaulted_GetRef();
				Flag.Top = Base + FVector(0.f, 0.f, 320.f);
				Flag.Phase = Rng.FRandRange(0.f, 6.f);
				UMaterialInterface* Cloth = FlagColors[Rng.RandRange(0, FlagColors.Num() - 1)];
				for (int32 Strip = 0; Strip < 4; ++Strip)
				{
					UStaticMeshComponent* Box = AddBox(Flag.Top, FRotator::ZeroRotator, FVector(0.3f, 0.02f, 0.8f), Cloth);
					Box->SetCastShadow(false);
					Flag.Strips.Add(Box);
				}
			}
		}
	}

	// Pedestrians on the sidewalk: walking at the outer edge, some in twos or threes
	bSignHere = false; // placards only among the spectators at the road edge
	int32 Walkers = 0;
	int32 WalkGroups = 0; // 87.10: a group's members share their walk clock (UpdateCrowd)
	if (bSidewalks)
	{
		for (float D = 0.f; D < Length; D += 2500.f)
		{
			if (Rng.FRand() < 0.5f)
			{
				continue;
			}
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FVector Forward(Right.Y, -Right.X, 0.f);
			for (const float Side : { -1.f, 1.f })
			{
				// Outer lane of the pavement, clear of the crowd standing at the curb: a walking figure moves
				// across by WalkAcrossCm; its feet stay on the slabs, and only the outer shoulder may hang
				// over the edge at the far end of that swing
				const FVector Spot = P + Right * Side * (RoadWidthM * 0.5f + 1.95f) * 100.f;
				// 54.2: how far the group walks from its spot along the pavement — the stretch plus the spread of
				// the largest group this liveliness can draw (members up to 1 m apart, so half the row is 50 cm a
				// member). The gaps in the pavement (cross streets, crossings, branches) and the gate posts keep
				// that far from the spot, so no walker steps off the slabs at full size. The margins beyond the
				// reach are the ones the old stretch had
				const float Reach = WLCrowd::WalkAlongCm + (WLLife::Count(3, Life) - 1) * 50.f;
				if (IsAtCrossStreet(D, Reach + 120.f) || IsInBridge(D) || IsInTunnel(D) || NearGate(D, Reach + 20.f)
					|| TerrainHeight(FVector2D(Spot)) < P.Z - 75.f || IsInCrossing(Spot, Reach + 20.f)
					|| NearBranch(Spot, RoadWidthM * 50.f + 220.f + Reach)
					|| (bRail && Side < 0.f && D > RailFrom && D < RailTo))
				{
					continue;
				}
				const int32 Count = WLLife::Count(Rng.RandRange(1, 3), Life); // 23.5
				// No tree or lamp post through the pedestrians: half the row (members up to 1 m apart) plus the
				// stretch they walk (WLCrowd::WalkPose, 3.6 m either way along, 0.15 m across), so nobody walks into one
				// — and the stretch never leaves the 2 m of slab
				KeepOut.Add(FVector(Spot.X, Spot.Y, FMath::Max(300.f, (Count - 1) * 50.f + WLCrowd::WalkAlongCm)));
				// The whole group walks at one pace from where it stands (87.10, MoveCrowd), so neighbours keep their
				// spacing instead of drifting into each other
				Rng.FRand(); // the group's walk phase before 87.10 (see MoveCrowd): keeps the rest of the layout in place
				for (int32 k = 0; k < Count; ++k)
				{
					FVector Feet = Spot + Forward * (k - (Count - 1) * 0.5f) * Rng.FRandRange(60.f, 100.f);
					Feet.Z = P.Z + 11.f; // sidewalk slabs
					// Walking pose: along the sidewalk in the direction of travel (54.2), slightly off line
					const float Along = Forward.Rotation().Yaw;
					Rng.FRand(); // the draw that picked a direction before 54.2: keeps the rest of the layout in place
					Person(Feet, FRotator(0.f, Along + Rng.FRandRange(-20.f, 20.f), 0.f), 0.f, EPose::Walk, true);
					if (bAnimated)
					{
						// The stretch follows the pavement, not the pose's yaw (that one is off by up to 20°)
						Spectators.Last().WalkDir = Forward;
						Spectators.Last().WalkGroup = WalkGroups;
					}
					++Walkers;
				}
				++WalkGroups;
			}
		}
		// 23.6: pedestrians on the cross streets' sidewalks (AddCrossStreets), walking along them, and some
		// waiting at the corners for the crosswalk over the main road. Never on the asphalt, so no vehicle meets them.
		const float Half = RoadWidthM * 35.f;
		for (int32 i = 0; i < CrossStreets; ++i)
		{
			const float D = CrossStreetCm(i);
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FVector Forward(Right.Y, -Right.X, 0.f);
			for (const float Side : { -1.f, 1.f })
			{
				for (const float Edge : { -1.f, 1.f })
				{
					const float Z = Spline->GetLocationAtDistanceAlongSpline(D + Edge * (Half + 100.f), ESplineCoordinateSpace::Local).Z + 11.f;
					const int32 Count = WLLife::Count(3, Life);
					for (int32 k = 0; k < Count; ++k)
					{
						// Staggered: one per stretch of the 50 m, so no two stand inside each other
						const float Out = RoadWidthM * 50.f + 600.f + (k + Rng.FRand()) * 5000.f / Count;
						const float Lateral = Rng.FRandRange(50.f, 150.f); // across the 2 m slab
						FVector Feet = P + Right * Side * Out + Forward * Edge * (Half + Lateral);
						Feet.Z = Z;
						const float Along = (Right * Side).Rotation().Yaw + (Rng.FRand() < 0.5f ? 180.f : 0.f);
						Person(Feet, FRotator(0.f, Along + Rng.FRandRange(-15.f, 15.f), 0.f), 0.f, EPose::Walk);
						++Walkers;
					}
					// On the main sidewalk beside the crosswalk (3 m from the junction mouth), facing the road
					if (Rng.FRand() < 0.6f)
					{
						FVector Feet = P + Right * Side * (RoadWidthM * 50.f + 120.f) + Forward * Edge * (Half + 300.f);
						Feet.Z = Spline->GetLocationAtDistanceAlongSpline(D + Edge * (Half + 300.f), ESplineCoordinateSpace::Local).Z + 11.f;
						Person(Feet, FRotator(0.f, (-Right * Side).Rotation().Yaw + Rng.FRandRange(-20.f, 20.f), 0.f), 0.f, EPose::Stand);
						++Walkers;
					}
				}
			}
		}
	}

	for (const TPair<UStaticMesh*, TArray<FPart>>& ByMesh : Parts)
	{
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(ByMesh.Key);
		const TArray<UMaterialInterface*>& Slots = PoseMaterials[ByMesh.Key];
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			Comp->SetMaterial(Slot, Slots[Slot]);
		}
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCullDistances(20000.f, 30000.f);
		Comp->WorldPositionOffsetDisableDistance = 6000; // hop only within 60 m: otherwise an invalid shadow cache every frame
		Comp->SetNumCustomDataFloats(4); // phase, jump, brightness jitter, head shape
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		for (const FPart& Part : ByMesh.Value)
		{
			const int32 Index = Comp->AddInstance(Part.Transform);
			Comp->SetCustomData(Index, { Part.Phase, Part.Jump, Part.Shade, Part.Head });
			// 46.2: the spectator now knows where its baked pose stands
			if (Part.Person != INDEX_NONE)
			{
				Spectators[Part.Person].Hism = Comp;
				Spectators[Part.Person].Instance = Index;
			}
		}
	}
	// 46.2: the pool of animated figures, idle until the rider comes near. One component per place in reach,
	// so no figure is ever created while riding.
	if (bAnimated)
	{
		CrowdShown.Init(INDEX_NONE, WLCrowd::PoolSize);
		CrowdFadeIn.Init(0.f, WLCrowd::PoolSize);
		CrowdWalkTime.Init(0.f, WLCrowd::PoolSize);
		CrowdLoopT.Init(0.f, WLCrowd::PoolSize);
		CrowdYaw.Init(0.f, WLCrowd::PoolSize);
		// Own materials per slot, tinted per place in UpdateCrowd. Without the figure materials the flat
		// spectator material steps in, as it does for the baked poses.
		UMaterialInterface* SkinBase = PersonSkin ? PersonSkin : SpectatorMaterial.Get();
		UMaterialInterface* ClothBase = PersonCloth ? PersonCloth : SpectatorMaterial.Get();
		if (SkinBase && ClothBase)
		{
			CrowdSlotMaterials.Reserve(WLCrowd::PoolSize * CrowdSlots);
			for (int32 i = 0; i < WLCrowd::PoolSize * CrowdSlots; ++i)
			{
				CrowdSlotMaterials.Add(UMaterialInstanceDynamic::Create(i % CrowdSlots == 0 ? SkinBase : ClothBase, this));
			}
		}
		for (int32 i = 0; i < WLCrowd::PoolSize; ++i)
		{
			USkeletalMeshComponent* Figure = NewObject<USkeletalMeshComponent>(this, NAME_None, RF_Transient);
			Figure->SetupAttachment(RootComponent);
			Figure->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Figure->SetVisibility(false, true);
			// Tick only while the figure stands near the rider (UpdateCrowd switches it on and off)
			Figure->PrimaryComponentTick.bCanEverTick = true;
			Figure->PrimaryComponentTick.bStartWithTickEnabled = false;
			Figure->RegisterComponent();
			CrowdPool.Add(Figure);
		}
	}
	// 46.3: where the pool hands a place back. Its places along both sides of the road reach about
	// half the pool per side divided by the density along the lap, and they stand a road half-width out, so
	// the radius is that plus the lateral offset. In the city it lies well inside the full reach, and a
	// walker dropped out there would jump the length of its stretch. Measured over the whole lap once: the exact
	// set of nearest places shifts by metres from one match to the next, and a horizon taken from it would
	// make every walker jerk
	if (CrowdPlaces.Num() > 0 && Length > 0.f)
	{
		const float Along = (WLCrowd::PoolSize * 0.5f) * Length / CrowdPlaces.Num();
		const float Lateral = RoadWidthM * 50.f + 100.f;
		CrowdReachCm = FMath::Min(WLCrowd::ReachCm, FMath::Sqrt(Lateral * Lateral + Along * Along));
	}
	UE_LOG(LogTemp, Display, TEXT("WL spectators: %d in %d groups %s (first at %.1f km), %d flags, %d placards (%d raised, %d chest), %d pedestrians, %d talking pairs, pool at %.0f m"),
		People, Groups, bRaceCourse ? TEXT("around the whole circuit") : TEXT("at climbs"), FirstKm, Flags.Num(), Signs, RaisedSigns,
		Signs - RaisedSigns, Walkers, Pairs, CrowdReachCm / 100.f);
	if (!PlacardKm.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("WL placards: first at %s km"), *FString::Join(PlacardKm, TEXT(", ")));
	}
}

void AWLRoad::UpdateCrowd(const FVector* Player, const FVector& Forward)
{
	if (CrowdPool.IsEmpty())
	{
		return;
	}
	// Which places stand as animated figures: the nearest ones around the rider, none below medium detail.
	// The pool's current places count as nearer, so only a noticeably closer place takes their slot (53.2)
	TArray<int32> Wanted;
	if (Player && WLDetail::Get() >= 2)
	{
		WLCrowd::Select(CrowdPlaces, *Player, WLCrowd::ReachCm, CrowdPool.Num(), Wanted, CrowdShown, WLCrowd::KeepCm);
	}
	// Hand back every place that is no longer wanted: its baked pose steps back in
	for (int32 Slot = 0; Slot < CrowdPool.Num(); ++Slot)
	{
		const int32 Shown = CrowdShown[Slot];
		if (Shown == INDEX_NONE || Wanted.Contains(Shown))
		{
			continue;
		}
		const FWSpectator& Back = Spectators[Shown];
		// 46.3: a pedestrian goes only once its stretch has closed; a place dropped mid-stretch would jump by up to
		// WalkAlongCm. Where the crowd is denser than the lap-wide estimate, the place waits a few matches
		// for its twin. Below medium detail there is no walker left to wait for, so it goes at once
		// 96.4: a standing figure likewise waits until it has turned back to its baked heading, or its body would
		// snap by up to 35 deg where the local pool edge lies inside the fade's horizon
		if (Player && WLDetail::Get() >= 2 && (Back.bWalk ? CrowdWalkFade(Back.Transform.GetLocation(), *Player) > 0.f
			: FMath::Abs(CrowdYaw[Slot]) > 0.2f))
		{
			continue;
		}
		if (Back.Hism)
		{
			// Only the scale changes, so the instance matrix is enough; a render state rebuild would recreate
			// the proxy and re-upload every baked figure on this mesh (see WLParticles on the same flag)
			Back.Hism->UpdateInstanceTransform(Back.Instance, Back.Transform, false, false, true);
		}
		CrowdShown[Slot] = INDEX_NONE;
		CrowdPool[Slot]->SetVisibility(false, true);
		CrowdPool[Slot]->SetComponentTickEnabled(false);
		if (Back.Card)
		{
			Back.Card->SetRelativeTransform(Back.CardRest); // 96.3: back into the baked pose's hands
		}
	}
	// Then take the remaining places, nearest first
	for (const int32 Place : Wanted)
	{
		if (CrowdShown.Contains(Place))
		{
			continue;
		}
		const int32 Slot = CrowdShown.IndexOfByKey(INDEX_NONE);
		if (Slot == INDEX_NONE)
		{
			break;
		}
		const FWSpectator& Spectator = Spectators[Place];
		if (!Spectator.Hism)
		{
			continue;
		}
		USkeletalMesh* Mesh = CrowdMeshes[Spectator.Figure];
		// 96.4: a figure baked at rest starts in the rest window, the seam of every loop of its family, so it can
		// start straight in the loop the rider's distance asks for; one baked mid-gesture keeps its loop until the
		// first seam (MoveCrowd)
		const WLCrowd::ELoop Base = static_cast<WLCrowd::ELoop>(Spectator.Loop);
		const WLCrowd::ELoop React = Spectator.Start == WLCrowd::EStart::Rest && Player
			? WLCrowd::ReactLoop(Base, FVector::DotProduct(Spectator.Transform.GetLocation() - *Player, Forward),
				bRaceCourse, CrowdHash(static_cast<uint32>(Place) ^ 0x4EACu))
			: Base;
		UAnimSequence* Loop = CrowdLoops[Spectator.Figure * CrowdLoopCount + LoopIndex(React)];
		USkeletalMeshComponent* Figure = CrowdPool[Slot];
		// Swapping the skinned mesh rebuilds its proxy, so only do it when the figure changes
		if (Figure->GetSkeletalMeshAsset() != Mesh)
		{
			Figure->SetSkeletalMeshAsset(Mesh);
		}
		// Own colours out of the place: the twin keeps the figure's look while the rider passes, and the near
		// crowd shows as many shirt colours as the mass behind it (one per pose mesh would not)
		const uint32 Hue = CrowdHash(static_cast<uint32>(Place));
		// Clamped to CrowdSlots: a mesh with more slots than the pools hold would otherwise write into the
		// next slot's materials
		const int32 Slots = FMath::Min(Mesh->GetMaterials().Num(), CrowdSlots);
		for (int32 i = 0; i < Slots; ++i)
		{
			const FName& SlotName = Mesh->GetMaterials()[i].MaterialSlotName;
			// 87.10: a Sketchfab figure wears its own look, the same material as its baked poses
			if (const TObjectPtr<UMaterialInterface>* Pack = PackMaterials.Find(SlotName))
			{
				Figure->SetMaterial(i, Pack->Get());
				continue;
			}
			UMaterialInstanceDynamic* Material = CrowdSlotMaterials.IsValidIndex(Slot * CrowdSlots + i)
				? CrowdSlotMaterials[Slot * CrowdSlots + i].Get() : nullptr;
			if (Material)
			{
				Material->SetVectorParameterValue(TEXT("BaseColorFactor"), CrowdSlotColor(SlotName, Hue));
				// 46.4 The head shape, on the slot that carries it: a skeletal mesh has no per-instance custom
				// data, so the material takes its fallback value from this parameter instead of the HISM's
				// custom data 3
				if (SlotName == TEXT("Person_Cap"))
				{
					Material->SetScalarParameterValue(TEXT("HeadWear"), Spectator.Head);
				}
				Figure->SetMaterial(i, Material);
			}
		}
		Figure->SetRelativeTransform(Spectator.Transform);
		// Own start offset and speed, so a group does not clap and wave in lockstep. 96.2: the offset is where
		// the loop matches the baked pose (WLCrowd::StartPhase), so the baked pose turns into the animated one
		// without a jump
		Figure->PlayAnimation(Loop, true);
		// 96.2: the listener of a talking pair stands right after its speaker and plays at the speaker's rate, or
		// the two drift into talking at once within a few seconds
		const int32 RatePlace = Spectator.Start == WLCrowd::EStart::Listener ? Place - 1 : Place;
		Figure->SetPlayRate(0.85f + 0.3f * FMath::Frac(RatePlace * 0.618f));
		// 96.4: the phase of the base loop: a chest card that goes up at once starts in Hold's window, which is
		// SignUp's frame 0 as well, not at the raised pose SignUp's own start would pick
		Figure->SetPosition(WLCrowd::StartPhase(Base, Spectator.Start,
			CrowdHash(static_cast<uint32>(Place) ^ 0x5EA7u)) * Loop->GetPlayLength());
		CrowdLoopT[Slot] = Figure->GetPosition();
		CrowdYaw[Slot] = 0.f;
		Figure->SetVisibility(true, true);
		Figure->SetComponentTickEnabled(true);
		// The baked pose steps aside; scale 0 keeps the instance in place for the way back
		FTransform Hidden = Spectator.Transform;
		Hidden.SetScale3D(FVector::ZeroVector);
		Spectator.Hism->UpdateInstanceTransform(Spectator.Instance, Hidden, false, false, true);
		CrowdShown[Slot] = Place;
		// 53.2: a place the pool took within the last five seconds is one the rider may have watched switch —
		// the honest measure of the flicker, while the total also counts the turnover the ride produces
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		const double* Last = CrowdTakenAt.Find(Place);
		if (Last && Now - *Last < 5.0)
		{
			++CrowdRetakes;
		}
		CrowdTakenAt.Add(Place, Now);
		++CrowdSwaps; // one per figure that enters the pool
		// The figure starts where its baked pose stood and slides onto its stretch, so taking a place inside the
		// walking radius is no jump either
		CrowdFadeIn[Slot] = 0.f;
		// 87.10: a walker joins the clock of a group member already walking, so the group keeps its spacing even
		// when the pool takes its members in different matches; the fade-in slides it onto that spot
		CrowdWalkTime[Slot] = 0.f;
		for (int32 Other = 0; Other < CrowdPool.Num() && Spectator.bWalk; ++Other)
		{
			if (Other != Slot && Spectators.IsValidIndex(CrowdShown[Other])
				&& Spectators[CrowdShown[Other]].WalkGroup == Spectator.WalkGroup && Spectator.WalkGroup != INDEX_NONE)
			{
				CrowdWalkTime[Slot] = CrowdWalkTime[Other];
				break;
			}
		}
	}
	// 53.2: count the pool's hand-overs while riding, one line every five seconds, so a ride through a dense
	// row can be compared before and after the hysteresis. The second number is the one that matters: a
	// place taken again within five seconds is a figure that switched and switched back under the rider's eyes
	// 96.4: plus the loop switches at the seam (MoveCrowd), counted rather than logged one by one
	if ((CrowdSwaps > 0 || CrowdSwitches > 0) && GetWorld() && GetWorld()->GetTimeSeconds() - CrowdSwapLogAt >= 5.0)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		UE_LOG(LogTemp, Display, TEXT("WL crowd: %d taken, %d re-taken, %d switched in %.0f s"), CrowdSwaps, CrowdRetakes,
			CrowdSwitches, Now - CrowdSwapLogAt);
		CrowdSwaps = 0;
		CrowdRetakes = 0;
		CrowdSwitches = 0;
		CrowdSwapLogAt = Now;
		// Only places that could still count as a re-take stay; the rest would grow the map all ride long
		for (auto It = CrowdTakenAt.CreateIterator(); It; ++It)
		{
			if (Now - It.Value() >= 5.0)
			{
				It.RemoveCurrent();
			}
		}
	}
}

float AWLRoad::CrowdWalkFade(const FVector& Place, const FVector& Player) const
{
	// The walk shrinks to a point well inside the radius where the pool hands the place back: the baked pose
	// that steps back in stands there, so the swap is a step rather than a jump. CrowdReachCm is the radius
	// averaged over the whole lap; locally the pool edge dips by metres, which is why UpdateCrowd waits for
	// this to reach 0 before it gives a place up
	const float Dist = FVector::Dist2D(Place, Player);
	const float Horizon = FMath::Max(500.f, CrowdReachCm - 150.f);
	const float Band = FMath::Max(150.f, FMath::Min(WalkFadeCm, Horizon * 0.3f));
	return FMath::Clamp((Horizon - Dist) / Band, 0.f, 1.f);
}

void AWLRoad::MoveCrowd(const FVector* Player, const FVector& Forward, float DeltaSeconds)
{
	if (!Player || CrowdShown.IsEmpty())
	{
		return;
	}
	static const FName GripL(TEXT("ik_grip_l")), GripR(TEXT("ik_grip_r"));
	for (int32 Slot = 0; Slot < CrowdPool.Num(); ++Slot)
	{
		const int32 Place = CrowdShown[Slot];
		if (!Spectators.IsValidIndex(Place))
		{
			continue;
		}
		// 96.4: a standing figure (not a walker, not a talking pair) reacts to the rider: at the seam of its loop it
		// switches to the loop ReactLoop asks for, and it turns its body towards the rider
		const FWSpectator& Stand = Spectators[Place];
		USkeletalMeshComponent* StandFigure = CrowdPool[Slot];
		// The cross-street pedestrians stride in place without bWalk; they keep their heading too
		if (!Stand.bWalk && Stand.Loop != LoopIndex(WLCrowd::ELoop::Talk) && Stand.Loop != LoopIndex(WLCrowd::ELoop::Walk))
		{
			if (UAnimSingleNodeInstance* Anim = StandFigure->GetSingleNodeInstance())
			{
				const float T = Anim->GetCurrentTime();
				UAnimSequence* Want = CrowdLoops[Stand.Figure * CrowdLoopCount + LoopIndex(WLCrowd::ReactLoop(
					static_cast<WLCrowd::ELoop>(Stand.Loop), FVector::DotProduct(Stand.Transform.GetLocation() - *Player, Forward),
					bRaceCourse, CrowdHash(static_cast<uint32>(Place) ^ 0x4EACu)))];
				// ponytail: switches only at the seam (the loop wrapped through the rest frame shared by its family), so a
				// reaction can come up to one loop (about 4 s) late; blend two poses in an FAnimInstanceProxy if that shows
				if (T < CrowdLoopT[Slot] && Anim->GetAnimationAsset() != Want)
				{
					const float Rate = Anim->GetPlayRate();
					StandFigure->PlayAnimation(Want, true);
					StandFigure->SetPlayRate(Rate);
					StandFigure->SetPosition(T);
					++CrowdSwitches;
				}
				CrowdLoopT[Slot] = T;
			}
			// The body turns towards the rider, faded to the baked heading at the pool edge; BaseYaw carries
			// FigureYawOffset once, the angle to the rider is taken from the facing without it
			const FVector Place3 = Stand.Transform.GetLocation();
			const float BaseYaw = Stand.Transform.Rotator().Yaw;
			const float Target = WLCrowd::WatchYaw(BaseYaw - FigureYawOffset,
				FMath::RadiansToDegrees(FMath::Atan2(Player->Y - Place3.Y, Player->X - Place3.X)), CrowdWalkFade(Place3, *Player));
			if (FMath::Abs(Target - CrowdYaw[Slot]) > 0.2f)
			{
				CrowdYaw[Slot] = WLCrowd::Approach(CrowdYaw[Slot], Target, DeltaSeconds);
				FTransform Turned = Stand.Transform;
				Turned.SetRotation(FRotator(0.f, BaseYaw + CrowdYaw[Slot], 0.f).Quaternion());
				StandFigure->SetRelativeTransform(Turned);
			}
		}
		// 96.3: a sign holder's card follows its hands. Not in the first tenth of a second after the take: the pool
		// figure still shows the pose of its previous place until its animation has run once, and the card would
		// flick there and back; the baked card stands where the loop starts, so it waits in the right spot
		if (UStaticMeshComponent* Card = Spectators[Place].Card)
		{
			USkeletalMeshComponent* Figure = CrowdPool[Slot];
			CrowdFadeIn[Slot] += DeltaSeconds; // a sign holder does not walk, so the walk's fade-in clock is free
			if (CrowdFadeIn[Slot] > 0.1f && Figure->DoesSocketExist(GripL) && Figure->DoesSocketExist(GripR))
			{
				// ponytail: the socket read can be one frame old (<= 1 cm at pump speed); AddTickPrerequisiteComponent(Figure) if a shot shows lag
				const FVector Facing = GetActorTransform().TransformVectorNoScale(
					FRotator(0.f, Figure->GetRelativeRotation().Yaw - FigureYawOffset, 0.f).Vector());
				const FVector L = Figure->GetSocketLocation(GripL), R = Figure->GetSocketLocation(GripR);
				// The grips' height over the feet (the figure's origin) in figure metres, for the raised card's lift
				const float HandsUp = ((L.Z + R.Z) * 0.5f - Figure->GetComponentLocation().Z) / (100.f * Figure->GetComponentScale().Z);
				Card->SetWorldTransform(WLCrowd::CardPose(L, R, Facing, Card->GetComponentScale(), WLCrowd::CardLift(HandsUp) * 100.f));
			}
		}
		if (!Spectators[Place].bWalk)
		{
			continue;
		}
		const FWSpectator& Spectator = Spectators[Place];
		// A freshly taken place starts at 0 and slides onto its stretch within WalkFadeInS; where the pool edge lies
		// inside the walking radius, the figure would otherwise appear a stride away from its baked pose. Smooth
		// step, so the slide starts and ends without a jolt
		const float Ramp = FMath::Min(1.f, CrowdFadeIn[Slot] + DeltaSeconds / WalkFadeInS);
		CrowdFadeIn[Slot] = Ramp;
		const float Fade = CrowdWalkFade(Spectator.Transform.GetLocation(), *Player) * Ramp * Ramp * (3.f - 2.f * Ramp);
		if (Fade <= 0.f)
		{
			continue;
		}
		// 87.10: the walk starts when the pool takes the place, half way along the stretch, which is where the baked
		// pose stands, and stops short of its end: the figure stands there and talks until the pool hands it back.
		// The lap with its step back (54.2) let whole groups shrink away under the rider's eyes after 3.5 s and
		// grow out of the pavement again; at riding pace a group stays in the walking radius for 5 s and more
		constexpr float StopS = (0.5f - WLCrowd::WalkWrapSweep) * WLCrowd::WalkPeriodS;
		CrowdWalkTime[Slot] = FMath::Min(CrowdWalkTime[Slot] + DeltaSeconds, StopS);
		USkeletalMeshComponent* Figure = CrowdPool[Slot];
		UAnimSingleNodeInstance* Anim = Figure->GetSingleNodeInstance();
		if (CrowdWalkTime[Slot] >= StopS && Anim
			&& Anim->GetAnimationAsset() == CrowdLoops[Spectator.Figure * CrowdLoopCount + LoopIndex(WLCrowd::ELoop::Walk)])
		{
			// Own offset and speed, or the whole group would stop in the same frame. Deliberately not StartPhase:
			// this cuts from a stride, no standing pose, so no start frame would hide the cut
			UAnimSequence* Talk = CrowdLoops[Spectator.Figure * CrowdLoopCount + LoopIndex(WLCrowd::ELoop::Talk)];
			Figure->PlayAnimation(Talk, true);
			Figure->SetPlayRate(0.85f + 0.3f * FMath::Frac(Place * 0.618f));
			Figure->SetPosition(FMath::Frac(Place * 0.37f) * Talk->GetPlayLength());
		}
		const WLCrowd::FWalkPose Pose = WLCrowd::WalkPose(Spectator.WalkDir, UE_PI, CrowdWalkTime[Slot], Fade);
		// At the same radius the body turns back to the baked pose's heading, or the swap would also flip it.
		// BaseYaw is the baked mesh heading and already carries FigureYawOffset, so the target has to carry
		// it exactly once; the blend then only turns by Pose.Yaw - Face.Yaw
		const float BaseYaw = Spectator.Transform.Rotator().Yaw;
		const float Yaw = BaseYaw + FRotator::NormalizeAxis(Pose.Yaw + FigureYawOffset - BaseYaw) * Fade;
		// Pose.Wrap stays 1: the clock never reaches the ends of the lap, where it would scale the figure away.
		// ponytail: a stopped figure glides its 3 m back to the baked spot over the fade band once the rider has
		// passed (behind the default camera); if the side view shows it, hand the baked instance the stop spot
		const FTransform Moved(FRotator(0.f, Yaw, 0.f), Spectator.Transform.GetLocation() + Pose.Offset,
			Spectator.Transform.GetScale3D());
		Figure->SetRelativeTransform(Moved);
	}
}

void AWLRoad::AddRaceBanners()
{
	if (!bRaceCourse)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds(); // 81.3: on the baked surface, as the spectators
	FRandomStream Rng(Seed * 31 + 15);
	// Advertising board: panel on two posts, alternating in three colors, on both sides every 24 m
	TArray<UMaterialInterface*> Boards;
	for (const FLinearColor& Color : { FLinearColor(0.85f, 0.08f, 0.06f), FLinearColor(0.95f, 0.72f, 0.05f), FLinearColor(0.04f, 0.22f, 0.7f) })
	{
		Boards.Add(ColorMaterial(Color, 0.60f));
	}
	UMaterialInterface* Legs = ColorMaterial(FLinearColor(0.25f, 0.25f, 0.27f), 0.7f);
	// One HISM per material: 30 km gives over 2500 boards, individual parts would be too many
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	int32 Banners = 0;
	const float Offset = (RoadWidthM * 0.5f + 3.f) * 100.f;
	for (float D = 0.f; D < Length; D += 2400.f)
	{
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1500.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Spot = P + Right * Side * Offset;
			if (NeedsGuardRail(D, Side) || NearBranch(Spot, RoadWidthM * 50.f + 500.f) || TerrainHeight(FVector2D(Spot)) < P.Z - 60.f)
			{
				continue;
			}
			// 70 cm behind the sidewalk on the terrain, the posts stand in the ground
			const float Ground = LandscapeHeight(FVector2D(Spot), TerrainB);
			const FVector Board = FVector(Spot.X, Spot.Y, Ground + 110.f);
			Parts.FindOrAdd(Boards[Rng.RandRange(0, Boards.Num() - 1)]).Add(FTransform(Rot, Board, FVector(5.f, 0.12f, 0.9f)));
			++Banners;
			KeepOut.Add(FVector(Spot.X, Spot.Y, 300.f)); // no street trees or planters through the board
			for (const float Leg : { -1.f, 1.f })
			{
				const FVector At = FVector(Spot.X, Spot.Y, Ground + 35.f) + Rot.RotateVector(FVector(Leg * 160.f, 0.f, 0.f));
				Parts.FindOrAdd(Legs).Add(FTransform(Rot, At, FVector(0.1f, 0.1f, 0.7f)));
			}
		}
	}
	AddCubeParts(this, RootComponent, CubeMesh, Parts, true);
	UE_LOG(LogTemp, Display, TEXT("WL race banners: %d boards at %.1f km"), Banners, Length / 100000.f);
}

void AWLRoad::AddBirds()
{
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds(); // 81.3: the flock hangs over the baked surface
	FRandomStream Rng(Seed * 31 + 13);
	UMaterialInterface* Feathers = ColorMaterial(BirdColor, 0.8f);
	// 23.5: liveliness changes the number of flocks; a world without birds stays without. 75.3: fixed places
	// take the place of the even spread; a livelier world circles a second flock over the first ones
	const int32 Normal = BirdFractions.IsEmpty() ? BirdFlocks : BirdFractions.Num();
	const int32 Flocks = Normal > 0 ? WLLife::Count(Normal, WLLife::Get()) : 0;
	for (int32 Flock = 0; Flock < Flocks; ++Flock)
	{
		const float D = BirdFractions.IsEmpty() ? (Flock + 0.5f) / Flocks * Length
			: FMath::Frac(BirdFractions[Flock % BirdFractions.Num()]) * Length;
		FVector Center = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * Rng.FRandRange(-8000.f, 8000.f);
		Center.Z = LandscapeHeight(FVector2D(Center), TerrainB) + Rng.FRandRange(3500.f, 6000.f);
		const float Direction = Rng.FRand() < 0.5f ? -1.f : 1.f;
		for (int32 k = 0; k < 7; ++k)
		{
			FBird& Bird = Birds.AddDefaulted_GetRef();
			const float X = Rng.FRandRange(-1500.f, 1500.f);
			const float Y = Rng.FRandRange(-1500.f, 1500.f);
			Bird.Center = Center + FVector(X, Y, Rng.FRandRange(-500.f, 500.f));
			Bird.Radius = Rng.FRandRange(800.f, 2500.f);
			Bird.Speed = Direction * Rng.FRandRange(0.25f, 0.45f);
			Bird.Phase = Rng.FRandRange(0.f, UE_TWO_PI);
			for (UStaticMeshComponent*& Wing : Bird.Wings)
			{
				Wing = AddBox(Bird.Center, FRotator::ZeroRotator, FVector(0.14f, 0.4f, 0.02f), Feathers);
				Wing->SetCastShadow(false);
			}
		}
	}
}

bool AWLRoad::ReadyVehicles()
{
	if (VehicleMeshes.IsEmpty())
	{
		// Loads one set; false when a mesh or an atlas texture of it is missing
		TMap<FName, UTexture2D*> Atlases;
		auto LoadSet = [this, &Atlases](TArrayView<const FVehicleModel> Models)
		{
			VehicleMeshes.Reset();
			Atlases.Reset();
			bool bComplete = true;
			for (const FVehicleModel& Model : Models)
			{
				const FString Path = FString::Printf(TEXT("/Game/Vehicles/vehicle_%s/StaticMeshes/vehicle_%s.vehicle_%s"), Model.Name, Model.Name, Model.Name);
				UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
				VehicleMeshes.Add(Mesh);
				bComplete &= Mesh != nullptr;
				if (!Mesh)
				{
					continue;
				}
				for (const FStaticMaterial& Material : Mesh->GetStaticMaterials())
				{
					const FString Slot = Material.MaterialSlotName.ToString();
					if (Slot.StartsWith(TEXT("Atlas_")) && !Atlases.Contains(Material.MaterialSlotName))
					{
						const FString Texture = Slot.RightChop(6);
						UTexture2D* Atlas = LoadObject<UTexture2D>(nullptr,
							*FString::Printf(TEXT("/Game/Vehicles/Textures/%s.%s"), *Texture, *Texture), nullptr, LOAD_NoWarn | LOAD_Quiet);
						Atlases.Add(Material.MaterialSlotName, Atlas);
						bComplete &= Atlas != nullptr;
					}
				}
			}
			return bComplete;
		};
		const bool bSketchfab = LoadSet(SketchfabModels);
		if (!bSketchfab)
		{
			UE_LOG(LogTemp, Display, TEXT("WL vehicles: Sketchfab cars incomplete (Scripts/make_sketchfab_cars.py, import_assets.py), rgsdev set"));
			LoadSet(VehicleModels);
		}
		for (const FLinearColor& Color : CarColors)
		{
			CarPaints.Add(ColorMaterial(Color, 0.3f));
		}
		for (const FVehicleSlot& Slot : VehicleSlots)
		{
			SlotMaterials.Add(Slot.Name, ColorMaterial(Slot.Color, Slot.Roughness));
		}
		// The atlas parts: white M_Color times the texture, a little glossier than a matte plastic
		for (const TPair<FName, UTexture2D*>& Atlas : Atlases)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Atlas.Value);
			Material->SetScalarParameterValue(TEXT("RoughnessFactor"), 0.5f);
			SlotMaterials.Add(Atlas.Key, Material);
		}
		for (const FVehicleModel& Model : bSketchfab ? TArrayView<const FVehicleModel>(SketchfabModels) : TArrayView<const FVehicleModel>(VehicleModels))
		{
			ModelPaints.Add(Model.Paint.A > 0.f ? ColorMaterial(Model.Paint, 0.3f) : nullptr);
		}
		UE_LOG(LogTemp, Display, TEXT("WL vehicles: %s set, %d atlas textures"), bSketchfab ? TEXT("Sketchfab") : TEXT("rgsdev"), Atlases.Num());
	}
	if (VehicleMeshes.Contains(nullptr))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL vehicles missing: run Scripts/fetch_assets.py, Scripts/make_car_models.py (Blender) and Scripts/import_assets.py"));
		return false;
	}
	return true;
}

UMaterialInterface* AWLRoad::RandomPaint(FRandomStream& Rng)
{
	// Two thirds of the parked and moving cars in a neutral paint, the rest in a bright one
	if (Rng.FRand() < 2.f / 3.f)
	{
		return CarPaints[Rng.RandRange(0, NeutralPaints - 1)];
	}
	return CarPaints[Rng.RandRange(NeutralPaints, CarPaints.Num() - 1)];
}

void AWLRoad::DressVehicle(UStaticMeshComponent* Body, int32 Model, UMaterialInterface* Paint)
{
	Body->SetStaticMesh(VehicleMeshes[Model]);
	for (const FName& Slot : Body->GetMaterialSlotNames())
	{
		UMaterialInterface* Material = Slot == TEXT("Paint") ? (ModelPaints[Model] ? ModelPaints[Model].Get() : Paint) : SlotMaterials.FindRef(Slot).Get();
		if (Material)
		{
			Body->SetMaterialByName(Slot, Material);
		}
	}
}

UStaticMeshComponent* AWLRoad::AddVehicle(int32 Model, UMaterialInterface* Paint)
{
	UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	DressVehicle(Body, Model, Paint);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCullDistance(25000.f);
	Body->SetupAttachment(RootComponent);
	Body->RegisterComponent();
	return Body;
}

void AWLRoad::AddCrossTraffic()
{
	// ponytail: vehicles appear at the end of the cross street (60 m) and vanish there; traffic lights don't switch along.
	// 23.6: four per direction, evenly spread over the 120 m cycle with some play, so a lane starts without
	// overlap; from then on each one keeps its distance to the one ahead (WLTraffic::Advance in Tick)
	FRandomStream Rng(Seed * 31 + 14);
	const int32 PerLane = WLLife::Count(4, WLLife::Get());
	const float Spacing = 2.f * CarRangeCm / PerLane;
	if (CrossStreets <= 0 || !ReadyVehicles())
	{
		return;
	}
	float Longest = 0.f;
	for (const UStaticMesh* Mesh : VehicleMeshes)
	{
		Longest = FMath::Max(Longest, Mesh->GetBounds().BoxExtent.X * 2.f);
	}
	const float Play = FMath::Max(0.f, Spacing - Longest - WLTraffic::GapCm);
	for (int32 i = 0; i < CrossStreets; ++i)
	{
		for (const float Dir : { -1.f, 1.f })
		{
			const int32 First = Cars.Num();
			for (int32 k = 0; k < PerLane; ++k)
			{
				FCar& Car = Cars.AddDefaulted_GetRef();
				Car.Crossing = i;
				Car.Dir = Dir;
				Car.S = -CarRangeCm + k * Spacing + Rng.FRandRange(0.f, Play);
				// Ascending S: the next one drives ahead, the last one follows the first round the cycle
				Car.Ahead = First + (k + 1) % PerLane;
				// Mostly cars of eight models, every fifth a delivery van, every tenth a bus; draw the random
				// numbers one by one, the evaluation order inside an expression is open
				const float Roll = Rng.FRand();
				const int32 AnyCar = Rng.RandRange(0, CarModels - 1);
				const int32 Model = Roll < 0.1f ? BusModel : Roll < 0.3f ? VanModel : AnyCar;
				Car.Body = AddVehicle(Model, RandomPaint(Rng));
				Car.LengthCm = VehicleMeshes[Model]->GetBounds().BoxExtent.X * 2.f;
			}
		}
	}
}

void AWLRoad::AddParkedCars()
{
	// Parked cars at the road edge of the city. ponytail: no collision, the rider can pass through them;
	// in a parking bay at the curb they would otherwise be in the way. Not on narrow roads (board game, 9 m):
	// there the pacers ride at 2.5 m and would graze the parked cars.
	if (!bSidewalks || RoadWidthM < 12.f)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	FRandomStream Rng(Seed * 31 + 16);
	const int32 Life = WLLife::Get();
	if (!ReadyVehicles())
	{
		return;
	}
	// One HISM per model and paint, not per car: 30 km give several thousand parked vehicles
	// ponytail: that is 79 components in the city and up to ~630 mesh-section draws; measured 14.4 fps
	// (render 69.6 ms) at 1920x1080 detail 4, in the same range as Neon 14.2 (70.3) and Alps 12.8 (78.5).
	// One HISM per model reading per-instance paint data if draw calls ever become the limit.
	TMap<TPair<int32, UMaterialInterface*>, TArray<FTransform>> Spots;
	int32 Parked = 0;
	// 23.6: a spot every 11 m (a van is 5.0 m), 65 % of them taken on normal; 23.5 scales that with the liveliness
	for (float D = 0.f; D < Length; D += 1100.f)
	{
		if (Rng.FRand() < 1.f - FMath::Min(0.65f * WLLife::Factor(Life), 0.95f) || IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1500.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Along = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			// At the curb, tires still on the asphalt (road width 14 m, two lanes stay free)
			const FVector Spot = P + Right * Side * (RoadWidthM * 0.5f - 1.2f) * 100.f;
			if (TerrainHeight(FVector2D(Spot)) < P.Z - 60.f || NeedsGuardRail(D, Side) || IsInCrossing(Spot, 300.f)
				|| NearBranch(Spot, RoadWidthM * 50.f + 500.f))
			{
				continue;
			}
			// On the right you park in the direction of travel, on the left facing it
			const FRotator Park(0.f, Along.Yaw + (Side < 0.f ? 180.f : 0.f), 0.f);
			UMaterialInterface* Paint = RandomPaint(Rng);
			const int32 AnyCar = Rng.RandRange(0, CarModels - 1);
			const int32 Model = Rng.FRand() < 0.2f ? VanModel : AnyCar;
			// Own paint (taxi) or none (police): one HISM for the model, not one per drawn paint
			const bool bOwnPaint = ModelPaints[Model] || VehicleMeshes[Model]->GetMaterialIndex(TEXT("Paint")) == INDEX_NONE;
			Spots.FindOrAdd({ Model, bOwnPaint ? nullptr : Paint }).Add(FTransform(Park, Spot));
			++Parked;
		}
	}
	for (const TPair<TPair<int32, UMaterialInterface*>, TArray<FTransform>>& Pair : Spots)
	{
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		DressVehicle(Comp, Pair.Key.Key, Pair.Key.Value);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCullDistances(20000.f, 25000.f);
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		for (const FTransform& Part : Pair.Value)
		{
			Comp->AddInstance(Part);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL parked cars: %d"), Parked);
}

// 23.7 Animals on fixed paths beside and across the road (WLAnimals.h)
void AWLRoad::AddAnimals()
{
	if (AnimalSet <= 0)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	auto Height = [&](float D) { return Spline->GetLocationAtDistanceAlongSpline(FMath::Fmod(D + Length, Length), ESplineCoordinateSpace::Local).Z; };
	const FBox2D TerrainB = LandscapeBounds(); // 81.3: the path walks on the baked surface
	FRandomStream Rng(Seed * 31 + 15);
	const int32 Life = WLLife::Get();
	TArray<UMaterialInterface*> Coats;
	for (const FLinearColor& Color : AnimalColors)
	{
		Coats.Add(ColorMaterial(Color, 0.85f));
	}
	// One path per spot, the kinds shuffled along the lap: jungle monkey troops, macaw pairs, snakes and the odd
	// monkey crossing; desert caravans and lizards
	enum ESpot : int32 { Troop, Macaws, Caravan, MonkeyCross, SnakeCross, LizardCross };
	TArray<ESpot> Spots;
	auto Plan = [&](ESpot Spot, int32 Normal)
	{
		for (int32 k = WLLife::Count(Normal, Life); k > 0; --k)
		{
			Spots.Add(Spot);
		}
	};
	if (AnimalSet == 1)
	{
		Plan(Troop, 8);
		Plan(Macaws, 6);
		Plan(MonkeyCross, 3);
		Plan(SnakeCross, 5);
	}
	else
	{
		Plan(Caravan, 4);
		Plan(LizardCross, 10);
	}
	for (int32 i = Spots.Num() - 1; i > 0; --i)
	{
		Spots.Swap(i, Rng.RandRange(0, i));
	}
	const float Half = RoadWidthM * 50.f;
	int32 Paths = 0;
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		const ESpot Spot = Spots[i];
		const bool bCross = Spot >= MonkeyCross;
		const float Side = Rng.FRand() < 0.5f ? -1.f : 1.f;
		// Path center off the road center (cm) and its half axes along and across the road; crossers and macaws
		// are centered on the road
		const float Out = Spot == Troop ? Half + 300.f : Spot == Caravan ? Half + 800.f + WLAnimals::CamelSideCm : 0.f;
		const float Along = Spot == Troop ? 300.f : Spot == Macaws ? 1200.f : Spot == Caravan ? WLAnimals::CamelAlongCm : 0.f;
		const float Across = Spot == Troop ? 150.f : Spot == Macaws ? Half + 200.f : Spot == Caravan ? WLAnimals::CamelSideCm : Half + 300.f;
		const float Reach = FMath::Max(Along, Across);
		// The even spot or up to nine 40 m further on, until the path is clear of the start, gates, bridges, tunnels,
		// the river, a drop beside the road, other legs of the lap, side paths and whatever keeps the decor out.
		// Snakes and lizards pass under a guard rail's beam, a monkey would stand in it.
		float D = -1.f;
		FVector P, Right, Forward, Center;
		for (int32 Try = 0; Try < 10 && D < 0.f; ++Try)
		{
			const float At = FMath::Fmod((i + 0.5f) / Spots.Num() * Length + Try * 4000.f, Length);
			P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
			Right = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			Forward = FVector(Right.Y, -Right.X, 0.f);
			Center = P + Right * Side * Out;
			bool bClear = FMath::Min(At, Length - At) > Reach + 2000.f && !NearGate(At, Reach + 300.f)
				&& !IsInBridge(At, Reach + 200.f) && !IsInTunnel(At - Reach) && !IsInTunnel(At) && !IsInTunnel(At + Reach)
				&& !IsAtCrossStreet(At, Reach + 300.f) && !IsInCrossing(Center, Reach) && !NearBranch(Center, Half + Reach + 500.f)
				&& !KeepOut.ContainsByPredicate([&](const FVector& K) { return FVector2D::Distance(FVector2D(Center), FVector2D(K)) < K.Z + Reach; });
			// Eight points along the path: none may lie closer to another leg of the lap than to this road
			for (int32 k = 0; k < 8 && bClear; ++k)
			{
				const FVector2D Local = bCross ? FVector2D(0.f, (k / 7.f * 2.f - 1.f) * Across) : WLAnimals::Loop(k / 8.f, Along, Across);
				const FVector Point = Center + Forward * Local.X + Right * Local.Y;
				bClear = FindNearest(FVector2D(Point)).Distance > FMath::Abs(Side * Out + Local.Y) - 10.f;
			}
			// Walkers next to the road need level ground on their side, crossers on both; macaws fly over all of it
			for (const float S : { -1.f, 1.f })
			{
				if (Spot != Macaws && Spot != Caravan && (bCross || S == Side))
				{
					const FVector Edge = P + Right * S * (Half + 300.f);
					bClear = bClear && !(S > 0.f && IsInRiver(At, Half + 300.f, 300.f))
						// rails are laid in 10 m steps, so look one step to either side as well
						&& !(Spot == MonkeyCross && (NeedsGuardRail(At - 1000.f, S) || NeedsGuardRail(At, S) || NeedsGuardRail(At + 1000.f, S)))
						&& TerrainHeight(FVector2D(Edge)) > P.Z - 75.f;
				}
			}
			if (bClear)
			{
				D = At;
			}
		}
		if (D < 0.f)
		{
			continue;
		}
		++Paths;
		KeepOut.Add(FVector(Center.X, Center.Y, Reach + 100.f));
		UE_LOG(LogTemp, Verbose, TEXT("WL animal path %d at %.2f km, side %+.0f"), int32(Spot), D / 100000.f, Side);
		// Ground under the path: the asphalt, the 2 m verge 8 cm below it (or the terrain where that is higher), then
		// the terrain; camels walk on the dunes even where the road runs on a bank
		auto Ground = [&](const FVector2D& Local)
		{
			const float Terrain = LandscapeHeight(FVector2D(Center + Forward * Local.X + Right * Local.Y), TerrainB);
			const float Road = Height(D + Local.X);
			const float Lateral = FMath::Abs(Local.Y + Side * Out);
			return Spot == Caravan || Lateral >= Half + 200.f ? Terrain : Lateral < Half ? Road : FMath::Max(Terrain, Road - 8.f);
		};
		TArray<float> Heights;
		for (int32 k = 0; k < WLAnimals::GroundSamples; ++k)
		{
			Heights.Add(bCross ? Ground(FVector2D(0.f, (2.f * k / (WLAnimals::GroundSamples - 1) - 1.f) * Across))
				: Ground(WLAnimals::Loop(float(k) / WLAnimals::GroundSamples, Along, Across)));
		}
		// Members and pace: three monkeys a third of the loop apart at 1 m/s, two macaws close together at 7 m/s,
		// three to five camels at 1.2 m/s; crossers alone, monkeys 1.5 m/s, snakes 0.5 m/s, lizards 2.5 m/s
		const EAnimal Kind = Spot == Troop || Spot == MonkeyCross ? MonkeyKind : Spot == Macaws ? ParrotKind
			: Spot == Caravan ? CamelKind : Spot == SnakeCross ? SnakeKind : LizardKind;
		const int32 Members = Spot == Troop ? 3 : Spot == Macaws ? 2 : Spot == Caravan ? Rng.RandRange(3, 5) : 1;
		const float Pace = Spot == Troop ? 100.f : Spot == Macaws ? 700.f : Spot == Caravan ? 120.f
			: Spot == MonkeyCross ? 150.f : Spot == SnakeCross ? 50.f : 250.f;
		const float PathCm = bCross ? 2.f * Across : UE_TWO_PI * FMath::Sqrt((Along * Along + Across * Across) * 0.5f);
		const float Direction = Rng.FRand() < 0.5f ? -1.f : 1.f;
		const float Start = Rng.FRand();
		const float Gap = Spot == Troop ? 1.f / 3.f : Spot == Macaws ? 0.08f : WLAnimals::CamelGapU;
		const float Lift = Spot == Macaws ? Rng.FRandRange(700.f, 1000.f) : 0.f;
		for (int32 k = 0; k < Members; ++k)
		{
			FAnimal& Animal = Animals.AddDefaulted_GetRef();
			Animal.Kind = Kind;
			Animal.bCross = bCross;
			Animal.Center = Center;
			Animal.Forward = Forward;
			Animal.Right = Right;
			Animal.Along = Along;
			Animal.Across = Across;
			Animal.Lift = Lift;
			Animal.PathCm = PathCm;
			Animal.Speed = Pace / PathCm * (bCross ? 1.f : Direction);
			// Followers trail the leader along the loop
			Animal.U = bCross ? Start : Start - k * Gap * Direction;
			Animal.Dir = Direction;
			// The asphalt plus half the longest body (snake 0.8 m) on the crossing line, as a share of the path
			const float Band = (Half + 80.f) / (2.f * Across);
			Animal.RoadLo = 0.5f - Band;
			Animal.RoadHi = 0.5f + Band;
			Animal.Ground = Heights;
			for (const FAnimalPart& Part : AnimalParts[Kind])
			{
				Animal.Parts.Add(AddBox(Center, FRotator::ZeroRotator, Part.Size, Coats[Part.Color]));
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL animals: %d on %d paths"), Animals.Num(), Paths);
}

// Neon world: glowing arches over the road and vertical signs at the roadside, all built from instanced boxes.
// One HISM per colour, like the race banners: at 18 km there are several hundred signs.
void AWLRoad::AddNeon()
{
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds(); // 81.3: the signs stand on the baked surface
	UMaterialInterface* Neon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Neon"));
	TArray<UMaterialInterface*> Paints;
	for (const FLinearColor& Color : { FLinearColor(1.f, 0.08f, 0.65f), FLinearColor(0.05f, 0.85f, 1.f),
		FLinearColor(1.f, 0.75f, 0.05f), FLinearColor(0.55f, 0.1f, 1.f) })
	{
		if (Neon)
		{
			UMaterialInstanceDynamic* Glow = UMaterialInstanceDynamic::Create(Neon, this);
			Glow->SetVectorParameterValue(TEXT("Tint"), Color);
			Paints.Add(Glow);
		}
		else
		{
			Paints.Add(ColorMaterial(Color, 0.4f));
		}
	}
	// One HISM per material: the instances cannot carry their own colour
	UMaterialInterface* Dark = ColorMaterial(FLinearColor(0.06f, 0.06f, 0.08f), 0.5f);
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	const float HalfRoad = (RoadWidthM * 0.5f + 1.2f) * 100.f;
	// Start, segment and power-up gates stand at the same height: an arch right there would cut through them
	TArray<float> Gates { 0.f };
	for (const FWLSegmentDef& Segment : Segments)
	{
		if (Segment.Kind != EWLSegmentKind::Lap)
		{
			Gates.Add(Segment.StartFraction * Length);
			Gates.Add(Segment.EndFraction * Length);
		}
	}
	for (const float Fraction : WLPowerUp::GateFractions())
	{
		Gates.Add(Fraction * Length);
	}
	auto AtGate = [&](float D)
	{
		for (const float Mark : Gates)
		{
			const float Delta = FMath::Abs(D - Mark);
			if (FMath::Min(Delta, Length - Delta) < 400.f)
			{
				return true;
			}
		}
		return false;
	};
	int32 Arches = 0, Signs = 0;
	for (float D = 0.f; D < Length; D += 9000.f)
	{
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1500.f) || AtGate(D))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		UMaterialInterface* Paint = Paints[Arches % Paints.Num()];
		for (const float Side : { -1.f, 1.f })
		{
			Parts.FindOrAdd(Dark).Add(FTransform(Rot, P + Right * Side * HalfRoad + FVector(0.f, 0.f, 325.f), FVector(0.4f, 0.4f, 6.5f)));
		}
		Parts.FindOrAdd(Paint).Add(FTransform(Rot, P + FVector(0.f, 0.f, 650.f), FVector(0.5f, RoadWidthM + 3.f, 0.5f)));
		++Arches;
	}
	// 23.2: a glowing dashed line along both road edges, so the neon reads at eye level as well and not
	// only from the arches above. Each pair of strips takes the next colour, cycling through the four paints.
	int32 Strips = 0;
	for (float D = 250.f; D < Length; D += 500.f)
	{
		if (IsInBridge(D, 300.f) || IsInTunnel(D) || IsAtCrossStreet(D, 600.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		UMaterialInterface* Paint = Paints[Strips % Paints.Num()];
		for (const float Side : { -1.f, 1.f })
		{
			// 5 m long and 25 cm wide on the asphalt, 6 cm up so the ribbon's sag in valleys cannot cover it
			Parts.FindOrAdd(Paint).Add(FTransform(Rot, P + Right * Side * (RoadWidthM * 50.f - 40.f) + FVector(0.f, 0.f, 6.f),
				FVector(5.f, 0.25f, 0.04f)));
		}
		++Strips;
	}
	for (float D = 1500.f; D < Length; D += 4500.f)
	{
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1200.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Spot = P + Right * Side * (HalfRoad + 250.f);
			if (NeedsGuardRail(D, Side) || NearBranch(Spot, RoadWidthM * 50.f + 500.f))
			{
				continue;
			}
			// Sign stands on two thin posts; the glowing panel faces the road
			const float Ground = LandscapeHeight(FVector2D(Spot), TerrainB);
			UMaterialInterface* Paint = Paints[Signs % Paints.Num()];
			Parts.FindOrAdd(Paint).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, Ground + 420.f), FVector(7.f, 0.2f, 2.6f)));
			for (const float End : { -1.f, 1.f })
			{
				Parts.FindOrAdd(Dark).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, Ground + 150.f) + Rot.RotateVector(FVector(End * 260.f, 0.f, 0.f)),
					FVector(0.18f, 0.18f, 3.f)));
			}
			KeepOut.Add(FVector(Spot.X, Spot.Y, 400.f));
			++Signs;
		}
	}
	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	UE_LOG(LogTemp, Display, TEXT("WL neon: %d arches, %d signs, %d edge strips"), Arches, Signs, Strips);
}

// Wattlands advertising: the same texture on every board, one HISM for the panels and one for the legs.
// Boards stand every 320 m on both sides, angled 25 degrees towards the road so they read on approach.
void AWLRoad::AddAds()
{
	UMaterialInterface* Ad = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Ad.M_Ad"));
	if (!Ad)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL ads: M_Ad missing, no boards built"));
		return;
	}
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds(); // 81.3: the legs stand on the baked surface
	UMaterialInterface* Legs = ColorMaterial(FLinearColor(0.18f, 0.18f, 0.2f), 0.7f);
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	int32 Boards = 0;
	// 60.2: on an out and back course the boards stop at the summit; the way back would stand them again, mirrored
	for (float D = 15000.f; D < GeometryEndCm(Length) - 500.f; D += 32000.f)
	{
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 2000.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Spot = P + Right * Side * (RoadWidthM * 0.5f + 6.f) * 100.f;
			if (NeedsGuardRail(D, Side) || NearBranch(Spot, RoadWidthM * 50.f + 500.f) || TerrainHeight(FVector2D(Spot)) < P.Z - 75.f)
			{
				continue;
			}
			const float Ground = LandscapeHeight(FVector2D(Spot), TerrainB);
			FRotator BoardRot = Rot;
			BoardRot.Yaw -= Side * 25.f;
			Parts.FindOrAdd(Ad).Add(FTransform(BoardRot, FVector(Spot.X, Spot.Y, Ground + 400.f), FVector(5.f, 0.15f, 2.5f)));
			for (const float End : { -1.f, 1.f })
			{
				Parts.FindOrAdd(Legs).Add(FTransform(BoardRot, FVector(Spot.X, Spot.Y, Ground + 150.f) + BoardRot.RotateVector(FVector(End * 180.f, 0.f, 0.f)),
					FVector(0.12f, 0.12f, 3.f)));
			}
			KeepOut.Add(FVector(Spot.X, Spot.Y, 300.f));
			++Boards;
		}
	}
	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	UE_LOG(LogTemp, Display, TEXT("WL ads: %d boards"), Boards);
}

// 23.8 Roadside signs: a kilometre stone every kilometre on the right, a direction sign before every junction and
// place-name boards along the lap. The stones follow the real kilometres and stand in every liveliness; the boards
// follow the level like the rest of the decor.
void AWLRoad::AddSigns()
{
	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds(); // 81.3: the signs stand on the baked surface
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.93f, 0.92f, 0.88f), 0.75f);
	UMaterialInterface* Green = ColorMaterial(FLinearColor(0.04f, 0.28f, 0.13f), 0.7f);
	UMaterialInterface* StoneMat = ColorMaterial(FLinearColor(0.28f, 0.28f, 0.3f), 0.55f);
	// 71.3: the black of the curve arrows and the post bands, the orange of the snow poles
	UMaterialInterface* Black = ColorMaterial(FLinearColor(0.04f, 0.04f, 0.04f), 0.9f);
	UMaterialInterface* Orange = ColorMaterial(FLinearColor(0.86f, 0.34f, 0.04f), 0.6f);
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	int32 Stones = 0, Junctions = 0, Boards = 0;
	// Roadside ground: the shoulder (8 cm below the asphalt) or the sidewalk slabs (11 cm above), whichever is
	// higher than the terrain there — same rule as the spectators
	auto Ground = [&](const FVector& At, float RoadZ)
	{
		return FMath::Max(LandscapeHeight(FVector2D(At), TerrainB), RoadZ + (bSidewalks ? 11.f : -8.f));
	};
	// Something already stands there (spectators, ad boards, animals): the sign goes somewhere else.
	// The Z of a keep-out entry is its radius, as the scatter reads it
	auto Taken = [&](const FVector& At)
	{
		for (const FVector& Other : KeepOut)
		{
			if (FVector2D::DistSquared(FVector2D(Other), FVector2D(At)) < FMath::Square(FMath::Max(200.f, Other.Z)))
			{
				return true;
			}
		}
		return false;
	};
	// Every written sign of the road: one text render in front of its board, culled with it so no bare board is left
	auto SignText = [&](const FString& What, float Size, const FVector& Where, const FRotator& Facing, const FColor& Tint)
	{
		UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
		Text->SetText(FText::FromString(What));
		Text->SetTextRenderColor(Tint);
		Text->SetWorldSize(Size);
		// Same distance as the boards' HISM, so no board stands there with its lettering culled away
		Text->SetCullDistance(20000.f);
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextCenter);
		Text->SetupAttachment(RootComponent);
		Text->RegisterComponent();
		Text->SetWorldLocationAndRotation(Where, Facing);
	};

	// 60.2: the kilometre stones stop at the summit like the rest of the road's own geometry
	for (float D = 100000.f; D < GeometryEndCm(Length) - 50000.f; D += 100000.f)
	{
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1500.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Spot = P + Right * (RoadWidthM * 0.5f + 1.3f) * 100.f;
		if (NeedsGuardRail(D, 1.f) || NearBranch(Spot, RoadWidthM * 50.f + 400.f) || TerrainHeight(FVector2D(Spot)) < P.Z - 75.f
			|| Taken(Spot))
		{
			continue;
		}
		// White stone with a green cap, 80 cm above the ground; on the slabs of a sidewalk it stands on them
		const float GroundZ = Ground(Spot, P.Z);
		Parts.FindOrAdd(White).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 40.f), FVector(0.24f, 0.16f, 0.8f)));
		Parts.FindOrAdd(Green).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 86.f), FVector(0.26f, 0.18f, 0.12f)));
		KeepOut.Add(FVector(Spot.X, Spot.Y, 150.f));
		++Stones;
	}

	// Direction signs: 15 m before each junction on the side the side path leaves to, arrow pointing that way
	for (int32 Branch = 0; Branch < BranchSplines.Num(); ++Branch)
	{
		const USplineComponent* Path = BranchSplines[Branch].Get();
		if (!Path || !BranchNodeIndices.IsValidIndex(Branch))
		{
			continue;
		}
		// The branch fractions index the spline points of the lap, not its arc length: ask the spline for the distance
		const float D = FMath::Clamp(Spline->GetDistanceAlongSplineAtSplinePoint(BranchNodeIndices[Branch].X) - 1500.f, 500.f, Length - 500.f);
		if (IsInBridge(D) || IsInTunnel(D))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		// Which side the path leaves to: where it runs shortly after the junction, seen from the road
		const FVector Leave = Path->GetLocationAtDistanceAlongSpline(Path->GetSplineLength() * 0.15f, ESplineCoordinateSpace::Local)
			- Path->GetLocationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::Local);
		const float Side = FVector::DotProduct(Leave, Right) < 0.f ? -1.f : 1.f;
		// 1.3 m like the stones: in the inner half of the pavement, clear of the pedestrians walking at 1.95 m
		// (46.3) — at 1.6 m their shoulders would swing into the post. No keep-out test: the walkers' circles
		// reach this far out and would take five of the six signs of the circuit with them
		const FVector Spot = P + Right * Side * (RoadWidthM * 0.5f + 1.3f) * 100.f;
		if (NeedsGuardRail(D, Side) || TerrainHeight(FVector2D(Spot)) < P.Z - 75.f)
		{
			continue;
		}
		const float GroundZ = Ground(Spot, P.Z);
		// Post, panel facing the traffic (thin along the road), white arrow towards the side path. The post ends
		// at the lower edge of the panel, otherwise it would stand out of the 10 cm thin panel
		Parts.FindOrAdd(StoneMat).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 107.5f), FVector(0.12f, 0.12f, 2.15f)));
		const FVector Panel(Spot.X, Spot.Y, GroundZ + 235.f);
		Parts.FindOrAdd(Green).Add(FTransform(Rot, Panel, FVector(0.1f, 1.5f, 0.4f)));
		Parts.FindOrAdd(White).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(-8.f, Side * 22.f, 0.f)), FVector(0.06f, 0.7f, 0.12f)));
		// Head: the same box turned 45 degrees about the panel normal, a diamond in the panel plane
		Parts.FindOrAdd(White).Add(FTransform(FRotator(Rot.Pitch, Rot.Yaw, Rot.Roll + 45.f),
			Panel + Rot.RotateVector(FVector(-8.f, Side * 62.f, 0.f)), FVector(0.06f, 0.26f, 0.26f)));
		KeepOut.Add(FVector(Spot.X, Spot.Y, 160.f));
		++Junctions;
	}

	// Place-name boards on the left: white board with a green frame on two posts, the world name written on it
	FString World = GetWorld() ? GetWorld()->GetMapName() : FString();
	if (GetWorld())
	{
		World.RemoveFromStart(GetWorld()->StreamingLevelsPrefix);
	}
	World = WLWorldName(World);
	const int32 PlaceBoards = WLLife::Count(2, WLLife::Get());
	// Several spots per board, so a board skipped at a guard rail or a junction still finds a place further on
	for (int32 Try = 0; Try < PlaceBoards * 3 && Boards < PlaceBoards; ++Try)
	{
		// 60.2: spread over the road that exists; on an out and back course that is the way up only
		const float D = (0.3f + 0.6f * (Try + 0.5f) / (PlaceBoards * 3)) * GeometryEndCm(Length);
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1500.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Spot = P - Right * (RoadWidthM * 0.5f + 2.6f) * 100.f;
		if (NeedsGuardRail(D, -1.f) || NearBranch(Spot, RoadWidthM * 50.f + 600.f) || TerrainHeight(FVector2D(Spot)) < P.Z - 100.f
			|| Taken(Spot))
		{
			continue;
		}
		// 2.6 m beside the asphalt: beyond the shoulder and the sidewalk slabs, so the plain terrain carries them
		const float GroundZ = LandscapeHeight(FVector2D(Spot), TerrainB);
		const FVector Board(Spot.X, Spot.Y, GroundZ + 250.f);
		const FVector TowardRoad = Right; // the board stands left of the road, so the road lies to its right
		for (const float End : { -1.f, 1.f })
		{
			// Up to the lower edge of the board: a post through the 10 cm thin board would stand out of it
			Parts.FindOrAdd(StoneMat).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 100.f) + Rot.RotateVector(FVector(End * 140.f, 0.f, 0.f)),
				FVector(0.14f, 0.14f, 2.f)));
		}
		Parts.FindOrAdd(Green).Add(FTransform(Rot, Board - TowardRoad * 8.f, FVector(3.8f, 0.1f, 1.16f)));
		Parts.FindOrAdd(White).Add(FTransform(Rot, Board, FVector(3.6f, 0.1f, 1.f)));
		// Text in front of the board, facing the road; UTextRenderComponent draws towards its +X
		SignText(World, 58.f, Board + TowardRoad * 9.f, FRotator(0.f, Rot.Yaw + 90.f, 0.f), FColor(10, 55, 25));
		KeepOut.Add(FVector(Spot.X, Spot.Y, 250.f));
		++Boards;
	}

	// 71.3 Sella: the roadside of a pass. Delineator posts along the edge, snow poles where the road runs high,
	// and at every switchback of the route a numbered sign with two curve arrows in front of it. The signs stand
	// on the outside of the bend, where the traffic swings past them
	int32 Hairpins = 0, Arrows = 0, Posts = 0, Poles = 0;
	if (bPassFurniture)
	{
		const float End = GeometryEndCm(Length);
		if (HairpinSigns.IsEmpty())
		{
			// Without the route's switchbacks there is nothing to number; the posts and poles still stand
			UE_LOG(LogTemp, Warning, TEXT("WL pass furniture: no hairpins given, no hairpin signs"));
		}
		for (const FWLHairpin& Hairpin : HairpinSigns)
		{
			// The route's point, not its kilometre: the spline's length and the track's differ by up to 0.15 km over
			// the lap, so a kilometre would land at another bend. The actor stands at the origin, so local and world agree
			const float Apex = Spline->GetDistanceAlongSplineAtSplineInputKey(
				Spline->FindInputKeyClosestToWorldLocation(Hairpin.At));
			// 15 m before the apex: there the panel faces the traffic head-on instead of side-on
			const float D = FMath::Clamp(Apex - 1500.f, 500.f, End - 500.f);
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const float Out = WLHairpinOutside(Hairpin.Side);
			// 1.4 m beside the asphalt: clear of the lane, inside the stone wall line at 2 m
			const FVector Spot = P + Right * Out * (RoadWidthM * 0.5f + 1.4f) * 100.f;
			const float GroundZ = Ground(Spot, P.Z);
			const FVector Panel(Spot.X, Spot.Y, GroundZ + 215.f);
			// Post up to the lower edge of the panel (187 cm), a white board in a green frame, the number in front of it
			Parts.FindOrAdd(StoneMat).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 93.5f), FVector(0.1f, 0.1f, 1.87f)));
			Parts.FindOrAdd(Green).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(6.f, 0.f, 0.f)), FVector(0.1f, 1.f, 0.66f)));
			Parts.FindOrAdd(White).Add(FTransform(Rot, Panel, FVector(0.1f, 0.9f, 0.56f)));
			// The number goes with the panel, so a board skipped at the cull distance leaves no number behind
			SignText(FString::FromInt(Hairpin.Number), 40.f, Panel - Rot.RotateVector(FVector(9.f, 0.f, 0.f)),
				FRotator(0.f, Rot.Yaw + 180.f, 0.f), FColor(10, 55, 25));
			KeepOut.Add(FVector(Spot.X, Spot.Y, 200.f));
			++Hairpins;

			// Two curve arrows around the apex: a black board with two white bars leaning the way the road turns
			for (const float At : { Apex - 1000.f, Apex + 1000.f })
			{
				const float ArrowAt = FMath::Clamp(At, 500.f, End - 500.f);
				const FVector Q = Spline->GetLocationAtDistanceAlongSpline(ArrowAt, ESplineCoordinateSpace::Local);
				const FVector QRight = Spline->GetRightVectorAtDistanceAlongSpline(ArrowAt, ESplineCoordinateSpace::Local).GetSafeNormal2D();
				const FRotator QRot = Spline->GetRotationAtDistanceAlongSpline(ArrowAt, ESplineCoordinateSpace::Local);
				// 1.3 m: the 70 cm board then ends at 1.65 m, clear of the stone wall's inner face at 1.775 m
				const FVector BoardSpot = Q + QRight * Out * (RoadWidthM * 0.5f + 1.3f) * 100.f;
				// Lower edge at 95 cm: 20 cm above the guide rail's top edge at 75 cm, so the board never sits on the rail
				const float BoardZ = Ground(BoardSpot, Q.Z);
				const FVector Board(BoardSpot.X, BoardSpot.Y, BoardZ + 130.f);
				// Post up to the lower edge of the board, as under the numbered sign
				Parts.FindOrAdd(StoneMat).Add(FTransform(QRot, FVector(BoardSpot.X, BoardSpot.Y, BoardZ + 47.5f),
					FVector(0.07f, 0.07f, 0.95f)));
				Parts.FindOrAdd(Black).Add(FTransform(QRot, Board, FVector(0.08f, 0.7f, 0.7f)));
				for (const float Up : { -1.f, 1.f })
				{
					// The two bars form a chevron pointing the way the road turns: a right-hand bend shows '>'
					Parts.FindOrAdd(White).Add(FTransform(FRotator(QRot.Pitch, QRot.Yaw, QRot.Roll - Up * 40.f * Hairpin.Side),
						Board + QRot.RotateVector(FVector(-6.f, Hairpin.Side * 9.f, Up * 11.f)), FVector(0.06f, 0.09f, 0.34f)));
				}
				++Arrows;
			}
		}

		// Delineator posts every 50 m: white, a metre tall, with the black band at the top, 90 cm beside the asphalt.
		// Above 1 900 m the orange snow poles take their place every 50 m, so the edge stays findable under the drifts
		for (const float SideSign : { -1.f, 1.f })
		{
			for (float D = 2500.f; D < End - 2500.f; D += 5000.f)
			{
				// 74.4: none in the Pordoi works either — the parapet takes the edge there, and a post would
				// stand in the gallery wall or inside the underpass
				if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1200.f) || NearGate(D, 400.f)
					|| InPordoiWorks(D))
				{
					continue;
				}
				const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
				const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
				const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
				const bool bPole = P.Z > 190000.f;
				// The guide rail runs at the same 0.9 m as a delineator post: there it marks the edge instead
				if (!bPole && NeedsGuardRail(D, SideSign))
				{
					continue;
				}
				const FVector Spot = P + Right * SideSign * (RoadWidthM * 0.5f + (bPole ? 1.5f : 0.9f)) * 100.f;
				const float GroundZ = Ground(Spot, P.Z);
				if (bPole)
				{
					Parts.FindOrAdd(Orange).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 100.f), FVector(0.07f, 0.07f, 2.f)));
					Parts.FindOrAdd(Black).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 185.f), FVector(0.08f, 0.08f, 0.25f)));
					++Poles;
				}
				else
				{
					Parts.FindOrAdd(White).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 50.f), FVector(0.1f, 0.1f, 1.f)));
					Parts.FindOrAdd(Black).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 85.f), FVector(0.11f, 0.11f, 0.12f)));
					++Posts;
				}
			}
		}
		UE_LOG(LogTemp, Display, TEXT("WL pass furniture: %d of %d hairpin signs with %d curve arrows, %d delineator posts, %d snow poles"),
			Hairpins, HairpinSigns.Num(), Arrows, Posts, Poles);

		// 71.4 Sella: the signposts of the ring. Every board faces the traffic head-on: thin along the road, its width
		// across it, the post behind it and the text in front. The lower edge stays above 1.8 m, so a board of the
		// width of a road sign never cuts into one of the 71.2 stone walls, whose tops reach at most 1.5 m
		UMaterialInterface* Blue = ColorMaterial(FLinearColor(0.03f, 0.17f, 0.42f), 0.6f);
		// A switchback's numbered sign and its curve arrows stand on the outside of the bend; a pass or town sign
		// that lands in the same metres would cut through them, so it walks back along the road until it is clear
		TArray<float> Apexes;
		for (const FWLHairpin& Hairpin : HairpinSigns)
		{
			Apexes.Add(Spline->GetDistanceAlongSplineAtSplineInputKey(Spline->FindInputKeyClosestToWorldLocation(Hairpin.At)));
		}
		int32 SignBoards = 0;
		for (const FWLRoadSign& Sign : RoadSigns)
		{
			// Right of the traffic, where the signs of the Dolomite passes stand. The information board stands further
			// out, so it can be read from the verge without stepping onto the road
			const bool bInfo = Sign.Kind == EWLRoadSignKind::Info;
			// Where the board stands, how the road runs there and how high the ground is
			FVector P, Right, Spot;
			FRotator Rot;
			float GroundZ = 0.f;
			const auto Place = [&](float At)
			{
				P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
				Rot = Spline->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
				// The recorded track doubles back on itself for a few metres at a tight switchback (Campolongo: 100°
				// between two points 30 m apart), and the tangent there turns across the road. A board turned with it
				// meets the traffic at 75° and shows its edge or its back, so where the tangent is more than 60° off
				// the direction the traffic comes from over the twenty metres before the board, the board takes that
				// direction: a doubling back is not a bend
				const FVector Approach = (P - Spline->GetLocationAtDistanceAlongSpline(FMath::Max(0.f, At - 2000.f),
					ESplineCoordinateSpace::Local)).GetSafeNormal2D();
				if (FVector::DotProduct(Approach, Rot.Vector().GetSafeNormal2D()) < 0.5f)
				{
					Rot = FRotator(0.f, Approach.Rotation().Yaw, 0.f);
				}
				// Taken from the board's own turn, so a corrected board also stands on the right the road then has
				Right = Rot.RotateVector(FVector(0.f, 1.f, 0.f)).GetSafeNormal2D();
				Spot = P + Right * (RoadWidthM * 0.5f + (bInfo ? 2.f : 1.6f)) * 100.f;
				GroundZ = Ground(Spot, P.Z);
			};
			const auto NearApex = [&](float At)
			{
				return Apexes.ContainsByPredicate([At](float Apex) { return FMath::Abs(At - Apex) < 3000.f; });
			};
			// The record's point, not its kilometre: the spline's length runs up to 0.15 km off over the lap. A board
			// that lands in a switchback's sign and arrows (30 m around its apex) or on something already standing
			// there walks back along the road: 5 m out of the bend, 12 m off the obstacle, up to twenty times (a board
			// 25 m behind an apex needs 60 m to leave the 30 m band, a summit sign stands that close at Campolongo)
			float D = FMath::Clamp(Spline->GetDistanceAlongSplineAtSplineInputKey(
				Spline->FindInputKeyClosestToWorldLocation(Sign.At)), 300.f, End - 300.f);
			Place(D);
			for (int32 Try = 0; Try < 20 && (Taken(Spot) || NearApex(D)); ++Try)
			{
				D = FMath::Max(300.f, D - (NearApex(D) ? 500.f : 1200.f));
				Place(D);
			}
			if (Taken(Spot) || NearApex(D))
			{
				continue;
			}
			// Width, height, lower edge (cm) and colours follow from the kind of sign
			float Width = 176.f, Height = 66.f, Bottom = 182.f;
			UMaterialInterface* Face = White;
			UMaterialInterface* Frame = Black;
			FColor Ink(10, 10, 10);
			float NameSize = 42.f, DetailSize = 0.f;
			switch (Sign.Kind)
			{
			case EWLRoadSignKind::Pass:
				Width = 214.f; Height = 84.f; Bottom = 185.f; Frame = Green; Ink = FColor(10, 55, 25);
				NameSize = 50.f; DetailSize = 32.f;
				break;
			case EWLRoadSignKind::Direction:
				Width = 206.f; Height = 76.f; Bottom = 192.f; Face = Blue; Frame = Blue; Ink = FColor(245, 245, 245);
				NameSize = 40.f; DetailSize = 30.f;
				break;
			case EWLRoadSignKind::Info:
				Width = 284.f; Height = 134.f; Bottom = 190.f; Face = Green; Frame = Green; Ink = FColor(245, 245, 245);
				NameSize = 62.f; DetailSize = 36.f;
				break;
			default:
				break;
			}
			// The lettering follows the length of the name, as on a real plate: both lines shrink together until the
			// longest of them fits inside the frame, so no text runs over the edge of its board
			const float Longest = 0.55f * FMath::Max(NameSize * Sign.Text.Len(), DetailSize * Sign.Detail.Len());
			if (Longest > Width - 30.f)
			{
				const float Fit = (Width - 30.f) / Longest;
				NameSize *= Fit;
				DetailSize *= Fit;
			}
			// Name at the upper edge, the detail line beneath it; a board of a single line centres its text
			float NameUp = 0.f, DetailUp = 0.f;
			if (!Sign.Detail.IsEmpty())
			{
				NameUp = Height * 0.5f - NameSize * 0.5f - 5.f;
				DetailUp = -(Height * 0.5f - DetailSize * 0.5f - 5.f);
			}
			const float Center = Bottom + Height * 0.5f;
			const FVector Panel(Spot.X, Spot.Y, GroundZ + Center);
			// Post up to the lower edge of the board; the wide information board stands on two of them. Each post has
			// the ground under its own spot, because the verge falls away outside the two-metre shoulder
			for (int32 Post = 0; Post < (bInfo ? 2 : 1); ++Post)
			{
				const float Across = bInfo ? (Post == 0 ? -90.f : 90.f) : 0.f;
				const FVector Foot = Spot + Rot.RotateVector(FVector(0.f, Across, 0.f));
				const float FootZ = Ground(Foot, P.Z);
				const float PostHeight = FMath::Max(20.f, Panel.Z - Height * 0.5f - FootZ);
				Parts.FindOrAdd(StoneMat).Add(FTransform(Rot,
					FVector(Foot.X, Foot.Y, FootZ + PostHeight * 0.5f) + Rot.RotateVector(FVector(8.f, 0.f, 0.f)),
					FVector(0.12f, 0.12f, PostHeight * 0.01f)));
			}
			// Frame pushed 6 cm behind the face, standing out 8 cm on every side; the face is what the traffic reads
			Parts.FindOrAdd(Frame).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(6.f, 0.f, 0.f)),
				FVector(0.1f, (Width + 16.f) * 0.01f, (Height + 16.f) * 0.01f)));
			Parts.FindOrAdd(Face).Add(FTransform(Rot, Panel, FVector(0.1f, Width * 0.01f, Height * 0.01f)));
			const FRotator Facing(0.f, Rot.Yaw + 180.f, 0.f);
			const FVector Front = Panel - Rot.RotateVector(FVector(9.f, 0.f, 0.f));
			if (!Sign.Text.IsEmpty())
			{
				SignText(Sign.Text, NameSize, Front + Rot.RotateVector(FVector(0.f, 0.f, NameUp)), Facing, Ink);
			}
			if (!Sign.Detail.IsEmpty())
			{
				SignText(Sign.Detail, DetailSize, Front + Rot.RotateVector(FVector(0.f, 0.f, DetailUp)), Facing, Ink);
			}
			KeepOut.Add(FVector(Spot.X, Spot.Y, 220.f));
			++SignBoards;
		}
		UE_LOG(LogTemp, Display, TEXT("WL road signs: %d of %d boards"), SignBoards, RoadSigns.Num());
	}

	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	UE_LOG(LogTemp, Display, TEXT("WL signs: %d km stones, %d junctions, %d place boards (%s)"), Stones, Junctions, Boards, *World);
}

// 87.8: the imported sign meshes (Sketchfab "Road pack", CC BY 4.0, cut by Scripts/make_sketchfab_models.py)
// along the verge, one every 220 m. A board's UVs point into one of six atlas textures, so a sign cannot use
// the colour materials of AddSigns — it needs an M_Sign instance carrying its atlas.
void AWLRoad::AddTrafficSigns()
{
	struct FKind { const TCHAR* Mesh; const TCHAR* Atlas; };
	static const FKind Kinds[] = {
		{ TEXT("Rambu_Prohibition_A9"),  TEXT("RambuProhibitionA") },  // no entry
		{ TEXT("Rambu_Prohibition_A14"), TEXT("RambuProhibitionA") },  // give way
		{ TEXT("CommandSigns_A13"),      TEXT("CommandSign_A") },      // keep left
		{ TEXT("CommandSigns_A10"),      TEXT("CommandSign_A") },      // roundabout
	};
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Sign.M_Sign"));
	if (!Base)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL traffic signs: M_Sign missing (run Scripts/setup_materials.py), none placed"));
		return;
	}
	UStaticMesh* Meshes[UE_ARRAY_COUNT(Kinds)] = {};
	UMaterialInterface* Mats[UE_ARRAY_COUNT(Kinds)] = {};
	for (int32 Kind = 0; Kind < UE_ARRAY_COUNT(Kinds); ++Kind)
	{
		const FString Stem = Kinds[Kind].Mesh;
		Meshes[Kind] = LoadObject<UStaticMesh>(nullptr,
			*FString::Printf(TEXT("/Game/Sketchfab/Signs/%s/StaticMeshes/%s.%s"), *Stem, *Stem, *Stem));
		UTexture2D* Atlas = LoadObject<UTexture2D>(nullptr,
			*FString::Printf(TEXT("/Game/Sketchfab/Textures/%s.%s"), Kinds[Kind].Atlas, Kinds[Kind].Atlas));
		if (!Meshes[Kind] || !Atlas)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL traffic signs: %s missing (run Scripts/import_assets.py), skipped"), *Stem);
			Meshes[Kind] = nullptr;
			continue;
		}
		UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Base, this);
		Mat->SetTextureParameterValue(TEXT("Atlas"), Atlas);
		Mats[Kind] = Mat;
	}

	const float Length = Spline->GetSplineLength();
	const FBox2D TerrainB = LandscapeBounds();
	TMap<int32, TArray<FTransform>> Spots;
	int32 Index = 0;
	for (float D = 30000.f; D < GeometryEndCm(Length) - 30000.f; D += 22000.f, ++Index)
	{
		const int32 Kind = Index % UE_ARRAY_COUNT(Kinds);
		if (!Meshes[Kind] || IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1200.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Spot = P + Right * (RoadWidthM * 0.5f + 1.3f) * 100.f;
		if (NeedsGuardRail(D, 1.f) || NearBranch(Spot, RoadWidthM * 50.f + 400.f) || TerrainHeight(FVector2D(Spot)) < P.Z - 75.f)
		{
			continue;
		}
		bool bTaken = false;
		for (const FVector& Other : KeepOut)
		{
			if (FVector2D::DistSquared(FVector2D(Other), FVector2D(Spot)) < FMath::Square(FMath::Max(200.f, Other.Z)))
			{
				bTaken = true;
				break;
			}
		}
		if (bTaken)
		{
			continue;
		}
		const float GroundZ = FMath::Max(LandscapeHeight(FVector2D(Spot), TerrainB), P.Z + (bSidewalks ? 11.f : -8.f));
		// The signs face the oncoming traffic: their board looks along one of the mesh's local axes (measured
		// 30 cm thin along X, 60 cm broad along Y after import), so the yaw is the road's own plus a half turn
		const FRotator Yaw(0.f, Rot.Yaw + 180.f, 0.f);
		Spots.FindOrAdd(Kind).Add(FTransform(Yaw, FVector(Spot.X, Spot.Y, GroundZ), FVector(1.f)));
		KeepOut.Add(FVector(Spot.X, Spot.Y, 150.f));
	}

	// The signs carry two slots: the board with its atlas, the pole in plain galvanised grey (its UVs lie on
	// the board's atlas, so the atlas would paint noise onto it)
	UMaterialInterface* Pole = ColorMaterial(FLinearColor(0.45f, 0.45f, 0.47f), 0.6f);
	int32 Count = 0;
	for (const TPair<int32, TArray<FTransform>>& Pair : Spots)
	{
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Meshes[Pair.Key]);
		Comp->SetMaterial(0, Mats[Pair.Key]);
		if (Meshes[Pair.Key]->GetStaticMaterials().Num() > 1)
		{
			Comp->SetMaterial(1, Pole);
		}
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(true);
		Comp->SetCullDistances(4000.f, 40000.f);   // a sign is read from far: it stays to 400 m
		Comp->SetupAttachment(RootComponent);
		// Instances first, then register: added to an already registered component they stayed invisible
		// (component bounds stayed zero, measured on the Desert ring)
		for (const FTransform& Spot : Pair.Value)
		{
			Comp->AddInstance(Spot);
		}
		Comp->RegisterComponent();
		Count += Pair.Value.Num();
	}
	UE_LOG(LogTemp, Display, TEXT("WL traffic signs: %d"), Count);
}

// 94.2: every decal material instance setup_materials.py made from a download (MI_Decal_*). A game run starts
// with an empty registry, so the folder is scanned instead of assuming discovery.
static TArray<UMaterialInterface*> DecalMaterials()
{
	FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	Registry.Get().ScanPathsSynchronous(TArray<FString>{ TEXT("/Game/Materials") }, true);
	TArray<FAssetData> Found;
	Registry.Get().GetAssetsByPath(FName("/Game/Materials"), Found, false);
	TArray<UMaterialInterface*> Mats;
	for (const FAssetData& Data : Found)
	{
		if (!Data.AssetName.ToString().StartsWith(TEXT("MI_Decal_")))
		{
			continue;
		}
		if (UMaterialInterface* Mat = Cast<UMaterialInterface>(Data.GetAsset()))
		{
			Mats.Add(Mat);
		}
	}
	return Mats;
}

// 94.2: the Megascans/Fab decals on the road surface. Every material instance setup_materials.py made from a
// download (MI_Decal_*) is used; without downloads nothing is placed and the world stays as before.
void AWLRoad::AddDecals()
{
	const TArray<UMaterialInterface*> Mats = DecalMaterials();
	UE_LOG(LogTemp, Display, TEXT("WL road decals: %d material(s) found"), Mats.Num());
	if (Mats.IsEmpty())
	{
		return;
	}

	const float Length = Spline->GetSplineLength();
	FRandomStream Rng(Seed * 37 + 41);
	int32 Count = 0;
	for (float D = 4000.f; D < GeometryEndCm(Length) - 4000.f; D += 3500.f)
	{
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 800.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		// Three quarters of them on the asphalt, the rest on the verge
		const float Offset = Rng.FRandRange(-0.5f, 0.65f) * RoadWidthM * 100.f;
		const FVector Spot = P + Right * Offset + FVector(0.f, 0.f, 2.f);
		// A decal projects along its local +X, so the pitch turns it face down; the yaw turns the pattern.
		// DecalSize is a half extent: 6 cm of projection reaches the asphalt and no rider, 0.8–1.6 m of
		// footprint makes a 1.6–3.2 m patch
		UDecalComponent* Decal = NewObject<UDecalComponent>(this, NAME_None, RF_Transient);
		Decal->SetDecalMaterial(Mats[Rng.RandRange(0, Mats.Num() - 1)]);
		Decal->DecalSize = FVector(6.f, Rng.FRandRange(80.f, 160.f), Rng.FRandRange(80.f, 160.f));
		Decal->SetCanEverAffectNavigation(false);
		Decal->SetupAttachment(RootComponent);
		Decal->RegisterComponent();
		// Spline points are actor-local, so the decal goes in relative space (a world transform before
		// registration would be taken as relative and shift every decal by the actor's own placement)
		Decal->SetRelativeLocationAndRotation(Spot, FRotator(-90.f, Rng.FRandRange(0.f, 360.f), 0.f));
		++Count;
	}
	UE_LOG(LogTemp, Display, TEXT("WL road decals: %d placed"), Count);
}

// 95.3: boards and graffiti on the street-facing walls of the city blocks. Scatter() recorded every building
// face that looks at the road; every thirtieth carries a board at first-floor height, every twentieth a decal.
// Hanging on the wall the scatter really built, they follow fronts that stand 13–20.5 m out and skip the gaps
// between the blocks — a fixed offset in front of the row would float in a gap half of the time.
void AWLRoad::AddWallArt()
{
	if (BuildingWalls.IsEmpty())
	{
		return;
	}
	UMaterialInterface* Ad = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Ad.M_Ad"));
	const TArray<UMaterialInterface*> Mats = DecalMaterials();
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	FRandomStream Rng(Seed * 97 + 13);
	int32 Boards = 0, Walls = 0;
	for (int32 i = 0; i < BuildingWalls.Num(); ++i)
	{
		const FWLBuildingWall& Wall = BuildingWalls[i];
		if (Ad && i % 20 == 3)
		{
			// Thin axis across the road, so the face looks at the street
			// 15 cm in front of the recorded face, which is the bounds surface and already lies ~0.3 m outside the
			// wall (cornice). Flush with that plane the board stayed invisible in the render (tested 0/1/3 m)
			const float Proud = 15.f;
			Parts.FindOrAdd(Ad).Add(FTransform(FRotator(0.f, Wall.RoadYaw, 0.f),
				Wall.Face - FRotator(0.f, Wall.NormalYaw, 0.f).Vector() * Proud + FVector(0.f, 0.f, 460.f),
				FVector(5.5f, 0.12f, 2.6f)));
			++Boards;
		}
		else if (!Mats.IsEmpty() && i % 20 == 1)
		{
			UDecalComponent* Decal = NewObject<UDecalComponent>(this, NAME_None, RF_Transient);
			Decal->SetDecalMaterial(Mats[Rng.RandRange(0, Mats.Num() - 1)]);
			Decal->DecalSize = FVector(200.f, Rng.FRandRange(160.f, 300.f), Rng.FRandRange(110.f, 150.f));
			Decal->SetCanEverAffectNavigation(false);
			Decal->SetupAttachment(RootComponent);
			Decal->RegisterComponent();
			// A decal projects along its local +X and the face normal points at the street, so the projection
			// turns around it into the wall; the box reaches 2 m to either side of the face plane
			Decal->SetRelativeLocationAndRotation(
				Wall.Face + FVector(0.f, 0.f, Rng.FRandRange(360.f, 460.f)),
				FRotator(0.f, Wall.NormalYaw + 180.f, Rng.FRandRange(0.f, 360.f)));
			++Walls;
		}
	}
	if (Ad && !Parts.IsEmpty())
	{
		AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	}
	UE_LOG(LogTemp, Display, TEXT("WL wall art: %d boards, %d decals on %d wall(s)"),
		Boards, Walls, BuildingWalls.Num());
}

// 23.8 Coast world: a few boats out on the sea. Each one steps seawards from the road until the water is deep
// enough for the keel, so no boat sits on the beach. Keel 2.5 m under the water like the harbour ships.
void AWLRoad::AddSeaBoats()
{
	FBox Ship(ForceInit);
	for (const UStaticMesh* Part : SeaBoats)
	{
		if (Part)
		{
			Ship += Part->GetBoundingBox();
		}
	}
	if (!Ship.IsValid)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const int32 Count = WLLife::Count(3, WLLife::Get());
	FRandomStream Rng(Seed * 31 + 29);
	int32 Placed = 0;
	for (int32 k = 0; k < Count; ++k)
	{
		const float D = (k + 0.5f) / Count * Length;
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		// The sea lies in +X: step out until 120 m of water lie behind the waterline (6 m deep at the shallowest beach)
		FVector2D Spot(P);
		bool bFound = false;
		for (float Step = 0.f; Step < 200000.f && !bFound; Step += 1000.f)
		{
			Spot.X = P.X + Step;
			bFound = CoastDistance(Spot) > 12000.f;
		}
		if (!bFound)
		{
			continue;
		}
		const FRotator Rot(0.f, Rng.FRandRange(0.f, 360.f), 0.f);
		FVector Location = FVector(Spot, -250.f - Ship.Min.Z);
		Location -= Rot.RotateVector(Ship.GetCenter() * FVector(1.f, 1.f, 0.f));
		for (UStaticMesh* Part : SeaBoats)
		{
			if (Part)
			{
				Structures.FindOrAdd(Part).Add(FTransform(Rot, Location));
			}
		}
		++Placed;
		// 87.4: a pair of channel buoys 25 m apart, each the first spot out from the road with 40 m of water to the
		// shore, floating with a third of their height under water.
		// ponytail: one lateral mesh for both, no red/green pair; a second mesh or a tint per instance would add it
		if (SeaMark)
		{
			const FBox Mark = SeaMark->GetBoundingBox();
			const FVector Centre = Mark.GetCenter();
			for (const float Dy : { -1250.f, 1250.f })
			{
				for (float Step = 0.f; Step < 200000.f; Step += 500.f)
				{
					const FVector2D Buoy(P.X + Step, P.Y + Dy);
					if (CoastDistance(Buoy) > 4000.f)
					{
						Structures.FindOrAdd(SeaMark).Add(FTransform(
							FVector(Buoy.X - Centre.X, Buoy.Y - Centre.Y, -Mark.Min.Z - Mark.GetSize().Z / 3.f)));
						break;
					}
				}
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL sea boats: %d"), Placed);
}

// Pose of the living world at LifeTime: birds, flags, cars and animals along the lap, near the player only
void AWLRoad::PoseLife(const FVector* Player)
{
	// With Player only what is in view range; without (while building) everything
	auto Near = [Player](const FVector& At, float RangeCm) { return !Player || FVector::DistSquared(At, *Player) < RangeCm * RangeCm; };
	for (const FBird& Bird : Birds)
	{
		if (!Near(Bird.Center, 30000.f)) // wings disappear from 250 m (AddBox)
		{
			continue;
		}
		const float Angle = Bird.Phase + LifeTime * Bird.Speed;
		const FVector Body = Bird.Center + FVector(FMath::Cos(Angle) * Bird.Radius, FMath::Sin(Angle) * Bird.Radius, FMath::Sin(Angle * 2.f) * 150.f);
		const float Yaw = FMath::RadiansToDegrees(Angle) + FMath::Sign(Bird.Speed) * 90.f; // tangential to the circle
		const float Flap = 10.f + 30.f * FMath::Sin(LifeTime * 9.f + Bird.Phase * 5.f);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float S = Side ? 1.f : -1.f;
			const FRotator Rot(0.f, Yaw, S * Flap);
			Bird.Wings[Side]->SetRelativeLocationAndRotation(Body + Rot.RotateVector(FVector(0.f, S * 20.f, 0.f)), Rot);
		}
	}
	// Flag as a chain of four strips: each bends against the previous one, the wave runs to the free end
	for (const FFlag& Flag : Flags)
	{
		if (!Near(Flag.Top, 30000.f))
		{
			continue;
		}
		FVector Joint = Flag.Top - FVector(0.f, 0.f, 40.f);
		float Yaw = WindYaw;
		for (int32 k = 0; k < Flag.Strips.Num(); ++k)
		{
			Yaw += 18.f * FMath::Sin(LifeTime * 5.f + Flag.Phase - k * 0.9f);
			const FRotator Rot(0.f, Yaw, 0.f);
			Flag.Strips[k]->SetRelativeLocationAndRotation(Joint + Rot.Vector() * 15.f, Rot);
			Joint += Rot.Vector() * 30.f;
		}
	}
	for (const FCar& Car : Cars)
	{
		const float D = CrossStreetCm(Car.Crossing);
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		if (!Near(P, 30000.f))
		{
			continue;
		}
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector Forward(Right.Y, -Right.X, 0.f);
		// Right-hand traffic: to the right of the cross street center in the direction of travel, lane = quarter of the cross street width
		const FRotator Rot(0.f, (Right * Car.Dir).Rotation().Yaw, 0.f);
		const FVector Origin = P + Right * Car.Dir * Car.S - Forward * Car.Dir * RoadWidthM * 17.5f - FVector(0.f, 0.f, 1.f);
		Car.Body->SetRelativeLocationAndRotation(Origin, Rot);
	}
	for (const FAnimal& Animal : Animals)
	{
		if (!Near(Animal.Center, 25000.f + Animal.Along)) // parts disappear from 250 m (AddBox), the path reaches further
		{
			continue;
		}
		const float U = Animal.bCross ? Animal.U : Animal.U + LifeTime * Animal.Speed;
		FVector2D Local, Heading;
		if (Animal.bCross)
		{
			Local = FVector2D(0.f, (2.f * U - 1.f) * Animal.Across);
			Heading = FVector2D(0.f, Animal.Dir);
		}
		else
		{
			Local = WLAnimals::Loop(U, Animal.Along, Animal.Across);
			Heading = WLAnimals::Loop(U + 0.01f * FMath::Sign(Animal.Speed), Animal.Along, Animal.Across) - Local;
		}
		const float Z = WLAnimals::GroundAt(Animal.Ground, U, Animal.bCross);
		const FVector Body = Animal.Center + Animal.Forward * Local.X + Animal.Right * Local.Y;
		const FVector Base(Body.X, Body.Y, Z + Animal.Lift + (Animal.Lift > 0.f ? 60.f * FMath::Sin(U * 25.f) : 0.f));
		const FQuat Facing = FRotator(0.f, (Animal.Forward * Heading.X + Animal.Right * Heading.Y).Rotation().Yaw, 0.f).Quaternion();
		// Gait from the distance walked, so legs and coils stop with the animal; wings beat all the time
		const float Gait = U * Animal.PathCm * 0.05f;
		const float Flap = 10.f + 35.f * FMath::Sin(LifeTime * 12.f + Animal.Center.X);
		const TArray<FAnimalPart>& Parts = AnimalParts[Animal.Kind];
		for (int32 k = 0; k < Parts.Num(); ++k)
		{
			const FAnimalPart& Part = Parts[k];
			FVector Offset = Part.Offset;
			FQuat Rot = Facing;
			switch (Part.Motion)
			{
			case EMotion::Leg: // diagonal pairs swing together
				Offset.X += FMath::Sin(Gait) * Part.Size.GetMax() * 15.f * ((Offset.X > 0.f) == (Offset.Y > 0.f) ? 1.f : -1.f);
				break;
			case EMotion::Wiggle:
				Offset.Y += FMath::Sin(Gait * 1.2f - Offset.X * 0.05f) * 10.f;
				break;
			case EMotion::Wing:
			{
				const FRotator Beat(0.f, 0.f, FMath::Sign(Offset.Y) * Flap);
				Offset = FVector(Offset.X, 0.f, Offset.Z) + Beat.RotateVector(FVector(0.f, Offset.Y, 0.f));
				Rot = Facing * Beat.Quaternion();
				break;
			}
			default:
				break;
			}
			Animal.Parts[k]->SetRelativeLocationAndRotation(Base + Facing.RotateVector(Offset), Rot);
		}
	}
}

void AWLRoad::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	LifeTime += DeltaSeconds;
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	const FVector Player = Pawn ? GetActorTransform().InverseTransformPosition(Pawn->GetActorLocation()) : FVector(1e9f);
	// 96.4: the rider's heading in road space, for the crowd's reaction (WLCrowd::ReactLoop)
	const FVector Forward = Pawn ? GetActorTransform().InverseTransformVectorNoScale(Pawn->GetActorForwardVector()) : FVector::ForwardVector;
	// Vehicles drive at 32 km/h; if the rider is closer than 50 m to the intersection, they wait before the main
	// road with the front bumper 2.3 m from its edge, and the ones behind queue up (23.6)
	for (FCar& Car : Cars)
	{
		const FVector Crossing = Spline->GetLocationAtDistanceAlongSpline(CrossStreetCm(Car.Crossing), ESplineCoordinateSpace::Local);
		const float Length = Car.LengthCm;
		const FCar& Ahead = Cars[Car.Ahead];
		const float MinDist = &Ahead == &Car ? -1.f : (Length + Ahead.LengthCm) * 0.5f + WLTraffic::GapCm;
		// A long vehicle needs longer to clear the junction, so it holds further out (bus 68 m, car 57 m)
		Car.S = WLTraffic::Advance(Car.S, 900.f * DeltaSeconds, -(RoadWidthM * 50.f + 230.f + Length * 0.5f),
			FVector::Dist2D(Crossing, Player) < 5000.f + 1.5f * Length, Ahead.S, MinDist);
	}
	// Crossers walk their line and keep off the asphalt while the rider is near (23.7). ponytail: only the
	// player counts, bots ride through them; give Cross the nearest rider if that shows
	for (FAnimal& Animal : Animals)
	{
		if (Animal.bCross)
		{
			WLAnimals::Cross(Animal.U, Animal.Dir, Animal.Speed * DeltaSeconds,
				FVector::Dist2D(Animal.Center, Player) < WLAnimals::NearCm, Animal.RoadLo, Animal.RoadHi);
		}
	}
	PoseLife(&Player);
	PoseStationMoving();
	// 46.2: the crowd around the rider is re-picked every quarter second, so figures turn over before they
	// would visibly pop and the search never runs per frame
	CrowdClock += DeltaSeconds;
	if (CrowdClock >= 0.25f)
	{
		CrowdClock = 0.f;
		UpdateCrowd(Pawn ? &Player : nullptr, Forward);
	}
	// The walking twins move every frame; the pool above only decides who is one of them
	MoveCrowd(Pawn ? &Player : nullptr, Forward, DeltaSeconds);
}
