#include "WLBleParse.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleIndoorBikeTest, "Wattlands.Ble.IndoorBike",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleIndoorBikeTest::RunTest(const FString& Parameters)
{
	// Flags 0x45: instantaneous speed missing (bit 0 set), cadence (bit 2) and power (bit 6)
	const uint8 Data[] = { 0x45, 0x00, 0xB4, 0x00, 0xFA, 0x00 };
	const WLBleParse::FIndoorBike Bike = WLBleParse::IndoorBikeData(Data, UE_ARRAY_COUNT(Data));
	TestEqual(TEXT("Power"), Bike.Watts, 250.f);
	TestTrue(TEXT("power present"), Bike.bHasWatts);
	TestEqual(TEXT("cadence 0.5 rpm"), Bike.Cadence, 90.f);
	TestFalse(TEXT("no heart rate in packet"), Bike.bHasHeartRate);

	// Without bit 0 the instantaneous speed comes first
	const uint8 Speed[] = { 0x40, 0x00, 0x2C, 0x01, 0x64, 0x00 };
	const WLBleParse::FIndoorBike Fast = WLBleParse::IndoorBikeData(Speed, UE_ARRAY_COUNT(Speed));
	TestEqual(TEXT("power after speed"), Fast.Watts, 100.f);

	// Truncated power field: no value instead of a zero
	const uint8 Cut[] = { 0x40, 0x00, 0x2C };
	TestFalse(TEXT("truncated power"), WLBleParse::IndoorBikeData(Cut, UE_ARRAY_COUNT(Cut)).bHasWatts);
	TestFalse(TEXT("empty packet"), WLBleParse::IndoorBikeData(nullptr, 0).bHasWatts);

	// Negative power is not clamped (the trainer delivers it that way)
	const uint8 Negative[] = { 0x41, 0x00, 0xF6, 0xFF };
	TestEqual(TEXT("negative power"), WLBleParse::IndoorBikeData(Negative, UE_ARRAY_COUNT(Negative)).Watts, -10.f);

	// Heart rate field bit 9
	const uint8 WithPulse[] = { 0x41, 0x02, 0xFA, 0x00, 0x8C };
	const WLBleParse::FIndoorBike Pulse = WLBleParse::IndoorBikeData(WithPulse, UE_ARRAY_COUNT(WithPulse));
	TestEqual(TEXT("Heart rate"), Pulse.HeartRate, 140.f);
	TestTrue(TEXT("heart rate present"), Pulse.bHasHeartRate);

	// 98.4: a trainer without its own pulse sends 0 in the field; that must not overwrite the strap
	const uint8 ZeroPulse[] = { 0x41, 0x02, 0xFA, 0x00, 0x00 };
	TestFalse(TEXT("pulse 0 is no measurement"), WLBleParse::IndoorBikeData(ZeroPulse, UE_ARRAY_COUNT(ZeroPulse)).bHasHeartRate);

	// 98.4: a broken packet must not become a lasting power record; ceilings as in the UDP path
	const uint8 Huge[] = { 0x41, 0x02, 0xFF, 0x7F, 0xFF };
	const WLBleParse::FIndoorBike Wild = WLBleParse::IndoorBikeData(Huge, UE_ARRAY_COUNT(Huge));
	TestEqual(TEXT("power ceiling"), Wild.Watts, WLBleParse::MaxWatts);
	TestEqual(TEXT("pulse ceiling"), Wild.HeartRate, WLBleParse::MaxHeartRate);
	const uint8 HugePower[] = { 0x00, 0x00, 0xFF, 0x7F };
	WLBleParse::FCrank Crank;
	TestEqual(TEXT("cycling power ceiling"), WLBleParse::CyclingPower(HugePower, UE_ARRAY_COUNT(HugePower), Crank).Watts, WLBleParse::MaxWatts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleHeartRateTest, "Wattlands.Ble.HeartRate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleHeartRateTest::RunTest(const FString& Parameters)
{
	const uint8 Short[] = { 0x00, 72 };
	TestEqual(TEXT("8 Bit"), WLBleParse::HeartRate(Short, UE_ARRAY_COUNT(Short)), 72.f);
	const uint8 Long[] = { 0x01, 0xB4, 0x00 };
	TestEqual(TEXT("16 Bit"), WLBleParse::HeartRate(Long, UE_ARRAY_COUNT(Long)), 180.f);
	// 98.4: 300 bpm is a broken packet; clamped like the UDP path
	const uint8 Wild[] = { 0x01, 0x2C, 0x01 };
	TestEqual(TEXT("pulse ceiling"), WLBleParse::HeartRate(Wild, UE_ARRAY_COUNT(Wild)), WLBleParse::MaxHeartRate);
	const uint8 Cut[] = { 0x01, 0x2C };
	TestEqual(TEXT("truncated"), WLBleParse::HeartRate(Cut, UE_ARRAY_COUNT(Cut)), 0.f);
	TestEqual(TEXT("empty"), WLBleParse::HeartRate(nullptr, 0), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleCrankTest, "Wattlands.Ble.Crank",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleCrankTest::RunTest(const FString& Parameters)
{
	// Cycling power, flags 0x20 = crank field, power 250
	const uint8 Power[] = { 0x20, 0x00, 0xFA, 0x00, 10, 0x00, 0x00, 0x04 };
	WLBleParse::FCrank Crank;
	float Cadence = 0.f;
	WLBleParse::FIndoorBike First = WLBleParse::CyclingPower(Power, UE_ARRAY_COUNT(Power), Crank);
	TestEqual(TEXT("Power"), First.Watts, 250.f);
	TestFalse(TEXT("first event has no cadence"), First.bHasCadence);

	// one revolution in one second
	const uint8 Power2[] = { 0x20, 0x00, 0xF4, 0x01, 11, 0x00, 0x00, 0x08 };
	const WLBleParse::FIndoorBike Second = WLBleParse::CyclingPower(Power2, UE_ARRAY_COUNT(Power2), Crank);
	TestTrue(TEXT("cadence on the second event"), Second.bHasCadence);
	TestEqual(TEXT("60 rpm"), Second.Cadence, 60.f);

	// same event time: no new value, no division by 0
	TestFalse(TEXT("repeated time"), WLBleParse::CadenceFromCrank(11, 2048, Crank, Cadence));

	// counter overflow: 65535 -> 1 is two revolutions, time 0 -> 1024 is one second
	WLBleParse::FCrank Wrap;
	WLBleParse::CadenceFromCrank(0xFFFE, 0xFC00, Wrap, Cadence);
	const bool bWrapped = WLBleParse::CadenceFromCrank(0, 0, Wrap, Cadence);
	TestTrue(TEXT("overflow yields a value"), bWrapped);
	TestEqual(TEXT("two revolutions per second"), Cadence, 120.f);

	// absurdly short event time (one tick) stays within the display limit
	WLBleParse::FCrank Fast;
	WLBleParse::CadenceFromCrank(0, 0, Fast, Cadence);
	TestTrue(TEXT("one tick yields a value"), WLBleParse::CadenceFromCrank(5, 1, Fast, Cadence));
	TestEqual(TEXT("clamped to 250"), Cadence, 250.f);

	// no crank field, no cadence
	const uint8 NoCrank[] = { 0x00, 0x00, 0xFA, 0x00 };
	TestFalse(TEXT("no crank field"), WLBleParse::CyclingPower(NoCrank, UE_ARRAY_COUNT(NoCrank), Crank).bHasCadence);
	TestFalse(TEXT("truncated"), WLBleParse::CyclingPower(NoCrank, 3, Crank).bHasWatts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleSpeedCadenceTest, "Wattlands.Ble.SpeedCadence",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleSpeedCadenceTest::RunTest(const FString& Parameters)
{
	// Flags 0x03: wheel and crank field; wheel 100 revolutions, 2 s, crank 10, 1024 (1 s)
	const uint8 Both[] = { 0x03, 0x64, 0x00, 0x00, 0x00, 0x00, 0x08, 10, 0x00, 0x00, 0x04 };
	WLBleParse::FCrank Crank;
	TestFalse(TEXT("first event"), WLBleParse::SpeedCadence(Both, UE_ARRAY_COUNT(Both), Crank).bHasCadence);

	// one revolution in one second
	const uint8 Both2[] = { 0x03, 0x64, 0x00, 0x00, 0x00, 0x00, 0x08, 11, 0x00, 0x00, 0x08 };
	const WLBleParse::FIndoorBike Second = WLBleParse::SpeedCadence(Both2, UE_ARRAY_COUNT(Both2), Crank);
	TestTrue(TEXT("Cadence"), Second.bHasCadence);
	TestEqual(TEXT("60 rpm"), Second.Cadence, 60.f);

	// wheel field only: no cadence, but no error either
	const uint8 WheelOnly[] = { 0x01, 0x64, 0x00, 0x00, 0x00, 0x00, 0x08 };
	WLBleParse::FCrank Fresh;
	TestFalse(TEXT("without crank field"), WLBleParse::SpeedCadence(WheelOnly, UE_ARRAY_COUNT(WheelOnly), Fresh).bHasCadence);

	// truncated crank field
	const uint8 Cut[] = { 0x02, 10, 0x00 };
	TestFalse(TEXT("truncated"), WLBleParse::SpeedCadence(Cut, UE_ARRAY_COUNT(Cut), Fresh).bHasCadence);
	TestFalse(TEXT("empty"), WLBleParse::SpeedCadence(nullptr, 0, Fresh).bHasCadence);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleControlPointTest, "Wattlands.Ble.ControlPoint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleControlPointTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("request control"), WLBleParse::RequestControl(), TArray<uint8>{ 0x00 });
	TestEqual(TEXT("target power"), WLBleParse::TargetPower(250.f), TArray<uint8>{ 0x05, 0xFA, 0x00 });
	TestEqual(TEXT("target power clamped"), WLBleParse::TargetPower(99999.f), TArray<uint8>{ 0x05, 0xFF, 0x7F });
	TestEqual(TEXT("target power at the bottom"), WLBleParse::TargetPower(-5.f), TArray<uint8>{ 0x05, 0x00, 0x00 });

	// Grade 5.2 %, Crr 0.0040 (40), Cw 0.51 (51)
	TestEqual(TEXT("Simulation"), WLBleParse::Simulation(5.2f, 0.004f, 0.51f), TArray<uint8>{ 0x11, 0x00, 0x00, 0x08, 0x02, 40, 51 });
	TestEqual(TEXT("downhill"), WLBleParse::Simulation(-3.f, 0.004f, 0.51f), TArray<uint8>{ 0x11, 0x00, 0x00, 0xD4, 0xFE, 40, 51 });

	uint8 Op = 0;
	bool bOk = false;
	const uint8 Response[] = { 0x80, 0x05, 0x01 };
	TestTrue(TEXT("response recognized"), WLBleParse::IsControlResponse(Response, UE_ARRAY_COUNT(Response), Op, bOk));
	TestEqual(TEXT("command"), (int32)Op, 5);
	TestTrue(TEXT("successful"), bOk);
	const uint8 Rejected[] = { 0x80, 0x05, 0x04 };
	TestTrue(TEXT("rejection recognized"), WLBleParse::IsControlResponse(Rejected, UE_ARRAY_COUNT(Rejected), Op, bOk));
	TestFalse(TEXT("rejected"), bOk);
	TestFalse(TEXT("no response"), WLBleParse::IsControlResponse(Response, 2, Op, bOk));

	// Spin down/calibration (2.6): control point 0x13 and status via 0x2ADA
	TestEqual(TEXT("start spin down"), WLBleParse::SpinDown(0x01), TArray<uint8>{ 0x13, 0x01 });
	TestEqual(TEXT("ignore spin down"), WLBleParse::SpinDown(0x02), TArray<uint8>{ 0x13, 0x02 });
	uint8 SpinState = 0;
	const uint8 SpinDone[] = { 0x14, 0x02 };
	TestTrue(TEXT("spin down status recognized"), WLBleParse::SpinDownStatus(SpinDone, UE_ARRAY_COUNT(SpinDone), SpinState));
	TestEqual(TEXT("spin down done"), (int32)SpinState, 2);
	const uint8 SpinPedal[] = { 0x14, 0x04 };
	TestTrue(TEXT("stop pedaling"), WLBleParse::SpinDownStatus(SpinPedal, UE_ARRAY_COUNT(SpinPedal), SpinState));
	TestEqual(TEXT("stop pedaling value"), (int32)SpinState, 4);
	const uint8 OtherStatus[] = { 0x02, 0x01 };
	TestFalse(TEXT("other status"), WLBleParse::SpinDownStatus(OtherStatus, UE_ARRAY_COUNT(OtherStatus), SpinState));
	TestFalse(TEXT("truncated status"), WLBleParse::SpinDownStatus(SpinDone, 1, SpinState));

	// Click remote (2.8): handshake and button frame (protobuf, 0 = pressed, 1 = released)
	TestEqual(TEXT("Click handshake"), WLBleParse::ClickHandshake(), TArray<uint8>{ 'R', 'i', 'd', 'e', 'O', 'n' });
	bool bPlus = false;
	bool bMinus = false;
	const uint8 PlusDown[] = { 0x37, 0x08, 0x00, 0x10, 0x01 };
	TestTrue(TEXT("Click frame recognized"), WLBleParse::ClickButton(PlusDown, UE_ARRAY_COUNT(PlusDown), bPlus, bMinus));
	TestTrue(TEXT("plus pressed"), bPlus);
	TestFalse(TEXT("minus released"), bMinus);
	const uint8 MinusDown[] = { 0x37, 0x08, 0x01, 0x10, 0x00 };
	TestTrue(TEXT("minus frame recognized"), WLBleParse::ClickButton(MinusDown, UE_ARRAY_COUNT(MinusDown), bPlus, bMinus));
	TestFalse(TEXT("plus released"), bPlus);
	TestTrue(TEXT("minus pressed"), bMinus);
	// a padding byte after the frame does not discard the recognized button press
	const uint8 Padded[] = { 0x37, 0x08, 0x00, 0x10, 0x01, 0x00 };
	TestTrue(TEXT("frame with padding byte recognized"), WLBleParse::ClickButton(Padded, UE_ARRAY_COUNT(Padded), bPlus, bMinus));
	TestTrue(TEXT("plus pressed despite padding byte"), bPlus);
	const uint8 ForeignClick[] = { 0x15, 0x08, 0x00 };
	TestFalse(TEXT("no button frame"), WLBleParse::ClickButton(ForeignClick, UE_ARRAY_COUNT(ForeignClick), bPlus, bMinus));
	TestFalse(TEXT("truncated frame"), WLBleParse::ClickButton(PlusDown, 2, bPlus, bMinus));
	TestFalse(TEXT("empty frame"), WLBleParse::ClickButton(nullptr, 0, bPlus, bMinus));
	return true;
}

#endif
