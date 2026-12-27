// 126.4: the lamps of a bike and the light of the own one; when they are on is WLBikeLight.h
#include "WLBike.h"

#include "WLBikeContacts.h"
#include "WLDayNight.h"
#include "WLDetail.h"
#include "WLRoad.h"
#include "WLWeather.h"
#include "Components/SplineComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"

namespace
{
	// -wlbikelight=0|1 holds the lamps off or on (pictures, cost); -1 = by themselves
	int32 DevLamps()
	{
		static const int32 Value = []
		{
			int32 Parsed = -1;
			FParse::Value(FCommandLine::Get(), TEXT("wlbikelight="), Parsed);
			return Parsed;
		}();
		return Value;
	}

	// Other riders look at the shade only this near to the camera; further away the night and roofs decide
	constexpr float ShadeViewCm = 15000.f;
}

void AWLBike::HangLamps()
{
	for (int32 i = 0; i < 2; ++i)
	{
		const bool bFront = i == 0;
		if (!Lamps[i])
		{
			const TCHAR* const Path = bFront ? TEXT("/Game/Bikes/bike_lamp_front/StaticMeshes/bike_lamp_front.bike_lamp_front")
				: TEXT("/Game/Bikes/bike_lamp_rear/StaticMeshes/bike_lamp_rear.bike_lamp_rear");
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path);
			if (!Mesh || !BaseMaterial)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL bike light: %s missing, run make_bike_models.py and import_assets.py"), Path);
				continue;
			}
			Lamps[i] = NewObject<UStaticMeshComponent>(this, bFront ? TEXT("LampFront") : TEXT("LampRear"));
			Lamps[i]->SetupAttachment(LeanPivot);
			Lamps[i]->SetStaticMesh(Mesh);
			Lamps[i]->SetRelativeRotation(FRotator(0.f, 90.f, 0.f)); // as the parts of the bike (LoadBikeMeshes)
			Lamps[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Lamps[i]->SetCastShadow(false); // it would stand in its own beam
			Lamps[i]->SetVisibility(false);
			Lamps[i]->RegisterComponent();
			for (int32 Slot = 0; Slot < Lamps[i]->GetNumMaterials(); ++Slot)
			{
				const UMaterialInterface* Source = Lamps[i]->GetMaterial(Slot);
				const FString Name = Source ? Source->GetName() : FString();
				const bool bLens = Name.Contains(TEXT("Lens"));
				UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
				Material->SetVectorParameterValue(TEXT("BaseColorFactor"), bLens ? (bFront ? FLinearColor(0.8f, 0.8f, 0.8f) : FLinearColor(0.5f, 0.02f, 0.02f))
					: Name.Contains(TEXT("Metal")) ? FLinearColor(0.55f, 0.55f, 0.58f) : FLinearColor(0.02f, 0.02f, 0.03f));
				if (bLens)
				{
					Material->SetVectorParameterValue(TEXT("GlowTint"), bFront ? WLBikeLight::FrontColor : WLBikeLight::RearColor);
					LampLenses[i] = Material;
				}
				Lamps[i]->SetMaterial(Slot, Material);
			}
		}
		// The mount follows the bike of the moment
		const bool bSteered = bFront && Fit->bLampSteered;
		USceneComponent* const Carrier = bSteered ? SteerPivot : LeanPivot;
		if (Lamps[i]->GetAttachParent() != Carrier)
		{
			Lamps[i]->AttachToComponent(Carrier, FAttachmentTransformRules::KeepRelativeTransform);
		}
		const FVector At = bFront ? FVector(Fit->LampFrontX, 0.f, Fit->LampFrontZ) : FVector(Fit->LampRearX, 0.f, Fit->LampRearZ);
		Lamps[i]->SetRelativeLocation(At - (bSteered ? SteerPivot->GetRelativeLocation() : FVector::ZeroVector));
	}
}

