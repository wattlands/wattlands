#pragma once

#include "CoreMinimal.h"
#include "WLBle.h"

// 83.1: ANT+ over a USB stick without the Python bridge (plan: docs/superpowers/plans/2026-11-12-ant-native.md).
// Like WLBle a namespace without UObject; the Mac implementation lives in Mac/WLAntMac.mm (IOUSBHost with its
// own reader thread), other platforms get stubs and keep Scripts/ant_bridge.py.
// 83.3: one ANT channel per chosen device, readings in the same shape as WLBle (watts, cadence, heart rate).
namespace WLAnt
{
	enum class EState : uint8
	{
		Off,       // not started
		Searching, // the probe runs on its own thread
		NoStick,   // no ANT USB stick plugged in (or not on this platform)
		Busy,      // another program holds the stick, e.g. Scripts/ant_bridge.py
		NoKey,     // Saved/ant_network_key is missing or broken
		Failed,    // found, but it did not answer as an ANT stick should
		Ready,
	};

	const TCHAR* StateName(EState State);

	// Looks for the stick on a thread of its own, the game thread does not wait; again only after Stop
	void Start();
	// Lets go of the stick and closes every channel; waits for the reader thread (at most a few seconds)
	void Stop();
	EState GetState();

	// 83.3: the ANT+ network key as 8 bytes, from Saved/ant_network_key (16 hex digits, spaces allowed);
	// false when the file is missing or not 16 hex digits. The key must not be shipped before the user's
	// Garmin adopter registration (decision of 12.11.2026)
	bool LoadNetworkKey(TArray<uint8>& Out);

	// 83.3: one channel per chosen device. A device id ("ant:<type>:<number>") opens its channel;
	// "" means automatic (ANT stays quiet, the ride keeps BLE/UDP) and WLBle::OffDevice closes it
	void Assign(WLBle::EChannel Channel, const FString& Id);

	// 83.5: devices the stick has seen, in the same shape as WLBle::Devices(); with -wlant without a
	// choice the stick searches FE-C, then power meter, heart rate and cadence (placeholders)
	TArray<WLBle::FDevice> Devices();
	// 83.5: Bluetooth and ANT+ in one list for the device page (duplicates by id keep the newer entry)
	TArray<WLBle::FDevice> AllDevices();
	// 83.5: "ANT+ Trainer 4711" (type from ANT+ profile, translated; Language 0 = German, 1 = English)
	FString DeviceName(uint8 Type, uint32 Number, int32 Language = 0);

	// 83.5: scan while the device page is open, back to the ride channels afterwards
	void SetPairing(bool bPairing);
	// 83.5: clear the seen devices, the picker then starts with a fresh scan (as WLBle::ForgetDevices)
	void ForgetDevices();

	// 83.3: readings of the assigned channels; HasData = power within the last 3 s (as in WLBle)
	bool HasData();
	float Watts();
	float Cadence();
	float HeartRate();

	// 83.5: is the device of that channel connected (open channel with data in the last 3 s)?
	bool IsConnected(WLBle::EChannel Channel);
	// name of the device serving the channel, empty when none
	FString ConnectedName(WLBle::EChannel Channel);

	// 83.4: FE-C control on the power channel; no-op unless that channel is an ANT+ trainer
	bool ControlAvailable();
	void SetTrackResistance(double GradePercent, double GearFactor);
	void SetTargetPower(double Watts);
	void SetUserConfiguration(double RiderKg, double BikeKg);

	// 83.7: zero offset at the power meter (page 1/0xAA) or spindown at the FE-C trainer (page 1, bit 7);
	// state as WLBle::SpinDownState: 0 = not started, 1 = running, 2 = done, 3 = failed or unsupported
	bool CalibrationAvailable();
	void StartCalibration();
	int32 CalibrationState();

	// 83.2 ids: "ant:<type>:<number>"
	inline bool IsAntDevice(const FString& Id) { return Id.StartsWith(TEXT("ant:")); }
}
