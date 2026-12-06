#include "WLAudio.h"
#include "Misc/AutomationTest.h"
#include "Sound/SoundWave.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAudioTest, "Wattlands.Audio.Mix",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAudioTest::RunTest(const FString& Parameters)
{
	using WLPhysics::ESurface;

	// Wind: silent at standstill, louder with speed, capped at the top
	TestEqual(TEXT("wind at 0"), WLAudio::WindGain(0.f), 0.f);
	TestTrue(TEXT("wind increases"), WLAudio::WindGain(35.f) > WLAudio::WindGain(20.f));
	TestTrue(TEXT("wind capped"), WLAudio::WindGain(200.f) <= 0.30f * 1.5f * 1.5f + 0.001f);

	// Tires: gravel louder than cobbles, which is louder than asphalt; silent at standstill
	TestTrue(TEXT("gravel > cobbles"), WLAudio::TireGain(ESurface::Gravel, 30.f) > WLAudio::TireGain(ESurface::Cobbles, 30.f));
	TestTrue(TEXT("cobbles > asphalt"), WLAudio::TireGain(ESurface::Cobbles, 30.f) > WLAudio::TireGain(ESurface::Asphalt, 30.f));
	TestEqual(TEXT("tires at standstill"), WLAudio::TireGain(ESurface::Gravel, 0.f), 0.f);

	// Chain: two links per crank revolution
	TestEqual(TEXT("chain 60/min"), WLAudio::ChainClicksPerSecond(60.f), 2.f);
	TestEqual(TEXT("chain at standstill"), WLAudio::ChainClicksPerSecond(0.f), 0.f);

	// Ambience: city busiest, jungle medium, open route quietest
	TestTrue(TEXT("city > jungle"), WLAudio::AmbienceGain(true, false) > WLAudio::AmbienceGain(false, true));
	TestTrue(TEXT("jungle > countryside"), WLAudio::AmbienceGain(false, true) > WLAudio::AmbienceGain(false, false));

	// Buffer limit: NumSamples are interleaved floats (frames × channels), not frames.
	// A guard behind the buffer reveals an overflow.
	for (int32 Channels = 1; Channels <= 2; ++Channels)
	{
		constexpr int32 NumSamples = 512;
		TArray<float> Buffer;
		Buffer.Init(0.f, NumSamples + 1);
		Buffer[NumSamples] = 1234.5f; // guard

		WLAudio::FMixer Mixer;
		Mixer.SpeedKmh = 30.f;
		Mixer.Cadence = 85.f;
		Mixer.Surface = ESurface::Gravel;
		const int32 Written = Mixer.Generate(Buffer.GetData(), NumSamples, Channels, 48000);

		TestEqual(FString::Printf(TEXT("%d channels: return value"), Channels), Written, NumSamples);
		TestEqual(FString::Printf(TEXT("%d channels: guard intact"), Channels), Buffer[NumSamples], 1234.5f);
		float Peak = 0.f;
		for (int32 i = 0; i < NumSamples; ++i)
		{
			Peak = FMath::Max(Peak, FMath::Abs(Buffer[i]));
		}
		TestTrue(FString::Printf(TEXT("%d channels: audible"), Channels), Peak > 0.001f);
	}
	// Volume per channel: "Sound: Off" is always silent, 0–100 % becomes 0..1
	TestEqual(TEXT("sound off"), WLAudio::ChannelVolume(false, 80), 0.f);
	TestEqual(TEXT("channel 0 %"), WLAudio::ChannelVolume(true, 0), 0.f);
	TestEqual(TEXT("channel 50 %"), WLAudio::ChannelVolume(true, 50), 0.5f);
	TestEqual(TEXT("channel above 100 %"), WLAudio::ChannelVolume(true, 150), 1.f);

	return true;
}

// 56.3: the recorded music is imported, loops and is the 3:19 recording; its own test, so a fresh clone
// without the import does not hide a mixer regression in Wattlands.Audio.Mix
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAudioMusicTest, "Wattlands.Audio.Music",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAudioMusicTest::RunTest(const FString& Parameters)
{
	const USoundWave* Track = LoadObject<USoundWave>(nullptr, WLAudio::MusicPath);
	if (!TestNotNull(TEXT("music asset imported (Scripts/import_music.py)"), Track))
	{
		return false;
	}
	TestTrue(TEXT("music loops"), Track->bLooping);
	TestTrue(FString::Printf(TEXT("music is the recording (%.1f s)"), Track->Duration), Track->Duration > 190.f && Track->Duration < 210.f);
	TestTrue(TEXT("music keeps its place when silent"), Track->VirtualizationMode == EVirtualizationMode::PlayWhenSilent);
	return true;
}

#endif
