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

	// 131.1: Click v2 plain session and 0x23 frames (field 1 = 32-bit mask, bit 0 = pressed)
	TestEqual(TEXT("Click v2 open"), WLBleParse::ClickV2Open(),
		TArray<uint8>{ 'R', 'i', 'd', 'e', 'O', 'n', 0x02, 0x03 });
	TestEqual(TEXT("Click v2 step 1"), WLBleParse::ClickV2Step1(), TArray<uint8>{ 0x00, 0x08, 0x00 });
	TestEqual(TEXT("Click v2 step 2"), WLBleParse::ClickV2Step2(), TArray<uint8>{ 0x00, 0x08, 0x10 });
	TestEqual(TEXT("Click v2 ack"), WLBleParse::ClickV2Ack(), TArray<uint8>{ 0xFF, 0x04, 0x00 });
	TestEqual(TEXT("Click reset"), WLBleParse::ClickReset(), TArray<uint8>{ 0x18 });
	uint32 ClickPressed = 0;
	const uint8 IdleV2[] = { 0x23, 0x08, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F };
	TestTrue(TEXT("v2 idle frame recognized"), WLBleParse::ClickV2Button(IdleV2, UE_ARRAY_COUNT(IdleV2), ClickPressed));
	TestEqual(TEXT("v2 idle presses nothing"), (int64)ClickPressed, (int64)0);
	// captured frames of the research note: one bit cleared per press
	const uint8 LeftV2[] = { 0x23, 0x08, 0xFE, 0xFF, 0xFF, 0xFF, 0x0F };
	TestTrue(TEXT("v2 left frame"), WLBleParse::ClickV2Button(LeftV2, UE_ARRAY_COUNT(LeftV2), ClickPressed));
	TestEqual(TEXT("left pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickLeft);
	const uint8 UpV2[] = { 0x23, 0x08, 0xFD, 0xFF, 0xFF, 0xFF, 0x0F };
	TestTrue(TEXT("v2 up frame"), WLBleParse::ClickV2Button(UpV2, UE_ARRAY_COUNT(UpV2), ClickPressed));
	TestEqual(TEXT("up pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickUp);
	const uint8 RightV2[] = { 0x23, 0x08, 0xFB, 0xFF, 0xFF, 0xFF, 0x0F };
	TestTrue(TEXT("v2 right frame"), WLBleParse::ClickV2Button(RightV2, UE_ARRAY_COUNT(RightV2), ClickPressed));
	TestEqual(TEXT("right pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickRight);
	const uint8 DownV2[] = { 0x23, 0x08, 0xF7, 0xFF, 0xFF, 0xFF, 0x0F };
	TestTrue(TEXT("v2 down frame"), WLBleParse::ClickV2Button(DownV2, UE_ARRAY_COUNT(DownV2), ClickPressed));
	TestEqual(TEXT("down pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickDown);
	const uint8 AV2[] = { 0x23, 0x08, 0xEF, 0xFF, 0xFF, 0xFF, 0x0F };
	const uint8 BV2[] = { 0x23, 0x08, 0xDF, 0xFF, 0xFF, 0xFF, 0x0F };
	const uint8 YV2[] = { 0x23, 0x08, 0xBF, 0xFF, 0xFF, 0xFF, 0x0F };
	const uint8 ZV2[] = { 0x23, 0x08, 0xFF, 0xFE, 0xFF, 0xFF, 0x0F };
	const uint8 MinusV2[] = { 0x23, 0x08, 0xFF, 0xFD, 0xFF, 0xFF, 0x0F };
	const uint8 PlusV2[] = { 0x23, 0x08, 0xFF, 0xDF, 0xFF, 0xFF, 0x0F };
	TestTrue(TEXT("v2 A"), WLBleParse::ClickV2Button(AV2, UE_ARRAY_COUNT(AV2), ClickPressed));
	TestEqual(TEXT("A pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickA);
	TestTrue(TEXT("v2 B"), WLBleParse::ClickV2Button(BV2, UE_ARRAY_COUNT(BV2), ClickPressed));
	TestEqual(TEXT("B pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickB);
	TestTrue(TEXT("v2 Y"), WLBleParse::ClickV2Button(YV2, UE_ARRAY_COUNT(YV2), ClickPressed));
	TestEqual(TEXT("Y pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickY);
	TestTrue(TEXT("v2 Z"), WLBleParse::ClickV2Button(ZV2, UE_ARRAY_COUNT(ZV2), ClickPressed));
	TestEqual(TEXT("Z pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickZ);
	TestTrue(TEXT("v2 minus"), WLBleParse::ClickV2Button(MinusV2, UE_ARRAY_COUNT(MinusV2), ClickPressed));
	TestEqual(TEXT("minus pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickMinus);
	TestTrue(TEXT("v2 plus"), WLBleParse::ClickV2Button(PlusV2, UE_ARRAY_COUNT(PlusV2), ClickPressed));
	TestEqual(TEXT("plus pressed"), (int64)ClickPressed, (int64)WLBleParse::ClickPlus);
	// trailing padding after the field, foreign opcodes, truncated varint, unknown bits
	const uint8 V2Padded[] = { 0x23, 0x08, 0xFF, 0xDF, 0xFF, 0xFF, 0x0F, 0x00 };
	TestTrue(TEXT("v2 frame with padding recognized"), WLBleParse::ClickV2Button(V2Padded, UE_ARRAY_COUNT(V2Padded), ClickPressed));
	TestEqual(TEXT("plus pressed despite padding"), (int64)ClickPressed, (int64)WLBleParse::ClickPlus);
	TestFalse(TEXT("v1 frame is no v2 frame"), WLBleParse::ClickV2Button(PlusDown, UE_ARRAY_COUNT(PlusDown), ClickPressed));
	const uint8 V2Truncated[] = { 0x23, 0x08, 0xFF };
	TestFalse(TEXT("v2 truncated varint"), WLBleParse::ClickV2Button(V2Truncated, UE_ARRAY_COUNT(V2Truncated), ClickPressed));
	// an unknown bit (16) cleared next to a known one (12): only the known button survives
	const uint8 V2UnknownBits[] = { 0x23, 0x08, 0xFF, 0xDF, 0xFB, 0xFF, 0x0F };
	TestTrue(TEXT("v2 frame with unknown bits"), WLBleParse::ClickV2Button(V2UnknownBits, UE_ARRAY_COUNT(V2UnknownBits), ClickPressed));
	TestEqual(TEXT("only known bits survive"), (int64)ClickPressed, (int64)WLBleParse::ClickPlus);
	const uint8 V2OnlyUnknown[] = { 0x23, 0x08, 0xFF, 0xFF, 0xFB, 0xFF, 0x0F };
	TestTrue(TEXT("v2 frame with only an unknown bit"), WLBleParse::ClickV2Button(V2OnlyUnknown, UE_ARRAY_COUNT(V2OnlyUnknown), ClickPressed));
	TestEqual(TEXT("unknown bit presses nothing"), (int64)ClickPressed, (int64)0);
	// the Ride's field 2 (length-delimited analog paddle) before field 1 is skipped, field 1 still wins
	const uint8 V2PaddleFirst[] = { 0x23, 0x12, 0x02, 0x08, 0x00, 0x08, 0xFF, 0xDF, 0xFF, 0xFF, 0x0F };
	TestTrue(TEXT("v2 frame with field 2 first"), WLBleParse::ClickV2Button(V2PaddleFirst, UE_ARRAY_COUNT(V2PaddleFirst), ClickPressed));
	TestEqual(TEXT("plus after skipped field 2"), (int64)ClickPressed, (int64)WLBleParse::ClickPlus);
	// a length that runs past the frame is rejected instead of wrapping the index
	const uint8 V2LongField[] = { 0x23, 0x12, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F };
	TestFalse(TEXT("v2 field 2 length past the end"), WLBleParse::ClickV2Button(V2LongField, UE_ARRAY_COUNT(V2LongField), ClickPressed));
	TestFalse(TEXT("v2 empty frame"), WLBleParse::ClickV2Button(nullptr, 0, ClickPressed));

	// challenge and stop notices
	const uint8 Challenge[] = { 0xFF, 0x03, 0x01 };
	TestTrue(TEXT("v2 challenge"), WLBleParse::ClickV2Challenge(Challenge, UE_ARRAY_COUNT(Challenge)));
	TestFalse(TEXT("status is no challenge"), WLBleParse::ClickV2Challenge(IdleV2, UE_ARRAY_COUNT(IdleV2)));
	// FF 05 00 EA 05 <len> <protobuf>: field 1 = serial (length-delimited), field 2 = lock state
	const uint8 StatusStart[] = { 0xFF, 0x05, 0x00, 0xEA, 0x05, 0x06, 0x0A, 0x02, 0x11, 0x22, 0x10, 0x00 };
	const uint8 StoppedEA[] = { 0xFF, 0x05, 0x00, 0xEA, 0x05, 0x06, 0x0A, 0x02, 0x11, 0x22, 0x10, 0x01 };
	// captured on a real right pod: FF 05 00 FA 05 is a periodic heartbeat whose field 2 (0x13) is no lock state
	const uint8 HeartbeatFA[] = { 0xFF, 0x05, 0x00, 0xFA, 0x05, 0x12, 0x0A, 0x0C, 0x33, 0x34, 0x43, 0x34, 0x35, 0x39,
		0x35, 0x32, 0x39, 0x38, 0x32, 0x44, 0x10, 0x13, 0x18, 0x45 };
	const uint8 StatusOther[] = { 0xFF, 0x05, 0x00, 0x01, 0x00 };
	const uint8 StatusNoState[] = { 0xFF, 0x05, 0x00, 0xEA, 0x05, 0x04, 0x0A, 0x02, 0x11, 0x22 };
	TestFalse(TEXT("start status (state 0) is no stop"), WLBleParse::ClickV2Stopped(StatusStart, UE_ARRAY_COUNT(StatusStart)));
	TestTrue(TEXT("stopped EA"), WLBleParse::ClickV2Stopped(StoppedEA, UE_ARRAY_COUNT(StoppedEA)));
	TestFalse(TEXT("FA heartbeat is no stop"), WLBleParse::ClickV2Stopped(HeartbeatFA, UE_ARRAY_COUNT(HeartbeatFA)));
	TestFalse(TEXT("other status is no stop"), WLBleParse::ClickV2Stopped(StatusOther, UE_ARRAY_COUNT(StatusOther)));
	TestFalse(TEXT("status without state is no stop"), WLBleParse::ClickV2Stopped(StatusNoState, UE_ARRAY_COUNT(StatusNoState)));
	TestFalse(TEXT("truncated status"), WLBleParse::ClickV2Stopped(StoppedEA, 8));

	// 131.1: both pods mirror a press, so one physical press fires once
	WLBleParse::FClickButtons Edges;
	TestEqual(TEXT("first press fires"), (int64)Edges.Update(0, WLBleParse::ClickPlus), (int64)WLBleParse::ClickPlus);
	TestEqual(TEXT("mirrored frame is no second press"), (int64)Edges.Update(1, WLBleParse::ClickPlus), (int64)0);
	TestEqual(TEXT("held frame repeats nothing"), (int64)Edges.Update(0, WLBleParse::ClickPlus), (int64)0);
	TestEqual(TEXT("release on link 0"), (int64)Edges.Update(0, 0), (int64)0);
	TestEqual(TEXT("release on link 1"), (int64)Edges.Update(1, 0), (int64)0);
	TestEqual(TEXT("second press fires again"), (int64)Edges.Update(1, WLBleParse::ClickPlus), (int64)WLBleParse::ClickPlus);
	TestEqual(TEXT("two buttons at once"), (int64)Edges.Update(0, WLBleParse::ClickLeft | WLBleParse::ClickUp),
		(int64)(WLBleParse::ClickLeft | WLBleParse::ClickUp));
	TestEqual(TEXT("unknown bits ignored"), (int64)Edges.Update(0, 0xFFFF0000), (int64)0);
	TestEqual(TEXT("bad link index"), (int64)Edges.Update(2, WLBleParse::ClickPlus), (int64)0);
	// a dropped pod lifts its held bits, so the other pod fires again after the reconnect
	WLBleParse::FClickButtons Drop;
	TestEqual(TEXT("link 0 holds left"), (int64)Drop.Update(0, WLBleParse::ClickLeft), (int64)WLBleParse::ClickLeft);
	Drop.Reset(0);
	TestEqual(TEXT("after reset link 1 fires"), (int64)Drop.Update(1, WLBleParse::ClickLeft), (int64)WLBleParse::ClickLeft);
	return true;
}

#endif