WLBikeLight::EReason AWLBike::LampReason(int32 Edge, float EdgeCm, const FVector& At, const FVector& Along, bool bLookForShade) const
{
	using namespace WLBikeLight;
	if (!Road)
	{
		return EReason::None;
	}
	// The tube of the station is glass: a roof for the ear only, its ribs are in the shade grid
	if (!Road->IsStation() && Road->IsUnderRoof(Edge, EdgeCm))
	{
		return EReason::Roof;
	}
	const FVector ToSun = WLDayNight::ToSun();
	const float Day = WLDayNight::CurrentDay();
	if (Brightness(Day, WLWeather::SunDim(), WLWeather::SkyGain(), false) < DarkBelow)
	{
		return EReason::Night; // no need to look for shade
	}
	if (!bLookForShade)
	{
		return EReason::None;
	}
	// 1 m over the road, so the ground itself does not hide a low sun
	const FVector Here = At + FVector(0.f, 0.f, 100.f);
	int32 Shaded = 0;
	for (int32 i = 0; i < NumSamples && Shaded + NumSamples - i >= ShadedSamples; ++i)
	{
		Shaded += Road->IsInShade(Here + Along * SampleCm(i), ToSun) ? 1 : 0;
	}
	return Shaded >= ShadedSamples || Road->IsBehindMountain(Here, ToSun) ? EReason::Shade : EReason::None;
}

void AWLBike::LogLampRide() const
{
	using namespace WLBikeLight;
	constexpr float StepS = 0.25f, StepCm = 1000.f * StepS; // 36 km/h
	FSwitch Lamp;
	int32 Looks = 0, On = 0, Switches = 0, Quick = 0;
	int32 By[4] = {};
	float Since = 1000.f;
	const double Start = FPlatformTime::Seconds();
	for (int32 Edge = 0; Edge < Road->GetEdgePaths().Num(); ++Edge)
	{
		const FWLRoadEdgePath& Path = Road->GetEdgePaths()[Edge];
		for (float Cm = 0.f; Path.Spline && Cm < Road->GetEdgeLengthCm(Edge); Cm += StepCm)
		{
			const float At = Path.SplineCm(Cm);
			const EReason Reason = LampReason(Edge, Cm, Path.Spline->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World),
				Path.Spline->GetDirectionAtDistanceAlongSpline(At, ESplineCoordinateSpace::World));
			const float Light = Brightness(WLDayNight::CurrentDay(), WLWeather::SunDim(), WLWeather::SkyGain(), Reason == EReason::Shade);
			Since += StepS;
			if (Lamp.Tick(StepS, Light, Reason == EReason::Roof))
			{
				Quick += Since < OffAfterS ? 1 : 0;
				Since = 0.f;
				++Switches;
				UE_LOG(LogTemp, Verbose, TEXT("WL shade ride: edge %d km %.2f %s (%s)"), Edge, Cm / 100000.f, Lamp.bOn ? TEXT("on") : TEXT("off"), Name(Reason));
			}
			++By[static_cast<int32>(Reason)];
			++Looks;
			On += Lamp.bOn ? 1 : 0;
		}
	}
	const float Km = Looks * StepCm / 100000.f;
	UE_LOG(LogTemp, Display, TEXT("WL shade ride: %s %.1f h, %.1f km, on %.0f %%, %.1f switches per km, %d within %.0f s; roof %d, shade %d of %d looks, %.3f ms each"),
		*MapName, WLDayNight::CurrentHour(), Km, 100.f * On / FMath::Max(Looks, 1), Switches / FMath::Max(Km, 0.1f), Quick, OffAfterS, By[2], By[3], Looks,
		(FPlatformTime::Seconds() - Start) * 1000.0 / FMath::Max(Looks, 1));
}

