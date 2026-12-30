#include "WLBle.h"
#include "WLBleParse.h"
#include "Mac/MacSystemIncludes.h" // Carbon also has an FVector, the macro works around the conflict
#include "Apple/PreAppleSystemHeaders.h"
#import <CoreBluetooth/CoreBluetooth.h>
#include "Apple/PostAppleSystemHeaders.h"

#include <atomic>
#include <dispatch/dispatch.h>

// CoreBluetooth calls only on this serial queue; the game thread reads the atomics and the
// locked device list. No ARC: retain/release by hand as in the engine (AvfMediaCaptureHelper).
static dispatch_queue_t GQueue = nullptr;
static std::atomic<int32> GState(static_cast<int32>(WLBle::EState::Unknown));
static std::atomic<bool> GConnected(false);
static FCriticalSection GDevicesLock;
static TArray<WLBle::FDevice> GDeviceList;
static FCriticalSection GNameLock;
static FString GConnectedName;

// FTMS: what last arrived, with timestamp; old values fall back to 0 after a few seconds,
// so that a sleeping trainer does not show frozen power.
static std::atomic<bool> GWatchFtms(false);
// automatic power search: off when the ride runs over the UDP bridge (a heart rate strap or
// cadence sensor alone does not switch it on)
static std::atomic<bool> GWatchPower(false);
static std::atomic<float> GWatts(0.f);
static std::atomic<float> GCadence(0.f);      // power source
static std::atomic<float> GSensorCadence(0.f); // cadence sensor (0x1816)
static std::atomic<float> GHeartRate(0.f);
static std::atomic<double> GLastWatts(-1.0e9);
static std::atomic<double> GLastCadence(-1.0e9);
static std::atomic<double> GLastSensorCadence(-1.0e9);
static std::atomic<double> GLastPulse(-1.0e9);
static std::atomic<bool> GControl(false); // control point (0x2AD9) found on the power source
// Spindown/calibration (2.6): 0 = not started, 1 = running, 2 = done, 3 = error, 4 = stop pedaling
static std::atomic<int32> GSpinDown(0);
// 2.8: buttons of the Click remote; edges go into WLBle::PushButton, the game thread picks them up
static std::atomic<bool> GWatchButtons(false);

// The Click advertises a service of its own; the short form of the UUID would only be "0000"
static NSString* FullUuid(CBUUID* Uuid)
{
	return [[Uuid UUIDString] lowercaseString];
}

static bool IsClickService(CBUUID* Uuid)
{
	return [FullUuid(Uuid) isEqualToString:@"00000001-19ca-4651-86e5-fa29dcdd09d1"];
}

// 131.1: Click v2 pods advertise the vendor service 0xFC82 (the 19ca service only lives inside it).
// CoreBluetooth hands out a 16-bit CBUUID as "FC82", the full 128-bit form carries FC82 at position 4.
static bool IsClickV2Service(CBUUID* Uuid)
{
	NSString* Full = [Uuid UUIDString];
	NSString* Short = Full.length >= 8 ? [Full substringWithRange:NSMakeRange(4, 4)] : Full;
	return [Short caseInsensitiveCompare:@"FC82"] == NSOrderedSame;
}

// 131.1: Click manufacturer data byte after the company id 0x094A (0x09 = Click v1, 0x0A right, 0x0B left)
static constexpr uint8 ClickSideV1 = 0x09;
static constexpr uint8 ClickSideRight = 0x0A;
static constexpr uint8 ClickSideLeft = 0x0B;

static const TCHAR* ClickSideLabel(uint8 Side)
{
	return Side == ClickSideLeft ? TEXT(" left") : Side == ClickSideRight ? TEXT(" right") : TEXT("");
}

// 131.1: full UUID keys of the Click characteristics (the buttons link keys them by full UUID)
static NSString* const ClickNotifyUuid = @"00000002-19ca-4651-86e5-fa29dcdd09d1";
static NSString* const ClickControlUuid = @"00000003-19ca-4651-86e5-fa29dcdd09d1";
static NSString* const ClickOadUuid = @"00000100-19ca-4651-86e5-fa29dcdd09d1";

static bool IsOff(NSString* Wanted)
{
	return Wanted != nil && [Wanted isEqualToString:@"off"];
}

// Choice from the device picker (UUID) against a discovered device; nil = automatic
static bool IsWanted(NSString* Wanted, CBPeripheral* Peripheral)
{
	return Wanted != nil && !IsOff(Wanted)
		&& [Wanted caseInsensitiveCompare:[[Peripheral identifier] UUIDString]] == NSOrderedSame;
}

static FString ToFString(NSString* Value)
{
	return Value ? FString(UTF8_TO_TCHAR([Value UTF8String])) : FString();
}

static NSString* ToNSString(const FString& Value)
{
	return [NSString stringWithUTF8String:TCHAR_TO_UTF8(*Value)];
}

// 48.2: keep the device list's connection mark in step; the list is read on the game thread, the
// CoreBluetooth objects above stay on GQueue
static void MarkDeviceConnected(CBPeripheral* Peripheral, bool bConnected)
{
	FScopeLock Lock(&GDevicesLock);
	WLBle::SetDeviceConnected(GDeviceList, ToFString([[Peripheral identifier] UUIDString]), bConnected);
}

// 101.1: battery level (0x2A19) into the same list, so the device page can show it
static void MarkDeviceBattery(CBPeripheral* Peripheral, int32 Level)
{
	FScopeLock Lock(&GDevicesLock);
	WLBle::SetDeviceBattery(GDeviceList, ToFString([[Peripheral identifier] UUIDString]), Level);
}

// 101.1: a stale pairing (macOS keeps a bond the device has dropped) makes every attempt fail the same
// way; true the first time, so the log names it once instead of on each retry
static bool MarkDevicePairingStale(CBPeripheral* Peripheral)
{
	FScopeLock Lock(&GDevicesLock);
	const FString Id = ToFString([[Peripheral identifier] UUIDString]);
	const bool bNew = !WLBle::PairingStale(GDeviceList, Id);
	WLBle::SetDevicePairingStale(GDeviceList, Id, true);
	return bNew;
}

static bool StalePairingFor(CBPeripheral* Peripheral)
{
	FScopeLock Lock(&GDevicesLock);
	return WLBle::PairingStale(GDeviceList, ToFString([[Peripheral identifier] UUIDString]));
}

// 101.1: a connection that worked cannot be fighting a stale pairing any more
static void ClearDevicePairingStale(CBPeripheral* Peripheral)
{
	FScopeLock Lock(&GDevicesLock);
	WLBle::SetDevicePairingStale(GDeviceList, ToFString([[Peripheral identifier] UUIDString]), false);
}

// 101.1: a sensor connect that neither succeeds nor fails occupies the slot for the whole session - no
// data, no retry, no log (a stale pairing hangs exactly like that). After this time the attempt is
// dropped and the search starts over; a strap advertises again within a second.
static constexpr double SensorConnectTimeout = 12.0;

// Short form of the standard UUID: 00002AD2-0000-1000-8000-00805F9B34FB -> 2AD2
static NSString* ShortUuid(CBUUID* Uuid)
{
	NSString* Full = [Uuid UUIDString];
	return Full.length >= 8 ? [Full substringWithRange:NSMakeRange(4, 4)] : Full;
}

// 131.1: one Click connection. v1 is a single pod; Click v2 is a pair (left and right pod, both named
// "Zwift Click", the side byte in the manufacturer data), so two connections.
struct FClickSlot
{
	CBPeripheral* Peripheral;             // nil = free
	NSMutableDictionary* Characteristics; // full UUID -> CBCharacteristic
	bool bV2;
	uint8 Side;
	bool bUnlocked;  // handshake written
	bool bAcked;     // FF 04 00 sent
	bool bResetSent; // reset sent for a stop notice or an idle pod
	int32 Attempts;  // give up after a few failed attempts instead of scanning every second
	int32 Retries;   // failed handshake writes
	double Activity; // CFAbsoluteTime of the last frame from this pod
};

