#include "WLBike.h"
#include "WLLook.h"
#include "WLNameTags.h"
#include "WLAmbience.h"
#include "WLAudio.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "WLDayNight.h"
#include "WLParticles.h"
#include "WLSeason.h"
#include "WLWeather.h"
#include "WLDetail.h"
#include "WLHud.h"
#include "WLPhysics.h"
#include "WLPowerSource.h"
#include "WLProfile.h"
#include "WLGear.h"
#include "WLSettings.h"
#include "WLWorlds.h"
#include "WLBadges.h"
#include "WLRecords.h"
#include "WLWorkout.h"
#include "WLRoad.h"
#include "WLTracks.h"
#include "WLRace.h"
#include "WLRide.h"
#include "WLFit.h"
#include "WLBle.h"
#include "WLAnt.h"
#include "Components/SplineComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectArray.h"
#include "HAL/PlatformMemory.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "HAL/IConsoleManager.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeExit.h"
#include "Algo/Count.h"
#include "UnrealClient.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Wheel radius 34 cm; pivot height and rolling derive from it
	constexpr float WheelRadiusCm = 34.f;
	// Frame axles in cm after the Canyon Aeroad CFR (size M), shared by the pivots and the frame
	constexpr float RearAxleXCm = -41.f;  // chainstay 410 mm
	constexpr float FrontAxleXCm = 58.f;  // wheelbase 990 mm
	constexpr float SteerPivotXCm = 41.7f, SteerPivotZCm = 80.f;
	// All bikes in the world (player and bots) for the draft
	TArray<TWeakObjectPtr<AWLBike>> Bikes;

	// Primitive parts the imported model must not replace: the game places them beside the crank arm.
	// Since 41.1 the model brings its own crankset and chain.
	bool IsKeptBikePart(const FString& Name)
	{
		static const TCHAR* const Keep[] = { TEXT("PedalL"), TEXT("PedalR") };
		for (const TCHAR* Kept : Keep)
		{
			if (Name == Kept)
			{
				return true;
			}
		}
		return false;
	}

	// 23.2: the neon world is the only one where bike and rider glow
	bool IsNeonWorld(const UWorld* World)
	{
		return World && World->GetMapName().Contains(TEXT("Neon"));
	}
}

AWLBike::AWLBike()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true; // only for -wlshot with the menu open, see Tick
	AutoPossessPlayer = EAutoReceiveInput::Player0;

	Body = CreateDefaultSubobject<USceneComponent>(TEXT("Body"));
	RootComponent = Body;

	// Bike and rider lean together in corners; the camera stays level on the body
	LeanPivot = CreateDefaultSubobject<USceneComponent>(TEXT("LeanPivot"));
	LeanPivot->SetupAttachment(Body);
	SteerPivot = CreateDefaultSubobject<USceneComponent>(TEXT("SteerPivot")); // steering axis at the head tube
	SteerPivot->SetupAttachment(LeanPivot);
	SteerPivot->SetRelativeLocation(FVector(SteerPivotXCm, 0.f, SteerPivotZCm)); // on the steering axis (73.3°)
	WheelPivots[0] = CreateDefaultSubobject<USceneComponent>(TEXT("RearWheelPivot"));
	WheelPivots[0]->SetupAttachment(LeanPivot);
	WheelPivots[0]->SetRelativeLocation(FVector(RearAxleXCm, 0.f, WheelRadiusCm));
	WheelPivots[1] = CreateDefaultSubobject<USceneComponent>(TEXT("FrontWheelPivot"));
	WheelPivots[1]->SetupAttachment(SteerPivot);
	WheelPivots[1]->SetRelativeLocation(FVector(FrontAxleXCm - SteerPivotXCm, 0.f, WheelRadiusCm - SteerPivotZCm));
	CrankPivot = CreateDefaultSubobject<USceneComponent>(TEXT("CrankPivot"));
	CrankPivot->SetupAttachment(LeanPivot);
	CrankPivot->SetRelativeLocation(FVector(0.f, 0.f, WLBikeContacts::BottomBracketZ));

	// ponytail: bike from primitives until a real model exists
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Game/Materials/M_Color.M_Color"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BikeMat(TEXT("/Game/Materials/M_Bike.M_Bike"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> JerseyMat(TEXT("/Game/Materials/M_Jersey.M_Jersey"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SkinMat(TEXT("/Game/Materials/M_RiderSkin.M_RiderSkin"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> HairMat(TEXT("/Game/Materials/M_RiderHair.M_RiderHair"));
	BaseMaterial = Material.Object;
	TexturedMaterial = BikeMat.Object;
	JerseyMaterial = JerseyMat.Object;
	SkinMaterial = SkinMat.Object;
	// 100.4: strands instead of a flat colour; M_Color stays the fallback until the content is rebuilt
	HairMaterial = HairMat.Object ? HairMat.Object : Material.Object;

	const FRotator WheelRot(0.f, 0.f, 90.f);
	// Diameter 68 cm, 3 cm wide
	const FVector WheelScale(WheelRadiusCm * 2.f / 100.f, WheelRadiusCm * 2.f / 100.f, 0.03f);
	const FLinearColor Tyre(0.01f, 0.01f, 0.01f), FrameColor(0.9f, 0.9f, 0.9f), Kit(0.02f, 0.02f, 0.03f), Metal(0.55f, 0.55f, 0.58f);
	UStaticMesh* Box = Cube.Object;

	// Wheels: disc, hub and spokes on both sides; the pivot turns with the speed
	for (int32 i = 0; i < 2; ++i)
	{
		AddPart(i ? TEXT("FrontWheel") : TEXT("RearWheel"), Cylinder.Object, FVector::ZeroVector, WheelRot, WheelScale, Tyre, WheelPivots[i]);
		AddPart(i ? TEXT("FrontHub") : TEXT("RearHub"), Cylinder.Object, FVector::ZeroVector, WheelRot, FVector(0.08f, 0.08f, 0.07f), Metal, WheelPivots[i]);
		for (int32 s = 0; s < 6; ++s)
		{
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FString Name = FString::Printf(TEXT("%sSpoke%d%d"), i ? TEXT("Front") : TEXT("Rear"), s, Side);
				AddPart(*Name, Box, FVector(0.f, Side ? 1.8f : -1.8f, 0.f), FRotator(s * 30.f, 0.f, 0.f), FVector(0.64f, 0.005f, 0.005f), Metal, WheelPivots[i]);
			}
		}
	}

	// Frame after the Canyon Aeroad CFR (size M): reach 393, head angle 73.3°, seat angle 73.5°, chainstay 410.
	// Stack 58 instead of 56 and BB drop 40 instead of 70, because the rider's hands stay at 94 and the bottom
	// bracket at 30 (pedal IK). Points in cm, X forward, Z up.
	const FVector BB(0.f, 0.f, 30.f);
	const float HeadRad = FMath::DegreesToRadians(73.3f), SeatRad = FMath::DegreesToRadians(73.5f);
	const FVector HeadTop(39.3f, 0.f, 88.f);
	const FVector HeadBottom = HeadTop + FVector(FMath::Cos(HeadRad), 0.f, -FMath::Sin(HeadRad)) * 14.2f; // 142 mm head tube
	const FVector SeatTop = BB + FVector(-FMath::Cos(SeatRad), 0.f, FMath::Sin(SeatRad)) * 48.f;
	const FVector SeatCluster = BB + FVector(-FMath::Cos(SeatRad), 0.f, FMath::Sin(SeatRad)) * 31.f; // dropped seatstays
	const FVector RearAxle(RearAxleXCm, 0.f, WheelRadiusCm), FrontAxle(FrontAxleXCm, 0.f, WheelRadiusCm), StemEnd(52.f, 0.f, 91.f);
	const FVector SteerOrigin = SteerPivot->GetRelativeLocation();
	// Aero tubes are flat boxes, not round cylinders: WidthM is the lateral, DepthM the in-plane side
	auto AddAero = [&](const TCHAR* Name, USceneComponent* Parent, const FVector& Origin, const FVector& A, const FVector& B, float WidthM, float DepthM)
	{
		PlaceRod(AddPart(Name, Box, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, FrameColor, Parent), A - Origin, B - Origin, WidthM, DepthM);
	};
	AddAero(TEXT("HeadTube"), LeanPivot, FVector::ZeroVector, HeadBottom, HeadTop, 0.045f, 0.05f);
	AddAero(TEXT("TopTube"), LeanPivot, FVector::ZeroVector, SeatTop, HeadTop, 0.032f, 0.035f);
	AddAero(TEXT("DownTube"), LeanPivot, FVector::ZeroVector, HeadBottom, BB, 0.045f, 0.07f);
	AddAero(TEXT("SeatTube"), LeanPivot, FVector::ZeroVector, BB, SeatTop, 0.035f, 0.05f);
	AddAero(TEXT("SeatPost"), LeanPivot, FVector::ZeroVector, SeatTop,
		SeatTop + FVector(-FMath::Cos(SeatRad), 0.f, FMath::Sin(SeatRad)) * 21.4f, 0.028f, 0.045f);
	for (const float Y : { -4.5f, 4.5f })
	{
		const TCHAR* Side = Y < 0.f ? TEXT("L") : TEXT("R");
		AddAero(*(TEXT("ChainStay") + FString(Side)), LeanPivot, FVector::ZeroVector, BB + FVector(0.f, Y * 0.6f, 2.f),
			RearAxle + FVector(0.f, Y, 0.f), 0.022f, 0.032f);
		AddAero(*(TEXT("SeatStay") + FString(Side)), LeanPivot, FVector::ZeroVector, SeatCluster + FVector(0.f, Y * 0.4f, 0.f),
			RearAxle + FVector(0.f, Y, 0.f), 0.016f, 0.024f);
	}
	// Fork crown and blades, stem and bar turn with the steering
	AddPart(TEXT("ForkCrown"), Box, HeadBottom - SteerOrigin, FRotator::ZeroRotator, FVector(0.06f, 0.11f, 0.05f), FrameColor, SteerPivot);
	for (const float Y : { -3.2f, 3.2f })
	{
		const TCHAR* Side = Y < 0.f ? TEXT("L") : TEXT("R");
		AddAero(*(TEXT("Fork") + FString(Side)), SteerPivot, SteerOrigin, HeadBottom + FVector(0.f, Y, 0.f),
			FrontAxle + FVector(0.f, Y * 1.5f, 0.f), 0.02f, 0.028f);
	}
	AddAero(TEXT("Stem"), SteerPivot, SteerOrigin, HeadTop, StemEnd, 0.04f, 0.035f);
	AddPart(TEXT("Bars"), Box, StemEnd - SteerOrigin, FRotator::ZeroRotator, FVector(0.035f, 0.40f, 0.032f), Kit, SteerPivot);
	for (const float Y : { -18.f, 18.f })
	{
		const TCHAR* Side = Y < 0.f ? TEXT("L") : TEXT("R");
		// Brake hoods in front and the dropping ends
		PlaceRod(AddPart(*(TEXT("Hood") + FString(Side)), Box, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, Kit, SteerPivot),
			FVector(54.f, Y, 91.f) - SteerOrigin, FVector(61.f, Y, 94.f) - SteerOrigin, 0.03f);
		PlaceRod(AddPart(*(TEXT("Drop") + FString(Side)), Box, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, Kit, SteerPivot),
			FVector(61.f, Y, 94.f) - SteerOrigin, FVector(58.f, Y, 84.f) - SteerOrigin, 0.028f);
		PlaceRod(AddPart(*(TEXT("DropEnd") + FString(Side)), Box, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, Kit, SteerPivot),
			FVector(58.f, Y, 84.f) - SteerOrigin, FVector(50.f, Y, 85.f) - SteerOrigin, 0.028f);
	}
	// 38.4: the primitive bike carries the Aeroad's fit, its saddle top at the sit bones
	const WLBikeContacts::FBike& Primitive = WLBikeContacts::Bikes[0];
	AddPart(TEXT("Saddle"), Box, FVector(Primitive.SitX, 0.f, Primitive.SitZ - 2.5f), FRotator::ZeroRotator, FVector(0.26f, 0.1f, 0.05f), Kit, LeanPivot);
	// Chainring and chain on the drive side right, inside the crank arm and clear of the shoe
	constexpr float Chain = WLBikeContacts::ChainY;
	AddPart(TEXT("Chainring"), Cylinder.Object, FVector(0.f, Chain, 30.f), WheelRot, FVector(0.20f, 0.20f, 0.006f), Metal, LeanPivot);
	PlaceRod(AddPart(TEXT("ChainTop"), Box, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, Metal, LeanPivot), FVector(0.f, Chain, 40.f), FVector(RearAxleXCm, Chain, 39.f), 0.008f);
	PlaceRod(AddPart(TEXT("ChainBottom"), Box, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, Metal, LeanPivot), FVector(0.f, Chain, 20.f), FVector(RearAxleXCm, Chain, 29.f), 0.008f);

	// Rider: the figure from Scripts/make_rider_model.py, loaded in LoadRiderMesh; UpdatePose sets the posture every frame
	RiderMesh = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Rider"));
	RiderMesh->SetupAttachment(LeanPivot);
	RiderMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// 29.1: "Niedrig" has no Lumen, so the face only got the dim sky light and the sun on the lips made a
	// caricature of it. A shadowless warm light in front of the head, on lighting channel 1 that only rider
	// figures receive (a rider right beside the own one catches a little of it), stands in for the bounce
	// light; Tick switches it on for the player at that level only
	RiderMesh->SetLightingChannels(true, true, false);
	FaceFill = CreateDefaultSubobject<UPointLightComponent>(TEXT("FaceFill"));
	FaceFill->SetupAttachment(LeanPivot);
	FaceFill->SetRelativeLocation(FVector(120.f, 0.f, 150.f));
	FaceFill->SetIntensityUnits(ELightUnits::Candelas);
	FaceFill->SetIntensity(1.f); // brings the face close to "Mittel" (screenshots in 29.1)
	FaceFill->SetAttenuationRadius(250.f);
	FaceFill->SetCastShadows(false);
	FaceFill->SetLightColor(FLinearColor(1.f, 0.85f, 0.65f));
	FaceFill->SetLightingChannels(false, true, false);
	FaceFill->SetVisibility(false);
	for (int32 i = 0; i < 2; ++i)
	{
		Cranks[i] = AddPart(i ? TEXT("CrankR") : TEXT("CrankL"), Box, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, FrameColor * 0.5f, LeanPivot);
		// 38.4: road pedal body, 9 x 6.5 cm. 129.4: 2.6 cm high with the cleat, up to the thinner sole (UpdatePose)
		PedalBodies[i] = AddPart(i ? TEXT("PedalR") : TEXT("PedalL"), Box, FVector::ZeroVector, FRotator::ZeroRotator,
			FVector(0.09f, 0.065f, 0.026f), FLinearColor(0.02f, 0.02f, 0.025f), LeanPivot);
	}

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(RootComponent);
	SpringArm->TargetArmLength = 450.f;
	SpringArm->SocketOffset = FVector(0.f, 0.f, 120.f);
	SpringArm->SetRelativeRotation(FRotator(-10.f, 0.f, 0.f));
	SpringArm->bDoCollisionTest = false; // 54.15: no view may switch the sweep on, see TickCamera
	SpringArm->bEnableCameraRotationLag = true;
	SpringArm->CameraRotationLagSpeed = 4.f;
	SpringArm->PrimaryComponentTick.bTickEvenWhenPaused = true; // garage shows the rider with the world stopped

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	// 107.2: a spinning tyre is so fast on the screen that the blur frayed it far beyond its rim (5 % of the picture
	// width by default); the road still streaks past with a fifth of that
	Camera->PostProcessSettings.bOverride_MotionBlurMax = true;
	Camera->PostProcessSettings.MotionBlurMax = 1.f;
	Camera->SetupAttachment(SpringArm);
	Camera->SetFieldOfView(80.f);

	KeyboardPower = CreateDefaultSubobject<UWLKeyboardPower>(TEXT("KeyboardPower"));
	UdpPower = CreateDefaultSubobject<UWLTrainerPower>(TEXT("TrainerPower"));
	TrainerPower = UdpPower;
	BlePower = CreateDefaultSubobject<UWLBlePower>(TEXT("BlePower"));
}

UStaticMeshComponent* AWLBike::AddPart(const TCHAR* Name, UStaticMesh* Mesh, const FVector& Location, const FRotator& Rotation, const FVector& Scale, const FLinearColor& Color, USceneComponent* Parent)
{
	UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Part->SetupAttachment(Parent);
	Part->SetStaticMesh(Mesh);
	Part->SetRelativeLocation(Location);
	Part->SetRelativeRotation(Rotation);
	Part->SetRelativeScale3D(Scale);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Parts.Add(Part);
	PartColors.Add(Color);
	return Part;
}

void AWLBike::LoadRiderMesh()
{
	// 21.1: three detail levels share bones, slots and UVs; close up the figure is the high one.
	// 21.2: a bot starts on the low level (it never takes a higher one); a level that was not imported
	// falls back to the next lower one.
	int32 FirstLevel = bBot ? 0 : 2;
	USkeletalMesh* Asset = LoadRiderLod(RiderFigure, FirstLevel);
	while (!Asset && FirstLevel > 0)
	{
		Asset = LoadRiderLod(RiderFigure, --FirstLevel);
	}
	RiderLod = Asset ? FirstLevel : INDEX_NONE;
	if (!Asset)
	{
		// Content/ is not in git: Scripts/build_all.sh builds the figure (Blender) and imports it.
		// Only the player's bike reports this; with six riders the log would repeat it
		if (!bBot)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL rider mesh for figure %d missing under /Game/Rider; Scripts/make_rider_model.py builds it, Scripts/import_assets.py imports it."), int32(RiderFigure));
		}
		return;
	}
	RiderMesh->SetSkinnedAssetAndUpdate(Asset);
	// Blender +Y forward becomes -Y in Unreal, like the bike: +90 degrees turns the figure forward
	RiderMesh->SetRelativeTransform(WLPose::MeshToBike());
	// 38.3: slots by their exact name; every figure and level has the same nine (rider_lods_check.py)
	RiderSkinSlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Skin"));
	RiderJerseySlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Jersey"));
	RiderHelmetSlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Helmet"));
	RiderGlassesSlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Glasses"));
	RiderShoesSlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Shoes"));
	RiderShortsSlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Shorts"));
	RiderSocksSlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Socks"));
	RiderHairSlot = RiderMesh->GetMaterialIndex(TEXT("Rider_Hair"));
	// 38.4: the bikes are fitted to these lengths (Scripts/bike_contacts.py, checked by Wattlands.Pose.Fit);
	// the log shows them for a figure that changed. Slot order for the colors further down.
	if (!bBot)
	{
		FString Slots;
		for (int32 Slot = 0; Slot < RiderMesh->GetNumMaterials(); ++Slot)
		{
			Slots += RiderMesh->GetMaterial(Slot) ? RiderMesh->GetMaterial(Slot)->GetName() + TEXT(" ") : TEXT("- ");
		}
		auto Length = [&](const TCHAR* A, const TCHAR* B)
		{
			return FVector::Dist(RiderMesh->GetBoneLocationByName(A, EBoneSpaces::ComponentSpace),
				RiderMesh->GetBoneLocationByName(B, EBoneSpaces::ComponentSpace));
		};
		UE_LOG(LogTemp, Display, TEXT("WL rider: slots [%s]"), *Slots);
		const FSkeletalMeshRenderData* RenderData = Asset->GetResourceForRendering();
		int32 Triangles = 0;
		if (RenderData)
		{
			for (const FSkeletalMeshLODRenderData& LOD : RenderData->LODRenderData)
			{
				for (const FSkelMeshRenderSection& Section : LOD.RenderSections)
				{
					Triangles += Section.NumTriangles;
				}
			}
		}
		UE_LOG(LogTemp, Display, TEXT("WL rider: %d tris in %d LODs"), Triangles, int32(RenderData ? RenderData->LODRenderData.Num() : 0));
		UE_LOG(LogTemp, Display, TEXT("WL rider: thigh %.0f + calf %.0f cm, upper arm %.0f + forearm %.0f cm"),
			Length(TEXT("thigh_l"), TEXT("calf_l")), Length(TEXT("calf_l"), TEXT("foot_l")),
			Length(TEXT("upperarm_l"), TEXT("lowerarm_l")), Length(TEXT("lowerarm_l"), TEXT("hand_l")));
	}
}

int32 AWLBike::RiderLodForDistance(float DistanceM, bool bBot, int32 CurrentLevel)
{
	// 21.2: the high level right around the camera, mid for the middle distance, low beyond; bots
	// never take the high level, they are the reason for the levels in the first place.
	// 38.14: a bot close to the camera still switches to the mid level (helmet, glasses and face mask
	// show up close); the two thresholds keep it from flickering at the edge (enter at 22 m, leave at 26 m)
	if (bBot)
	{
		return DistanceM < (CurrentLevel >= 1 ? 26.f : 22.f) ? 1 : 0;
	}
	const float HighM = CurrentLevel >= 2 ? 13.f : 12.f;
	const float MidM = CurrentLevel <= 0 ? 29.f : 30.f;
	return DistanceM < HighM ? 2 : (DistanceM < MidM ? 1 : 0);
}

// One load per figure and level for the whole session: the strong pointers keep the assets alive between
// swaps, and a failed attempt is remembered so a missing level is not retried every frame.
USkeletalMesh* AWLBike::LoadRiderLod(uint8 Figure, int32 Level)
{
	static TStrongObjectPtr<USkeletalMesh> Cache[2][3];
	static bool bTried[2][3] = {};
	const int32 F = FMath::Clamp(int32(Figure), 0, 1);
	const int32 Index = FMath::Clamp(Level, 0, 2);
	if (!bTried[F][Index])
	{
		bTried[F][Index] = true;
		const TCHAR* FigureName = F ? TEXT("female") : TEXT("male");
		const TCHAR* LevelName = Index == 0 ? TEXT("low") : (Index == 1 ? TEXT("mid") : TEXT("high"));
		const FString Stem = FString::Printf(TEXT("rider_%s_%s"), FigureName, LevelName);
		const FString Path = FString::Printf(TEXT("/Game/Rider/%s/SkeletalMeshes/%s.%s"), *Stem, *Stem, *Stem);
		Cache[F][Index].Reset(LoadObject<USkeletalMesh>(nullptr, *Path));
	}
	return Cache[F][Index].Get();
}

void AWLBike::TickRiderLod()
{
	// Without a figure (RiderLod INDEX_NONE) there is nothing to swap
	if (RiderLod < 0 || !RiderMesh->GetSkinnedAsset())
	{
		return;
	}
	// 38.14: bots measure the camera distance too, so a bot near the camera can climb to the mid level
	const APlayerCameraManager* CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector Eye = CameraManager ? CameraManager->GetCameraLocation() : GetActorLocation();
	// 129.1: by size on the screen, not by distance: a long lens (trackside camera, 12 degrees) shows a far rider close up.
	// The thresholds belong to the ride camera's 80 degrees
	const float Zoom = CameraManager ? FMath::Tan(FMath::DegreesToRadians(0.5f * CameraManager->GetFOVAngle())) / FMath::Tan(FMath::DegreesToRadians(40.f)) : 1.f;
	const float CameraDistanceM = Zoom * FVector::Dist(Eye, RiderMesh->GetComponentLocation()) / 100.f;
	const int32 Level = RiderLodForDistance(CameraDistanceM, bBot, RiderLod);
	if (Level == RiderLod)
	{
		return;
	}
	if (bBot)
	{
		// 129.1: a cut to the long lens brings many bots near at once: only those in the picture change, a few per frame
		static uint64 Frame = 0;
		static int32 Swaps = 0;
		Swaps = Frame == GFrameCounter ? Swaps : 0;
		Frame = GFrameCounter;
		if (Swaps >= 4 || !RiderMesh->WasRecentlyRendered(WLPose::RecentTolerance(GetWorld()->GetDeltaSeconds())))
		{
			return;
		}
		++Swaps;
	}
	USkeletalMesh* Asset = LoadRiderLod(RiderFigure, Level);
	if (!Asset)
	{
		return; // level not imported: keep the figure that is showing
	}
	RiderMesh->SetSkinnedAssetAndUpdate(Asset);
	// The material overrides stay on the component across the swap; every level has the same slots
	RiderLod = Level;
	PoseNow(); // 38.1: a level with another bone count starts from its reference pose
	if (!bBot)
	{
		UE_LOG(LogTemp, Display, TEXT("WL rider LOD %d at %.1f m"), Level, CameraDistanceM);
	}
}

void AWLBike::LoadBikeMeshes()
{
	// The parts keep the pivots of the primitive bike: frame on LeanPivot, fork and cockpit on SteerPivot,
	// each wheel around its own axle. Without the model under /Game/Bikes (Content/ not built or a frame
	// without its own model) the primitive bike stays.
	struct FModelPart { FString Path; USceneComponent* Parent; };
	// The glTF importer puts each file under <file>/StaticMeshes/<file>; the stem comes from the frame of
	// this bike (bots ride their own, see WearBotBike)
	const FString Stem = WLGear::BikeModel(BikeFrame);
	Fit = &WLBikeContacts::Bikes[0]; // the primitive bike is the Aeroad's; a loaded model brings its own fit below
	auto PartPath = [&Stem](const TCHAR* Name)
	{
		const FString File = FString::Printf(TEXT("%s_%s"), *Stem, Name);
		return FString::Printf(TEXT("/Game/Bikes/%s/StaticMeshes/%s.%s"), *File, *File, *File);
	};
	const FModelPart Model[] = {
		{ PartPath(TEXT("frame")), LeanPivot },
		{ PartPath(TEXT("steered")), SteerPivot },
		{ PartPath(TEXT("rear_wheel")), WheelPivots[0] },
		{ PartPath(TEXT("front_wheel")), WheelPivots[1] },
		{ PartPath(TEXT("crank")), CrankPivot },
	};
	TArray<UStaticMesh*> Meshes;
	for (const FModelPart& Part : Model)
	{
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Part.Path))
		{
			Meshes.Add(Mesh);
		}
	}
	if (Meshes.Num() != UE_ARRAY_COUNT(Model))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL bike model %s missing under /Game/Bikes; Scripts/build_all.sh imports it. Using the primitive bike."), *Stem);
		return;
	}
	Fit = &WLBikeContacts::Find(Stem);
	// glTF colors as flat colors, like the rest of the bike; the frame takes the color of its own frame
	const FWLGearItem* FrameItem = WLGear::Find(BikeFrame);
	const FLinearColor Frame = FrameItem ? FrameItem->Color : UWLProfile::Get().EquippedColor(EWLGearSlot::Frame);
	const FLinearColor Dark(0.02f, 0.02f, 0.03f), Metal(0.55f, 0.55f, 0.58f), Rotor(0.72f, 0.72f, 0.74f);
	// 23.2: in the neon world the rims glow too, and a glow of a near-black colour shows nothing
	const bool bNeon = IsNeonWorld(GetWorld());
	// 47.1: the highest detail level gets the drawn textures (paint peel, carbon weave, rim and tyre print,
	// saddle seam); mid and low keep the flat colours, which is what the bots' instance colours need
	const bool bTextured = WLDetail::Get() >= 3 && TexturedMaterial != nullptr;
	// The prints multiply the tint, so only texels above the near-black base can show: at level 3 the rim
	// and tyre slots take a lighter tint that the drawn print darkens again (rim base 0.40, tyre base 0.30).
	// In the neon world the tyre keeps its near-black tint, or ApplyGlow would let it glow dull grey
	const FLinearColor RimTint = bNeon ? Rotor : (bTextured ? FLinearColor(0.40f, 0.40f, 0.42f) : Dark);
	const FLinearColor TyreTint = bNeon ? Dark : (bTextured ? FLinearColor(0.30f, 0.30f, 0.32f) : Dark);
	const FLinearColor CarbonTint(0.035f, 0.035f, 0.04f);
	auto Tile = [](const TCHAR* Name)
	{
		return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/Bikes/Textures/%s.%s"), Name, Name));
	};
	UTexture2D* PaintNormal = bTextured ? Tile(TEXT("T_BikePaint_N")) : nullptr;
	UTexture2D* PaintRoughness = bTextured ? Tile(TEXT("T_BikePaint_R")) : nullptr;
	UTexture2D* CarbonNormal = bTextured ? Tile(TEXT("T_BikeCarbon_N")) : nullptr;
	UTexture2D* SaddleNormal = bTextured ? Tile(TEXT("T_BikeSaddle_N")) : nullptr;
	UTexture2D* RimPrint = bTextured ? Tile(TEXT("T_BikeRim_P")) : nullptr;
	UTexture2D* TyrePrint = bTextured ? Tile(TEXT("T_BikeTyre_P")) : nullptr;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Model); ++i)
	{
		UStaticMeshComponent* MeshPart = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("BikeMesh")));
		MeshPart->SetupAttachment(Model[i].Parent);
		MeshPart->SetStaticMesh(Meshes[i]);
		// The importer bakes the glTF-to-Unreal conversion into the mesh: X lateral, -Y forward. A yaw of
		// 90 degrees turns that into the actor's X forward / Y right.
		MeshPart->SetRelativeRotation(FRotator(0.f, 90.f, 0.f));
		MeshPart->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshPart->RegisterComponent();
		BikeMeshParts.Add(MeshPart);
		UMaterialInterface* Base = bTextured ? TexturedMaterial.Get() : BaseMaterial.Get();
		for (int32 Slot = 0; Base && Slot < MeshPart->GetNumMaterials(); ++Slot)
		{
			const UMaterialInterface* Source = MeshPart->GetMaterial(Slot);
			const FString SlotName = Source ? Source->GetName() : FString();
			const bool bPaint = SlotName.Contains(TEXT("White"));
			const bool bCarbon = SlotName.Contains(TEXT("Carbon"));
			// The fork was frame-coloured before 47.1, the aero seatpost black: below level 3 each keeps its
			// old colour, the material name tells them apart. 53.1: a carbon slot whose name carries Dark
			// (the time trial fork) is meant to stay dark at every level.
			const bool bPost = SlotName.Contains(TEXT("Post"));
			const bool bDarkCarbon = SlotName.Contains(TEXT("Dark"));
			const FLinearColor Color =
				SlotName.Contains(TEXT("Metal")) ? Metal :
				SlotName.Contains(TEXT("Rotor")) ? Rotor :
				bPaint ? Frame :
				SlotName.Contains(TEXT("Rim")) ? RimTint :
				SlotName.Contains(TEXT("Tyre")) ? TyreTint :
				bCarbon ? (bTextured ? CarbonTint : (bPost || bDarkCarbon ? Dark : Frame)) :
				SlotName.Contains(TEXT("Black")) || SlotName.Contains(TEXT("Saddle")) ? Dark :
				(i == 0 ? Frame : Dark);
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
			Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
			if (bTextured)
			{
				// Roughness as modelled in make_bike_models.py; the relief tiles are in metres (box UV) or
				// across the whole saddle (planar UV), so each slot picks its repeat count
				const float Roughness =
					SlotName.Contains(TEXT("Metal")) ? 0.28f : SlotName.Contains(TEXT("Rotor")) ? 0.22f :
					SlotName.Contains(TEXT("Rim")) ? 0.30f : bPaint ? 0.32f : bCarbon ? 0.38f :
					SlotName.Contains(TEXT("Tyre")) ? 0.55f : SlotName.Contains(TEXT("Saddle")) ? 0.55f : 0.42f;
				UTexture2D* Normal = bPaint ? PaintNormal : bCarbon ? CarbonNormal :
					SlotName.Contains(TEXT("Saddle")) ? SaddleNormal : nullptr;
				UTexture2D* RoughTile = bPaint || bCarbon ? PaintRoughness : nullptr;
				UTexture2D* Print = SlotName.Contains(TEXT("Rim")) ? (bNeon ? nullptr : RimPrint) :
					SlotName.Contains(TEXT("Tyre")) ? TyrePrint : nullptr;
				Material->SetScalarParameterValue(TEXT("RoughnessFactor"), Roughness);
				// The prints carry one label per turn, so the wheel slots sample the tile once around
				Material->SetScalarParameterValue(TEXT("DetailTile"),
					bCarbon ? 20.f : bPaint ? 14.f : 1.f); // 129.1: orange peel of 2-4 mm; at 2 it was waves of 3 cm
				if (Normal)
				{
					Material->SetTextureParameterValue(TEXT("NormalTexture"), Normal);
					Material->SetScalarParameterValue(TEXT("NormalAmount"), bPaint ? 0.3f : 1.f);
				}
				if (RoughTile)
				{
					Material->SetTextureParameterValue(TEXT("RoughnessTexture"), RoughTile);
					Material->SetScalarParameterValue(TEXT("RoughAmount"), 1.f);
				}
				if (Print)
				{
					Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Print);
				}
			}
			MeshPart->SetMaterial(Slot, Material);
		}
	}
	// The model has frame, fork, cockpit, saddle, wheels, crankset and chain; only the pedals stay primitive.
	for (UStaticMeshComponent* Part : Parts)
	{
		if (!IsKeptBikePart(Part->GetName()))
		{
			Part->SetVisibility(false, true);
		}
	}
}

