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
		TEXT("Station"), TEXT("Menu") })
	{
		TestTrue(*FString::Printf(TEXT("no falling particles in %s"), Map),
			WLParticles::FallForMap(Map) == WLParticles::EFall::None);
	}

	// 123.4: the Desert has its sand: veils on a calm day, streaks in the storm, nothing in the rain
	TestTrue(TEXT("desert sand"), WLParticles::FallForMap(TEXT("UEDPIE_0_Desert")) == WLParticles::EFall::Sand);
	TestEqual(TEXT("no streaks on a calm day"), WLParticles::Sandstorm(0).Streaks, 0);
	TestTrue(TEXT("but veils"), WLParticles::Sandstorm(1).VeilCmS > 0.f);
	TestTrue(TEXT("streaks in the storm"), WLParticles::Sandstorm(3).Streaks > 100);
	TestEqual(TEXT("wet sand does not fly"), WLParticles::Sandstorm(2).VeilCmS, 0.f);

	// Rates: nothing falls without a kind; the snow hangs in the world and has a count instead
	TestEqual(TEXT("no rate"), WLParticles::FallRate(WLParticles::EFall::None), 0.f);
	TestTrue(TEXT("117.2: only a few sparks in neon"), WLParticles::FallRate(WLParticles::EFall::Stars) <= 6.f);
	TestTrue(TEXT("stars have a rate"), WLParticles::FallRate(WLParticles::EFall::Stars) > 0.f);

	// 118.1: a little glitter in the sun, more under clouds, dense snowfall instead of rain, few flakes in fog
	TestTrue(TEXT("cloudy more than sunny"), WLParticles::Snowfall(1).Count > WLParticles::Snowfall(0).Count);
	TestTrue(TEXT("snowfall is the densest"), WLParticles::Snowfall(2).Count > WLParticles::Snowfall(1).Count);
	TestTrue(TEXT("and the only full drift"), WLParticles::Snowfall(2).Drift > WLParticles::Snowfall(1).Drift);
	TestEqual(TEXT("no drift in the sun"), WLParticles::Snowfall(0).Drift, 0.f);
	TestEqual(TEXT("no drift in fog"), WLParticles::Snowfall(3).Drift, 0.f);

	// The box moves over the flakes, not with them
	{
		const FVector Fall = WLParticles::Snowfall(1).Velocity;
		const FVector Seed(0.5, 0.5, 0.5), Base(100.0, -200.0, 50.0), Moved = Base + FVector(500.0, 0.0, 0.0);
		const FVector Before = Base + WLParticles::WrapLocal(Seed, 0.0, Fall, Base, 2400.0, 1000.0);
		const FVector After = Moved + WLParticles::WrapLocal(Seed, 0.0, Fall, Moved, 2400.0, 1000.0);
		TestTrue(TEXT("a flake stays where it is while the camera moves 5 m"), Before.Equals(After, 0.001));

		// The numbers of the rain before it shared this function (30 x 30 x 20 m, 1.3 / 0.6 / -9 m/s)
		const FVector Rain(130.0, 60.0, -900.0), At(12345.0, -6789.0, 321.0);
		const FVector Seeds[] = { FVector(0.1, 0.2, 0.3), FVector(0.5, 0.9, 0.7), FVector(0.99, 0.01, 0.6) };
		const FVector Wanted[] = { FVector(-602.500, 324.000, 1354.000), FVector(597.500, -576.000, 154.000), FVector(-932.500, -246.000, -46.000) };
		for (int32 i = 0; i < 3; ++i)
		{
			const FVector Drop = WLParticles::WrapLocal(Seeds[i], 7.25, Rain, At, 3000.0, 2000.0);
			TestTrue(*FString::Printf(TEXT("rain drop %d where it was"), i), Drop.Equals(Wanted[i], 0.001));
			for (double Time : { 0.0, 3.7, 1000.0 })
			{
				const FVector Flake = WLParticles::WrapLocal(Seeds[i], Time, Fall, At, 2400.0, 1000.0);
				TestTrue(TEXT("inside the box"), FMath::Abs(Flake.X) <= 1200.0 && FMath::Abs(Flake.Y) <= 1200.0
					&& Flake.Z >= -200.0 && Flake.Z <= 800.0);
			}
		}
	}

	// 107.2: the quads look at the camera, a streak keeps its direction exactly
	const FVector Along = FVector(3.f, 0.f, -9.f).GetSafeNormal();
	const FQuat Streak = WLParticles::FaceCamera(FVector::ZeroVector, FVector(500.f, 200.f, 50.f), Along);
	TestTrue(TEXT("streak lies along its fall"), Streak.GetAxisX().Equals(Along, 0.001));
	TestTrue(TEXT("streak turns its face to the camera"), (Streak.GetAxisZ() | FVector(500.f, 200.f, 50.f)) > 0.f);
	TestTrue(TEXT("puff faces the camera"),
		WLParticles::FaceCamera(FVector::ZeroVector, FVector(0.f, 100.f, 0.f)).GetAxisZ().Equals(FVector::YAxisVector, 0.001));
	TestEqual(TEXT("puff starts invisible"), WLParticles::LifeFade(0.f), 0.f);
	TestEqual(TEXT("puff ends invisible"), WLParticles::LifeFade(1.f), 0.f);
	TestTrue(TEXT("and shows in between"), WLParticles::LifeFade(0.2f) > 0.7f);

	// 52.1: a flake right in front of the camera would fill the frame
	TestEqual(TEXT("flake at the lens is invisible"), WLParticles::NearCameraScale(10.f), 0.f);
	TestEqual(TEXT("flake at 30 cm starts to show"), WLParticles::NearCameraScale(30.f), 0.f);
	TestEqual(TEXT("flake from 2 m on at full size"), WLParticles::NearCameraScale(200.f), 1.f);
	TestEqual(TEXT("flake at 1 m, quarter"), WLParticles::NearCameraScale(115.f), 0.25f);
	TestTrue(TEXT("flake grows with distance"),
		WLParticles::NearCameraScale(60.f) < WLParticles::NearCameraScale(120.f)
		&& WLParticles::NearCameraScale(120.f) < WLParticles::NearCameraScale(180.f));

	// The assets behind the sets: without them nothing falls and only the log says so
	for (const TCHAR* Material : { TEXT("MI_Particle_Snow"), TEXT("MI_Particle_Drift"), TEXT("MI_Particle_Star"), TEXT("MI_Particle_Rain"), TEXT("MI_Particle_Splash") })
	{
		TestNotNull(*FString::Printf(TEXT("%s exists (Scripts/setup_materials.py)"), Material),
			LoadObject<UMaterialInterface>(nullptr,
				*FString::Printf(TEXT("/Game/Materials/%s.%s"), Material, Material)));
	}
	return true;
}

#endif
