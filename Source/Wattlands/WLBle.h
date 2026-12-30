#pragma once

#include "CoreMinimal.h"

// Bluetooth without UObject: the game thread calls the module, the Mac implementation lives in
// Mac/WLBleMac.mm (CoreBluetooth on its own queue), other platforms get stubs.
// Mac/WLBleMac.mm reads and writes the services (FTMS, Cycling Power, heart rate, speed/cadence);
// WLBleParse builds and parses the packet formats (no platform, with tests).
namespace WLBle
{
	enum class EState : uint8
	{
		Unknown,      // no answer from the system yet
		Unsupported,  // hardware or macOS cannot do Bluetooth LE
		Unauthorized, // user denied access
		Off,          // Bluetooth is off
		Ready,
	};

	// Services a device advertises; 0 = advertisement without services (device stays selectable)
	enum EServices : uint8
	{
		ServiceFtms = 1,
		ServiceCyclingPower = 2,
		ServiceHeartRate = 4,
		ServiceSpeedCadence = 8,
	};

	struct FDevice
	{
		FString Id;   // device UUID, key for Connect
		FString Name; // may be empty
		int32 Rssi = 0;
		uint8 Services = 0; // EServices
		// Bluetooth SIG company identifier from the advertisement, 0 without manufacturer data. Kept as a
		// number, because the readable name depends on the UI language (24.8)
		int32 CompanyId = 0;
		// 48.2: FPlatformTime seconds of the last advertisement (0 = never stamped, so never stale) and
		// whether the device is in use right now - a connected trainer stops advertising and must stay
		double LastSeen = 0.0;
		bool bConnected = false;
		// 101.1: battery level in percent from the Battery Service (0x180F/0x2A19); INDEX_NONE = the device
		// reports none or is not connected yet
		int32 Battery = INDEX_NONE;
		// 101.1: the last connection failed because macOS still holds a pairing the device has dropped
		// (CBErrorPeerRemovedPairingInformation); retrying cannot help until the entry is removed
		bool bPairingStale = false;
	};

	// Value of the device choice: "off" instead of an id; empty means automatic
	inline const TCHAR* const OffDevice = TEXT("off");

	// Device choice channels (2.5). Heart rate and cadence share the second connection,
	// control hangs off the power source's FTMS device.
	enum class EChannel : uint8 { Power, Cadence, HeartRate };

	// Buttons of the Click remotes (2.8 v1, 131.1 v2): Left/Right act like arrow left/right. Up/Down are the
	// arrow keys of the v2 pair, Plus/Minus its + and -, A/B/Y/Z the colored keys of the right pod.
	enum class EButton : uint8 { None, Left, Right, Up, Down, Plus, Minus, Z, A, B, Y };
	// 131.1: the v2 frame bit (WLBleParse::EClickBit) behind a button
	EButton ClickButtonForBit(uint32 ClickBit);
	// 131.1: the BLE thread records a button edge for the game thread; TakeButton pops the oldest
	void PushButton(EButton Button);

	const TCHAR* StateName(EState State);

