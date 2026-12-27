#include "WLAmbience.h"

#include "WLWorlds.h"
#include "AudioDevice.h"
#include "Engine/World.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"

namespace WLAmbience
{
	FGains Mix(const FSetting& Scene)
	{
		FGains Gains(InPlace, 0.f);
		const auto Set = [&Gains](ELoop Loop, float Gain) { Gains[static_cast<int32>(Loop)] = Gain; };
		const auto Is = [&Scene](const TCHAR* Map) { return Scene.Map.Contains(Map); };
		if (Scene.Map.IsEmpty() || Scene.Map == WLStartMap)
		{
			return Gains; // the start map is only the menu
		}
		const float Night = FMath::Clamp(Scene.Night, 0.f, 1.f);
		const float Day = 1.f - Night;
		const float Insects = Scene.bRain || Scene.bWinter ? 0.f : 1.f;
		const float Life = (Scene.bRain ? 0.4f : 1.f) * (Scene.bWinter ? 0.15f : 1.f); // birds and beasts
		const float Herd = Scene.bWinter ? 0.f : Scene.bRain ? 0.5f : 1.f;              // the cows are in the barn in winter
		const float RoofFactor = Scene.bRoof ? RoofGain : 1.f;

		if (Is(TEXT("Station")))
		{
			Set(ELoop::Station, 0.7f * (Scene.bRoof ? StationTubeGain : 1.f)); // no weather, no day
			return Gains;
		}
		if (Is(TEXT("Jungle")))
		{
			Set(ELoop::JungleDay, 0.8f * Day * Life);
			Set(ELoop::JungleNight, 0.7f * Night * Life);
		}
		else if (Is(TEXT("City")))
		{
			Set(ELoop::City, 0.8f * Day + 0.5f * Night);
		}
		else if (Is(TEXT("Neon")))
		{
			Set(ELoop::City, 0.3f); // 117.4: a little less for the places
			Set(ELoop::Neon, 0.4f);
		}
		else if (Is(TEXT("Alps")) || Is(TEXT("Stelvio")) || Is(TEXT("Sella")))
		{
			Set(ELoop::MountainWind, 0.7f);
			Set(ELoop::Cowbells, 0.35f * Day * Herd);
		}
		else if (Is(TEXT("Coast")))
		{
			Set(ELoop::DesertWind, 0.2f);
			Set(ELoop::Cicadas, 0.4f * Day * Insects);
			Set(ELoop::Crickets, 0.4f * Night * Insects);
		}
		else if (Is(TEXT("Desert")))
		{
			Set(ELoop::DesertWind, Scene.bStorm ? 1.f : 0.8f * Day + 0.45f * Night); // 123.4
		}
		else if (Is(TEXT("Ice")))
		{
			Set(ELoop::IceWind, 0.7f);
		}
		else // the villages, and open country for a world nobody wrote a bed for
		{
			Set(ELoop::DesertWind, 0.15f);
			Set(ELoop::Birds, 0.6f * Day * Life);
			Set(ELoop::Crickets, 0.5f * Night * Insects);
			Set(ELoop::Farm, Is(TEXT("Villages")) ? 0.3f * Day * (Scene.bRain ? 0.5f : 1.f) : 0.f);
		}
		Set(ELoop::Rain, Scene.bRain ? 0.8f : 0.f);
		for (float& Gain : Gains)
		{
			Gain *= RoofFactor;
		}
		return Gains;
	}
}

UAudioComponent* UWLAmbienceComponent::Player(int32 Loop)
{
	Players.SetNum(WLAmbience::NumLoops);
	if (Players[Loop] || (Missing & (1u << Loop)))
	{
		return Players[Loop];
	}
	// ponytail: loaded on the game thread when first heard (streamed audio, a few ms); an async load if it hitches
	USoundWave* Wave = LoadObject<USoundWave>(nullptr, *WLAmbience::AssetPath(Loop));
	if (!Wave)
	{
		Missing |= 1u << Loop;
		UE_LOG(LogTemp, Warning, TEXT("WL ambience: %s missing, run Scripts/import_music.py"), *WLAmbience::AssetPath(Loop));
		return nullptr;
	}
	UAudioComponent* Audio = NewObject<UAudioComponent>(this);
	Audio->bAutoActivate = false;
	Audio->SetSound(Wave);
	Audio->bAllowSpatialization = Loop >= WLAmbience::FirstPlace;
	if (Loop >= WLAmbience::FirstPlace)
	{
		const WLAmbience::FPlaceDef& Def = WLAmbience::PlaceDef(Loop);
		Audio->SetUsingAbsoluteLocation(true); // the place stays put while the bike it hangs on rides past
		Audio->bOverrideAttenuation = true;
		FSoundAttenuationSettings& Attenuation = Audio->AttenuationOverrides;
		Attenuation.bAttenuate = true;
		Attenuation.bSpatialize = true;
		Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		Attenuation.dBAttenuationAtMax = -40.f;
		Attenuation.AttenuationShapeExtents = FVector(Def.NearCm, 0.f, 0.f);
		Attenuation.FalloffDistance = Def.FarCm - Def.NearCm;
		// Close by it comes from all around: the middle of a crowd on both kerbs lies on the rider and would hop
		// from ear to ear
		Attenuation.NonSpatializedRadiusStart = Def.NearCm;
		Attenuation.NonSpatializedRadiusEnd = Def.NearCm * 0.3f;
	}
	Audio->SetupAttachment(this);
	Audio->RegisterComponent();
	Players[Loop] = Audio;
	return Audio;
}