void AWLBike::ReloadBikeMeshes()
{
	// The garage equipped another frame; a bot set BikeFrame in WearBotBike just before
	if (!bBot)
	{
		BikeFrame = UWLProfile::Get().EquippedBike;
	}
	// The old model goes, the primitive parts come back for LoadBikeMeshes to hide again. The kept parts
	// stay as they are, so the hidden stand-ins of the own rider figure do not reappear.
	for (UStaticMeshComponent* Part : BikeMeshParts)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	BikeMeshParts.Reset();
	for (UStaticMeshComponent* Part : Parts)
	{
		if (Part && !IsKeptBikePart(Part->GetName()))
		{
			Part->SetVisibility(true, true);
		}
	}
	LoadBikeMeshes();
	HangLamps(); // 126.4
	ApplyGlow(); // the new model parts bring new materials
	PoseNow(); // the garage changes frames while paused
}

void AWLBike::BeginPlay()
{
	Super::BeginPlay();

	TActorIterator<AWLRoad> It(GetWorld());
	Road = It ? *It : nullptr;
	// Screenshot and measurement runs use -wlwatts/-wlshot/-wlstartkm/-wlftptest/-wlsummary/-wlriders:
	// their best times and progress are not real
	const TCHAR* CmdLine = FCommandLine::Get();
	bDevRide = FCString::Strifind(CmdLine, TEXT("-wlshot")) || FCString::Strifind(CmdLine, TEXT("-wlwatts"))
		|| FCString::Strifind(CmdLine, TEXT("-wlstartkm")) || FCString::Strifind(CmdLine, TEXT("-wlftptest"))
		|| FCString::Strifind(CmdLine, TEXT("-wlsummary")) || FCString::Strifind(CmdLine, TEXT("-wlriders"))
		|| FCString::Strifind(CmdLine, TEXT("-wlproblem=")) || FCString::Strifind(CmdLine, TEXT("-wlproblemsave=")); // 106.5
	// -wlble: smart trainer directly over Bluetooth LE (FTMS) instead of the UDP bridge; a
	// power device choice also switches the ride to Bluetooth. A selected heart rate strap
	// alone leaves the power on the bridge (GetHeartRate reads it anyway).
	// UWLBlePower handles start, scan and connection in its BeginPlay
	if (FParse::Param(CmdLine, TEXT("wlble")) || FParse::Param(CmdLine, TEXT("wlant")) || UWLProfile::Get().UsesBlePower())
	{
		TrainerPower = BlePower;
	}
	Bikes.Add(this);
	// 11.3: the name above every rider but the player. Small on purpose — at the 60 m cut it is still
	// legible and it stays out of the silhouette of a group.
	NameTag = NewObject<UTextRenderComponent>(this, TEXT("NameTag"));
	NameTag->SetWorldSize(40.f);
	NameTag->SetHorizontalAlignment(EHTA_Center);
	NameTag->SetVerticalAlignment(EVRTA_TextCenter);
	NameTag->SetTextRenderColor(FColor(255, 255, 255));
	NameTag->SetCastShadow(false);
	NameTag->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	NameTag->SetupAttachment(RootComponent);
	NameTag->SetRelativeLocation(FVector(0.f, 0.f, 195.f));
	NameTag->RegisterComponent();
	NameTag->SetVisibility(false);
	// -wlbike=bike_tt / -wlkit=kit_tupfen: ride a frame or jersey without buying it, for screenshots;
	// no purchase is saved and the profile clamps an unknown item back on the next start
	FString DevBike;
	FString DevKit;
	FParse::Value(CmdLine, TEXT("wlbike="), DevBike);
	FParse::Value(CmdLine, TEXT("wlkit="), DevKit);
	if (const FWLGearItem* DevItem = WLGear::Find(DevBike); DevItem && DevItem->Slot == EWLGearSlot::Frame)
	{
		UWLProfile::Get().EquippedBike = DevBike;
	}
	if (const FWLGearItem* DevItem = WLGear::Find(DevKit); DevItem && DevItem->Slot == EWLGearSlot::Jersey)
	{
		UWLProfile::Get().EquippedKit = DevKit;
	}
	// 20.2: the frame this bike shows; a bot replaces it with its own one once it gets its role
	BikeFrame = UWLProfile::Get().EquippedBike;
	Rider = UWLProfile::Get().Rider();
	LaneOffsetM = FMath::Clamp(LaneOffsetM, -MaxLaneOffsetM(), MaxLaneOffsetM());
	LaneTargetM = LaneOffsetM;
	LastLaneOffsetM = LaneOffsetM; // 54.11: the start is no lane change
	StartRoute();
	// Ride recording (9.1): a new recording per ride; the first sample is taken in the next tick
	if (!bBot)
	{
		// Store the crash state of the last run (9.5) as a normal ride; measurement runs write nothing
		// and leave it in place
		if (!bDevRide)
		{
			for (const FWLRide& Recovered : FWLRide::Recover())
			{
				if (!WLFit::Save(Recovered))
				{
					UE_LOG(LogTemp, Warning, TEXT("WL FIT export of the recovered ride not saved"));
				}
			}
		}
		FWLRide::Get().Begin(MapName);
		RideRecordStartS = GetWorld()->GetTimeSeconds();
		NextRideSampleS = RideRecordStartS;
	}

	ApplyGearColors(); // sets PartColors for helmet, glasses and shoes before the materials are created
	for (int32 i = 0; BaseMaterial && i < Parts.Num(); ++i)
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		Material->SetVectorParameterValue(TEXT("BaseColorFactor"), PartColors[i]);
		Parts[i]->SetMaterial(0, Material);
	}
	LoadBikeMeshes();
	HangLamps(); // 126.4
	// 94.10: -wltrainer keeps the smart trainer under the rear axle on every map (screenshots); without it
	// ShowTrainer puts it on while the devices and mode pages frame the bike
	bTrainerForced = !bBot && FParse::Param(FCommandLine::Get(), TEXT("wltrainer"));
	if (bTrainerForced)
	{
		ShowTrainer(true);
	}
	// 38.12: the figure comes from the garage; -wlbody=female or 1 rides the other one for screenshots
	FString DevBody;
	if (FParse::Value(CmdLine, TEXT("wlbody="), DevBody)
		&& (DevBody == TEXT("0") || DevBody == TEXT("1")
			|| DevBody.Equals(TEXT("male"), ESearchCase::IgnoreCase)
			|| DevBody.Equals(TEXT("female"), ESearchCase::IgnoreCase)))
	{
		RiderFigure = DevBody == TEXT("1") || DevBody.Equals(TEXT("female"), ESearchCase::IgnoreCase) ? 1 : 0;
		DevFigure = RiderFigure; // ApplyProfileLook below would take the profile's figure back
	}
	else
	{
		RiderFigure = uint8(UWLProfile::Get().RiderFigure);
	}
	LoadRiderMesh();
	// The kit slot wears M_Jersey (base color, dots, weave, print), the skin slot M_RiderSkin (pores),
	// the hair M_RiderHair (strands, 100.4)
	if (JerseyMaterial && RiderJerseySlot != INDEX_NONE)
	{
		RiderJersey = UMaterialInstanceDynamic::Create(JerseyMaterial, this);
		RiderMesh->SetMaterial(RiderJerseySlot, RiderJersey);
	}
	WearJerseyItem(UWLProfile::Get().EquippedKit);
	if (SkinMaterial && RiderSkinSlot != INDEX_NONE)
	{
		RiderSkin = UMaterialInstanceDynamic::Create(SkinMaterial, this);
		RiderMesh->SetMaterial(RiderSkinSlot, RiderSkin);
	}
	if (HairMaterial && RiderHairSlot != INDEX_NONE)
	{
		RiderHair = UMaterialInstanceDynamic::Create(HairMaterial, this);
		RiderMesh->SetMaterial(RiderHairSlot, RiderHair);
	}
	// 129.1: Roughness as modelled in make_rider_model.py; M_Color's default 0.9 made clay of lens and helmet
	auto TintSlot = [&](int32 Slot, TObjectPtr<UMaterialInstanceDynamic>& Out, const FLinearColor& Color, float Roughness)
	{
		if (Slot == INDEX_NONE)
		{
			return; // no figure
		}
		// M_Color instead of the figure's own slot material: that one exposes no BaseColorFactor, so
		// the garage colour never showed (and 23.2 needs its Glow parameter)
		Out = BaseMaterial ? UMaterialInstanceDynamic::Create(BaseMaterial, this)
			: RiderMesh->CreateDynamicMaterialInstance(Slot);
		if (Out)
		{
			Out->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
			Out->SetScalarParameterValue(TEXT("RoughnessFactor"), Roughness);
			RiderMesh->SetMaterial(Slot, Out);
		}
	};
	const UWLProfile& Profile = UWLProfile::Get();
	TintSlot(RiderHelmetSlot, RiderHelmet, Profile.EquippedColor(EWLGearSlot::Helmet), 0.35f);
	TintSlot(RiderGlassesSlot, RiderGlasses, Profile.EquippedColor(EWLGearSlot::Glasses), 0.08f);
	TintSlot(RiderShoesSlot, RiderShoes, Profile.EquippedColor(EWLGearSlot::Shoes), 0.4f);
	ApplyProfileLook(); // skin tone and hair colour; a bot's ApplyBotLook replaces both
	// -wlhair=1 puts the ponytail on the player for screenshots (0 = short cut, the profile's default)
	int32 DevHair = -1;
	if (FParse::Value(CmdLine, TEXT("wlhair="), DevHair) && DevHair >= 0 && DevHair <= 1)
	{
		RiderHairstyle = uint8(DevHair);
	}
	// -wllook=<seed> shows what a bot with this name wears, skin and figure included
	FString DevLook;
	if (FParse::Value(CmdLine, TEXT("wllook="), DevLook) && !DevLook.IsEmpty())
	{
		ApplyBotLook(DevLook);
	}
	ApplyGlow(); // 23.2: every material exists now, the neon world lights them up
	FollowRoad();
	// 38.1: the component ticks after the actor, so a pose shows in the frame it is solved in (at 90 rpm
	// the foot would slip ~2.7 cm against the pedal otherwise)
	RiderMesh->AddTickPrerequisiteActor(this);
	PoseNow();
	// 10.3: sound only for the player, bots stay silent
	if (!bBot)
	{
		Ambience = NewObject<UWLAmbienceComponent>(this);
		Ambience->SetupAttachment(GetRootComponent());
		Ambience->RegisterComponent();
		Synth = NewObject<UWLSynthComponent>(this);
		Synth->SetupAttachment(GetRootComponent());
		Synth->RegisterComponent();
		// 56.3: the recorded track from Scripts/import_music.py, the same loop in the menu and on the ride;
		// without the asset (not imported yet) there is simply no music
		if (USoundBase* Track = LoadObject<USoundBase>(nullptr, WLAudio::MusicPath))
		{
			Music = NewObject<UAudioComponent>(this);
			Music->SetupAttachment(GetRootComponent());
			Music->bAutoActivate = false;
			Music->bAllowSpatialization = false;
			// A UI sound keeps playing while the world is paused - and every menu pauses it
			Music->bIsUISound = true;
			Music->SetSound(Track);
			Music->RegisterComponent();
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("WL music: %s missing, run Scripts/import_music.py"), WLAudio::MusicPath);
		}
		if (UWLProfile::Get().bSound)
		{
			Synth->Start();
		}
		if (Music)
		{
			// always started, held paused while the sound is off (Tick switches it)
			const bool bSound = UWLProfile::Get().bSound;
			Music->SetVolumeMultiplier(WLAudio::ChannelVolume(bSound, UWLProfile::Get().VolumeMusic));
			Music->Play();
			Music->SetPaused(!bSound);
		}
	}
	// -wlpw=1..4 starts with an active power-up (for screenshots): 1 feather, 2 aero, 3 draft, 4 invisible
	int32 DevPowerUp = 0;
	if (!bBot && FParse::Value(FCommandLine::Get(), TEXT("wlpw="), DevPowerUp) && DevPowerUp > 0 && DevPowerUp < static_cast<int32>(EWLPowerUp::Count))
	{
		ActivePowerUp = static_cast<EWLPowerUp>(DevPowerUp);
		PowerUpUntil = GetWorld()->GetTimeSeconds() + WLPowerUp::Duration(ActivePowerUp);
	}
	// -wlpowerup=1..4 puts a power-up in the bag without using it (screenshots of the power-up button, 36.5)
	int32 DevHeld = 0;
	if (!bBot && FParse::Value(FCommandLine::Get(), TEXT("wlpowerup="), DevHeld) && DevHeld > 0 && DevHeld < static_cast<int32>(EWLPowerUp::Count))
	{
		PowerUp = static_cast<EWLPowerUp>(DevHeld);
	}
	// -wlgesture=1..5 shows the gesture permanently (for screenshots)
	FParse::Value(FCommandLine::Get(), TEXT("wlgesture="), DevGesture);
	FString TurnTimes;
	if (!bBot && FParse::Value(FCommandLine::Get(), TEXT("wlturn="), TurnTimes, false))
	{
		TArray<FString> Times;
		TurnTimes.ParseIntoArray(Times, TEXT(","));
		for (const FString& Part : Times)
		{
			DevTurnAt.Add(FCString::Atof(*Part));
		}
	}
	// -wlpose=1..3 holds a hand position: 1 the default, 2 the next, 3 the last (screenshots)
	FParse::Value(FCommandLine::Get(), TEXT("wlpose="), DevPose);
	// 97.3: -wlsteerdeg=-8 holds the bar at that angle, for close-ups of the grips at full lock
	FParse::Value(FCommandLine::Get(), TEXT("wlsteerdeg="), DevSteerDeg);
	// -wlactivity=1 drinks, 2 shakes, 3 wipes the face, again and again (screenshots, see TickActivity)
	FParse::Value(FCommandLine::Get(), TEXT("wlactivity="), DevActivity);
	// -wlchat=<text> sends one chat line after the start: a headless run then proves the way out (11.4)
	FParse::Value(FCommandLine::Get(), TEXT("wlchat="), DevChat);
	// -wlreport reports the newest foreign line after the start (11.4)
	bDevReport = FParse::Param(FCommandLine::Get(), TEXT("wlreport"));
}

void AWLBike::EndPlay(const EEndPlayReason::Type Reason)
{
	Bikes.Remove(this);
	if (!bBot)
	{
		// The start map has no road, so no ride is recorded there: nothing to save, and neither a ride
		// nor a FIT warning — without a road the ride stays empty, so the export fails by design
		if (Road)
		{
			UWLRecords::Get().Flush(); // 92.7: the power bests of this ride, at the latest now
			if (!FWLRide::Get().Save()) // world change or end: write the recording to Saved/Rides
			{
				// only a very short ride (no write attempt) or a write error; harmless in both cases,
				// but a full disk should not go unnoticed
				UE_LOG(LogTemp, Warning, TEXT("WL ride not saved (%d samples)"), FWLRide::Get().Samples.Num());
			}
			else if (!WLFit::Save(FWLRide::Get()))
			{
				UE_LOG(LogTemp, Warning, TEXT("WL FIT export not saved"));
			}
		}
	}
	if (bPhotoMode)
	{
		// like in the HUD: the cvar is process-wide and would otherwise stay at 0 (no blur in the editor after PIE)
		if (IConsoleVariable* Amount = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
		{
			Amount->Set(-1.f, ECVF_SetByCode);
		}
	}
	Super::EndPlay(Reason);
}

void AWLBike::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickNameTag();
	// 11.2: a rider from the relay has no physics of its own — the network says where it is
	if (bRemote)
	{
		TickRemote(DeltaSeconds);
		return;
	}
	// 10.1: sun, sky and night light; keeps running with the menu open
	if (!bBot)
	{
		WLDayNight::Apply(GetWorld(), UWLProfile::Get().TimeOfDay);
		ApplyExposure();
		// Day and night alike: "Mittel" lights the face at night too, without the fill the lips came back
		// off in the head view; 100.1: the studio lights replace it in the garage (last tick's state is enough)
		FaceFill->SetVisibility(WLDetail::Get() == 0 && RiderMesh->IsVisible() && !bStudioLit);
		WLWeather::Apply(GetWorld(), UWLProfile::Get().Weather, this);
		WLSeason::Apply(GetWorld(), UWLProfile::Get().Season, MapName);
		// 56.3: before the menu's early return, so "Ton" and "Musik" changed in the menu are heard at once.
		// Paused instead of stopped: switching the sound back on goes on where the track was
		if (Music)
		{
			const bool bSound = UWLProfile::Get().bSound;
			Music->SetVolumeMultiplier(WLAudio::ChannelVolume(bSound, UWLProfile::Get().VolumeMusic));
			Music->SetPaused(!bSound);
		}
		if (Ambience)
		{
			// 108.2: the world's bed and the places around the rider; the world being paused holds the sounds themselves
			const UWLProfile& Profile = UWLProfile::Get();
			Ambience->Update(DeltaSeconds, WLAudio::ChannelVolume(Profile.bSound, Profile.VolumeAmbience),
				[this, &Profile](WLAmbience::FSetting& Scene, TArray<WLAmbience::FPlace>& Places)
				{
					Scene.Map = MapName;
					Scene.Night = WLDayNight::CurrentNight();
					Scene.bRain = WLWeather::Wetness(WLWeather::EffectiveMode(Profile.Weather), MapName) > 0.5f;
					Scene.bStorm = WLWeather::IsSandstorm(WLWeather::EffectiveMode(Profile.Weather), MapName); // 123.4
					Scene.bWinter = WLSeason::Snow(WLSeason::EffectiveMode(Profile.Season), MapName) > 0.5f;
					if (Road)
					{
						Scene.bRoof = Road->IsUnderRoof(CurrentEdge, EdgeDistanceCm);
						Road->SoundPlaces(GetActorLocation(), CurrentEdge, EdgeDistanceCm, Places);
					}
				});
		}
	}
	TickCamera(DeltaSeconds);
	TickLamps(DeltaSeconds); // 126.4: after the camera, which says whether this is the garage
	TickRiderLod();
	APlayerController* PC = Cast<APlayerController>(GetController());
	AWLHud* Hud = PC ? Cast<AWLHud>(PC->GetHUD()) : nullptr;
	// -wlphoto: straight into photo mode for screenshots; only once the camera sits behind the bike
	if (PC && !bPhotoMode && !bPhotoDevDone && GetWorld()->GetTimeSeconds() > 1.f
		&& FParse::Param(FCommandLine::Get(), TEXT("wlphoto")))
	{
		bPhotoDevDone = true;
		EnterPhoto(PC);
	}
	if (bPhotoMode)
	{
		TickPhoto(PC, DeltaSeconds); // the world stands still, the camera still flies
		if (Road)
		{
			Road->TickMeadow(PhotoLocation);
		}
		return;
	}
	// 38.4: the garage shows a set pose, seated with the hands on the grips and the right crank forward
	// 105.1: the pose must already know it is the garage when PoseNow writes it, or the Santa hat would show
	// there instead of the helmet being equipped
	const bool bInGarage = Hud && Hud->InGarage();
	const bool bEnterGarage = bInGarage && !bGaragePose;
	bGaragePose = bInGarage;
	if (bEnterGarage)
	{
		CrankAngle = UE_PI; // the right crank (the other half turn, WLPose::PedalAxle) points forward
		StandAlpha = TuckAlpha = EffortAlpha = 0.f;
		StopClock = {}; // 38.8: the garage shows the seated set pose, not a stop, a brake or a change of hold caught before it
		Grip.Blend = 1.f;
		Gesture = EWLGesture::None;
		Activity = ActivityClock.Activity = WLPose::EActivity::None;
		PoseNow();
	}
	if (GetWorld()->IsPaused() || (Hud && Hud->IsMenuOpen()))
	{
		// menu open: the bike stands and reads no keys; drain the trainer buffer so that "connected" stays correct
		if (!bBot)
		{
			TrainerPower->GetWatts(DeltaSeconds); // bots must not drain the player's source
		}
		TickDevShot(DeltaSeconds);
		FollowRoad(); // -wlstartkm/-wlroute also move the bike with the menu open
		return;
	}

	// 11.4: the chat line first — while it is open, a letter must not steer, shift or switch the camera
	if (PC && !TickChat(PC))
	{
		TickWorldKeys(PC, Hud);
	}

	bool bTrainer = false;
	if (bBot)
	{
		TickBotPower();
	}
	else
	{
		bTrainer = TickPlayerPower(DeltaSeconds);
	}
	// Race (8.4): the field stands before the start signal; the clock runs in world time, the HUD shows the countdown
	if (bRacer)
	{
		FWLRace& Race = FWLRace::Get();
		Race.Tick(GetWorld()->GetTimeSeconds());
		if (Race.State == FWLRace::EState::Countdown)
		{
			LastWatts = 0.f;
			SpeedMps = 0.f;
		}
	}
	// Bot power for the rider list (8.6): 3-s average like the player, 0 during the countdown
	if (bBot)
	{
		PowerAverage.Add(DeltaSeconds, LastWatts);
	}
	TickPowerBests(DeltaSeconds);
	// A trainer that reports no cadence (0 = unknown) falls back to the same rule as the remote riders:
	// 51.2, 80 rpm while the rider pushes, 0 while standing
	// 98.3: the ride records only the measured value (0 = none); the 80 rpm is for the legs and the sound
	MeasuredCadence = bTrainer ? TrainerPower->GetCadence() : 0.f;
	LastCadence = WLPhysics::CadenceRpm(MeasuredCadence, LastWatts);
	// 38.9: the winner pose stops the legs (concept 3.10); the bike keeps rolling
	if (Gesture != EWLGesture::Victory && LastCadence > 0.f)
	{
		// 129.3: setting off, the first strokes are slow, until both feet are on the pedals
		CrankAngle = FMath::Fmod(CrankAngle - FMath::Lerp(1.f, 0.4f, StopClock.Stop) * LastCadence / 60.f * UE_TWO_PI * DeltaSeconds, UE_TWO_PI);
	}
	// After the advance, so a pinned crank really sits on the requested angle in the screenshot
	if (DevCrankRad >= 0.f)
	{
		CrankAngle = DevCrankRad;
	}
	WLPhysics::FRider Effective = Rider;
	if (bSupertuck)
	{
		Effective.CdA *= 0.75f; // time trial position
	}
	const EWLPowerUp Active = GetPowerUpActive();
	WLPowerUp::Apply(Active, Effective.MassKg, Effective.CdA);
	bHiddenByPowerUp = Active == EWLPowerUp::Invisible; // hiding happens in TickCamera, together with the head view
	// 23.9: the world's soft stretches (sand, snow, grass) on top of the edge's own surface
	const WLPhysics::ESurface Surface = Road ? Road->SurfaceAt(CurrentEdge, EdgeDistanceCm, MapName) : WLPhysics::ESurface::Asphalt;
	// Braking: Shift or left trigger; 5 m/s² hold the bike downhill too
	const bool bBraking = PC && (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift)
		|| PC->IsInputKeyDown(EKeys::Gamepad_LeftTrigger) || PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis) > 0.2f);
	// Avoidance (8.3) before the physics: sets the avoidance lane and the gap brakes for this frame.
	// 75.1: an oncoming rider follows nobody — it keeps its lane and meets the others head on
	if (bBot && !bOncoming)
	{
		TickAvoidance(DeltaSeconds);
	}
	const float Draft = DraftFromOthers();
	if (!bBot && (Draft < 0.995f) != bHadDraft)
	{
		// One line in and one out: how a headless ride proves the draft, also behind a rider from the relay
		bHadDraft = Draft < 0.995f;
		UE_LOG(LogTemp, Display, TEXT("WL draft: %s"), bHadDraft ? *FString::Printf(TEXT("%.2f behind another rider"), Draft) : TEXT("none"));
	}
	SpeedMps = WLPhysics::Step(SpeedMps, LastWatts, GradePercent, DeltaSeconds, Effective, Surface, Draft);
	if (Synth)
	{
		// 10.3: sound on/off follows the setting; audio follows speed, cadence, surface and map
		const bool bSound = UWLProfile::Get().bSound;
		if (bSound && !Synth->IsPlaying())
		{
			Synth->Start();
		}
		else if (!bSound && Synth->IsPlaying())
		{
			Synth->Stop();
		}
		Synth->SetRideState(SpeedMps * 3.6f, LastCadence, Surface);
		Synth->SetVolumeMultiplier(WLAudio::ChannelVolume(bSound, UWLProfile::Get().VolumeEffects));
	}
	if (!bBot)
	{
		// 10.6: dust on gravel, insects and spray; only for the player, bots stay plain.
		// Same weather mode as the scene so that -wlweather= applies here too. 43.6: what falls comes
		// from the world, not from the season - snow in the ice world, stars in neon; the jungle falls
		// nothing since 82.4, its insects run on their own flag
		const int32 WeatherMode = WLWeather::EffectiveMode(UWLProfile::Get().Weather);
		// 52.1: the camera that draws the frame, so a flake right in front of the lens shrinks
		const FVector ViewLocation = Camera ? Camera->GetComponentLocation() : GetActorLocation();
		WLParticles::Apply(GetWorld(), this, DeltaSeconds, SpeedMps * 3.6f, Surface,
			WLWeather::Wetness(WeatherMode, MapName) > 0.f || WLWeather::StandingWet(MapName) > 0.f, MapName.Contains(TEXT("Jungle")),
			WLParticles::FallForMap(MapName), ViewLocation, WeatherMode);
		if (Road)
		{
			// around the lens; a trackside camera stands far off and looks at the rider, so then around the bike
			Road->TickMeadow(FVector::DistSquared(ViewLocation, GetActorLocation()) < FMath::Square(1200.f) ? ViewLocation : GetActorLocation());
			Road->TickNeon(DeltaSeconds, LastWatts / FMath::Max(UWLProfile::Get().FtpW, 1.f),
				GetLapPositionCm() / FMath::Max(Road->GetLapLengthCm(), 1.f)); // 117.2
			Road->TickStation(GetLapPositionCm()); // 124
		}
	}
	// Corners: brake smoothly to the limit, don't cut it off abruptly. 86.2: a self-steered bike has no such
	// brake, the grip in SteerStep carries it wide instead and the rider brakes himself
	const bool bSelfSteer = UsesSelfSteer();
	const float Limit = bSelfSteer ? TNumericLimits<float>::Max() : CurveLimitMps(Surface);
	const bool bBend = SpeedMps > Limit;
	if (bBend)
	{
		SpeedMps = FMath::Max(Limit, SpeedMps - 6.f * DeltaSeconds);
	}
	if (bBot)
	{
		// Keep the gap: roll up to the rider ahead, but not into it
		SpeedMps = FMath::Min(SpeedMps, BotSpeedCapMps);
		if (DeltaSeconds > 0.f)
		{
			SpeedMps = FMath::Min(SpeedMps, BotTravelCapM / DeltaSeconds);
		}
	}
	bBrakeKey = bBraking;
	bBendBrake = bBend;
	if (bBraking)
	{
		SpeedMps = FMath::Max(0.f, SpeedMps - 5.f * DeltaSeconds);
	}
	const float RefWatts = bBot && !bRemote && BotWatts > 0.f ? BotWatts : UWLProfile::Get().FtpW;
	TickPosture(DeltaSeconds, RefWatts, Surface);

	const float Travel = SpeedMps * DeltaSeconds;
	DistanceM += Travel;
	ClimbedM += FMath::Max(GradePercent, 0.f) / 100.f * Travel; // from the gradient, so lane changes don't count
	TickRideRecording();
	TickKmRewards(Travel);
	// Wheels roll along (travel in m, radius in cm); the hub sits in the pivot, so the pivot turns.
	// Positive pitch turns the wheel top backwards, so forward is negative
	WheelAngle = FMath::Fmod(WheelAngle + FMath::RadiansToDegrees(Travel * 100.f / WheelRadiusCm), 360.f);
	for (USceneComponent* Wheel : WheelPivots)
	{
		Wheel->SetRelativeRotation(FRotator(-WheelAngle, 0.f, 0.f));
	}
	if (!bBot && DevGesture > 0 && Gesture == EWLGesture::None && GetWorld()->GetTimeSeconds() > 1.f)
	{
		StartGesture(static_cast<EWLGesture>(FMath::Clamp(DevGesture, 1, WLPose::ActionCount)));
	}
	UpdatePose();
	// Follow the lane choice smoothly; toward the center on a narrower path, then back to the chosen lane.
	// 51.1: bounded by a lateral speed, so a target that flips sides never jumps the rider over
	const float MaxLane = MaxLaneOffsetM();
	float RoadTravelCm = Travel * 100.f;
	if (bSelfSteer)
	{
		// 86.2: the bike holds its heading, the road turns under it; the lane is whatever the ride gives. Speed
		// lost at the kerb counts from the next frame on (this one's travel is already taken)
		SteerState.LaneM = LaneOffsetM; // a start point or a respawn may have moved it
		if (!DevTurnAt.IsEmpty())
		{
			// 86.3: -wlturn rides by itself and turns round at each given second
			const float Now = GetWorld()->GetTimeSeconds();
			const int32 Turns = DevTurnAt.FilterByPredicate([Now](float At) { return At <= Now; }).Num();
			if (Turns != DevTurnLogged)
			{
				// Logged so a demo clip proves that its turns came; the U-turn itself takes a few seconds
				DevTurnLogged = Turns;
				UE_LOG(LogTemp, Display, TEXT("WL Dev: turn %d at %.1f s"), Turns, Now);
			}
			SteerInput = WLPhysics::SteerAutopilot(SteerState, SignedCurvature(), Turns % 2 ? 180.f : 0.f, MaxLaneOffsetM());
		}
		const float MaxLatMps2 = 4.5f * WLPhysics::Grip(Surface);
		const WLPhysics::FSteerResult Steered = WLPhysics::SteerStep(SteerState, SpeedMps, SteerInput, SignedCurvature(),
			FMath::Max(MaxLane, 0.05f), DeltaSeconds, MaxLatMps2); // a width of 0 would stop the bike
		const float HitMps = SpeedMps; // the speed the kerb was hit with, for the log below
		SpeedMps *= Steered.SpeedFactor;
		LaneOffsetM = LaneTargetM = LastLaneOffsetM = SteerState.LaneM;
		LaneYawDeg = SteerState.HeadingDeg;
		RoadTravelCm = Steered.DsM * 100.f;
		SteerInput = 0.f; // the HUD sets it every frame; a menu that opens must not leave the bar turned
		// Scraping along the outside of a bend touches the kerb every other frame; the contact ends only 10 cm
		// away from it, so the log names each run into the kerb once
		if (Steered.bKerb && !bKerbContact)
		{
			// the rider's side: riding back down the road, the road's left is his right
			const bool bRight = SteerState.LaneM * FMath::Cos(FMath::DegreesToRadians(SteerState.HeadingDeg)) > 0.f;
			// 86.5: with the speed the edge line takes, so a test ride tells running wide from sloppy steering
			const float Bend = SignedCurvature();
			const float EdgeLimit = WLPhysics::CurveSpeedLimit(FMath::Abs(Bend / FMath::Max(1.f - Bend * SteerState.LaneM, 0.2f)),
				MaxLatMps2);
			UE_LOG(LogTemp, Display, TEXT("WL steer: kerb %s at %.1f km/h (the edge takes %s)"), bRight ? TEXT("right") : TEXT("left"),
				HitMps * 3.6f, EdgeLimit < 100.f ? *FString::Printf(TEXT("%.0f km/h"), EdgeLimit * 3.6f) : TEXT("any speed"));
			if (PC)
			{
				// 86.5: a short knock in the gamepad, harder the steeper the hit (a graze still 0.3)
				// ponytail: only the engine's bForceFeedbackEnabled turns it off; a profile toggle if someone asks
				PC->PlayDynamicForceFeedback(FMath::Clamp(0.3f + 2.f * (1.f - Steered.SpeedFactor), 0.3f, 1.f), 0.2f, true, true, true, true);
			}
		}
		bKerbContact = Steered.bKerb || (bKerbContact && FMath::Abs(SteerState.LaneM) > MaxLane - 0.1f);
	}
	else
	{
		// A NaN target must reach LaneStep as NaN: FMath::Clamp turns it into +MaxLane, which would ride to
		// the edge instead of holding the lane
		const float LaneTarget = FMath::IsFinite(LaneTargetM) ? FMath::Clamp(LaneTargetM, -MaxLane, MaxLane) : LaneTargetM;
		LaneOffsetM = WLPhysics::LaneStep(LaneOffsetM, LaneTarget, DeltaSeconds);
		// 54.11: the lane change turns the bike, the road keeps the line
		UpdateLaneYaw(DeltaSeconds);
		SteerState = WLPhysics::FSteerState(); // switching to self-steering starts straight along the road
	}
	// 86.4: the race counts the road ridden along the course, signed, so circling and riding back gain nothing.
	// ponytail: at a dead end the self-steered bike pushes on in place and CourseM still grows; no race lap has one
	CourseM += RoadTravelCm / 100.f;
	TickRaceFinish();

	if (Road && bOncoming)
	{
		// 75.1: the other way round — a lap distance counted down, so there is no edge walk: the lap says where
		// the rider stands, and it wraps at the start of the lap. The lap of the world, not the chosen route, so
		// switching to a point-to-point course does not drag the traffic onto another line
		OncomingLapCm = WLPhysics::OncomingStepCm(OncomingLapCm, Travel * 100.f, Road->GetLapLengthCm());
		Road->LocateOnLap(OncomingLapCm, CurrentEdge, EdgeDistanceCm);
		FollowRoad();
	}
	else if (Road)
	{
		// -wlbranch: take the side path at the next junction (for screenshots)
		bTakeBranch = bTakeBranch || (!bBot && FParse::Param(FCommandLine::Get(), TEXT("wlbranch")));
		// 86.3: a self-steered bike chooses a junction by where it rides. The own lane is right of the middle, so a
		// turn-off to the right needs the right edge (within 0.5 m of it) and one to the left the left half (1 m
		// past the middle); riding on in the own lane stays on the route
		float JunctionM, JunctionSide;
		if (bSelfSteer && GetJunction(JunctionM, JunctionSide))
		{
			bTakeBranch = JunctionSide > 0.f ? LaneOffsetM > MaxLane - 0.5f : LaneOffsetM < -1.f;
		}
		// 86.3: backwards, edge by edge against their direction
		if (RoadTravelCm > 0.f)
		{
			bBackLogged = false;
		}
		float Back = -RoadTravelCm;
		while (CurrentEdge != INDEX_NONE && Back > 0.f)
		{
			if (Back <= EdgeDistanceCm)
			{
				EdgeDistanceCm -= Back;
				break;
			}
			Back -= EdgeDistanceCm;
			EdgeDistanceCm = 0.f;
			if (!RetreatEdge())
			{
				break;
			}
		}
		float Remaining = RoadTravelCm;
		while (CurrentEdge != INDEX_NONE && Remaining > 0.f)
		{
			const float Left = Road->GetEdgeLengthCm(CurrentEdge) - EdgeDistanceCm;
			if (Remaining < Left)
			{
				EdgeDistanceCm += Remaining;
				break;
			}
			Remaining -= FMath::Max(Left, 0.f);
			const int32 Before = CurrentEdge;
			AdvanceEdge();
			if (CurrentEdge == Before && bSelfSteer)
			{
				break; // 86.3: a dead end ahead holds the self-steered bike at its end (AdvanceEdge)
			}
		}
		FollowRoad();
	}
	// 23.9: tracks after the move, so a segment lands where the bike just was
	TickTracks(DeltaSeconds, Surface);
	// Without a world (the start map) the bike stays put: the menu frames it, a connected trainer
	// must not drive it off the empty map
	TickSegments(DeltaSeconds);
	TickBadges();
	if (!bBot)
	{
		TrainerPower->SetGrade(GradePercent); // bots have no trainer
	}
}

