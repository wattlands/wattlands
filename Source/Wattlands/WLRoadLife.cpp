// Living world: spectators at climbs or around the whole circuit (race course) with advertising boards,
// pedestrians on the city sidewalks, flags in the wind, circling birds, cars on the cross streets
// and at the road edge, animals in the jungle and the desert, roadside signs and boats on the sea
#include "WLRoad.h"
#include "WLSoftGround.h"
#include "WLAnimals.h"
#include "WLCoast.h"
#include "WLCrowd.h"
#include "WLCrowdAnim.h"
#include "WLDayNight.h"
#include "WLDetail.h"
#include "WLLife.h"
#include "WLNeon.h"
#include "WLTraffic.h"
#include "WLPowerUp.h"
#include "WLWorlds.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/DecalComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"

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

	// 117.2: cubes with data per instance (unlit materials of Neon) in one HISM; Data holds the same number of floats for each
	void AddDataCubes(AActor* Owner, USceneComponent* Root, UStaticMesh* Cube, const TCHAR* MaterialPath,
		const TArray<FTransform>& Places, const TArray<float>& Data, bool bCull = true)
	{
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, MaterialPath);
		if (!Material || Places.IsEmpty())
		{
			UE_CLOG(!Material, LogTemp, Warning, TEXT("WL neon: %s missing (Scripts/setup_materials.py)"), MaterialPath);
			return;
		}
		const int32 Floats = Data.Num() / Places.Num();
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		Comp->SetStaticMesh(Cube);
		Comp->SetMaterial(0, Material);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		if (bCull)
		{
			Comp->SetCullDistances(PartCullStartCm, PartCullEndCm);
		}
		Comp->SetNumCustomDataFloats(Floats);
		Comp->SetupAttachment(Root);
		Comp->RegisterComponent();
		Comp->AddInstances(Places, false);
		for (int32 i = 0; i < Places.Num(); ++i)
		{
			Comp->SetCustomData(i, MakeArrayView(Data).Slice(i * Floats, Floats));
		}
	}

	// M_Neon in a colour of its own; its default glow belongs to the traffic lights of the City as well (117.2)
	UMaterialInterface* NeonPaint(AWLRoad* Road, const FLinearColor& Color, float Glow)
	{
		UMaterialInterface* Neon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Neon"));
		if (!Neon)
		{
			return UMaterial::GetDefaultMaterial(MD_Surface);
		}
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Neon, Road);
		Paint->SetVectorParameterValue(TEXT("Tint"), Color);
		Paint->SetScalarParameterValue(TEXT("Glow"), Glow);
		return Paint;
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
	// WLCrowd::ELoop's, which Spectator.Loop holds. 96.3: signup, the card raised overhead. 110.1: the last four
	const TCHAR* CrowdLoopNames[] = { TEXT("wave"), TEXT("cheer"), TEXT("clap"), TEXT("talk"), TEXT("walk"),
		TEXT("hold"), TEXT("point"), TEXT("fistpump"), TEXT("bounce"), TEXT("idle"), TEXT("peer"), TEXT("signup"),
		TEXT("cheer2"), TEXT("photo"), TEXT("dance"), TEXT("laugh") };
	constexpr int32 CrowdLoopCount = UE_ARRAY_COUNT(CrowdLoopNames);
	static_assert(CrowdLoopCount == static_cast<int32>(WLCrowd::ELoop::Count), "CrowdLoopNames must follow WLCrowd::ELoop");
	// A loop's index into CrowdLoopNames, and so into each figure's run of CrowdLoops
	constexpr int32 LoopIndex(WLCrowd::ELoop Loop) { return static_cast<int32>(Loop); }
	// 87.10 The Sketchfab street figures (make_sketchfab_people.py, same names and order as PEOPLE there), put on
	// the own figures' rig, so they carry the same poses and loops. All or none: with one missing the
	// own two figures stand instead
	const TCHAR* SketchfabFigures[] = { TEXT("sf_man"), TEXT("sf_woman"), TEXT("sf_girl"), TEXT("sf_casual2"),
		TEXT("sf_casual5"), TEXT("sf_woman2"), TEXT("sf_woman3"), TEXT("sf_bearded"), TEXT("sf_ordinary") };
	const TCHAR* OwnFigures[] = { TEXT("male"), TEXT("female") };
	// 110.1: the Microsoft Rocketbox avatars (make_rocketbox_people.py, MIT), first choice. The children come last:
	// AddSpectators draws them more rarely and never gives them a card (62 cm wide)
	const TCHAR* RocketboxFigures[] = { TEXT("rb_polo"), TEXT("rb_pink"), TEXT("rb_afro"), TEXT("rb_tee"), TEXT("rb_red"),
		TEXT("rb_green"), TEXT("rb_denim"), TEXT("rb_hoodie"), TEXT("rb_senior"), TEXT("rb_top"), TEXT("rb_plaid"),
		TEXT("rb_track"), TEXT("rb_boy"), TEXT("rb_girl") };
	constexpr int32 RocketboxAdults = UE_ARRAY_COUNT(RocketboxFigures) - 2;
	// 96.3: where each figure's baked pose holds its card: the middle of its grip points (ik_grip_l/r), ahead and up
	// from the feet in metres, figure space, as make_people_models.py prints them ("WL people grip <figure> <pose>").
	// The Sketchfab arms differ a lot (hold 0.16..0.39 m ahead), so one mean would float some cards off the hands.
	// Scripts/build_maps.py (hold_grips) reads these rows for the Sella passes, so each entry keeps its form.
	// ponytail: a hand copy of the near-LOD print; rebuilt figures with other arms drift off it silently. If the
	// figures change often, let people_lods_check.py compare the build log's prints with this table
	struct FCardGrip
	{
		const TCHAR* Figure;
		float HoldAhead, HoldUp, RaisedAhead, RaisedUp;
	};
	constexpr FCardGrip CardGrips[] = {
		{ TEXT("sf_man"), 0.253f, 1.304f, 0.131f, 1.821f }, { TEXT("sf_woman"), 0.236f, 1.249f, 0.135f, 1.714f },
		{ TEXT("sf_girl"), 0.207f, 1.181f, 0.115f, 1.720f }, { TEXT("sf_casual2"), 0.173f, 1.270f, 0.095f, 1.876f },
		{ TEXT("sf_casual5"), 0.158f, 1.230f, 0.085f, 1.814f }, { TEXT("sf_woman2"), 0.225f, 1.249f, 0.108f, 1.795f },
		{ TEXT("sf_woman3"), 0.190f, 1.190f, 0.105f, 1.738f }, { TEXT("sf_bearded"), 0.337f, 1.292f, 0.155f, 2.013f },
		{ TEXT("sf_ordinary"), 0.394f, 1.257f, 0.209f, 1.976f }, { TEXT("male"), 0.378f, 1.167f, 0.305f, 2.012f },
		{ TEXT("female"), 0.328f, 1.151f, 0.294f, 1.973f },
		// 110.1: the Rocketbox adults
		{ TEXT("rb_polo"), 0.330f, 1.276f, 0.166f, 2.000f }, { TEXT("rb_pink"), 0.293f, 1.219f, 0.148f, 1.839f },
		{ TEXT("rb_afro"), 0.330f, 1.280f, 0.165f, 2.006f }, { TEXT("rb_tee"), 0.275f, 1.242f, 0.126f, 1.878f },
		{ TEXT("rb_red"), 0.324f, 1.249f, 0.163f, 1.958f }, { TEXT("rb_green"), 0.305f, 1.253f, 0.154f, 1.894f },
		{ TEXT("rb_denim"), 0.344f, 1.309f, 0.175f, 2.053f }, { TEXT("rb_hoodie"), 0.282f, 1.190f, 0.140f, 1.796f },
		{ TEXT("rb_senior"), 0.325f, 1.252f, 0.163f, 1.962f }, { TEXT("rb_top"), 0.293f, 1.204f, 0.150f, 1.817f },
		{ TEXT("rb_plaid"), 0.340f, 1.288f, 0.174f, 2.020f }, { TEXT("rb_track"), 0.336f, 1.269f, 0.172f, 1.990f } };
	const FCardGrip& CardGrip(const TCHAR* Figure)
	{
		for (const FCardGrip& Grip : CardGrips)
		{
			if (FCString::Strcmp(Grip.Figure, Figure) == 0)
			{
				return Grip;
			}
		}
		ensureMsgf(false, TEXT("WL spectators: no card grip for %s"), Figure);
		return CardGrips[0];
	}
	// Their slots keep the pack's look: Atlas_<texture in /Game/People/Textures>, Hair_<texture with alpha there>
	// (110.1) or Color_RRGGBB (sRGB)
	bool IsPackSlot(const FName& Slot)
	{
		const FString Name = Slot.ToString();
		return Name.StartsWith(TEXT("Atlas_")) || Name.StartsWith(TEXT("Hair_")) || Name.StartsWith(TEXT("Color_"));
	}
	// 25.5 Vehicle models (make_car_models.py, rgsdev CC0): front +X, origin on the ground in the middle, the
	// body color in the material slot "Paint" (alpha 0: a random car paint; the taxi is petrol since 113.1, the
	// police car has no paint slot). The van and the bus come last: cross traffic picks them by chance, parking takes
	// no bus (it would block the lane).
	struct FVehicleModel { const TCHAR* Name; FLinearColor Paint; };
	const FVehicleModel VehicleModels[] = { { TEXT("sedan"), {} }, { TEXT("hatchback"), {} }, { TEXT("suv"), {} },
		{ TEXT("sports"), {} }, { TEXT("pickup"), {} }, { TEXT("muscle"), {} }, { TEXT("taxi"), FLinearColor(0.f, 0.15f, 0.19f) },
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
	// RandomPaint takes two thirds from the neutral ones. No yellow here nor in Bright (113.1, user): petrol instead
	constexpr int32 NeutralPaints = 4;
	// 113.1: no yellow, and the last one is rust: the orange before it looked yellow in the sun (all worlds)
	const FLinearColor CarColors[] = { FLinearColor(0.8f, 0.8f, 0.8f), FLinearColor(0.015f, 0.015f, 0.018f),
		FLinearColor(0.45f, 0.46f, 0.48f), FLinearColor(0.12f, 0.12f, 0.13f), FLinearColor(0.02f, 0.05f, 0.22f),
		FLinearColor(0.5f, 0.02f, 0.02f), FLinearColor(0.03f, 0.13f, 0.05f), FLinearColor(0.55f, 0.45f, 0.3f),
		FLinearColor(0.2f, 0.4f, 0.75f), FLinearColor(0.01f, 0.16f, 0.2f), FLinearColor(0.4f, 0.07f, 0.02f) };
	const FLinearColor Bright[] = { FLinearColor(0.8f, 0.03f, 0.02f), FLinearColor(0.01f, 0.22f, 0.27f), FLinearColor(0.03f, 0.15f, 0.7f),
		FLinearColor(0.05f, 0.5f, 0.1f), FLinearColor(0.85f, 0.85f, 0.85f), FLinearColor(0.73f, 0.054f, 0.f), FLinearColor(0.8f, 0.2f, 0.45f) };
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
	struct FAnimalPart { FVector Offset; FVector Size; int32 Color; EMotion Motion; const TCHAR* Mesh = nullptr; };
	enum EAnimal : int32 { MonkeyKind, ParrotKind, SnakeKind, CamelKind, LizardKind };
	const FLinearColor AnimalColors[] = { FLinearColor(0.22f, 0.13f, 0.06f), FLinearColor(0.5f, 0.36f, 0.25f), // fur, face
		FLinearColor(0.75f, 0.04f, 0.03f), FLinearColor(0.05f, 0.05f, 0.05f), FLinearColor(0.03f, 0.15f, 0.65f),   // macaw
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

// 119.4: the animals of the Jungle as models (make_jungle_models.py, /Game/Jungle/<Mesh>); Size is their scale, Offset the
// joint of an arm, leg or wing. If one is missing the whole animal falls back to the boxes above
static const TArray<FAnimalPart>& AnimalModels(int32 Kind)
{
	static const TArray<FAnimalPart> Monkey = {
		{ FVector::ZeroVector, FVector::OneVector, 0, EMotion::Rigid, TEXT("monkey_body") },
		{ FVector(14.f, -9.f, 36.f), FVector::OneVector, 0, EMotion::Leg, TEXT("monkey_arm") },
		{ FVector(14.f, 9.f, 36.f), FVector::OneVector, 0, EMotion::Leg, TEXT("monkey_arm") },
		{ FVector(-14.f, -8.f, 34.f), FVector::OneVector, 0, EMotion::Leg, TEXT("monkey_leg") },
		{ FVector(-14.f, 8.f, 34.f), FVector::OneVector, 0, EMotion::Leg, TEXT("monkey_leg") } };
	static const TArray<FAnimalPart> Macaw = {
		{ FVector::ZeroVector, FVector::OneVector, 0, EMotion::Rigid, TEXT("macaw_body") },
		{ FVector(4.f, -5.f, 4.f), FVector::OneVector, 0, EMotion::Wing, TEXT("macaw_wing") },
		{ FVector(4.f, 5.f, 4.f), FVector::OneVector, 0, EMotion::Wing, TEXT("macaw_wing") } };
	static const TArray<FAnimalPart> Snake = {
		{ FVector(75.f, 0.f, 3.f), FVector::OneVector, 0, EMotion::Wiggle, TEXT("snake_head") },
		{ FVector(55.f, 0.f, 3.f), FVector::OneVector, 0, EMotion::Wiggle, TEXT("snake_body") },
		{ FVector(35.f, 0.f, 3.f), FVector::OneVector, 0, EMotion::Wiggle, TEXT("snake_body") },
		{ FVector(15.f, 0.f, 3.f), FVector::OneVector, 0, EMotion::Wiggle, TEXT("snake_body") },
		{ FVector(-5.f, 0.f, 3.f), FVector(1.f, 0.95f, 0.95f), 0, EMotion::Wiggle, TEXT("snake_body") },
		{ FVector(-25.f, 0.f, 3.f), FVector(1.f, 0.85f, 0.85f), 0, EMotion::Wiggle, TEXT("snake_body") },
		{ FVector(-45.f, 0.f, 2.5f), FVector(1.f, 0.7f, 0.7f), 0, EMotion::Wiggle, TEXT("snake_body") },
		{ FVector(-65.f, 0.f, 2.f), FVector(1.f, 0.5f, 0.5f), 0, EMotion::Wiggle, TEXT("snake_body") } };
	static const TArray<FAnimalPart> None;
	static const TArray<FAnimalPart> Lizard = { // 123.4: make_desert_models.py
		{ FVector::ZeroVector, FVector::OneVector, 0, EMotion::Rigid, TEXT("lizard_body") },
		{ FVector(-14.f, 0.f, 4.f), FVector::OneVector, 0, EMotion::Wiggle, TEXT("lizard_tail") } };
	return Kind == MonkeyKind ? Monkey : Kind == ParrotKind ? Macaw : Kind == SnakeKind ? Snake : Kind == LizardKind ? Lizard : None;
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
	// 125.5: the island coast has no race and no climb crowd, but people on its beaches and in its towns
	if (SpectatorGradePct <= 0.f && !bRaceCourse && !bSidewalks && StreetZones.IsEmpty()
		&& !(bNetworkMode && !NetworkData.Places.IsEmpty() && WLDetail::Get() >= 2 && WLLife::Get() > 0))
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
	// Best set first (110.1, 87.10): one missing file (no download, import not run) drops a set for the next one
	const TPair<const TCHAR*, TArrayView<const TCHAR* const>> Sets[] = {
		{ TEXT("Rocketbox"), RocketboxFigures }, { TEXT("Sketchfab"), SketchfabFigures }, { TEXT("own"), OwnFigures } };
	FString OnlySet; // dev: -wlcrowdset=Sketchfab leaves the sets before it out, to compare looks and cost
	FParse::Value(FCommandLine::Get(), TEXT("wlcrowdset="), OnlySet);
	for (const TPair<const TCHAR*, TArrayView<const TCHAR* const>>& Set : Sets)
	{
		if (!OnlySet.IsEmpty() && OnlySet != Set.Key && Set.Key != Sets[UE_ARRAY_COUNT(Sets) - 1].Key)
		{
			continue;
		}
		LoadSet(Set.Value);
		if (Missing.IsEmpty())
		{
			UE_LOG(LogTemp, Display, TEXT("WL spectators: %s figures (%d)"), Set.Key, Figures.Num());
			break;
		}
		UE_LOG(LogTemp, Display, TEXT("WL spectators: %s figures incomplete (%d missing, e.g. %s)"), Set.Key,
			Missing.Num(), *Missing[0]);
	}
	const bool bRocketbox = Missing.IsEmpty() && Figures[0] == RocketboxFigures[0];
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
	// Only the street figures have animated twins; the Quaternius stand-in has none
	const bool bImported = Missing.IsEmpty();
	const float FigureHeight = Stand[0]->GetBounds().BoxExtent.Z * 2.f;
	// 110.1: the imported figures are built at their own real heights, children included, and stay at them. Only the
	// Quaternius ones come at twice the size and are normalized by the standing male (a failed import could come
	// back without bounds: no division by zero)
	const float PersonScale = bImported || FigureHeight <= 1.f ? 1.f : 180.f / FigureHeight;
	for (int32 i = 0; bImported && i < Figures.Num(); ++i)
	{
		const float HeightM = Stand[i]->GetBounds().BoxExtent.Z * 0.02f;
		CrowdHeights.Add(HeightM > 0.5f ? HeightM : 1.75f);
	}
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
	// 46.2 The animated figures: one skinned mesh per figure and the loops of each, all from the same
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
					*FString::Printf(TEXT("/Game/People/%s/SkeletalMeshes/%s.%s"), *Stem, *Name, *Name), nullptr,
					LOAD_NoWarn | LOAD_Quiet));
			}
			// An import from before a loop existed (signup 96.3, the last four 110.1) must not switch off the whole
			// animated crowd: an older loop of the same kind stands in. Always one with a smaller index, so MoveCrowd
			// finds the loop that really plays
			struct FStandIn { WLCrowd::ELoop Loop, By; };
			static constexpr FStandIn StandIns[] = { { WLCrowd::ELoop::SignUp, WLCrowd::ELoop::Hold },
				{ WLCrowd::ELoop::Cheer2, WLCrowd::ELoop::Cheer }, { WLCrowd::ELoop::Photo, WLCrowd::ELoop::Peer },
				{ WLCrowd::ELoop::Dance, WLCrowd::ELoop::Bounce }, { WLCrowd::ELoop::Laugh, WLCrowd::ELoop::Idle } };
			const int32 First = CrowdLoops.Num() - CrowdLoopCount;
			if (!CrowdLoops[First + LoopIndex(WLCrowd::ELoop::SignUp)])
			{
				SignUp.Reset(); // no loop raises the card, so none starts overhead
			}
			for (const FStandIn& StandIn : StandIns)
			{
				if (!CrowdLoops[First + LoopIndex(StandIn.Loop)])
				{
					UE_CLOG(Figure == Figures[0], LogTemp, Display, TEXT("WL spectators: loop %s missing, %s stands in"),
						CrowdLoopNames[LoopIndex(StandIn.Loop)], CrowdLoopNames[LoopIndex(StandIn.By)]);
					CrowdLoops[First + LoopIndex(StandIn.Loop)] = CrowdLoops[First + LoopIndex(StandIn.By)];
				}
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
	struct FPart { FTransform Transform; float Phase, Jump, Shade, Head, Sway; int32 Person; };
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
	// 110.1: the masked twin for the hair cards of the Rocketbox figures
	UMaterialInterface* PersonHair = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_PersonHair.M_PersonHair"),
		nullptr, LOAD_NoWarn | LOAD_Quiet);
	PackMaterials.Reset();
	auto PackMaterial = [&](const FName& Slot) -> UMaterialInterface*
	{
		if (const TObjectPtr<UMaterialInterface>* Known = PackMaterials.Find(Slot))
		{
			return Known->Get();
		}
		FString Kind, Key; // Atlas_<texture>, Hair_<texture>, Color_RRGGBB
		Slot.ToString().Split(TEXT("_"), &Kind, &Key);
		const bool bHair = Kind == TEXT("Hair");
		FLinearColor Color = FLinearColor::White;
		UTexture* Texture = nullptr;
		if (Kind == TEXT("Color"))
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
		if (UMaterialInterface* Base = bHair && PersonHair ? PersonHair : PersonAtlas)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
			if (Texture)
			{
				Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
			}
			Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
			// 110.1: the Rocketbox textures come with a normal map; skin shines a little more than cloth
			UTexture* Normal = bHair || !Texture ? nullptr : LoadObject<UTexture>(nullptr,
				*FString::Printf(TEXT("/Game/People/Textures/%s_N.%s_N"), *Key, *Key), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (Normal)
			{
				Material->SetTextureParameterValue(TEXT("NormalTexture"), Normal);
				Material->SetScalarParameterValue(TEXT("RoughnessFactor"), Key.EndsWith(TEXT("_head")) ? 0.6f : 0.85f);
			}
			Result = Material;
		}
		else
		{
			Result = Paint(Texture ? FLinearColor(0.5f, 0.5f, 0.5f) : Color);
		}
		PackMaterials.Add(Slot, Result);
		return Result;
	};
	if (!PersonAtlas && bImported && Figures[0] != OwnFigures[0])
	{
		UE_LOG(LogTemp, Warning, TEXT("WL spectators: M_PersonAtlas missing, the figures wear flat colours (run Scripts/setup_materials.py)"));
	}
	if (!PersonHair && bRocketbox)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL spectators: M_PersonHair missing, the hair cards are solid (run Scripts/setup_materials.py)"));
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
	// 110.1: how many figures of the set are adults; the children behind them are drawn more rarely (WLCrowd::PickFigure)
	const int32 Adults = bRocketbox ? RocketboxAdults : 0;
	TArray<int32> RecentPicks; // 110.2, see WLCrowd::UnlikeNeighbours
	// ponytail: compares in the order of placing, so a pedestrian (placed later) can match someone in the row beside it;
	// compare with the places within 10 m if that shows, or add figures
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
		// Every pose list holds one mesh per figure (in the order of Figures), and RandRange takes one number whatever
		// its range, so the pick does not move the layout. (The own two figures draw a head shape further down, which does.) A child that would hold a card is swapped by hash
		const TArray<UStaticMesh*>& Choices = bHeld ? (bRaised ? SignUp : Hold)
			: Pose == EPose::Walk ? Walk : Pose == EPose::Cheer ? Cheer : Pose == EPose::Wave ? Wave : Stand;
		int32 Pick = Adults > 0
			? WLCrowd::PickFigure(Rng.RandRange(0, WLCrowd::PickRange(Adults, Choices.Num()) - 1), Adults, bSign, PersonHash)
			: Rng.RandRange(0, Choices.Num() - 1);
		if (bImported) // the stand-in's pose lists hold different figures
		{
			const int32 Set = Adults > 0 ? Adults : Choices.Num();
			Pick = WLCrowd::UnlikeNeighbours(Pick, Set, RecentPicks, PersonHash >> 4);
			RecentPicks.Add(Pick);
			if (RecentPicks.Num() > WLCrowd::RecentCount(Set))
			{
				RecentPicks.RemoveAt(0);
			}
		}
		UStaticMesh* Mesh = Choices[Pick];
		// A card in front of the chest or over the head, its print towards the road the figure faces. Held in both
		// hands with the street figures, on a post below it with the stand-in
		UStaticMeshComponent* Card = nullptr;
		if (bSign)
		{
			const FVector Out(FMath::Cos(FMath::DegreesToRadians(Face.Yaw)), FMath::Sin(FMath::DegreesToRadians(Face.Yaw)), 0.f);
			// 96.3: the card spans the hands of the pose, 6 cm beyond each (they stand 0.50 m apart), 3 cm in front of
			// them (WLCrowd::CardPose); the figures are scaled by PersonScale
			const FCardGrip& Grip = bHeld ? CardGrip(Figures[Pick]) : CardGrips[0];
			const float Ahead = (bRaised ? Grip.RaisedAhead : Grip.HoldAhead) * 100.f * PersonScale + 3.f;
			const float GripUp = bRaised ? Grip.RaisedUp : Grip.HoldUp;
			const float Up = GripUp * 100.f * PersonScale + (bHeld ? WLCrowd::CardLift(GripUp, CrowdHeights[Pick]) * 100.f : 0.f);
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
		// 110.2: the street figures bounce on their toes (2-6 cm, in bursts) and shift their weight instead of hopping
		// 10-30 cm like a pogo stick. No sway with a card, which is its own component and would slide out of the hands
		const float Sway = bImported && Pose != EPose::Walk && !bSign ? 1.f : 0.f;
		Parts.FindOrAdd(Mesh).Add({ FTransform(Facing, Feet, FVector(PersonScale)), Rng.FRand(),
			Jump * (bImported ? 0.2f : 1.f), Rng.FRand(), Head, Sway, INDEX_NONE });
		// 46.2: the animated twin takes the same place when the rider comes near, playing the loop that fits
		// the occasion; a standing crowd draws from ten loops (WLCrowd::StandLoop) so a group is not all one
		// gesture
		if (bAnimated)
		{
			FPart& Part = Parts.FindChecked(Mesh).Last();
			Part.Person = Spectators.Num();
			FWSpectator& Spectator = Spectators.AddDefaulted_GetRef();
			Spectator.Transform = Part.Transform;
			Spectator.Figure = static_cast<uint8>(Pick);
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
	// 113.1: the race crowd peaks round the finish, at the plaza (300 m either way) and along the sprint and the climb
	TArray<FVector2f> Peaks { FVector2f(1.f - WLCrowd::FinishBeforeCm / Length, 1.f + WLCrowd::FinishAfterCm / Length) };
	if (PlazaFraction >= 0.f)
	{
		Peaks.Add(FVector2f(PlazaFraction - 30000.f / Length, PlazaFraction + 30000.f / Length));
	}
	for (const FWLSegmentDef& Segment : Segments)
	{
		if (Segment.Kind != EWLSegmentKind::Lap)
		{
			Peaks.Add(FVector2f(Segment.StartFraction, Segment.EndFraction));
		}
	}
	const bool bPeaks = bRaceCourse || !SpectatorPeaks.IsEmpty();
	if (!bRaceCourse && bPeaks)
	{
		// 120.1: only the given places; the segments would add a climb of kilometres
		Peaks.Reset();
		for (const FVector2D& Peak : SpectatorPeaks)
		{
			Peaks.Add(FVector2f(Peak));
		}
	}
	// 113.3: the scenes first, the row of spectators leaves them a gap. Half way between two race boards, and where a
	// side road or the square of the plaza is in the way on the other side or up to 100 m further on
	TArray<FString> SceneKm;
	for (int32 i = 0; i < CrowdScenes.Num() && Life > 0; ++i)
	{
		const float First = (FMath::FloorToFloat(CrowdScenes[i] * Length / WLCrowd::SceneStepCm) + 0.5f) * WLCrowd::SceneStepCm;
		for (int32 Try = 0; Try < 10; ++Try)
		{
			const float D = First + (Try / 2) * WLCrowd::SceneStepCm;
			const float Side = (i + Try) % 2 == 0 ? 1.f : -1.f;
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Out = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * Side;
			const FVector Along = FVector(Out.Y, -Out.X, 0.f) * Side;
			const FVector Edge = P + Out * RoadWidthM * 50.f;
			const FVector Middle = Edge + Out * WLCrowd::SceneMidCm;
			if (D > Length || IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 600.f) || NearGate(D, 600.f)
				|| (bRail && Side < 0.f && D > RailFrom && D < RailTo) || IsInCrossing(Middle, WLCrowd::SceneRadiusCm)
				|| NearBranch(Middle, RoadWidthM * 50.f + 700.f) || LandscapeHeight(FVector2D(Middle), TerrainB) < P.Z - 75.f
				|| KeepOut.ContainsByPredicate([&](const FVector& K)
					{ return FVector2D::Distance(FVector2D(K), FVector2D(Middle)) < K.Z + WLCrowd::SceneRadiusCm; }))
			{
				continue;
			}
			// 117.3: on the night market every fourth group dances
			for (const WLCrowd::FScenePerson& Who : bNeonWorld && i % 4 != 3 ? WLCrowd::MarketScene() : WLCrowd::Scene())
			{
				FVector Feet = Edge + Along * Who.At.X + Out * Who.At.Y;
				const float Ground = LandscapeHeight(FVector2D(Feet), TerrainB);
				// At the kerb on the slabs of the sidewalk, the others behind it on the ground
				Feet.Z = Who.At.Y < 200.f ? FMath::Max(Ground, Height(D + Who.At.X) + (bSidewalks ? 11.f : -8.f)) : Ground;
				Person(Feet, (Along * Who.Face.X + Out * Who.Face.Y).Rotation(), 0.f, EPose::Stand, false, LoopIndex(Who.Loop));
				if (bAnimated)
				{
					Spectators.Last().bKeepLoop = true;
				}
				++People;
			}
			SceneSpots.Add({ Edge, Along, Out });
			SceneKm.Add(FString::Printf(TEXT("%.2f %s"), D / 100000.f, Side > 0.f ? TEXT("right") : TEXT("left")));
			KeepOut.Add(FVector(Middle.X, Middle.Y, WLCrowd::SceneRadiusCm));
			break;
		}
	}
	if (!CrowdScenes.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("WL scenes: %d of %d placed, km %s"), SceneSpots.Num(), CrowdScenes.Num(), *FString::Join(SceneKm, TEXT(", ")));
	}
	float Due = 0.f;
	for (float D = 0.f; D < Length; D += StepCm)
	{
		// 113.1: between the peaks only every third slot carries a group (36 m apart), as in the residential district
		// since 95.2: the front yards, shops and street furniture behind the crowd show from the road. Flags count
		// placed groups and placards sit on 500 m slots, so both grow sparser with the crowd
		const float Density = bPeaks ? WLCrowd::Density(D / Length, Peaks, 20000.f / Length) : 1.f;
		// Without a climb threshold no spectators; pedestrians come further down regardless
		if (!bRaceCourse && !WLCrowd::ClimbOrPeak(Density, (Height(D + 2500.f) - Height(D - 2500.f)) / 50.f, SpectatorGradePct))
		{
			continue;
		}
		if (!WLCrowd::TakeSlot(Due, Density))
		{
			continue;
		}
		const bool bFinish = bRaceCourse && WLCrowd::InFinish(D, Length);
		const float Room = Density > 1.f ? 650.f : 300.f; // half a grown group, clear of gate posts and cross streets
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
				|| LandscapeHeight(FVector2D(Spot), TerrainB) < P.Z - 75.f || IsAtCrossStreet(D, Room) || NearGate(D, Room)
				|| (bRail && Side < 0.f && D > RailFrom && D < RailTo)
				|| FindNearest(FVector2D(Spot)).Distance < Offset || IsInCrossing(Spot, 300.f)
				|| NearBranch(Spot, RoadWidthM * 50.f + 500.f) || NearTransit(Spot, Room) // 113.3: the view into the bus stop
				|| SceneSpots.ContainsByPredicate([&](const FSceneSpot& S)
					{ return FVector2D::Distance(FVector2D(S.Edge + S.Out * WLCrowd::SceneMidCm), FVector2D(Spot)) < 1000.f; })) // 113.3
			{
				continue;
			}
			int32 Count = WLLife::Count(bRaceCourse ? Rng.RandRange(3, 6) : Rng.RandRange(1, 4), Life); // 23.5
			// 113.1: at most twelve, a closed row over the 12 m of its slot: more would stand inside the next group
			Count = Density > 1.f ? FMath::Min(FMath::Max(Count, 12), FMath::RoundToInt(Count * Density)) : Count;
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
			KeepOut.Add(FVector(Spot.X, Spot.Y, 300.f * FMath::Max(1.f, WLLife::Factor(Life)) * FMath::Max(1.f, Density))); // 23.5: lots means wider groups, 113.1: peaks too
			FirstKm = FirstKm < 0.f ? D / 100000.f : FirstKm;
			// Every sixth group (every twentieth on the circuit, every fourth at its finish) waves a flag on a 3.2 m pole
			if (++Groups % (bFinish ? 4 : bRaceCourse ? 20 : 6) == 0)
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

	// 113.3: two or three people wait at every bus stop, in front of its bench. Last, so that no other place in the draw moves
	for (const float D : BusStopCm)
	{
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const int32 Count = WLLife::Count(Rng.RandRange(2, 3), Life);
		for (int32 k = 0; k < Count; ++k)
		{
			const float Out = Rng.FRandRange(260.f, 285.f), Shift = Rng.FRandRange(-15.f, 15.f), Turn = Rng.FRandRange(-40.f, 40.f);
			const FVector Feet = P + Right * (RoadWidthM * 50.f + Out)
				+ FVector(Right.Y, -Right.X, 0.f) * ((k - (Count - 1) * 0.5f) * FMath::Min(100.f, 300.f / Count) + Shift) + FVector(0.f, 0.f, 11.f);
			Person(Feet, FRotator(0.f, (-Right).Rotation().Yaw + Turn, 0.f), 0.f, EPose::Stand);
			++People;
		}
	}

	// 125.5: people on the beaches and in the towns of the island coast, calm ones. Computed from the pure lists, because the
	// beach life and the towns are built after this. Knobs: WLCoast::BeachPeople and GroupsAwayM, the cull distance of the crowd
	if (bNetworkMode && Life > 0)
	{
		bSignHere = bHashSign = false;
		auto Calm = [&](const FVector& Feet, const FVector2D& Face, WLCrowd::ELoop Loop, bool bListener)
		{
			Person(Feet, FRotator(0.f, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Face.Y, Face.X))), 0.f), 0.f, EPose::Stand, false, LoopIndex(Loop), bListener);
			if (bAnimated)
			{
				Spectators.Last().bKeepLoop = true;
			}
		};
		TArray<FWLBeachProp> Lidos;
		int32 Clusters = 0, OnBeach = 0, InTowns = 0;
		CollectBeachProps(Lidos, Clusters);
		TSet<int32> Visited;
		for (const WLCoast::FPerson& Who : WLCoast::BeachPeople(Lidos))
		{
			const float Ground = LandscapeHeight(Who.At, TerrainB);
			if (Ground > 5.f && Ground < 210.f && FindNearest(Who.At).Distance > RoadWidthM * 50.f + 800.f)
			{
				Calm(FVector(Who.At, Ground), Who.Face, Who.Loop, Who.bListener);
				Visited.Add(Who.Cluster);
				++OnBeach;
			}
		}
		TMap<int32, int32> PerPlace;
		for (const WLCoast::FStrip& Strip : WLCoast::TownStrips(NetworkData.Edges, NetworkData.Places))
		{
			for (int32 i = 0; i < 2 * UE_ARRAY_COUNT(WLCoast::GroupsAwayM); ++i)
			{
				FTransform At;
				int32& Here = PerPlace.FindOrAdd(Strip.Place);
				const uint32 Hash = CrowdHash(static_cast<uint32>(Strip.Edge * 97 + i * 7 + Strip.Place));
				const int32 Count = 2 + static_cast<int32>(Hash % 2u);
				if (Here + Count > 12 || Hash % 5u == 0u
					|| !TownPavingAt(Strip, WLCoast::GroupsAwayM[i / 2], i % 2 ? 1.f : -1.f, WLCoast::GroupOutM, At))
				{
					continue;
				}
				// Two face each other along the street, a third looks on from the side of the houses
				const FVector Along = At.GetRotation().GetAxisX(), Out = At.GetRotation().GetAxisY() * (i % 2 ? 1.f : -1.f);
				for (int32 k = 0; k < Count; ++k)
				{
					const FVector Shift = k == 2 ? Out * 75.f : Along * (k ? 55.f : -55.f);
					const FVector Face = k == 2 ? -Out : Along * (k ? -1.f : 1.f);
					Calm(At.GetLocation() + Shift, FVector2D(Face), k == 2 ? WLCrowd::ELoop::Idle : WLCrowd::ELoop::Talk, k == 1);
				}
				KeepOut.Add(FVector(At.GetLocation().X, At.GetLocation().Y, 130.f));
				Here += Count;
				InTowns += Count;
			}
		}
		People += OnBeach + InTowns;
		UE_LOG(LogTemp, Display, TEXT("WL beach people: %d at %d lidos, %d in towns"), OnBeach, Visited.Num(), InTowns);
	}

	// 121.5: the people of the villages, on a random stream of their own. Small groups in front of the houses: half of them
	// talk in pairs, the others stand or wave, every fourth group is on its way along the street
	if (!StreetZones.IsEmpty())
	{
		FRandomStream VillageRng(Seed * 31 + 77);
		TArray<float> Squares;
		for (const FWLStreetZone& Zone : StreetZones)
		{
			if (Zone.Branch < 0)
			{
				Squares.Add((Zone.StartFraction + Zone.EndFraction) * 0.5f * Length);
			}
		}
		struct FStop { const USplineComponent* Path; int32 Branch; WLCrowd::FVillageSpot Spot; };
		TArray<FStop> Stops;
		for (const WLCrowd::FVillageSpot& Spot : WLCrowd::VillageSpots(Length, ManholeSections, Squares, VillageRng))
		{
			Stops.Add({ Spline, INDEX_NONE, Spot });
		}
		for (const FWLStreetZone& Zone : StreetZones)
		{
			if (const USplineComponent* Path = Zone.Branch >= 0 ? PathOf(Zone.Branch) : nullptr)
			{
				// First in line for the 80: the lap is long and would take them all
				Stops.Insert({ Path, Zone.Branch, { FMath::Lerp(Zone.StartFraction, Zone.EndFraction, 0.35f) * Path->GetSplineLength(), -1.f } }, 0);
				Stops.Insert({ Path, Zone.Branch, { FMath::Lerp(Zone.StartFraction, Zone.EndFraction, 0.6f) * Path->GetSplineLength(), 1.f } }, 0);
			}
		}
		bSignHere = bHashSign = false; // no placards
		int32 Villagers = 0, VillageGroups = 0;
		for (const FStop& Stop : Stops)
		{
			const int32 Drawn = VillageRng.RandRange(1, 3);
			const float Out = VillageRng.FRandRange(160.f, 230.f), Kind = VillageRng.FRand();
			const float D = Stop.Spot.Cm;
			const FVector P = Stop.Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = Stop.Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FVector Forward(Right.Y, -Right.X, 0.f);
			const FVector Middle = P + Right * Stop.Spot.Side * (RoadWidthM * 50.f + Out);
			const bool bLap = Stop.Branch == INDEX_NONE;
			const bool bWalkers = VillageGroups % 4 == 3;
			const float Around = bWalkers ? WLCrowd::WalkAlongCm + 100.f : 200.f;
			if (Villagers >= 80 || Life <= 0
				|| (bLap && (IsInBridge(D) || IsInTunnel(D) || NearGate(D, Around + 100.f)))
				|| (!bLap && FindNearest(FVector2D(Middle)).Distance < RoadWidthM * 50.f + 300.f)
				|| NearBranch(Middle, RoadWidthM * 50.f + 300.f, Stop.Branch, RoadWidthM * 50.f)
				|| LandscapeHeight(FVector2D(Middle), TerrainB) < P.Z - 75.f
				|| KeepOut.ContainsByPredicate([&](const FVector& K) { return FVector2D::Distance(FVector2D(K), FVector2D(Middle)) < K.Z + 100.f; }))
			{
				continue;
			}
			const int32 Count = FMath::Min(WLLife::Count(Drawn, Life), 4);
			const bool bPair = !bWalkers && Count >= 2 && Kind < 0.7f;
			for (int32 k = 0; k < Count; ++k)
			{
				const float Turn = VillageRng.FRandRange(-20.f, 20.f), Deep = VillageRng.FRandRange(0.f, 30.f);
				const bool bTalks = bPair && k < 2;
				FVector Feet = Middle + Forward * (k - (Count - 1) * 0.5f) * 90.f + Right * Stop.Spot.Side * (bTalks ? 0.f : Deep);
				const float RoadZ = Stop.Path->GetLocationAtDistanceAlongSpline(D + FVector::DotProduct(Feet - P, Forward), ESplineCoordinateSpace::Local).Z;
				Feet.Z = FMath::Max(LandscapeHeight(FVector2D(Feet), TerrainB), RoadZ - 6.f); // verge or yard
				const float Yaw = bWalkers ? Forward.Rotation().Yaw : bTalks ? Forward.Rotation().Yaw + (k == 0 ? 0.f : 180.f) + Turn * 0.5f
					: (-Right * Stop.Spot.Side).Rotation().Yaw + Turn;
				Person(Feet, FRotator(0.f, Yaw, 0.f), 0.f, bWalkers ? EPose::Walk : !bTalks && Kind > 0.85f ? EPose::Wave : EPose::Stand, bWalkers,
					bTalks ? LoopIndex(WLCrowd::ELoop::Talk) : INDEX_NONE, bTalks && k == 1);
				if (bAnimated && bWalkers)
				{
					Spectators.Last().WalkDir = Forward;
					Spectators.Last().WalkGroup = WalkGroups;
				}
				++Villagers;
			}
			WalkGroups += bWalkers ? 1 : 0;
			++VillageGroups;
			KeepOut.Add(FVector(Middle.X, Middle.Y, Around));
		}
		UE_LOG(LogTemp, Display, TEXT("WL villagers: %d in %d groups"), Villagers, VillageGroups);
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
		// 110.2: a few centimetres of bounce need no new shadow every frame; hiding an instance still counts
		Comp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Rigid;
		Comp->SetNumCustomDataFloats(5); // phase, jump, brightness jitter, head shape, sway
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		for (const FPart& Part : ByMesh.Value)
		{
			const int32 Index = Comp->AddInstance(Part.Transform);
			Comp->SetCustomData(Index, { Part.Phase, Part.Jump, Part.Shade, Part.Head, Part.Sway });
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
		UMaterialInterface* PhoneMaterial = ColorMaterial(FLinearColor(0.02f, 0.02f, 0.025f), 0.25f);
		for (int32 i = 0; i < WLCrowd::PoolSize; ++i)
		{
			// 110.2: the phone of the photo loop hangs on the road like the cards; MoveCrowd puts it between the hands
			UStaticMeshComponent* Phone = AddBox(FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.009f, 0.155f, 0.075f),
				PhoneMaterial);
			Phone->SetCastShadow(false);
			Phone->SetVisibility(false);
			CrowdPhones.Add(Phone);
			USkeletalMeshComponent* Figure = NewObject<USkeletalMeshComponent>(this, NAME_None, RF_Transient);
			Figure->SetupAttachment(RootComponent);
			Figure->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Figure->SetVisibility(false, true);
			// Tick only while the figure stands near the rider (UpdateCrowd switches it on and off)
			Figure->PrimaryComponentTick.bCanEverTick = true;
			Figure->PrimaryComponentTick.bStartWithTickEnabled = false;
			Figure->SetAnimInstanceClass(UWLCrowdAnim::StaticClass());
			Figure->RegisterComponent();
			CrowdPool.Add(Figure);
		}
	}
	// For the log: how far the pool reaches at the densest spot of the lap
	float LeastReachCm = WLCrowd::ReachCm;
	if (CrowdPlaces.Num() > 0 && Length > 0.f)
	{
		TArray<FVector> Probes;
		for (float D = 0.f; D < Length; D += 10000.f)
		{
			Probes.Add(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
		}
		LeastReachCm = WLCrowd::HandOverCm(CrowdPlaces, Probes);
	}
	UE_LOG(LogTemp, Display, TEXT("WL spectators: %d in %d groups %s (first at %.1f km), %d flags, %d placards (%d raised, %d chest), %d pedestrians, %d talking pairs, pool at %.0f m"),
		People, Groups, bRaceCourse ? TEXT("around the whole circuit") : TEXT("at climbs"), FirstKm, Flags.Num(), Signs, RaisedSigns,
		Signs - RaisedSigns, Walkers, Pairs, LeastReachCm / 100.f);
	if (!PlacardKm.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("WL placards: first at %s km"), *FString::Join(PlacardKm, TEXT(", ")));
	}
}