@interface WLBleDelegate : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate>
{
@public
	CBCentralManager* Central;
	// Two connections: power (trainer 0x1826 or power meter 0x1818) and
	// alongside it a heart rate strap (0x180D) or cadence sensor (0x1816). Each role has its own
	// state; for a third channel (separate power/cadence) this becomes a list (2.5)
	CBPeripheral* Connected;
	double ConnectedAt;
	NSMutableDictionary* Peripherals; // UUID from the scan -> CBPeripheral
	int ConnectAttempts; // only the first attempt is logged, otherwise a sleeping trainer spams
	// 2.3: power meter without FTMS gets its turn after a grace period if no trainer shows up
	CBPeripheral* PowerMeter;
	bool bFtmsSeen;
	bool bPowerGrace;
	bool bScanWanted;
	bool bReconnect;
	NSMutableDictionary* Characteristics; // short UUID -> CBCharacteristic of the power source
	WLBleParse::FLinkCranks Cranks; // 98.4: crank state of the power connection
	bool bControlRequested;
	bool bControlAcked;
	CBPeripheral* Sensor; // second connection: heart rate strap or cadence sensor
	NSMutableDictionary* SensorCharacteristics;
	WLBleParse::FLinkCranks SensorCranks;
	NSUInteger SensorServices; // services of the connected sensor, for "off" and the device picker
	double SensorConnectStarted; // 101.1: CFAbsoluteTime of the current sensor connect attempt
	// 2.5 device picker: nil = automatic as before, @"off" = off, otherwise the UUID of the chosen device
	NSString* WantedPower;
	NSString* WantedPulse;
	NSString* WantedCadence;
	bool bPairing; // pairing screen open: scanning continues even when both connections are up
	// 2.8/131.1: Click remotes, third and fourth connection without measurements (v1: slot 0; v2: left 0, right 1)
	FClickSlot ClickSlots[2];
	bool bClickV2Seen; // a v2 pod advertised: both pods of the pair are wanted
	WLBleParse::FClickButtons ClickButtons; // 131.1: edge state shared by the two pods (mirrored presses)
}
- (void)startScan;
- (void)connectPower:(CBPeripheral*)peripheral;
- (void)detachPower;
- (void)connectSensor:(CBPeripheral*)peripheral services:(NSUInteger)Services replace:(bool)bReplace;
- (void)startConnectTimeout:(CBPeripheral*)peripheral;
- (void)detachSensor;
- (void)setWanted:(WLBle::EChannel)Channel value:(NSString*)Value;
- (void)applyWanted:(WLBle::EChannel)Channel;
- (CBPeripheral*)peripheralForWanted:(NSString*)Wanted;
- (int32)clickSlotFor:(CBPeripheral*)peripheral;
- (int32)freeClickSlot:(uint8)Side;
- (void)clickHandshake:(int32)Slot;
- (void)clickWrite:(int32)Slot data:(const TArray<uint8>&)Data;
- (void)clickAck:(int32)Slot;
- (void)clickStopped:(int32)Slot;
- (void)clickKeepalive:(int32)Slot;
- (void)dropClick:(int32)Slot failed:(bool)bFailed;
@end

@implementation WLBleDelegate

- (instancetype)init
{
	self = [super init];
	if (self)
	{
		Central = nil;
		Connected = nil;
		ConnectedAt = 0.0;
		Peripherals = [[NSMutableDictionary alloc] init];
		ConnectAttempts = 0;
		PowerMeter = nil;
		bFtmsSeen = false;
		bPowerGrace = false;
		bScanWanted = false;
		bReconnect = false;
		Characteristics = [[NSMutableDictionary alloc] init];
		bControlRequested = false;
		bControlAcked = false;
		Sensor = nil;
		SensorCharacteristics = [[NSMutableDictionary alloc] init];
		SensorServices = 0;
		SensorConnectStarted = 0.0;
		WantedPower = nil;
		WantedPulse = nil;
		WantedCadence = nil;
		bPairing = false;
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			ClickSlots[Slot].Peripheral = nil;
			ClickSlots[Slot].Characteristics = [[NSMutableDictionary alloc] init];
			ClickSlots[Slot].bV2 = false;
			ClickSlots[Slot].Side = 0;
			ClickSlots[Slot].bUnlocked = false;
			ClickSlots[Slot].bAcked = false;
			ClickSlots[Slot].bResetSent = false;
			ClickSlots[Slot].Attempts = 0;
			ClickSlots[Slot].Retries = 0;
			ClickSlots[Slot].Activity = 0.0;
			ClickButtons.Held[Slot] = 0;
		}
		bClickV2Seen = false;
	}
	return self;
}

- (int32)clickSlotFor:(CBPeripheral*)peripheral
{
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		if (ClickSlots[Slot].Peripheral == peripheral)
		{
			return Slot;
		}
	}
	return -1;
}

// 131.1: left pod -> slot 0, right pod -> slot 1; a v1 Click or a pod without side byte takes the first free slot
- (int32)freeClickSlot:(uint8)Side
{
	if (Side == ClickSideLeft || Side == ClickSideRight)
	{
		const int32 Slot = Side == ClickSideLeft ? 0 : 1;
		return ClickSlots[Slot].Peripheral == nil && ClickSlots[Slot].Attempts < 5 ? Slot : -1;
	}
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		if (ClickSlots[Slot].Peripheral == nil && ClickSlots[Slot].Attempts < 5)
		{
			return Slot;
		}
	}
	return -1;
}

- (void)connectTracked:(CBPeripheral*)peripheral
{
	if (Connected != nil || peripheral == Sensor)
	{
		return; // one device cannot be power source and sensor at the same time
	}
	[self connectPower:peripheral];
}

// Set the power source; a differing old connection is released (the device picker switches the device)
- (void)connectPower:(CBPeripheral*)peripheral
{
	if (Connected == peripheral || peripheral == Sensor)
	{
		return;
	}
	[self detachPower];
	Connected = [peripheral retain];
	bReconnect = true;
	bScanWanted = false;
	[Central stopScan];
	[Central connectPeripheral:peripheral options:nil];
}

- (void)detachPower
{
	if (Connected == nil)
	{
		return;
	}
	CBPeripheral* Old = Connected;
	Connected = nil;
	bReconnect = false;
	Old.delegate = nil;
	MarkDeviceConnected(Old, false);
	[Central cancelPeripheralConnection:Old];
	[Old release];
	GConnected = false;
	GControl = false;
	GSpinDown = 0;
	{
		FScopeLock Lock(&GNameLock);
		GConnectedName.Reset();
	}
	[Characteristics removeAllObjects];
	bControlRequested = false;
	bControlAcked = false;
	GLastWatts = -1.0e9; // immediately 0 W instead of the values of the old device
}

- (bool)isTracked:(CBPeripheral*)peripheral
{
	return peripheral == Connected || peripheral == Sensor || [self clickSlotFor:peripheral] >= 0;
}

- (void)connectSensor:(CBPeripheral*)peripheral services:(NSUInteger)Services replace:(bool)bReplace
{
	if (Sensor == peripheral || peripheral == Connected)
	{
		return;
	}
	if (Sensor != nil)
	{
		// a chosen device stays until the user picks something else in pairing; an
		// automatically found connection replaces the choice immediately
		if (!bReplace && (IsWanted(WantedPulse, Sensor) || IsWanted(WantedCadence, Sensor)))
		{
			return;
		}
		[self detachSensor];
	}
	Sensor = [peripheral retain];
	SensorServices = Services;
	[Central connectPeripheral:peripheral options:nil];
	[self startConnectTimeout:peripheral];
}

// 101.1: see SensorConnectTimeout
- (void)startConnectTimeout:(CBPeripheral*)peripheral
{
	SensorConnectStarted = CFAbsoluteTimeGetCurrent();
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(SensorConnectTimeout * NSEC_PER_SEC)), GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		// only the attempt this timer was started for: a later attempt moved the start time on, and a
		// connection that came up in time is left alone (the slot still holds the device after connecting)
		const bool bPending = Sensor == peripheral && peripheral.state != CBPeripheralStateConnected
			&& CFAbsoluteTimeGetCurrent() - SensorConnectStarted >= SensorConnectTimeout - 0.5;
		if (bPending)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL BLE connection timed out %s"), *ToFString(peripheral.name));
			[self detachSensor];
			[self updateScan];
		}
		[Pool release];
	});
}

- (void)detachSensor
{
	if (Sensor == nil)
	{
		return;
	}
	Sensor.delegate = nil;
	[Central cancelPeripheralConnection:Sensor];
	MarkDeviceConnected(Sensor, false);
	[Sensor release];
	Sensor = nil;
	SensorServices = 0;
	[SensorCharacteristics removeAllObjects];
	SensorCranks = WLBleParse::FLinkCranks();
	GLastSensorCadence = -1.0e9;
	GLastPulse = -1.0e9;
}