// World changes on F1-F9, out of Tick (tech debt #5)
void AWLBike::TickWorldKeys(APlayerController* PC, AWLHud* Hud)
{
	// World changes stay on F1–F9: a world is picked in the menu, not with the mouse; every other
	// ride key is a ride action in AWLHud::RideActions()
	const FKey WorldKeyList[] = { EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F5, EKeys::F6, EKeys::F7, EKeys::F8, EKeys::F9 };
	for (int32 i = 0; i < WLWorldList().Num() && i < UE_ARRAY_COUNT(WorldKeyList); ++i)
	{
		if (PC->WasInputKeyJustPressed(WorldKeyList[i]))
		{
			// Locked worlds report their level
			if (Hud)
			{
				Hud->OpenWorld(WLWorldList()[i].Map);
			}
			else
			{
				UGameplayStatics::OpenLevel(this, FName(*WLWorldList()[i].MapPath));
			}
		}
	}
}

// Bot power: own target, pace to the pacer, attacks and sprint; out of Tick (tech debt #5)
void AWLBike::TickBotPower()
{
	// Bot: own target power, slightly fluctuating; the player's sources stay untouched.
	// Group riders correct via the gap to the pacer so the group stays together.
	float Pace = 1.f;
	if (const AWLBike* Leader = Pacer.Get())
	{
		const float GapM = FVector::DotProduct(Leader->GetActorLocation() - GetActorLocation(), RoadForward()) / 100.f;
		Pace = bGroupRider ? WLPhysics::GroupPaceFactor(GapM, TargetGapM) : WLPhysics::PaceFactor(GapM, TargetGapM);
	}
	// Group ride (8.5): the leader waits while the player is behind (with hysteresis)
	if (bGroupLeader)
	{
		for (const TWeakObjectPtr<AWLBike>& Other : Bikes)
		{
			if (Other.IsValid() && Other.Get() != this && !Other->IsBot() && Other->GetWorld() == GetWorld())
			{
				const float BehindM = -FVector::DotProduct(Other->GetActorLocation() - GetActorLocation(), RoadForward()) / 100.f;
				bGroupWaiting = WLPhysics::GroupWaits(bGroupWaiting, BehindM);
				break;
			}
		}
		if (bGroupWaiting)
		{
			Pace = 0.5f;
		}
	}
	// Racers (8.4): attacks and final sprint on the last 300 m
	float Boost = 1.f;
	if (bRacer)
	{
		const float Now = GetWorld()->GetTimeSeconds();
		// 54.13: the demo's lane swings — 1.6 m to alternating sides, the edge turns the racer back,
		// and the home lane carries the new line so the avoidance does not pull it back at once
		if (RaceLaneEveryS > 0.f && Now >= NextRaceLaneAt)
		{
			NextRaceLaneAt = Now + RaceLaneEveryS;
			const float MaxLane = MaxLaneOffsetM();
			const float Dir = RaceLaneSwings++ % 2 == 0 ? -1.f : 1.f;
			float Target = HomeLaneM + Dir * 1.6f;
			if (FMath::Abs(Target) > MaxLane)
			{
				Target = HomeLaneM - Dir * 1.6f;
			}
			HomeLaneM = FMath::Clamp(Target, -MaxLane, MaxLane);
			LaneTargetM = HomeLaneM;
		}
		if (Now >= NextAttackAt)
		{
			AttackUntil = Now + 8.f;
			NextAttackAt = Now + 20.f + 5.f * (RaceIndex % 4);
		}
		if (Now < AttackUntil)
		{
			Boost = 1.2f;
		}
		if (GetRaceRemainingM() < 300.f)
		{
			Boost = FMath::Max(Boost, 1.45f);
		}
	}
	LastWatts = BotWatts * Pace * Boost * (1.f + 0.05f * FMath::Sin(GetWorld()->GetTimeSeconds() * 0.7f + BotWatts));
}

// Player power from trainer or keyboard, zone times; true while the trainer sends. Out of Tick (tech debt #5)
bool AWLBike::TickPlayerPower(float DeltaSeconds)
{
	// Read both sources (drain the trainer buffer), trainer wins as long as it sends data
	const float TrainerWatts = TrainerPower->GetWatts(DeltaSeconds);
	const float KeyboardWatts = KeyboardPower->GetWatts(DeltaSeconds);
	const bool bTrainer = TrainerPower->IsActive();
	LastWatts = bTrainer ? TrainerWatts : KeyboardWatts;
	TickDevShot(DeltaSeconds); // -wlwatts overrides LastWatts
	PowerAverage.Add(DeltaSeconds, LastWatts);
	// Time per power zone for the summary (pause menu); zone time from the instantaneous power,
	// the HUD colors the 3-s average instead
	if (const int32 Zone = WLWorkout::Zone(LastWatts / UWLProfile::Get().FtpW); Zone > 0)
	{
		ZoneSeconds[Zone] += DeltaSeconds;
	}
	if (const int32 HrZone = WLWorkout::HeartZone(GetHeartRate(), UWLProfile::Get().MaxHeartRate); HrZone > 0)
	{
		HeartSeconds[HrZone] += DeltaSeconds;
	}
	TickPacerHint();
	return bTrainer;
}

// Power curve: check the all-time bests once per full second; measurement runs collect
// but write no bests (the summary then shows real numbers). Out of Tick (tech debt #5)
void AWLBike::TickPowerBests(float DeltaSeconds)
{
	if (!bBot && PowerCurve.Add(DeltaSeconds, LastWatts) && !bDevRide)
	{
		UWLRecords::Get().FlushIfDue(); // 92.7: at most once a minute, not once per improvement
		for (const int32 Seconds : WLPhysics::FPowerCurve::Windows())
		{
			const float Best = PowerCurve.Best(Seconds);
			if (Best > 0.f && UWLRecords::StorePowerBest(Seconds, Best) && !AnnouncedPowerBests.Contains(Seconds))
			{
				AnnouncedPowerBests.Add(Seconds);
				Message(WLSettings::Format(TEXT("Bestleistung {0}: {1} W"), { WLPhysics::FPowerCurve::WindowName(Seconds), WLSettings::Num(Best) }));
			}
		}
	}
}

// Race finish and the leader's victory pose; out of Tick (tech debt #5)
void AWLBike::TickRaceFinish()
{
	// Race (8.4): one lap, then the finish counts. After the player's finish the bots may still
	// record their time until the results list opens
	if (bRacer && !bRaceDone && GetRaceProgressM() >= FWLRace::Get().LengthM
		&& FWLRace::Get().State != FWLRace::EState::None && FWLRace::Get().State != FWLRace::EState::Countdown)
	{
		FinishRace(GetWorld()->GetTimeSeconds());
	}
	// 38.9: the leader raises both arms before the line (concept 3.10); the winner at the line is below. 129.2: by time,
	// not at 25 m, so the arms are up at the line at any speed (the fade takes 1.2 s).
	// The clock keeps the pose under four seconds, so it is over when the results list opens. Once per
	// race: re-rising after it is over would show the arms dropping and going up again. Online the
	// relay owns the order (we cannot see the others' lap progress), so only its winner at the line waves.
	if (FWLRace::Get().State != FWLRace::EState::Racing)
	{
		bVictoryArmed = true;
	}
	else if (bVictoryArmed && bRacer && !bRaceDone && Gesture == EWLGesture::None
		&& !FWLRace::Get().bRelay && GetRaceRemainingM() <= FMath::Max(1.6f * SpeedMps, 2.f) && IsRaceLeader())
	{
		StartGesture(EWLGesture::Victory);
		bVictoryArmed = Gesture != EWLGesture::Victory; // refused while an activity runs
	}
}

// Ride recording (9.1): one sample per second of ride time; measurement runs write nothing.
// Out of Tick (tech debt #5)
void AWLBike::TickRideRecording()
{
	if (!bBot && !bDevRide && GetWorld()->GetTimeSeconds() >= NextRideSampleS)
	{
		FWLRideSample Sample;
		Sample.T = GetWorld()->GetTimeSeconds() - RideRecordStartS;
		Sample.Power = LastWatts;
		Sample.Heart = GetHeartRate();
		Sample.Cadence = MeasuredCadence; // 98.3: not the made-up 80 rpm of LastCadence
		Sample.Speed = SpeedMps;
		Sample.Altitude = GetActorLocation().Z / 100.f;
		Sample.East = GetActorLocation().X / 100.f;
		Sample.North = GetActorLocation().Y / 100.f;
		FWLRide::Get().Add(Sample);
		if (FWLRide::Get().Samples.Num() % 15 == 0)
		{
			FWLRide::Get().Checkpoint(); // crash state (9.5), at most 15 s are lost
		}
		// no catch-up: a long frame or a pause costs at most one sample
		NextRideSampleS = GetWorld()->GetTimeSeconds() + FWLRide::IntervalS;
	}
}

// XP and watt points of the travelled distance; out of Tick (tech debt #5)
void AWLBike::TickKmRewards(float Travel)
{
	// XP and watt points per full kilometer; saved on the kilometer change, not every frame.
	// ponytail: a partial kilometer is lost on a world change with the new actor (< 20 XP, < 50 watt points + elevation).
	if (bDevRide)
	{
		return; // screenshot, video and measurement runs award no XP, watt points or kilometers
	}
	XpDistanceM += Travel;
	PointsWattM += LastWatts * Travel;
	if (const int32 Km = FMath::FloorToInt(XpDistanceM / 1000.f); !bBot && Km > 0)
	{
		XpDistanceM -= Km * 1000.f;
		UWLProfile& Profile = UWLProfile::Get();
		Profile.AddXp(20 * Km);
		Profile.AddWattPoints(UWLProfile::WattPointsForKm(Km, PointsWattM / (Km * 1000.f), Profile.FtpW, ClimbedM - PointsClimbM));
		if (!bDevRide)
		{
			Profile.TotalKm += Km;
		}
		Profile.SaveConfig();
		PointsWattM = 0.f;
		PointsClimbM = ClimbedM;
	}
}

void AWLBike::TickCamera(float DeltaSeconds)
{
	if (bBot)
	{
		return; // bots have no camera of their own; the player's is attached to the player's bike
	}
	// 54.1: the automatic view: one minute per view, through all of them in order. The bike also ticks while
	// paused (menu, garage); that time is no riding time and does not count towards the minute
	if (bCameraAuto && !bPhotoMode && !GetWorld()->IsPaused())
	{
		const ECameraView Before = CameraView;
		CameraView = static_cast<ECameraView>(StepCameraAuto(int32(CameraView), CameraAutoClock, DeltaSeconds));
		// 54.14: one line a minute is what tells a ride log whether the clock runs at all
		if (CameraView != Before)
		{
			UE_LOG(LogTemp, Display, TEXT("WL camera: automatic view %d after %.0f s"), int32(CameraView),
				GetWorld()->GetTimeSeconds());
		}
	}
	// Views: arm length, offset at the pivot, look direction, field of view (cm/degrees)
	using FView = WLCamera::FView;
	static const FView Views[] = {
		{ 450.f,  FVector(0.f, 0.f, 120.f),  FRotator(-10.f, 0.f, 0.f),   80.f }, // behind (default)
		{ 260.f,  FVector(0.f, 0.f, 112.f),  FRotator(-7.f, 0.f, 0.f),    75.f }, // near
		{ 0.f,    FVector(8.f, 0.f, 168.f),  FRotator(-8.f, 0.f, 0.f),    95.f }, // head
		{ 300.f,  FVector(0.f, 0.f, 105.f),  FRotator(-4.f, 90.f, 0.f),   70.f }, // side
		{ 300.f,  FVector(0.f, 0.f, 110.f),  FRotator(-6.f, 180.f, 0.f),  75.f }, // front
		{ 1200.f, FVector(0.f, 0.f, 250.f),  FRotator(-55.f, 0.f, 0.f),   80.f }, // bird
		{ 1800.f, FVector(0.f, 0.f, 420.f),  FRotator(-30.f, 0.f, 0.f),   90.f }, // drone
		WLCamera::Glide(0.f),                                                   // dynamic: its first pose (pans, -wlview)
	};
	static_assert(UE_ARRAY_COUNT(Views) == int32(ECameraView::Count), "one pose per camera view");
	APlayerController* PC = Cast<APlayerController>(GetController());
	const AWLHud* Hud = PC ? Cast<AWLHud>(PC->GetHUD()) : nullptr;
	const bool bGarage = Hud && (Hud->InGarage() || !Road); // the start map frames the bike like the garage
	// 94.13: the devices and mode pages frame the bike on the smart trainer; the garage tab and every ride keep the rear
	// wheel. -wltrainer keeps it on wherever the camera is (screenshots on other maps). Before the studio light,
	// so a trainer created this frame already sits in the garage's lighting channel
	ShowTrainer(bTrainerForced || (bGarage && !bPhotoMode && Hud->ShowsTrainer()));
	TickStudioLight(bGarage && !bPhotoMode); // -wlphoto on the start map: the free camera is no garage
	// In the head view hide your own body, otherwise the helmet fills the frame; invisibility hides it entirely
	const bool bHideRider = (CameraView == ECameraView::Head && !bDevCamera && !bGarage && !bPhotoMode)
		|| (bHiddenByPowerUp && !bPhotoMode);
	const bool bShowGear = !bHideRider && RiderMesh->GetSkinnedAsset() != nullptr;
	// 38.1: a hidden rider is not posed; coming back (photo mode or garage from the head view, both paused)
	// it would show the pose from when it was hidden
	const bool bReappears = !bHideRider && !RiderMesh->IsVisible();
	RiderMesh->SetVisibility(!bHideRider);
	if (bReappears)
	{
		PoseNow();
	}
	// 85.1: a dev pan, orbit or -wlarm camera never runs from the trackside spot (absolute arm)
	if (bTracksideShot && (bCamPan || bCamOrbit || bDevCamera))
	{
		LeaveTrackside();
	}
	if (bPhotoMode)
	{
		// Free camera: the arm is at 0, the spring arm carries position and view itself
		SpringArm->TargetArmLength = 0.f;
		SpringArm->SocketOffset = FVector::ZeroVector;
		SpringArm->bEnableCameraRotationLag = false;
		SpringArm->SetWorldLocationAndRotation(PhotoLocation, PhotoRotation);
		Camera->SetFieldOfView(60.f);
		UpdatePausedCamera(PC, DeltaSeconds);
		return;
	}
	if (bDevCamera)
	{
		return;
	}
	// 106.5: the problem view (-wlproblem=<file>): the saved camera stands where it was, the normal view logic
	// is skipped so the same picture comes back
	if (bProblemView)
	{
		SpringArm->bEnableCameraRotationLag = false;
		SpringArm->SetUsingAbsoluteLocation(true);
		SpringArm->SetUsingAbsoluteRotation(true);
		SpringArm->TargetArmLength = 0.f;
		SpringArm->SocketOffset = FVector::ZeroVector;
		SpringArm->SetWorldLocationAndRotation(ProblemCameraLocation, ProblemCameraRotation);
		Camera->SetFieldOfView(ProblemCameraFov);
		return;
	}
	// 51.3: a scripted pan sets the camera directly, eased, so nothing interpolates on top of it. It ends
	// exactly on the target view, which then takes over without a jump.
	// 54.13: a pan runs through its legs; each leg starts exactly on the view the one before ended on.
	if (bCamPan && !bGarage && !CamPanLegs.IsEmpty())
	{
		// The pose applies to the frame this tick renders, so the pan looks one tick ahead: DevShotTime is
		// still the value before TickDevShot's increment. Without it the screenshot frame sits a tick short
		// of the target pose.
		const float Elapsed = DevShotTime + DeltaSeconds - CamPanStart;
		int32 LegIndex = 0;
		float LegStart = 0.f;
		while (LegIndex + 1 < CamPanLegs.Num() && Elapsed >= LegStart + CamPanLegs[LegIndex].Seconds)
		{
			LegStart += CamPanLegs[LegIndex].Seconds;
			++LegIndex;
		}
		const FCamPanLeg& Leg = CamPanLegs[LegIndex];
		const float Alpha = FMath::Clamp((Elapsed - LegStart) / FMath::Max(Leg.Seconds, 0.1f), 0.f, 1.f);
		const float Eased = FMath::SmoothStep(0.f, 1.f, Alpha);
		const FView Pan = WLCamera::Lerp(Views[Leg.From], Views[Leg.To], Eased);
		SpringArm->bEnableCameraRotationLag = false;
		SpringArm->TargetArmLength = Pan.Arm;
		SpringArm->SocketOffset = Pan.Offset;
		SpringArm->SetRelativeRotation(Pan.Rotation);
		Camera->SetFieldOfView(Pan.Fov);
		if (LegIndex == CamPanLegs.Num() - 1 && Alpha >= 1.f)
		{
			CameraView = static_cast<ECameraView>(Leg.To);
			bCameraSnap = true; // the normal view takes over at exactly this pose
			bCamPan = false;
		}
		return;
	}
	// Demo: a full circle around the rider, ending behind. Same one tick ahead as the pan, so the last
	// frame before the shot stands at 360 deg.
	if (bCamOrbit && !bGarage)
	{
		const float Alpha = FMath::Clamp((DevShotTime + DeltaSeconds - CamOrbitStart) / CamOrbitSeconds, 0.f, 1.f);
		const float Eased = FMath::SmoothStep(0.f, 1.f, Alpha);
		const FView Orbit = { 520.f, FVector(0.f, 0.f, 110.f), FRotator(-9.f, 360.f * Eased, 0.f), 66.f };
		SpringArm->bEnableCameraRotationLag = false;
		SpringArm->bDoCollisionTest = false;
		SpringArm->TargetArmLength = Orbit.Arm;
		SpringArm->SocketOffset = Orbit.Offset;
		SpringArm->SetRelativeRotation(Orbit.Rotation);
		Camera->SetFieldOfView(Orbit.Fov);
		if (Alpha >= 1.f)
		{
			CameraView = ECameraView::Behind;
			bCameraSnap = true; // the orbit's own pose differs; the snap hides the step after the shot
			bCamOrbit = false;
		}
		return;
	}
	// The garage and the start map are composed for the behind pose; the dynamic director has no shots there, so
	// it does not apply. Everywhere else the dynamic camera is the default (94.10).
	const int32 ViewIndex = (bGarage && CameraView == ECameraView::Dynamic)
		? int32(ECameraView::Behind) : int32(CameraView);
	FView View = Views[ViewIndex];
	// 85.1: the dynamic camera; a trackside shot places the camera itself and ends the tick here
	if (CameraView == ECameraView::Dynamic && !bGarage)
	{
		TickDynamicCamera(DeltaSeconds, View);
		if (bTracksideShot)
		{
			return;
		}
	}
	else if (bTracksideShot)
	{
		LeaveTrackside(); // left the dynamic camera (key, auto, garage) while it stood in the world
	}
	// Garage: the bike turns slowly in front of the menu, the view stays at knee height
	if (bGarage)
	{
		// 106.4: -wlgaragestill holds the view for the demo's gear clip. There the turntable and the close-up
		// swing of the rider-look rows (below) read as the rider himself spinning
		constexpr float StillYaw = 150.f; // the turntable's own starting pose (GarageYaw)
		static const bool bStill = FParse::Param(FCommandLine::Get(), TEXT("wlgaragestill"));
		GarageYaw = bStill ? StillYaw : FMath::Fmod(GarageYaw + DeltaSeconds * 15.f, 360.f);
		View = { 560.f, FVector(0.f, -110.f, 100.f), FRotator(-8.f, GarageYaw, 0.f), 50.f };
		// 100.5: on the rows of the rider's own look the view moves in on head and chest and swings ±35° about
		// the front instead of revolving, so the face stays in the picture; the demo's gear steps keep the bike
		if (Hud && Hud->GarageOnRider() && GarageSteps.IsEmpty() && !bStill)
		{
			const float Swing = 35.f * FMath::Sin(FMath::DegreesToRadians(GarageYaw));
			View = { 260.f, FVector(0.f, -35.f, 135.f), FRotator(-8.f, 180.f + Swing, 0.f), 50.f };
		}
	}
	// 54.13: -wlviewarm moves the view back along its own line, keeping offset and field of view — the side
	// view of the workout clip sits further out so the HUD panel does not cover the rider's head
	// 94.10: also in the garage, so the garage clip of the demo video can be recorded closer than the menu
	// shows the bike (the garage keeps its offset, pitch and field of view)
	if (DevViewArm > 0.f)
	{
		View.Arm = DevViewArm;
	}
	// 107.1: not in the garage and not from the rider's own eyes, where a rolling picture makes sick
	if (!bGarage && CameraView != ECameraView::Head && UWLProfile::Get().bCameraMotion)
	{
		View = WLCamera::Feel(View, SpeedMps * 3.6f, LeanAngle);
	}
	const float Speed = bCameraSnap ? 1000.f : 4.f; // smooth ride, -wlview snaps
	// Disable rotation lag for one tick on a jump, otherwise -wlview keeps panning for ~0.5 s
	SpringArm->bEnableCameraRotationLag = !bCameraSnap;
	// 54.15: no view sweeps for obstacles. What the road builds has no collision (trees, walls, galleries,
	// guard rail, terraces), and the placed houses and pylons stand 5.5 m and more beside the track, further
	// than the boom swings. The surface it does reach is the ground under the bike, and the landscape grid
	// (2 m samples, 4 m quads) lifts it above its nominal 15 cm under the asphalt: the 12 cm probe started
	// inside it, a sweep that starts penetrating reports a hit at its start, and that dropped the camera
	// onto the rider (28.2: the station's sky dome).
	bCameraSnap = false;
	SpringArm->TargetArmLength = FMath::FInterpTo(SpringArm->TargetArmLength, View.Arm, DeltaSeconds, Speed);
	SpringArm->SocketOffset = FMath::VInterpTo(SpringArm->SocketOffset, View.Offset, DeltaSeconds, Speed);
	SpringArm->SetRelativeRotation(FMath::RInterpTo(SpringArm->GetRelativeRotation(), View.Rotation, DeltaSeconds, Speed));
	Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, View.Fov, DeltaSeconds, Speed));
	if (bGarage)
	{
		UpdatePausedCamera(PC, DeltaSeconds); // the rotation runs with the world stopped
	}
}