int32 AWLRoad::CrowdReaction(int32 Place, const FVector& Player, const FVector& Forward) const
{
	// Dev: -wlcrowdloop=photo shows one loop on every standing figure without a card (screenshots)
	static const int32 DevLoop = []
	{
		FString Name;
		FParse::Value(FCommandLine::Get(), TEXT("wlcrowdloop="), Name);
		return MakeArrayView(CrowdLoopNames).IndexOfByPredicate([&](const TCHAR* Loop) { return Name == Loop; });
	}();
	const WLCrowd::ELoop Own = static_cast<WLCrowd::ELoop>(Spectators[Place].Loop);
	if (DevLoop != INDEX_NONE && Own != WLCrowd::ELoop::Hold && Own != WLCrowd::ELoop::SignUp && Own != WLCrowd::ELoop::Walk
		&& Own != WLCrowd::ELoop::Talk)
	{
		return DevLoop;
	}
	if (Spectators[Place].bKeepLoop) // 113.3
	{
		return LoopIndex(Own);
	}
	const uint32 Hash = CrowdHash(static_cast<uint32>(Place) ^ 0x4EACu);
	return LoopIndex(WLCrowd::ReactLoop(Own,
		FVector::DotProduct(Spectators[Place].Transform.GetLocation() - Player, Forward) + WLCrowd::ReactJitterCm(Hash),
		bRaceCourse, Hash));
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
		// 113.1: measured where the rider is. With the crowd in peaks one value for the whole lap is wrong everywhere: the
		// mean kept passed figures 30 m behind the rider at the finish, the least one let walkers step on the spot elsewhere
		CrowdReachGoalCm = WLCrowd::HandOverCm(CrowdPlaces, MakeArrayView(Player, 1));
		CrowdReachCm = CrowdReachCm > 0.f ? CrowdReachCm : CrowdReachGoalCm;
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
		// WalkAlongCm. While the reach still glides down into a denser crowd, the place waits a few matches
		// for its twin. Below medium detail there is no walker left to wait for, so it goes at once
		// 96.4: a standing figure likewise waits until it has turned back to its baked heading, or its body would
		// snap by up to 35 deg where the local pool edge lies inside the fade's horizon; 110.2: its head too
		const UWLCrowdAnim* Turned = Cast<UWLCrowdAnim>(CrowdPool[Slot]->GetAnimInstance());
		if (Player && WLDetail::Get() >= 2 && (Back.bWalk ? CrowdWalkFade(Back.Transform.GetLocation(), *Player) > 0.f
			: FMath::Abs(CrowdYaw[Slot]) > 0.2f || (Turned && FMath::Abs(Turned->LookYaw) > 1.f)))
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
		CrowdPhones[Slot]->SetVisibility(false);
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
		// start straight in the loop the rider's distance asks for; one baked mid-gesture starts in its own loop and
		// fades from there (MoveCrowd)
		const WLCrowd::ELoop Base = static_cast<WLCrowd::ELoop>(Spectator.Loop);
		UAnimSequence* Loop = CrowdLoops[Spectator.Figure * CrowdLoopCount
			+ (Spectator.Start == WLCrowd::EStart::Rest && Player ? CrowdReaction(Place, *Player, Forward) : LoopIndex(Base))];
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
		// 96.2: the listener of a talking pair stands right after its speaker and plays at the speaker's rate, or
		// the two drift into talking at once within a few seconds
		const int32 RatePlace = Spectator.Start == WLCrowd::EStart::Listener ? Place - 1 : Place;
		// 96.4: the phase of the base loop: a chest card that goes up at once starts in Hold's window, which is
		// SignUp's frame 0 as well, not at the raised pose SignUp's own start would pick
		// 110.2: asked for here and never kept: a new skeletal mesh brings a new anim instance
		if (UWLCrowdAnim* Anim = Cast<UWLCrowdAnim>(Figure->GetAnimInstance()))
		{
			Anim->StartLoop(Loop, WLCrowd::StartPhase(Base, Spectator.Start, CrowdHash(static_cast<uint32>(Place) ^ 0x5EA7u))
				* Loop->GetPlayLength(), 0.85f + 0.3f * FMath::Frac(RatePlace * 0.618f));
		}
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
	// 96.4: plus the loop switches (MoveCrowd), counted rather than logged one by one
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
	// that steps back in stands there, so the swap is a step rather than a jump. CrowdReachCm
	// follows the pool's edge with a delay, which is why UpdateCrowd waits for this to reach 0 before it gives a place up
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
	CrowdReachCm = FMath::FInterpTo(CrowdReachCm, CrowdReachGoalCm, DeltaSeconds, 1.f); // about a second
	static const FName GripL(TEXT("ik_grip_l")), GripR(TEXT("ik_grip_r"));
	for (int32 Slot = 0; Slot < CrowdPool.Num(); ++Slot)
	{
		const int32 Place = CrowdShown[Slot];
		if (!Spectators.IsValidIndex(Place))
		{
			continue;
		}
		// 96.4: a standing figure (not a walker, not a talking pair) reacts to the rider: it cross-fades to the loop
		// ReactLoop asks for (110.2: at once, not at the seam of its loop) and turns body and head towards the rider
		const FWSpectator& Stand = Spectators[Place];
		USkeletalMeshComponent* StandFigure = CrowdPool[Slot];
		UWLCrowdAnim* Anim = Cast<UWLCrowdAnim>(StandFigure->GetAnimInstance());
		if (!Anim)
		{
			continue;
		}
		const int32 FirstLoop = Stand.Figure * CrowdLoopCount;
		// The loop that really plays: a stand-in is found under its own, smaller index
		const auto PlayingLoop = [&]
		{
			int32 Index = 0;
			while (Index < CrowdLoopCount - 1 && CrowdLoops[FirstLoop + Index] != Anim->Playing())
			{
				++Index;
			}
			return static_cast<WLCrowd::ELoop>(Index);
		};
		// The cross-street pedestrians stride in place without bWalk; they keep their heading too
		if (!Stand.bWalk && Stand.Loop != LoopIndex(WLCrowd::ELoop::Talk) && Stand.Loop != LoopIndex(WLCrowd::ELoop::Walk))
		{
			const int32 WantIndex = CrowdReaction(Place, *Player, Forward);
			UAnimSequence* Want = CrowdLoops[FirstLoop + WantIndex];
			if (Anim->Playing() != Want && Anim->FadeTo(Want, Want->GetPlayLength()
				* WLCrowd::EnterPhase(PlayingLoop(), static_cast<WLCrowd::ELoop>(WantIndex), Anim->Phase())))
			{
				++CrowdSwitches;
			}
			// The body turns towards the rider, faded to the baked heading at the pool edge; BaseYaw carries
			// FigureYawOffset once, the angle to the rider is taken from the facing without it
			const FVector Place3 = Stand.Transform.GetLocation();
			const float BaseYaw = Stand.Transform.Rotator().Yaw;
			const float ToRider = FMath::RadiansToDegrees(FMath::Atan2(Player->Y - Place3.Y, Player->X - Place3.X));
			const float Fade = CrowdWalkFade(Place3, *Player);
			const float Target = WLCrowd::WatchYaw(BaseYaw - FigureYawOffset, ToRider, Fade);
			if (FMath::Abs(Target - CrowdYaw[Slot]) > 0.2f)
			{
				CrowdYaw[Slot] = WLCrowd::Approach(CrowdYaw[Slot], Target, DeltaSeconds);
				FTransform Turned = Stand.Transform;
				Turned.SetRotation(FRotator(0.f, BaseYaw + CrowdYaw[Slot], 0.f).Quaternion());
				StandFigure->SetRelativeTransform(Turned);
			}
			// 110.2: the head goes on where the body stops
			Anim->LookYaw = WLCrowd::Approach(Anim->LookYaw, WLCrowd::WatchYaw(BaseYaw - FigureYawOffset + CrowdYaw[Slot],
				ToRider, Fade, WLCrowd::LookMaxDeg(PlayingLoop())), DeltaSeconds, WLCrowd::LookDegPerS);
		}
		// 96.3: a sign holder's card follows its hands, and so does the phone of the photo loop (110.2). Not in the first
		// tenth of a second after the take: the pool figure still shows the pose of its previous place until its
		// animation has run once, and the card would flick there and back; the baked card stands where the loop
		// starts, so it waits in the right spot
		if (!Stand.bWalk)
		{
			CrowdFadeIn[Slot] += DeltaSeconds; // no walker, so the walk's fade-in clock is free
			UStaticMeshComponent* Card = Stand.Card;
			UStaticMeshComponent* Phone = CrowdPhones[Slot];
			// Also while the photo loop fades out: the hands part first, then PhoneShown hides it
			const bool bPhoto = Anim->Shows(CrowdLoops[Stand.Figure * CrowdLoopCount + LoopIndex(WLCrowd::ELoop::Photo)]);
			bool bPhone = false;
			if ((Card || bPhoto) && CrowdFadeIn[Slot] > 0.1f && StandFigure->DoesSocketExist(GripL) && StandFigure->DoesSocketExist(GripR))
			{
				// ponytail: the socket read can be one frame old (<= 1 cm at pump speed); AddTickPrerequisiteComponent(Figure) if a shot shows lag
				const FVector Facing = GetActorTransform().TransformVectorNoScale(
					FRotator(0.f, StandFigure->GetRelativeRotation().Yaw - FigureYawOffset, 0.f).Vector());
				const FVector L = StandFigure->GetSocketLocation(GripL), R = StandFigure->GetSocketLocation(GripR);
				// The grips' height over the feet (the figure's origin) in figure metres
				const float HandsUp = ((L.Z + R.Z) * 0.5f - StandFigure->GetComponentLocation().Z) / (100.f * StandFigure->GetComponentScale().Z);
				const float HeightM = CrowdHeights[Stand.Figure];
				if (Card)
				{
					Card->SetWorldTransform(WLCrowd::CardPose(L, R, Facing, Card->GetComponentScale(),
						WLCrowd::CardLift(HandsUp, HeightM) * 100.f));
				}
				bPhone = bPhoto && WLCrowd::PhoneShown(FVector::Dist(L, R), HandsUp, HeightM);
				if (bPhone)
				{
					Phone->SetWorldTransform(WLCrowd::CardPose(L, R, Facing, Phone->GetComponentScale()));
				}
			}
			Phone->SetVisibility(bPhone); // returns early when nothing changes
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
		if (CrowdWalkTime[Slot] >= StopS && Anim->Playing() == CrowdLoops[FirstLoop + LoopIndex(WLCrowd::ELoop::Walk)])
		{
			// Own offset, or the whole group would talk in step
			UAnimSequence* Talk = CrowdLoops[FirstLoop + LoopIndex(WLCrowd::ELoop::Talk)];
			Anim->FadeTo(Talk, FMath::Frac(Place * 0.37f) * Talk->GetPlayLength());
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
	// Advertising board: panel on two posts, on both sides every 24 m. 113.1: printed, one instance of M_RaceBoard per
	// tile of the 2 x 4 atlas (make_race_boards.py); without the material plain in the same four colours
	TArray<UMaterialInterface*> Boards;
	constexpr int32 RaceBoardCols = 2, RaceBoardRows = 4;
	if (UMaterialInterface* Print = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_RaceBoard.M_RaceBoard"),
		nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		for (int32 Tile = 0; Tile < RaceBoardCols * RaceBoardRows; ++Tile)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Print, this);
			Mid->SetScalarParameterValue(TEXT("TileX"), static_cast<float>(Tile % RaceBoardCols));
			Mid->SetScalarParameterValue(TEXT("TileY"), static_cast<float>(Tile / RaceBoardCols));
			Boards.Add(Mid);
		}
	}
	else
	{
		UE_LOG(LogTemp, Display, TEXT("WL race banners: M_RaceBoard missing, boards stay plain (run Scripts/make_race_boards.py, Scripts/import_assets.py and Scripts/setup_materials.py)"));
		for (const FLinearColor& Color : { FLinearColor(0.004f, 0.009f, 0.021f), FLinearColor(0.73f, 0.054f, 0.f),
			FLinearColor(0.9f, 0.9f, 0.92f), FLinearColor(0.f, 0.107f, 0.138f) })
		{
			Boards.Add(ColorMaterial(Color, 0.60f));
		}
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
			if (NeedsGuardRail(D, Side) || NearBranch(Spot, RoadWidthM * 50.f + 500.f) || TerrainHeight(FVector2D(Spot)) < P.Z - 60.f
				|| NearTransit(Spot, 260.f)) // 113.4: half a board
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
	// 113.1: crowd barriers along the finish, 5 m of printed cloth over two of them. They stand on the kerb, 14 cm off the
	// asphalt with 24 cm feet: the crowd starts at 1 m, the gate posts at 60 cm and the street lamps at 30 cm
	int32 Barriers = 0;
	const int32 Sections = bSidewalks ? FMath::FloorToInt32((WLCrowd::FinishBeforeCm + WLCrowd::FinishAfterCm) / 500.f) : 0;
	for (int32 i = 0; i < Sections; ++i)
	{
		const float D = FMath::Fmod(Length - WLCrowd::FinishBeforeCm + (i + 0.5f) * 500.f, Length);
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 300.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Foot = P + Right * Side * (RoadWidthM * 50.f + 14.f) + FVector(0.f, 0.f, 14.f); // top of the kerb
			// Open where a side path leaves, as the sidewalk is
			if (NearBranch(Foot, RoadWidthM * 50.f + 650.f))
			{
				continue;
			}
			// The same sponsor over 20 m, the other side four tiles on. The cloth hangs on the road side of the frame
			UMaterialInterface* Cloth = Boards[(i / 4 + (Side > 0.f ? 0 : 4)) % Boards.Num()];
			Parts.FindOrAdd(Cloth).Add(FTransform(Rot, Foot - Right * Side * 3.f + FVector(0.f, 0.f, 60.f), FVector(4.96f, 0.02f, 0.9f)));
			TArray<FTransform>& Frame = Parts.FindOrAdd(Legs);
			Frame.Add(FTransform(Rot, Foot + FVector(0.f, 0.f, 110.f), FVector(4.96f, 0.04f, 0.04f)));
			for (const float Post : { -240.f, -10.f, 10.f, 240.f })
			{
				const FVector At = Foot + Rot.RotateVector(FVector(Post, 0.f, 0.f));
				Frame.Add(FTransform(Rot, At + FVector(0.f, 0.f, 55.f), FVector(0.04f, 0.04f, 1.1f)));
				Frame.Add(FTransform(Rot, At + FVector(0.f, 0.f, 1.f), FVector(0.05f, 0.24f, 0.05f)));
			}
			Barriers += 2;
		}
	}
	AddCubeParts(this, RootComponent, CubeMesh, Parts, true);
	UE_LOG(LogTemp, Display, TEXT("WL race banners: %d boards at %.1f km, %d barriers at the finish"), Banners, Length / 100000.f, Barriers);
}

void AWLRoad::AddBirds()
{
	// 104.18: a network has one spline per edge; the flocks spread over their whole length instead of
	// circling edge 0 only
	TArray<USplineComponent*> Lines;
	if (bNetworkMode)
	{
		Lines.Add(Spline);
		for (const TObjectPtr<USplineComponent>& Branch : BranchSplines)
		{
			if (Branch)
			{
				Lines.Add(Branch);
			}
		}
	}
	else
	{
		Lines.Add(Spline);
	}
	float Length = 0.f;
	for (USplineComponent* Line : Lines)
	{
		Length += Line->GetSplineLength();
	}
	const FBox2D TerrainB = LandscapeBounds(); // 81.3: the flock hangs over the baked surface
	FRandomStream Rng(Seed * 31 + 13);
	UMaterialInterface* Feathers = ColorMaterial(BirdColor, 0.8f);
	// 125.5: the island coast has gulls (make_coast_props.py); without the models the boxes of the other worlds
	UStaticMesh* GullBody = bNetworkMode ? WildProp(TEXT("gull_body")) : nullptr;
	UStaticMesh* GullWing = GullBody ? WildProp(TEXT("gull_wing")) : nullptr;
	GullBody = GullWing ? GullBody : nullptr;
	TArray<UMaterialInterface*> DroneLights; // 117.4
	for (int32 i = 0; bNeonWorld && i < WLNeon::Colors; ++i)
	{
		DroneLights.Add(NeonPaint(this, WLNeon::Palette[i], 5.f));
	}
	// 23.5: liveliness changes the number of flocks; a world without birds stays without. 75.3: fixed places
	// take the place of the even spread; a livelier world circles a second flock over the first ones
	const int32 Normal = BirdFractions.IsEmpty() ? BirdFlocks : BirdFractions.Num();
	const int32 Flocks = Normal > 0 ? WLLife::Count(Normal, WLLife::Get()) : 0;
	for (int32 Flock = 0; Flock < Flocks; ++Flock)
	{
		float D = BirdFractions.IsEmpty() ? (Flock + 0.5f) / Flocks * Length
			: FMath::Frac(BirdFractions[Flock % BirdFractions.Num()]) * Length;
		USplineComponent* Line = Lines[0];
		for (USplineComponent* Candidate : Lines)
		{
			const float CandidateLength = Candidate->GetSplineLength();
			if (D <= CandidateLength)
			{
				Line = Candidate;
				break;
			}
			D -= CandidateLength;
		}
		FVector Center = Line->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Line->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * Rng.FRandRange(-8000.f, 8000.f);
		const float Up = Rng.FRandRange(3500.f, 6000.f);
		Center.Z = !GullBody ? LandscapeHeight(FVector2D(Center), TerrainB) + Up // 125.5: gulls fly low over the water and the road
			: FMath::Max(LandscapeHeight(FVector2D(Center), TerrainB), 0.f) + FMath::GetMappedRangeValueClamped(FVector2f(3500.f, 6000.f), FVector2f(1700.f, 2500.f), Up);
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
			if (bNeonWorld) // 117.4: nobody sees pigeons at night: drones, a dark body with a bar of light, lower and slower
			{
				Bird.Center.Z -= 1300.f;
				Bird.Speed *= 0.5f;
				for (int32 Part = 0; Part < 2; ++Part)
				{
					Bird.Wings[Part] = AddBox(Bird.Center, FRotator::ZeroRotator, Part ? FVector(0.4f, 0.06f, 0.05f) : FVector(0.5f, 0.5f, 0.12f),
						Part ? DroneLights[k % WLNeon::Colors] : Feathers);
					Bird.Wings[Part]->SetCastShadow(false);
				}
				continue;
			}
			if (GullBody)
			{
				Bird.Speed *= 0.7f;
				auto Part = [&](UStaticMesh* Mesh, float Mirror)
				{
					UStaticMeshComponent* Comp = AddBox(Bird.Center, FRotator::ZeroRotator, FVector(1.f, Mirror, 1.f), Feathers);
					Comp->SetStaticMesh(Mesh);
					Comp->EmptyOverrideMaterials();
					Comp->SetCullDistance(30000.f);
					Comp->SetCastShadow(false);
					return Comp;
				};
				Bird.Body = Part(GullBody, 1.f);
				Bird.Wings[0] = Part(GullWing, -1.f); // the model is the right wing
				Bird.Wings[1] = Part(GullWing, 1.f);
				continue;
			}
			for (UStaticMeshComponent*& Wing : Bird.Wings)
			{
				Wing = AddBox(Bird.Center, FRotator::ZeroRotator, FVector(0.14f, 0.4f, 0.02f), Feathers);
				Wing->SetCastShadow(false);
			}
		}
	}
	// 120.1: birds of prey on a stream of their own, so the flocks stay where they are
	FRandomStream RaptorRng(Seed * 31 + 14);
	// 123.4: in the Desert three vultures over every place, one mesh each
	UStaticMesh* Vulture = AnimalSet == 2 && !RaptorFractions.IsEmpty()
		? LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Desert/Models/vulture/StaticMeshes/vulture.vulture")) : nullptr;
	for (int32 i = 0; Vulture && i < RaptorFractions.Num() * 3; ++i)
	{
		FBird& Bird = Birds.AddDefaulted_GetRef();
		Bird.Center = Spline->GetLocationAtDistanceAlongSpline(FMath::Frac(RaptorFractions[i / 3]) * Spline->GetSplineLength(), ESplineCoordinateSpace::Local);
		Bird.Center.Z = LandscapeHeight(FVector2D(Bird.Center), TerrainB) + 5500.f + 1300.f * (i % 3);
		Bird.Radius = 4500.f + 1500.f * (i % 3);
		Bird.Speed = 0.12f - 0.015f * (i % 3);
		Bird.Phase = RaptorRng.FRandRange(0.f, UE_TWO_PI);
		Bird.bGlide = true;
		Bird.Wings[0] = AddBox(Bird.Center, FRotator::ZeroRotator, FVector::OneVector, static_cast<UMaterialInterface*>(nullptr));
		Bird.Wings[0]->EmptyOverrideMaterials();
		Bird.Wings[0]->SetStaticMesh(Vulture);
		Bird.Wings[0]->SetCullDistance(60000.f);
		Bird.Wings[0]->SetCastShadow(false);
		Bird.Wings[1] = nullptr;
	}
	UMaterialInterface* Brown = RaptorFractions.IsEmpty() ? nullptr : ColorMaterial(FLinearColor(0.05f, 0.03f, 0.02f), 0.8f);
	for (const float Fraction : Vulture ? TArray<float>() : RaptorFractions)
	{
		FBird& Bird = Birds.AddDefaulted_GetRef();
		Bird.Center = Spline->GetLocationAtDistanceAlongSpline(FMath::Frac(Fraction) * Spline->GetSplineLength(), ESplineCoordinateSpace::Local);
		Bird.Center.Z = LandscapeHeight(FVector2D(Bird.Center), TerrainB) + 7000.f;
		Bird.Radius = 4500.f;
		Bird.Speed = 0.12f;
		Bird.Phase = RaptorRng.FRandRange(0.f, UE_TWO_PI);
		Bird.bGlide = true;
		Bird.WingCm = 50.f;
		for (UStaticMeshComponent*& Wing : Bird.Wings)
		{
			Wing = AddBox(Bird.Center, FRotator::ZeroRotator, FVector(0.35f, 1.f, 0.03f), Brown);
			Wing->SetCullDistance(40000.f);
			Wing->SetCastShadow(false);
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
		InstancePaint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_CarPaint.M_CarPaint"), nullptr, LOAD_NoWarn | LOAD_Quiet);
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
				Car.HalfWidthCm = VehicleMeshes[Model]->GetBounds().BoxExtent.Y;
			}
		}
	}
	if (bNeonWorld) // 117.2: the car models have no lamp slot (one texture for all), so two cubes each at bow and stern
	{
		for (int32 End = 0; End < 2; ++End)
		{
			UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Comp->SetStaticMesh(CubeMesh);
			Comp->SetMaterial(0, NeonPaint(this, End == 0 ? FLinearColor(0.85f, 0.93f, 1.f) : FLinearColor(1.f, 0.03f, 0.02f), 5.f));
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetCullDistances(20000, 25000); // like the cars
			Comp->SetupAttachment(RootComponent);
			Comp->RegisterComponent();
			CarLightPlaces[End].Init(FTransform::Identity, Cars.Num() * 2); // PoseLife places them at the end of Build
			Comp->AddInstances(CarLightPlaces[End], false);
			CarLights[End] = Comp;
		}
	}
}

