#include "WLBle.h"
#include "WLBleParse.h"
#include "WLProfile.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleDeviceTest, "Wattlands.Ble.Devices",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleDeviceTest::RunTest(const FString& Parameters)
{
	// Device list as the scan fills it: each UUID only once, name and signal strength current
	TArray<WLBle::FDevice> Devices;
	const int32 Trainer = WLBle::AddOrUpdateDevice(Devices, { TEXT("AA11"), TEXT("Trainer"), -60 });
	TestEqual(TEXT("new device appended"), Devices.Num(), 1);
	TestEqual(TEXT("Index"), Trainer, 0);

	const int32 Same = WLBle::AddOrUpdateDevice(Devices, { TEXT("aa11"), TEXT(""), -42 });
	TestEqual(TEXT("same id, different spelling"), Same, 0);
	TestEqual(TEXT("still one device"), Devices.Num(), 1);
	TestEqual(TEXT("signal strength updated"), (int32)Devices[0].Rssi, -42);
	TestEqual(TEXT("empty name does not overwrite"), Devices[0].Name, FString(TEXT("Trainer")));

	WLBle::AddOrUpdateDevice(Devices, { TEXT("AA11"), TEXT("Tacx"), -30 });
	TestEqual(TEXT("new name wins"), Devices[0].Name, FString(TEXT("Tacx")));
	TestEqual(TEXT("signal strength current again"), (int32)Devices[0].Rssi, -30);

	WLBle::AddOrUpdateDevice(Devices, { TEXT(""), TEXT("ohne Id"), -10 });
	TestEqual(TEXT("empty id discarded"), Devices.Num(), 1);
	TestEqual(TEXT("second device"), WLBle::AddOrUpdateDevice(Devices, { TEXT("BB22"), TEXT("Puls"), -70 }), 1);
	TestEqual(TEXT("order stays"), Devices[0].Name, FString(TEXT("Tacx")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleStateTest, "Wattlands.Ble.State",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleStateTest::RunTest(const FString& Parameters)
{
	// States appear in the log and later in the pairing screen; none may be empty
	for (const WLBle::EState State : { WLBle::EState::Unknown, WLBle::EState::Unsupported, WLBle::EState::Unauthorized,
		WLBle::EState::Off, WLBle::EState::Ready })
	{
		TestTrue(TEXT("state has a name"), FCString::Strlen(WLBle::StateName(State)) > 0);
	}
	TestEqual(TEXT("ready"), FString(WLBle::StateName(WLBle::EState::Ready)), FString(TEXT("bereit")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleKindTest, "Wattlands.Ble.Kind",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleKindTest::RunTest(const FString& Parameters)
{
	using namespace WLBle;
	// 24.8: the device list names manufacturer and type instead of the bare id
	TestEqual(TEXT("trainer"), ServicesLabel(ServiceFtms), FString(TEXT("Trainer")));
	TestEqual(TEXT("two services"), ServicesLabel(ServiceFtms | ServiceCyclingPower), FString(TEXT("Trainer + Powermeter")));
	TestEqual(TEXT("no service"), ServicesLabel(0), FString());
	TestEqual(TEXT("english sensor"), ServicesLabel(ServiceHeartRate, 1), FString(TEXT("heart rate sensor")));
	TestEqual(TEXT("known manufacturer"), ManufacturerName(0x01FC), FString(TEXT("Wahoo")));
	TestEqual(TEXT("unknown keeps the number"), ManufacturerName(0x1234), FString(TEXT("unbekannt (0x1234)")));
	TestEqual(TEXT("unknown in english"), ManufacturerName(0x1234, 1), FString(TEXT("unknown (0x1234)")));
	TestEqual(TEXT("no company id"), ManufacturerName(0), FString());

	FDevice Device{ TEXT("KICKR"), TEXT("KICKR"), -50, ServiceFtms, 0x01FC };
	TestEqual(TEXT("kind"), DeviceKind(Device), FString(TEXT("Wahoo · Trainer")));
	TestEqual(TEXT("kind english"), DeviceKind(Device, 1), FString(TEXT("Wahoo · Trainer")));
	Device.CompanyId = 0;
	TestEqual(TEXT("kind without manufacturer"), DeviceKind(Device), FString(TEXT("Hersteller unbekannt · Trainer")));
	TestEqual(TEXT("kind without manufacturer, english"), DeviceKind(Device, 1),
		FString(TEXT("manufacturer unknown · Trainer")));
	Device.Services = 0;
	TestEqual(TEXT("kind without services"), DeviceKind(Device), FString(TEXT("Hersteller unbekannt · Gerät")));

	// The advertisement sometimes leaves the manufacturer data out of a later packet
	TArray<FDevice> Devices;
	AddOrUpdateDevice(Devices, { TEXT("KICKR"), TEXT("KICKR"), -50, ServiceFtms, 0x01FC });
	AddOrUpdateDevice(Devices, { TEXT("kickr"), TEXT(""), -40 });
	TestEqual(TEXT("manufacturer survives"), Devices[0].CompanyId, 0x01FC);
	// ... and so do the service bits, otherwise the type column flickers between "Trainer" and "Gerät"
	TestEqual(TEXT("services survive"), (int32)Devices[0].Services, (int32)ServiceFtms);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleAutoTest, "Wattlands.Ble.Autoconnect",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleAutoTest::RunTest(const FString& Parameters)
{
	// 24.8: autoconnect off keeps the device remembered but the game must not open Bluetooth for it.
	// The profile reads its flags from GameUserSettings.ini, so the test sets them: a player who switched
	// autoconnect off in the device list would otherwise turn the test red.
	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->bBlePowerAuto = true;
	Profile->BleCadenceId.Reset();
	Profile->bBleCadenceAuto = true;
	Profile->BlePowerId = TEXT("KICKR");
	Profile->BlePulseId = WLBle::OffDevice;
	TestTrue(TEXT("chosen power device uses Bluetooth"), Profile->UsesBlePower());
	TestTrue(TEXT("power alone is enough"), Profile->UsesBle());
	Profile->bBlePowerAuto = false;
	TestFalse(TEXT("autoconnect off: remembered but unused"), Profile->UsesBlePower());
	TestFalse(TEXT("off device never counts"), Profile->UsesBle());
	Profile->BlePowerId.Reset();
	Profile->bBlePowerAuto = true;
	TestFalse(TEXT("automatic needs no Bluetooth"), Profile->UsesBlePower());
	Profile->BleCadenceId = TEXT("CSC");
	TestTrue(TEXT("cadence with autoconnect"), Profile->UsesBle());
	Profile->bBleCadenceAuto = false;
	TestFalse(TEXT("cadence switched off"), Profile->UsesBle());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleChoicesTest, "Wattlands.Ble.Choices",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleChoicesTest::RunTest(const FString& Parameters)
{
	using WLBle::EChannel;
	TArray<WLBle::FDevice> Devices;
	WLBle::AddOrUpdateDevice(Devices, { TEXT("KICKR"), TEXT("Trainer"), -50, WLBle::ServiceFtms });
	WLBle::AddOrUpdateDevice(Devices, { TEXT("POWER"), TEXT("Powermeter"), -70, WLBle::ServiceCyclingPower });
	WLBle::AddOrUpdateDevice(Devices, { TEXT("STRAP"), TEXT("Gurt"), -60, WLBle::ServiceHeartRate });
	WLBle::AddOrUpdateDevice(Devices, { TEXT("CSC"), TEXT("Sensor"), -80, WLBle::ServiceSpeedCadence });
	// Advertisement without services: stays selectable, otherwise the device would be unreachable via the list
	WLBle::AddOrUpdateDevice(Devices, { TEXT("UNKNOWN"), TEXT("Unbekannt"), -90 });
	// ... but a nameless one without services helps nobody, the scan finds plenty of those
	WLBle::AddOrUpdateDevice(Devices, { TEXT("BLOB"), TEXT(""), -95 });
	// Advertisement without name: the id serves as label
	WLBle::AddOrUpdateDevice(Devices, { TEXT("AABBCCDDEEFF"), TEXT(""), -75, WLBle::ServiceHeartRate });

	// Order: automatic, off, then the devices of the channel (48.2: the matching service first, the
	// named devices without services after it), unknown ones everywhere
	TestEqual(TEXT("Power"), WLBle::Choices(EChannel::Power, Devices),
		TArray<FString>{ TEXT(""), TEXT("off"), TEXT("KICKR"), TEXT("POWER"), TEXT("UNKNOWN") });
	TestEqual(TEXT("Heart rate"), WLBle::Choices(EChannel::HeartRate, Devices),
		TArray<FString>{ TEXT(""), TEXT("off"), TEXT("STRAP"), TEXT("AABBCCDDEEFF"), TEXT("UNKNOWN") });
	TestEqual(TEXT("Cadence"), WLBle::Choices(EChannel::Cadence, Devices),
		TArray<FString>{ TEXT(""), TEXT("off"), TEXT("CSC"), TEXT("UNKNOWN") });

	// 48.2: the device chosen before stays listed even when it is nameless and advertises no service
	TestEqual(TEXT("chosen nameless device"), WLBle::Choices(EChannel::HeartRate, Devices, TEXT("BLOB")),
		TArray<FString>{ TEXT(""), TEXT("off"), TEXT("STRAP"), TEXT("AABBCCDDEEFF"), TEXT("UNKNOWN"), TEXT("BLOB") });

	// 48.2: without an advertisement for longer than StaleSeconds a device leaves the list, a connected one stays
	TArray<WLBle::FDevice> Aged = Devices;
	for (WLBle::FDevice& Device : Aged)
	{
		if (Device.Id == TEXT("STRAP") || Device.Id == TEXT("CSC"))
		{
			Device.LastSeen = FPlatformTime::Seconds() - WLBle::StaleSeconds - 1.0;
		}
	}
	TestEqual(TEXT("stale strap gone"), WLBle::Choices(EChannel::HeartRate, Aged),
		TArray<FString>{ TEXT(""), TEXT("off"), TEXT("AABBCCDDEEFF"), TEXT("UNKNOWN") });
	WLBle::SetDeviceConnected(Aged, TEXT("STRAP"), true);
	TestEqual(TEXT("connected strap stays"), WLBle::Choices(EChannel::HeartRate, Aged),
		TArray<FString>{ TEXT(""), TEXT("off"), TEXT("STRAP"), TEXT("AABBCCDDEEFF"), TEXT("UNKNOWN") });
	// ... the mark keeps a device from ageing out, it does not widen its channel: a trainer is no strap
	TArray<WLBle::FDevice> InUse = Devices;
	WLBle::SetDeviceConnected(InUse, TEXT("KICKR"), true);
	TestEqual(TEXT("connected trainer stays in Power"), WLBle::Choices(EChannel::Power, InUse),
		TArray<FString>{ TEXT(""), TEXT("off"), TEXT("KICKR"), TEXT("POWER"), TEXT("UNKNOWN") });
	TestFalse(TEXT("connected trainer is no pulse"), WLBle::Choices(EChannel::HeartRate, InUse).Contains(TEXT("KICKR")));

	// Label: signal strength to the id; if the device is missing, the remembered name stays
	TestEqual(TEXT("found"), WLBle::DeviceLabel(Devices, TEXT("STRAP"), TEXT("")), FString(TEXT("Gurt (-60 dBm)")));
	TestEqual(TEXT("without name"), WLBle::DeviceLabel(Devices, TEXT("AABBCCDDEEFF"), TEXT("")), FString(TEXT("AABBCCDD (-75 dBm)")));
	TestEqual(TEXT("gone"), WLBle::DeviceLabel(Devices, TEXT("ALT"), TEXT("Alter Trainer")), FString(TEXT("Alter Trainer")));
	return true;
}

// 56.2: which device serves a channel - the green card on the device page and its "Automatisch · name"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleChannelTest, "Wattlands.Ble.Channel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleChannelTest::RunTest(const FString& Parameters)
{
	using namespace WLBle;
	TArray<FDevice> Devices;
	AddOrUpdateDevice(Devices, { TEXT("a"), TEXT("KICKR CORE"), -48, ServiceFtms, 0 });
	AddOrUpdateDevice(Devices, { TEXT("b"), TEXT("HRM-Dual"), -58, ServiceHeartRate, 0 });
	AddOrUpdateDevice(Devices, { TEXT("c"), TEXT("Speed Sensor 2"), -75, ServiceSpeedCadence, 0 });
	TestTrue(TEXT("nothing connected: no power"), ChannelDevice(EChannel::Power, Devices, false, TEXT("KICKR CORE")).IsEmpty());
	TestTrue(TEXT("nothing connected: no pulse"), ChannelDevice(EChannel::HeartRate, Devices, false, FString()).IsEmpty());
	TestTrue(TEXT("nothing connected: no cadence"), ChannelDevice(EChannel::Cadence, Devices, false, FString()).IsEmpty());
	// The power connection names the power channel, and cadence falls back to it (the trainer reports it)
	TestEqual(TEXT("power"), ChannelDevice(EChannel::Power, Devices, true, TEXT("KICKR CORE")), FString(TEXT("KICKR CORE")));
	TestEqual(TEXT("cadence from the trainer"), ChannelDevice(EChannel::Cadence, Devices, true, TEXT("KICKR CORE")), FString(TEXT("KICKR CORE")));
	TestTrue(TEXT("found is not connected"), ChannelDevice(EChannel::HeartRate, Devices, true, TEXT("KICKR CORE")).IsEmpty());
	// A connected strap and a connected cadence sensor serve their own channel
	Devices[1].bConnected = true;
	Devices[2].bConnected = true;
	TestEqual(TEXT("pulse from the strap"), ChannelDevice(EChannel::HeartRate, Devices, true, TEXT("KICKR CORE")), FString(TEXT("HRM-Dual")));
	TestEqual(TEXT("cadence from its own sensor"), ChannelDevice(EChannel::Cadence, Devices, true, TEXT("KICKR CORE")), FString(TEXT("Speed Sensor 2")));
	// Without a name the id stands in, so the card never says "connected" to nothing
	Devices[1].Name.Reset();
	TestEqual(TEXT("unnamed strap"), ChannelDevice(EChannel::HeartRate, Devices, false, FString()), FString(TEXT("b")));
	// 101.1: the entry behind the name carries the battery of the card
	Devices[1].Battery = 84;
	const FDevice* Strap = ChannelDeviceInfo(EChannel::HeartRate, Devices);
	TestTrue(TEXT("strap entry behind the name"), Strap != nullptr && Strap->Battery == 84);
	TestTrue(TEXT("no power entry without a connected trainer"), ChannelDeviceInfo(EChannel::Power, Devices) == nullptr);
	return true;
}

// 101.1: the battery level, its warning threshold and the label the menus show
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleBatteryTest, "Wattlands.Ble.Battery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleBatteryTest::RunTest(const FString& Parameters)
{
	using namespace WLBle;
	TArray<FDevice> Devices;
	AddOrUpdateDevice(Devices, { TEXT("STRAP"), TEXT("Polar H10"), -55, ServiceHeartRate });
	TestEqual(TEXT("unknown at first"), BatteryLevel(Devices, TEXT("STRAP")), INDEX_NONE);

	// The Battery Service (0x2A19) reports a percentage; the id matches as everywhere else in the list
	SetDeviceBattery(Devices, TEXT("strap"), 84);
	TestEqual(TEXT("level stored"), BatteryLevel(Devices, TEXT("STRAP")), 84);
	SetDeviceBattery(Devices, TEXT("STRAP"), 101); // a broken packet must not become a level
	TestEqual(TEXT("out of range ignored"), BatteryLevel(Devices, TEXT("STRAP")), 84);
	SetDeviceBattery(Devices, TEXT("OTHER"), 40); // an id not in the list changes nothing
	TestEqual(TEXT("unknown id ignored"), BatteryLevel(Devices, TEXT("OTHER")), INDEX_NONE);
	// A later advertisement updates the entry but keeps what was read from the device
	AddOrUpdateDevice(Devices, { TEXT("STRAP"), TEXT(""), -40 });
	TestEqual(TEXT("battery survives an advertisement"), BatteryLevel(Devices, TEXT("STRAP")), 84);
	// 101.1: a level only exists while connected - the service is unreadable otherwise
	Devices[0].bConnected = true;
	SetDeviceConnected(Devices, TEXT("STRAP"), false);
	TestEqual(TEXT("disconnect clears the level"), BatteryLevel(Devices, TEXT("STRAP")), INDEX_NONE);

	// Low means "known and under 10 %"; an unknown level is no warning
	TestTrue(TEXT("9 % is low"), IsLowBattery(9));
	TestTrue(TEXT("0 % is low"), IsLowBattery(0));
	TestFalse(TEXT("10 % is not low"), IsLowBattery(10));
	TestFalse(TEXT("an unknown level is never low"), IsLowBattery(INDEX_NONE));

	TestEqual(TEXT("label"), BatteryLabel(84), FString(TEXT("Batterie 84 %")));
	TestEqual(TEXT("label english"), BatteryLabel(84, 1), FString(TEXT("Battery 84 %")));
	TestTrue(TEXT("no label without a level"), BatteryLabel(INDEX_NONE).IsEmpty());
	return true;
}

// 101.1: a stale pairing mark keeps the automatic search off a device that cannot connect until the
// user removes the entry in macOS; a working connection clears it again
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBlePairingTest, "Wattlands.Ble.Pairing",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBlePairingTest::RunTest(const FString& Parameters)
{
	using namespace WLBle;
	TArray<FDevice> Devices;
	AddOrUpdateDevice(Devices, { TEXT("H10"), TEXT("Polar H10"), -55, ServiceHeartRate });
	TestFalse(TEXT("no problem at first"), PairingStale(Devices, TEXT("H10")));
	SetDevicePairingStale(Devices, TEXT("h10"), true);
	TestTrue(TEXT("marked"), PairingStale(Devices, TEXT("H10")));
	AddOrUpdateDevice(Devices, { TEXT("H10"), TEXT(""), -40 }); // the next advertisement keeps the entry
	TestTrue(TEXT("mark survives an advertisement"), PairingStale(Devices, TEXT("H10")));
	SetDevicePairingStale(Devices, TEXT("H10"), false);
	TestFalse(TEXT("cleared after a working connection"), PairingStale(Devices, TEXT("H10")));
	return true;
}

// 131.1: Click v2 frame bits to buttons, and the edge queue between the BLE thread and the game thread
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLBleClickButtonsTest, "Wattlands.Ble.ClickButtons",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLBleClickButtonsTest::RunTest(const FString& Parameters)
{
	using namespace WLBle;
	using namespace WLBleParse;
	TestEqual(TEXT("left"), ClickButtonForBit(ClickLeft), EButton::Left);
	TestEqual(TEXT("right"), ClickButtonForBit(ClickRight), EButton::Right);
	TestEqual(TEXT("up"), ClickButtonForBit(ClickUp), EButton::Up);
	TestEqual(TEXT("down"), ClickButtonForBit(ClickDown), EButton::Down);
	TestEqual(TEXT("plus"), ClickButtonForBit(ClickPlus), EButton::Plus);
	TestEqual(TEXT("minus"), ClickButtonForBit(ClickMinus), EButton::Minus);
	TestEqual(TEXT("A"), ClickButtonForBit(ClickA), EButton::A);
	TestEqual(TEXT("B"), ClickButtonForBit(ClickB), EButton::B);
	TestEqual(TEXT("Y"), ClickButtonForBit(ClickY), EButton::Y);
	TestEqual(TEXT("Z"), ClickButtonForBit(ClickZ), EButton::Z);
	TestEqual(TEXT("unknown bit"), ClickButtonForBit(1u << 20), EButton::None);

	// FIFO queue, oldest edge first; None is never queued
	while (TakeButton() != EButton::None)
	{
	}
	PushButton(EButton::None);
	PushButton(EButton::Left);
	PushButton(EButton::Z);
	TestEqual(TEXT("first queued"), TakeButton(), EButton::Left);
	TestEqual(TEXT("second queued"), TakeButton(), EButton::Z);
	TestEqual(TEXT("empty queue"), TakeButton(), EButton::None);
	return true;
}

#endif
