#include "WLParticles.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLParticlesTest, "Wattlands.Particles.RatesAndFall",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLParticlesTest::RunTest(const FString& Parameters)
{
	// Dust only from walking speed, then more with speed and capped
	TestEqual(TEXT("dust at standstill"), WLParticles::DustRate(0.f), 0.f);
	TestEqual(TEXT("dust at walking pace"), WLParticles::DustRate(8.f), 0.f);
	TestTrue(TEXT("dust increases"), WLParticles::DustRate(30.f) > WLParticles::DustRate(15.f));
	TestTrue(TEXT("dust capped"), WLParticles::DustRate(200.f) <= 35.f);

	// 43.6: snow in the ice world, glowing stars in neon, nothing elsewhere; 82.4: the jungle falls nothing
	TestTrue(TEXT("ice snow"), WLParticles::FallForMap(TEXT("Ice")) == WLParticles::EFall::Snow);
	TestTrue(TEXT("neon stars"), WLParticles::FallForMap(TEXT("Neon")) == WLParticles::EFall::Stars);
	for (const TCHAR* Map : { TEXT("Jungle"), TEXT("City"), TEXT("Alps"), TEXT("Coast"), TEXT("Villages"),
		TEXT("Desert"), TEXT("Station"), TEXT("Menu") })
	{
		TestTrue(*FString::Printf(TEXT("no falling particles in %s"), Map),
			WLParticles::FallForMap(Map) == WLParticles::EFall::None);
	}

	// Rates: nothing falls without a kind, snow is the dense one
	TestEqual(TEXT("no rate"), WLParticles::FallRate(WLParticles::EFall::None), 0.f);
	TestTrue(TEXT("snow denser than stars"),
		WLParticles::FallRate(WLParticles::EFall::Snow) > WLParticles::FallRate(WLParticles::EFall::Stars));

	// 52.1: a snow cube right in front of the camera would fill the frame as a white square
	TestEqual(TEXT("flake at the lens is invisible"), WLParticles::NearCameraScale(10.f), 0.f);
	TestEqual(TEXT("flake at 30 cm starts to show"), WLParticles::NearCameraScale(30.f), 0.f);
	TestEqual(TEXT("flake from 2 m on at full size"), WLParticles::NearCameraScale(200.f), 1.f);
	TestEqual(TEXT("flake at 1 m, quarter"), WLParticles::NearCameraScale(115.f), 0.25f);
	TestTrue(TEXT("flake grows with distance"),
		WLParticles::NearCameraScale(60.f) < WLParticles::NearCameraScale(120.f)
		&& WLParticles::NearCameraScale(120.f) < WLParticles::NearCameraScale(180.f));

	// The assets behind the sets: without them the game falls cubes and only the log says so
	for (const TCHAR* Material : { TEXT("MI_Particle_Snow"), TEXT("MI_Particle_Star") })
	{
		TestNotNull(*FString::Printf(TEXT("%s exists (Scripts/setup_materials.py)"), Material),
			LoadObject<UMaterialInterface>(nullptr,
				*FString::Printf(TEXT("/Game/Materials/%s.%s"), Material, Material)));
	}
	return true;
}

#endif