// 125.5: cars on the paving of the network towns, beyond the tables and the people: one every 35 to 60 m, 20 cm clear of the
// asphalt, at most 60. White, grey, blue and red; no taxi, no bus. Knob: MaxCars
void AWLRoad::AddTownCars()
{
	constexpr int32 MaxCars = 60;
	if (!bNetworkMode || !ReadyVehicles() || !InstancePaint)
	{
		return;
	}
	static const FLinearColor Colors[] = { FLinearColor(0.75f, 0.75f, 0.75f), FLinearColor(0.2f, 0.21f, 0.22f), FLinearColor(0.02f, 0.07f, 0.22f),
		FLinearColor(0.35f, 0.02f, 0.02f), FLinearColor(0.75f, 0.75f, 0.75f) };
	FRandomStream Rng(Seed * 31 + 125);
	TMap<int32, TArray<FTransform>> Places;
	TMap<int32, TArray<FLinearColor>> Paints;
	int32 Parked = 0;
	for (const WLCoast::FStrip& Strip : WLCoast::TownStrips(NetworkData.Edges, NetworkData.Places))
	{
		for (const float Side : { -1.f, 1.f })
		{
			for (float Away = WLCoast::CarsFromM + Rng.FRandRange(0.f, 25.f); Away < Strip.LengthM - 5.f && Parked < WLLife::Count(MaxCars, WLLife::Get()); Away += Rng.FRandRange(35.f, 60.f))
			{
				const int32 Model = Rng.RandRange(0, CarModels - 1), Paint = Rng.RandRange(0, UE_ARRAY_COUNT(Colors) - 1);
				const float Wide = VehicleMeshes[Model]->GetBounds().BoxExtent.Y * 0.02f;
				FTransform At;
				// A model with a paint of its own (taxi, police) stays out; lamp posts and benches stand behind the cars
				if (ModelPaints[Model] || VehicleMeshes[Model]->GetMaterialIndex(TEXT("Paint")) == INDEX_NONE
					|| !TownPavingAt(Strip, Away, Side, 0.2f + 0.5f * Wide, At) || NearJunction(At.GetLocation(), RoadWidthM * 50.f + 1000.f))
				{
					continue;
				}
				// On the right one parks in the direction of the road, on the left facing it
				Places.FindOrAdd(Model).Add(FTransform(FRotator(0.f, At.Rotator().Yaw + (Side < 0.f ? 180.f : 0.f), 0.f), At.GetLocation()));
				Paints.FindOrAdd(Model).Add(Colors[Paint]);
				KeepOut.Add(FVector(At.GetLocation().X, At.GetLocation().Y, 240.f));
				++Parked;
			}
		}
	}
	for (const TPair<int32, TArray<FTransform>>& Pair : Places)
	{
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		DressVehicle(Comp, Pair.Key, InstancePaint);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCullDistances(20000, 25000);
		Comp->SetNumCustomDataFloats(3); // the paint
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		Comp->AddInstances(Pair.Value, false);
		const TArray<FLinearColor>& Own = Paints[Pair.Key];
		for (int32 i = 0; i < Own.Num(); ++i)
		{
			Comp->SetCustomData(i, { Own[i].R, Own[i].G, Own[i].B });
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL town cars: %d in %d components"), Parked, Places.Num());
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
	// 113.4: one HISM per model, the paint comes from the instance data (M_CarPaint, the look of M_Color): 9 components with
	// 45 mesh sections instead of 89 with 445, in the same eleven colours. Without the material (setup_materials.py not
	// run yet) one HISM per model and paint as before
	struct FParked { TArray<FTransform> Places; TArray<int32> Paints; };
	TMap<TPair<int32, UMaterialInterface*>, FParked> Spots;
	int32 Parked = 0;
	// 23.6: a spot every 11 m (a van is 5.0 m), 65 % of them taken on normal; 23.5 scales that with the liveliness
	for (float D = 0.f; D < Length; D += 1100.f)
	{
		if (Rng.FRand() < 1.f - FMath::Min(0.65f * WLLife::Factor(Life), 0.95f) || IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1500.f)
			|| (bRaceCourse && WLCrowd::InFinish(D, Length))) // 113.1: the finish straight is cleared
		{
			continue;
		}
		// 117.1: cars by quarter; the random number is drawn in Neon alone, so the City keeps its layout
		if (bNeonWorld && Rng.FRand() >= WLNeon::ParkedShare(WLNeon::Quarter(D / Length, NeonQuarters)))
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
				|| (Side > 0.f && NearTransit(Spot, 1000.f)) // 113.3: the bus has room to pull in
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
			FParked& Row = Spots.FindOrAdd({ Model, bOwnPaint ? nullptr : InstancePaint ? InstancePaint.Get() : Paint });
			Row.Places.Add(FTransform(Park, Spot));
			Row.Paints.Add(CarPaints.IndexOfByKey(Paint));
			++Parked;
		}
	}
	for (const TPair<TPair<int32, UMaterialInterface*>, FParked>& Pair : Spots)
	{
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		DressVehicle(Comp, Pair.Key.Key, Pair.Key.Value);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCullDistances(20000.f, 25000.f);
		Comp->SetNumCustomDataFloats(3); // the paint
		Comp->SetupAttachment(RootComponent);
		Comp->RegisterComponent();
		Comp->AddInstances(Pair.Value.Places, false);
		for (int32 i = 0; i < Pair.Value.Paints.Num(); ++i)
		{
			const FLinearColor& Color = CarColors[Pair.Value.Paints[i]];
			Comp->SetCustomData(i, { Color.R, Color.G, Color.B });
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL parked cars: %d in %d components"), Parked, Spots.Num());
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
		if (!AddCaravans()) // 123.4
		{
			Plan(Caravan, 4);
		}
		Plan(LizardCross, 10);
	}
	for (int32 i = Spots.Num() - 1; i > 0; --i)
	{
		Spots.Swap(i, Rng.RandRange(0, i));
	}
	const float Half = RoadWidthM * 50.f;
	// 94.11: -wlcamels=<km> puts one caravan right beside that kilometre and close to the road, so the desert clip
	// of the demo has the camels in sight from its first frame; the world's own caravans stand wherever their
	// random slot falls, and the box camels walk a 60 x 30 m loop there
	float CamelsKm = -1.f;
	FParse::Value(FCommandLine::Get(), TEXT("wlcamels="), CamelsKm);
	bool bCamelsPlaced = false;
	if (CamelsKm >= 0.f && !CamelBodies)
	{
		UE_LOG(LogTemp, Display, TEXT("WL animals: -wlcamels puts a caravan at %.2f km"), CamelsKm);
	}
	int32 Paths = 0;
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		const ESpot Spot = Spots[i];
		const bool bCross = Spot >= MonkeyCross;
		const bool bDevCamels = CamelsKm >= 0.f && Spot == Caravan && !bCamelsPlaced;
		const float Side = bDevCamels ? 1.f : (Rng.FRand() < 0.5f ? -1.f : 1.f);
		// Path center off the road center (cm) and its half axes along and across the road; crossers and macaws
		// are centered on the road
		const float Out = bDevCamels ? Half + 500.f
			: Spot == Troop ? Half + 300.f : Spot == Caravan ? Half + 800.f + WLAnimals::CamelSideCm : 0.f;
		// The -wlcamels caravan stands as a small group right by the road (a camel walks a 60 x 30 m loop otherwise,
		// which can put the whole group out of a close camera); standing still reads as a rest on the track
		const float Along = bDevCamels ? 400.f : Spot == Troop ? 300.f : Spot == Macaws ? 1200.f : Spot == Caravan ? WLAnimals::CamelAlongCm : 0.f;
		const float Across = bDevCamels ? 400.f : Spot == Troop ? 150.f : Spot == Macaws ? Half + 200.f : Spot == Caravan ? WLAnimals::CamelSideCm : Half + 300.f;
		const float Reach = FMath::Max(Along, Across);
		// The even spot or up to nine 40 m further on, until the path is clear of the start, gates, bridges, tunnels,
		// the river, a drop beside the road, other legs of the lap, side paths and whatever keeps the decor out.
		// Snakes and lizards pass under a guard rail's beam, a monkey would stand in it.
		float D = -1.f;
		FVector P, Right, Forward, Center;
		for (int32 Try = 0; Try < 10 && D < 0.f; ++Try)
		{
			const float At = bDevCamels ? FMath::Clamp(CamelsKm * 100000.f, 4000.f, Length - 4000.f)
				: FMath::Fmod((i + 0.5f) / Spots.Num() * Length + Try * 4000.f, Length);
			P = Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
			Right = Spline->GetRightVectorAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			Forward = FVector(Right.Y, -Right.X, 0.f);
			Center = P + Right * Side * Out;
			// ponytail: the forced caravan skips every clearance test (gate, bridge, tunnel, junction, keep-out) and
			// does not draw Side from the random stream — a demo flag for one kilometre, not a world feature
			bool bClear = bDevCamels || (FMath::Min(At, Length - At) > Reach + 2000.f && !NearGate(At, Reach + 300.f)
				&& !IsInBridge(At, Reach + 200.f) && !IsInTunnel(At - Reach) && !IsInTunnel(At) && !IsInTunnel(At + Reach)
				&& !IsAtCrossStreet(At, Reach + 300.f) && !IsInCrossing(Center, Reach) && !NearBranch(Center, Half + Reach + 500.f)
				&& !KeepOut.ContainsByPredicate([&](const FVector& K) { return FVector2D::Distance(FVector2D(Center), FVector2D(K)) < K.Z + Reach; }));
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
		bCamelsPlaced = bCamelsPlaced || bDevCamels;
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
		const float Pace = bDevCamels ? 0.f : Spot == Troop ? 100.f : Spot == Macaws ? 700.f : Spot == Caravan ? 120.f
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
			TArray<UStaticMesh*> Models; // 119.4
			for (const FAnimalPart& Part : AnimalModels(Kind))
			{
				Models.Add(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/%s/%s/StaticMeshes/%s.%s"), Kind == LizardKind ? TEXT("Desert/Models") : TEXT("Jungle"),
					Part.Mesh, Part.Mesh, Part.Mesh)));
			}
			Animal.bModel = !Models.IsEmpty() && !Models.Contains(nullptr);
			const TArray<FAnimalPart>& Parts = Animal.bModel ? AnimalModels(Kind) : AnimalParts[Kind];
			for (int32 p = 0; p < Parts.Num(); ++p)
			{
				UStaticMeshComponent* Piece = AddBox(Center, FRotator::ZeroRotator, Parts[p].Size, Coats[Parts[p].Color]);
				if (Animal.bModel)
				{
					Piece->EmptyOverrideMaterials();
					Piece->SetStaticMesh(Models[p]);
				}
				Animal.Parts.Add(Piece);
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL animals: %d on %d paths"), Animals.Num(), Paths);
	if (AnimalSet == 1)
	{
		AddFlutter(); // 119.4
	}
}

// 117.2: a row of neon signs: panels in one HISM (M_NeonSign picks tile, colour and flicker from the instance), their
// iron in Dark
struct FNeonSigns
{
	TArray<FTransform> Panels;
	TArray<float> Data;
	int32 Last[2] = { INDEX_NONE, INDEX_NONE }; // the motif before on each side
	int32 Flickering = 0;

	// Returns the colour of its light
	FLinearColor Add(const FTransform& Panel, float Side)
	{
		int32& Before = Last[Side > 0.f];
		const WLNeon::FSign Sign = WLNeon::Sign(Panels.Num(), Before);
		Before = Sign.Motif;
		const FLinearColor Color = WLNeon::Palette[Sign.Color];
		Panels.Add(Panel);
		Data.Append({ float(Sign.Motif), Color.R, Color.G, Color.B, Sign.Flicker });
		Flickering += Sign.Flicker > 0.f;
		return Color;
	}
};

static const FVector NeonPanelM(0.18f, 1.6f, 4.2f); // thin along the road, broad faces to the riders

// Neon world: glowing arches over the road and signs at the roadside, all built from instanced boxes.
// One HISM per colour, like the race banners: at 18 km there are several hundred signs.
void AWLRoad::AddNeon()
{
	const float Length = Spline->GetSplineLength();
	TArray<UMaterialInterface*> Paints;
	for (const FLinearColor& Color : WLNeon::Palette)
	{
		Paints.Add(NeonPaint(this, Color, 3.f)); // 117.2: at the default of 6 the colours clipped to white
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
	// 117.3: nothing on a pole in the middle of a group of CrowdScenes
	auto AtScene = [&](const FVector& Spot)
	{
		return SceneSpots.ContainsByPredicate([&](const FSceneSpot& S)
			{ return FVector2D::Distance(FVector2D(S.Edge + S.Out * WLCrowd::SceneMidCm), FVector2D(Spot)) < WLCrowd::SceneRadiusCm + 80.f; });
	};
	// 117.1: arches and signs light the road and the walls in their own colour (AddLampLights)
	auto AddLight = [&](const FVector& At, const FLinearColor& Color)
	{
		LampHeads.Add(At);
		LampColors.Add(Color);
	};
	// A straight bar between two points across the road
	auto Bar = [&](UMaterialInterface* Material, const FVector& Ahead, const FVector& From, const FVector& To, float ThickM)
	{
		Parts.FindOrAdd(Material).Add(FTransform(FRotationMatrix::MakeFromXY(Ahead, To - From).ToQuat(), (From + To) * 0.5f,
			FVector(ThickM, (To - From).Size() * 0.01f, ThickM)));
	};
	// Seven lanterns on a cable between two thin posts
	auto LanternString = [&](const FVector& P, const FVector& Right, const FRotator& Rot, int32 FirstColor)
	{
		const FVector Ahead = FVector::CrossProduct(Right, FVector::UpVector);
		constexpr int32 Spans = 8;
		auto Cable = [&](int32 k)
		{
			const float X = 2.f * k / Spans - 1.f; // -1..1, sagging 60 cm in the middle
			return P + Right * X * HalfRoad + FVector(0.f, 0.f, 620.f - 60.f * (1.f - X * X));
		};
		for (const float Side : { -1.f, 1.f })
		{
			Parts.FindOrAdd(Dark).Add(FTransform(Rot, P + Right * Side * HalfRoad + FVector(0.f, 0.f, 305.f), FVector(0.2f, 0.2f, 6.5f)));
		}
		for (int32 k = 0; k < Spans; ++k)
		{
			Bar(Dark, Ahead, Cable(k), Cable(k + 1), 0.04f);
			if (k > 0)
			{
				Parts.FindOrAdd(Paints[(FirstColor + k) % Paints.Num()]).Add(FTransform(Rot, Cable(k) - FVector(0.f, 0.f, 24.f), FVector(0.35f, 0.35f, 0.45f)));
			}
		}
	};
	// 117.2: a shape per quarter: gates, hoops, lantern strings, double beams
	int32 Arches = 0, Gateways = 0, Hoops = 0, Strings = 0, Beams = 0;
	for (float D = 0.f; D < Length; D += 9000.f)
	{
		const WLNeon::EQuarter Quarter = WLNeon::Quarter(D / Length, NeonQuarters);
		if (Quarter == WLNeon::EQuarter::Railway // the deck is there
			|| IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1500.f) || AtGate(D))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FVector Ahead = FVector::CrossProduct(Right, FVector::UpVector);
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		UMaterialInterface* Paint = Paints[Arches % Paints.Num()];
		auto Posts = [&](float ThickM, float HighM)
		{
			for (const float Side : { -1.f, 1.f })
			{
				Parts.FindOrAdd(Dark).Add(FTransform(Rot, P + Right * Side * HalfRoad + FVector(0.f, 0.f, HighM * 50.f), FVector(ThickM, ThickM, HighM)));
			}
		};
		switch (Quarter)
		{
		case WLNeon::EQuarter::Canyon:
		{
			const float Radius = (RoadWidthM * 0.5f + 1.5f) * 100.f;
			constexpr int32 Pieces = 14;
			FVector From = P + Right * Radius;
			for (int32 k = 1; k <= Pieces; ++k)
			{
				const float Angle = UE_PI * k / Pieces;
				const FVector To = P + Right * FMath::Cos(Angle) * Radius + FVector(0.f, 0.f, FMath::Sin(Angle) * Radius);
				Bar(Paint, Ahead, From, To, 0.35f);
				From = To;
			}
			++Hoops;
			break;
		}
		case WLNeon::EQuarter::Market:
			LanternString(P, Right, Rot, Arches);
			++Strings;
			break;
		case WLNeon::EQuarter::Harbour:
			Posts(0.3f, 7.2f);
			for (const float Z : { 600.f, 690.f })
			{
				Parts.FindOrAdd(Paint).Add(FTransform(Rot, P + FVector(0.f, 0.f, Z), FVector(0.3f, RoadWidthM + 2.8f, 0.3f)));
			}
			++Beams;
			break;
		default:
			Posts(0.4f, 6.5f);
			Parts.FindOrAdd(Paint).Add(FTransform(Rot, P + FVector(0.f, 0.f, 650.f), FVector(0.5f, RoadWidthM + 3.f, 0.5f)));
			++Gateways;
			break;
		}
		AddLight(P + FVector(0.f, 0.f, 560.f), WLNeon::Palette[Arches % WLNeon::Colors]);
		++Arches;
	}
	// 23.2: a glowing line along both road edges, so the neon reads at eye level as well and not only from the arches
	// above. 117.1: on top of the kerb (30 cm wide, 14 cm high), strip to strip, open where the kerb is open.
	// 117.2: pulses run along it (M_NeonLine, TickNeon); the colour changes every 50 m
	const int32 Waves = WLNeon::Waves(Length);
	TArray<FTransform> Strips;
	TArray<float> StripData;
	auto AddLine = [&](const FTransform& Place, float D, bool bFast, const FLinearColor& Color)
	{
		// ponytail: the whole strip has one brightness, the pulse moves in steps of 5 m; the position in the strip would smooth it
		Strips.Add(Place);
		StripData.Append({ FMath::Frac(D / Length * Waves), bFast ? 1.f : 0.f, 0.f, Color.R, Color.G, Color.B });
	};
	for (float D = 250.f; D < Length; D += 500.f)
	{
		if (IsInBridge(D, 300.f) || IsInTunnel(D))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FLinearColor& Color = WLNeon::Palette[int32(D / 5000.f) % WLNeon::Colors];
		const bool bSprint = Segments.ContainsByPredicate([At = D / Length](const FWLSegmentDef& Segment)
			{ return Segment.Kind == EWLSegmentKind::Sprint && At >= Segment.StartFraction && At <= Segment.EndFraction; });
		for (const float Side : { -1.f, 1.f })
		{
			// Both ends and the middle, so that none hangs in the mouth of a side road
			if (HasSidewalk(D - 250.f, Side) && HasSidewalk(D, Side) && HasSidewalk(FMath::Min(D + 250.f, Length), Side))
			{
				AddLine(FTransform(Rot, P + Right * Side * (RoadWidthM * 50.f + 15.f) + FVector(0.f, 0.f, 15.5f), FVector(5.02f, 0.16f, 0.03f)), D, bSprint, Color);
			}
		}
		// 117.3: along both edges of the canal, on top of the near quay and on the wall of the far one, so both stand in the water
		if (bCanal && D - 500.f > RiverStartFraction * Length && D + 500.f < RiverEndFraction * Length)
		{
			const float Half = RiverWidthM * 50.f - 200.f;
			AddLine(FTransform(Rot, P + Right * (RiverOffsetM * 100.f - Half - 9.f) + FVector(0.f, 0.f, 12.5f), FVector(5.02f, 0.16f, 0.03f)), D, false, Color);
			AddLine(FTransform(Rot, P + Right * (RiverOffsetM * 100.f + Half - 2.f) - FVector(0.f, 0.f, 6.f), FVector(5.02f, 0.04f, 0.14f)), D, false, Color);
		}
	}
	// 117.3: rings in the tunnel every 10 m, quick pulses, once through the palette
	int32 Rings = 0;
	for (float Along = 500.f; bTunnel && Along < TunnelLengthM * 100.f; Along += 1000.f, ++Rings)
	{
		const float D = TunnelFraction * Length - TunnelLengthM * 50.f + Along;
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FLinearColor Color = WLNeon::Fade(Along / (TunnelLengthM * 100.f));
		const float Wall = RoadWidthM * 50.f + 84.f; // the inner face stands 90 cm beside the asphalt (AddTunnel)
		for (const float Side : { -1.f, 1.f })
		{
			AddLine(FTransform(Rot, P + Right * Side * Wall + FVector(0.f, 0.f, 251.f), FVector(0.12f, 0.12f, 4.8f)), D, true, Color);
		}
		AddLine(FTransform(Rot, P + FVector(0.f, 0.f, 502.f), FVector(0.12f, Wall * 0.02f + 0.12f, 0.12f)), D, true, Color);
	}
	// 117.2: signs on poles, at right angles to the road, so they read from the bike and in both directions
	FNeonSigns Signs;
	auto SignPole = [&](const FVector& P, const FVector& Right, float Side, float Yaw)
	{
		// The panel hangs from the pole towards the road, its bottom edge 3.4 m above the slabs (14 cm)
		const FRotator Upright(0.f, Yaw, 0.f);
		const FVector Pole = P + Right * Side * (RoadWidthM * 50.f + 260.f);
		const FVector Panel = P + Right * Side * (RoadWidthM * 50.f + 170.f) + FVector(0.f, 0.f, 354.f + NeonPanelM.Z * 50.f);
		Parts.FindOrAdd(Dark).Add(FTransform(Upright, Pole + FVector(0.f, 0.f, 375.f), FVector(0.14f, 0.14f, 8.f)));
		AddLight(Panel - Right * Side * 120.f, Signs.Add(FTransform(Upright, Panel, NeonPanelM), Side));
		KeepOut.Add(FVector(Pole.X, Pole.Y, 150.f));
		NeonHumSpots.Add(Panel); // 117.4
	};
	for (float D = WLNeon::SignStartCm; D < Length; D += WLNeon::SignStepCm)
	{
		if (IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 1200.f))
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Pole = P + Right * Side * (RoadWidthM * 50.f + 260.f);
			if (!WLNeon::SignFits(WLNeon::Quarter(D / Length, NeonQuarters), Side) || NeedsGuardRail(D, Side)
				|| NearBranch(Pole, RoadWidthM * 50.f + 500.f) || AtScene(Pole))
			{
				continue;
			}
			SignPole(P, Right, Side, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw);
		}
	}

	// 117.3: slim light posts in cool white, sides in turn; along the canal the right ones stand at the railing
	const FLinearColor Cool(0.8f, 0.9f, 1.f);
	UMaterialInterface* White = NeonPaint(this, Cool, 3.f);
	int32 LightPosts = 0, UnderDeck = 0;
	for (float D = WLNeon::PostStartCm, Side = 1.f; D < Length; D += WLNeon::PostStepCm, Side = -Side)
	{
		const float At = D / Length;
		const bool bQuay = Side > 0.f && bCanal && At > RiverStartFraction && At < RiverEndFraction;
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Upright(0.f, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw, 0.f);
		const FVector Foot = P + Right * Side * (bQuay ? RiverOffsetM * 100.f - RiverWidthM * 50.f + 140.f : RoadWidthM * 50.f + 210.f);
		if ((Side < 0.f && At >= RailStartFraction && At <= RailEndFraction && RailEndFraction > RailStartFraction)
			|| IsInBridge(D) || IsInTunnel(D) || IsAtCrossStreet(D, 800.f) || AtGate(D) || (!bQuay && NeedsGuardRail(D, Side))
			|| NearBranch(Foot, RoadWidthM * 50.f + 500.f) || AtScene(Foot))
		{
			continue;
		}
		const FVector Head = Foot - Right * Side * 80.f + FVector(0.f, 0.f, 525.f);
		Parts.FindOrAdd(Dark).Add(FTransform(Upright, Foot + FVector(0.f, 0.f, 271.f), FVector(0.09f, 0.09f, 5.2f)));
		Parts.FindOrAdd(Dark).Add(FTransform(Upright, Foot - Right * Side * 40.f + FVector(0.f, 0.f, 531.f), FVector(0.07f, 0.89f, 0.05f)));
		Parts.FindOrAdd(White).Add(FTransform(Upright, Head, FVector(0.7f, 0.1f, 0.06f)));
		if (LightPosts++ % 2 == 0) // the signs shall win most of the lights
		{
			AddLight(Head - FVector(0.f, 0.f, 30.f), Cool);
		}
		KeepOut.Add(FVector(Foot.X, Foot.Y, 100.f));
	}
	// 117.3: strip lamps under the girders of the railway
	for (float D = RailStartFraction * Length + 1250.f; D < RailEndFraction * Length; D += 2500.f, ++UnderDeck)
	{
		const FVector Lamp = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			- Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * (RoadWidthM * 50.f - 250.f)
			+ FVector(0.f, 0.f, 560.f);
		Parts.FindOrAdd(White).Add(FTransform(FRotator(0.f, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw, 0.f), Lamp, FVector(0.1f, 2.f, 0.06f)));
		AddLight(Lamp - FVector(0.f, 0.f, 30.f), Cool);
	}

	// 117.3: a stall behind each group of CrowdScenes: counter, posts, roof, three lanterns and a sign on the roof
	const FBox2D TerrainB = LandscapeBounds();
	for (int32 i = 0; i < SceneSpots.Num(); ++i)
	{
		const FSceneSpot& Scene = SceneSpots[i];
		const FRotator Rot = Scene.Along.Rotation();
		FVector Base = Scene.Edge + Scene.Out * 540.f;
		Base.Z = LandscapeHeight(FVector2D(Base), TerrainB);
		auto Piece = [&](UMaterialInterface* Material, float X, float Out, float Z, const FVector& SizeM)
		{
			Parts.FindOrAdd(Material).Add(FTransform(Rot, Base + Scene.Along * X + Scene.Out * Out + FVector(0.f, 0.f, Z), SizeM));
		};
		Piece(Dark, 0.f, 0.f, 45.f, FVector(2.6f, 0.9f, 1.1f)); // 10 cm in the ground
		for (const float X : { -140.f, 140.f })
		{
			for (const float Out : { -70.f, 70.f })
			{
				Piece(Dark, X, Out, 120.f, FVector(0.07f, 0.07f, 2.6f));
			}
		}
		Piece(ColorMaterial(WLNeon::Palette[i % WLNeon::Colors] * 0.5f, 0.6f), 0.f, 0.f, 254.f, FVector(3.f, 1.6f, 0.08f));
		for (int32 k = -1; k <= 1; ++k)
		{
			Piece(Paints[(i + k + 1) % Paints.Num()], k * 90.f, -55.f, 225.f, FVector(0.25f, 0.25f, 0.32f));
		}
		constexpr int32 Menu[] = { 0, 8, 6 }; // NUDELN, FISCH, CAFE (MOTIFS in make_neon_signs.py)
		const FLinearColor& Color = WLNeon::Palette[(i + 1) % WLNeon::Colors];
		Signs.Panels.Add(FTransform(Rot, Base + Scene.Along * 110.f - Scene.Out * 30.f + FVector(0.f, 0.f, 258.f + NeonPanelM.Z * 20.f), NeonPanelM * 0.4f));
		Signs.Data.Append({ float(Menu[i % 3]), Color.R, Color.G, Color.B, 0.f });
		AddLight(Base - Scene.Out * 110.f + FVector(0.f, 0.f, 235.f), WLNeon::Palette[i % WLNeon::Colors]);
	}

	// 117.3: the side paths: lines along the asphalt, a sign every 30 m, sides in turn, a lantern string every 60 m
	int32 SideSigns = 0, SideStrings = 0;
	for (int32 b = 0; b < BranchSplines.Num(); ++b)
	{
		const USplineComponent* Path = BranchSplines[b];
		const float PathLength = Path->GetSplineLength();
		for (int32 Step = 5; Step * 500.f < PathLength - 2500.f; ++Step) // 25 m from either end
		{
			const float D = Step * 500.f;
			const FVector P = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			if (FindNearest(FVector2D(P)).Distance < RoadWidthM * 100.f + 400.f)
			{
				continue;
			}
			const FVector Right = Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FRotator Rot = Path->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			for (const float Side : { -1.f, 1.f })
			{
				AddLine(FTransform(Rot, P + Right * Side * (RoadWidthM * 50.f + 10.f) - FVector(0.f, 0.f, 2.f), FVector(5.02f, 0.16f, 0.12f)), D, false,
					WLNeon::Palette[(Step / 10 + b) % WLNeon::Colors]);
			}
			if (Step % 6 == 0)
			{
				const float Side = Step % 12 == 0 ? 1.f : -1.f;
				if (FindNearest(FVector2D(P + Right * Side * (RoadWidthM * 50.f + 260.f))).Distance > RoadWidthM * 50.f + 400.f)
				{
					SignPole(P, Right, Side, Rot.Yaw);
					++SideSigns;
				}
			}
			if (Step % 12 == 3)
			{
				LanternString(P, Right, Rot, SideStrings++);
				AddLight(P + FVector(0.f, 0.f, 520.f), WLNeon::Palette[(SideStrings + 3) % WLNeon::Colors]);
			}
		}
	}
	AddNeonTower();
	AddAirship();
	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	AddDataCubes(this, RootComponent, CubeMesh, TEXT("/Game/Materials/M_NeonSign"), Signs.Panels, Signs.Data);
	AddDataCubes(this, RootComponent, CubeMesh, TEXT("/Game/Materials/M_NeonLine"), Strips, StripData);
	UE_LOG(LogTemp, Display, TEXT("WL neon: %d arches (%d gates, %d hoops, %d lantern strings, %d double beams), %d signs (%d flicker), %d edge strips"),
		Arches, Gateways, Hoops, Strings, Beams, Signs.Panels.Num(), Signs.Flickering, Strips.Num());
	UE_LOG(LogTemp, Display, TEXT("WL neon quarters: %d light posts, %d lamps under the railway, %d stalls, %d tunnel rings, side paths with %d signs and %d lantern strings"),
		LightPosts, UnderDeck, SceneSpots.Num(), Rings, SideSigns, SideStrings);
}

