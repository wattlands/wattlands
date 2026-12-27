#include "WLAnt.h"
#include "WLAntParse.h"
#include "WLProfile.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntFrameTest, "Wattlands.Ant.Frame",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntFrameTest::RunTest(const FString& Parameters)
{
	// The reset of every ANT example: A4 01 4A 00 EF
	const uint8 Zero[] = { 0x00 };
	TestEqual(TEXT("reset frame"), WLAntParse::Frame(WLAntParse::MsgReset, Zero), TArray<uint8>({ 0xA4, 0x01, 0x4A, 0x00, 0xEF }));
	const uint8 Request[] = { 0x00, WLAntParse::MsgCapabilities };
	const TArray<uint8> Ask = WLAntParse::Frame(WLAntParse::MsgRequest, Request);
	TestEqual(TEXT("request checksum"), Ask.Last(), static_cast<uint8>(0xA4 ^ 0x02 ^ 0x4D ^ 0x00 ^ 0x54));

	// Noise, a startup message split over two packets, then capabilities in the same packet
	const uint8 Startup[] = { 0x20 };
	const uint8 Caps[] = { 8, 3, 0x00, 0xBA, 0x36, 0x00, 0xDF, 0x00 };
	TArray<uint8> Stream = { 0x00, 0x13 };
	Stream.Append(WLAntParse::Frame(WLAntParse::MsgStartup, Startup));
	const TArray<uint8> Second = WLAntParse::Frame(WLAntParse::MsgCapabilities, Caps);
	TArray<uint8> Buffer(Stream.GetData(), 4); // sync, length, id, half of it
	WLAntParse::FMessage Message;
	TestFalse(TEXT("incomplete frame waits"), WLAntParse::Next(Buffer, Message));
	Buffer.Append(Stream.GetData() + 4, Stream.Num() - 4);
	Buffer.Append(Second);
	TestTrue(TEXT("startup after noise"), WLAntParse::Next(Buffer, Message));
	TestEqual(TEXT("startup id"), Message.Id, WLAntParse::MsgStartup);
	TestEqual(TEXT("startup reason"), Message.Data, TArray<uint8>({ 0x20 }));
	TestTrue(TEXT("capabilities in the same packet"), WLAntParse::Next(Buffer, Message));
	TestEqual(TEXT("channels"), Message.Data[0], static_cast<uint8>(8));
	TestTrue(TEXT("scan bit"), (Message.Data[4] & WLAntParse::CapabilityScan) != 0);
	TestEqual(TEXT("buffer empty"), Buffer.Num(), 0);

	// A bad checksum drops the frame, the next good one is still found; a stray 0xA4 with a huge length too
	TArray<uint8> Broken = WLAntParse::Frame(WLAntParse::MsgStartup, Startup);
	Broken.Last() ^= 0xFF;
	Broken.Append({ 0xA4, 0xF0 });
	Broken.Append(WLAntParse::Frame(WLAntParse::MsgStartup, Startup));
	TestTrue(TEXT("resync after bad checksum"), WLAntParse::Next(Broken, Message) && Message.Id == WLAntParse::MsgStartup);
	TestEqual(TEXT("nothing left"), Broken.Num(), 0);

	// A frame without data is whole at four bytes; a lone sync byte at the end waits for the rest
	TArray<uint8> Empty = WLAntParse::Frame(0x4B, {});
	TestTrue(TEXT("zero-length frame"), WLAntParse::Next(Empty, Message) && Message.Id == 0x4B && Message.Data.Num() == 0);
	TArray<uint8> Lone = { 0x00, WLAntParse::Sync };
	TestFalse(TEXT("lone sync waits"), WLAntParse::Next(Lone, Message));
	TestEqual(TEXT("sync kept"), Lone, TArray<uint8>({ WLAntParse::Sync }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntProbeTest, "Wattlands.Ant.Probe",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntProbeTest::RunTest(const FString& Parameters)
{
	// 83.1: the probe ends in a final state on any machine — no stick, a stick held by ant_bridge.py, or a
	// ready one — and Stop lets go; the log names which (WL ANT: ...)
	if (WLAnt::GetState() != WLAnt::EState::Off)
	{
		// this process already uses the stick (-wlant): leave it alone, do not reset it under the ride
		AddInfo(FString::Printf(TEXT("ANT stick already in use: %s"), WLAnt::StateName(WLAnt::GetState())));
		return true;
	}
	WLAnt::Start();
	const double End = FPlatformTime::Seconds() + 10.0;
	while (WLAnt::GetState() == WLAnt::EState::Searching && FPlatformTime::Seconds() < End)
	{
		FPlatformProcess::Sleep(0.05f);
	}
	const WLAnt::EState State = WLAnt::GetState();
	AddInfo(FString::Printf(TEXT("ANT stick: %s"), WLAnt::StateName(State)));
	TestTrue(TEXT("probe finished"), State != WLAnt::EState::Searching && State != WLAnt::EState::Off);
	WLAnt::Stop();
	TestEqual(TEXT("stopped"), WLAnt::GetState(), WLAnt::EState::Off);
	return true;
}

// 83.2: one 8 byte page as the decoder takes it
static WLBleParse::FIndoorBike DecodePage(uint8 Type, std::initializer_list<uint8> Bytes, WLAntParse::FSensorState& State)
{
	uint8 Page[8] = {};
	int32 Index = 0;
	for (const uint8 Byte : Bytes)
	{
		Page[Index++] = Byte;
	}
	return WLAntParse::Decode(Type, Page, State);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntExtendedTest, "Wattlands.Ant.Extended",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntExtendedTest::RunTest(const FString& Parameters)
{
	// Channel 0, a heart rate page, flag 0xC0: number 0x1267 with transmission type 0x25 (its high nibble 2 gives bits 16-19),
	// type 0x78 with the pairing bit, RSSI -62 dBm
	WLAntParse::FMessage Message;
	TArray<uint8> Stream = WLAntParse::Frame(WLAntParse::MsgBroadcast,
		{ 0x00, 0x04, 0, 0, 0, 0, 0, 0, 0x8C, 0xC0, 0x67, 0x12, 0xF8, 0x25, 0x20, 0xC2, 0xC4 });
	TestTrue(TEXT("frame"), WLAntParse::Next(Stream, Message));
	WLAntParse::FBroadcast Data;
	TestTrue(TEXT("broadcast"), WLAntParse::Broadcast(Message, Data));
	TestEqual(TEXT("page"), Data.Page[7], static_cast<uint8>(0x8C));
	TestTrue(TEXT("id"), Data.bHasId);
	TestEqual(TEXT("20 bit number"), Data.Id.Number, static_cast<uint32>(0x21267));
	TestEqual(TEXT("type without pairing bit"), Data.Id.Type, WLAntParse::TypeHeartRate);
	TestEqual(TEXT("transmission type"), Data.Id.TransType, static_cast<uint8>(0x25));
	TestTrue(TEXT("rssi"), Data.bHasRssi);
	TestEqual(TEXT("rssi value"), static_cast<int32>(Data.Rssi), -62);

	// RSSI alone comes right after the flag; a plain broadcast has neither; other messages are no broadcast
	Message.Data = { 0x01, 1, 2, 3, 4, 5, 6, 7, 8, 0x40, 0x20, 0xB0, 0xC4 };
	TestTrue(TEXT("rssi only"), WLAntParse::Broadcast(Message, Data) && !Data.bHasId && Data.bHasRssi && Data.Rssi == -80);
	TestEqual(TEXT("channel"), Data.Channel, static_cast<uint8>(1));
	Message.Data = { 0x01, 1, 2, 3, 4, 5, 6, 7, 8, 0xC0, 0x67, 0x12, 0x78 };
	TestTrue(TEXT("cut id is not read as rssi"), WLAntParse::Broadcast(Message, Data) && !Data.bHasId && !Data.bHasRssi);
	Message.Data.SetNum(9);
	TestTrue(TEXT("plain"), WLAntParse::Broadcast(Message, Data) && !Data.bHasId && !Data.bHasRssi);
	Message.Data.SetNum(8);
	TestFalse(TEXT("too short"), WLAntParse::Broadcast(Message, Data));
	Message.Id = WLAntParse::MsgStartup;
	Message.Data.SetNum(9);
	TestFalse(TEXT("not a broadcast"), WLAntParse::Broadcast(Message, Data));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntPowerTest, "Wattlands.Ant.Power",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntPowerTest::RunTest(const FString& Parameters)
{
	using namespace WLAntParse;
	FSensorState State;
	// First page: the instantaneous 210 W; event 255, accumulated 65500, cadence 88
	WLBleParse::FIndoorBike Out = DecodePage(TypePower, { 0x10, 255, 0xFF, 88, 0xDC, 0xFF, 210, 0 }, State);
	TestTrue(TEXT("first page"), Out.bHasWatts && Out.Watts == 210.f && Out.bHasCadence && Out.Cadence == 88.f);
	// Two events later, both counters wrapped: 65500 + 500 = 464, 255 + 2 = 1 → 250 W, not the instantaneous
	Out = DecodePage(TypePower, { 0x10, 1, 0xFF, 0xFF, 0xD0, 0x01, 199, 0 }, State);
	TestTrue(TEXT("average over the events"), Out.bHasWatts && Out.Watts == 250.f);
	TestFalse(TEXT("cadence 0xFF is none"), Out.bHasCadence);
	// The same event again (a coasting rider): the instantaneous power
	Out = DecodePage(TypePower, { 0x10, 1, 0xFF, 0, 0xD0, 0x01, 0, 0 }, State);
	TestTrue(TEXT("repeated event"), Out.bHasWatts && Out.Watts == 0.f && Out.bHasCadence && Out.Cadence == 0.f);
	// Crank torque page: cadence only; an unknown page: nothing
	Out = DecodePage(TypePower, { 0x12, 1, 2, 95, 0, 0, 0, 0 }, State);
	TestTrue(TEXT("torque page"), !Out.bHasWatts && Out.bHasCadence && Out.Cadence == 95.f);
	Out = DecodePage(TypePower, { 0x50, 1, 2, 95, 0, 0, 0, 0 }, State);
	TestTrue(TEXT("common page"), !Out.bHasWatts && !Out.bHasCadence && !Out.bHasHeartRate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntFecTest, "Wattlands.Ant.Fec",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntFecTest::RunTest(const FString& Parameters)
{
	using namespace WLAntParse;
	FSensorState State;
	// Page 25: instantaneous 0x3E8 = 1000 W in 12 bit, the status nibble above must not count
	WLBleParse::FIndoorBike Out = DecodePage(TypeFec, { 0x19, 10, 92, 0x00, 0x10, 0xE8, 0x33, 0 }, State);
	TestTrue(TEXT("page 25 first"), Out.bHasWatts && Out.Watts == 1000.f && Out.Cadence == 92.f);
	Out = DecodePage(TypeFec, { 0x19, 11, 92, 0xC8, 0x10, 0xE8, 0x33, 0 }, State);
	TestTrue(TEXT("page 25 accumulated"), Out.bHasWatts && Out.Watts == 200.f);
	FSensorState Fresh;
	Out = DecodePage(TypeFec, { 0x19, 10, 0xFF, 0, 0, 0xFF, 0x3F, 0 }, Fresh);
	TestTrue(TEXT("invalid power and cadence"), !Out.bHasWatts && !Out.bHasCadence);
	// Page 16: heart rate passed through in byte 6, 0xFF none
	Out = DecodePage(TypeFec, { 0x10, 25, 0, 0, 0, 0, 141, 0 }, State);
	TestTrue(TEXT("page 16 heart rate"), Out.bHasHeartRate && Out.HeartRate == 141.f && !Out.bHasWatts);
	Out = DecodePage(TypeFec, { 0x10, 25, 0, 0, 0, 0, 0xFF, 0 }, State);
	TestFalse(TEXT("page 16 without heart rate"), Out.bHasHeartRate);

	// Commands byte for byte as the selftest of Scripts/ant_bridge.py
	TestEqual(TEXT("grade 5 %"), TrackResistance(5.0), TArray<uint8>({ 0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x14, 0x50, 80 }));
	TestEqual(TEXT("grade -2.5 %"), TrackResistance(-2.5), TArray<uint8>({ 0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x26, 0x4D, 80 }));
	TestEqual(TEXT("gear factor 0.8"), TrackResistance(5.0, 0.8), TArray<uint8>({ 0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0xB0, 0x4F, 64 }));
	TestEqual(TEXT("grade clamped"), TrackResistance(-500.0), TArray<uint8>({ 0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 80 }));
	TestEqual(TEXT("erg 180 W"), TargetPower(180), TArray<uint8>({ 0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xD0, 0x02 }));
	TestEqual(TEXT("erg clamped"), TargetPower(99999), TArray<uint8>({ 0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x80, 0x3E }));
	// Page 55: 75 kg = 7500 (0x1D4C), 8.5 kg bike = 170 (0x0AA) → byte 4 0xAF, byte 5 0x0A
	TestEqual(TEXT("user configuration"), UserConfiguration(75.0, 8.5),
		TArray<uint8>({ 0x37, 0x4C, 0x1D, 0xFF, 0xAF, 0x0A, 67, 0x00 }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntHeartRateTest, "Wattlands.Ant.HeartRate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntHeartRateTest::RunTest(const FString& Parameters)
{
	WLAntParse::FSensorState State;
	// Any page, with or without the toggle bit: byte 7 is the heart rate; 0 means the strap reads nothing
	WLBleParse::FIndoorBike Out = DecodePage(WLAntParse::TypeHeartRate, { 0x84, 1, 2, 3, 4, 5, 6, 152 }, State);
	TestTrue(TEXT("heart rate"), Out.bHasHeartRate && Out.HeartRate == 152.f && !Out.bHasWatts && !Out.bHasCadence);
	Out = DecodePage(WLAntParse::TypeHeartRate | 0x80, { 0x00, 0, 0, 0, 0, 0, 0, 61 }, State);
	TestTrue(TEXT("pairing bit ignored"), Out.bHasHeartRate && Out.HeartRate == 61.f);
	Out = DecodePage(WLAntParse::TypeHeartRate, { 0x04, 0, 0, 0, 0, 0, 0, 0 }, State);
	TestFalse(TEXT("no reading"), Out.bHasHeartRate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntSpeedCadenceTest, "Wattlands.Ant.SpeedCadence",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntSpeedCadenceTest::RunTest(const FString& Parameters)
{
	using namespace WLAntParse;
	// Combined sensor: crank time in bytes 0-1, revolutions in 2-3. One turn in 0.5 s (512/1024) = 120 rpm,
	// across the 16 bit wrap of both counters
	FSensorState Combined;
	WLBleParse::FIndoorBike Out = DecodePage(TypeSpeedCadence, { 0x00, 0xFF, 0xFF, 0xFF, 1, 2, 3, 4 }, Combined);
	TestFalse(TEXT("first page only remembers"), Out.bHasCadence);
	Out = DecodePage(TypeSpeedCadence, { 0x00, 0x01, 0x00, 0x00, 9, 9, 9, 9 }, Combined);
	TestTrue(TEXT("120 rpm over the wrap"), Out.bHasCadence && FMath::IsNearlyEqual(Out.Cadence, 120.f));
	Out = DecodePage(TypeSpeedCadence, { 0x00, 0x01, 0x00, 0x00, 9, 9, 9, 9 }, Combined);
	TestFalse(TEXT("same event"), Out.bHasCadence);

	// Cadence-only sensor: page in byte 0, time in 4-5, revolutions in 6-7; two turns in 1.5 s = 80 rpm
	FSensorState Single;
	DecodePage(TypeCadence, { 0x80, 0, 0, 0, 0x00, 0x10, 10, 0 }, Single);
	Out = DecodePage(TypeCadence, { 0x00, 0, 0, 0, 0x00, 0x16, 12, 0 }, Single);
	TestTrue(TEXT("80 rpm"), Out.bHasCadence && FMath::IsNearlyEqual(Out.Cadence, 80.f) && !Out.bHasWatts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntIdsTest, "Wattlands.Ant.Ids",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntIdsTest::RunTest(const FString& Parameters)
{
	using namespace WLAntParse;
	TestEqual(TEXT("trainer id"), DeviceId(TypeFec, 4711), FString(TEXT("ant:17:4711")));
	TestEqual(TEXT("pairing bit and 20 bit"), DeviceId(TypeHeartRate | 0x80, 0x121267), FString(TEXT("ant:120:135783")));
	uint8 Type = 0;
	uint32 Number = 0;
	TestTrue(TEXT("round trip"), ParseDeviceId(DeviceId(TypeFec, 0xFFFFF), Type, Number) && Type == TypeFec && Number == 0xFFFFF);
	for (const TCHAR* Bad : { TEXT(""), TEXT("ant:17"), TEXT("ant:17:0"), TEXT("ant:0:4711"), TEXT("ant:128:1"),
		TEXT("ant:17:1048576"), TEXT("ant:17:-5"), TEXT("ant:17:4.5"), TEXT("ant:17:4711:1"), TEXT("ble:17:4711"),
		TEXT("12345678-1234-1234-1234-123456789ABC"), TEXT("off") })
	{
		TestFalse(FString::Printf(TEXT("rejects '%s'"), Bad), ParseDeviceId(Bad, Type, Number));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLAntCalibrationTest, "Wattlands.Ant.Calibration",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLAntCalibrationTest::RunTest(const FString& Parameters)
{
	using namespace WLAntParse;
	// 83.3: Lib Config with 0xC0 switches extended messages on
	const TArray<uint8> Ext = EnableExtendedMessages();
	TestTrue(TEXT("extended messages payload"), Ext.Num() == 2 && Ext[0] == 0x00 && Ext[1] == 0xC0);
	// 83.7: FE-C page 1 bit 7 = spindown, bit 6 = zero offset; the same bit answers when done
	const TArray<uint8> Spindown = CalibrationRequest(true);
	TestTrue(TEXT("FE-C spindown request"), Spindown.Num() == 8 && Spindown[0] == 0x01 && Spindown[1] == 0x80);
	TestTrue(TEXT("FE-C zero offset request"), CalibrationRequest(false)[1] == 0x40);
	TestTrue(TEXT("power meter zero offset request"), CalibrationStart()[1] == 0xAA);
	int32 State = 0;
	const uint8 FecDone[8] = { 0x01, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	TestTrue(TEXT("FE-C done"), CalibrationStatus(TypeFec, FecDone, State) && State == 2);
	const uint8 FecBusy[8] = { 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	TestFalse(TEXT("FE-C still running"), CalibrationStatus(TypeFec, FecBusy, State));
	const uint8 PowerDone[8] = { 0x01, 0xAC, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	TestTrue(TEXT("power meter done"), CalibrationStatus(TypePower, PowerDone, State) && State == 2);
	const uint8 PowerFailed[8] = { 0x01, 0xAF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	TestTrue(TEXT("power meter failed"), CalibrationStatus(TypePower, PowerFailed, State) && State == 3);
	const uint8 Data[8] = { 0x10, 0, 0, 0, 0, 0, 0, 0 };
	TestFalse(TEXT("data page is no calibration answer"), CalibrationStatus(TypePower, Data, State));

	// 83.5: the same profile keys carry "ant:" ids; Bluetooth start stays off for a pure ANT profile
	TestTrue(TEXT("ant id"), UWLProfile::IsAntDevice(TEXT("ant:17:4711")));
	TestFalse(TEXT("ble id"), UWLProfile::IsAntDevice(TEXT("12345678-1234-1234-1234-123456789ABC")));
	// Both radios share one list: the device picker offers the ANT+ trainer next to a Bluetooth one
	WLBle::FDevice Ble;
	Ble.Id = TEXT("12345678-1234-1234-1234-123456789ABC");
	Ble.Name = TEXT("KICKR CORE");
	Ble.Services = WLBle::ServiceFtms;
	WLBle::FDevice Ant;
	Ant.Id = DeviceId(TypeFec, 4711);
	Ant.Name = WLAnt::DeviceName(TypeFec, 4711);
	Ant.Services = WLBle::ServiceFtms | WLBle::ServiceCyclingPower;
	const TArray<WLBle::FDevice> List = { Ble, Ant };
	const TArray<FString> Choices = WLBle::Choices(WLBle::EChannel::Power, List);
	TestTrue(TEXT("automatic and off stay first"), Choices.Num() >= 4 && Choices[0].IsEmpty()
		&& Choices[1] == WLBle::OffDevice);
	TestTrue(TEXT("both radios offered"), Choices.Contains(Ble.Id) && Choices.Contains(Ant.Id));
	return true;
}

#endif