void AWLBike::TickDynamicCamera(float DeltaSeconds, WLCamera::FView& View)
{
	// The bike also ticks while paused (menu); the director's clock stands still then, like the auto camera's
	const float Dt = GetWorld()->IsPaused() ? 0.f : DeltaSeconds;
	const bool bCanPlace = CanPlaceTrackside();
	// The trackside shot ends once the rider is past the camera; one that is not standing yet (dynamic picked
	// again through auto or after the garage, mid-shot) and cannot be placed ends as well
	const bool bInTrackside = CameraDirector.Shot() == WLCamera::EShot::Trackside;
	const bool bPassed = bInTrackside && (bTracksideShot ? TracksidePassed() : !bCanPlace);
	const WLCamera::FDirector::FResult Shot = CameraDirector.Tick(Dt, bCanPlace, bPassed);
	if (Shot.bCut)
	{
		UE_LOG(LogTemp, Display, TEXT("WL camera: dynamic shot %d"), int32(CameraDirector.Shot()));
	}
	if (Shot.bWorldShot && (bTracksideShot || PlaceTrackside()))
	{
		bTracksideShot = true;
		// Stands still and pans with the rider; the zoom keeps the rider about 5 m of picture high, like a
		// TV camera on a long lens. Absolute location and rotation: the bike moves and turns after this tick,
		// a location relative to it would carry the camera along
		const FVector Aim = GetActorLocation() + FVector(0.f, 0.f, 110.f);
		const float Distance = FMath::Max(FVector::Dist(TracksideLocation, Aim), 100.f);
		SpringArm->SetUsingAbsoluteLocation(true);
		SpringArm->SetUsingAbsoluteRotation(true);
		SpringArm->bEnableCameraRotationLag = false;
		SpringArm->TargetArmLength = 0.f;
		SpringArm->SocketOffset = FVector::ZeroVector;
		SpringArm->SetWorldLocationAndRotation(TracksideLocation, (Aim - TracksideLocation).Rotation());
		Camera->SetFieldOfView(FMath::Clamp(2.f * FMath::RadiansToDegrees(FMath::Atan(250.f / Distance)), 12.f, 70.f));
		// 107.1: the long lens of a TV camera, sharp on the rider, soft behind; LeaveTrackside takes it away
		FPostProcessSettings& PP = Camera->PostProcessSettings;
		PP.bOverride_DepthOfFieldFocalDistance = PP.bOverride_DepthOfFieldFstop = true;
		PP.DepthOfFieldFocalDistance = Distance;
		PP.DepthOfFieldFstop = 2.f;
		return;
	}
	if (bTracksideShot)
	{
		LeaveTrackside();
	}
	View = Shot.View;
	bCameraSnap |= Shot.bCut; // a cut is a cut, not a flight from the trackside spot back to the rider
}

void AWLBike::LeaveTrackside()
{
	// The world position belongs only to the trackside shot: back onto the rider, at once
	bTracksideShot = false;
	Camera->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = false;
	Camera->PostProcessSettings.bOverride_DepthOfFieldFstop = false;
	SpringArm->SetUsingAbsoluteLocation(false);
	SpringArm->SetUsingAbsoluteRotation(false);
	SpringArm->SetRelativeLocation(FVector::ZeroVector);
	bCameraSnap = true;
}

bool AWLBike::CanPlaceTrackside() const
{
	const USplineComponent* Spline = GetCurrentSpline();
	// 86.4: room ahead in riding order, towards the spline's start for a bike turned round
	return Road && Spline && (Spline->IsClosedLoop()
		|| (RidesAgainstSpline() ? GetRouteDistanceCm() : Spline->GetSplineLength() - GetRouteDistanceCm()) > 5000.f);
}

bool AWLBike::TracksidePassed() const
{
	// Along the route, not along a straight line: in a hairpin the rider is beyond the camera's tangent long
	// before reaching it. Another edge means the rider turned off or rode on past the camera's edge
	const USplineComponent* Spline = GetCurrentSpline();
	if (Spline != TracksideSpline || !Spline)
	{
		return true;
	}
	float Ahead = GetRouteDistanceCm() - TracksideRouteCm;
	if (Spline->IsClosedLoop())
	{
		const float Length = Spline->GetSplineLength();
		Ahead = FMath::Fmod(Ahead + 1.5f * Length, Length) - 0.5f * Length; // the lap seam lies between
	}
	return WLCamera::TracksidePassed(Ahead, RidesAgainstSpline()); // 86.4: riding back, the camera stands down the spline
}

bool AWLBike::PlaceTrackside()
{
	// 35 m ahead on the route, 7 m beside it on the lower side (the valley, open view), 2 m above whatever
	// is higher there, road or ground.
	// ponytail: no line-of-sight or geometry test: a tree, house, gallery or the station tube may stand
	// between camera and rider or around the spot; upgrade: a line trace from the spot to the rider and the
	// other side (or skipping the shot) when it hits
	if (!CanPlaceTrackside())
	{
		return false;
	}
	const USplineComponent* Spline = GetCurrentSpline();
	const float Length = Spline->GetSplineLength();
	// 86.4: ahead in riding order, down the spline for a bike turned round — and for a network edge that runs
	// against its spline. 106.21: RidesBackwards() missed the reverse twins, so the camera stood behind the
	// rider there and the shot flashed for one frame
	float Ahead = WLCamera::TracksideAheadCm(GetRouteDistanceCm(), RidesAgainstSpline());
	Ahead = Spline->IsClosedLoop() ? FMath::Fmod(FMath::Fmod(Ahead, Length) + Length, Length) : FMath::Clamp(Ahead, 0.f, Length);
	const FVector OnRoad = Spline->GetLocationAtDistanceAlongSpline(Ahead, ESplineCoordinateSpace::World);
	const FVector Side = FVector::CrossProduct(FVector::UpVector, RouteTangentAt(Ahead)).GetSafeNormal2D() * 700.f;
	const FTransform& ToWorld = Road->GetActorTransform();
	auto Ground = [&](const FVector& At)
	{
		const FVector Local = ToWorld.InverseTransformPosition(At);
		return ToWorld.TransformPosition(FVector(Local.X, Local.Y, Road->TerrainHeight(FVector2D(Local)))).Z;
	};
	const float Left = Ground(OnRoad - Side), Right = Ground(OnRoad + Side);
	TracksideLocation = Left < Right ? OnRoad - Side : OnRoad + Side;
	TracksideLocation.Z = FMath::Max(OnRoad.Z, FMath::Min(Left, Right)) + 200.f;
	TracksideSpline = Spline;
	TracksideRouteCm = Ahead;
	return true;
}

// 100.1: in the garage the bike and the rider leave lighting channel 0, so the map's sun no longer reaches them
// and the studio lights (channel 1) take over; the sky light and Lumen's bounce light ignore channels and stay.
// Outside the garage they go back to the sun. Every tick while in the garage, because a frame bought there
// brings new parts on the default channel.
// ponytail: without channel 0 the bike casts no sun shadow on the road in the garage (the key's shadow lands
// only on channel 1, i.e. on the bike itself); a contact shadow under the wheels if that ever shows
// 100.1: white-point luminance of the garage's fixed exposure. The project keeps the legacy luminance range
// (r.DefaultFeature.AutoExposure.ExtendDefaultLuminanceRange is off), the same scale as build_maps.py
// grading(exposure=1.0), "a sunny scene"; higher is darker. Not EV100: tuned by eye against Coast at 6:30, 12, 18 h
static constexpr float GarageExposureLuminance = 1.5f;

// 107.1: exposure of the world and hour (WLLook.h) on the ride camera; the garage sets its own
void AWLBike::ApplyExposure()
{
	const FString Map = GetWorld()->GetMapName();
	if (bStudioLit || !WLLook::HasExposure(Map))
	{
		return;
	}
	const WLLook::FExposure Look = WLLook::Exposure(Map, WLDayNight::CurrentNight());
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = Look.Bias;
	PP.bOverride_LocalExposureHighlightContrastScale = PP.bOverride_LocalExposureShadowContrastScale = true;
	PP.LocalExposureHighlightContrastScale = Look.Highlights;
	PP.LocalExposureShadowContrastScale = Look.Shadows;
	const TOptional<FVector4> Gain = WLLook::ColorGain(Map); // 119.1; switched off again after a change of the world
	PP.bOverride_ColorGain = PP.bOverride_ColorSaturation = Gain.IsSet();
	if (Gain.IsSet())
	{
		PP.ColorGain = Gain.GetValue();
		PP.ColorSaturation = FVector4(1.05, 1.05, 1.05, 1.0);
	}
}

void AWLBike::TickStudioLight(bool bGarage)
{
	const bool bChanged = bGarage != bStudioLit;
	if (!bGarage && !bChanged)
	{
		return;
	}
	bStudioLit = bGarage;
	// Made on first entering the garage, so bots and online riders (TickCamera is the player's only) carry none.
	// The rig sits on the bike's origin and takes the boom's yaw, so the lights circle the bike with the camera
	// and the side the viewer sees is always lit the same way. A spring arm's children sit at its socket, i.e.
	// at the camera, which is why they do not hang on the boom itself. Rig frame: the camera looks along +X
	// from -X, the bike's middle is at about (0, 0, 110). Key soft from the upper left, cool fill low on the
	// right, rim from behind on the right
	if (!StudioRig)
	{
		StudioRig = NewObject<USceneComponent>(this, TEXT("StudioRig"));
		StudioRig->SetupAttachment(RootComponent);
		StudioRig->RegisterComponent();
		struct FStudio { const TCHAR* Name; FVector Pos; float Candela; FLinearColor Color; bool bShadow; };
		static const FStudio Studio[] = {
			{ TEXT("StudioKey"), FVector(-300.f, -280.f, 230.f), 40.f, FLinearColor(1.f, 0.97f, 0.92f), true },
			{ TEXT("StudioFill"), FVector(-350.f, 300.f, 60.f), 12.f, FLinearColor(0.92f, 0.96f, 1.f), false },
			{ TEXT("StudioRim"), FVector(250.f, 220.f, 250.f), 30.f, FLinearColor(1.f, 1.f, 1.f), false },
		};
		for (const FStudio& S : Studio)
		{
			URectLightComponent* Light = NewObject<URectLightComponent>(this, S.Name);
			Light->SetupAttachment(StudioRig);
			Light->SetRelativeLocationAndRotation(S.Pos, (FVector(0.f, 0.f, 110.f) - S.Pos).Rotation());
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetIntensityUnits(ELightUnits::Candelas);
			Light->SetIntensity(S.Candela);
			Light->SetLightColor(S.Color);
			Light->SetSourceWidth(90.f);
			Light->SetSourceHeight(90.f);
			// The lights stand 4.3-4.8 m from the bike's middle; 7 m keeps them off riders further away
			Light->SetAttenuationRadius(700.f);
			Light->SetCastShadows(S.bShadow);
			Light->SetLightingChannels(false, true, false);
			Light->RegisterComponent();
			StudioLights.Add(Light);
		}
	}
	StudioRig->SetRelativeRotation(FRotator(0.f, SpringArm->GetRelativeRotation().Yaw, 0.f));
	if (bChanged)
	{
		for (URectLightComponent* Light : StudioLights)
		{
			Light->SetVisibility(bGarage);
		}
		// A fixed exposure: the automatic one opens up for a dim evening or night world and blew the studio-lit
		// rider out to white. With it the sky gives the base light at any hour and the studio lights (about 2 lux
		// key, 0.6 fill, 1.5 rim at the bike) shape it; the world behind keeps its hour and darkens at night. The
		// world's exposure bias (-0.35 to +0.55) goes too; its colour grading stays.
		// ponytail: the paused menu after the garage keeps the garage exposure, and the ride adapts from it in
		// 1-3 s after resuming; a camera cut or an eye adaptation reset on resume if that ever bothers
		FPostProcessSettings& PP = Camera->PostProcessSettings;
		PP.bOverride_AutoExposureMinBrightness = PP.bOverride_AutoExposureMaxBrightness = bGarage;
		PP.AutoExposureMinBrightness = PP.AutoExposureMaxBrightness = GarageExposureLuminance;
		PP.bOverride_AutoExposureBias = bGarage;
		PP.AutoExposureBias = 0.f;
		PP.bOverride_LocalExposureHighlightContrastScale = PP.bOverride_LocalExposureShadowContrastScale = false;
	}
	TInlineComponentArray<UPrimitiveComponent*> Prims(this);
	for (UPrimitiveComponent* Part : Prims)
	{
		// The rider always keeps channel 1 (29.1, FaceFill); everything else is on channel 0 outside the garage.
		// SetLightingChannels does nothing when the channels already match
		Part->SetLightingChannels(!bGarage, bGarage || Part == RiderMesh, false);
	}
}

// 94.13 (built in 94.10): the smart trainer (Scripts/make_trainer_model.py) sits under the rear axle in place of
// the rear wheel.
// It keeps the materials of its GLB, hence its own component instead of an entry in Parts, which all take the
// frame's tint. Applied every frame: SetVisibility ignores a value that is already set, and a new frame
// (ReloadBikeMeshes) brings its rear wheel back visible
void AWLBike::ShowTrainer(bool bShow)
{
	if (bShow && !TrainerMesh && !bTrainerLoadTried)
	{
		bTrainerLoadTried = true;
		UStaticMesh* Trainer = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Trainer/smart_trainer/StaticMeshes/smart_trainer.smart_trainer"),
			nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Trainer)
		{
			TrainerMesh = NewObject<UStaticMeshComponent>(this, TEXT("TrainerMesh"));
			TrainerMesh->SetupAttachment(LeanPivot);
			TrainerMesh->SetStaticMesh(Trainer);
			TrainerMesh->SetRelativeLocation(FVector(RearAxleXCm, 0.f, 0.f));
			TrainerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			TrainerMesh->RegisterComponent();
			UE_LOG(LogTemp, Display, TEXT("WL trainer: smart trainer under the rear axle"));
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("WL trainer missing: /Game/Trainer/smart_trainer — Scripts/make_trainer_model.py and import_assets.py build it"));
		}
	}
	if (!TrainerMesh)
	{
		return;
	}
	TrainerMesh->SetVisibility(bShow);
	// Both the frame's own parts and the loaded model parts hang on the wheel pivots. Only what this function
	// hid comes back: LoadBikeMeshes hides the primitive stand-ins for good once a model is loaded
	if (bShow)
	{
		TrainerHiddenParts.Reset();
		for (const TArray<TObjectPtr<UStaticMeshComponent>>* Set : { &Parts, &BikeMeshParts })
		{
			for (UStaticMeshComponent* Part : *Set)
			{
				if (Part && Part->GetAttachParent() == WheelPivots[0] && Part->IsVisible())
				{
					TrainerHiddenParts.Add(Part);   // tyre, hub and spokes of the rear wheel
					Part->SetVisibility(false);
				}
			}
		}
	}
	else
	{
		for (UStaticMeshComponent* Part : TrainerHiddenParts)
		{
			if (Part)
			{
				Part->SetVisibility(true);
			}
		}
		TrainerHiddenParts.Reset();
	}
}

// While paused the camera manager does not tick (bShouldPerformFullTickWhenPaused is false),
// otherwise the garage or photo mode image would stay frozen at the moment the pause began
void AWLBike::UpdatePausedCamera(APlayerController* PC, float DeltaSeconds)
{
	if (GetWorld()->IsPaused() && PC && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->UpdateCamera(DeltaSeconds);
	}
}

void AWLBike::EnterPhoto(APlayerController* PC)
{
	bPhotoMode = true;
	PC->SetPause(true); // the rider stands still, the camera flies free
	// 38.1: riders off screen kept an old pose; the free camera may swing round to them while paused
	for (TActorIterator<AWLBike> It(GetWorld()); It; ++It)
	{
		It->PoseNow();
	}
	// Otherwise, when standing, the motion blur of the last frame freezes (like in the menu)
	if (IConsoleVariable* Amount = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
	{
		Amount->Set(0.f, ECVF_SetByCode);
	}
	const FVector CameraLoc = Camera->GetComponentLocation();
	PhotoLocation = CameraLoc; // world coordinates: the road can run in any direction
	PhotoRotation = (GetActorLocation() + FVector(0.f, 0.f, 110.f) - CameraLoc).Rotation();
	// Dev: -wlphotocam=x,y,z (cm) puts the free camera somewhere else and -wlphotoyaw/-wlphotopitch turn it.
	// A beach close-up needs this: the coastal roads keep 150-170 m to the shore (104.21), the rest of the
	// network runs inland — the camera still has to be put where the view should come from.
	FString PhotoAt;
	TArray<FString> PhotoParts;
	// bShouldStopOnSeparator false: the default stops at the comma of the x,y,z list
	const bool bPlaced = FParse::Value(FCommandLine::Get(), TEXT("wlphotocam="), PhotoAt, false)
		&& PhotoAt.ParseIntoArray(PhotoParts, TEXT(","), true) == 3;
	if (bPlaced)
	{
		PhotoLocation = FVector(FCString::Atof(*PhotoParts[0]), FCString::Atof(*PhotoParts[1]), FCString::Atof(*PhotoParts[2]));
		PhotoRotation = (GetActorLocation() + FVector(0.f, 0.f, 110.f) - PhotoLocation).Rotation();
	}
	float PhotoYaw = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("wlphotoyaw="), PhotoYaw))
	{
		PhotoRotation.Yaw = PhotoYaw;
	}
	float PhotoPitch = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("wlphotopitch="), PhotoPitch))
	{
		PhotoRotation.Pitch = PhotoPitch;
	}
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_DepthOfFieldFocalDistance = true;
	PP.bOverride_DepthOfFieldFstop = true;
	PP.DepthOfFieldFstop = 0.8f;
	PP.DepthOfFieldFocalDistance = FVector::Dist(CameraLoc, GetActorLocation() + FVector(0.f, 0.f, 110.f));
	if (bPlaced)
	{
		// A landscape shot has no subject at the rider's distance: f/32 keeps everything from ~0.4 m sharp
		// (TickPhoto still focuses on the rider every tick; the aperture does the work)
		PP.DepthOfFieldFstop = 32.f;
		UE_LOG(LogTemp, Display, TEXT("WL photo cam: %.0f %.0f %.0f, yaw %.1f, pitch %.1f"),
			PhotoLocation.X, PhotoLocation.Y, PhotoLocation.Z, PhotoRotation.Yaw, PhotoRotation.Pitch);
	}
}

void AWLBike::ExitPhoto(APlayerController* PC)
{
	bPhotoMode = false;
	PC->SetPause(false);
	// The free position belongs only to photo mode. 85.1: during a trackside shot the arm stands in world
	// space, where a relative zero would be the world origin: cut back onto the rider instead, the next tick
	// places a fresh trackside spot
	if (bTracksideShot)
	{
		LeaveTrackside();
	}
	else if (!bProblemView)
	{
		// 106.5: the problem view's arm stands in world space; a relative zero would put it at the origin
		SpringArm->SetRelativeLocation(FVector::ZeroVector);
	}
	bCameraSnap = true; // straight back to the riding view instead of zooming out of the bike
	bDevCamera = false; // -wlarm: the normal view applies again after the photo
	if (IConsoleVariable* Amount = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
	{
		Amount->Set(-1.f, ECVF_SetByCode);
	}
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_DepthOfFieldFocalDistance = false;
	PP.bOverride_DepthOfFieldFstop = false;
}

void AWLBike::TickPhoto(APlayerController* PC, float DeltaSeconds)
{
	TickDevShot(DeltaSeconds);
	TrainerPower->GetWatts(DeltaSeconds); // drain the buffer like in the pause menu, otherwise the trainer disconnects
	if (!PC)
	{
		return;
	}
	if (PC->WasInputKeyJustPressed(EKeys::P) || PC->WasInputKeyJustPressed(EKeys::Escape))
	{
		ExitPhoto(PC);
		return;
	}
	if (PC->WasInputKeyJustPressed(EKeys::Enter))
	{
		FScreenshotRequest::RequestScreenshot(false); // without HUD
		UE_LOG(LogTemp, Display, TEXT("WL photo saved"));
	}
	// mouse look; WASD flies, Q/E up and down, Shift three times faster
	float MouseX = 0.f, MouseY = 0.f;
	PC->GetInputMouseDelta(MouseX, MouseY);
	PhotoRotation.Yaw += MouseX * 0.25f;
	PhotoRotation.Pitch = FMath::Clamp(PhotoRotation.Pitch - MouseY * 0.25f, -80.f, 80.f);
	const FVector Forward = PhotoRotation.Vector();
	const FVector Right = FRotationMatrix(PhotoRotation).GetScaledAxis(EAxis::Y);
	FVector Move = Forward * (PC->IsInputKeyDown(EKeys::W) - PC->IsInputKeyDown(EKeys::S))
		+ Right * (PC->IsInputKeyDown(EKeys::D) - PC->IsInputKeyDown(EKeys::A));
	Move.Z += PC->IsInputKeyDown(EKeys::E) - PC->IsInputKeyDown(EKeys::Q);
	const float Speed = (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift)) ? 1200.f : 400.f;
	PhotoLocation += Move.GetSafeNormal() * Speed * DeltaSeconds;
	// focus on the rider, not the center of the frame
	Camera->PostProcessSettings.DepthOfFieldFocalDistance =
		FVector::Dist(PhotoLocation, GetActorLocation() + FVector(0.f, 0.f, 110.f));
}

int32 AWLBike::GetGear() const
{
	return TrainerPower ? TrainerPower->GetGear() : 0;
}

namespace
{
	// One parameter, four kinds of rider material (M_Color, M_RiderSkin, M_RiderHair, M_Jersey): every garage or bot
	// colour goes through the same BaseColorFactor
	void TintMaterial(UMaterialInstanceDynamic* Material, const FLinearColor& Color)
	{
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Color);
		}
	}
}

void AWLBike::ApplyGearColors()
{
	const UWLProfile& Profile = UWLProfile::Get();
	// The figure wears the gear as material slots; created in BeginPlay after this first call
	TintMaterial(RiderHelmet, Profile.EquippedColor(EWLGearSlot::Helmet));
	TintMaterial(RiderGlasses, Profile.EquippedColor(EWLGearSlot::Glasses));
	TintMaterial(RiderShoes, Profile.EquippedColor(EWLGearSlot::Shoes));
	ApplyGlow(); // a new gear colour changes whether the part glows in an accent
}

// 38.12: figure, hair colour and skin tone from the garage. The figure picks the mesh; the other two are
// material tints, so switching them needs no reload
void AWLBike::ApplyProfileLook()
{
	const UWLProfile& Profile = UWLProfile::Get();
	const bool bGlassesChanged = (RiderGlassesOn != 0) != (Profile.GlassesOn != 0);
	RiderGlassesOn = Profile.GlassesOn ? 1 : 0;
	SetRiderLook(DevFigure != INDEX_NONE ? uint8(DevFigure) : uint8(Profile.RiderFigure), uint8(Profile.Hairstyle),
		WLGear::SkinTones()[Profile.SkinTone], WLGear::HairColors()[Profile.HairColor]);
	if (bGlassesChanged)
	{
		PoseNow(); // the garage is paused: taking the glasses off shows only when posed now
	}
}

void AWLBike::SetRiderLook(uint8 Figure, uint8 Hairstyle, const FLinearColor& Skin, const FLinearColor& Hair)
{
	const bool bLookChanged = Figure != RiderFigure || Hairstyle != RiderHairstyle;
	RiderHairstyle = Hairstyle;
	if (Figure != RiderFigure)
	{
		RiderFigure = Figure;
		LoadRiderMesh(); // another mesh; its slots are the same, so the material overrides stay
	}
	TintMaterial(RiderSkin, Skin);
	TintMaterial(RiderHair, Hair);
	// 38.14: brows and stubble in M_RiderSkin take the rider's hair colour from the same face mask
	if (RiderSkin)
	{
		RiderSkin->SetVectorParameterValue(TEXT("HairColor"), Hair);
	}
	if (bLookChanged)
	{
		// 38.12: the new rider starts with a still tail instead of the previous one's swing
		TailSwing = FVector::ZeroVector;
		bTailSeeded = false;
		// The garage pauses the world, so its preview does not tick: a new mesh or hairstyle shows only now
		PoseNow();
	}
}

// 38.11: a bot's own skin, gear colours, build and posture, so a field is not a row of copies. All of it
// comes from the seed, the same seed always giving the same rider.
void AWLBike::ApplyBotLook(const FString& Seed)
{
	const WLGear::FWLBotLook Look = WLGear::BotLook(Seed);
	RiderTorsoDeg = Look.TorsoDeg;
	if (!RiderMesh)
	{
		return;
	}
	// The build goes on LeanPivot: bike and rider grow together like a smaller or larger frame, so the
	// pose keeps every contact point instead of stretching a smaller body to the same bars
	LeanPivot->SetRelativeScale3D(FVector(Look.Scale));
	// 38.12: figure, hair and skin from the same seed as the gear colours; a bot starts on the female
	// figure about four times in ten, and wears its own glasses whatever the garage says about the player's
	SetRiderLook(Look.Figure, Look.Hairstyle, Look.Skin, Look.Hair);
	RiderGlassesOn = 1;
	TintMaterial(RiderHelmet, Look.Helmet);
	TintMaterial(RiderGlasses, Look.Glasses);
	TintMaterial(RiderShoes, Look.Shoes);
	// 129.5: shorts and socks keep the imported material on the player and get a colour here; print, sleeves and eyes vary
	auto Cloth = [&](int32 Slot, const FLinearColor& Color, float Roughness)
	{
		if (Slot != INDEX_NONE && BaseMaterial)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			TintMaterial(Material, Color);
			Material->SetScalarParameterValue(TEXT("RoughnessFactor"), Roughness);
			RiderMesh->SetMaterial(Slot, Material);
		}
	};
	Cloth(RiderShortsSlot, Look.Shorts, 0.55f);
	Cloth(RiderSocksSlot, Look.Socks, 0.8f);
	if (RiderSkin)
	{
		RiderSkin->SetVectorParameterValue(TEXT("IrisColor"), Look.Iris);
	}
	if (RiderJersey)
	{
		// A group rides in one kit, its leader included
		const bool bTeam = Pacer.IsValid() || bGroupLeader || bPacer;
		RiderJersey->SetVectorParameterValue(TEXT("PrintTint"), bTeam ? FLinearColor(0.f, 0.f, 0.f, 0.f) : Look.Print);
		RiderJersey->SetScalarParameterValue(TEXT("PrintAmount"), bTeam ? 1.f : Look.PrintAmount);
		RiderJersey->SetScalarParameterValue(TEXT("Sleeves"), bTeam ? 0.f : Look.Sleeves);
	}
	ApplyGlow(); // a darker helmet or kit still glows on the neon ride
}

void AWLBike::ApplyGlow()
{
	// 23.2: in the neon world the bike lights up. 117.1: as accents. The rims shine, a near-black one in a neon colour;
	// the helmet a little; every other part only a trace of its own colour, so black kit stays black and the moon and
	// the lights of the street model the folds. Glow stays 0 everywhere else, which leaves the other worlds untouched.
	// 117.2: M_Bike and M_Jersey light only their outline (GlowEdge), so they take more; the rims shine all over
	constexpr float RimGlow = 0.25f, HelmetGlow = 0.02f, PartGlow = 0.008f, EdgeGlow = 0.05f; // the knobs
	if (!IsNeonWorld(GetWorld()))
	{
		return;
	}
	auto Light = [](UMaterialInstanceDynamic* Material, float Glow, bool bRim = false)
	{
		if (Material)
		{
			FLinearColor Color;
			Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("BaseColorFactor")), Color);
			// RGB only: GetMax would read the alpha of 1 and call every part bright
			const bool bDark = bRim && FMath::Max3(Color.R, Color.G, Color.B) < 0.2f;
			// The material glows in GlowTint alone, so the accent is not darkened by a black base colour
			Material->SetVectorParameterValue(TEXT("GlowTint"),
				bDark ? FLinearColor(0.05f, 0.85f, 1.f) : Color);
			float Edge = 0.f; // stays 0 in M_Color, which has no outline
			Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("GlowEdge")), Edge);
			Material->SetScalarParameterValue(TEXT("Glow"), Edge > 0.f && !bRim ? EdgeGlow : Glow);
			if (bRim && Edge > 0.f)
			{
				Material->SetScalarParameterValue(TEXT("GlowEdge"), 0.f);
			}
		}
	};
	for (const TArray<TObjectPtr<UStaticMeshComponent>>* Set : { &Parts, &BikeMeshParts })
	{
		for (UStaticMeshComponent* Part : *Set)
		{
			if (Part)
			{
				const TArray<FName> SlotNames = Part->GetMaterialSlotNames(); // the primitive parts have no rim slot
				for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
				{
					const bool bRim = SlotNames.IsValidIndex(Slot) && SlotNames[Slot].ToString().Contains(TEXT("Rim"));
					Light(Cast<UMaterialInstanceDynamic>(Part->GetMaterial(Slot)), bRim ? RimGlow : PartGlow, bRim);
				}
			}
		}
	}
	Light(RiderJersey, PartGlow);
	Light(RiderHelmet, HelmetGlow);
	Light(RiderGlasses, PartGlow);
	Light(RiderShoes, PartGlow);
}