// Scanning runs as long as a role is missing and not switched off; the device picker stops it
// once both connections are up. Without a heart rate strap it stays on so that a strap switched on
// later is still found ("Puls: Aus" ends this).
- (void)updateScan
{
	if (!GWatchFtms)
	{
		return;
	}
	const bool bNeedPower = Connected == nil && !IsOff(WantedPower) && (GWatchPower || WantedPower != nil);
	const bool bNeedSensor = Sensor == nil && !(IsOff(WantedPulse) && IsOff(WantedCadence));
	// 131.1: a v2 pair needs both pods, a v1 Click only one
	const int32 ClickWanted = bClickV2Seen ? 2 : 1;
	bool bNeedButtons = false;
	for (int32 Slot = 0; GWatchButtons && Slot < ClickWanted; ++Slot)
	{
		bNeedButtons = bNeedButtons || (ClickSlots[Slot].Peripheral == nil && ClickSlots[Slot].Attempts < 5);
	}
	const bool bNeeded = bPairing || bNeedPower || bNeedSensor || bNeedButtons;
	bScanWanted = bNeeded;
	if (Central == nil || Central.state != CBManagerStatePoweredOn)
	{
		return; // the state change starts the scan as soon as Bluetooth is ready
	}
	if (bNeeded)
	{
		[self startScan];
	}
	else
	{
		[Central stopScan];
	}
}

// Apply the choice; Value is a UUID, @"off" or nil (automatic). Comes from an
// autorelease pool of the calling queue function and is retained here.
- (void)setWanted:(WLBle::EChannel)Channel value:(NSString*)Value
{
	NSString** Slot = Channel == WLBle::EChannel::Power ? &WantedPower
		: Channel == WLBle::EChannel::HeartRate ? &WantedPulse : &WantedCadence;
	if (*Slot == Value || (*Slot != nil && Value != nil && [*Slot isEqualToString:Value]))
	{
		[self updateScan];
		return;
	}
	[Value retain];
	[*Slot release];
	*Slot = Value;
	[self applyWanted:Channel];
	[self updateScan];
}

// What the choice means immediately: connect the chosen device now, "off" disconnects the affected connection
- (void)applyWanted:(WLBle::EChannel)Channel
{
	if (Channel == WLBle::EChannel::Power)
	{
		if (IsOff(WantedPower))
		{
			[self detachPower];
		}
		else if (WantedPower != nil)
		{
			CBPeripheral* Peripheral = [self peripheralForWanted:WantedPower];
			if (Peripheral != nil)
			{
				[self connectPower:Peripheral];
			}
		}
		// automatic: the running connection stays until it ends
		return;
	}
	NSString* Wanted = Channel == WLBle::EChannel::HeartRate ? WantedPulse : WantedCadence;
	// "Off" leaves no old measurement standing
	if (IsOff(WantedPulse))
	{
		GLastPulse = -1.0e9;
	}
	if (IsOff(WantedCadence))
	{
		GLastSensorCadence = -1.0e9;
	}
	if (Wanted != nil && !IsOff(Wanted))
	{
		CBPeripheral* Peripheral = [self peripheralForWanted:Wanted];
		if (Peripheral != nil)
		{
			[self connectSensor:Peripheral services:0 replace:true]; // services come with the next advertisement
		}
	}
	// "off" disconnects the sensor when it only still provides services that are no longer wanted
	if (Sensor == nil || SensorServices == 0)
	{
		return; // services unknown: keep it connected when in doubt
	}
	const bool bPulseUsed = (SensorServices & WLBle::ServiceHeartRate) != 0 && !IsOff(WantedPulse);
	const bool bCadenceUsed = (SensorServices & WLBle::ServiceSpeedCadence) != 0 && !IsOff(WantedCadence);
	if (!bPulseUsed && !bCadenceUsed)
	{
		[self detachSensor];
	}
}

// Device for a remembered UUID: from the scan or from macOS (known even after a restart)
- (CBPeripheral*)peripheralForWanted:(NSString*)Wanted
{
	CBPeripheral* Peripheral = [Peripherals objectForKey:[Wanted uppercaseString]];
	if (Peripheral == nil)
	{
		NSUUID* Uuid = [[[NSUUID alloc] initWithUUIDString:Wanted] autorelease];
		NSArray* Known = Uuid ? [Central retrievePeripheralsWithIdentifiers:@[ Uuid ]] : @[];
		Peripheral = Known.count > 0 ? (CBPeripheral*)Known[0] : nil;
		if (Peripheral != nil)
		{
			[Peripherals setObject:Peripheral forKey:[Wanted uppercaseString]];
		}
	}
	return Peripheral;
}

- (void)dropPowerCandidate
{
	if (PowerMeter != nil)
	{
		[PowerMeter release];
		PowerMeter = nil;
	}
}

- (void)startScan
{
	if (Central != nil && Central.state == CBManagerStatePoweredOn)
	{
		// Duplicates deliver updated signal strengths; AddOrUpdateDevice deduplicates the list
		[Central scanForPeripheralsWithServices:nil options:@{ CBCentralManagerScanOptionAllowDuplicatesKey: @YES }];
	}
}

- (void)centralManagerDidUpdateState:(CBCentralManager*)central
{
	WLBle::EState State = WLBle::EState::Unknown;
	switch (central.state)
	{
	case CBManagerStatePoweredOn: State = WLBle::EState::Ready; break;
	case CBManagerStateUnsupported: State = WLBle::EState::Unsupported; break;
	case CBManagerStateUnauthorized: State = WLBle::EState::Unauthorized; break;
	case CBManagerStatePoweredOff: State = WLBle::EState::Off; break;
	default: break; // unknown and resetting
	}
	GState = static_cast<int32>(State);
	UE_LOG(LogTemp, Display, TEXT("WL BLE state %s"), WLBle::StateName(State));
	if (State == WLBle::EState::Ready)
	{
		if (bScanWanted)
		{
			[self startScan];
		}
		// reconnect by itself after "Bluetooth off"
		if (bReconnect && Connected != nil && !GConnected)
		{
			[Central connectPeripheral:Connected options:nil];
		}
		if (Sensor != nil && Sensor.state != CBPeripheralStateConnected)
		{
			[Central connectPeripheral:Sensor options:nil];
			[self startConnectTimeout:Sensor]; // 101.1: the same attempt can hang instead of failing
		}
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			CBPeripheral* Pod = ClickSlots[Slot].Peripheral;
			if (Pod != nil && Pod.state != CBPeripheralStateConnected)
			{
				[Central connectPeripheral:Pod options:nil];
			}
		}
	}
	else
	{
		GConnected = false;
	}
}

