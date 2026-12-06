#include "WLAudio.h"

namespace WLAudio
{
	float WindGain(float SpeedKmh)
	{
		const float S = FMath::Clamp(SpeedKmh / 50.f, 0.f, 1.5f);
		return 0.30f * S * S;
	}

	float TireGain(WLPhysics::ESurface Surface, float SpeedKmh)
	{
		const float S = FMath::Clamp(SpeedKmh / 35.f, 0.f, 1.2f);
		float Belag = 0.18f; // asphalt
		if (Surface == WLPhysics::ESurface::Cobbles)
		{
			Belag = 0.55f;
		}
		else if (Surface == WLPhysics::ESurface::Gravel)
		{
			Belag = 0.75f;
		}
		else if (Surface == WLPhysics::ESurface::Sand)
		{
			Belag = 0.35f; // sand swallows the noise
		}
		else if (Surface == WLPhysics::ESurface::Snow)
		{
			Belag = 0.25f; // snow muffles it
		}
		else if (Surface == WLPhysics::ESurface::Grass)
		{
			Belag = 0.6f;
		}
		else if (Surface == WLPhysics::ESurface::Ice)
		{
			Belag = 0.3f; // hard and smooth: little noise, but a brighter hiss (TireK)
		}
		return 0.5f * Belag * S;
	}

	float ChainClicksPerSecond(float Cadence)
	{
		return FMath::Max(0.f, Cadence) / 60.f * 2.f;
	}

	float AmbienceGain(bool bCity, bool bJungle)
	{
		return bCity ? 0.22f : bJungle ? 0.16f : 0.08f;
	}

	float ChannelVolume(bool bSound, int32 Percent)
	{
		return bSound ? FMath::Clamp(Percent, 0, 100) / 100.f : 0.f;
	}

	int32 FMixer::Generate(float* OutAudio, int32 NumSamples, int32 Channels, int32 Rate)
	{
		Channels = FMath::Max(1, Channels);
		// AudioMixerSourceManager passes the interleaved floats, not the frames
		const int32 Frames = NumSamples / Channels;
		const float Dt = 1.f / FMath::Max(1, Rate);
		const float Wind = WindGain(SpeedKmh);
		const float Tire = TireGain(Surface, SpeedKmh);
		const float Amb = AmbienceGain(bCity, bJungle);
		const float ClickRate = ChainClicksPerSecond(Cadence);
		// corner frequency: wind whistles with speed, gravel sounds brighter than asphalt, sand and snow dull
		const float WindK = FMath::Clamp(0.02f + SpeedKmh / 500.f, 0.02f, 0.4f);
		const bool bDull = Surface == WLPhysics::ESurface::Sand || Surface == WLPhysics::ESurface::Snow;
		const float TireK = bDull ? 0.12f : Surface == WLPhysics::ESurface::Asphalt ? 0.09f
			: Surface == WLPhysics::ESurface::Cobbles ? 0.22f
			: Surface == WLPhysics::ESurface::Ice ? 0.55f : 0.38f;

		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			const float Noise = Random.FRandRange(-1.f, 1.f);
			WindLP += (Noise - WindLP) * WindK;
			TireLP += (Noise - TireLP) * TireK;
			float Sample = WindLP * Wind + TireLP * Tire;

			// chain: short click per link, decays at 40/s
			if (ClickRate > 0.f)
			{
				ChainTimer -= Dt;
				if (ChainTimer <= 0.f)
				{
					ChainTimer += 1.f / ClickRate;
					ChainEnv = 1.f;
				}
			}
			ChainEnv *= FMath::Exp(-Dt * 40.f);
			Sample += ChainEnv * 0.12f * Random.FRandRange(-1.f, 1.f);

			// ambience: low noise as a base bed
			AmbLP += (Noise - AmbLP) * 0.01f;
			Sample += AmbLP * Amb * 3.f;

			// city: a crowd swell every few seconds
			if (bCity)
			{
				CrowdTimer -= Dt;
				if (CrowdTimer <= 0.f)
				{
					CrowdTimer = 4.f + Random.FRandRange(0.f, 5.f);
					CrowdEnv = 1.f;
				}
				CrowdEnv *= FMath::Exp(-Dt * 1.5f);
				Sample += CrowdEnv * 0.10f * Random.FRandRange(-1.f, 1.f);
			}

			// jungle: bird call, a short gliding tone every few seconds
			if (bJungle)
			{
				if (BirdPhase >= 0.f)
				{
					BirdPhase += Dt;
					if (BirdPhase > 0.25f)
					{
						BirdPhase = -1.f;
						BirdTimer = 2.f + Random.FRandRange(0.f, 4.f);
					}
					else
					{
						const float Freq = 2200.f + 900.f * FMath::Sin(BirdPhase * 40.f);
						Sample += FMath::Sin(BirdPhase * UE_TWO_PI * Freq) * FMath::Sin(BirdPhase / 0.25f * UE_PI) * 0.04f;
					}
				}
				else
				{
					BirdTimer -= Dt;
					if (BirdTimer <= 0.f)
					{
						BirdPhase = 0.f;
					}
				}
			}

			Sample = FMath::Clamp(Sample, -1.f, 1.f);
			for (int32 Channel = 0; Channel < Channels; ++Channel)
			{
				OutAudio[Frame * Channels + Channel] = Sample;
			}
		}
		return Frames * Channels;
	}
}

bool UWLSynthComponent::Init(int32& InSampleRate)
{
	InSampleRate = 48000;
	Rate = InSampleRate;
	NumChannels = 2;
	return true;
}

void UWLSynthComponent::SetRideState(float InSpeedKmh, float InCadence, WLPhysics::ESurface InSurface, bool bInCity, bool bInJungle)
{
	Mixer.SpeedKmh = InSpeedKmh;
	Mixer.Cadence = InCadence;
	Mixer.Surface = InSurface;
	Mixer.bCity = bInCity;
	Mixer.bJungle = bInJungle;
}

int32 UWLSynthComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	return Mixer.Generate(OutAudio, NumSamples, NumChannels, Rate);
}
