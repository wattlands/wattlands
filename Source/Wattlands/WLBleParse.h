#pragma once

#include "CoreMinimal.h"

// FTMS and heart-rate parsers without platform code (tests in Tests/WLBleParseTest.cpp). Little-endian,
// field order as in Scripts/trainer_bridge.py and Docs/research-ble.md.
namespace WLBleParse
{
	// 98.4: ceilings of a plausible measurement, as in the UDP path (WLPowerSource.cpp); a broken packet
	// must not become a lasting power record
	inline constexpr float MaxWatts = 3000.f;
	inline constexpr float MaxHeartRate = 250.f;

	struct FIndoorBike
	{
		float Watts = 0.f;
		float Cadence = 0.f;   // rpm
		float HeartRate = 0.f;
		bool bHasWatts = false;
		bool bHasCadence = false;
		bool bHasHeartRate = false;
	};

	// Indoor Bike Data 0x2AD2: flags u16, then fields per set bits; missing fields
	// (truncated packet) stay empty instead of showing 0.
	FIndoorBike IndoorBikeData(const uint8* Data, int32 Size);

	// Crank data from Cycling Power / CSC: counter values are 16 bit and wrap around
	struct FCrank
	{
		uint16 Revs = 0;
		uint16 Time = 0; // 1/1024 s
		bool bValid = false;
	};
	// 98.4: crank state of one connection; Cycling Power and Speed/Cadence keep their own, because a device
	// may report both with separate counters
	struct FLinkCranks
	{
		FCrank Power;
		FCrank SpeedCadence;
	};
	// New cadence from crank counter values; false if no new event arrived (keep the old value then)
	bool CadenceFromCrank(uint16 Revs, uint16 Time1024, FCrank& State, float& OutCadence);

	// Cycling Power 0x2A63: power from byte 2, cadence only with a crank field (bit 5)
	FIndoorBike CyclingPower(const uint8* Data, int32 Size, FCrank& Crank);

	// Heart rate 0x2A37: 8 or 16 bit depending on flags bit 0
	float HeartRate(const uint8* Data, int32 Size);

	// Speed/Cadence 0x2A5B: flags u8, optional wheel revolutions (6 bytes) and crank (4 bytes).
	// The game only uses cadence; speed comes from the route physics.
	FIndoorBike SpeedCadence(const uint8* Data, int32 Size, FCrank& Crank);

	// FTMS Control Point 0x2AD9
	TArray<uint8> RequestControl();                                     // 0x00
	TArray<uint8> TargetPower(float Watts);                             // 0x05 s16
	TArray<uint8> Simulation(float GradePercent, float Crr, float Cw); // 0x11 s16 wind, s16 grade 0.01 %, u8 Crr 0.0001, u8 Cw 0.01 kg/m
	// Spindown/calibration (0x13): 0x01 start, 0x02 ignore
	TArray<uint8> SpinDown(uint8 Control);
	// Fitness Machine Status 0x2ADA: spindown status 0x14 with value 0x01 requested, 0x02 done,
	// 0x03 error, 0x04 do not pedal; false if the packet is not a spindown status
	bool SpinDownStatus(const uint8* Data, int32 Size, uint8& OutStatus);
	// Response 0x80 <op> <result>; 0x01 = OK
	bool IsControlResponse(const uint8* Data, int32 Size, uint8& OutOp, bool& bOutOk);

	// Click remote (v1, plain text): handshake "RideOn" on the Control Point, then button frames 0x37.
	// Protobuf fields 1 = plus, 2 = minus, value 0 = pressed, 1 = released.
	TArray<uint8> ClickHandshake();
	bool ClickButton(const uint8* Data, int32 Size, bool& bOutPlus, bool& bOutMinus);
}