- (void)centralManager:(CBCentralManager*)central didDiscoverPeripheral:(CBPeripheral*)peripheral
	advertisementData:(NSDictionary<NSString*, id>*)advertisementData RSSI:(NSNumber*)RSSI
{
	(void)central;
	NSString* Name = (NSString*)advertisementData[CBAdvertisementDataLocalNameKey];
	if (Name.length == 0)
	{
		Name = peripheral.name;
	}
	WLBle::FDevice Device;
	Device.Id = ToFString([[peripheral identifier] UUIDString]);
	Device.Name = ToFString(Name);
	Device.Rssi = RSSI ? RSSI.intValue : INDEX_NONE; // no fake 0 dBm value without a measurement
	// 24.8: the manufacturer data starts with the 16-bit company identifier (little endian, Bluetooth SIG);
	// the module keeps the number and names it in the UI language
	NSData* ManufacturerData = (NSData*)advertisementData[CBAdvertisementDataManufacturerDataKey];
	// 131.1: the Click side byte follows the company id: 0x0A right, 0x0B left, 0x09 v1
	uint8 ClickSide = 0;
	if (ManufacturerData.length >= 2)
	{
		const uint8* Bytes = static_cast<const uint8*>(ManufacturerData.bytes);
		Device.CompanyId = int32(Bytes[0]) | (int32(Bytes[1]) << 8);
		if (ManufacturerData.length >= 3 && Device.CompanyId == 0x094A)
		{
			ClickSide = Bytes[2];
		}
	}
	bool bFitnessMachine = false;
	bool bCyclingPower = false;
	bool bHeartStrap = false;
	bool bSpeedCadence = false;
	bool bClickV2 = ClickSide == ClickSideLeft || ClickSide == ClickSideRight;
	bool bClick = bClickV2 || ClickSide == ClickSideV1;
	for (CBUUID* Service in (NSArray*)advertisementData[CBAdvertisementDataServiceUUIDsKey])
	{
		NSString* Uuid = ShortUuid(Service);
		if ([Uuid isEqualToString:@"1826"]) { bFitnessMachine = true; Device.Services |= WLBle::ServiceFtms; }
		if ([Uuid isEqualToString:@"1818"]) { bCyclingPower = true; Device.Services |= WLBle::ServiceCyclingPower; }
		if ([Uuid isEqualToString:@"180D"]) { bHeartStrap = true; Device.Services |= WLBle::ServiceHeartRate; }
		if ([Uuid isEqualToString:@"1816"]) { bSpeedCadence = true; Device.Services |= WLBle::ServiceSpeedCadence; }
		if (IsClickService(Service)) { bClick = true; }
		if (IsClickV2Service(Service)) { bClick = true; bClickV2 = true; }
	}
	{
		FScopeLock Lock(&GDevicesLock);
		const int32 Before = GDeviceList.Num();
		if (WLBle::AddOrUpdateDevice(GDeviceList, Device) == Before)
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE found %s (%s) %d dBm"), *Device.Name, *Device.Id, Device.Rssi);
		}
	}
	[Peripherals setObject:peripheral forKey:[[peripheral identifier] UUIDString]];

	// 2.2/2.3: choice from the device picker first; without a choice the trainer with the fitness machine service
	// (0x1826), after 5 s a pure cycling power device (0x1818).
	// 101.1: a device whose pairing macOS cannot revive gets no automatic attempt, neither from a choice
	// nor from the plain service match - the device page shows the hint, a new pick connects once
	const bool bStalePairing = StalePairingFor(peripheral);
	const bool bWantedPower = !bStalePairing && IsWanted(WantedPower, peripheral);
	const bool bWantedSensor = !bStalePairing
		&& (IsWanted(WantedPulse, peripheral) || IsWanted(WantedCadence, peripheral));
	// a device that already runs as sensor does not count as trainer (101.1: nor one the search leaves
	// alone - otherwise its advertisement would block the power meter reserve for the whole session)
	if (bFitnessMachine && !bFtmsSeen && peripheral != Sensor && !bStalePairing)
	{
		bFtmsSeen = true;
		[self dropPowerCandidate]; // the trainer is here, a power meter stays out of the picture
	}
	if (!GWatchFtms)
	{
		return;
	}
	// 2.8/131.1: recognize the Click by its service or its name (the advertisement sometimes omits the service)
	const bool bClickByName = Name.length > 0
		&& [Name rangeOfString:@"Zwift Click" options:NSCaseInsensitiveSearch].location != NSNotFound;
	if (GWatchButtons && (bClick || bClickByName) && peripheral != Connected && peripheral != Sensor
		&& [self clickSlotFor:peripheral] < 0)
	{
		if (bClickV2)
		{
			bClickV2Seen = true;
		}
		const int32 Slot = [self freeClickSlot:ClickSide];
		if (Slot >= 0)
		{
			FClickSlot& S = ClickSlots[Slot];
			UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s found, connecting %s"), ClickSideLabel(ClickSide), *ToFString(Name));
			S.Peripheral = [peripheral retain];
			S.bV2 = bClickV2;
			S.Side = ClickSide;
			peripheral.delegate = self;
			[Central connectPeripheral:peripheral options:nil];
			[self updateScan];
		}
	}
	if (bWantedPower)
	{
		if (Connected != peripheral)
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE power source of choice, connecting %s"), *ToFString(peripheral.name));
		}
		[self connectPower:peripheral];
	}
	else if (Connected == nil && WantedPower == nil && GWatchPower && !bWantedSensor && !bStalePairing)
	{
		// The power source first: a trainer sometimes also advertises a heart rate service and must not
		// end up as sensor in the second connection. The sensor afterwards, independently of that.
		if (bFitnessMachine && peripheral != Sensor)
		{
			if (++ConnectAttempts == 1)
			{
				UE_LOG(LogTemp, Display, TEXT("WL BLE trainer found, connecting %s"), *ToFString(peripheral.name));
			}
			[self connectPower:peripheral];
		}
		else if (bCyclingPower && !bFtmsSeen && peripheral != Sensor)
		{
			if (PowerMeter != peripheral)
			{
				[PowerMeter release];
				PowerMeter = [peripheral retain];
			}
			if (!bPowerGrace)
			{
				bPowerGrace = true;
				// Advertisements arrive every few seconds; a trainer appearing later takes precedence
				dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(5.0 * NSEC_PER_SEC)), GQueue, ^{
					NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
					bPowerGrace = false;
					if (GWatchFtms && Connected == nil && !bFtmsSeen && PowerMeter != nil)
					{
						UE_LOG(LogTemp, Display, TEXT("WL BLE power meter found, connecting %s"), *ToFString(PowerMeter.name));
						[self connectPower:PowerMeter];
						[self dropPowerCandidate]; // the connection now holds it itself
					}
					[Pool release];
				});
			}
		}
	}
	// 2.4: heart rate strap or cadence sensor into the second connection. A choice beats the
	// automatic connection; automatic connects only as long as no sensor channel is chosen.
	const bool bSensorAssigned = (WantedPulse != nil && !IsOff(WantedPulse)) || (WantedCadence != nil && !IsOff(WantedCadence));
	const bool bAutoSensor = !bSensorAssigned && Sensor == nil
		&& ((WantedPulse == nil && bHeartStrap) || (WantedCadence == nil && bSpeedCadence))
		&& !bStalePairing;
	if ((bWantedSensor || bAutoSensor) && peripheral != Connected && peripheral != PowerMeter)
	{
		// A device that is already connected keeps advertising, and this branch is reached for every packet. Only
		// a connection this call really starts deserves a line, so the same three cases connectSensor: returns
		// early on are left out here; without that test a chosen strap wrote ~2000 lines in one session, each
		// also into the editor's message log.
		const bool bSensorKeepsSlot = Sensor != nil
			&& (IsWanted(WantedPulse, Sensor) || IsWanted(WantedCadence, Sensor));
		if (Sensor != peripheral && !bSensorKeepsSlot)
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE %s found, connecting %s"),
				*(FString(bHeartStrap ? TEXT("heart rate strap") : TEXT("cadence sensor"))), *ToFString(peripheral.name));
		}
		[self connectSensor:peripheral services:(bHeartStrap ? WLBle::ServiceHeartRate : 0) | (bSpeedCadence ? WLBle::ServiceSpeedCadence : 0) replace:false];
	}
}

- (void)centralManager:(CBCentralManager*)central didConnectPeripheral:(CBPeripheral*)peripheral
{
	(void)central;
	const int32 ClickSlot = [self clickSlotFor:peripheral];
	if (ClickSlot >= 0)
	{
		FClickSlot& S = ClickSlots[ClickSlot];
		[S.Characteristics removeAllObjects];
		S.bUnlocked = false; // re-register after Bluetooth off/on
		S.bAcked = false;
		S.bResetSent = false;
		S.Retries = 0;
		S.Activity = CFAbsoluteTimeGetCurrent();
		peripheral.delegate = self;
		[peripheral discoverServices:nil];
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s connected %s"), ClickSideLabel(S.Side), *ToFString(peripheral.name));
		[self updateScan];
		return;
	}
	if (Sensor == peripheral)
	{
		[SensorCharacteristics removeAllObjects];
		SensorCranks = WLBleParse::FLinkCranks();
		peripheral.delegate = self;
		[peripheral discoverServices:nil];
		UE_LOG(LogTemp, Display, TEXT("WL BLE sensor connected %s"), *ToFString(peripheral.name));
		MarkDeviceConnected(peripheral, true);
		ClearDevicePairingStale(peripheral); // 101.1: a connection that worked has no stale pairing
		[self updateScan];
		return;
	}
	// only the currently tracked device counts: Stop() or a switch may have overtaken the setup
	if (!bReconnect || Connected != peripheral)
	{
		[Central cancelPeripheralConnection:peripheral];
		return;
	}
	ConnectedAt = CFAbsoluteTimeGetCurrent();
	ConnectAttempts = 0;
	[self updateScan];
	// Measurements of the old connection do not apply to the new one
	[Characteristics removeAllObjects];
	Cranks = WLBleParse::FLinkCranks();
	bControlRequested = false;
	bControlAcked = false;
	GWatts = 0.f;
	GLastWatts = -1.0e9;
	GConnected = true;
	MarkDeviceConnected(peripheral, true);
	ClearDevicePairingStale(peripheral); // 101.1
	peripheral.delegate = self;
	[peripheral discoverServices:nil];
	{
		FScopeLock Lock(&GNameLock);
		GConnectedName = ToFString(peripheral.name);
	}
	UE_LOG(LogTemp, Display, TEXT("WL BLE connected %s"), *ToFString(peripheral.name));
}

- (void)peripheral:(CBPeripheral*)peripheral didDiscoverServices:(NSError*)error
{
	if (![self isTracked:peripheral])
	{
		return; // straggler of an old connection
	}
	if (error != nil)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE services failed %s"), *ToFString(error.localizedDescription));
	}
	if (peripheral == Sensor)
	{
		// exact services for "off" and the device picker; the advertisement may be incomplete
		SensorServices = 0;
		for (CBService* Service in peripheral.services)
		{
			NSString* Uuid = ShortUuid(Service.UUID);
			if ([Uuid isEqualToString:@"180D"]) { SensorServices |= WLBle::ServiceHeartRate; }
			if ([Uuid isEqualToString:@"1816"]) { SensorServices |= WLBle::ServiceSpeedCadence; }
		}
		// "Off" only takes effect now: during setup applyWanted did not know the services yet
		[self applyWanted:WLBle::EChannel::HeartRate];
		if (![self isTracked:peripheral])
		{
			return; // was just disconnected as no longer wanted
		}
	}
	for (CBService* Service in peripheral.services)
	{
		[peripheral discoverCharacteristics:nil forService:Service];
	}
}