void AWLBike::RefreshRider()
{
	Rider = UWLProfile::Get().Rider();
	ApplyProfileLook(); // 38.12: a figure or hair change in the garage may swap the mesh
	ApplyGearColors();
	// jersey change in the garage; a segment jersey won on this ride stays
	if (!bWonJersey)
	{
		WearJerseyItem(UWLProfile::Get().EquippedKit);
	}
}

bool AWLBike::IsTrainerActive() const
{
	return TrainerPower && TrainerPower->IsActive();
}

void AWLBike::UseBlePower()
{
	if (BlePower && TrainerPower != BlePower)
	{
		TrainerPower = BlePower;
		WLBle::WatchPower(true);
		UE_LOG(LogTemp, Display, TEXT("WL power source: Bluetooth (device choice)"));
	}
}

void AWLBike::UseUdpPower()
{
	// -wlble means: the ride stays on the Bluetooth trainer, "Automatic" keeps looking there
	if (UdpPower && TrainerPower != UdpPower && !FParse::Param(FCommandLine::Get(), TEXT("wlble")))
	{
		TrainerPower = UdpPower;
		WLBle::WatchPower(false);
		UE_LOG(LogTemp, Display, TEXT("WL power source: UDP bridge"));
	}
}

void AWLBike::SetTrainerErgWatts(float Watts)
{
	if (TrainerPower)
	{
		TrainerPower->SetErgTarget(Watts);
		// 111.1: Tick, which sends the target with the grade, does not get there in the menu. Only on a change: SetGrade
		// repeats an old target every second, and a calibration started from the menu needs the trainer to itself
		const bool bPaused = GetWorld()->IsPaused();
		if (bPaused && Watts > 0.f && FMath::Abs(Watts - PausedErgWatts) >= 0.5f)
		{
			PausedErgWatts = Watts;
			TrainerPower->SetGrade(0.f); // the grade itself is ignored in ERG
		}
		else if (!bPaused)
		{
			PausedErgWatts = 0.f;
		}
	}
}

// 36.1: the ride actions call this; the key lives in AWLHud::RideActions()
void AWLBike::ShiftGear(int32 Direction)
{
	if (TrainerPower)
	{
		TrainerPower->ShiftGear(Direction);
	}
}

void AWLBike::Steer(float Direction, float DeltaSeconds)
{
	if (Direction == 0.f || !Road)
	{
		return;
	}
	// ponytail: riders and bots ride through each other; lane spacing to them would go here if overlapping looks wrong.
	LaneTargetM = FMath::Clamp(LaneTargetM + Direction * WLPhysics::LaneSpeedMps * DeltaSeconds,
		-MaxLaneOffsetM(), MaxLaneOffsetM());
}

bool AWLBike::RidesBackwards() const
{
	// 86.4: a relay rider carries the sender's heading in SteerState (TickRemote)
	return FacesOwnHeading() && FMath::Cos(FMath::DegreesToRadians(SteerState.HeadingDeg)) < 0.f;
}

bool AWLBike::RidesAgainstSpline() const
{
	// 106.21: parity, not OR: riding backwards on a reverse twin or oncoming on a reverse twin moves along the
	// spline; the OR flipped the trackside camera, the lean and the grade of FollowRoad there
	const bool bReverse = Road && Road->GetEdgePaths().IsValidIndex(CurrentEdge) && Road->GetEdgePaths()[CurrentEdge].bReverse;
	return WLCamera::AgainstSpline(bReverse, bOncoming || RidesBackwards());
}

bool AWLBike::UsesSelfSteer() const
{
	// 86.2: only the own rider; bots, relay riders and oncoming traffic stay on the road line
	static const bool bDevSteer = FParse::Param(FCommandLine::Get(), TEXT("wlsteer"));
	// Screenshot and check runs share the player's profile; nobody steers there, so only the flag counts
	static const bool bShotRun = FString(FCommandLine::Get()).Contains(TEXT("-wlshot"));
	return !bBot && !bOncoming && Road && (bDevSteer || (!bShotRun && UWLProfile::Get().SteerMode == 1));
}

float AWLBike::MaxLaneOffsetM() const
{
	// 1 m margin so rider and handlebar stay on the surface; width of the current edge (forest path is narrower)
	if (!Road)
	{
		return 2.f;
	}
	const float WidthM = Road->GetEdgePaths().IsValidIndex(CurrentEdge) ? Road->GetEdgePaths()[CurrentEdge].WidthM : Road->RoadWidthM;
	return FMath::Max(WidthM * 0.5f - 1.f, 0.f);
}

void AWLBike::PlaceRod(UStaticMeshComponent* Rod, const FVector& A, const FVector& B, float WidthM, float DepthM)
{
	const FVector Dir = B - A;
	Rod->SetRelativeLocationAndRotation((A + B) * 0.5f, Dir.Rotation());
	Rod->SetRelativeScale3D(FVector(Dir.Size() / 100.f, WidthM, DepthM > 0.f ? DepthM : WidthM)); // cube is 1 m
}

namespace
{
	// Best time of a route in minutes and seconds
	FString ClockText(float Seconds)
	{
		const int32 S = FMath::FloorToInt32(FMath::Max(Seconds, 0.f));
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}
}

// 38.6: the hand position per frame (Docs/konzept-fahrer.md 3.8): the ride's rule first, then the rider's
// habit, then the choice key L holds. A pose change moves one hand after the other (0.9 s), and a short dwell on the way
// keeps a threshold from flickering between two holds
void AWLBike::TickGrip(float DeltaSeconds, float FtpW)
{
	const int32 Count = WLPose::PoseCount(*Fit);
	if (!Grip.bSeeded)
	{
		Grip.Seed(int32(GetUniqueID()), Count);
	}
	// -wlpose holds a position for screenshots, like -wlgesture does
	if (DevPose > 0 && !bBot)
	{
		Grip.Pose = FMath::Clamp(DevPose - 1, 0, Count - 1);
		Grip.From = DevHold >= 0.f ? 0 : Grip.Pose; // -wlholdat: on the way there from the default hold
		Grip.Blend = DevHold >= 0.f ? FMath::Min(DevHold, 1.f) : 1.f;
		return;
	}
	const int32 Before = Grip.Pose;
	// A bot rides at its own target power, so the player's FTP says nothing about the effort behind its watts;
	// its target is the reference its own ride is measured against. A relay rider is not a bot here: it has
	// no target, and its posture runs on the assumed FTP (RemoteFtpWkg of the weight it reported)
	const float RefWatts = bBot && !bRemote && BotWatts > 0.f ? BotWatts : FtpW;
	// 128.1: nobody stands up or stops on the aero bars: the hands go to the base bar at once, whatever the key chose
	const bool bLeaveAero = GetGripKind() == WLBikeContacts::EGripPose::AeroEnd && (bStanding || SpeedMps < 3.f);
	// 129.2: for a gesture or a drink the hands go to the hold for riding with one hand, then back to a chosen one
	const bool bFree = !bStanding && !bSupertuck && (Gesture != EWLGesture::None || Activity != WLPose::EActivity::None
		|| (WantedActivity != WLPose::EActivity::None && bWishFits) || (ActivityClock.Due() && bActivityAllowed));
	// 129.3: who brakes or stands has the levers in reach
	const int32 Levers = bFree || bSupertuck ? -1 : StopClock.Hold(GetGripKind(), Grip);
	Grip.Lend(bFree || Levers >= 0);
	Grip.Tick(DeltaSeconds, bFree ? WLPose::FreeHandPose(GetGripKind()) : Levers >= 0 ? Levers
		: WLPose::GripRule(GetGripKind(), SpeedMps * 3.6f, GradePercent, LastWatts, RefWatts, bStanding), Count, bLeaveAero || bFree || Levers >= 0);
	if (Grip.Pose != Before)
	{
		// The change is logged so a screenshot run proves the automatic schedule: -wlshot=600 plus the log
		// shows which hold the rider took at which second
		UE_LOG(LogTemp, Display, TEXT("WL grip hold %d from %.0f s%s"), Grip.Pose, GetWorld()->GetTimeSeconds(),
			bBot ? TEXT(" (bot)") : TEXT(""));
	}
}

void AWLBike::CycleGrip()
{
	Grip.Choose(WLPose::PoseCount(*Fit));
	UE_LOG(LogTemp, Display, TEXT("WL grip hold %d by key from %.0f s"), Grip.Pose, GetWorld()->GetTimeSeconds());
}

void AWLBike::StartActivity(WLPose::EActivity New)
{
	if (New == WLPose::EActivity::None || New == Activity || Gesture != EWLGesture::None)
	{
		return; // one arm, one thing at a time; 129.5: what runs by itself ends first, the wish waits for it
	}
	if (bRacer && !bRaceDone && GetRaceRemainingM() < 300.f)
	{
		return; // 129.2: the winner needs both arms at the line
	}
	// 129.2: the key asks, the rider drinks as soon as it fits (TickActivity): not out of the saddle, tucked, in a bend or
	// at a stop, where the arm does not reach the cage. A wish older than this is forgotten
	WantedActivity = New;
	WantedLeft = 8.f;
}

void AWLBike::BeginActivity(WLPose::EActivity New)
{
	WantedActivity = WLPose::EActivity::None;
	ActivityClock.Start(New);
	Activity = ActivityClock.Activity;
	ActivityLeanMax = -1.f;
	UE_LOG(LogTemp, Display, TEXT("WL activity %s from %.0f s%s"), New == WLPose::EActivity::Drink ? TEXT("drink") : New == WLPose::EActivity::Shake ? TEXT("shake") : TEXT("wipe"),
		GetWorld()->GetTimeSeconds(), bBot ? TEXT(" (bot)") : TEXT(""));
}

// 38.10: the random plan of the local activities (concept 3.10). A drink or a shake starts by itself only
// seated between 6 and 45 km/h, not tucked, in a bend or standing at a stop and not in the last
// kilometre of a race; a bot's effort is measured against its own target power, as its grip is (TickGrip)
void AWLBike::TickActivity(float DeltaSeconds, float FtpW)
{
	if (!ActivityClock.bSeeded)
	{
		ActivityClock.Seed(int32(GetUniqueID()));
	}
	const float RefWatts = bBot && !bRemote && BotWatts > 0.f ? BotWatts : FtpW;
	bActivityAllowed = Gesture == EWLGesture::None && WLPose::ActivityAllowed(StandAlpha < 0.05f, TuckAlpha > 0.05f, StopClock.Stop > 0.05f,
		SpeedMps * 3.6f, LeanAngle, LastWatts, RefWatts, bRacer && !bRaceDone, GetRaceRemainingM());
	// 129.2: the reach is measured once at the start, so the hands have to be in the free-hand hold by then (TickGrip)
	const bool bReady = (DevPose > 0 && !bBot) || (Grip.Pose == WLPose::FreeHandPose(GetGripKind()) && Grip.Blend >= 1.f);
	ActivityClock.Tick(DeltaSeconds, bActivityAllowed, bReady && WantedActivity == WLPose::EActivity::None); // the key's wish goes first
	bWishFits = Gesture == EWLGesture::None && StandAlpha < 0.05f && TuckAlpha < 0.05f && StopClock.Stop < 0.05f && FMath::Abs(LeanAngle) < 8.f;
	if (WantedActivity != WLPose::EActivity::None)
	{
		WantedLeft -= DeltaSeconds;
		if (WantedLeft <= 0.f)
		{
			WantedActivity = WLPose::EActivity::None;
		}
		else if (bReady && bWishFits && !ActivityClock.Running())
		{
			BeginActivity(WantedActivity);
		}
	}
	// -wlactivity keeps running one for screenshots
	if (DevActivity > 0 && !bBot && !ActivityClock.Running())
	{
		StartActivity(WLPose::EActivity(FMath::Clamp(DevActivity, 1, WLPose::ActivityCount)));
	}
	if (ActivityClock.Activity != Activity)
	{
		Activity = ActivityClock.Activity;
		ActivityLeanMax = -1.f;
		if (Activity == WLPose::EActivity::None)
		{
			UE_LOG(LogTemp, Display, TEXT("WL activity over at %.0f s"), GetWorld()->GetTimeSeconds());
		}
	}
}

void AWLBike::UpdatePose(bool bForce)
{
	const uint64 StartCycles = FPlatformTime::Cycles64();
	ON_SCOPE_EXIT { PoseCycles += FPlatformTime::Cycles64() - StartCycles; };
	// Points in cm in bike space: X forward, Y right, Z up (WLBikeContacts). The crank arms run 1 cm inside
	// their outer face, the pedal bodies outward from it
	for (int32 i = 0; i < 2; ++i)
	{
		const FVector Axle = WLPose::PedalAxle(CrankAngle, i);
		const FVector Inward(0.f, i ? -1.f : 1.f, 0.f);
		PlaceRod(Cranks[i], FVector(0.f, Axle.Y, WLBikeContacts::BottomBracketZ) + Inward, Axle + Inward, 0.025f);
		const FRotator Tilt(-WLPose::FootTiltDeg(CrankAngle, i), 0.f, 0.f); // 129.3: with the shoe
		PedalBodies[i]->SetRelativeLocationAndRotation(Axle - 4.f * Inward + Tilt.RotateVector(FVector(0.f, 0.f, 0.4f)), Tilt);
	}
	// The model's crankset is built with the right arm forward, the crank angle of 180 degrees
	CrankPivot->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(CrankAngle) + 180.f, 0.f, 0.f));
	const USkinnedAsset* Asset = RiderMesh->GetSkinnedAsset();
	// 38.1: a rider off screen is neither solved nor written (a large field is mostly behind the camera).
	// 45.2: the one frame of slack the engine grants is not enough when the renderer trails the game thread;
	// at 2.4 fps the rider in view counted as off screen and its legs froze while the cranks, set above,
	// kept turning
	if (!Asset || (!bForce && !RiderMesh->WasRecentlyRendered(WLPose::RecentTolerance(GetWorld()->GetDeltaSeconds()))))
	{
		return;
	}
	if (PoseRigAsset.Get() != Asset)
	{
		PoseRig = WLPose::MakeRig(Asset->GetRefSkeleton());
		PoseRigAsset = Asset;
	}
	// Mid asset swap the component may still hold the old bone count; the next frame poses
	if (!PoseRig.bValid || RiderMesh->BoneSpaceTransforms.Num() != PoseRig.Num())
	{
		return;
	}
	// 38.4: seated on this bike (saddle, torso angle, grips, pedals from WLBikeContacts), then tuck, standing
	// and gestures on top. 38.6: the hand position is a pose of the bike, and a change of it glides from the
	// hold before so the hands do not jump from one grip to the next
	WLPose::FPosture Posture;
	Posture.Stand = StandAlpha;
	Posture.Tuck = TuckAlpha;
	Posture.Effort = EffortAlpha;
	Posture.Stop = StopClock.Stop;
	Posture.TorsoDeg = RiderTorsoDeg; // 38.11: each bot's own posture streak (WLGear::BotLook); the player's is 0
	Posture.StandSide = StandSide;
	Posture.Brake = StopClock.Brake;
	Posture.PushBackCm = StopClock.TravelCm;
	if (!bGaragePose)
	{
		Posture.Breath = 0.5f - 0.5f * FMath::Cos(BreathPhase);
		Posture.Shift = CoastAlpha * FMath::Sin(0.55f * LifeTime) * FMath::Sin(0.21f * LifeTime);
		Posture.HeadYaw = HeadYaw;
		Posture.HeadRoll = HeadRoll;
	}
	WLPose::FInput In = WLPose::Riding(PoseRig, *Fit, CrankAngle, SteerAngle, Grip.Pose, Posture);
	if (Grip.Blend < 1.f && Grip.From != Grip.Pose)
	{
		In = WLPose::ChangeHold(WLPose::Riding(PoseRig, *Fit, CrankAngle, SteerAngle, Grip.From, Posture), In, Grip.Blend, Grip.bLeftFirst);
	}
	In.MeshToBike = RiderMesh->GetRelativeTransform();
	// 38.7: the time trial bike wears its own helmet, whose visor takes the place of the glasses
	// 105.1: from 22 to 31 December the Santa hat replaces both helmets everywhere but the garage, where the
	// helmet being equipped has to stay visible
	const bool bSanta = WLPose::SantaHat() && !bGaragePose;
	In.HiddenAccessories = WLPose::HiddenAccessoriesForModel(Fit->Model, bSanta);
	// 38.12: the garage's "Brille" row takes the glasses off; the time trial visor still shows
	if (!RiderGlassesOn)
	{
		In.HiddenAccessories |= 1 << WLPose::Glasses;
	}
	// 105.1: the hat flutters in the wind: a little layback with the speed and a light sine on its two tip
	// bones. The phase differs per bike, so a field of bots does not flap in step; the bike supplies numbers,
	// the pose stays a pure function
	if (bSanta)
	{
		const float Now = GetWorld()->GetTimeSeconds() + 0.37f * float(GetUniqueID() & 0x3f);
		const float Wind = FMath::Clamp(GetSpeedKmh() / 30.f, 0.3f, 1.f);
		In.HatBack = FMath::DegreesToRadians(FMath::Min(0.12f * GetSpeedKmh(), 8.f));
		In.HatFlap = FMath::DegreesToRadians(2.5f) * FMath::Sin(Now * 5.3f) * Wind;
		In.HatLift = FMath::DegreesToRadians(1.5f) * FMath::Sin(Now * 3.7f) * Wind;
	}
	// 38.10: the rider's own bottle in the cage under the down tube (WLBikeContacts); the drink takes it out
	In.BottleBase = FVector(Fit->BottleX, Fit->BottleY, Fit->BottleZ);
	In.BottleAxis = FVector(Fit->BottleDirX, Fit->BottleDirY, Fit->BottleDirZ);

	// 38.10: the drink and the shake of concept 3.10, on top of the seated pose and exclusive with a gesture
	// (StartActivity/StartGesture). The lean and the mouth come from a second solve of this frame, so the
	// bottle goes to where the lips really are
	WLPose::FActivityPose Act;
	if (Activity != WLPose::EActivity::None)
	{
		WLPose::FActivityInput AIn;
		for (int32 i = 0; i < 2; ++i)
		{
			AIn.Palm[i] = In.Grip[i]; // the activity's path starts at the palm, as its targets are palms
		}
		AIn.Reach = WLPose::ArmLength(PoseRig);
		AIn.Grip = In.BottleBase + In.BottleAxis.GetSafeNormal() * WLPose::BottleGrip;
		AIn.BottleAxis = In.BottleAxis;
		AIn.bShakeOther = ActivityClock.bShakeOther;
		AIn.ShakeSwitch = ActivityClock.ShakeSwitch;
		WLPose::FInput Leaned = In;
		if (Activity == WLPose::EActivity::Drink)
		{
			// Measured once per run from the seated pose: how far this figure has to bend for the right hand
			// to reach the cage (the city bike's bottle sits close to the knees, the time trial's far ahead).
			// 97.2: measured at the wrist's target there and re-measured from the leaned pose (DrinkLean)
			if (ActivityLeanMax < 0.f)
			{
				ActivityLeanMax = WLPose::DrinkLean(PoseRig, In, AIn.Grip, AIn.BottleAxis, PoseScratch, PoseScratchBike);
			}
			const float LeanNow = WLPose::ActivityLean(Activity, ActivityClock.Time, ActivityClock.Duration);
			Leaned.TorsoPitch += ActivityLeanMax * LeanNow;
			Leaned.TorsoRoll += WLPose::DrinkRoll * LeanNow; // 97.2: the right shoulder drops towards the cage
			Leaned.ShoulderDrop = LeanNow;
			Leaned.HeadPitch = WLPose::ActivityHead(Activity, ActivityClock.Time, ActivityClock.Duration);
		}
		if (WLPose::Solve(PoseRig, Leaned, PoseScratch, PoseScratchBike))
		{
			AIn.Shoulder[0] = PoseScratchBike[PoseRig.Bones[WLPose::UpperL]].GetLocation();
			AIn.Shoulder[1] = PoseScratchBike[PoseRig.Bones[WLPose::UpperR]].GetLocation();
			AIn.Mouth = WLPose::MouthPoint(PoseRig, PoseScratchBike, Leaned.HeadPitch);
		}
		Act = WLPose::ActivityPose(Activity, ActivityClock.Time, ActivityClock.Duration, AIn);
		In.Bottle = Act.Bottle;
		In.BottleAxis = Act.BottleAxis;
		In.HeadPitch = Act.HeadPitch;
		if (Act.Lean > 0.f)
		{
			In.TorsoPitch += ActivityLeanMax * Act.Lean;
			In.TorsoRoll += WLPose::DrinkRoll * Act.Lean;
			In.ShoulderDrop = Act.Lean;
		}
	}

	WLPose::ApplyActivity(In, Act);
	// 38.9: the gesture on top; exclusive with an activity (StartActivity/StartGesture)
	if (Gesture != EWLGesture::None)
	{
		auto Applied = [&](EWLGesture Which, float Time, float Weight)
		{
			WLPose::FInput Out = In;
			// 129.2: the targets hang on the default hold, so they stay put while the hands change theirs
			const FVector Shoulder = Which == EWLGesture::Victory ? WLPose::VictoryShoulder(PoseRig, In, PoseScratch, PoseScratchBike) : FVector::ZeroVector;
			WLPose::ApplyAction(Out, WLPose::ActionPose(Which, WLPose::PoseWrist(*Fit, 0), In.GripAlong[1], In.GripIn[1], Time,
				Shoulder, WLPose::ArmLength(PoseRig)), Weight);
			return Out;
		};
		WLPose::FInput New = Applied(Gesture, GestureClock.Time, GestureClock.Blend());
		if (GestureCross < 1.f && GestureFrom.IsSet())
		{
			// 129.2: arms, torso and head from the pose before; seat and legs are this frame's
			WLPose::FInput From = GestureFrom.GetValue();
			From.Hip = New.Hip;
			From.Sit = New.Sit;
			From.SitAlpha = New.SitAlpha;
			for (int32 i = 0; i < 2; ++i)
			{
				From.Ball[i] = New.Ball[i];
				From.Ankle[i] = New.Ankle[i];
				From.KneePole[i] = New.KneePole[i];
				From.FootRot[i] = New.FootRot[i];
				From.FootFlat[i] = New.FootFlat[i];
			}
			New = WLPose::Blend(From, New, WLPose::FGestureClock::Ease(GestureCross));
		}
		In = New;
		GestureShown = New;
	}
	else if (GestureShown.IsSet())
	{
		GestureShown.Reset();
		GestureFrom.Reset();
	}
	// 38.12: the ponytail is posed by the spine (WLPose::FRig::PonytailCarry), and this pose cannot know
	// where the back will be, so the tip is the tail's carried line extended past its second segment. Speed
	// lays it further back, a turn swings it out; the time trial helmet has no tail (it lies tucked in)
	In.bPonytail = WLPose::ShowsPonytail(RiderHairstyle, In.HiddenAccessories, bSanta);
	if (In.bPonytail && PoseBike.Num() == PoseRig.Num() && PoseRig.Ponytail[0] != INDEX_NONE)
	{
		const float Dt = FMath::Clamp(GetWorld()->GetDeltaSeconds(), 0.f, 0.25f);
		// 54.11: the tail swings with the direction of travel, not with a lane change — the yaw of the body
		// minus the steering yaw is the road line again
		const float Yaw = GetActorRotation().Yaw - LaneYawDeg;
		if (!bTailSeeded)
		{
			TailYaw = Yaw;
			bTailSeeded = true;
		}
		const float YawRate = FMath::DegreesToRadians(FRotator::NormalizeAxis(Yaw - TailYaw)) / FMath::Max(Dt, 1e-3f);
		TailYaw = Yaw;
		// 3 cm per m/s^2 of turn (about 7 cm at 30 km/h in a 30 m radius)
		const FVector Target = FVector(0.f, -3.f * FMath::Clamp(SpeedMps * YawRate, -12.f, 12.f), 0.f);
		TailSwing = FMath::VInterpTo(TailSwing, Target, Dt, 4.f);
		// Laid back with the speed at 10 cm per 100 km/h; the turn's swing adds to it. Taken from the carried
		// line, never from the last solve: a tip built on the solved tail would turn it a little further back
		// every frame and creep into the horizontal however fast the rider goes
		In.PonytailTip = WLPose::CarriedTailTip(PoseRig, PoseBike,
			FVector(-0.10f * GetSpeedKmh(), 0.f, 0.f) + TailSwing);
	}
	else
	{
		// The time trial helmet has no tail; the spring starts fresh when the rider is back on a road bike
		bTailSeeded = false;
		TailSwing = FVector::ZeroVector;
	}
	// One write of the whole local pose; the component turns it into bone matrices in its own tick
	WLPose::Solve(PoseRig, In, RiderMesh->BoneSpaceTransforms, PoseBike);
	RiderMesh->MarkRefreshTransformDirty();
}

void AWLBike::PoseNow()
{
	UpdatePose(true);
	RiderMesh->RefreshBoneTransforms();
}

void AWLBike::CaptureCamera(FVector& Location, FRotator& Rotation, float& Fov) const
{
	if (Camera)
	{
		Location = Camera->GetComponentLocation();
		Rotation = Camera->GetComponentRotation();
		Fov = Camera->FieldOfView;
	}
}

void AWLBike::ApplyProblem(const FVector& Location, const FRotator& Rotation, const FVector& CameraLocation,
	const FRotator& CameraRotation, float Fov, int32 View)
{
	bProblemView = true;
	ProblemCameraLocation = CameraLocation;
	ProblemCameraRotation = CameraRotation;
	ProblemCameraFov = Fov;
	CameraView = static_cast<ECameraView>(FMath::Clamp(View, 0, int32(ECameraView::Count) - 1));
	SpeedMps = 0.f;
	SetActorLocationAndRotation(Location, Rotation);
}

void AWLBike::FollowRoad()
{
	// 106.5: the problem view stands still where the report put it
	if (bProblemView)
	{
		return;
	}
	if (!Road || !Road->GetEdgePaths().IsValidIndex(CurrentEdge))
	{
		return;
	}
	const FWLRoadEdgePath& Path = Road->GetEdgePaths()[CurrentEdge];
	if (!Path.Spline)
	{
		return;
	}
	const float D = FMath::Clamp(Path.SplineCm(EdgeDistanceCm),
		FMath::Min(Path.StartCm, Path.EndCm), FMath::Max(Path.StartCm, Path.EndCm));
	const FVector Tangent = Path.Spline->GetTangentAtDistanceAlongSpline(D, ESplineCoordinateSpace::World);
	// 75.1: an oncoming rider rides the other way round, so its direction is the reversed tangent — not the
	// tangent turned by 180° about up, which keeps the climb and would let it descend uphill
	// 104.5: a reverse twin runs against its spline. 106.21: SteerState.HeadingDeg is measured from the edge
	// direction (increasing path distance), so a bike facing its own heading starts from that, not from the
	// riding direction; an oncoming rider on a reverse twin rides with the spline (RidesAgainstSpline parity)
	const bool bOwnHeading = FacesOwnHeading();
	const FVector EdgeForward = Path.bReverse ? -Tangent : Tangent;
	const FVector Forward = bOwnHeading ? EdgeForward : (RidesAgainstSpline() ? -Tangent : Tangent);
	GradePercent = Forward.Z / FMath::Max(Forward.Size2D(), 1.f) * 100.f;
	// 86.4: a relay rider that steers itself faces the way its heading says
	if (bOwnHeading)
	{
		// 86.2: the heading may point anywhere, up to back down the road. The bike faces the road direction turned
		// about up, and its slope is the road's along that heading: a bike turned round rides the climb downhill
		const float Cos = FMath::Cos(FMath::DegreesToRadians(SteerState.HeadingDeg));
		GradePercent *= Cos;
		FVector Heading = FVector(Forward.X, Forward.Y, 0.f).GetSafeNormal().RotateAngleAxis(SteerState.HeadingDeg, FVector::UpVector);
		Heading.Z = GradePercent / 100.f;
		const FVector Spot = Path.Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::World)
			+ Path.Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::World) * LaneOffsetM * 100.f
				* (Path.bReverse ? -1.f : 1.f);
		SetActorLocationAndRotation(Spot, Heading.Rotation());
		return;
	}

	const FVector Location = Path.Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::World)
		+ Path.Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::World) * LaneOffsetM * 100.f
			* (Path.bReverse ? -1.f : 1.f);
	// 54.11: a lane change turns the heading out of the road line; the road still gives position and slope.
	// Rotating the tangent about the world up keeps the pitch of the slope. 75.1: an oncoming rider turns the
	// lane yaw round too — the same sideways step is a turn the other way for a bike facing the other way
	const float YawDeg = (RidesAgainstSpline() ? -LaneYawDeg : LaneYawDeg);
	SetActorLocationAndRotation(Location, Forward.RotateAngleAxis(YawDeg, FVector::UpVector).Rotation());
}

// 54.11: the yaw of a lane change. The sideways motion is the lane step of this frame; the target angle is
// followed in 0.15 s and capped per frame, so a slow rider and a late relay packet turn as evenly as a fast
// one. The kerb comes last and is no question of style: near the edge its limit shrinks faster than 180°/s,
// and there the wheel has to stay on the road rather than the turn stay soft.
void AWLBike::UpdateLaneYaw(float DeltaSeconds)
{
	const float Moved = LaneOffsetM - LastLaneOffsetM;
	LastLaneOffsetM = LaneOffsetM;
	const float TargetDeg = WLPhysics::LaneYawDeg(Moved, DeltaSeconds, SpeedMps);
	const float Turned = WLPhysics::LaneYawRateLimit(
		LaneYawDeg, WLPhysics::LaneYawStep(LaneYawDeg, TargetDeg, DeltaSeconds), DeltaSeconds);
	LaneYawDeg = WLPhysics::LaneYawLimitDeg(Turned, LaneOffsetM, MaxLaneOffsetM());
}

