#pragma once

#include "CoreMinimal.h"
#include "WLPhysics.h"
#include "Components/SynthComponent.h"
#include "WLAudio.generated.h"

// 10.3 Audio: wind from speed, tires from surface, chain from cadence. The ride sounds are synthesized; the music
// (56.3) and the worlds' ambience (108, WLAmbience.h) are recordings.
namespace WLAudio
{
	// Wind pressure rises with the square of speed and is capped from 75 km/h
	float WindGain(float SpeedKmh);

	// Tire roll: gravel loud, cobblestones medium, asphalt quiet
	float TireGain(WLPhysics::ESurface Surface, float SpeedKmh);

	// two chain links per crank revolution
	float ChainClicksPerSecond(float Cadence);

	// Volume of a channel 0..1 from "sound" and the 0–100 % slider
	float ChannelVolume(bool bSound, int32 Percent);

	// 56.3: the menu and ride music, imported by Scripts/import_music.py from Assets/Music
	inline constexpr const TCHAR* MusicPath = TEXT("/Game/Music/wattlands_intro.wattlands_intro");

	// State of the sound mix; without UObject so it can be checked directly in tests
	struct FMixer
	{
		float SpeedKmh = 0.f;
		float Cadence = 0.f;
		WLPhysics::ESurface Surface = WLPhysics::ESurface::Asphalt;

		// NumSamples are the interleaved floats (frames × channels); returns the same number
		int32 Generate(float* OutAudio, int32 NumSamples, int32 Channels, int32 Rate);

	private:
		FRandomStream Random{ 2024 };
		float WindLP = 0.f;  // low-pass state per sound source
		float TireLP = 0.f;
		float ChainEnv = 0.f; // envelope of the last chain noise
		float ChainTimer = 0.f;
	};
}

/**
 * The rider's own sounds: a tone generator without files. The game sets speed, cadence and
 * surface each frame; the audio thread reads them and mixes wind, tires and chain together.
 * ponytail: a mix of noise and clicks, no real sound design — enough for speed and surface sound.
 */
UCLASS()
class UWLSynthComponent : public USynthComponent
{
	GENERATED_BODY()

protected:
	virtual bool Init(int32& InSampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

public:
	// from the game thread each frame (plain floats, the audio thread reads them without a lock)
	void SetRideState(float InSpeedKmh, float InCadence, WLPhysics::ESurface InSurface);

private:
	int32 Rate = 48000; // sample rate from Init, for the envelopes
	WLAudio::FMixer Mixer;
};