void UWLAmbienceComponent::Update(float DeltaSeconds, float Volume,
	TFunctionRef<void(WLAmbience::FSetting&, TArray<WLAmbience::FPlace>&)> Refresh)
{
	using namespace WLAmbience;
	RefreshIn -= DeltaSeconds;
	if (RefreshIn <= 0.f)
	{
		RefreshIn = 0.25f;
		FSetting Scene;
		TArray<FPlace> Places;
		Refresh(Scene, Places);
		bRoof = Scene.bRoof;
		const FGains Bed = Mix(Scene);
		for (int32 i = 0; i < NumLoops; ++i)
		{
			Target[i] = Bed[i];
		}
		for (const FPlace& Near : Places)
		{
			const int32 i = static_cast<int32>(Near.Loop);
			Target[i] = PlaceDef(i).Gain * Near.Gain * (Scene.bRoof ? RoofGain : 1.f);
			PlaceAt[i] = Near.Location;
		}
		// One line whenever a loop comes or goes: how a silent run shows what would be heard
		uint32 Loops = 0;
		FString Text;
		for (int32 i = 0; i < NumLoops; ++i)
		{
			if (Target[i] > 0.02f)
			{
				Loops |= 1u << i;
				Text += FString::Printf(TEXT("%s%s %.2f"), Text.IsEmpty() ? TEXT("") : TEXT(", "), Name(i), Target[i]);
				if (i >= FirstPlace)
				{
					Text += FString::Printf(TEXT(" at %.0f m"), FVector::Dist(PlaceAt[i], GetComponentLocation()) / 100.f);
				}
			}
		}
		if (Loops != LoggedLoops || bRoof != bLoggedRoof)
		{
			LoggedLoops = Loops;
			bLoggedRoof = bRoof;
			UE_LOG(LogTemp, Display, TEXT("WL ambience: %s, night %.2f%s%s%s: %s"), *Scene.Map, Scene.Night,
				Scene.bRain ? TEXT(", rain") : TEXT(""), Scene.bWinter ? TEXT(", winter") : TEXT(""),
				bRoof ? TEXT(", roof") : TEXT(""), Text.IsEmpty() ? TEXT("silent") : *Text);
		}
	}

	const bool bAudible = GetWorld()->GetAudioDevice().IsValid(); // not with -nosound: only the log line then
	Roof = FMath::FInterpConstantTo(Roof, bRoof ? 1.f : 0.f, DeltaSeconds, 2.f);
	for (int32 i = 0; i < NumLoops; ++i)
	{
		Step(i, Level[i], Target[i], Place[i], PlaceAt[i], DeltaSeconds);
		if (!bAudible)
		{
			continue;
		}
		if (Level[i] <= 0.f)
		{
			if (Players.IsValidIndex(i) && Players[i] && Players[i]->IsPlaying())
			{
				Players[i]->Stop();
			}
			continue;
		}
		UAudioComponent* Audio = Player(i);
		if (!Audio)
		{
			continue;
		}
		Audio->SetVolumeMultiplier(Level[i] * Volume);
		if (i >= FirstPlace)
		{
			Audio->SetWorldLocation(Place[i]);
		}
		Audio->SetLowPassFilterEnabled(Roof > 0.f);
		Audio->SetLowPassFilterFrequency(FMath::Lerp(16000.f, 900.f, FMath::Sqrt(Roof)));
		if (!Audio->IsPlaying())
		{
			// anywhere in the loop, so a ride does not always open with the same cock-crow
			Audio->Play(FMath::FRandRange(0.f, FMath::Max(Audio->Sound->Duration - 1.f, 0.f)));
		}
	}
}