// 23.9: tire tracks on soft ground. One instanced component per rider; every segment fades through the
// per-instance custom data of M_Track, so a whole trail stays one draw call.
void AWLBike::TickTracks(float DeltaSeconds, WLPhysics::ESurface Surface)
{
	// Bots far behind the player lay none: never in view, and a crowd of riders would add a component each
	bool bNearPlayer = true;
	if (bBot)
	{
		const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
		bNearPlayer = !Player
			|| FVector::DistSquared2D(Player->GetActorLocation(), GetActorLocation()) <= 120.f * 120.f;
	}
	// Built on the first soft ground: on asphalt there is nothing to draw, so most riders never get one
	if (!TrackTrail && bNearPlayer && WLPhysics::IsSoft(Surface) && !bTrackAssetsMissing)
	{
		UStaticMesh* Band = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"), nullptr,
			LOAD_NoWarn | LOAD_Quiet);
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, WLTracks::MaterialPath, nullptr,
			LOAD_NoWarn | LOAD_Quiet);
		if (!Band || !Material)
		{
			bTrackAssetsMissing = true; // setup_materials not run yet: no tracks, and no lookup every frame
			UE_LOG(LogTemp, Warning, TEXT("WL tracks: plane or %s missing, so there are no tire tracks. Run Scripts/setup_materials.py."), WLTracks::MaterialPath);
			return;
		}
		TrackTrail = NewObject<UInstancedStaticMeshComponent>(this, TEXT("TrackTrail"));
		TrackTrail->SetMobility(EComponentMobility::Movable); // built at runtime, instances keep changing
		TrackTrail->SetupAttachment(RootComponent);
		TrackTrail->SetStaticMesh(Band);
		TrackTrail->SetMaterial(0, Material);
		TrackTrail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		TrackTrail->SetCastShadow(false);
		TrackTrail->NumCustomDataFloats = 1; // opacity from the fade below
		TrackTrail->RegisterComponent();
		TrackTrail->SetVisibility(false);
		TrackAges.Init(WLTracks::LifeSeconds, WLTracks::MaxSegments); // every slot already faded out
		TrackWorld.SetNum(WLTracks::MaxSegments);
		TrackLocal.SetNum(WLTracks::MaxSegments);
		// All slots exist from the start, so laying a segment only reuses one instead of adding instances
		for (int32 i = 0; i < WLTracks::MaxSegments; ++i)
		{
			TrackTrail->AddInstance(FTransform::Identity, false);
		}
	}
	if (!TrackTrail)
	{
		return;
	}
	// Age first; the segment laid this frame starts at full opacity and is faded from the next one
	for (float& Age : TrackAges)
	{
		Age = FMath::Min(Age + DeltaSeconds, WLTracks::LifeSeconds);
	}
	// Standing still, back on asphalt or out of sight: the next soft stretch starts a segment at once
	if (!WLPhysics::IsSoft(Surface) || SpeedMps < 1.f || !bNearPlayer)
	{
		TrackDistanceCm = 0.f;
	}
	else if ((TrackDistanceCm += SpeedMps * DeltaSeconds * 100.f) >= WLTracks::SpacingM * 100.f)
	{
		// One segment spans the whole distance since the last one and ends where the bike just was, so even a
		// long frame leaves no gap between two segments
		const float SpanCm = TrackDistanceCm;
		TrackDistanceCm = 0.f;
		TrackWorld[TrackNext] = FTransform(GetActorRotation(),
			GetActorLocation() + FVector(0.f, 0.f, 4.f) - GetActorForwardVector() * (SpanCm * 0.5f),
			FVector(SpanCm / 100.f, WLTracks::WidthM, 1.f));
		TrackAges[TrackNext] = 0.f;
		TrackNext = (TrackNext + 1) % WLTracks::MaxSegments;
	}
	// The component rides on the bike, because a component standing still away from the rider is culled away;
	// so every world point is written back into the bike frame each frame and stays where it was laid.
	// Dead slots collapse to zero scale instead of lying transparent over the road.
	const FTransform Bike = TrackTrail->GetComponentTransform();
	const FTransform Gone(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector);
	int32 Alive = 0;
	for (int32 i = 0; i < WLTracks::MaxSegments; ++i)
	{
		const bool bLive = TrackAges[i] < WLTracks::LifeSeconds;
		TrackLocal[i] = bLive ? TrackWorld[i].GetRelativeTransform(Bike) : Gone;
		if (bLive)
		{
			++Alive;
			// Custom data marks its instance dirty by itself, so this needs no render state rebuild per frame
			TrackTrail->SetCustomDataValue(i, 0, WLTracks::Fade(TrackAges[i]));
		}
	}
	TrackTrail->SetVisibility(Alive > 0);
	if (Alive > 0)
	{
		TrackTrail->BatchUpdateInstancesTransforms(0, TrackLocal, false, false, false);
	}
}

void AWLBike::StartRoute()
{
	SteerState.HeadingDeg = 0.f; // 86.2: a new route starts along the road
	bTakeBranch = false;
	bReachedRouteEnd = false;
	LeadInIndex = INDEX_NONE;
	ResetSegments();
	if (!Road)
	{
		return;
	}
	RouteEdgeIndex = INDEX_NONE;
	const TArray<int32>& LeadIn = Road->GetLeadIn();
	// 84.1: a start point on the lap needs no feeder — the rider is already where the course begins
	if (!LeadIn.IsEmpty() && RouteStartCm <= 0.f)
	{
		LeadInIndex = 0;
		CurrentEdge = LeadIn[0];
		EdgeDistanceCm = 0.f;
	}
	else
	{
		Road->LocateOnDefaultRoute(RouteStartCm, CurrentEdge, EdgeDistanceCm);
		// 84.1: the placement subtracts edge lengths where GetLapPositionCm adds them, so the two sums differ
		// by a few cm; the start point becomes where the rider really stands, or the first metres wrap the seam
		if (RouteStartCm > 0.f && GetLapPositionCm() > 0.f)
		{
			RouteStartCm = GetLapPositionCm();
		}
		// 104.5: where on the route list the rider starts; on a network the list is what gets followed
		RouteEdgeIndex = Road->GetDefaultRoute().IndexOfByKey(CurrentEdge);
	}
	FollowRoad();
}

// The jersey's colour and its dot pattern; the garage and the bots both come through here.
void AWLBike::WearJerseyItem(const FString& Id)
{
	const FWLGearItem* Item = WLGear::Find(Id);
	const FWLGearItem Fallback = WLGear::Default(EWLGearSlot::Jersey);
	if (!Item || Item->Slot != EWLGearSlot::Jersey)
	{
		Item = &Fallback;
	}
	JerseyId = Item->Id;
	if (RiderJersey)
	{
		RiderJersey->SetVectorParameterValue(TEXT("BaseColorFactor"), Item->Color);
		RiderJersey->SetVectorParameterValue(TEXT("DotColor"), Item->DotColor);
		RiderJersey->SetScalarParameterValue(TEXT("Dots"), Item->Dots);
		RiderJersey->SetScalarParameterValue(TEXT("Spacing"), Item->Spacing);
		RiderJersey->SetScalarParameterValue(TEXT("Radius"), Item->Radius);
	}
	ApplyGlow(); // a new kit colour changes whether the jersey glows in an accent
}

// The bot's own frame and wheels from the catalog, picked by its name so it keeps its bike. Weight and aero
// come from those two parts instead of the player's gear; the model follows the frame (LoadBikeMeshes).
void AWLBike::WearBotBike(const FString& Seed)
{
	const FString& Name = Seed.IsEmpty() ? BotName : Seed;
	BikeFrame = WLGear::BotItem(Name, EWLGearSlot::Frame);
	const FString WheelsId = WLGear::BotItem(Name, EWLGearSlot::Wheels);
	const FWLGearItem* Frame = WLGear::Find(BikeFrame);
	const FWLGearItem* Wheels = WLGear::Find(WheelsId);
	if (Frame && Wheels)
	{
		const UWLProfile& Profile = UWLProfile::Get();
		Rider = WLPhysics::MakeRider(Profile.WeightKg, Profile.HeightCm, Frame->Kg + Wheels->Kg, Frame->Aero * Wheels->Aero);
	}
	ReloadBikeMeshes(); // BeginPlay loaded the player's frame
	if (!bCrowd)
	{
		// 200 measurement riders would bury the lines of the run (21.3)
		UE_LOG(LogTemp, Display, TEXT("WL bot %s rides %s with %s in %s"), *BotName, *BikeFrame, *WheelsId, *JerseyId);
	}
}

WLNet::FState AWLBike::NetState() const
{
	WLNet::FState State;
	State.Edge = uint16(FMath::Max(CurrentEdge, 0));
	// Distance inside the edge, as the plan fixes it: edge and distance belong together, so no absolute value
	State.DistCm = EdgeDistanceCm;
	State.LateralCm = int16(FMath::RoundToInt(LaneOffsetM * 100.f));
	State.SpeedCmS = uint16(FMath::Clamp(SpeedMps * 100.f, 0.f, 65535.f));
	State.Watts = uint16(FMath::Clamp(LastWatts, 0.f, 65535.f));
	// 38.13: only the five network gestures travel; drinking and shaking are local (concept 3.10)
	State.Gesture = uint8(FMath::Clamp(int32(Gesture), 0, WLPose::ActionCount));
	// 48.3: the route this rider follows, so the receiver slides it along that line instead of its own lap
	State.Route = Road ? uint8(FMath::Clamp(Road->GetActiveRoute(), 0, 255)) : 0;
	// 86.4: which way it faces on the road; 0 for an automatic rider (SteerState stays reset there)
	State.HeadingCdeg = int16(FMath::RoundToInt(FMath::UnwindDegrees(SteerState.HeadingDeg) * 100.f));
	return State;
}

void AWLBike::ApplyRemoteProfile(const WLNet::FRiderInfo& In)
{
	BotName = In.Name;
	if (const FWLGearItem* Frame = WLGear::Find(In.Frame); Frame && Frame->Slot == EWLGearSlot::Frame)
	{
		BikeFrame = Frame->Id;
	}
	WearJerseyItem(In.Jersey);
	ReloadBikeMeshes();
	// 38.13: the look the relay handed over — figure, hair and skin, then the gear colours as catalogue
	// indices. Build and posture stay the remote rider's own (38.11); only what the profile owns travels.
	// Clamped here as well: the reader already does it, but the table indices below must hold for any caller.
	const WLGear::FLook Look = WLGear::ClampLook(In.Look);
	RiderGlassesOn = Look.GlassesOn;
	SetRiderLook(Look.Figure, Look.Hairstyle, WLGear::SkinTones()[Look.Skin], WLGear::HairColors()[Look.HairColor]);
	if (const FWLGearItem* Helmet = WLGear::SlotItem(EWLGearSlot::Helmet, Look.Helmet))
	{
		TintMaterial(RiderHelmet, Helmet->Color);
	}
	if (const FWLGearItem* Glasses = WLGear::SlotItem(EWLGearSlot::Glasses, Look.Glasses))
	{
		TintMaterial(RiderGlasses, Glasses->Color);
	}
	if (const FWLGearItem* Shoes = WLGear::SlotItem(EWLGearSlot::Shoes, Look.Shoes))
	{
		TintMaterial(RiderShoes, Shoes->Color);
	}
	ApplyGlow(); // a dark helmet or shoe still glows on the neon ride
	// Only the other rider's weight matters here: it shows in the list and is what W/kg is measured against
	RemoteWeightKg = float(In.WeightKg);
	Rider = WLPhysics::MakeRider(RemoteWeightKg, 178.f, 8.f);
	// 48.4: every rider id takes its own place in the pedal stroke (the golden angle spreads the ids evenly);
	// without it all remote riders turned the crank in lockstep
	CrankAngle = FMath::Fmod(float(In.Id) * 2.39996323f, UE_TWO_PI);
}

// 11.3: the name above every rider but the player, turned to the camera
void AWLBike::TickNameTag()
{
	// Bots and riders from the relay carry a name; the player does not need one in front of his eyes
	const APlayerCameraManager* CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const AWLBike* PlayerBike = Cast<AWLBike>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!bBot || !CameraManager || (PlayerBike && PlayerBike->InPhotoMode()))
	{
		NameTag->SetVisibility(false);
		return;
	}
	const FVector Eye = CameraManager->GetCameraLocation();
	const float LabelM = FVector::Dist(Eye, GetActorLocation()) / 100.f;
	// Same size on screen at every distance. A fixed 40 cm made a rider passing by put a metre-high label in
	// front of the camera (a race start with 20 riders filled the whole picture); 107.1: a third smaller
	const float SizeCm = FMath::Clamp(LabelM * 2.f, 8.f, 50.f);
	const FTransform View(CameraManager->GetCameraRotation(), Eye);
	const FVector Local = View.InverseTransformPosition(NameTag->GetComponentLocation());
	const WLNameTags::FTag Tag = WLNameTags::Make(Local, SizeCm, BotName.Len(), GetUniqueID());
	NameTag->SetVisibility(LabelM < 60.f && WLNameTags::Claim(Tag, GFrameCounter));
	if (!NameTag->IsVisible())
	{
		return;
	}
	NameTag->SetWorldSize(SizeCm);
	if (NameTagShown != BotName)
	{
		NameTagShown = BotName;
		NameTag->SetText(FText::FromString(BotName));
	}
	// UTextRenderComponent draws towards its +X, so the label turns its front to the camera, yaw only
	NameTag->SetWorldRotation(FRotator(0.f, (Eye - NameTag->GetComponentLocation()).Rotation().Yaw, 0.f));
}

// 11.4: Enter opens the chat line, Enter sends it, Esc throws it away; U reports the newest line of
// someone else. Only the player types, so this runs in the player's own tick.
bool AWLBike::TickChat(APlayerController* PC)
{
	UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr;
	if (!UWLProfile::Get().bChat)
	{
		return false; // chat off: no line to write and none to report
	}
	if (!DevChat.IsEmpty() && GetWorld()->GetTimeSeconds() > 3.f)
	{
		if (Net)
		{
			Net->SendChat(DevChat);
		}
		DevChat.Reset();
	}
	if (bDevReport && GetWorld()->GetTimeSeconds() > 8.f) // -wlreport: one report once there are lines
	{
		if (Net)
		{
			Net->ReportChat();
		}
		bDevReport = false;
	}
	if (!bChatTyping)
	{
		if (Net && PC->WasInputKeyJustPressed(EKeys::U))
		{
			Net->ReportChat();
		}
		bChatTyping = PC->WasInputKeyJustPressed(EKeys::Enter);
		return bChatTyping;
	}
	if (PC->WasInputKeyJustPressed(EKeys::Enter))
	{
		if (Net)
		{
			Net->SendChat(ChatDraft);
		}
		ChatDraft.Reset();
		bChatTyping = false;
	}
	else if (PC->WasInputKeyJustPressed(EKeys::Escape))
	{
		ChatDraft.Reset();
		bChatTyping = false;
	}
	else
	{
		for (const TPair<FKey, TCHAR>& Key : WLSettings::TypedKeys())
		{
			if (ChatDraft.Len() < 140 && PC->WasInputKeyJustPressed(Key.Key))
			{
				ChatDraft.AppendChar(Key.Value);
			}
		}
		if (PC->WasInputKeyJustPressed(EKeys::BackSpace))
		{
			ChatDraft.LeftChopInline(1);
		}
	}
	return true; // the frame that closes the line still counts as typing
}

// 38.8: the stop (Docs/konzept-fahrer.md, stop sequence). A rider without speed and without power stops
// pedalling and puts a foot down: the crank rolls its 6 o'clock to the stand leg, the pelvis leaves the
// saddle, that foot lands beside the bottom bracket, and the crank turns a sixth forward so the clipped
// pedal waits at 2 o'clock. Power undoes the same way, so stopping and starting glide
void AWLBike::TickStop(float DeltaSeconds)
{
	if (!bStandSeeded)
	{
		// the stand leg comes from the rider's seed like the grip habit; the research saw 53 % left, 47 % right
		FRandomStream Rng{ int32(GetUniqueID()) };
		StandSide = Rng.FRand() < 0.53f ? 0 : 1;
		bStandSeeded = true;
	}
	// 82.3: only on a road — the start map has none, and a bike that is never ridden would put a foot down and lean there
	// all through the menu. A momentary zero does not throw the rider off the bike: the stop takes over a second
	WLPose::FStopClock::FRide Ride;
	Ride.SpeedMps = SpeedMps;
	Ride.LeanDeg = LeanAngle;
	Ride.GradePercent = GradePercent;
	Ride.bNoPush = !bGaragePose && GetRoad() && LastWatts <= 0.f && LastCadence <= 0.f;
	Ride.bBrakeKey = bBrakeKey;
	Ride.bForBend = bBendBrake;
	Ride.bRemote = bRemote;
	Ride.bPinned = DevCrankRad >= 0.f;
	StopClock.Tick(DeltaSeconds, Ride, StandSide, CrankAngle);
	StopClock.Stop = DevStop >= 0.f ? FMath::Min(DevStop, 1.f) : StopClock.Stop;
	StopClock.Brake = DevBrake >= 0.f ? FMath::Min(DevBrake, 1.f) : StopClock.Brake;
	// 129.2: a rider who coasts brings the pedals level, in a bend the inner one up, so it clears the road
	const bool bRest = LastCadence <= 0.f || Gesture == EWLGesture::Victory;
	if (!StopClock.bStopped && !StopClock.bAhead && bRest && DevCrankRad < 0.f)
	{
		bCoastBend = FMath::Abs(LeanAngle) > (bCoastBend ? 4.f : 7.f);
		const float Delta = FMath::FindDeltaAngleRadians(CrankAngle, WLPose::CoastCrankAngle(CrankAngle, LeanAngle, bCoastBend));
		CrankAngle += FMath::Clamp(3.f * Delta, -2.5f, 2.5f) * DeltaSeconds;
	}
}

// 129.2: what a rider does while nothing happens: breathes, shifts the weight while coasting, looks into the bend,
// keeps the head level in a lean and glances around now and then
void AWLBike::TickLife(float DeltaSeconds)
{
	if (!LookClock.bSeeded)
	{
		LookClock.Seed(int32(GetUniqueID()));
		LifeTime = LookClock.Rng.FRandRange(0.f, 100.f);
		BreathPhase = LookClock.Rng.FRandRange(0.f, UE_TWO_PI); // a field does not breathe in step
	}
	LifeTime += DeltaSeconds;
	// 14 breaths a minute at rest, 42 at 1.2 times threshold
	BreathPhase = FMath::Fmod(BreathPhase + UE_TWO_PI * FMath::Lerp(14.f, 42.f, EffortAlpha / 1.2f) / 60.f * DeltaSeconds, UE_TWO_PI);
	CoastAlpha = FMath::FInterpTo(CoastAlpha, LastCadence <= 0.f && SpeedMps > 1.f && Gesture == EWLGesture::None ? 1.f : 0.f, DeltaSeconds, 1.5f);
	const bool bBusy = Gesture != EWLGesture::None || Activity != WLPose::EActivity::None;
	const float Glance = LookClock.Tick(DeltaSeconds, !bBusy && !bSupertuck && StandAlpha < 0.5f && EffortAlpha < 1.1f && FMath::Abs(LeanAngle) < 4.f);
	const bool bAero = WLBikeContacts::Grips[WLPose::PoseGrip(*Fit, Grip.Pose)].Pose == WLBikeContacts::EGripPose::Aero;
	const float Yaw = bBusy ? 0.f : FMath::Clamp(LeanAngle * 1.6f, -22.f, 22.f) + (bAero ? 0.4f : 1.f) * Glance;
	HeadYaw = FMath::FInterpTo(HeadYaw, FMath::DegreesToRadians(Yaw), DeltaSeconds, 5.f);
	// The eyes stay level in a bend; not with a bottle at the lips
	HeadRoll = FMath::FInterpTo(HeadRoll, bBusy ? 0.f : FMath::DegreesToRadians(0.7f * LeanAngle), DeltaSeconds, 5.f);
}

// 38.2: the posture state of every rider, own, bot or from the relay: tuck, standing, effort, turn lean,
// pedal rock and the gesture timer. FtpW sets the thresholds; a relay rider sends no FTP.
void AWLBike::TickPosture(float DeltaSeconds, float FtpW, WLPhysics::ESurface Surface)
{
	// 38.8: the stop, before the lean is written
	TickStop(DeltaSeconds);
	// 38.6: the hand position, its rules and the rider's habit
	TickGrip(DeltaSeconds, FtpW);
	// Supertuck downhill from 60 km/h, upright again only below 58 km/h (hysteresis against flicker). Only a
	// road bike tucks; the time trial bike has the extensions and the city bikes sit upright
	// 129.2: nobody tucks or stands up with a bottle in the hand, and who wants to drink on a climb sits down for it
	const bool bDrinks = Activity != WLPose::EActivity::None || (WantedActivity != WLPose::EActivity::None && LastWatts < 1.6f * FtpW);
	SetSupertuck(!bDrinks && GetGripKind() == WLBikeContacts::EGripPose::Hood
		&& SpeedMps * 3.6f >= (bSupertuck ? 58.f : 60.f) && GradePercent < -1.f);
	TuckAlpha = FMath::FInterpTo(TuckAlpha, bSupertuck ? 1.f : 0.f, DeltaSeconds, 3.f);
	// Standing: on climbs from 7 % at 90 % FTP, in sprints from 160 % FTP; hysteresis as with the tuck
	const float Hold = bStanding ? 0.85f : 1.f;
	bStanding = !bSupertuck && !bDrinks && ((GradePercent >= 7.f * Hold && LastWatts >= 0.9f * FtpW * Hold) || LastWatts >= 1.6f * FtpW * Hold);
	// 128.1: up only once the hands are on the base bar (TickGrip); from the aero bars the arms do not reach
	const bool bHandsReady = GetGripKind() != WLBikeContacts::EGripPose::AeroEnd || (Grip.Pose == 0 && Grip.Blend >= 1.f);
	// 129.5: coasting for long, straight on and with nothing else to do, out of the saddle for a moment
	const bool bStretch = StretchClock.Tick(DeltaSeconds, LastCadence <= 0.f && LastWatts <= 0.f && SpeedMps > 5.f && !bSupertuck && !bDrinks
		&& Gesture == EWLGesture::None && StopClock.Brake < 0.1f && !StopClock.bAhead && FMath::Abs(LeanAngle) < 4.f && (!bRacer || bRaceDone), LookClock.Rng);
	StandAlpha = FMath::FInterpConstantTo(StandAlpha, (bStanding || bStretch) && bHandsReady ? 1.f : 0.f, DeltaSeconds, 2.5f);
	EffortAlpha = FMath::FInterpTo(EffortAlpha, FMath::Clamp(LastWatts / FMath::Max(FtpW, 1.f), 0.f, 1.2f), DeltaSeconds, 1.5f);
	// Lean angle: tan(lean) = v²κ/g; negative = left turn, the handlebar turns with it. 23.4: low grip keeps
	// the bike flatter in the same corner (ice 3.5° instead of 14°), so the ice stretch visibly asks to slow down
	const float MaxLean = 14.f * WLPhysics::Grip(Surface);
	// 75.1: the curvature is measured along the road, an oncoming rider takes the same corner the other way
	// round, so its lean is the other one too — otherwise it would lean out of every hairpin
	// 86.2: a self-steered bike leans into its own path, not the road's
	// 86.4: a relay rider riding back down the road takes its corners the other way round, like an oncoming one
	const float Kappa = UsesSelfSteer() ? SteerState.Curvature1pm
		: RidesAgainstSpline() ? -SignedCurvature() : SignedCurvature();
	const float LeanTarget = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan(SpeedMps * SpeedMps * Kappa / 9.81f)), -MaxLean, MaxLean);
	LeanAngle = FMath::FInterpTo(LeanAngle, LeanTarget, DeltaSeconds, 3.f);
	SteerAngle = DevSteerDeg != 0.f && !bBot ? DevSteerDeg : FMath::FInterpTo(SteerAngle, LeanAngle * 0.55f, DeltaSeconds, 6.f);
	// 23.10: on top of the turn lean, the bike rocks with each pedal stroke. Only the amplitude is smoothed,
	// so the rocking keeps the phase of the crank and fades out on its own when the rider stops pedalling
	PedalLeanAmp = FMath::FInterpTo(PedalLeanAmp,
		WLPhysics::PedalLeanAmplitudeDeg(LastCadence, EffortAlpha, StandAlpha), DeltaSeconds, 4.f);
	// 38.8: standing at the light, the bike leans 6-8 degrees towards the foot that is down (the research
	// says 5-10); the wheels stay on the road and the rider goes with the frame
	const float StopLean = WLPhysics::StopLeanDeg(WLPose::StopLeanPhase(StopClock.Stop), StandSide);
	LeanPivot->SetRelativeRotation(FRotator(0.f, 0.f, LeanAngle + WLPhysics::PedalLeanDeg(CrankAngle, PedalLeanAmp) + StopLean));
	SteerPivot->SetRelativeRotation(FRotator(0.f, SteerAngle, 0.f));
	// -wlgesture keeps the own rider's gesture running (a relay rider counts as a bot)
	if (Gesture != EWLGesture::None && !GestureClock.Tick(DeltaSeconds, DevGesture > 0 && !bBot))
	{
		Gesture = EWLGesture::None;
		GestureShown.Reset(); // here too: off screen no pose runs that would, and the next one faded over from this
		GestureFrom.Reset();
	}
	GestureCross = FMath::Min(1.f, GestureCross + DeltaSeconds / WLPose::FGestureClock::CrossSeconds);
	// 38.10: the drink and the shake, last, because they read the tuck, the stop and the standing of this frame
	TickActivity(DeltaSeconds, FtpW);
	TickLife(DeltaSeconds);
}

// 11.2: pose from the relay. The road still gives the position and the slope; only the driving force is missing.
void AWLBike::TickRemote(float DeltaSeconds)
{
	if (!bHasRemoteState || !Road || !Road->GetEdgePaths().IsValidIndex(RemoteState.Edge))
	{
		return;
	}
	CurrentEdge = RemoteState.Edge;
	EdgeDistanceCm = FMath::Max(RemoteState.DistCm, 0.f);
	LaneOffsetM = RemoteState.LateralCm / 100.f;
	SpeedMps = RemoteState.SpeedCmS / 100.f;
	LastWatts = float(RemoteState.Watts);
	PowerAverage.Add(DeltaSeconds, LastWatts); // what the nearby list shows as W/kg for that rider
	// 48.4: the crank and the wheel turn with the clock the places are sampled on (GetRemoteRiders): the wall
	// clock, or the game clock in a fixed-step session (54.5, WLNet::NetClock). DeltaSeconds is the game's
	// clock; frame smoothing and a throttled frame let it fall behind the wall clock, and the legs then turned
	// slower than the bike rolled. A stall longer than the extrapolation counts only as the extrapolation,
	// so the wheel does not spin on for a pause.
	const double ClockNow = WLNet::NetClock();
	float RealDelta = DeltaSeconds;
	if (bHasRemoteTick)
	{
		RealDelta = float(FMath::Clamp(ClockNow - RemoteTickAt, 0.0, WLNet::FInterpBuffer::MaxExtrapolation));
	}
	if (!bHasRemoteTick)
	{
		LastLaneOffsetM = LaneOffsetM; // 54.11: the first packet places the rider, it does not swing him over
		LaneYawDeg = 0.f; // 54.11: a placed rider stands straight
		SteerState = WLPhysics::FSteerState(); // 86.2: and a self-steered one along the road
	}
	RemoteTickAt = ClockNow;
	bHasRemoteTick = true;
	// 54.11: the relay sends the lane in centimetres, so the sideways motion comes from the difference to
	// the last packet; the 0.15 s follow in UpdateLaneYaw keeps the rounding from shaking the bike
	UpdateLaneYaw(RealDelta);
	// 86.4: a self-steered sender says where it faces; FollowRoad then turns the rider that way (also round)
	// When the sender stops steering itself (heading back to 0), the yaw goes back to the road at once instead of
	// running down the lane change's rate limit
	const bool bFaced = FacesOwnHeading();
	SteerState.HeadingDeg = RemoteState.HeadingCdeg / 100.f;
	if (FacesOwnHeading() || bFaced)
	{
		LaneYawDeg = SteerState.HeadingDeg; // RoadForward takes the yaw off again, as for the own self-steered bike
	}
	// 38.9: a byte the protocol does not know is no gesture; clamping it would show the pointing hand
	const uint8 GestureByte = RemoteState.Gesture;
	EWLGesture Shown = GestureByte > WLPose::ActionCount ? EWLGesture::None : EWLGesture(GestureByte);
	// 129.2: a gesture that comes while this rider drinks (locally, the sender knows nothing of it) follows the drink
	const bool bSent = Shown != EWLGesture::None;
	if (bSent)
	{
		MissedGesture = Activity != WLPose::EActivity::None ? Shown : EWLGesture::None;
		MissedLeft = 2.2f;
	}
	else if (MissedGesture != EWLGesture::None && Activity == WLPose::EActivity::None)
	{
		Shown = MissedGesture;
		MissedLeft -= DeltaSeconds;
		if (MissedLeft <= 0.f)
		{
			MissedGesture = EWLGesture::None;
		}
	}
	// 38.2: the relay holds the gesture while the sender shows it; then it fades out like a local one
	// (before, the timer never ran here and the arm never left the bar)
	GestureClock.Follow(Shown != EWLGesture::None);
	if (Shown != EWLGesture::None && Shown != Gesture)
	{
		StartGesture(Shown);
		// 11.4: the cheer arrives as the gesture itself; the note names who gave it, at most every
		// five seconds — a rider toggling the gesture must not stack notes
		APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0);
		const double Now = GetWorld()->GetTimeSeconds();
		if (bSent && Shown == EWLGesture::ThumbUp && Player && UWLProfile::Get().bChat && Now - LastCheerNote >= 5.0)
		{
			LastCheerNote = Now;
			if (AWLHud* PlayerHud = Cast<AWLHud>(Player->GetHUD()))
			{
				PlayerHud->Message(WLSettings::Format(TEXT("{0} feuert dich an!"), { BotName }));
			}
		}
	}
	WheelAngle = FMath::Fmod(WheelAngle + FMath::RadiansToDegrees(SpeedMps * RealDelta * 100.f / WheelRadiusCm), 360.f);
	for (USceneComponent* Wheel : WheelPivots)
	{
		Wheel->SetRelativeRotation(FRotator(-WheelAngle, 0.f, 0.f));
	}
	// The protocol carries no cadence, so the cranks turn by the same rule as a bot's: DefaultCadenceRpm
	// while the rider pushes. Standing legs on a rider that clearly rides looked broken; 80 rpm keeps the
	// legs in step with a normal ride instead of racing ahead.
	LastCadence = WLPhysics::CadenceRpm(0.f, LastWatts);
	// 38.9: the winner pose stops the legs here too; the relay keeps sending power, so only the crank waits
	if (Gesture != EWLGesture::Victory && LastCadence > 0.f)
	{
		CrankAngle = FMath::Fmod(CrankAngle - FMath::Lerp(1.f, 0.4f, StopClock.Stop) * LastCadence / 60.f * UE_TWO_PI * RealDelta, UE_TWO_PI);
	}
	FollowRoad();
	// 38.2: same posture rules as for bots, with thresholds in W/kg: the relay sends no FTP
	const WLPhysics::ESurface Surface = Road->SurfaceAt(CurrentEdge, EdgeDistanceCm, MapName);
	TickPosture(DeltaSeconds, RemoteFtpWkg * RemoteWeightKg, Surface);
	UpdatePose();
	TickLamps(DeltaSeconds); // 126.4
}