void AWLRoad::AddAirship()
{
	// 117.4: dark hull of 34 m with a lightning sign on each flank and a row of lights along the belly
	Airship = NewObject<USceneComponent>(this, NAME_None, RF_Transient);
	Airship->SetupAttachment(RootComponent);
	Airship->RegisterComponent();
	UMaterialInterface* Hull = ColorMaterial(FLinearColor(0.05f, 0.05f, 0.07f), 0.4f);
	auto Part = [&](const TCHAR* Shape, const FVector& AtM, const FVector& SizeM)
	{
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
		Mesh->SetMaterial(0, Hull);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->SetupAttachment(Airship);
		Mesh->SetRelativeLocation(AtM * 100.f);
		Mesh->SetRelativeScale3D(SizeM);
		Mesh->RegisterComponent();
	};
	const TCHAR* const Box = TEXT("/Engine/BasicShapes/Cube.Cube");
	Part(TEXT("/Engine/BasicShapes/Sphere.Sphere"), FVector::ZeroVector, FVector(34.f, 9.f, 9.f));
	Part(Box, FVector(3.f, 0.f, -5.f), FVector(6.f, 1.6f, 1.6f));
	for (const float Side : { -1.f, 1.f })
	{
		Part(Box, FVector(-14.f, Side * 3.6f, 0.f), FVector(4.5f, 3.6f, 0.2f));
		Part(Box, FVector(-14.f, 0.f, Side * 3.6f), FVector(4.5f, 0.2f, 3.6f));
	}
	constexpr float Bolt = 13.f; // flash in MOTIFS of make_neon_signs.py; the tile's height lies along the ship
	TArray<FTransform> Panels;
	TArray<float> Data;
	for (const float Side : { -1.f, 1.f })
	{
		Panels.Add(FTransform(FRotationMatrix::MakeFromXZ(FVector(0.f, Side, 0.f), FVector::XAxisVector).ToQuat(), FVector(0.f, Side * 460.f, 0.f), FVector(0.2f, 5.f, 14.f)));
		const FLinearColor& Color = WLNeon::Palette[Side > 0.f ? 0 : 1];
		Data.Append({ Bolt, Color.R, Color.G, Color.B, 0.f });
	}
	AddDataCubes(this, Airship, CubeMesh, TEXT("/Game/Materials/M_NeonSign"), Panels, Data, false);
	UInstancedStaticMeshComponent* Lights = AddCubeLayer(NeonPaint(this, WLNeon::Palette[3], 3.f), 0.f);
	Lights->AttachToComponent(Airship, FAttachmentTransformRules::KeepRelativeTransform);
	for (int32 k = -5; k <= 5; ++k)
	{
		const float X = k * 2.5f;
		Lights->AddInstance(FTransform(FQuat::Identity,
			FVector(X, 0.f, -4.5f * FMath::Sqrt(1.f - FMath::Square(X / 17.f)) - 0.1f) * 100.f, FVector(0.8f, 0.25f, 0.25f)));
	}
}

