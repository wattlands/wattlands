#include "WLTracks.h"
#include "WLSoftGround.h"
#include "WLPhysics.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTracksTest, "Wattlands.Tracks.Fade",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTracksTest::RunTest(const FString& Parameters)
{
	// 23.9: a fresh segment is opaque, half its life half faded, after its life gone (and it stays gone)
	TestEqual(TEXT("fresh"), WLTracks::Fade(0.f), 1.f, 0.001f);
	TestEqual(TEXT("half"), WLTracks::Fade(WLTracks::LifeSeconds * 0.5f), 0.5f, 0.001f);
	TestEqual(TEXT("dead"), WLTracks::Fade(WLTracks::LifeSeconds), 0.f, 0.001f);
	TestEqual(TEXT("stays gone"), WLTracks::Fade(WLTracks::LifeSeconds * 3.f), 0.f, 0.001f);
	TestEqual(TEXT("negative age"), WLTracks::Fade(-1.f), 1.f, 0.001f);

	using WLPhysics::ESurface;
	// Only soft ground takes a track; asphalt and cobbles stay clean
	TestFalse(TEXT("asphalt"), WLPhysics::IsSoft(ESurface::Asphalt));
	TestFalse(TEXT("cobbles"), WLPhysics::IsSoft(ESurface::Cobbles));
	TestTrue(TEXT("gravel"), WLPhysics::IsSoft(ESurface::Gravel));
	TestTrue(TEXT("sand"), WLPhysics::IsSoft(ESurface::Sand));
	TestTrue(TEXT("snow"), WLPhysics::IsSoft(ESurface::Snow));
	TestTrue(TEXT("grass"), WLPhysics::IsSoft(ESurface::Grass));
	TestTrue(TEXT("ice"), WLPhysics::IsSoft(ESurface::Ice));
	// Sand, grass and snow roll harder than asphalt; ice is smooth and rolls easier
	TestTrue(TEXT("sand slower than asphalt"), WLPhysics::Crr(ESurface::Sand) > WLPhysics::Crr(ESurface::Asphalt));
	TestTrue(TEXT("grass slower than snow"), WLPhysics::Crr(ESurface::Grass) > WLPhysics::Crr(ESurface::Snow));
	TestTrue(TEXT("ice rolls easier than snow"), WLPhysics::Crr(ESurface::Ice) < WLPhysics::Crr(ESurface::Snow));

	// The soft stretches: inside the zone the world's ground, outside it asphalt again
	TestTrue(TEXT("desert sand"), WLSoftGround::SurfaceAt(TEXT("UEDPIE_0_Desert"), ESurface::Asphalt, 0.02f) == ESurface::Sand);
	TestTrue(TEXT("ice snow"), WLSoftGround::SurfaceAt(TEXT("Ice"), ESurface::Asphalt, 0.02f) == ESurface::Snow);
	TestTrue(TEXT("ice sheet after the snow"), WLSoftGround::SurfaceAt(TEXT("Ice"), ESurface::Asphalt, 0.04f) == ESurface::Ice);
	TestTrue(TEXT("ice after both"), WLSoftGround::SurfaceAt(TEXT("Ice"), ESurface::Asphalt, 0.06f) == ESurface::Asphalt);
	TestTrue(TEXT("second ice sheet by the lake"), WLSoftGround::SurfaceAt(TEXT("Ice"), ESurface::Asphalt, 0.92f) == ESurface::Ice);
	TestTrue(TEXT("asphalt before the finish"), WLSoftGround::SurfaceAt(TEXT("Ice"), ESurface::Asphalt, 0.95f) == ESurface::Asphalt);
	TestTrue(TEXT("villages grass"), WLSoftGround::SurfaceAt(TEXT("Villages"), ESurface::Asphalt, 0.02f) == ESurface::Grass);
	TestTrue(TEXT("alps stays asphalt"), WLSoftGround::SurfaceAt(TEXT("Alps"), ESurface::Asphalt, 0.02f) == ESurface::Asphalt);
	TestTrue(TEXT("before the zone"), WLSoftGround::SurfaceAt(TEXT("Desert"), ESurface::Asphalt, 0.005f) == ESurface::Asphalt);
	TestTrue(TEXT("after the zone"), WLSoftGround::SurfaceAt(TEXT("Desert"), ESurface::Asphalt, 0.05f) == ESurface::Asphalt);
	// The gravel trail keeps its own surface inside a soft stretch
	TestTrue(TEXT("trail keeps gravel"), WLSoftGround::SurfaceAt(TEXT("Desert"), ESurface::Gravel, 0.02f) == ESurface::Gravel);
	return true;
}

#endif