void AWLBike::PlaceBotAt(float StartCm, bool bOnLap)
{
	if (!Road)
	{
		return;
	}
	LeadInIndex = INDEX_NONE;
	RouteEdgeIndex = INDEX_NONE;
	if (bOnLap)
	{
		Road->LocateOnLap(StartCm, CurrentEdge, EdgeDistanceCm);
	}
	else
	{
		Road->LocateOnDefaultRoute(StartCm, CurrentEdge, EdgeDistanceCm);
	}
	RouteEdgeIndex = Road->GetDefaultRoute().IndexOfByKey(CurrentEdge); // 104.5: bots follow the list too
	HomeLaneM = LaneOffsetM; // without avoidance the lane stays this one
	ResetSegments();
	FollowRoad();
}

// Pacer group (8.2): leads at fixed W/kg; start offset by 60 m per group so all are in sight at the beginning
void AWLBike::MakePacer(int32 GroupIndex, float Wkg)
{
	bPacer = true;
	BotWkg = Wkg;
	BotWatts = UWLProfile::Get().WeightKg * Wkg;
	BotName = FString::Printf(TEXT("Pacer %s W/kg"), *WLSettings::Num(Wkg, 1));
	// 20.3: catalog jerseys in a fixed order, so two pacer groups never ride in the same kit
	static const TCHAR* const GroupKits[] = { TEXT("kit_blau"), TEXT("kit_rot"), TEXT("kit_weiss") };
	WearJerseyItem(GroupKits[GroupIndex % UE_ARRAY_COUNT(GroupKits)]);
	WearBotBike();
	const float MaxLane = MaxLaneOffsetM();
	// 2.0 m: the two group riders end up at 1.5 and 2.5 m, so 1 m apart and both on the road
	LaneOffsetM = FMath::Min(2.f, MaxLane);
	LaneTargetM = LaneOffsetM;
	LastLaneOffsetM = LaneOffsetM; // 54.11: placed, not swung over
	LaneYawDeg = 0.f; // 54.11: a placed rider stands straight (a reused actor keeps the old yaw)
	SteerState = WLPhysics::FSteerState(); // 86.2: and a self-steered one along the road
	SpeedMps = 8.f;
	BotStartCm = (60.f + 60.f * GroupIndex) * 100.f;
	PlaceBotAt(BotStartCm);
	ApplyBotLook(BotName);
}

// Group rider: same W/kg as the pacer, holds the gap via PaceFactor; jersey of the group
void AWLBike::JoinPacer(AWLBike* Leader, int32 Slot)
{
	if (!Leader)
	{
		return;
	}
	Pacer = Leader;
	BotWkg = Leader->GetBotWkg();
	BotWatts = UWLProfile::Get().WeightKg * BotWkg;
	BotName = FString::Printf(TEXT("Gruppe %s W/kg"), *WLSettings::Num(BotWkg, 1));
	// The two riders behind a pacer share the group name, so the slot goes into their seed for bike and look
	const FString Seed = FString::Printf(TEXT("%s %d"), *BotName, Slot);
	WearJerseyItem(Leader->JerseyId);
	WearBotBike(Seed);
	// Slightly offset behind the pacer so the group rides side by side instead of in a line; the offset
	// stays below the 0.75 m from which DraftFactor gives no more draft
	const float MaxLane = MaxLaneOffsetM();
	LaneOffsetM = FMath::Clamp(Leader->LaneOffsetM + (Slot % 2 == 0 ? -0.5f : 0.5f), -MaxLane, MaxLane);
	LaneTargetM = LaneOffsetM;
	LastLaneOffsetM = LaneOffsetM; // 54.11: placed, not swung over
	LaneYawDeg = 0.f; // 54.11: a placed rider stands straight (a reused actor keeps the old yaw)
	SteerState = WLPhysics::FSteerState(); // 86.2: and a self-steered one along the road
	SpeedMps = 8.f;
	TargetGapM = 5.f + 3.f * Slot;
	PlaceBotAt(Leader->BotStartCm - TargetGapM * 100.f);
	ApplyBotLook(Seed);
}

// Group ride (8.5): leader in yellow at the start line; he waits for the player (Tick: 50 % power
// while the player is more than 40 m behind, and full again once within 15 m)
void AWLBike::MakeGroupLeader(float Wkg)
{
	bGroupLeader = true;
	BotWkg = Wkg;
	BotWatts = UWLProfile::Get().WeightKg * BotWkg;
	BotName = WLSettings::T(TEXT("Gruppenleiter"));
	WearJerseyItem(TEXT("kit_gelb")); // 8.5: the leader stays in yellow, riders copy it (JoinGroupRide)
	WearBotBike();
	LineUp(0.f);
	ApplyBotLook(BotName);
}

// Group rider: same W/kg as the leader, side by side at the line; the wide clamp pulls them back
void AWLBike::JoinGroupRide(AWLBike* Leader, int32 Slot)
{
	if (!Leader)
	{
		return;
	}
	Pacer = Leader;
	bGroupRider = true;
	BotWkg = Leader->GetBotWkg();
	BotWatts = UWLProfile::Get().WeightKg * BotWkg;
	BotName = WLSettings::Format(TEXT("Mitfahrer {0}"), { WLSettings::Num(Slot + 1) });
	WearJerseyItem(Leader->JerseyId);
	WearBotBike();
	TargetGapM = 4.f + 3.f * Slot;
	static const float Lanes[] = { 1.25f, -1.25f, 2.5f };
	LineUp(Lanes[Slot % UE_ARRAY_COUNT(Lanes)]);
	ApplyBotLook(BotName);
}

// 21.3: a plain rider for the many-riders measurement (-wlriders): own spot on the lap, own power,
// no role; the jersey comes from the catalog like any other bot's
void AWLBike::MakeCrowdRider(int32 Index, float Wkg, float StartCm, float LaneM)
{
	bCrowd = true;
	BotWkg = Wkg;
	BotWatts = UWLProfile::Get().WeightKg * Wkg;
	BotName = WLSettings::Format(TEXT("Fahrer {0}"), { WLSettings::Num(Index + 1) });
	WearJerseyItem(WLGear::BotItem(BotName, EWLGearSlot::Jersey));
	WearBotBike();
	const float MaxLane = MaxLaneOffsetM();
	LaneOffsetM = FMath::Clamp(LaneM, -MaxLane, MaxLane);
	LaneTargetM = LaneOffsetM;
	LastLaneOffsetM = LaneOffsetM; // 54.11: placed, not swung over
	LaneYawDeg = 0.f; // 54.11: a placed rider stands straight (a reused actor keeps the old yaw)
	SteerState = WLPhysics::FSteerState(); // 86.2: and a self-steered one along the road
	HomeLaneM = LaneOffsetM;
	PlaceBotAt(StartCm);
	SpeedMps = 8.f;
	ApplyBotLook(BotName);
}

// 75.1: oncoming rider: a plain rider like the crowd ones, but on the other lane and riding the lap the
// other way round, so it meets the player head on on the descents and in the villages
void AWLBike::MakeOncoming(int32 Index, float Wkg, float StartLapCm)
{
	bCrowd = true; // the spawn logs one line for all of them instead of one per rider
	bOncoming = true;
	BotWkg = Wkg;
	BotWatts = UWLProfile::Get().WeightKg * Wkg;
	BotName = WLSettings::Format(TEXT("Gegenverkehr {0}"), { WLSettings::Num(Index + 1) });
	WearJerseyItem(WLGear::BotItem(BotName, EWLGearSlot::Jersey));
	WearBotBike();
	// The other edge of the road: the player keeps +2 m to its right, so an oncoming rider keeps -2 m,
	// which is its own right side — the side a rider keeps on a mountain road
	LaneOffsetM = -FMath::Min(2.f, MaxLaneOffsetM());
	LaneTargetM = LaneOffsetM;
	LastLaneOffsetM = LaneOffsetM; // 54.11: placed, not swung over
	LaneYawDeg = 0.f; // 54.11: a placed rider stands straight (a reused actor keeps the old yaw)
	SteerState = WLPhysics::FSteerState(); // 86.2: and a self-steered one along the road
	OncomingLapCm = StartLapCm;
	PlaceBotAt(StartLapCm, true);
	SpeedMps = 8.f;
	ApplyBotLook(BotName);
}

// Race (8.4): starting spot side by side at the line, own W/kg and jersey; a big field (22.1) starts in rows
void AWLBike::MakeRacer(int32 Index, float Wkg, float LaneM, float BackM)
{
	bRacer = true;
	RaceBackM = BackM;
	RaceIndex = Index;
	BotWkg = Wkg;
	BotWatts = UWLProfile::Get().WeightKg * Wkg;
	BotName = WLSettings::Format(TEXT("Rennfahrer {0}"), { WLSettings::Num(Index + 1) });
	WearJerseyItem(WLGear::BotItem(BotName, EWLGearSlot::Jersey));
	WearBotBike();
	LineUp(LaneM, BackM);
	ApplyBotLook(BotName);
	// 54.13: -wlracelanes=<s> for the demo video — every s seconds a racer swings its lane, so the race
	// clip shows the steering of 54.11. Staggered per racer; a field turning at one moment would read as
	// one block. The game itself does not use it.
	float LaneEvery = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("wlracelanes="), LaneEvery) && LaneEvery > 0.f)
	{
		RaceLaneEveryS = LaneEvery;
		NextRaceLaneAt = GetWorld()->GetTimeSeconds() + RaceLaneEveryS * (0.1f + 0.15f * (RaceIndex % 6));
		if (RaceIndex == 0)
		{
			UE_LOG(LogTemp, Display, TEXT("WL Dev: race lanes swing every %.1f s"), RaceLaneEveryS);
		}
	}
}

// Starting grid: at the beginning of the lap (not the lead-in), lane clamped, without pedaling;
// BackM places a racer that far behind the line (second and later rows of a full field)
void AWLBike::LineUp(float LaneM, float BackM)
{
	SpeedMps = 0.f;
	if (Road)
	{
		LeadInIndex = INDEX_NONE;
		RouteEdgeIndex = INDEX_NONE;
		// The end of the lap lies right behind the start line
		const float LapCm = BackM > 0.f ? FMath::Max(Road->GetLapLengthCm() - BackM * 100.f, 0.f) : 0.f;
		Road->LocateOnLap(LapCm, CurrentEdge, EdgeDistanceCm);
		RouteEdgeIndex = Road->GetDefaultRoute().IndexOfByKey(CurrentEdge); // 104.5
		ResetSegments();
	}
	const float MaxLane = MaxLaneOffsetM();
	LaneOffsetM = FMath::Clamp(LaneM, -MaxLane, MaxLane);
	LaneTargetM = LaneOffsetM;
	LastLaneOffsetM = LaneOffsetM; // 54.11: placed, not swung over
	LaneYawDeg = 0.f; // 54.11: a placed rider stands straight (a reused actor keeps the old yaw)
	SteerState = WLPhysics::FSteerState(); // 86.2: and a self-steered one along the road
	HomeLaneM = LaneOffsetM;
	FollowRoad();
}

void AWLBike::StartRaceProgress()
{
	bRacer = true;
	// A back row starts RaceBackM before the gate, so it has to ride that much further to the line
	RaceStartM = CourseM + RaceBackM;
	bRaceDone = false;
	// first attack after 5–13 s, then every 20–35 s
	NextAttackAt = GetWorld()->GetTimeSeconds() + 5.f + 4.f * (RaceIndex % 3);
}

float AWLBike::GetRaceRemainingM() const
{
	return FMath::Max(FWLRace::Get().LengthM - GetRaceProgressM(), 0.f);
}

const TArray<TWeakObjectPtr<AWLBike>>& AWLBike::AllBikes()
{
	return Bikes;
}

void AWLBike::FinishRace(float Now)
{
	bRaceDone = true;
	FWLRace& Race = FWLRace::Get();
	if (Race.bRelay)
	{
		// 11.5: the relay counts the line. A place this client makes up would be a second result list.
		if (!bBot)
		{
			Message(WLSettings::T(TEXT("Ziel erreicht – die Zeit kommt vom Server.")), 10.f);
		}
		return;
	}
	const float TimeS = Now - Race.GoAt;
	const int32 Place = Race.Finish(bBot ? BotName : FString(WLSettings::T(TEXT("Du"))), TimeS, !bBot);
	// 38.9: the winner raises both arms (concept 3.10). The pose runs under four seconds, so it is over
	// when the results list opens; a pose already started before the line continues. Online the relay
	// names the place later, so AWLHud::TickOnlineRace starts the victory there (Info.Place == 1)
	// A leader who already raised the arms before the line keeps them: restarting the clock here would skip its
	// fade-in (Start(true) sets Time = FadeTime) and snap the arms from the fading pose to full height. A
	// gesture the rider started at the line is left alone for the same reason: it plays out its three
	// seconds instead of snapping into the victory
	if (Place == 1 && bVictoryArmed && Gesture == EWLGesture::None)
	{
		StartGesture(EWLGesture::Victory);
		bVictoryArmed = Gesture != EWLGesture::Victory;
	}
	if (!bBot)
	{
		// The player ends the race; the HUD opens the results list a few seconds later
		Race.State = FWLRace::EState::Finished;
		Message(WLSettings::Format(TEXT("Ziel: Platz {0} von {1} · {2}"), { WLSettings::Num(Place), WLSettings::Num(Race.Racers),
			FString::Printf(TEXT("%d:%02d"), FMath::FloorToInt32(TimeS) / 60, FMath::FloorToInt32(TimeS) % 60) }), 10.f);
	}
}

bool AWLBike::IsRaceLeader() const
{
	const float Mine = GetRaceProgressM();
	if (!FMath::IsFinite(Mine))
	{
		return false; // a broken progress must not crown a winner
	}
	for (const TWeakObjectPtr<AWLBike>& Other : Bikes)
	{
		const AWLBike* Bike = Other.Get();
		// A rider already at the line is ahead and blocks; leaving finishers out would crown a second
		// rider still short of the line behind the winner
		if (Bike && Bike != this && Bike->bRacer && Bike->GetRaceProgressM() > Mine)
		{
			return false;
		}
	}
	return true;
}

// Avoidance (8.3): a bike ahead in the own lane is passed with a 1.6 m offset, then the bot returns
// to its own lane. The own pacer and the group riders don't count, otherwise the
// group would break apart. If the avoidance lane is occupied or no side is free, the bot brakes behind
// the obstacle (BotSpeedCapMps/BotTravelCapM) instead of riding through.
void AWLBike::TickAvoidance(float DeltaSeconds)
{
	const FVector Own = GetActorLocation();
	// 54.11: measured in the road's frame, so a lane change does not tilt the gaps to the others
	const FVector Forward = RoadForward();
	const FVector Right = RoadRight();
	const float MaxLane = MaxLaneOffsetM();
	const auto Rel = [&Own, &Forward, &Right](const AWLBike* Other, float& OutAheadM, float& OutSideM)
	{
		const FVector Delta = Other->GetActorLocation() - Own;
		OutAheadM = FVector::DotProduct(Delta, Forward) / 100.f;
		OutSideM = FVector::DotProduct(Delta, Right) / 100.f;
		return FMath::IsFinite(OutAheadM) && FMath::IsFinite(OutSideM);
	};
	// Is someone already ahead in this lane (down to 1 m behind and counting the own group as a
	// buffer)? Then don't avoid into it
	const auto Occupied = [this, &Rel](float LaneM)
	{
		for (const TWeakObjectPtr<AWLBike>& Other : Bikes)
		{
			if (!Other.IsValid() || Other.Get() == this || Other->GetWorld() != GetWorld())
			{
				continue;
			}
			float AheadM = 0.f, SideM = 0.f;
			if (Rel(Other.Get(), AheadM, SideM) && AheadM > -1.f && AheadM < 8.f
				&& FMath::Abs(WLPhysics::LaneGap(SideM, LaneOffsetM, LaneM)) < 1.f)
			{
				return true;
			}
		}
		return false;
	};

	AWLBike* Nearest = nullptr;
	float NearestAheadM = 0.f;
	float NearestSideM = 0.f;
	bool bNearestHeld = false;
	BotSpeedCapMps = TNumericLimits<float>::Max();
	BotTravelCapM = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<AWLBike>& Other : Bikes)
	{
		if (!Other.IsValid() || Other.Get() == this || Other->GetWorld() != GetWorld())
		{
			continue;
		}
		float AheadM = 0.f, SideM = 0.f;
		if (!Rel(Other.Get(), AheadM, SideM))
		{
			continue;
		}
		// Keep the gap: whoever rides ahead in the own lane slows us down before we touch them —
		// including the own pacer and the group riders, which PaceFactor alone brakes only late.
		// SideM is relative to us, so 0 in the own lane. 2.5 m center to center: 1.7 m rider + air.
		// Racers keep only a short gap (22.1): the field closes right up instead of queueing for metres,
		// which left the attacks without effect. 1.8 m center to center: the bikes are 1.67 m long, so the
		// wheels stay clear. The player is a racer too but stays a full obstacle.
		if (AheadM > 0.f && AheadM < 6.f && FMath::Abs(SideM) < 0.9f)
		{
			const bool bRacerAhead = IsRacer() && Other->IsBot() && Other->IsRacer();
			BotTravelCapM = FMath::Min(BotTravelCapM, FMath::Max(AheadM - (bRacerAhead ? 1.8f : 2.5f), 0.f));
			if (!bRacerAhead && AheadM < 4.f)
			{
				BotSpeedCapMps = FMath::Min(BotSpeedCapMps, FMath::Max(Other->SpeedMps, SpeedMps - 5.f * DeltaSeconds));
			}
		}
		if (Other.Get() == Pacer.Get())
		{
			continue; // the own pacer is not an obstacle to avoid
		}
		if (Pacer.IsValid() && Other->Pacer.Get() == Pacer.Get())
		{
			continue; // group rider of the own group
		}
		if (AheadM < -2.5f || AheadM > 6.f)
		{
			continue; // only 2.5 m behind us is the way clear again
		}
		const bool bHeld = Other.Get() == AvoidTarget.Get();
		if (!bHeld && AheadM < 0.f)
		{
			continue; // one just passed does not trigger a new avoidance
		}
		// Only a new obstacle in the own lane triggers; one already being passed is held until it is
		// passed, otherwise the bot steers back mid-overtake. 3 m because the own offset drags the
		// obstacle sideways along (1.2 m trigger gate + 1.6 m offset)
		const float GateM = bHeld ? 3.f : 1.2f;
		if (FMath::Abs(SideM) > GateM)
		{
			continue;
		}
		if (bHeld)
		{
			if (!bNearestHeld)
			{
				Nearest = Other.Get();
				NearestAheadM = AheadM;
				NearestSideM = SideM;
				bNearestHeld = true;
			}
		}
		else if (!bNearestHeld && (!Nearest || AheadM < NearestAheadM))
		{
			Nearest = Other.Get();
			NearestAheadM = AheadM;
			NearestSideM = SideM;
		}
	}
	if (!Nearest)
	{
		AvoidTarget = nullptr;
		LaneTargetM = FMath::Clamp(HomeLaneM, -MaxLane, MaxLane);
		return;
	}
	// Choose a side once and keep it for the same obstacle; if the lane is occupied meanwhile, the other
	// side, otherwise stay in the own lane (the spacer brakes then)
	if (!bNearestHeld)
	{
		AvoidTarget = Nearest;
		AvoidTargetLaneM = WLPhysics::AvoidLane(NearestSideM, LaneOffsetM, MaxLane);
		AvoidAltLaneM = FMath::Clamp(2.f * LaneOffsetM - AvoidTargetLaneM, -MaxLane, MaxLane);
	}
	float Target = AvoidTargetLaneM;
	if (Occupied(Target))
	{
		Target = Occupied(AvoidAltLaneM) ? LaneOffsetM : AvoidAltLaneM;
	}
	// 54.13: the demo's lane swings outrank the avoidance as long as the swing's lane is free — in a pack of
	// twenty there is always someone nearby, so the avoidance alone would keep every racer on its own line
	if (RaceLaneEveryS > 0.f && !Occupied(HomeLaneM))
	{
		Target = HomeLaneM;
	}
	LaneTargetM = Target;
}

// Passing a pacer group: report name and W/kg once, then only again for the next pacer
void AWLBike::TickPacerHint()
{
	AWLBike* Best = nullptr;
	float BestGapM = 40.f;
	for (const TWeakObjectPtr<AWLBike>& Other : Bikes)
	{
		if (!Other.IsValid() || Other->GetWorld() != GetWorld() || !Other->IsPacer())
		{
			continue;
		}
		// 86.4: ahead in riding order; a bike turned round rides away from the groups behind its road axis
		const float GapM = FVector::DotProduct(Other->GetActorLocation() - GetActorLocation(), RideForward()) / 100.f;
		if (GapM > 0.f && GapM < BestGapM)
		{
			BestGapM = GapM;
			Best = Other.Get();
		}
	}
	// Don't reset when it leaves the field of view: otherwise the same pacer keeps reporting at the edge
	if (!Best || Best == HintedPacer.Get())
	{
		return;
	}
	HintedPacer = Best;
	Message(WLSettings::Format(TEXT("{0} voraus – dranbleiben"), { Best->GetRiderName() }));
}

// Draft behind another rider: 1 = free, smaller = less air resistance
float AWLBike::DraftFromOthers() const
{
	if (bOncoming)
	{
		return 1.f; // 75.1: an oncoming rider follows nobody, the riders it meets come towards it
	}
	float Factor = 1.f;
	const FVector Own = GetActorLocation();
	// 54.11: the wind shadow lies in the road's frame, not in the body's. 86.4: a bike riding back down the road
	// looks for it the other way
	const bool bBack = RidesBackwards();
	const FVector Forward = RideForward();
	const FVector Right = RoadRight();
	for (const TWeakObjectPtr<AWLBike>& Other : Bikes)
	{
		if (!Other.IsValid() || Other.Get() == this || Other->GetWorld() != GetWorld())
		{
			continue; // the registry is process-wide; two PIE worlds must not see each other
		}
		if ((Other->IsOncoming() || Other->RidesBackwards()) != bBack)
		{
			continue; // 75.1: a rider coming towards us throws no wind shadow; 86.4: only the same direction counts
		}
		const FVector Delta = Other->GetActorLocation() - Own;
		const float GapM = FVector::DotProduct(Delta, Forward) / 100.f - 1.7f; // bike length: bumper to bumper
		if (GapM < 0.f || GapM > 20.f)
		{
			continue;
		}
		const float SideM = FMath::Abs(FVector::DotProduct(Delta, Right)) / 100.f;
		Factor = FMath::Min(Factor, WLPhysics::DraftFactor(GapM, SideM));
	}
	return Factor;
}

void AWLBike::SetRoute(int32 Index, float StartCm)
{
	if (!Road || !Road->GetRoutes().IsValidIndex(Index))
	{
		return;
	}
	Road->SetActiveRoute(Index);
	// 84.1: a start point is a place on the lap; another kind of route starts where it starts
	RouteStartCm = Road->IsLapRoute(Index) ? FMath::Max(StartCm, 0.f) : 0.f;
	RouteStartKey = FMath::RoundToInt(RouteStartCm / 100.f); // whole metres: a stable record key
	DistanceM = 0.f;
	StartRoute();
}

void AWLBike::AdvanceEdge()
{
	if (!Road || !Road->GetNetwork().Edges.IsValidIndex(CurrentEdge))
	{
		return;
	}
	// Point-to-point course: the last edge ends at the finish gate. The gate sits on the network, so the
	// rider rolls on into free riding; the finished course is reported once in TickBadges
	const TArray<int32>& Route = Road->GetDefaultRoute();
	if (!bReachedRouteEnd && LeadInIndex == INDEX_NONE && Road->IsPointToPointRoute(Road->GetActiveRoute())
		&& !Route.IsEmpty() && CurrentEdge == Route.Last())
	{
		if (!bBot)
		{
			UE_LOG(LogTemp, Display, TEXT("WL route end: %s"), *Road->GetRoutes()[Road->GetActiveRoute()].Name);
		}
		bReachedRouteEnd = true;
	}
	const int32 Node = Road->GetEdge(CurrentEdge).To;
	const TArray<int32>& LeadIn = Road->GetLeadIn();
	// 104.5: on a network the route list decides the next edge. A node can be crossed twice (figure-eight,
	// the suspended bridge ridden both ways), which the node lookup cannot know. Free riding has no list
	const TArray<int32>& RouteList = Road->GetDefaultRoute();
	if (Road->IsNetworkMode() && LeadInIndex == INDEX_NONE && !Road->IsFreeRide() && RouteEdgeIndex != INDEX_NONE)
	{
		const bool bLap = !Road->IsPointToPointRoute(Road->GetActiveRoute());
		const int32 NextIndex = WLNextRouteEdgeIndex(RouteEdgeIndex, RouteList.Num(), bLap);
		bTakeBranch = false; // the list decides; a stale branch flag would fire after the finish
		if (NextIndex != INDEX_NONE && RouteList.IsValidIndex(NextIndex))
		{
			RouteEdgeIndex = NextIndex;
			CurrentEdge = RouteList[NextIndex];
			EdgeDistanceCm = 0.f;
			return;
		}
		RouteEdgeIndex = INDEX_NONE; // open course at its end: roll on into free riding
	}
	if (!LeadIn.IsValidIndex(LeadInIndex))
	{
		LeadInIndex = INDEX_NONE; // route changed or lead-in no longer present
	}
	else
	{
		// Lead-in: ride it in order, then switch to the lap at the end
		if (LeadIn.IsValidIndex(LeadInIndex + 1))
		{
			CurrentEdge = LeadIn[++LeadInIndex];
			EdgeDistanceCm = 0.f;
			return;
		}
		LeadInIndex = INDEX_NONE;
		CurrentEdge = Road->DefaultEdgeAt(Node);
		EdgeDistanceCm = 0.f;
		return;
	}
	const int32 Branch = Road->BranchEdgeAt(Node);
	const int32 Default = Road->DefaultEdgeAt(Node);
	// ponytail: free riding still takes the first other arm (BranchEdgeAt); picking the arm nearest the
	// heading belongs to the steering work of 104.9, when the junctions of the coast are reachable to ride
	// Without a default edge we are on a side path: continue there until it meets the lap again. At a
	// junction stay on your own road, otherwise the shared node sends you onto the other branch.
	int32 Same = INDEX_NONE;
	if (Default == INDEX_NONE && Road->GetEdgePaths().IsValidIndex(CurrentEdge))
	{
		const USplineComponent* Here = Road->GetEdgePaths()[CurrentEdge].Spline;
		for (const int32 Edge : Road->GetNetwork().EdgesAt(Node))
		{
			if (Road->GetEdge(Edge).From == Node && Road->GetEdgePaths().IsValidIndex(Edge)
				&& Road->GetEdgePaths()[Edge].Spline == Here)
			{
				Same = Edge;
				break;
			}
		}
	}
	const int32 Next = (bTakeBranch && Branch != INDEX_NONE) ? Branch
		: (Default != INDEX_NONE ? Default : (Same != INDEX_NONE ? Same : Branch));
	bTakeBranch = false;
	if (Next == INDEX_NONE && UsesSelfSteer())
	{
		// 86.3: a dead end is a wall for a self-steered bike: it stops at the end and can turn round there.
		// ponytail: a hard stop from any speed, no bounce — dead ends lie only at the start of a lead-in today
		EdgeDistanceCm = Road->GetEdgeLengthCm(CurrentEdge);
		SpeedMps = 0.f;
		if (LastDeadEndEdge != CurrentEdge)
		{
			UE_LOG(LogTemp, Display, TEXT("WL steer: dead end at edge %d"), CurrentEdge);
			LastDeadEndEdge = CurrentEdge;
		}
		return;
	}
	if (Next == INDEX_NONE)
	{
		// No connection (doesn't happen in a valid network): stop instead of searching endlessly
		CurrentEdge = INDEX_NONE;
		EdgeDistanceCm = 0.f;
		return;
	}
	CurrentEdge = Next;
	EdgeDistanceCm = 0.f;
}