void AWLRoad::AddNeonTower()
{
	// 117.3: three dark tiers with rings that light up from below while the lap goes on (M_NeonLine, MPC_Neon.Lap)
	if (NeonTowerSite.X < 0.f)
	{
		return;
	}
	const float D = NeonTowerSite.X * Spline->GetSplineLength();
	FVector Foot = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
		+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * NeonTowerSite.Y * 100.f;
	Foot.Z = LandscapeHeight(FVector2D(Foot), LandscapeBounds()) - 500.f;
	const FRotator Rot(0.f, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw, 0.f);
	const FVector2D Tiers[] = { FVector2D(44.f, 170.f), FVector2D(34.f, 130.f), FVector2D(24.f, 100.f) }; // width, height in m
	UMaterialInterface* Dark = ColorMaterial(FLinearColor(0.02f, 0.02f, 0.03f), 0.3f);
	float Bottom = 0.f;
	for (const FVector2D& Tier : Tiers)
	{
		AddBox(Foot + FVector(0.f, 0.f, (Bottom + Tier.Y * 0.5f) * 100.f), Rot, FVector(Tier.X, Tier.X, Tier.Y), Dark);
		Bottom += Tier.Y;
	}
	TArray<FTransform> Bars;
	TArray<float> Data;
	for (int32 i = 0; i < WLNeon::TowerRings; ++i)
	{
		const float Z = FMath::Lerp(60.f, 395.f, float(i) / (WLNeon::TowerRings - 1));
		const float Width = Z < Tiers[0].Y ? Tiers[0].X : Z < Tiers[0].Y + Tiers[1].Y ? Tiers[1].X : Tiers[2].X;
		const FLinearColor Color = WLNeon::Fade(float(i) / (WLNeon::TowerRings - 1));
		for (int32 k = 0; k < 4; ++k)
		{
			const FRotator Turn(0.f, Rot.Yaw + k * 90.f, 0.f);
			// Half of the 1.2 m stands proud of the wall; each bar covers one corner
			Bars.Add(FTransform(Turn, Foot + Turn.RotateVector(FVector(60.f, Width * 50.f, 0.f)) + FVector(0.f, 0.f, Z * 100.f), FVector(Width, 1.2f, 1.2f)));
			Data.Append({ i / 8.f, 0.f, WLNeon::RingAt(i), Color.R, Color.G, Color.B });
		}
	}
	AddDataCubes(this, RootComponent, CubeMesh, TEXT("/Game/Materials/M_NeonLine"), Bars, Data, false);
	KeepOut.Add(FVector(Foot.X, Foot.Y, 4000.f));
	double SideCm = TNumericLimits<double>::Max();
	for (const FVector& Sample : BranchSamples)
	{
		SideCm = FMath::Min(SideCm, FVector2D::Distance(FVector2D(Foot), FVector2D(Sample)));
	}
	UE_LOG(LogTemp, Display, TEXT("WL neon tower: beside km %.2f, %.0f m to the lap, %s to the side paths, %.0f m high"), D / 100000.f,
		FindNearest(FVector2D(Foot)).Distance / 100.f, BranchSamples.IsEmpty() ? TEXT("none") : *FString::Printf(TEXT("%.0f m"), SideCm / 100.f), Bottom - 5.f);
}

void AWLRoad::AddNeonWallSigns()
{
	UMaterialInterface* Dark = ColorMaterial(FLinearColor(0.06f, 0.06f, 0.08f), 0.5f);
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	FNeonSigns Signs;
	const float Length = Spline->GetSplineLength();
	for (int32 i = 0; i < BuildingWalls.Num(); i += 2)
	{
		const FWLBuildingWall& Wall = BuildingWalls[i];
		const FNearest Near = FindNearest(FVector2D(Wall.Face));
		const float Side = Near.Signed > 0.f ? 1.f : -1.f;
		if (!WLNeon::SignFits(WLNeon::Quarter(Near.Along / Length, NeonQuarters), Side))
		{
			continue;
		}
		// Bottom edge 4.4 m up, over the signs and awnings of the shops, which end at 3.6 m
		const FVector Out = -FRotator(0.f, Wall.NormalYaw, 0.f).Vector(); // towards the road
		const FRotator Upright(0.f, Wall.RoadYaw, 0.f);
		const FVector Panel = Wall.Face + Out * 110.f + FVector(0.f, 0.f, 440.f + NeonPanelM.Z * 50.f);
		for (const float Up : { -1.f, 1.f })
		{
			Parts.FindOrAdd(Dark).Add(FTransform(Upright, Wall.Face + FVector(0.f, 0.f, 440.f + NeonPanelM.Z * 50.f + Up * 150.f), FVector(0.08f, 0.8f, 0.08f)));
		}
		LampColors.Add(Signs.Add(FTransform(Upright, Panel, NeonPanelM), Side));
		LampHeads.Add(Panel + Out * 120.f);
		if (Signs.Panels.Num() % 5 == 0) // 117.4
		{
			NeonBarSpots.Add(Wall.Face + FVector(0.f, 0.f, 150.f));
		}
	}
	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	AddDataCubes(this, RootComponent, CubeMesh, TEXT("/Game/Materials/M_NeonSign"), Signs.Panels, Signs.Data);
	UE_LOG(LogTemp, Display, TEXT("WL neon wall signs: %d (%d flicker) on %d wall(s)"), Signs.Panels.Num(), Signs.Flickering, BuildingWalls.Num());
}

void AWLRoad::TickNeon(float DeltaSeconds, float Effort, float LapFraction)
{
	if (!bNeonWorld || !Spline)
	{
		return;
	}
	const float Mps = WLNeon::PulseMps(Effort), Length = Spline->GetSplineLength();
	NeonPhase = WLNeon::Advance(NeonPhase, Mps, DeltaSeconds, Length);
	NeonPhaseFast = WLNeon::Advance(NeonPhaseFast, Mps * WLNeon::FastFactor, DeltaSeconds, Length);
	static TWeakObjectPtr<UMaterialParameterCollection> Neon;
	if (!Neon.IsValid())
	{
		Neon = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Neon.MPC_Neon"));
	}
	if (UMaterialParameterCollection* Collection = Neon.Get())
	{
		UKismetMaterialLibrary::SetScalarParameterValue(this, Collection, TEXT("Phase"), NeonPhase);
		UKismetMaterialLibrary::SetScalarParameterValue(this, Collection, TEXT("PhaseFast"), NeonPhaseFast);
		if (LapFraction >= 0.f) // 117.3: on a side path the tower keeps its rings
		{
			UKismetMaterialLibrary::SetScalarParameterValue(this, Collection, TEXT("Lap"), LapFraction);
		}
	}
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
	for (float D = 15000.f; D < GeometryEndCm(Length) - 500.f; D += AdEveryM * 100.f)
	{
		// 112.2: none inside a place: the rail kept them out of the village rows, and each one clears a house
		// 113.2: nor before a closed row, where it would hang against the fronts (AddWallArt hangs boards there), nor at the harbour
		const bool bRow = ScatterLayers.ContainsByPredicate([&](const FWLScatterLayer& Layer)
			{ return Layer.bClosedRow && !Layer.bBranchOnly && D >= Layer.StartFraction * Length && D <= Layer.EndFraction * Length; });
		const bool bQuay = HarborFraction >= 0.f && FMath::Abs(D - HarborFraction * Length) < HarborHalfCm + 2000.f;
		if (IsInBridge(D) || IsInTunnel(D) || IsInPlace(D) || IsAtCrossStreet(D, 2000.f) || bRow || bQuay
			|| WLInSections(NoAdSections, D / Length)) // 119.1
		{
			continue;
		}
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		if (!OasisSites.IsEmpty() && OasisSpots.ContainsByPredicate([&](const FOasis& Oasis)
			{ return FVector2D::Distance(Oasis.Center, FVector2D(P)) < 20000.0; })) // 123.1
		{
			continue;
		}
		const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
		const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const float First = bAdsOneSide && Boards % 2 ? 1.f : -1.f; // 119.1: one board at a time, left and right in turn
		for (const float Side : { First, -First })
		{
			const FVector Spot = P + Right * Side * (RoadWidthM * 0.5f + 6.f) * 100.f;
			if (NeedsGuardRail(D, Side) || NearBranch(Spot, RoadWidthM * 50.f + 500.f) || TerrainHeight(FVector2D(Spot)) < P.Z - 75.f
				|| (WLInSections(ViewSections, D / Length) && IsSeaward(Spot, P)) // 118.2
				|| OnRiverSide(D, Side) || (Side > 0.f && ViewDepthM > 0.f && WLInSections(ViewSections, D / Length))) // 119.1, 119.2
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
			if (bAdsOneSide)
			{
				break;
			}
		}
	}
	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	UE_LOG(LogTemp, Display, TEXT("WL ads: %d boards"), Boards);
}

