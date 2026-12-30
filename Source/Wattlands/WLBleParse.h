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

	// 131.1: Zwift Click v2 (a pair of pods, vendor service 0xFC82, plain session as in
	// Docs/research-zwift-click.md). The buttons arrive as 0x23 + protobuf field 1, a 32-bit mask
	// where 0 = pressed (idle frame 23 08 ff ff ff ff 0f).
	enum EClickBit : uint32
	{
		ClickLeft = 1u << 0, ClickUp = 1u << 1, ClickRight = 1u << 2, ClickDown = 1u << 3,
		ClickA = 1u << 4, ClickB = 1u << 5, ClickY = 1u << 6, ClickZ = 1u << 7,
		ClickMinus = 1u << 8, ClickPlus = 1u << 12,
		ClickKnown = ClickLeft | ClickUp | ClickRight | ClickDown | ClickA | ClickB | ClickY | ClickZ
			| ClickMinus | ClickPlus,
	};
	// Plain session: open with "RideOn" 02 03, then 00 08 00 and 00 08 10 (100 ms apart); FF 04 00 acks
	// (300 ms after the opening or on the pod's "RideOn" echo). 0x18 resets a pod that stopped.
	TArray<uint8> ClickV2Open();
	TArray<uint8> ClickV2Step1();
	TArray<uint8> ClickV2Step2();
	TArray<uint8> ClickV2Ack();
	TArray<uint8> ClickReset();
	// 0x23 frame: OutPressed = bits held down this frame (active high, EClickBit); false if not a 0x23 frame
	bool ClickV2Button(const uint8* Data, int32 Size, uint32& OutPressed);
	// FF 03 ... on the async characteristic: crypto challenge, answer with ClickV2Ack
	bool ClickV2Challenge(const uint8* Data, int32 Size);
	// FF 05 00 EA 05 / FF 05 00 FA 05: the pod stopped its button stream (answer with ClickReset)
	bool ClickV2Stopped(const uint8* Data, int32 Size);
	// 131.1: button edges across the two pods. The pair mirrors each press (the left pod relays the
	// right one), so a bit fires only when no link held it before. Link 0/1 = the two connections.
	struct FClickButtons
	{
		uint32 Held[2] = { 0, 0 };
		// Pressed = bits down with this frame (active high); returns the bits newly pressed
		uint32 Update(int32 Link, uint32 Pressed);
		// A link dropped: its buttons count as released, so a reconnect can fire them again
		void Reset(int32 Link);
	};
}