bool AWLBike::RetreatEdge()
{
	if (!Road || !Road->GetNetwork().Edges.IsValidIndex(CurrentEdge))
	{
		return false;
	}
	const int32 Node = Road->GetEdge(CurrentEdge).From;
	const TArray<int32>& LeadIn = Road->GetLeadIn();
	int32 Prev = INDEX_NONE;
	if (LeadIn.IsValidIndex(LeadInIndex))
	{
		// Back down the lead-in in order; before its first edge lies the start of the world
		if (LeadInIndex > 0)
		{
			Prev = LeadIn[--LeadInIndex];
		}
	}
	else
	{
		// Mirror of AdvanceEdge: on the route its edge into the node, on a side path the edge of the same road;
		// at a junction riding backwards the bike stays on its road (ponytail: no turn-off backwards — choose
		// by side as forwards if someone wants to ride a side path the wrong way round)
		// 104.5: on a network the list says what lies behind, exactly like AdvanceEdge says what lies ahead
		if (Road->IsNetworkMode() && LeadInIndex == INDEX_NONE && !Road->IsFreeRide() && RouteEdgeIndex != INDEX_NONE)
		{
			const TArray<int32>& Route = Road->GetDefaultRoute();
			const bool bLap = !Road->IsPointToPointRoute(Road->GetActiveRoute());
			const int32 PrevIndex = RouteEdgeIndex > 0 ? RouteEdgeIndex - 1
				: (bLap && Route.Num() > 0 ? Route.Num() - 1 : INDEX_NONE);
			if (PrevIndex != INDEX_NONE && Route.IsValidIndex(PrevIndex))
			{
				CurrentEdge = Route[PrevIndex];
				RouteEdgeIndex = PrevIndex;
				EdgeDistanceCm = Road->GetEdgeLengthCm(CurrentEdge);
				return true;
			}
			// the start of an open course: a dead end behind, as below
			EdgeDistanceCm = 0.f;
			SpeedMps = 0.f;
			return false;
		}
		const USplineComponent* Here = Road->GetEdgePaths().IsValidIndex(CurrentEdge) ? Road->GetEdgePaths()[CurrentEdge].Spline : nullptr;
		const bool bOnRoute = Road->GetDefaultRoute().Contains(CurrentEdge);
		if (bOnRoute)
		{
			Prev = Road->DefaultPrevEdgeAt(Node);
		}
		for (const int32 Edge : Road->GetNetwork().EdgesInto(Node))
		{
			if (Prev == INDEX_NONE && Road->GetEdgePaths().IsValidIndex(Edge) && Road->GetEdgePaths()[Edge].Spline == Here)
			{
				Prev = Edge;
			}
		}
		if (Prev == INDEX_NONE && !bOnRoute)
		{
			Prev = Road->DefaultPrevEdgeAt(Node); // the side path began at the lap
		}
	}
	if (Prev == INDEX_NONE)
	{
		// A dead end behind: the bike stops at the start of its edge and can turn round (a hard stop, as ahead)
		EdgeDistanceCm = 0.f;
		SpeedMps = 0.f;
		if (LastDeadEndEdge != CurrentEdge)
		{
			UE_LOG(LogTemp, Display, TEXT("WL steer: dead end behind edge %d"), CurrentEdge);
			LastDeadEndEdge = CurrentEdge;
		}
		return false;
	}
	if (!bBot && !bBackLogged)
	{
		UE_LOG(LogTemp, Display, TEXT("WL steer: riding backwards, back onto edge %d"), Prev); // once per run backwards
		bBackLogged = true;
	}
	CurrentEdge = Prev;
	EdgeDistanceCm = Road->GetEdgeLengthCm(Prev);
	return true;
}

USplineComponent* AWLBike::GetCurrentSpline() const
{
	if (!Road || !Road->GetEdgePaths().IsValidIndex(CurrentEdge))
	{
		return nullptr;
	}
	return Road->GetEdgePaths()[CurrentEdge].Spline;
}

float AWLBike::GetHeartRate() const
{
	if (DevHeartRate >= 0.f)
	{
		// -wlhr dev runs: a slight swing so the trace in the HUD shows its shape
		return FMath::Clamp(DevHeartRate + 12.f * FMath::Sin(GetWorld()->GetTimeSeconds() / 9.f), 0.f, 250.f);
	}
	const float Pulse = TrainerPower ? TrainerPower->GetHeartRate() : 0.f;
	// heart rate strap directly on the computer while the power comes over the UDP bridge; 83.6: the same
	// for an ANT+ strap when the bridge or a Bluetooth trainer has none
	if (Pulse > 0.f || BlePower == TrainerPower)
	{
		return Pulse;
	}
	const float AntPulse = WLAnt::HeartRate();
	return AntPulse > 0.f ? AntPulse : (BlePower ? BlePower->GetHeartRate() : 0.f);
}

float AWLBike::GetLapPositionCm() const
{
	if (!Road || LeadInIndex != INDEX_NONE)
	{
		return -1.f;
	}
	// 104.5: a route may ride the same edge twice, so on a network the list position decides
	return Road->GetRoutePositionCm(CurrentEdge, EdgeDistanceCm, Road->IsNetworkMode() ? RouteEdgeIndex : INDEX_NONE);
}

float AWLBike::GetCoursePositionCm() const
{
	if (!Road)
	{
		return -1.f;
	}
	const TArray<int32>& LeadIn = Road->GetLeadIn();
	if (LeadIn.IsValidIndex(LeadInIndex))
	{
		float Cm = 0.f;
		for (int32 i = 0; i < LeadInIndex; ++i)
		{
			Cm += Road->GetEdgeLengthCm(LeadIn[i]);
		}
		return Cm + EdgeDistanceCm;
	}
	const float LapCm = GetLapPositionCm();
	return LapCm < 0.f ? -1.f : Road->GetLeadInLengthM() * 100.f + LapCm;
}

float AWLBike::GetRouteDistanceCm() const
{
	if (!Road || !Road->GetEdgePaths().IsValidIndex(CurrentEdge))
	{
		return 0.f;
	}
	return Road->GetEdgePaths()[CurrentEdge].SplineCm(EdgeDistanceCm);
}

FString AWLBike::SegmentKey(const FWLSegmentDef& Segment) const
{
	// best time per map and segment, e.g. "Jungle/Sprint"; 84.1: the same lap from another start point is
	// another lap, so its time stands on its own key (a climb keeps its key, its place on the lap is fixed)
	const FString Key = MapName + TEXT("/") + Segment.Name + UWLRecords::RevisionSuffix(Segment.Revision);
	return Segment.Kind == EWLSegmentKind::Lap ? Key + RouteKeySuffix() : Key;
}

FString AWLBike::RouteKeySuffix() const
{
	return RouteStartKey > 0 ? FString::Printf(TEXT(" #%d m"), RouteStartKey) : FString();
}

void AWLBike::ResetSegments()
{
	SegmentStates.Reset();
	PrevLapCm = -1.f;
	PrevRouteCm = -1.f;
	LapGate = FWLLapGate(); // 86.4
	RouteStartTime = -1.f;
	RouteLapsDone = 0;
	if (!Road)
	{
		return;
	}
	MapName = GetWorld()->GetMapName();
	MapName.RemoveFromStart(GetWorld()->StreamingLevelsPrefix); // "UEDPIE_0_Jungle" -> "Jungle"
	SegmentStates.SetNum(Road->GetSegments().Num());
	for (int32 i = 0; i < SegmentStates.Num(); ++i)
	{
		SegmentStates[i].Best = UWLRecords::SegmentBest(SegmentKey(Road->GetSegments()[i]));
	}
}

void AWLBike::TickSegments(float DeltaSeconds)
{
	if (bBot)
	{
		return; // bots collect no times, power-ups or best times
	}
	if (!Road || SegmentStates.Num() != Road->GetSegments().Num())
	{
		return;
	}
	if (RidesBackwards())
	{
		// 86.3: riding back down the lap crosses every mark the wrong way round: running segments are void and no
		// mark or power-up counts until the bike faces forward again. 86.4: so a segment only counts ridden forward
		// from its start to its end in one go; circling on a mark can start one, never finish it (FWLSegmentClock)
		for (FWLSegmentState& State : SegmentStates)
		{
			State.Void();
		}
		PrevLapCm = -1.f;
		return;
	}
	// Segments belong to the lap; on side-path laps and when exploring there are no marks.
	// 104.6: a network route carries its own marks (placed from the data), so any route but the free ride counts
	const bool bMarked = Road->IsLapRoute(Road->GetActiveRoute())
		|| (Road->IsNetworkMode() && !Road->IsFreeRide());
	const float LapCm = bMarked ? GetLapPositionCm() : -1.f;
	const float LapLengthCm = Road->IsNetworkMode() && !Road->IsFreeRide() ? Road->GetActiveRouteLengthCm() : Road->GetLapLengthCm();
	// 84.1: the lap-clock segment runs from the chosen start point; a climb keeps its place on the lap
	const float LapFromStart = WLLapPositionFromStart(LapCm, RouteStartCm, LapLengthCm);
	const float PrevFromStart = WLLapPositionFromStart(PrevLapCm, RouteStartCm, LapLengthCm);
	const float Now = GetWorld()->GetTimeSeconds();
	const TArray<FWLSegmentDef>& Segments = Road->GetSegments();
	for (int32 i = 0; i < Segments.Num(); ++i)
	{
		const FWLSegmentDef& Segment = Segments[i];
		FWLSegmentState& State = SegmentStates[i];
		const bool bLap = Segment.Kind == EWLSegmentKind::Lap;
		const float SegCm = bLap ? LapFromStart : LapCm;
		const float PrevSegCm = bLap ? PrevFromStart : PrevLapCm;
		const float StartCm = Segment.StartFraction * LapLengthCm;
		const float EndCm = bLap ? 0.f : Segment.EndFraction * LapLengthCm;
		// 84.1: the mark stays on the raw lap; a lap segment may only run 0-1 today, so it needs no shift
		if (State.Tick(PrevSegCm, SegCm, StartCm, EndCm, bLap, LapLengthCm, DeltaSeconds))
		{
			State.Last = State.Elapsed;
			State.FinishedAt = Now;
			if (Segment.Kind == EWLSegmentKind::Climb)
			{
				// Every completed climb counts for the badges, even without a new best time
				if (!bDevRide)
				{
					UWLProfile& Profile = UWLProfile::Get();
					++Profile.Koms;
					Profile.SaveConfig();
				}
			}
			if (State.Best < 0.f || State.Last < State.Best)
			{
				State.Best = State.Last;
				if (!bDevRide)
				{
					UWLRecords::StoreSegmentBest(SegmentKey(Segment), State.Last);
				}
			}
			// Session best: the rider wears the jersey of this segment kind
			const int32 Kind = static_cast<int32>(Segment.Kind);
			if (SessionBests[Kind] < 0.f || State.Last < SessionBests[Kind])
			{
				SessionBests[Kind] = State.Last;
				WearJersey(Segment.Kind);
			}
			// The lap restarts immediately, sprint and climb only at their start mark
			State.bRunning = bLap;
			State.Elapsed = 0.f;
		}
	}
	// 104.6: power-up arches stand at route 0's fractions, so a network route other than that gets none here
	TickPowerUps(Road->IsLapRoute(Road->GetActiveRoute()) ? LapCm : -1.f, Road->GetLapLengthCm());
	TickHairpins(LapCm);
	PrevLapCm = LapCm;
}

// 122: 40 m before each numbered bend of a climb: which one it is and how far it still goes up
void AWLBike::TickHairpins(float LapCm)
{
	const AWLHud* Hud = !bBot && GetController<APlayerController>() ? Cast<AWLHud>(GetController<APlayerController>()->GetHUD()) : nullptr;
	if (!Hud)
	{
		return;
	}
	if (!bHairpinsRead)
	{
		bHairpinsRead = true;
		Road->GetHairpins(Hairpins);
	}
	const int32 At = PrevLapCm < 0.f ? INDEX_NONE : WLHairpins::Passed(Hairpins, PrevLapCm, LapCm);
	if (At == INDEX_NONE || Hud->HasMessage() || Hud->IsMenuOpen())
	{
		return;
	}
	const WLHairpins::FBend& Bend = Hairpins[At];
	const float ToTopM = (Road->ClimbTopCm(Hairpins[Bend.Last].AtCm) - Road->GetActorTransform().InverseTransformPosition(GetActorLocation()).Z) * 0.01f;
	Message(WLSettings::Format(TEXT("Kehre {0} von {1} · noch {2} hm"),
		{ FString::FromInt(Bend.Number), FString::FromInt(Bend.Count), WLSettings::Num(FMath::Max(FMath::RoundToInt32(ToTopM), 0)) }), 4.f);
}

void AWLBike::TickPowerUps(float LapCm, float LapLengthCm)
{
	// Only one power-up in stock; a full stock skips the arches
	if (PowerUp != EWLPowerUp::None || LapCm < 0.f || LapLengthCm <= 0.f)
	{
		return;
	}
	// 86.4: circling under an arch, or riding back and through it again, collects nothing; the next arch lies a
	// fifth of a lap on, so after a pick-up the course has to grow by most of that first
	if (UsesSelfSteer() && PowerUpCourseM.IsSet() && (CourseM - *PowerUpCourseM) * 100.f < 0.15f * LapLengthCm)
	{
		return;
	}
	const TArray<float>& Fractions = WLPowerUp::GateFractions();
	for (int32 i = 0; i < Fractions.Num(); ++i)
	{
		if (WLCrossedLapMark(PrevLapCm, LapCm, Fractions[i] * LapLengthCm, LapLengthCm))
		{
			PowerUp = WLPowerUp::ForGate(i);
			PowerUpCourseM = CourseM;
			Message(WLSettings::Format(TEXT("{0} aufgesammelt – Leertaste aktiviert"), { WLSettings::T(WLPowerUp::Name(PowerUp)) }));
			return;
		}
	}
}

void AWLBike::TickBadges()
{
	if (bBot)
	{
		return;
	}
	if (!Road || !Road->GetRoutes().IsValidIndex(Road->GetActiveRoute()))
	{
		return;
	}
	if (RidesBackwards())
	{
		// 86.3: the lap clock is void when the bike turns round; the lap counts again from the start gate
		PrevRouteCm = -1.f;
		RouteStartTime = -1.f;
		return;
	}
	// A whole lap on the chosen route counts it as ridden and delivers its best time
	const FWLRoute& Route = Road->GetRoutes()[Road->GetActiveRoute()];
	const FString Key = MapName + TEXT("/") + Route.Name;
	const float LengthCm = Road->GetRouteLengthM() * 100.f;
	// 84.1: the clock and the badge run from the chosen start point, the same lap measured from there
	const float RouteCm = WLLapPositionFromStart(GetLapPositionCm(), RouteStartCm, LengthCm);
	const float Now = GetWorld()->GetTimeSeconds();
	if (bReachedRouteEnd)
	{
		// Point-to-point course (17.3): the finish gate is the end of the last edge, the ride is over there
		bReachedRouteEnd = false;
		// 72.6: a route video ends here as well — the flag is set once the last edge is behind the rider, which
		// TickDevShot never sees (it runs before the movement and before this reset)
		if (IsRouteMovie() && MovieQuitAt < 0.f)
		{
			MovieQuitAt = DevShotTime + 2.f;
			UE_LOG(LogTemp, Display, TEXT("WL Dev: route video complete at %.1f s"), DevShotTime);
		}
		const float Time = RouteStartTime >= 0.f ? Now - RouteStartTime : 0.f;
		RouteStartTime = -1.f;
		RouteLapsDone = 0;
		// Back to the round (route 0): the finish sits on a side path, and with the course still active the
		// junction would send the rider into it again and the finish would fire every lap
		if (Road->GetRoutes().IsValidIndex(0) && !Road->GetRoutes()[0].bPointToPoint)
		{
			Road->SetActiveRoute(0);
			ResetSegments();
		}
		// Screenshot runs see the message too (no clock there), they only skip the records
		if (bDevRide)
		{
			Message(WLSettings::Format(TEXT("Ziel erreicht: {0}"), { Route.Name }), 8.f);
			return;
		}
		UWLProfile& Profile = UWLProfile::Get();
		// The best time belongs to the course, not to a lap
		const bool bBest = Time > 1.f && UWLRecords::StoreRouteBest(Key + UWLRecords::RevisionSuffix(Route.Revision), Time); // 125.1
		if (bBest)
		{
			Message(WLSettings::Format(TEXT("{0}: {1} – neue Bestzeit"), { Route.Name, ClockText(Time) }), 8.f);
		}
		else
		{
			Message(Time > 1.f
				? WLSettings::Format(TEXT("Ziel erreicht: {0} – {1}"), { Route.Name, ClockText(Time) })
				: WLSettings::Format(TEXT("Ziel erreicht: {0}"), { Route.Name }), 8.f);
		}
		const bool bNewBadge = Profile.AwardBadge(WLBadges::RouteId(Key));
		if (Profile.MarkRide(Key) || bNewBadge)
		{
			Profile.SaveConfig();
		}
		if (bNewBadge)
		{
			Message(WLSettings::Format(TEXT("Abzeichen: {0} gefahren"), { Route.Name }), 8.f);
		}
		return;
	}
	if (bDevRide)
	{
		return; // screenshot/measurement runs write neither best times nor rides or badges
	}
	UWLProfile& Profile = UWLProfile::Get();
	// 86.4: a self-steered rider can circle on the gate or ride back over it and on again; the crossing is a lap
	// only after most of a lap of road ridden forward since the last one (riding back counts against it)
	if (LapGate.Tick(PrevRouteCm, RouteCm, LengthCm, CourseM * 100.f))
	{
		// Multi-lap courses count as ridden only after the last lap; the time runs over all laps
		const bool bRouteDone = WLCountedLap(Route.Laps, RouteLapsDone);
		if (!bRouteDone)
		{
			Message(WLSettings::Format(TEXT("Runde {0}/{1}"), { FString::FromInt(RouteLapsDone), FString::FromInt(Route.Laps) }), 5.f);
		}
		else
		{
			// The time counts only if a full lap has passed since the last start gate
			// ponytail: after a jump (-wlstartkm) the started lap is not stopped
			// 84.1: the same road from another start point is another course; its record stands on its own key
			// 113.5: and so does a lap whose road was rebuilt; badge and ridden mark below keep the plain key
			const FWLSegmentDef* LapSegment = Road->GetSegments().FindByPredicate(
				[](const FWLSegmentDef& Segment) { return Segment.Kind == EWLSegmentKind::Lap; });
			const FString TimeKey = Key + UWLRecords::RevisionSuffix(LapSegment ? LapSegment->Revision : Route.Revision) + RouteKeySuffix();
			if (!Route.bFree && RouteStartTime >= 0.f && Now - RouteStartTime > 1.f && UWLRecords::StoreRouteBest(TimeKey, Now - RouteStartTime))
			{
				Message(WLSettings::Format(TEXT("{0}: {1} – neue Bestzeit"), { Route.Name, ClockText(Now - RouteStartTime) }), 8.f);
			}
			RouteStartTime = Now;
			RouteLapsDone = 0;
			// Route badges also for profiles from 6.6 whose RidesDone already has the entry
			const bool bNewBadge = !Route.bFree && Profile.AwardBadge(WLBadges::RouteId(Key));
			if (Profile.MarkRide(Key) || bNewBadge)
			{
				Profile.SaveConfig();
			}
			if (bNewBadge)
			{
				Message(WLSettings::Format(TEXT("Abzeichen: {0} gefahren"), { Route.Name }), 8.f);
			}
		}
	}
	else if (RouteCm < 0.f)
	{
		RouteStartTime = -1.f; // junction: the lap time is discarded like the segment time
		RouteLapsDone = 0;
	}
	else if (RouteStartTime < 0.f && RouteCm >= 0.f && RouteCm < 100.f)
	{
		RouteStartTime = Now; // start at the start gate
		RouteLapsDone = 0;
	}
	PrevRouteCm = RouteCm;

	// "Explore" rides the same lap and does not count as its own route
	int32 Ridden = 0, Routes = 0;
	for (const FWLRoute& Other : Road->GetRoutes())
	{
		if (Other.bFree)
		{
			continue;
		}
		++Routes;
		Ridden += Profile.HasRide(MapName + TEXT("/") + Other.Name) ? 1 : 0;
	}
	bool bNew = false;
	for (const FWLBadge& Badge : WLBadges::Catalog())
	{
		if (WLBadges::Met(Badge, Profile.TotalKm, Profile.Koms, Ridden, Routes)
			&& Profile.AwardBadge(Badge.Id))
		{
			Message(WLSettings::Format(TEXT("Abzeichen: {0} – {1}"), { Badge.Name, Badge.Text }), 8.f);
			bNew = true;
		}
	}
	if (bNew)
	{
		Profile.SaveConfig();
	}
}

EWLPowerUp AWLBike::GetPowerUpActive() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < PowerUpUntil ? ActivePowerUp : EWLPowerUp::None;
}

float AWLBike::GetPowerUpRemaining() const
{
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	return GetPowerUpActive() == EWLPowerUp::None ? 0.f : FMath::Max(0.f, PowerUpUntil - Now);
}

void AWLBike::ActivatePowerUp()
{
	// One at a time: a running power-up is not overwritten
	if (PowerUp == EWLPowerUp::None || GetPowerUpActive() != EWLPowerUp::None)
	{
		return;
	}
	ActivePowerUp = PowerUp;
	PowerUp = EWLPowerUp::None;
	PowerUpUntil = GetWorld()->GetTimeSeconds() + WLPowerUp::Duration(ActivePowerUp);
	Message(WLSettings::Format(TEXT("{0} aktiv für {1} s"), { WLSettings::T(WLPowerUp::Name(ActivePowerUp)), WLSettings::Num(WLPowerUp::Duration(ActivePowerUp)) }));
}

void AWLBike::Message(const FString& Text, float Seconds)
{
	if (bBot)
	{
		return; // messages belong to the player's HUD
	}
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (AWLHud* Hud = PC ? Cast<AWLHud>(PC->GetHUD()) : nullptr)
	{
		Hud->Message(Text, Seconds);
	}
}

void AWLBike::WearJersey(EWLSegmentKind Kind)
{
	// Sprint green, climb white with red dots, lap orange
	FLinearColor Tint(1.f, 0.35f, 0.f);
	const FLinearColor DotColor(0.85f, 0.1f, 0.1f);
	float Dots = 0.f;
	if (Kind == EWLSegmentKind::Sprint)
	{
		Tint = FLinearColor(0.1f, 0.8f, 0.25f);
	}
	else if (Kind == EWLSegmentKind::Climb)
	{
		Tint = FLinearColor(0.95f, 0.95f, 0.95f);
		Dots = 1.f;
	}
	JerseyId.Reset(); // not a catalog jersey
	bWonJersey = true;
	if (RiderJersey)
	{
		RiderJersey->SetVectorParameterValue(TEXT("BaseColorFactor"), Tint);
		RiderJersey->SetVectorParameterValue(TEXT("DotColor"), DotColor);
		RiderJersey->SetScalarParameterValue(TEXT("Dots"), Dots);
		// a patterned catalog jersey must not leave its grid behind
		const FWLGearItem Fallback = WLGear::Default(EWLGearSlot::Jersey);
		RiderJersey->SetScalarParameterValue(TEXT("Spacing"), Fallback.Spacing);
		RiderJersey->SetScalarParameterValue(TEXT("Radius"), Fallback.Radius);
	}
	ApplyGlow(); // the segment jersey may be bright where the kit was black
}

bool AWLBike::GetSegmentStatus(FWLSegmentStatus& Out) const
{
	// 104.6: a network route carries its own marks, so its panel runs on the active route length
	const bool bMarked = Road && (Road->IsLapRoute(Road->GetActiveRoute())
		|| (Road->IsNetworkMode() && !Road->IsFreeRide()));
	if (!bMarked || SegmentStates.Num() != Road->GetSegments().Num())
	{
		return false;
	}
	const float LapCm = GetLapPositionCm();
	const float LapLengthCm = Road->IsNetworkMode() && !Road->IsFreeRide() ? Road->GetActiveRouteLengthCm() : Road->GetLapLengthCm();
	const float Now = GetWorld()->GetTimeSeconds();
	const TArray<FWLSegmentDef>& Segments = Road->GetSegments();
	// Priority: running sprint or climb, then just finished (5 s), else the lap
	int32 Index = INDEX_NONE;
	for (int32 i = 0; i < Segments.Num() && Index == INDEX_NONE; ++i)
	{
		if (SegmentStates[i].bRunning && Segments[i].Kind != EWLSegmentKind::Lap)
		{
			Index = i;
		}
	}
	for (int32 i = 0; i < Segments.Num() && Index == INDEX_NONE; ++i)
	{
		const FWLSegmentState& State = SegmentStates[i];
		if (!State.bRunning && Segments[i].Kind != EWLSegmentKind::Lap && State.FinishedAt >= 0.f && Now - State.FinishedAt < 5.f)
		{
			Index = i;
		}
	}
	for (int32 i = 0; i < Segments.Num() && Index == INDEX_NONE; ++i)
	{
		if (SegmentStates[i].bRunning && Segments[i].Kind == EWLSegmentKind::Lap)
		{
			Index = i;
		}
	}
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FWLSegmentDef& Segment = Segments[Index];
	const FWLSegmentState& State = SegmentStates[Index];
	Out.Name = Segment.Name;
	Out.Color = Segment.Color();
	Out.bRunning = State.bRunning;
	Out.Elapsed = State.bRunning ? State.Elapsed : State.Last;
	Out.Best = State.Best;
	if (Segment.Kind == EWLSegmentKind::Lap)
	{
		// 84.1: the bar fills from the chosen start point, like the lap clock
		const float FromStartCm = WLLapPositionFromStart(LapCm, RouteStartCm, LapLengthCm);
		Out.Progress = LapLengthCm > 0.f ? FMath::Clamp(FromStartCm / LapLengthCm, 0.f, 1.f) : 0.f;
	}
	else
	{
		const float SegmentCm = (Segment.EndFraction - Segment.StartFraction) * LapLengthCm;
		float Into = LapCm - Segment.StartFraction * LapLengthCm;
		if (Into < 0.f)
		{
			Into += LapLengthCm;
		}
		Out.Progress = SegmentCm > 0.f ? FMath::Clamp(Into / SegmentCm, 0.f, 1.f) : 0.f;
	}
	return true;
}

bool AWLBike::GetJunction(float& OutDistanceM, float& OutSide) const
{
	OutDistanceM = 0.f;
	OutSide = 0.f;
	// On the lead-in the route guides itself; no query there (the choice would be lost). 86.3: riding away from a
	// junction backwards there is nothing ahead to choose
	if (RidesBackwards() || !Road || Road->GetLeadIn().IsValidIndex(LeadInIndex) || !Road->GetNetwork().Edges.IsValidIndex(CurrentEdge)
		|| !Road->GetDefaultRoute().Contains(CurrentEdge))
	{
		return false;
	}
	// Point-to-point course: the last edge ends at the finish gate, nothing to choose there
	if (Road->IsPointToPointRoute(Road->GetActiveRoute()) && CurrentEdge == Road->GetDefaultRoute().Last())
	{
		return false;
	}
	const int32 Branch = Road->BranchEdgeAt(Road->GetEdge(CurrentEdge).To);
	const float Remaining = Road->GetEdgeLengthCm(CurrentEdge) - EdgeDistanceCm;
	if (Branch == INDEX_NONE || Remaining > 6000.f) // hint from 60 m before the node
	{
		return false;
	}
	OutDistanceM = Remaining / 100.f;
	OutSide = Road->GetBranchSide(CurrentEdge, Branch);
	return true;
}

FVector AWLBike::RouteTangentAt(float DistanceCm) const
{
	const USplineComponent* Spline = GetCurrentSpline();
	if (!Spline)
	{
		return FVector::ZeroVector;
	}
	const float Length = Spline->GetSplineLength();
	if (Length <= 0.f)
	{
		return FVector::ZeroVector;
	}
	// Wrap around on the lap; on a side path the curve ends at the node
	DistanceCm = Spline->IsClosedLoop() ? FMath::Fmod(FMath::Fmod(DistanceCm, Length) + Length, Length)
		: FMath::Clamp(DistanceCm, 0.f, Length);
	return Spline->GetTangentAtDistanceAlongSpline(DistanceCm, ESplineCoordinateSpace::World).GetSafeNormal2D();
}

float AWLBike::SignedCurvature() const
{
	// Angle between the tangents 3 m before and behind the rider, horizontal only
	const float Base = GetRouteDistanceCm();
	const FVector A = RouteTangentAt(Base - 300.f), B = RouteTangentAt(Base + 300.f);
	if (A.IsNearlyZero() || B.IsNearlyZero())
	{
		return 0.f;
	}
	return FMath::Sign(FVector::CrossProduct(A, B).Z) * FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.f, 1.f)) / 6.f;
}

float AWLBike::CurveLimitMps(WLPhysics::ESurface Surface) const
{
	if (!GetCurrentSpline())
	{
		return TNumericLimits<float>::Max();
	}
	// 23.4: the lateral force a corner may take depends on the surface, so ice asks for a far lower speed
	const float MaxLateralAccel = 4.5f * WLPhysics::Grip(Surface);
	// Curvature from the angle between the tangents 5 m before and behind each point, horizontal only.
	// Look up to 30 m ahead so the braking starts before the corner (at 76 km/h, 30 m is a good 1.4 s).
	constexpr float DeltaCm = 500.f;
	const float Base = GetRouteDistanceCm();
	float Limit = TNumericLimits<float>::Max();
	for (int32 i = 0; i <= 3; ++i)
	{
		const float Center = Base + i * 1000.f;
		const FVector A = RouteTangentAt(Center - DeltaCm), B = RouteTangentAt(Center + DeltaCm);
		if (A.IsNearlyZero() || B.IsNearlyZero())
		{
			continue;
		}
		const float Curvature = FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.f, 1.f)) / (2.f * DeltaCm / 100.f);
		Limit = FMath::Min(Limit, WLPhysics::CurveSpeedLimit(Curvature, MaxLateralAccel));
	}
	return Limit;
}