// 104.10: the bridges of a road network. The data marks every bridge edge with its kind; the road ribbon is
// the deck, this adds what carries and frames it — side beams and railings, piers down to the sea bed, the
// towers and cables of the suspension bridge, the embankment with one arch of the causeway.
// ponytail: cubes in two instanced layers culled at 800 m; a real cable or Nanite tower if the silhouette
// has to read from the far shore.
void AWLRoad::AddNetworkBridges()
{
	if (!bNetworkMode || NetworkEdgeBridge.IsEmpty())
	{
		return;
	}
	TArray<USplineComponent*> Splines;
	Splines.Add(Spline);
	for (const TObjectPtr<USplineComponent>& Branch : BranchSplines)
	{
		Splines.Add(Branch);
	}
	// 105.11: white Mediterranean concrete and white-painted rails instead of grey — the grey deck edge read as
	// a road lying on the water
	UMaterialInterface* Concrete = ColorMaterial(FLinearColor(0.78f, 0.76f, 0.72f));
	UMaterialInterface* Steel = ColorMaterial(FLinearColor(0.86f, 0.87f, 0.87f), 0.5f);
	UInstancedStaticMeshComponent* ConcreteParts = AddCubeLayer(Concrete, 800.f);
	UInstancedStaticMeshComponent* SteelParts = AddCubeLayer(Steel, 800.f);
	// 125.1: the towers of 65 m and the main cable are the mark of the coast and stand in sight from far away
	UInstancedStaticMeshComponent* TallParts = AddCubeLayer(Concrete, 8000.f);
	UInstancedStaticMeshComponent* CableParts = AddCubeLayer(Steel, 4000.f);
	int32 Piers = 0, Towers = 0;
	float TotalCm = 0.f;
	for (int32 e = 0; e < NetworkEdgeBridge.Num() && e < Splines.Num(); ++e)
	{
		USplineComponent* Path = Splines[e];
		if (!Path || NetworkEdgeBridge[e].IsEmpty())
		{
			continue;
		}
		const FString Kind = NetworkEdgeBridge[e];
		const bool bSuspension = Kind == TEXT("suspension");
		const bool bLowDeck = Kind == TEXT("deck");
		const bool bCauseway = Kind == TEXT("causeway");
		const float L = Path->GetSplineLength();
		TotalCm += L;
		auto At = [Path](float D) { return Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local); };
		auto Right = [Path](float D) { return Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D(); };
		auto Facing = [Path](float D) { return Path->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local); };
		const float RailCm = (RoadWidthM * 0.5f + 0.45f) * 100.f;
		const float BeamCm = (RoadWidthM * 0.5f + 0.2f) * 100.f;
		// 104.29: an edge marked as a bridge is a road on its islands and a deck over the water. Rails, beams
		// and piers stand only on the water runs (from the design data); the rest is a plain road on the ground
		const TArray<FVector2D>* Runs = NetworkEdgeWaterCm.IsValidIndex(e) ? &NetworkEdgeWaterCm[e] : nullptr;
		auto OnWater = [Runs](float DCm)
		{
			if (!Runs || Runs->IsEmpty())
			{
				return true;
			}
			for (const FVector2D& Run : *Runs)
			{
				if (DCm >= Run.X * 100.f && DCm <= Run.Y * 100.f)
				{
					return true;
				}
			}
			return false;
		};
		// the widest water run, in cm: towers, arch and anchor points live there. 106.24: picked through
		// WLWidestWaterRunCm — the old start value 0..L (the whole edge) always beat the runs, so the cables
		// anchored at the edge ends on land and the hangers stood along the land parts, ending above the ground
		const FVector2D Longest = WLWidestWaterRunCm(Runs, L);
		// 106.29: the causeway's arch opening, 20 m to either side of the middle of that run. The middle sits on the
		// 10 m grid of the embankment blocks, so the opening ends at a block on both sides
		constexpr float WindowCm = 2000.f;
		const float ArchMid = FMath::GridSnap(static_cast<float>(0.5 * (Longest.X + Longest.Y)), 1000.f);

		// Railing posts every 5 m, a top bar between them, and a beam under each deck edge (a cube's local X
		// runs along the road). 104.29: the first and last 25 m stay open — a joining road meets the deck at
		// the abutment, and its carriageway used to run through the rail
		const float RailGapCm = 2500.f;
		for (const float Sgn : { -1.f, 1.f })
		{
			for (float D = RailGapCm; D < L - RailGapCm; D += 500.f)
			{
				const float StepCm = FMath::Min(500.f, L - D);
				const float Centre = D + StepCm * 0.5f;
				if (!OnWater(Centre))
				{
					continue;
				}
				const float SpanM = StepCm / 100.f + 0.1f;
				const FVector P = At(Centre);
				const FVector R = Right(Centre);
				const FRotator Rot = Facing(Centre);
				const FVector Rail = P + R * RailCm * Sgn;
				SteelParts->AddInstance(FTransform(Rot, Rail + FVector(0.f, 0.f, 55.f), FVector(0.12f, 0.12f, 1.1f)));
				SteelParts->AddInstance(FTransform(Rot, Rail + FVector(0.f, 0.f, 105.f), FVector(SpanM, 0.14f, 0.14f)));
				// 105.11: a low concrete kerb under the rail and a deeper fascia beam, so the deck reads as a
				// bridge from the saddle and from the shore, while the sea stays in view over the kerb
				ConcreteParts->AddInstance(FTransform(Rot, Rail + FVector(0.f, 0.f, 12.5f), FVector(SpanM, 0.3f, 0.35f)));
				const FVector Beam = P + R * BeamCm * Sgn;
				// 106.29: over the causeway's arch the beam ends inside the ring; at full depth it hung below the
				// crown, a straight bar across the opening
				const float BeamM = bCauseway && FMath::Abs(Centre - ArchMid) < WindowCm ? 0.6f : 1.4f;
				ConcreteParts->AddInstance(FTransform(Rot, Beam + FVector(0.f, 0.f, -5.f - BeamM * 50.f), FVector(SpanM, 0.5f, BeamM)));
			}
		}

		// Piers down to the sea bed. The suspension bridge stands on its towers, the causeway on its embankment
		const float Spacing = bLowDeck ? 1200.f : 4000.f;
		if (!bSuspension && !bCauseway)
		{
			for (float D = Spacing; D < L - 0.5f * Spacing; D += Spacing)
			{
				if (!OnWater(D))
				{
					continue;
				}
				const FVector P = At(D);
				const float Bed = TerrainHeight(FVector2D(P));
				const float Height = P.Z - 20.f - Bed; // the underside of the 20 cm deck ribbon
				if (Height < 200.f)
				{
					continue;
				}
				ConcreteParts->AddInstance(FTransform(Facing(D), FVector(P.X, P.Y, Bed + Height * 0.5f),
					FVector(1.6f, bLowDeck ? 1.2f : 2.4f, Height / 100.f)));
				++Piers;
			}
		}

		if (bCauseway)
		{
			// Embankment from the sea bed up to the deck, with a 40 m arch window in the middle: the water
			// flows through one masonry arch instead of a wall of earth
			for (float D = 0.f; D < L; D += 1000.f)
			{
				const float Centre = D + 500.f;
				if (FMath::Abs(Centre - ArchMid) < WindowCm || !OnWater(Centre))
				{
					continue;
				}
				const FVector P = At(Centre);
				const float Bed = TerrainHeight(FVector2D(P));
				const float Height = P.Z - 20.f - Bed;
				if (Height > 0.f)
				{
					ConcreteParts->AddInstance(FTransform(Facing(Centre), FVector(P.X, P.Y, Bed + Height * 0.5f),
						FVector(10.4f, RoadWidthM + 6.f, Height / 100.f)));
				}
			}
			// 106.29: the arch springs just below the water line from the blocks beside the opening, its crown right
			// under the deck, with a wall on top of it up to the deck. It used to stand on the sea bed as a half
			// circle: with the bed about 30 m down and the deck 4.5 m up its crown stayed under water, and what showed
			// was a solid wall. The ring is thick enough to hide the lower corners of the walls
			constexpr float RingCm = 75.f;
			const FVector DeckMid = At(ArchMid);
			const FVector2D Heights = WLArchHeightsCm(DeckMid.Z, TerrainHeight(FVector2D(DeckMid)), RingCm);
			for (const FWLArchPiece& Piece : WLArchRing(WindowCm, Heights.Y - Heights.X, 16))
			{
				const FVector P = At(ArchMid + Piece.X);
				const FRotator Rot = Facing(ArchMid + Piece.X);
				const float Z = Heights.X + Piece.Z;
				// 20 cm proud of the wall on each side, so the ring reads as an arch
				ConcreteParts->AddInstance(FTransform(FRotator(Piece.PitchDeg, Rot.Yaw, 0.f), FVector(P.X, P.Y, Z),
					FVector(Piece.Length / 100.f + 0.15f, RoadWidthM + 6.4f, RingCm / 100.f)));
				const float Fill = P.Z - 20.f - Z;
				if (Fill > 0.f)
				{
					ConcreteParts->AddInstance(FTransform(Rot, FVector(P.X, P.Y, Z + Fill * 0.5f),
						FVector(Piece.Width / 100.f, RoadWidthM + 6.f, Fill / 100.f)));
				}
			}
		}

		if (bSuspension)
		{
			constexpr float TowerCm = 6500.f; // above the deck; 125.1: 22 m under a span of 1.1 km read as a clothes line
			constexpr float SagCm = 300.f;
			constexpr float AnchorCm = 200.f;
			// 104.29: towers and cable stand on the widest water run, not at a third of an edge that is mostly road
			const float RunStart = Longest.X;
			const float RunEnd = Longest.Y;
			const float Span = FMath::Max(RunEnd - RunStart, 1.f) / 3.f;
			// 125.1: the legs taper from 3.0 to 2.2 m and stand clear of the deck, which the cable passes on its rail line
			const float LegCm = RoadWidthM * 50.f + 230.f;
			for (const float D : { RunStart + Span, RunEnd - Span })
			{
				const FVector P = At(D);
				for (const float Sgn : { -1.f, 1.f })
				{
					const FVector Foot = P + Right(D) * LegCm * Sgn;
					const float Bed = TerrainHeight(FVector2D(Foot));
					constexpr int32 Steps = 5;
					const float Piece = (P.Z + TowerCm - Bed) / Steps;
					for (int32 k = 0; k < Steps; ++k)
					{
						const float Wide = FMath::Lerp(3.f, 2.2f, static_cast<float>(k) / (Steps - 1));
						TallParts->AddInstance(FTransform(Facing(D), FVector(Foot.X, Foot.Y, Bed + Piece * (k + 0.5f)),
							FVector(Wide, Wide, Piece / 100.f)));
					}
				}
				// one beam under the deck, one half way up and one that carries the saddles of the cables
				for (const float Up : { -220.f, TowerCm * 0.5f, TowerCm - 110.f })
				{
					TallParts->AddInstance(FTransform(Facing(D), P + FVector(0.f, 0.f, Up), FVector(1.8f, LegCm / 50.f, 2.f)));
				}
				++Towers;
			}
			// 125.1: main and side cables as parabolas over the deck (WLCableZ), in 24 pieces per span; the hangers ask the same
			// function and so end on the cable
			auto CablePoint = [&](float D, float Sgn)
			{
				const float U = (D - RunStart) / Span; // 0..1 side, 1..2 main, 2..3 side
				const float Up = U < 1.f ? WLCableZ(0.5f + 0.5f * U, TowerCm, AnchorCm)
					: U > 2.f ? WLCableZ(0.5f + 0.5f * (3.f - U), TowerCm, AnchorCm) : WLCableZ(U - 1.f, TowerCm, SagCm);
				return At(D) + Right(D) * RailCm * Sgn + FVector(0.f, 0.f, Up);
			};
			for (const float Sgn : { -1.f, 1.f })
			{
				// 106.24: a concrete anchor post on the deck under each cable end; before, the back-stay stopped
				// 2 m above the deck in mid-air
				for (const float AnchorD : { RunStart, RunEnd })
				{
					ConcreteParts->AddInstance(FTransform(Facing(AnchorD),
						At(AnchorD) + Right(AnchorD) * RailCm * Sgn + FVector(0.f, 0.f, 110.f), FVector(0.8f, 0.7f, 2.2f)));
				}
				constexpr int32 Pieces = 3 * 24;
				for (int32 k = 0; k < Pieces; ++k)
				{
					const FVector A = CablePoint(FMath::Lerp(RunStart, RunEnd, static_cast<float>(k) / Pieces), Sgn);
					const FVector B = CablePoint(FMath::Lerp(RunStart, RunEnd, static_cast<float>(k + 1) / Pieces), Sgn);
					CableParts->AddInstance(FTransform((B - A).Rotation(), (A + B) * 0.5f,
						FVector(FVector::Distance(A, B) / 100.f + 0.1f, 0.3f, 0.3f)));
				}
				// Hangers every 12 m from the cable to just above the railing, over the side spans too: without
				// them a side field of 1.1 km hangs on nothing
				for (float D = RunStart + 1200.f; D < RunEnd - 600.f; D += 1200.f)
				{
					const FVector Top = CablePoint(D, Sgn);
					const FVector Base = At(D) + Right(D) * RailCm * Sgn + FVector(0.f, 0.f, 115.f);
					const float Height = Top.Z - Base.Z;
					if (Height > 100.f)
					{
						SteelParts->AddInstance(FTransform(Facing(D), FVector(Base.X, Base.Y, Base.Z + Height * 0.5f),
							FVector(0.1f, 0.1f, Height / 100.f)));
					}
				}
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL network bridges: %.1f km, %d piers, %d suspension towers"), TotalCm / 100000.f, Piers, Towers);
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
	// 122: the passes mark their snow poles red and white; the orange ones stay on the Ice world (bSnowPoles)
	UMaterialInterface* PoleColor = ColorMaterial(bSnowPoles ? FLinearColor(0.86f, 0.34f, 0.04f) : FLinearColor(0.62f, 0.03f, 0.02f), 0.6f);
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
	// 121.4: places with names of their own need no board with the name of the world
	// 123.1: named oases take the place of the world's name, one board 60 m before each
	TArray<TPair<float, FString>> Named;
	for (const FWLPathSite& Site : OasisSites)
	{
		if (!Site.Name.IsEmpty() && Site.Branch < 0)
		{
			Named.Add({ FMath::Max(Site.Fraction * Length - 6000.f, 1500.f), Site.Name });
		}
	}
	// 125.1: none in a network, whose towns have their own (AddNetworkFurniture)
	const int32 PlaceBoards = !Named.IsEmpty() ? Named.Num() : bNetworkMode || (!RoadSigns.IsEmpty() && !bPassFurniture) ? 0 : WLLife::Count(2, WLLife::Get());
	int32 LastNamed = INDEX_NONE;
	// Several spots per board, so a board skipped at a guard rail or a junction still finds a place further on
	for (int32 Try = 0; Try < PlaceBoards * 3 && Boards < PlaceBoards; ++Try)
	{
		// 60.2: spread over the road that exists; on an out and back course that is the way up only
		// Named: every board has three tries, its place and 15 and 30 m before it
		if (!Named.IsEmpty() && Try % 3 > 0 && LastNamed == Try / 3)
		{
			continue;
		}
		const float D = !Named.IsEmpty() ? FMath::Max(Named[Try / 3].Key - 1500.f * (Try % 3), 500.f)
			: (0.3f + 0.6f * (Try + 0.5f) / (PlaceBoards * 3)) * GeometryEndCm(Length);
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
		const FString& BoardName = Named.IsEmpty() ? World : Named[Try / 3].Value;
		LastNamed = Named.IsEmpty() ? INDEX_NONE : Try / 3;
		SignText(BoardName, Named.IsEmpty() ? 58.f : FMath::Min(58.f, 560.f / BoardName.Len()), Board + TowardRoad * 9.f, FRotator(0.f, Rot.Yaw + 90.f, 0.f), FColor(10, 55, 25));
		KeepOut.Add(FVector(Spot.X, Spot.Y, 250.f));
		++Boards;
	}

	// 71.3 Sella: the roadside of a pass. Delineator posts along the edge, snow poles where the road runs high,
	// and at every switchback of the route a numbered sign with two curve arrows in front of it. The signs stand
	// on the outside of the bend, where the traffic swings past them
	int32 Hairpins = 0, Arrows = 0, Posts = 0, Poles = 0;
	if (bPassFurniture)
	{
		TArray<FTransform> Stickers; // 122
		const float End = GeometryEndCm(Length);
		if (Bends().IsEmpty() && !bSnowPoles)
		{
			// Without the route's switchbacks there is nothing to number; the posts and poles still stand
			UE_LOG(LogTemp, Warning, TEXT("WL pass furniture: no hairpins given, no hairpin signs"));
		}
		for (const FWLHairpin& Hairpin : Bends())
		{
			// The route's point, not its kilometre: the spline's length and the track's differ by up to 0.15 km over
			// the lap, so a kilometre would land at another bend. The actor stands at the origin, so local and world agree
			// 122: out and back the same point lies on both ways, the sign belongs to the way up
			const float Apex = MirrorToAscent(Spline->GetDistanceAlongSplineAtSplineInputKey(
				Spline->FindInputKeyClosestToWorldLocation(Hairpin.At)));
			// 15 m before the apex: there the panel faces the traffic head-on instead of side-on
			const float D = FMath::Clamp(Apex - 1500.f, 500.f, End - 500.f);
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FRotator Rot = Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const int32 Turn = WLHairpinTurn(Hairpin.Side); // 112.3: as the bend turns in the game
			const float Out = WLHairpinOutside(Turn);
			// 1.4 m beside the asphalt: clear of the lane, inside the stone wall line at 2 m
			const FVector Spot = P + Right * Out * (RoadWidthM * 0.5f + 1.4f) * 100.f;
			const float GroundZ = Ground(Spot, P.Z);
			const bool bDetail = !Hairpin.Detail.IsEmpty(); // 122: a larger panel with the height under the number
			const FVector2f Face = bDetail ? FVector2f(1.1f, 0.78f) : FVector2f(0.9f, 0.56f);
			const FVector Panel(Spot.X, Spot.Y, GroundZ + 187.f + Face.Y * 50.f);
			// Post up to the lower edge of the panel (187 cm), a white board in a green frame, the number in front of it
			Parts.FindOrAdd(StoneMat).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 93.5f), FVector(0.1f, 0.1f, 1.87f)));
			Parts.FindOrAdd(Green).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(6.f, 0.f, 0.f)), FVector(0.1f, Face.X + 0.1f, Face.Y + 0.1f)));
			Parts.FindOrAdd(White).Add(FTransform(Rot, Panel, FVector(0.1f, Face.X, Face.Y)));
			// 122: out and back the rider comes down past the same signs, so they are printed on both sides
			const bool bBothSides = bShapeIsOutAndBack;
			if (bBothSides)
			{
				Parts.FindOrAdd(White).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(12.f, 0.f, 0.f)), FVector(0.04f, Face.X, Face.Y)));
			}
			// The number goes with the panel, so a board skipped at the cull distance leaves no number behind
			const FString Number = Hairpin.Of > 0 ? FString::Printf(TEXT("%d / %d"), Hairpin.Number, Hairpin.Of) : FString::FromInt(Hairpin.Number);
			const float DetailSize = FMath::Min(15.f, (Face.X * 100.f - 10.f) / (0.55f * FMath::Max(Hairpin.Detail.Len(), 1)));
			for (int32 Back = 0; Back < (bBothSides ? 2 : 1); ++Back)
			{
				const FVector Front = Panel + Rot.RotateVector(FVector(Back ? 15.f : -9.f, 0.f, 0.f));
				const FRotator Facing(0.f, Rot.Yaw + (Back ? 0.f : 180.f), 0.f);
				SignText(Number, Hairpin.Of > 0 ? 28.f : 40.f, Front + FVector(0.f, 0.f, bDetail ? 12.f : 0.f), Facing, FColor(10, 55, 25));
				if (bDetail)
				{
					SignText(Hairpin.Detail, DetailSize, Front - FVector(0.f, 0.f, 22.f), Facing, FColor(10, 55, 25));
				}
			}
			if (StickerMaterial && Hairpins % 3 == 1)
			{
				// 122: stickers of passing riders, on the lower edge of the panel, gone from 60 m on
				// (the print of a race board stands along the cube's X, so the cube is turned across the road)
				Stickers.Add(FTransform(FRotator(0.f, Rot.Yaw + 90.f, 0.f), Panel + Rot.RotateVector(FVector(-8.f, 0.f, -Face.Y * 50.f - 2.f)),
					FVector(Face.X * 0.8f, 0.1f, 0.24f)));
			}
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
				// Lower edge at 95 cm: at least 12 cm above the guide rail's top edge at 75 cm (the ground may lie 8 cm
				// lower), so the board never sits on the rail
				const float BoardZ = Ground(BoardSpot, Q.Z);
				const FVector Board(BoardSpot.X, BoardSpot.Y, BoardZ + 130.f);
				// Post up to the lower edge of the board, as under the numbered sign
				Parts.FindOrAdd(StoneMat).Add(FTransform(QRot, FVector(BoardSpot.X, BoardSpot.Y, BoardZ + 47.5f),
					FVector(0.07f, 0.07f, 0.95f)));
				Parts.FindOrAdd(Black).Add(FTransform(QRot, Board, FVector(0.08f, 0.7f, 0.7f)));
				for (const float Up : { -1.f, 1.f })
				{
					// The two bars form a chevron pointing the way the road turns: a right-hand bend shows '>'
					Parts.FindOrAdd(White).Add(FTransform(FRotator(QRot.Pitch, QRot.Yaw, QRot.Roll - Up * 40.f * Turn),
						Board + QRot.RotateVector(FVector(-6.f, Turn * 9.f, Up * 11.f)), FVector(0.06f, 0.09f, 0.34f)));
					if (bShapeIsOutAndBack)
					{
						// 122: the same bars on the back point the same way in the world, which is right for the way down too
						Parts.FindOrAdd(White).Add(FTransform(FRotator(QRot.Pitch, QRot.Yaw, QRot.Roll - Up * 40.f * Turn),
							Board + QRot.RotateVector(FVector(6.f, Turn * 9.f, Up * 11.f)), FVector(0.06f, 0.09f, 0.34f)));
					}
				}
				++Arrows;
			}
		}

		const auto AddPole = [&](const FVector& Spot, float GroundZ, const FRotator& Rot)
		{
			Parts.FindOrAdd(PoleColor).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 100.f), FVector(0.07f, 0.07f, 2.f)));
			Parts.FindOrAdd(bSnowPoles ? Black : White).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 185.f), FVector(0.08f, 0.08f, 0.25f)));
			if (!bSnowPoles)
			{
				Parts.FindOrAdd(White).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 125.f), FVector(0.08f, 0.08f, 0.25f)));
			}
			++Poles;
		};
		// 118.2: snowed side paths, over the lake the only edge there is
		for (int32 b = 0; bSnowPoles && b < BranchSplines.Num(); ++b)
		{
			const USplineComponent* Path = IsSnowBranch(b) ? BranchSplines[b].Get() : nullptr;
			const float PathLength = Path ? Path->GetSplineLength() : 0.f;
			for (float D = 2500.f; D < PathLength; D += 5000.f)
			{
				const FVector P = Path->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
				const FVector Right = Path->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
				for (const float SideSign : { -1.f, 1.f })
				{
					const FVector Spot = P + Right * SideSign * (RoadWidthM * 0.5f + 1.5f) * 100.f;
					// none on the lap's road or verge, nor where another side path runs
					if (DistanceToLapCm(FVector2D(Spot)) > RoadWidthM * 50.f + 300.f && !NearBranch(Spot, RoadWidthM * 50.f + 600.f, b))
					{
						AddPole(Spot, Ground(Spot, P.Z), Path->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local));
					}
				}
			}
		}

		// Delineator posts every 50 m: white, a metre tall, with the black band at the top, 90 cm beside the asphalt.
		// Above 1 900 m the snow poles take their place every 50 m, so the edge stays findable under the drifts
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
				const bool bPole = bSnowPoles || P.Z > 190000.f;
				// The guide rail runs at the same 0.9 m as a delineator post: there it marks the edge instead
				if (!bPole && NeedsGuardRail(D, SideSign))
				{
					continue;
				}
				const FVector Spot = P + Right * SideSign * (RoadWidthM * 0.5f + (bPole ? 1.5f : 0.9f)) * 100.f;
				if (bSnowPoles && NearBranch(Spot, RoadWidthM * 50.f + 600.f))
				{
					continue; // 118.2: not in the mouth of a side path (its samples lie 10 m apart)
				}
				const float GroundZ = Ground(Spot, P.Z);
				if (bPole)
				{
					AddPole(Spot, GroundZ, Rot);
				}
				else
				{
					Parts.FindOrAdd(White).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 50.f), FVector(0.1f, 0.1f, 1.f)));
					Parts.FindOrAdd(Black).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 85.f), FVector(0.11f, 0.11f, 0.12f)));
					++Posts;
				}
			}
		}
		if (!Stickers.IsEmpty())
		{
			UInstancedStaticMeshComponent* Comp = AddCubeLayer(StickerMaterial, 60.f);
			if (Comp)
			{
				Comp->AddInstances(Stickers, false);
			}
			UE_LOG(LogTemp, Display, TEXT("WL pass stickers: %d signs"), Stickers.Num());
		}
		UE_LOG(LogTemp, Display, TEXT("WL pass furniture: %d of %d hairpin signs with %d curve arrows, %d delineator posts, %d snow poles"),
			Hairpins, Bends().Num(), Arrows, Posts, Poles);
	}
	if (bPassFurniture || !RoadSigns.IsEmpty()) // 121.4: also without the furniture of a pass, for the villages
	{
		const float End = GeometryEndCm(Length);
		// 71.4 Sella: the signposts of the ring. Every board faces the traffic head-on: thin along the road, its width
		// across it, the post behind it and the text in front. The lower edge stays above 1.8 m, so a board of the
		// width of a road sign never cuts into one of the 71.2 stone walls, whose tops reach at most 1.5 m
		UMaterialInterface* Blue = ColorMaterial(FLinearColor(0.03f, 0.17f, 0.42f), 0.6f);
		// A switchback's numbered sign and its curve arrows stand on the outside of the bend; a pass or town sign
		// that lands in the same metres would cut through them, so it walks back along the road until it is clear
		TArray<float> Apexes;
		for (const FWLHairpin& Hairpin : Bends())
		{
			Apexes.Add(MirrorToAscent(Spline->GetDistanceAlongSplineAtSplineInputKey(Spline->FindInputKeyClosestToWorldLocation(Hairpin.At))));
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
			const USplineComponent* Path = Spline;
			float PathEnd = End;
			if (!bPassFurniture)
			{
				// 121.4: a sign may stand on a side path: the nearest road is meant
				const auto Away = [&Sign](const USplineComponent* S)
				{
					return FVector::DistSquared2D(S->FindLocationClosestToWorldLocation(Sign.At, ESplineCoordinateSpace::World), Sign.At);
				};
				for (const USplineComponent* Branch : BranchSplines)
				{
					if (Away(Branch) < Away(Path))
					{
						Path = Branch;
						PathEnd = Branch->GetSplineLength();
					}
				}
			}
			const auto Place = [&](float At)
			{
				P = Path->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
				Rot = Path->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::Local);
				// The recorded track doubles back on itself for a few metres at a tight switchback (Campolongo: 100°
				// between two points 30 m apart), and the tangent there turns across the road. A board turned with it
				// meets the traffic at 75° and shows its edge or its back, so where the tangent is more than 60° off
				// the direction the traffic comes from over the twenty metres before the board, the board takes that
				// direction: a doubling back is not a bend
				const FVector Approach = (P - Path->GetLocationAtDistanceAlongSpline(FMath::Max(0.f, At - 2000.f),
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
			const float SignAt = Path->GetDistanceAlongSplineAtSplineInputKey(Path->FindInputKeyClosestToWorldLocation(Sign.At));
			float D = FMath::Clamp(Path == Spline.Get() ? MirrorToAscent(SignAt) : SignAt, 300.f, PathEnd - 300.f);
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
			// 122: out and back a town or pass is reached from both sides, so its board is printed on the back too
			const bool bBothSides = bShapeIsOutAndBack && (Sign.Kind == EWLRoadSignKind::Town || Sign.Kind == EWLRoadSignKind::Pass);
			if (bBothSides)
			{
				Parts.FindOrAdd(Face).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(12.f, 0.f, 0.f)), FVector(0.04f, Width * 0.01f, Height * 0.01f)));
			}
			for (int32 Back = 0; Back < (bBothSides ? 2 : 1); ++Back)
			{
				const FRotator Facing(0.f, Rot.Yaw + (Back ? 0.f : 180.f), 0.f);
				const FVector Front = Panel + Rot.RotateVector(FVector(Back ? 15.f : -9.f, 0.f, 0.f));
				if (!Sign.Text.IsEmpty())
				{
					SignText(Sign.Text, NameSize, Front + Rot.RotateVector(FVector(0.f, 0.f, NameUp)), Facing, Ink);
				}
				if (!Sign.Detail.IsEmpty())
				{
					SignText(Sign.Detail, DetailSize, Front + Rot.RotateVector(FVector(0.f, 0.f, DetailUp)), Facing, Ink);
				}
			}
			KeepOut.Add(FVector(Spot.X, Spot.Y, 220.f));
			++SignBoards;
		}
		UE_LOG(LogTemp, Display, TEXT("WL road signs: %d of %d boards"), SignBoards, RoadSigns.Num());
	}

	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	UE_LOG(LogTemp, Display, TEXT("WL signs: %d km stones, %d junctions, %d place boards (%s)"), Stones, Junctions, Boards, *World);
}