	// Choice per channel from the device picker: a device id, "" = automatic as before, OffDevice = off.
	// The chosen device connects as soon as it appears; "" and OffDevice clear the choice.
	void Assign(EChannel Channel, const FString& Id);
	// Selection for left/right: automatic, off, then the devices with the matching service; a named device
	// without any advertised service is listed in every channel, a nameless one in none. 48.2: Chosen is the
	// id selected before, which stays listed even when nameless; devices seen longer ago than
	// StaleSeconds and not connected are left out, so a put-away sensor disappears from the list
	TArray<FString> Choices(EChannel Channel, const TArray<FDevice>& Devices, const FString& Chosen = FString());
	// 48.2: how long a device stays listed without a new advertisement
	inline constexpr double StaleSeconds = 30.0;
	// 48.2: mark a device as in use (empty id: none is); keeps it from ageing out of Choices
	void SetDeviceConnected(TArray<FDevice>& Devices, const FString& Id, bool bConnected);
	// 101.1: battery level of a device, INDEX_NONE when unknown; a level outside 0..100 is a broken packet
	void SetDeviceBattery(TArray<FDevice>& Devices, const FString& Id, int32 Level);
	int32 BatteryLevel(const TArray<FDevice>& Devices, const FString& Id);
	// below LowBatteryPercent; an unknown level (-1) never counts as low
	inline constexpr int32 LowBatteryPercent = 10;
	bool IsLowBattery(int32 Level);
	// "Batterie 84 %"; empty when the level is unknown
	FString BatteryLabel(int32 Level, int32 Language = 0);
	// 101.1: mark (or ask for) a stale pairing, see FDevice::bPairingStale
	void SetDevicePairingStale(TArray<FDevice>& Devices, const FString& Id, bool bStale);
	bool PairingStale(const TArray<FDevice>& Devices, const FString& Id);
	// "Name (-58 dBm)" from the device list; if not found, the last remembered name (or the id)
	FString DeviceLabel(const TArray<FDevice>& Devices, const FString& Id, const FString& KnownName);
	// Device types the advertised services stand for, e.g. "Trainer + Powermeter"; empty without services.
	// Language 0 = German, 1 = English, as in WLSettings::T
	FString ServicesLabel(uint8 Services, int32 Language = 0);
	// Manufacturer for the Bluetooth SIG company identifier at the start of the advertisement data
	FString ManufacturerName(int32 CompanyId, int32 Language = 0);
	// One line for the device list (24.8): "Hersteller · Typ", type "Gerät" when no service is advertised
	FString DeviceKind(const FDevice& Device, int32 Language = 0);
	// Clear the device list: the device picker starts with a fresh scan
	void ForgetDevices();
	// 56.2: the device that serves Channel right now, empty if none. Power is the power connection; heart
	// rate and cadence a connected device with that service; cadence falls back to the power source,
	// because trainers and power meters report it too
	FString ChannelDevice(EChannel Channel, const TArray<FDevice>& Devices, bool bPowerConnected, const FString& PowerName);
	// 101.1: the entry behind ChannelDevice, for its battery; nullptr when no device serves the channel
	const FDevice* ChannelDeviceInfo(EChannel Channel, const TArray<FDevice>& Devices);
	// 56.2: the demo devices of -wlfakedevices count as connected from now on (KICKR CORE as power source
	// with control, HRM-Dual as heart rate), so the device page shows the autoconnect without hardware
	// Returns false without -wlfakedevices (nothing to connect)
	bool SetFakeConnected(bool bConnected);
	// -wlfakedevices with -wlfakeconnectat (the device clip): the device page shows every channel on
	// "Automatisch", whatever the profile picked; the profile itself stays untouched
	bool IsDemoAutoconnect();
	// Pairing screen open: scanning runs even when both connections are up
	void SetPairing(bool bPairing);
	// is a Control Point (0x2AD9) present at the power source? then ERG and grade can be set
	bool ControlAvailable();

	// Add a device or update it by id (case-insensitive), returns the index.
	// An empty name does not overwrite a known one, an empty id is dropped.
	int32 AddOrUpdateDevice(TArray<FDevice>& Devices, const FDevice& Device);

	// Starts the central manager (triggers macOS's Bluetooth prompt the first time).
	// false if the platform has no Bluetooth LE. Calling it repeatedly is harmless.
	bool Start();
	// Scan off, disconnect; the manager stays around for another start
	void Stop();
	void Scan(bool bScanning);
	TArray<FDevice> Devices();
	// Connects to a device from Devices(); a cancellation reconnects itself
	void Connect(const FString& Id);
	bool IsConnected();
	FString ConnectedName();
	EState GetState();

	// Connect to the first device offering the Fitness Machine service (0x1826); if none
	// appears, after 5 s to the first Cycling Power device (0x1818, pure power meter).
	// After connecting, measurements (0x2AD2, 0x2A63, 0x2A37) are subscribed and the Control Point
	// (0x2AD9) takes over control. A second connection takes a heart-rate strap (0x180D) or
	// cadence sensor (0x1816, 0x2A5B); both only deliver measurements. The commands are built by
	// WLBleParse.
	void WatchFitnessMachine(bool bWatch);
	// Allow automatic search for the power source (ride goes over Bluetooth) or not
	// (ride goes over the UDP bridge; a heart-rate strap alone must not occupy the trainer). An
	// explicitly chosen power source connects regardless.
	void WatchPower(bool bWatch);
	bool HasData(); // did power data arrive in the last 3 s?
	float Watts();
	float Cadence();
	float HeartRate();
	void WriteControlPoint(const TArray<uint8>& Data);
	// Spindown/calibration on the trainer (FTMS 0x13); no-op without a Control Point
	void SpinDown(bool bStart);
	// 0 = not started, 1 = running/requested, 2 = done, 3 = error or unsupported,
	// 4 = stop pedaling (trainer wants to spin down)
	int32 SpinDownState();
	// Click remote (v1 plain text and v2 pair): scan and receive buttons; needs no power connection
	void WatchButtons(bool bWatch);
	// fetch a pressed button (edge, not held state); None if none is waiting
	EButton TakeButton();
}