- (void)peripheral:(CBPeripheral*)peripheral didDiscoverCharacteristicsForService:(CBService*)service error:(NSError*)error
{
	if (![self isTracked:peripheral])
	{
		return;
	}
	const int32 ClickSlot = [self clickSlotFor:peripheral];
	NSMutableDictionary* Destination = peripheral == Sensor ? SensorCharacteristics
		: ClickSlot >= 0 ? ClickSlots[ClickSlot].Characteristics : Characteristics;
	if (error != nil)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE characteristics failed %s"), *ToFString(error.localizedDescription));
	}
	for (CBCharacteristic* Characteristic in service.characteristics)
	{
		NSString* Key = ClickSlot >= 0 ? FullUuid(Characteristic.UUID) : ShortUuid(Characteristic.UUID);
		[Destination setObject:Characteristic forKey:Key];
		// 2.5: a control point on the power source means ERG and incline work
		if (peripheral != Sensor && [ShortUuid(Characteristic.UUID) isEqualToString:@"2AD9"])
		{
			GControl = true;
		}
		// Measurements and control point only arrive as notifications
		if (Characteristic.properties & (CBCharacteristicPropertyNotify | CBCharacteristicPropertyIndicate))
		{
			[peripheral setNotifyValue:YES forCharacteristic:Characteristic];
		}
		// 101.1: the Battery Service (0x180F) is read on most trainers and straps; devices that also
		// notify are covered by the subscription above
		if ([ShortUuid(Characteristic.UUID) isEqualToString:@"2A19"])
		{
			[peripheral readValueForCharacteristic:Characteristic];
		}
	}
	if (ClickSlot >= 0)
	{
		// 131.1: the OAD channel only exists on Click v2 pods (sync-tx 0004 is on Click v1 as well)
		FClickSlot& S = ClickSlots[ClickSlot];
		if ([S.Characteristics objectForKey:ClickOadUuid] != nil)
		{
			S.bV2 = true;
			bClickV2Seen = true;
		}
		[self clickHandshake:ClickSlot];
	}
}

// 2.8/131.1: Click remote: v1 opens its buttons after plain "RideOn"; v2 (a pair of pods) needs the plain
// session opening (RideOn 02 03, then 00 08 00 and 00 08 10, plus FF 04 00) after the async channel is
// subscribed. No bonding and no encryption on either.
- (void)clickHandshake:(int32)Slot
{
	FClickSlot& S = ClickSlots[Slot];
	CBCharacteristic* Notify = [S.Characteristics objectForKey:ClickNotifyUuid];
	if (S.bUnlocked || S.Peripheral == nil || Notify == nil || !Notify.isNotifying
		|| [S.Characteristics objectForKey:ClickControlUuid] == nil)
	{
		return;
	}
	S.bUnlocked = true;
	S.Attempts = 0;
	S.Activity = CFAbsoluteTimeGetCurrent();
	if (!S.bV2)
	{
		[self clickWrite:Slot data:WLBleParse::ClickHandshake()];
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s registered"), ClickSideLabel(S.Side));
		return;
	}
	CBPeripheral* Pod = S.Peripheral;
	[self clickWrite:Slot data:WLBleParse::ClickV2Open()];
	// the steps run on GQueue, so the slot check is enough to drop timers of an old connection
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(0.1 * NSEC_PER_SEC)), GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		if (ClickSlots[Slot].Peripheral == Pod) { [self clickWrite:Slot data:WLBleParse::ClickV2Step1()]; }
		[Pool release];
	});
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(0.2 * NSEC_PER_SEC)), GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		if (ClickSlots[Slot].Peripheral == Pod) { [self clickWrite:Slot data:WLBleParse::ClickV2Step2()]; }
		[Pool release];
	});
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(0.3 * NSEC_PER_SEC)), GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		if (ClickSlots[Slot].Peripheral == Pod) { [self clickAck:Slot]; }
		[Pool release];
	});
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(3.0 * NSEC_PER_SEC)), GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		if (ClickSlots[Slot].Peripheral == Pod) { [self clickKeepalive:Slot]; }
		[Pool release];
	});
	UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s v2 registered"), ClickSideLabel(S.Side));
}

- (void)clickWrite:(int32)Slot data:(const TArray<uint8>&)Data
{
	FClickSlot& S = ClickSlots[Slot];
	CBCharacteristic* Control = [S.Characteristics objectForKey:ClickControlUuid];
	if (S.Peripheral == nil || Control == nil || Data.Num() == 0)
	{
		return;
	}
	const CBCharacteristicWriteType Type = (Control.properties & CBCharacteristicPropertyWrite)
		? CBCharacteristicWriteWithResponse : CBCharacteristicWriteWithoutResponse;
	[S.Peripheral writeValue:[NSData dataWithBytes:Data.GetData() length:Data.Num()]
		forCharacteristic:Control type:Type];
}

- (void)clickAck:(int32)Slot
{
	FClickSlot& S = ClickSlots[Slot];
	if (S.bV2 && !S.bAcked)
	{
		S.bAcked = true;
		[self clickWrite:Slot data:WLBleParse::ClickV2Ack()];
	}
}

// the pod announced that it stopped its button stream (locked unless Zwift unlocked it): reboot it
- (void)clickStopped:(int32)Slot
{
	FClickSlot& S = ClickSlots[Slot];
	if (!S.bV2 || S.bResetSent || S.Peripheral == nil)
	{
		return;
	}
	S.bResetSent = true;
	UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s stopped, reset"), ClickSideLabel(S.Side));
	[self clickWrite:Slot data:WLBleParse::ClickReset()];
}

// 131.1: without Zwift a pod switches itself off ~60 s after its last own transmission. Before that,
// reset it on our schedule so it reboots and reconnects while nobody is pressing; while frames
// arrive, a bare RideOn write every 3 s only proves that the link is still alive.
- (void)clickKeepalive:(int32)Slot
{
	FClickSlot& S = ClickSlots[Slot];
	CBPeripheral* Pod = S.Peripheral;
	if (Pod == nil || !S.bV2 || !S.bUnlocked || S.bResetSent)
	{
		return;
	}
	if (CFAbsoluteTimeGetCurrent() - S.Activity >= 55.0)
	{
		S.bResetSent = true;
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s idle, reset"), ClickSideLabel(S.Side));
		[self clickWrite:Slot data:WLBleParse::ClickReset()];
		return;
	}
	[self clickWrite:Slot data:WLBleParse::ClickHandshake()];
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(3.0 * NSEC_PER_SEC)), GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		if (ClickSlots[Slot].Peripheral == Pod) { [self clickKeepalive:Slot]; }
		[Pool release];
	});
}

- (void)dropClick:(int32)Slot failed:(bool)bFailed
{
	FClickSlot& S = ClickSlots[Slot];
	if (S.Peripheral == nil)
	{
		return;
	}
	if (bFailed)
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s failed %s"), ClickSideLabel(S.Side), *ToFString(S.Peripheral.name));
	}
	S.Peripheral.delegate = nil;
	[Central cancelPeripheralConnection:S.Peripheral];
	[S.Peripheral release];
	S.Peripheral = nil;
	[S.Characteristics removeAllObjects];
	S.bUnlocked = false;
	S.bAcked = false;
	S.bResetSent = false;
	ClickButtons.Reset(Slot);
	if (!bFailed)
	{
		[self updateScan]; // a Click that is still wanted is searched for again
		return;
	}
	if (++S.Attempts >= 5)
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click unreachable, giving up scan"));
		[self updateScan];
		return;
	}
	// as with a flaky strap: a short pause instead of connection attempts every second
	bScanWanted = false;
	[Central stopScan];
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(2.0 * NSEC_PER_SEC)), GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		[self updateScan];
		[Pool release];
	});
}