// 104.9b: the same furniture for the rest of a road network. AddSigns and AddAds read edge 0 only; here every
// further data edge gets its kilometre stones and advertising boards, and every junction of three or more arms
// an arrow sign on each approach, pointing to the side the other arms leave to.
void AWLRoad::AddNetworkFurniture()
{
	if (!bNetworkMode || NetworkData.Edges.Num() < 2)
	{
		return;
	}
	UMaterialInterface* White = ColorMaterial(FLinearColor(0.93f, 0.92f, 0.88f), 0.75f);
	UMaterialInterface* Green = ColorMaterial(FLinearColor(0.04f, 0.28f, 0.13f), 0.7f);
	UMaterialInterface* StoneMat = ColorMaterial(FLinearColor(0.28f, 0.28f, 0.3f), 0.55f);
	UMaterialInterface* Ad = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Ad.M_Ad"));
	if (!Ad)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL ads: M_Ad missing, no boards built along the network"));
	}
	UMaterialInterface* Legs = ColorMaterial(FLinearColor(0.18f, 0.18f, 0.2f), 0.7f);
	const FBox2D TerrainB = LandscapeBounds();
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	int32 Stones = 0, Signs = 0, Boards = 0;

	auto SplineOf = [this](int32 Index) -> USplineComponent*
	{
		if (Index == 0)
		{
			return Spline.Get();
		}
		return BranchSplines.IsValidIndex(Index - 1) ? BranchSplines[Index - 1].Get() : nullptr;
	};
	// The terrain carries the furniture; where it drops away or something already stands, the spot is skipped
	auto Free = [&](const FVector& Spot, float RoadZ)
	{
		if (TerrainHeight(FVector2D(Spot)) < RoadZ - 75.f)
		{
			return false;
		}
		for (const FVector& Other : KeepOut)
		{
			if (FVector2D::DistSquared(FVector2D(Other), FVector2D(Spot)) < FMath::Square(FMath::Max(200.f, Other.Z)))
			{
				return false;
			}
		}
		return true;
	};
	auto GroundAt = [&](const FVector& Spot, float RoadZ)
	{
		return FMath::Max(LandscapeHeight(FVector2D(Spot), TerrainB), RoadZ - 8.f);
	};
	const float HalfM = RoadWidthM * 0.5f;

	for (int32 e = 1; e < NetworkData.Edges.Num(); ++e)
	{
		const FWLNetworkEdgeDef& Edge = NetworkData.Edges[e];
		USplineComponent* S = SplineOf(e);
		// 105.10: no kilometre stones or ad boards beside the sand tracks of the dunes (the junction signs below
		// stay, they point the way)
		if (!S || !Edge.Bridge.IsEmpty() || IsSandEdge(e))
		{
			continue;
		}
		const float L = S->GetSplineLength();
		// Kilometre stones as on edge 0, 60 m clear of either junction
		for (float D = 100000.f; D < L - 6000.f; D += 100000.f)
		{
			const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FVector Spot = P + Right * (HalfM + 1.3f) * 100.f;
			if (!Free(Spot, P.Z))
			{
				continue;
			}
			const FRotator Rot = S->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const float GroundZ = GroundAt(Spot, P.Z);
			Parts.FindOrAdd(White).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 40.f), FVector(0.24f, 0.16f, 0.8f)));
			Parts.FindOrAdd(Green).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 86.f), FVector(0.26f, 0.18f, 0.12f)));
			KeepOut.Add(FVector(Spot.X, Spot.Y, 150.f));
			++Stones;
		}
		// Advertising boards one side per spot, so the long edges do not fill up with five-metre boards
		if (!Ad)
		{
			continue;
		}
		const int32 Spots = L > 600000.f ? 2 : 1;
		for (int32 k = 0; k < Spots; ++k)
		{
			const float D = L * (Spots == 2 ? (k == 0 ? 0.3f : 0.7f) : 0.5f);
			if (D < 8000.f || D > L - 8000.f)
			{
				continue; // 80 m clear of the junctions, so the board never stands in a junction mouth
			}
			const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			const FVector Right = S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			// Two metres off the asphalt: the corridor blends into the natural ground from 5.5 m out, and a
			// board on the falling slope beyond would hang over the verge. The preferred side alternates; on
			// the coast one of them often falls away, so the other is tried before the spot is dropped.
			const float First = (e + k) % 2 ? 1.f : -1.f;
			float Side = 0.f;
			FVector Spot = FVector::ZeroVector;
			for (const float Try : { First, -First })
			{
				const FVector Candidate = P + Right * Try * (HalfM + 2.f) * 100.f;
				if (Free(Candidate, P.Z))
				{
					Side = Try;
					Spot = Candidate;
					break;
				}
			}
			if (Side == 0.f)
			{
				continue;
			}
			const FRotator Rot = S->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			FRotator BoardRot = Rot;
			BoardRot.Yaw -= Side * 25.f;
			// The legs stand on the baked surface like AddAds, not on the shoulder rule of the small signs
			const float Ground = LandscapeHeight(FVector2D(Spot), TerrainB);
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

	auto BoardText = [&](const FString& What, float Size, const FVector& Where, float Yaw, const FColor& Ink)
	{
		UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
		Text->SetText(FText::FromString(What));
		Text->SetTextRenderColor(Ink);
		Text->SetWorldSize(Size);
		Text->SetCullDistance(20000.f); // as the boards, see AddSigns
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextCenter);
		Text->SetupAttachment(RootComponent);
		Text->RegisterComponent();
		Text->SetWorldLocationAndRotation(Where, FRotator(0.f, Yaw, 0.f));
	};
	// 125.1: a white board with the name of the town for those who arrive, on their right, and struck through for those
	// who leave, on theirs. Names of places are proper names and stay as they are in every language
	const TArray<FWLPlaceBoard> TownBoards = WLPlaceBoards(NetworkData.Edges, NetworkData.Places);
	UMaterialInterface* Red = ColorMaterial(FLinearColor(0.55f, 0.03f, 0.03f), 0.7f);
	int32 Towns = 0, TownSigns = 0;
	for (const FWLNetworkPlaceDef& Place : NetworkData.Places)
	{
		Towns += WLIsTown(Place) ? 1 : 0;
	}
	for (const FWLPlaceBoard& Board : TownBoards)
	{
		const USplineComponent* S = SplineOf(Board.Edge);
		if (!S)
		{
			continue;
		}
		const float D = FMath::Clamp(Board.AlongM * 100.f, 0.f, S->GetSplineLength());
		const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
		const FString& Name = NetworkData.Places[Board.Place].Name;
		for (const bool bLeaving : { false, true })
		{
			FRotator Rot(0.f, S->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw, 0.f);
			Rot.Yaw += Board.bTownAtStart != bLeaving ? 180.f : 0.f; // the way its reader rides
			const FVector Spot = P + Rot.RotateVector(FVector(0.f, (HalfM + 1.8f) * 100.f, 0.f));
			if (!Free(Spot, P.Z))
			{
				continue;
			}
			const float GroundZ = GroundAt(Spot, P.Z);
			const FVector Panel(Spot.X, Spot.Y, GroundZ + 225.f);
			for (const float End : { -1.f, 1.f })
			{
				Parts.FindOrAdd(StoneMat).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 125.f) + Rot.RotateVector(FVector(9.f, End * 75.f, 0.f)), FVector(0.08f, 0.08f, 2.7f)));
			}
			Parts.FindOrAdd(StoneMat).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(4.f, 0.f, 0.f)), FVector(0.05f, 2.2f, 0.74f)));
			Parts.FindOrAdd(White).Add(FTransform(Rot, Panel, FVector(0.05f, 2.1f, 0.64f)));
			BoardText(Name, FMath::Min(38.f, 340.f / FMath::Max(1, Name.Len())), Panel - Rot.RotateVector(FVector(6.f, 0.f, 0.f)), Rot.Yaw + 180.f, FColor(12, 12, 12));
			if (bLeaving)
			{
				Parts.FindOrAdd(Red).Add(FTransform(FRotator(0.f, Rot.Yaw, 16.f), Panel - Rot.RotateVector(FVector(3.f, 0.f, 0.f)), FVector(0.02f, 2.05f, 0.07f)));
			}
			KeepOut.Add(FVector(Spot.X, Spot.Y, 200.f));
			++TownSigns;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL place boards: %d boards for %d places"), TownSigns, Towns);

	// Junction signs: at every node of three or more arms, 20 m before the node on each approach
	TMap<FString, int32> Degree;
	for (const FWLNetworkEdgeDef& Edge : NetworkData.Edges)
	{
		++Degree.FindOrAdd(Edge.FromNode);
		++Degree.FindOrAdd(Edge.ToNode);
	}
	for (const TPair<FString, int32>& Node : Degree)
	{
		if (Node.Value < 3)
		{
			continue;
		}
		for (int32 e = 0; e < NetworkData.Edges.Num(); ++e)
		{
			const FWLNetworkEdgeDef& Edge = NetworkData.Edges[e];
			const bool bFrom = Edge.FromNode == Node.Key;
			if (!bFrom && Edge.ToNode != Node.Key)
			{
				continue;
			}
			USplineComponent* S = SplineOf(e);
			if (!S || !Edge.Bridge.IsEmpty())
			{
				continue;
			}
			const float L = S->GetSplineLength();
			const float D = bFrom ? 2000.f : L - 2000.f;
			const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			FRotator Rot = S->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			FVector Right = S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			if (bFrom)
			{
				// The rider comes up this edge backwards, so the junction lies at its start
				Rot.Yaw += 180.f;
				Right = -Right;
			}
			const FVector Spot = P + Right * (HalfM + 1.3f) * 100.f;
			if (!Free(Spot, P.Z))
			{
				continue;
			}
			// 125.1: one board per arm, naming where it leads, with an arrow to its side
			struct FArm { FString Name; float Turn; };
			TArray<FArm> Arms;
			for (int32 o = 0; o < NetworkData.Edges.Num(); ++o)
			{
				const FWLNetworkEdgeDef& Other = NetworkData.Edges[o];
				const bool bOtherFrom = Other.FromNode == Node.Key;
				const USplineComponent* OS = o != e && (bOtherFrom || Other.ToNode == Node.Key) ? SplineOf(o) : nullptr;
				const FString Name = OS ? WLArmDestination(NetworkData.Edges, NetworkData.Places, o, Node.Key) : FString();
				if (Name.IsEmpty())
				{
					continue;
				}
				const float OL = OS->GetSplineLength();
				const FVector AtNode = OS->GetLocationAtDistanceAlongSpline(bOtherFrom ? 0.f : OL, ESplineCoordinateSpace::Local);
				const FVector Outward = (OS->GetLocationAtDistanceAlongSpline(bOtherFrom ? 2000.f : OL - 2000.f, ESplineCoordinateSpace::Local) - AtNode).GetSafeNormal2D();
				Arms.Add({ Name, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Outward, Right),
					FVector::DotProduct(Outward, Rot.Vector().GetSafeNormal2D())))) });
			}
			Arms.Sort([](const FArm& X, const FArm& Y) { return FMath::Abs(X.Turn) < FMath::Abs(Y.Turn); }); // straight on first
			const float GroundZ = GroundAt(Spot, P.Z);
			Parts.FindOrAdd(StoneMat).Add(FTransform(Rot, FVector(Spot.X, Spot.Y, GroundZ + 95.f + 22.f * Arms.Num()), FVector(0.1f, 0.12f, 1.9f + 0.44f * Arms.Num())));
			for (int32 a = 0; a < Arms.Num(); ++a)
			{
				const float ArrowSide = Arms[a].Turn < 0.f ? -1.f : 1.f;
				const bool bAhead = FMath::Abs(Arms[a].Turn) < 25.f;
				const FVector Panel(Spot.X, Spot.Y, GroundZ + 215.f + 44.f * (Arms.Num() - 1 - a));
				const FVector Arrow = Panel + Rot.RotateVector(FVector(-14.f, ArrowSide * 82.f, 0.f));
				Parts.FindOrAdd(Green).Add(FTransform(Rot, Panel + Rot.RotateVector(FVector(-10.f, 0.f, 0.f)), FVector(0.06f, 2.1f, 0.4f)));
				// A chevron of two bars: '>' to the side of the arm, '^' straight on
				for (const float Up : { -1.f, 1.f })
				{
					Parts.FindOrAdd(White).Add(bAhead
						? FTransform(FRotator(Rot.Pitch, Rot.Yaw, Rot.Roll + Up * 45.f), Arrow + Rot.RotateVector(FVector(0.f, Up * 6.f, 0.f)), FVector(0.03f, 0.2f, 0.05f))
						: FTransform(FRotator(Rot.Pitch, Rot.Yaw, Rot.Roll + ArrowSide * Up * 45.f), Arrow + Rot.RotateVector(FVector(0.f, 0.f, Up * 6.f)), FVector(0.03f, 0.2f, 0.05f)));
				}
				BoardText(Arms[a].Name, FMath::Min(24.f, 250.f / FMath::Max(1, Arms[a].Name.Len())), Panel + Rot.RotateVector(FVector(-14.f, -ArrowSide * 16.f, 0.f)),
					Rot.Yaw + 180.f, FColor::White);
			}
			KeepOut.Add(FVector(Spot.X, Spot.Y, 160.f));
			++Signs;
		}
	}

	AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	UE_LOG(LogTemp, Display, TEXT("WL signs: network: %d km stones, %d junction signs, %d ad boards"), Stones, Signs, Boards);
}