void AWLBike::TickLamps(float DeltaSeconds)
{
	using namespace WLBikeLight;
	if (!Lamps[0] || !Lamps[1])
	{
		return;
	}
	const bool bFirst = LampShown < 0.f;
	if (bFirst)
	{
		static const bool bRide = FParse::Param(FCommandLine::Get(), TEXT("wlshaderide"));
		if (bRide && !bBot && Road)
		{
			LogLampRide();
		}
	}
	LampClock -= DeltaSeconds;
	if (LampClock <= 0.f || bFirst)
	{
		LampClock = !bBot ? 0.25f : bFirst ? FMath::FRandRange(0.f, 0.5f) : 0.5f; // the bots do not all look in the same frame
		const APlayerCameraManager* View = bBot ? UGameplayStatics::GetPlayerCameraManager(this, 0) : nullptr;
		const bool bNear = !View || FVector::DistSquared(View->GetCameraLocation(), GetActorLocation()) < FMath::Square(ShadeViewCm);
		const EReason Reason = LampReason(CurrentEdge, EdgeDistanceCm, GetActorLocation(), RoadForward(), bNear);
		bLampRoof = Reason == EReason::Roof;
		bLampShade = Reason == EReason::Shade;
	}
	const float Light = Brightness(WLDayNight::CurrentDay(), WLWeather::SunDim(), WLWeather::SkyGain(), bLampShade);
	const bool bOut = !Road || bStudioLit; // start map and garage
	const int32 Dev = DevLamps();
	bool bSwitched = bFirst && !bOut; // the log says how a ride starts
	if (bFirst || bOut || Dev >= 0)
	{
		LampSwitch.Snap(!bOut && (Dev >= 0 ? Dev > 0 : bLampRoof || Light < DarkBelow));
	}
	else
	{
		bSwitched = LampSwitch.Tick(DeltaSeconds, Light, bLampRoof);
	}
	if (bSwitched && !bBot)
	{
		UE_LOG(LogTemp, Display, TEXT("WL bike light: %s (%s) at %.2f km"), LampSwitch.bOn ? TEXT("on") : TEXT("off"),
			Name(bLampRoof ? EReason::Roof : bLampShade ? EReason::Shade : Light < DarkBelow ? EReason::Night : EReason::None),
			GetDistanceKm());
	}
	const float Power = LampSwitch.Power();
	if (!bBot && Power > 0.f && !LampBeam)
	{
		LampBeam = NewObject<USpotLightComponent>(this, TEXT("LampBeam"));
		LampBeam->SetInnerConeAngle(BeamInnerDeg);
		LampBeam->SetOuterConeAngle(BeamOuterDeg);
		LampBeam->SetAttenuationRadius(BeamRadiusCm);
		LampBeam->SetLightColor(FrontColor);
		LampBeam->SetSourceRadius(1.5f);
		LampRear = NewObject<USpotLightComponent>(this, TEXT("LampGlow"));
		LampRear->SetOuterConeAngle(RearOuterDeg);
		LampRear->SetAttenuationRadius(RearRadiusCm);
		LampRear->SetLightColor(RearColor);
		for (USpotLightComponent* Lamp : { LampBeam.Get(), LampRear.Get() })
		{
			// Lamp space: X to the side, -Y ahead (the meshes are turned by 90 degrees)
			const bool bFront = Lamp == LampBeam;
			Lamp->SetupAttachment(Lamps[bFront ? 0 : 1]);
			Lamp->SetRelativeLocation(FVector(0.f, -(bFront ? WLBikeContacts::LampFrontLens + BeamAheadCm : WLBikeContacts::LampRearLens - 1.f), 0.f));
			Lamp->SetRelativeRotation(FRotator(bFront ? BeamPitchDeg : RearPitchDeg, bFront ? -90.f : 90.f, 0.f));
			Lamp->SetMobility(EComponentMobility::Movable);
			Lamp->SetIntensityUnits(ELightUnits::Candelas);
			Lamp->SetIntensity(0.f);
			Lamp->SetCastShadows(false);
			Lamp->SetAffectGlobalIllumination(false); // as the street lamps: a light that moves all the time
			Lamp->RegisterComponent();
		}
	}
	if (LampBeam)
	{
		LampBeam->SetCastShadows(WLDetail::Get() >= 2); // from "Hoch" on; skips an unchanged value
	}
	if (Power == LampShown)
	{
		return;
	}
	LampShown = Power;
	for (int32 i = 0; i < 2; ++i)
	{
		Lamps[i]->SetVisibility(Power > 0.f);
		if (LampLenses[i])
		{
			LampLenses[i]->SetScalarParameterValue(TEXT("Glow"), Power * (i == 0 ? FrontGlow : RearGlow));
		}
	}
	if (LampBeam)
	{
		LampBeam->SetVisibility(Power > 0.f);
		LampBeam->SetIntensity(BeamCandela * Power);
		LampRear->SetVisibility(Power > 0.f);
		LampRear->SetIntensity(RearCandela * Power);
	}
}