- (void)peripheral:(CBPeripheral*)peripheral didUpdateNotificationStateForCharacteristic:(CBCharacteristic*)characteristic error:(NSError*)error
{
	if (![self isTracked:peripheral])
	{
		return;
	}
	if (error != nil)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE notification %s: %s"),
			*ToFString(ShortUuid(characteristic.UUID)), *ToFString(error.localizedDescription));
		return;
	}
	const int32 ClickSlot = [self clickSlotFor:peripheral];
	if (characteristic.isNotifying && ClickSlot >= 0)
	{
		[self clickHandshake:ClickSlot];
	}
	// control may only be used once the control point is subscribed
	if (characteristic.isNotifying && !bControlRequested && [ShortUuid(characteristic.UUID) isEqualToString:@"2AD9"])
	{
		bControlRequested = true;
		const TArray<uint8> Request = WLBleParse::RequestControl();
		const CBCharacteristicWriteType Type = (characteristic.properties & CBCharacteristicPropertyWrite)
			? CBCharacteristicWriteWithResponse : CBCharacteristicWriteWithoutResponse;
		[peripheral writeValue:[NSData dataWithBytes:Request.GetData() length:Request.Num()]
			forCharacteristic:characteristic type:Type];
		UE_LOG(LogTemp, Display, TEXT("WL BLE control requested"));
	}
}

- (void)peripheral:(CBPeripheral*)peripheral didWriteValueForCharacteristic:(CBCharacteristic*)characteristic error:(NSError*)error
{
	if (![self isTracked:peripheral])
	{
		return;
	}
	if (error != nil)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE write %s: %s"),
			*ToFString(ShortUuid(characteristic.UUID)), *ToFString(error.localizedDescription));
		const int32 ClickSlot = [self clickSlotFor:peripheral];
		if (ClickSlot >= 0)
		{
			// repeat the handshake: without it the Click sends no buttons. Give up after three
			// failed attempts, otherwise the retry keeps writing and logging every second.
			FClickSlot& S = ClickSlots[ClickSlot];
			S.bUnlocked = false;
			if (++S.Retries >= 3)
			{
				UE_LOG(LogTemp, Display, TEXT("WL BLE Click handshake failed, giving up"));
				return;
			}
			dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(1.0 * NSEC_PER_SEC)), GQueue, ^{
				NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
				if (ClickSlots[ClickSlot].Peripheral == peripheral)
				{
					[self clickHandshake:ClickSlot];
				}
				[Pool release];
			});
		}
	}
}

- (void)peripheral:(CBPeripheral*)peripheral didUpdateValueForCharacteristic:(CBCharacteristic*)characteristic error:(NSError*)error
{
	if (![self isTracked:peripheral])
	{
		return; // values of a device being disconnected right now do not belong to the new connection
	}
	if (error != nil)
	{
		return; // the next measurement arrives within a fraction of a second
	}
	const uint8* Bytes = static_cast<const uint8*>(characteristic.value.bytes);
	const int32 Size = static_cast<int32>(characteristic.value.length);
	const double Now = CFAbsoluteTimeGetCurrent();
	NSString* Uuid = ShortUuid(characteristic.UUID);

	// 101.1: Battery Level (0x2A19), one byte in percent; it arrives on whichever of the three
	// connections the battery service was found on
	if ([Uuid isEqualToString:@"2A19"])
	{
		MarkDeviceBattery(peripheral, Size >= 1 && Bytes[0] <= 100 ? Bytes[0] : INDEX_NONE);
		return;
	}

	const int32 ClickSlot = [self clickSlotFor:peripheral];
	if (ClickSlot >= 0) // Click remote: buttons only, no measurements
	{
		FClickSlot& S = ClickSlots[ClickSlot];
		const FString Key = ToFString(FullUuid(characteristic.UUID));
		if (Key == TEXT("00000004-19ca-4651-86e5-fa29dcdd09d1"))
		{
			// sync-tx: the pod echoes RideOn when the plain session is open; FF 05 may report a stop too
			if (Size >= 6 && FMemory::Memcmp(Bytes, "RideOn", 6) == 0)
			{
				[self clickAck:ClickSlot];
			}
			else if (WLBleParse::ClickV2Stopped(Bytes, Size))
			{
				[self clickStopped:ClickSlot];
			}
			return;
		}
		if (Key != TEXT("00000002-19ca-4651-86e5-fa29dcdd09d1"))
		{
			return; // OAD notifications of a v2 pod are none of our business
		}
		if (WLBleParse::ClickV2Challenge(Bytes, Size))
		{
			S.bAcked = false; // a new challenge needs a fresh ack
			[self clickAck:ClickSlot];
			return;
		}
		if (WLBleParse::ClickV2Stopped(Bytes, Size))
		{
			[self clickStopped:ClickSlot];
			return;
		}
		uint32 Pressed = 0;
		bool bFrame = false;
		if (S.bV2)
		{
			bFrame = WLBleParse::ClickV2Button(Bytes, Size, Pressed);
		}
		else
		{
			bool bPlus = false;
			bool bMinus = false;
			bFrame = WLBleParse::ClickButton(Bytes, Size, bPlus, bMinus);
			Pressed = (bPlus ? WLBleParse::ClickRight : 0u) | (bMinus ? WLBleParse::ClickLeft : 0u);
		}
		if (bFrame)
		{
			// 131.1: only a button frame is the pod's own transmission, and only that keeps it awake
			UE_LOG(LogTemp, Verbose, TEXT("WL BLE Click%s frame 0x%08x"), ClickSideLabel(S.Side), Pressed);
			S.Activity = Now;
			S.Attempts = 0; // the Click works, a flaky device counts from scratch again
			// 2.8: a v1 Click's + and - act like arrow right/left as before. 131.1: the v2 pair mirrors
			// every press, so ClickButtons fires a button only once across both pods
			for (uint32 Bits = ClickButtons.Update(ClickSlot, Pressed); Bits != 0; Bits &= Bits - 1)
			{
				const WLBle::EButton Button = WLBle::ClickButtonForBit(Bits & ~(Bits - 1));
				if (Button != WLBle::EButton::None)
				{
					WLBle::PushButton(Button);
				}
			}
		}
		return;
	}

	// 98.4: route by connection, not only by characteristic: the sensor connection (strap, cadence
	// sensor) only delivers pulse and sensor cadence, so a power meter picked as cadence sensor cannot
	// write power or control state; each connection keeps its own crank state
	const bool bSensorLink = peripheral == Sensor;
	if (bSensorLink && ![Uuid isEqualToString:@"2A37"] && ![Uuid isEqualToString:@"2A5B"])
	{
		return;
	}

	if ([Uuid isEqualToString:@"2AD2"]) // Indoor Bike Data
	{
		const WLBleParse::FIndoorBike Bike = WLBleParse::IndoorBikeData(Bytes, Size);
		if (Bike.bHasWatts)
		{
			GWatts = Bike.Watts;
			GLastWatts = Now;
		}
		if (Bike.bHasCadence)
		{
			GCadence = Bike.Cadence;
			GLastCadence = Now;
		}
		if (Bike.bHasHeartRate && !IsOff(WantedPulse))
		{
			GHeartRate = Bike.HeartRate;
			GLastPulse = Now;
		}
	}
	else if ([Uuid isEqualToString:@"2A63"]) // Cycling Power
	{
		const WLBleParse::FIndoorBike Power = WLBleParse::CyclingPower(Bytes, Size, Cranks.Power);
		if (Power.bHasWatts)
		{
			GWatts = Power.Watts;
			GLastWatts = Now;
		}
		if (Power.bHasCadence)
		{
			GCadence = Power.Cadence;
			GLastCadence = Now;
		}
	}
	else if ([Uuid isEqualToString:@"2A37"]) // heart rate
	{
		// a truncated packet yields 0 and would stand as a "fresh" pulse 0 for five seconds
		const float Pulse = WLBleParse::HeartRate(Bytes, Size);
		if (Pulse > 0.f && !IsOff(WantedPulse))
		{
			GHeartRate = Pulse;
			GLastPulse = Now;
		}
	}
	else if ([Uuid isEqualToString:@"2A5B"]) // Speed/Cadence (cadence sensor)
	{
		// ponytail: a trainer's own 0x2A5B also fills the sensor cadence; with a separate cadence sensor
		// on top both write the same slot. Upgrade: own slot for the power connection, sensor wins.
		const WLBleParse::FIndoorBike Csc = WLBleParse::SpeedCadence(Bytes, Size,
			bSensorLink ? SensorCranks.SpeedCadence : Cranks.SpeedCadence);
		if (Csc.bHasCadence && !IsOff(WantedCadence))
		{
			GSensorCadence = Csc.Cadence;
			GLastSensorCadence = Now;
		}
	}
	else if ([Uuid isEqualToString:@"2AD9"]) // control point response
	{
		uint8 Op = 0;
		bool bOk = false;
		if (WLBleParse::IsControlResponse(Bytes, Size, Op, bOk))
		{
			if (bOk)
			{
				// in simulation mode a response arrives every second; only log the first
				if (!bControlAcked)
				{
					bControlAcked = true;
					UE_LOG(LogTemp, Display, TEXT("WL BLE control 0x%02X ok"), Op);
				}
				// spindown only reports once it is done (FTMS 4.16.2.20)
				if (Op == 0x13)
				{
					GSpinDown = 2;
				}
			}
			else
			{
				if (Op == 0x13)
				{
					GSpinDown = 3; // unsupported or refused
				}
				UE_LOG(LogTemp, Warning, TEXT("WL BLE control 0x%02X rejected"), Op);
			}
		}
	}
	else if ([Uuid isEqualToString:@"2ADA"]) // Fitness Machine Status (spindown, 2.6)
	{
		uint8 Spin = 0;
		if (WLBleParse::SpinDownStatus(Bytes, Size, Spin) && Spin >= 1 && Spin <= 4)
		{
			GSpinDown = Spin;
			UE_LOG(LogTemp, Display, TEXT("WL BLE spindown status %d"), Spin);
		}
	}
}