// 87.8: the imported sign meshes (Sketchfab "Road pack", CC BY 4.0, cut by Scripts/make_sketchfab_models.py)
// along the verge, one every 220 m. A board's UVs point into one of six atlas textures, so a sign cannot use
// the colour materials of AddSigns — it needs an M_Sign instance carrying its atlas.
void AWLRoad::AddTrafficSigns()
{
	const bool bOwn = OwnSignMesh != nullptr; // 123.1
	struct FKind { const TCHAR* Mesh; const TCHAR* Atlas; };
	static const FKind Kinds[] = {
		// 121.1: what the prints really show (cells of the atlas looked at one by one), now that they face the rider
		{ TEXT("Rambu_Prohibition_A9"),  TEXT("RambuProhibitionA") },  // no cars
		{ TEXT("Rambu_Prohibition_A6"),  TEXT("RambuProhibitionA") },  // no motorcycles
		{ TEXT("Rambu_Prohibition_A10"), TEXT("RambuProhibitionA") },  // no lorries
		{ TEXT("CommandSigns_A10"),      TEXT("CommandSign_A") },      // arrow
	};
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Sign.M_Sign"));
	if (!Base && !bOwn)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL traffic signs: M_Sign missing (run Scripts/setup_materials.py), none placed"));
		return;
	}
	UStaticMesh* Meshes[UE_ARRAY_COUNT(Kinds)] = {};
	UMaterialInterface* Mats[UE_ARRAY_COUNT(Kinds)] = {};
	Meshes[0] = OwnSignMesh;
	for (int32 Kind = 0; Kind < UE_ARRAY_COUNT(Kinds) && !bOwn; ++Kind)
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
	for (float D = 30000.f; D < GeometryEndCm(Length) - 30000.f; D += bOwn ? OwnSignEveryM * 100.f : 22000.f, ++Index)
	{
		const int32 Kind = bOwn ? 0 : Index % UE_ARRAY_COUNT(Kinds);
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
		// 121.1: the board's normal is the mesh's own -X, so with the road's yaw the print looks back at the rider
		const FRotator Yaw(0.f, Rot.Yaw, 0.f);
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
		if (!bOwn)
		{
			Comp->SetMaterial(0, Mats[Pair.Key]);
		}
		if (!bOwn && Meshes[Pair.Key]->GetStaticMaterials().Num() > 1)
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
	TArray<UMaterialInterface*> Mats;
	if (GetWorld() && GetWorld()->GetMapName().Contains(TEXT("Ice")))
	{
		// 118.1: patches of trodden snow instead of brown road damage; the random draws below stay the same
		if (UMaterialInterface* Snow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_SnowPatch.MI_SnowPatch")))
		{
			Mats.Add(Snow);
		}
	}
	else
	{
		Mats = DecalMaterials();
	}
	UE_LOG(LogTemp, Display, TEXT("WL road decals: %d material(s) found"), Mats.Num());
	if (Mats.IsEmpty())
	{
		return;
	}

	const float Length = Spline->GetSplineLength();
	const FString MapName = GetWorld() ? GetWorld()->GetMapName() : FString();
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
		// Share of the room left and right of the middle; the patch's size and turn decide below how much there is
		const float Lateral = Rng.FRandRange(-1.f, 1.f);
		// A decal projects along its local +X, so the pitch turns it face down; the yaw turns the pattern.
		// DecalSize is a half extent: 6 cm of projection reaches the asphalt and no rider, 0.8–1.6 m of
		// footprint makes a 1.6–3.2 m patch
		UDecalComponent* Decal = NewObject<UDecalComponent>(this, NAME_None, RF_Transient);
		Decal->SetDecalMaterial(Mats[Rng.RandRange(0, Mats.Num() - 1)]);
		Decal->DecalSize = FVector(6.f, Rng.FRandRange(80.f, 160.f), Rng.FRandRange(80.f, 160.f));
		Decal->SetCanEverAffectNavigation(false);
		Decal->SetupAttachment(RootComponent);
		Decal->RegisterComponent();
		const float Yaw = Rng.FRandRange(0.f, 360.f);
		if (!MapName.Contains(TEXT("Ice")) && WLPhysics::IsSoft(WLSoftGround::SurfaceAt(MapName, WLPhysics::ESurface::Asphalt, D / Length)))
		{
			Decal->DestroyComponent(); // 123.1: no broken asphalt on sand or grass (the snow patches of Ice may stay); after the draws, so the others stay
			continue;
		}
		// 113.1: the whole patch between the edge lines. Before, a third of them ran under the line, over the
		// asphalt edge or up the kerb. The order of the draws is the old one: size, turn and place along the road stay
		const float Reach = FVector2D(Decal->DecalSize.Y, Decal->DecalSize.Z).Size();
		float Bend = 0.f;
		for (const float Way : { -1.f, 1.f })
		{
			Bend = FMath::Max(Bend, float(FMath::Abs((Spline->GetLocationAtDistanceAlongSpline(D + Way * Reach,
				ESplineCoordinateSpace::Local) - P).Dot(Right))));
		}
		const float Room = WLDecalRoomCm(RoadWidthM, FVector2D(Decal->DecalSize.Y, Decal->DecalSize.Z),
			FMath::DegreesToRadians(Yaw - (Right.Rotation().Yaw - 90.f)), Bend);
		// Spline points are actor-local, so the decal goes in relative space (a world transform before
		// registration would be taken as relative and shift every decal by the actor's own placement)
		Decal->SetRelativeLocationAndRotation(P + Right * Lateral * Room + FVector(0.f, 0.f, 2.f), FRotator(-90.f, Yaw, 0.f));
		++Count;
	}
	UE_LOG(LogTemp, Display, TEXT("WL road decals: %d placed"), Count);
}

// 95.3: boards on the street-facing walls of the city blocks. Scatter() recorded every building face that looks at
// the road; every twentieth carries a board at first-floor height. 113.1: no decals beside them any more — the
// only decals there are show road damage, which made cracked asphalt of the facades.
// Hanging on the wall the scatter really built, they follow fronts that stand 13–20.5 m out and skip the gaps
// between the blocks — a fixed offset in front of the row would float in a gap half of the time.
void AWLRoad::AddWallArt()
{
	if (BuildingWalls.IsEmpty())
	{
		return;
	}
	if (bNeonWorld) // 117.2: signs instead of the boards
	{
		AddNeonWallSigns();
		return;
	}
	UMaterialInterface* Ad = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Ad.M_Ad"));
	TMap<UMaterialInterface*, TArray<FTransform>> Parts;
	int32 Boards = 0;
	for (int32 i = 0; i < BuildingWalls.Num(); ++i)
	{
		const FWLBuildingWall& Wall = BuildingWalls[i];
		if (Ad && i % 20 == 3)
		{
			// Thin axis across the road, so the face looks at the street
			// 15 cm in front of the recorded face, which is the bounds surface and already lies ~0.3 m outside the
			// wall (cornice). Flush with that plane the board stayed invisible in the render (tested 0/1/3 m)
			// 113.3: 5.35 m up instead of 4.6, over the signs of the shops, which end at 3.6 m
			const float Proud = 15.f;
			Parts.FindOrAdd(Ad).Add(FTransform(FRotator(0.f, Wall.RoadYaw, 0.f),
				Wall.Face - FRotator(0.f, Wall.NormalYaw, 0.f).Vector() * Proud + FVector(0.f, 0.f, 535.f),
				FVector(5.5f, 0.12f, 2.6f)));
			++Boards;
		}
	}
	if (Ad && !Parts.IsEmpty())
	{
		AddCubeParts(this, RootComponent, CubeMesh, Parts, false);
	}
	UE_LOG(LogTemp, Display, TEXT("WL wall art: %d boards on %d wall(s)"), Boards, BuildingWalls.Num());
}

// 23.8 Coast world: a few boats out on the sea. Each one steps seawards from the road until the water is deep
// enough for the keel, so no boat sits on the beach. Keel 2.5 m under the water like the harbour ships.
// 104.11: a network has water on every side, so the boat steps off the road in four directions instead of +X.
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
	FRandomStream Rng(Seed * 31 + 29);
	int32 Placed = 0;
	// Out from the road in Dir until at least NeedCm of water lie behind the waterline (120 m: 6 m deep at the
	// shallowest beach); false when the road runs too far inland on that side
	auto WaterSpot = [&](const FVector2D& From, const FVector2D& Dir, float NeedCm, FVector2D& Out)
	{
		for (float Step = 0.f; Step < 200000.f; Step += 1000.f)
		{
			Out = From + Dir * Step;
			if (CoastDistance(Out) > NeedCm)
			{
				return true;
			}
		}
		return false;
	};
	auto Boat = [&](const FVector2D& Spot)
	{
		const FRotator Rot(0.f, Rng.FRandRange(0.f, 360.f), 0.f);
		// 105.8: every ship model carries its waterline at z 0 (the Fab boats by make_fab_models.py's waterline
		// option, the Poly Haven ships as modelled, their keels 2.0-2.4 m down); the old -2.5 m under the keel
		// lifted the Dutch ship 0.5 m
		FVector Location = FVector(Spot, 0.f);
		Location -= Rot.RotateVector(Ship.GetCenter() * FVector(1.f, 1.f, 0.f));
		for (UStaticMesh* Part : SeaBoats)
		{
			if (Part)
			{
				Structures.FindOrAdd(Part).Add(FTransform(Rot, Location));
			}
		}
		++Placed;
	};
	// 87.4: a pair of channel buoys 25 m apart, each the first spot out from the road with 40 m of water to the
	// shore, floating with a third of their height under water.
	// ponytail: one lateral mesh for both, no red/green pair; a second mesh or a tint per instance would add it
	auto Buoys = [&](const FVector2D& From, const FVector2D& Dir, const FVector2D& Along)
	{
		if (!SeaMark)
		{
			return;
		}
		const FBox Mark = SeaMark->GetBoundingBox();
		const FVector Centre = Mark.GetCenter();
		for (const float Side : { -1250.f, 1250.f })
		{
			for (float Step = 0.f; Step < 200000.f; Step += 500.f)
			{
				const FVector2D Buoy = From + Along * Side + Dir * Step;
				if (CoastDistance(Buoy) > 4000.f)
				{
					Structures.FindOrAdd(SeaMark).Add(FTransform(
						FVector(Buoy.X - Centre.X, Buoy.Y - Centre.Y, -Mark.Min.Z - Mark.GetSize().Z / 3.f)));
					break;
				}
			}
		}
	};
	// 105.8: 40 slots on the holiday coast instead of 14 (about 20-25 boats: inland slots find no water), so a
	// cruiser is usually in view from the shore roads
	const int32 Count = WLLife::Count(bNetworkMode && !LandField.IsEmpty() ? 40 : 3, WLLife::Get());
	if (bNetworkMode && !LandField.IsEmpty())
	{
		// Slots spread over the edges, every edge at its middle first, then at a quarter and at three quarters
		// of its length; the first side with open water wins
		TArray<USplineComponent*> Splines;
		Splines.Add(Spline);
		for (const TObjectPtr<USplineComponent>& Branch : BranchSplines)
		{
			Splines.Add(Branch);
		}
		for (int32 k = 0; k < Count && k < 3 * Splines.Num(); ++k)
		{
			USplineComponent* S = Splines[k % Splines.Num()];
			if (!S)
			{
				continue;
			}
			static const float Along[] = { 0.5f, 0.25f, 0.75f };
			const float D = Along[k / Splines.Num()] * S->GetSplineLength();
			const FVector P = S->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			// The middle of a bridge edge already lies over open water: a boat there would stand under the deck
			if (CoastDistance(FVector2D(P)) > 0.f)
			{
				continue;
			}
			const FVector R = S->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			const FVector T = S->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D();
			for (const FVector2D Dir : { FVector2D(R), -FVector2D(R), FVector2D(T), -FVector2D(T) })
			{
				FVector2D Spot;
				if (!WaterSpot(FVector2D(P), Dir, 12000.f, Spot))
				{
					continue;
				}
				// 125.1: about every third one is under way along the shore, where a course is free; every second of those sails
				const bool bSail = k % 6 == 0 && !HarborSailboats.IsEmpty();
				if (k % 3 != 0 || !LaunchBoat(bSail ? HarborSailboats : SeaBoats, Spot, FVector2D(-Dir.Y, Dir.X)))
				{
					Boat(Spot);
				}
				Buoys(FVector2D(P), Dir, FVector2D(-Dir.Y, Dir.X));
				break;
			}
		}
	}
	else
	{
		const float Length = Spline->GetSplineLength();
		const FVector2D Out(1.f, 0.f);
		for (int32 k = 0; k < Count; ++k)
		{
			const float D = (k + 0.5f) / Count * Length;
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local);
			FVector2D Spot;
			if (!WaterSpot(FVector2D(P), Out, 12000.f, Spot))
			{
				continue;
			}
			Boat(Spot);
			Buoys(FVector2D(P), Out, FVector2D(0.f, 1.f));
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL sea boats: %d, %d under way"), Placed, Sailing.Num());
}

// 122: the numbered bends of a recorded climb along the lap, for the note in front of each (WLHairpins.h)
void AWLRoad::GetHairpins(TArray<WLHairpins::FBend>& Out) const
{
	Out.Reset();
	for (const FWLHairpin& Hairpin : HairpinSigns)
	{
		WLHairpins::FBend& Bend = Out.AddDefaulted_GetRef();
		Bend.AtCm = MirrorToAscent(Spline->GetDistanceAlongSplineAtSplineInputKey(Spline->FindInputKeyClosestToWorldLocation(Hairpin.At)));
		Bend.Number = Hairpin.Number;
		const auto HeightAt = [this](float D) { return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Z; };
		Bend.bUphill = HeightAt(Bend.AtCm + 5000.f) > HeightAt(FMath::Max(Bend.AtCm - 5000.f, 0.f));
	}
	WLHairpins::Group(Out);
}

// 122: the top of a climb from its last bend on, in cm: the highest point before the road falls 30 m below it
float AWLRoad::ClimbTopCm(float FromCm) const
{
	const float Length = Spline->GetSplineLength();
	float Top = Spline->GetLocationAtDistanceAlongSpline(FromCm, ESplineCoordinateSpace::Local).Z;
	for (float D = FromCm; D < Length; D += 2000.f)
	{
		const float Z = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Z;
		Top = FMath::Max(Top, Z);
		if (Z < Top - 3000.f)
		{
			break;
		}
	}
	return Top;
}

// Pose of the living world at LifeTime: birds, flags, cars and animals along the lap, near the player only
void AWLRoad::PoseLife(const FVector* Player)
{
	// With Player only what is in view range; without (while building) everything
	auto Near = [Player](const FVector& At, float RangeCm) { return !Player || FVector::DistSquared(At, *Player) < RangeCm * RangeCm; };
	PoseTrain(Player); // 113.4
	PoseBoats(Player); // 125.1
	for (const FBird& Bird : Birds)
	{
		if (!Near(Bird.Center, Bird.bGlide ? (Bird.Wings[1] ? 45000.f : 65000.f) : 30000.f)) // wings disappear from 250 m (AddBox), of a bird of prey from 400 m
		{
			continue;
		}
		const float Angle = Bird.Phase + LifeTime * Bird.Speed;
		const FVector Body = Bird.Center + FVector(FMath::Cos(Angle) * Bird.Radius, FMath::Sin(Angle) * Bird.Radius, FMath::Sin(Angle * 2.f) * 150.f);
		const float Yaw = FMath::RadiansToDegrees(Angle) + FMath::Sign(Bird.Speed) * 90.f; // tangential to the circle
		if (bNeonWorld) // 117.4: a drone hangs level
		{
			Bird.Wings[0]->SetRelativeLocationAndRotation(Body, FRotator(0.f, Yaw, 0.f));
			Bird.Wings[1]->SetRelativeLocationAndRotation(Body - FVector(0.f, 0.f, 9.f), FRotator(0.f, Yaw, 0.f));
			continue;
		}
		if (Bird.Body) // 125.5: a gull leans into its circle, its wings turn in the shoulders
		{
			const FRotator Lean(0.f, Yaw, FMath::Sign(Bird.Speed) * 18.f);
			Bird.Body->SetRelativeLocationAndRotation(Body, Lean);
			const float Beat = WLCoast::GullFlapDeg(FMath::Abs(Angle), LifeTime, Bird.Phase * 5.f);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				Bird.Wings[Side]->SetRelativeLocationAndRotation(Body, Lean.Quaternion() * FRotator(0.f, 0.f, Side ? -Beat : Beat).Quaternion());
			}
			continue;
		}
		if (!Bird.Wings[1]) // 123.4: a vulture, 12 degrees into its circle
		{
			Bird.Wings[0]->SetRelativeLocationAndRotation(Body, FRotator(0.f, Yaw, 12.f * FMath::Sign(Bird.Speed)));
			continue;
		}
		const float Flap = Bird.bGlide ? 8.f : 10.f + 30.f * FMath::Sin(LifeTime * 9.f + Bird.Phase * 5.f);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float S = Side ? 1.f : -1.f;
			const FRotator Rot(0.f, Yaw, S * Flap);
			Bird.Wings[Side]->SetRelativeLocationAndRotation(Body + Rot.RotateVector(FVector(0.f, S * Bird.WingCm, 0.f)), Rot);
		}
	}
	PoseWheel(Player); // 113.4
	PoseCabins(Player); // 122
	PoseCountry(Player); // 121.4
	PoseDesert(Player); // 123.4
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
	if (Airship) // 117.4: over the middle of the road, between the towers of the canyon; out of sight beyond 800 m
	{
		const float Length = Spline->GetSplineLength();
		const WLNeon::FShuttle Way = WLNeon::Shuttle(LifeTime, 0.16f * Length, 700.f);
		const float D = 0.01f * Length + Way.At;
		const FVector At = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local) + FVector(0.f, 0.f, 8500.f);
		const bool bNear = Near(At, 80000.f);
		Airship->SetVisibility(bNear, true);
		if (bNear)
		{
			Airship->SetRelativeLocationAndRotation(At, FRotator(0.f, Spline->GetRotationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Yaw + Way.TurnDeg, 0.f));
		}
	}
	bool bCarLights = false; // 117.2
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
		for (int32 End = 0; CarLights[0] && End < 2; ++End) // 117.2
		{
			for (int32 k = 0; k < 2; ++k)
			{
				CarLightPlaces[End][(&Car - Cars.GetData()) * 2 + k] = FTransform(Rot, Origin + Rot.RotateVector(FVector(
					(End == 0 ? 1.f : -1.f) * (Car.LengthCm * 0.5f + 1.f), (k == 0 ? 1.f : -1.f) * (Car.HalfWidthCm - 32.f), 65.f)),
					FVector(0.03f, 0.28f, 0.14f));
			}
			bCarLights = true;
		}
	}
	for (int32 End = 0; bCarLights && End < 2; ++End)
	{
		CarLights[End]->BatchUpdateInstancesTransforms(0, CarLightPlaces[End], false, false, false);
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
		const TArray<FAnimalPart>& Parts = Animal.bModel ? AnimalModels(Animal.Kind) : AnimalParts[Animal.Kind];
		for (int32 k = 0; k < Parts.Num(); ++k)
		{
			const FAnimalPart& Part = Parts[k];
			FVector Offset = Part.Offset;
			FQuat Rot = Facing;
			switch (Part.Motion)
			{
			case EMotion::Leg: // diagonal pairs swing together
				if (Animal.bModel)
				{
					// 119.4: about the joint. 34 degrees on 35 cm of leg are the 20 cm the body moves in that time: no sliding
					Rot = Facing * FRotator(34.f * FMath::Sin(Gait) * ((Offset.X > 0.f) == (Offset.Y > 0.f) ? 1.f : -1.f), 0.f, 0.f).Quaternion();
					break;
				}
				Offset.X += FMath::Sin(Gait) * Part.Size.GetMax() * 15.f * ((Offset.X > 0.f) == (Offset.Y > 0.f) ? 1.f : -1.f);
				break;
			case EMotion::Wiggle:
				Offset.Y += FMath::Sin(Gait * 1.2f - Offset.X * 0.05f) * 10.f;
				break;
			case EMotion::Wing:
			{
				if (Animal.bModel)
				{
					Rot = Facing * WLAnimals::WingTurn(FMath::Sign(Offset.Y), Flap);
					break;
				}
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

// 113.4 Street light at night: see WLStreetLights.h
void AWLRoad::AddLampLights()
{
	static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("wlnolamps")); // to measure what the lights cost
	if (!(bLampLights || bNeonWorld) || bOff || LampHeads.IsEmpty())
	{
		return;
	}
	for (int32 i = 0; i < WLStreetLights::PoolSize; ++i)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(0.f);
		Light->SetAttenuationRadius(WLStreetLights::RadiusCm);
		Light->SetSourceRadius(12.f); // the lantern, not a point: a wider streak on wet asphalt
		Light->SetLightColor(WLStreetLights::Color);
		Light->SetCastShadows(false);
		Light->SetAffectGlobalIllumination(false); // no relighting of the Lumen scene for lights that move on every second
		Light->SetVisibility(false);
		Light->SetupAttachment(RootComponent);
		Light->RegisterComponent();
		LampPool.Add(Light);
	}
	UE_LOG(LogTemp, Display, TEXT("WL lamp lights: %d lights for %d lamps"), LampPool.Num(), LampHeads.Num());
}

void AWLRoad::UpdateLampLights(const FVector& Player, const FVector& Forward, float DeltaSeconds, bool bMatch)
{
	const float Night = WLDayNight::CurrentNight(); // the level the panes and windows glow with
	for (int32 i = 0; i < FireLights.Num(); ++i) // 119.2
	{
		FireLights[i]->SetVisibility(Night > 0.f);
		FireLights[i]->SetIntensity((FireCandela.IsValidIndex(i) && FireCandela[i] > 0.f ? FireCandela[i] : 400.f) * Night * (0.9f + 0.06f * FMath::Sin(LifeTime * 11.f + 2.f * i) + 0.04f * FMath::Sin(LifeTime * 17.f + i)));
	}
	if (LampPool.IsEmpty())
	{
		return;
	}
	if (bMatch)
	{
		LampSlots.Match(LampHeads, Player, Forward, Night > 0.f && WLDetail::Get() >= 1); // from Mittel on
	}
	LampSlots.Fade(DeltaSeconds);
	for (int32 i = 0; i < LampPool.Num(); ++i)
	{
		const WLStreetLights::FSlot& Slot = LampSlots.Slots[i];
		const float Power = Slot.Power() * Night;
		if (Power > 0.f)
		{
			LampPool[i]->SetRelativeLocation(LampHeads[Slot.Lamp]); // returns early while the lamp stays the same
			LampPool[i]->SetLightColor(LampColors[Slot.Lamp]); // 117.1
			LampPool[i]->SetIntensity(WLStreetLights::Candela * Power);
		}
		LampPool[i]->SetVisibility(Power > 0.f);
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
	if (Pawn && AnimalSet == 1)
	{
		TickFlutter(Player, Forward, DeltaSeconds); // 119.4
	}
	PoseStationMoving(Player);
	// 46.2: the crowd around the rider is re-picked every quarter second, so figures turn over before they
	// would visibly pop and the search never runs per frame
	CrowdClock += DeltaSeconds;
	UpdateLampLights(Player, Forward, DeltaSeconds, CrowdClock >= 0.25f); // 113.4: on the same beat
	if (CrowdClock >= 0.25f)
	{
		CrowdClock = 0.f;
		UpdateCrowd(Pawn ? &Player : nullptr, Forward);
	}
	// The walking twins move every frame; the pool above only decides who is one of them
	MoveCrowd(Pawn ? &Player : nullptr, Forward, DeltaSeconds);
}
