#include "WLPhysics.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLIceTest, "Wattlands.Ice.Grip",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLIceTest::RunTest(const FString& Parameters)
{
	using WLPhysics::ESurface;
	// 23.4: grip falls from dry asphalt over the rough surfaces down to ice; nothing is fully slippery
	TestEqual(TEXT("asphalt grips fully"), WLPhysics::Grip(ESurface::Asphalt), 1.f, 0.001f);
	TestTrue(TEXT("cobbles grip less"), WLPhysics::Grip(ESurface::Cobbles) < WLPhysics::Grip(ESurface::Asphalt));
	TestTrue(TEXT("gravel grips less than cobbles"), WLPhysics::Grip(ESurface::Gravel) < WLPhysics::Grip(ESurface::Cobbles));
	TestTrue(TEXT("grass grips less than gravel"), WLPhysics::Grip(ESurface::Grass) < WLPhysics::Grip(ESurface::Gravel));
	TestTrue(TEXT("snow grips less than grass"), WLPhysics::Grip(ESurface::Snow) < WLPhysics::Grip(ESurface::Grass));
	TestTrue(TEXT("ice grips least"), WLPhysics::Grip(ESurface::Ice) < WLPhysics::Grip(ESurface::Snow));
	TestTrue(TEXT("ice still grips a little"), WLPhysics::Grip(ESurface::Ice) > 0.1f);

	// The same corner allows far less speed on ice: the limit scales with the square root of the grip.
	// 50 m radius on asphalt = 54 km/h, on ice with a quarter of the lateral force half of that
	const float R50 = 0.02f;
	TestNearlyEqual(TEXT("asphalt corner"), WLPhysics::CurveSpeedLimit(R50) * 3.6f, 54.f, 0.2f);
	TestNearlyEqual(TEXT("ice corner"), WLPhysics::CurveSpeedLimit(R50, 4.5f * WLPhysics::Grip(ESurface::Ice)) * 3.6f, 27.f, 0.2f);
	TestTrue(TEXT("ice brakes earlier than gravel"),
		WLPhysics::CurveSpeedLimit(R50, 4.5f * WLPhysics::Grip(ESurface::Ice))
			< WLPhysics::CurveSpeedLimit(R50, 4.5f * WLPhysics::Grip(ESurface::Gravel)));
	return true;
}

#endif