- (void)centralManager:(CBCentralManager*)central didFailToConnectPeripheral:(CBPeripheral*)peripheral error:(NSError*)error
{
	(void)central;
	// no immediate retry on failure, that would go round in circles; scanning resumes
	// only after the short pause further down
	UE_LOG(LogTemp, Display, TEXT("WL BLE connection failed %s (%s)"),
		*ToFString(peripheral.name), *ToFString(error.localizedDescription));
	// 101.1: macOS still holds a pairing the device has dropped (Polar H10 after a firmware update, a
	// battery change or "forget" in the phone app). CoreBluetooth then encrypts with a key the device no
	// longer has, and every attempt fails or hangs the same way. The device is marked in the list, the
	// page says how to clear it, and the automatic search leaves it alone until then.
	const bool bStalePairing = error != nil && error.code == CBErrorPeerRemovedPairingInformation;
	if (bStalePairing && MarkDevicePairingStale(peripheral))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE %s: stale pairing in macOS, remove the device in the system Bluetooth settings"),
			*ToFString(peripheral.name));
	}
	const int32 ClickSlot = [self clickSlotFor:peripheral];
	if (ClickSlot >= 0)
	{
		[self dropClick:ClickSlot failed:true];
		return;
	}
	if (Sensor == peripheral)
	{
		// 101.1: read before detachSensor, which releases the peripheral
		const bool bStale = bStalePairing || StalePairingFor(peripheral);
		[self detachSensor];
		// 101.1: a stale pairing cannot be retried away - no new attempt, the device page shows the hint
		// (ForgetDevices on the next device page clears it, a new pick connects once)
		if (bStale)
		{
			[self updateScan];
			return;
		}
		// a flaky strap must not produce connection attempts and log lines every second:
		// stop scanning for the pause, the next pass starts it again
		bScanWanted = false;
		[Central stopScan];
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(2.0 * NSEC_PER_SEC)), GQueue, ^{
			NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
			[self updateScan];
			[Pool release];
		});
		return;
	}
	if (Connected == peripheral)
	{
		[self detachPower];
		bFtmsSeen = false; // the trainer did not work out, a power meter may take over
	}
	// a sleeping trainer can miss the first attempt: scan again after a short pause
	if (GWatchFtms)
	{
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(2.0 * NSEC_PER_SEC)), GQueue, ^{
			NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
			if (GWatchFtms && Connected == nil && !GConnected && (GWatchPower || WantedPower != nil))
			{
				bScanWanted = true;
				[self startScan];
			}
			[Pool release];
		});
	}
}

- (void)centralManager:(CBCentralManager*)central didDisconnectPeripheral:(CBPeripheral*)peripheral error:(NSError*)error
{
	(void)central;
	(void)error;
	const int32 ClickSlot = [self clickSlotFor:peripheral];
	if (ClickSlot >= 0)
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s disconnected %s"),
			ClickSideLabel(ClickSlots[ClickSlot].Side), *ToFString(peripheral.name));
		[self dropClick:ClickSlot failed:false];
		return;
	}
	if (Sensor == peripheral)
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE sensor disconnected %s"), *ToFString(peripheral.name));
		[self detachSensor];
		[self updateScan];
		return;
	}
	if (Connected != peripheral)
	{
		return; // foreign device: the old connection was already released on the switch
	}
	GConnected = false;
	MarkDeviceConnected(peripheral, false);
	GControl = false;
	GSpinDown = 0;
	{
		FScopeLock Lock(&GNameLock);
		GConnectedName.Reset();
	}
	[Characteristics removeAllObjects];
	Cranks = WLBleParse::FLinkCranks();
	bControlRequested = false;
	UE_LOG(LogTemp, Display, TEXT("WL BLE disconnected %s"), *ToFString(peripheral.name));
	// no timeout: the trainer reconnects by itself as soon as it transmits again.
	// If the connection barely held, it was a failed attempt and not sleep mode: no new attempt.
	if (bReconnect && CFAbsoluteTimeGetCurrent() - ConnectedAt > 2.0)
	{
		[Central connectPeripheral:peripheral options:nil];
	}
	else
	{
		[self detachPower];
		bFtmsSeen = false; // session without a trainer: the grace period for the power meter applies again
		[self updateScan];
	}
}

@end

// ponytail: delegate, queue and manager live until the process ends (a few bytes); restarting
// the PIE session does not need them anew, Stop() only drops the connection.
static WLBleDelegate* GDelegate = nil;

bool WLBle::Start()
{
	if (GDelegate)
	{
		return true;
	}
	GQueue = dispatch_queue_create("com.wattlands.ble", DISPATCH_QUEUE_SERIAL);
	GDelegate = [[WLBleDelegate alloc] init];
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		// create only here: the first manager triggers the Bluetooth prompt from macOS
		GDelegate->Central = [[CBCentralManager alloc] initWithDelegate:GDelegate queue:GQueue];
		[Pool release];
	});
	return true;
}

void WLBle::Stop()
{
	while (TakeButton() != EButton::None)
	{
	}
	if (!GDelegate)
	{
		return;
	}
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		GDelegate->bScanWanted = false;
		GDelegate->bReconnect = false;
		GDelegate->ConnectAttempts = 0;
		[GDelegate->Central stopScan];
		{
			// 48.2: the app tears the connection down, nothing stays pinned in the device list
			FScopeLock Lock(&GDevicesLock);
			WLBle::SetDeviceConnected(GDeviceList, FString(), false);
		}
		if (GDelegate->Connected)
		{
			// the control from EndPlay (flat simulation) is still on its way; disconnecting
			// right away would abort the write and leave the trainer at the old ERG target
			CBPeripheral* Peripheral = GDelegate->Connected;
			GDelegate->Connected = nil;
			Peripheral.delegate = nil;
			dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(0.25 * NSEC_PER_SEC)), GQueue, ^{
				NSAutoreleasePool* LaterPool = [[NSAutoreleasePool alloc] init];
				[GDelegate->Central cancelPeripheralConnection:Peripheral];
				[Peripheral release];
				{
					// 48.2: a connection that finished during the 0.25 s would set the mark again and
					// its disconnect never arrives - clear once the teardown is done
					FScopeLock Lock(&GDevicesLock);
					WLBle::SetDeviceConnected(GDeviceList, FString(), false);
				}
				[LaterPool release];
			});
		}
		if (GDelegate->Sensor)
		{
			GDelegate->Sensor.delegate = nil;
			[GDelegate->Central cancelPeripheralConnection:GDelegate->Sensor];
			[GDelegate->Sensor release];
			GDelegate->Sensor = nil;
		}
		[GDelegate->SensorCharacteristics removeAllObjects];
		GDelegate->SensorServices = 0;
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			FClickSlot& S = GDelegate->ClickSlots[Slot];
			if (S.Peripheral != nil)
			{
				S.Peripheral.delegate = nil;
				[GDelegate->Central cancelPeripheralConnection:S.Peripheral];
				[S.Peripheral release];
				S.Peripheral = nil;
			}
			[S.Characteristics removeAllObjects];
			S.bUnlocked = false;
			S.bAcked = false;
			S.bResetSent = false;
			S.Attempts = 0;
			S.Retries = 0;
			GDelegate->ClickButtons.Reset(Slot);
		}
		GDelegate->bClickV2Seen = false;
		GDelegate->bPairing = false;
		[GDelegate dropPowerCandidate];
		GDelegate->bPowerGrace = false;
		GDelegate->bFtmsSeen = false;
		GConnected = false;
		GControl = false;
		GSpinDown = 0;
		{
			FScopeLock Lock(&GNameLock);
			GConnectedName.Reset();
		}
		[GDelegate->Characteristics removeAllObjects];
		GDelegate->bControlRequested = false;
		GDelegate->bControlAcked = false;
		GWatts = 0.f;
		GCadence = 0.f;
		GSensorCadence = 0.f;
		GHeartRate = 0.f;
		GLastWatts = -1.0e9;
		GLastCadence = -1.0e9;
		GLastSensorCadence = -1.0e9;
		GLastPulse = -1.0e9;
		[Pool release];
	});
}

void WLBle::Scan(bool bScanning)
{
	if (!GDelegate)
	{
		return;
	}
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		GDelegate->bScanWanted = bScanning;
		if (bScanning)
		{
			[GDelegate startScan];
		}
		else
		{
			[GDelegate->Central stopScan];
		}
		[Pool release];
	});
}

namespace
{
	// -wlfakedevices: sample devices for screenshots without hardware; they connect only on SetFakeConnected (56.2)
	bool IsFake()
	{
		static const bool bFake = FParse::Param(FCommandLine::Get(), TEXT("wlfakedevices"));
		return bFake;
	}
	std::atomic<bool> GFakeConnected{ false };
	const TCHAR* FakeTrainerId = TEXT("11111111-2222-3333-4444-555555555551");
	const TCHAR* FakeStrapId = TEXT("11111111-2222-3333-4444-555555555554");
}

bool WLBle::SetFakeConnected(bool bConnected)
{
	GFakeConnected = bConnected && IsFake();
	return IsFake();
}

bool WLBle::IsDemoAutoconnect()
{
	static const bool bDemo = IsFake() && FCString::Strifind(FCommandLine::Get(), TEXT("-wlfakeconnectat=")) != nullptr;
	return bDemo;
}

TArray<WLBle::FDevice> WLBle::Devices()
{
	if (IsFake())
	{
		TArray<WLBle::FDevice> Fake;
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555551"), TEXT("KICKR CORE"), -48,
			WLBle::ServiceFtms, 0x01FC });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555552"), TEXT("NEO 2T Smart"), -62,
			WLBle::ServiceFtms | WLBle::ServiceCyclingPower, 0x0087 });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555553"), TEXT("Assioma DUO"), -70,
			WLBle::ServiceCyclingPower, 0x0364 });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555554"), TEXT("HRM-Dual"), -58,
			WLBle::ServiceHeartRate, 0x0087 });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555555"), TEXT("Speed Sensor 2"), -75,
			WLBle::ServiceSpeedCadence, 0x0087 });
		for (WLBle::FDevice& Device : Fake)
		{
			Device.bConnected = GFakeConnected && (Device.Id == FakeTrainerId || Device.Id == FakeStrapId);
			// 101.1: a sample battery, so the device page shows the row without hardware
			Device.Battery = Device.Id == FakeTrainerId ? 62 : Device.Id == FakeStrapId ? 41 : INDEX_NONE;
		}
		return Fake;
	}
	FScopeLock Lock(&GDevicesLock);
	return GDeviceList;
}

void WLBle::Connect(const FString& Id)
{
	// a fixed choice of power source, the way the device picker sets it
	Assign(EChannel::Power, Id);
}

void WLBle::Assign(EChannel Channel, const FString& Id)
{
	if (!GDelegate)
	{
		return;
	}
	// empty = automatic (nil), "off" = off, otherwise the UUID of a device
	const FString Wanted = Id;
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		NSString* Value = Wanted.IsEmpty() ? nil
			: Wanted.Equals(OffDevice, ESearchCase::IgnoreCase) ? @"off" : ToNSString(Wanted);
		// ToNSString is autoreleased; setWanted retains the string
		[GDelegate setWanted:Channel value:Value];
		[Pool release];
	});
}

void WLBle::ForgetDevices()
{
	FScopeLock Lock(&GDevicesLock);
	GDeviceList.Reset();
}

void WLBle::SetPairing(bool bPairing)
{
	if (!GDelegate)
	{
		return;
	}
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		GDelegate->bPairing = bPairing;
		if (bPairing)
		{
			for (int32 Slot = 0; Slot < 2; ++Slot)
			{
				GDelegate->ClickSlots[Slot].Attempts = 0; // device picker is a fresh attempt
			}
		}
		[GDelegate updateScan];
		[Pool release];
	});
}

bool WLBle::ControlAvailable()
{
	return GControl || GFakeConnected;
}

bool WLBle::IsConnected()
{
	return GConnected || GFakeConnected;
}

FString WLBle::ConnectedName()
{
	if (GFakeConnected)
	{
		return TEXT("KICKR CORE");
	}
	FScopeLock Lock(&GNameLock);
	return GConnectedName;
}

WLBle::EState WLBle::GetState()
{
	return static_cast<EState>(GState.load());
}

void WLBle::WatchFitnessMachine(bool bWatch)
{
	if (!GDelegate)
	{
		return;
	}
	GWatchFtms = bWatch;
	if (!bWatch)
	{
		return;
	}
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		GDelegate->bFtmsSeen = false;
		[GDelegate dropPowerCandidate];
		[GDelegate updateScan];
		[Pool release];
	});
}

void WLBle::WatchPower(bool bWatch)
{
	if (!GDelegate)
	{
		return;
	}
	GWatchPower = bWatch;
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		// way back to the UDP bridge: the power connection has to go, otherwise Bluetooth keeps
		// the trainer occupied while the bike rides over the bridge. An explicit choice stays.
		if (!bWatch && GDelegate->WantedPower == nil && GDelegate->Connected != nil)
		{
			[GDelegate detachPower];
		}
		[GDelegate updateScan];
		[Pool release];
	});
}

void WLBle::SpinDown(bool bStart)
{
	if (!GDelegate)
	{
		return;
	}
	// start 0x13 with 0x01 or ignore with 0x02; progress comes via 0x2ADA and the response
	GSpinDown = bStart ? 1 : 0;
	WriteControlPoint(WLBleParse::SpinDown(bStart ? 0x01 : 0x02));
}

int32 WLBle::SpinDownState()
{
	return GSpinDown;
}

void WLBle::WatchButtons(bool bWatch)
{
	if (!bWatch)
	{
		while (TakeButton() != EButton::None)
		{
		}
	}
	if (!GDelegate)
	{
		return;
	}
	GWatchButtons = bWatch;
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		if (bWatch)
		{
			for (int32 Slot = 0; Slot < 2; ++Slot)
			{
				GDelegate->ClickSlots[Slot].Attempts = 0;
			}
		}
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			if (!bWatch && GDelegate->ClickSlots[Slot].Peripheral != nil)
			{
				FClickSlot& S = GDelegate->ClickSlots[Slot];
				S.Peripheral.delegate = nil;
				[GDelegate->Central cancelPeripheralConnection:S.Peripheral];
				[S.Peripheral release];
				S.Peripheral = nil;
				[S.Characteristics removeAllObjects];
				S.bUnlocked = false;
				S.bAcked = false;
				S.bResetSent = false;
				GDelegate->ClickButtons.Reset(Slot);
			}
		}
		if (!bWatch)
		{
			GDelegate->bClickV2Seen = false;
		}
		[GDelegate updateScan];
		[Pool release];
	});
}

bool WLBle::HasData()
{
	return CFAbsoluteTimeGetCurrent() - GLastWatts.load() < 3.0;
}

float WLBle::Watts()
{
	// the trainer may briefly send negative raw values (pedal pause); display, physics and
	// best values, as in the UDP path, only know 0 and up
	return HasData() ? FMath::Max(0.f, GWatts.load()) : 0.f;
}

float WLBle::Cadence()
{
	// If the trainer reports cadence itself, that counts; the cadence sensor only fills the gap.
	// Otherwise the display would jump between two slightly different values.
	const double Now = CFAbsoluteTimeGetCurrent();
	if (Now - GLastCadence.load() < 3.0)
	{
		return GCadence.load();
	}
	return Now - GLastSensorCadence.load() < 3.0 ? GSensorCadence.load() : 0.f;
}

float WLBle::HeartRate()
{
	return CFAbsoluteTimeGetCurrent() - GLastPulse.load() < 5.0 ? GHeartRate.load() : 0.f;
}

void WLBle::WriteControlPoint(const TArray<uint8>& Data)
{
	if (!GDelegate || Data.Num() == 0)
	{
		return;
	}
	// the block runs later on the BLE queue and needs its own copy
	const TArray<uint8> Payload = Data;
	dispatch_async(GQueue, ^{
		NSAutoreleasePool* Pool = [[NSAutoreleasePool alloc] init];
		CBCharacteristic* Control = [GDelegate->Characteristics objectForKey:@"2AD9"];
		if (Control != nil && GDelegate->Connected != nil)
		{
			NSData* Value = [NSData dataWithBytes:Payload.GetData() length:Payload.Num()];
			const CBCharacteristicWriteType Type = (Control.properties & CBCharacteristicPropertyWrite)
				? CBCharacteristicWriteWithResponse : CBCharacteristicWriteWithoutResponse;
			[GDelegate->Connected writeValue:Value forCharacteristic:Control type:Type];
		}
		[Pool release];
	});
}
