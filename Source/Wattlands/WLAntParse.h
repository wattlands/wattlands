			// ponytail: torque-only meters (pages 0x11/0x12 without 0x10, CTF 0x20) give no watts; compute
			// 128 pi x delta torque / delta period from those pages if such a meter shows up
#pragma once

#include "CoreMinimal.h"
#include "WLBleParse.h"

// 83.1: the serial frames of an ANT USB stick (ANT Message Protocol and Usage 5.1, ch. 7.1): sync 0xA4, data
// length, message id, data, XOR of all bytes before. 83.2: broadcasts with extended data, the data pages of
// the device profiles, FE-C commands and device ids. Pure logic without a platform, tested in
// Tests/WLAntParseTest.cpp.
namespace WLAntParse
{
	constexpr uint8 Sync = 0xA4;
	constexpr uint8 MsgReset = 0x4A;
	constexpr uint8 MsgRequest = 0x4D;
	constexpr uint8 MsgStartup = 0x6F;
	constexpr uint8 MsgCapabilities = 0x54;
	constexpr uint8 MsgBroadcast = 0x4E;
	constexpr uint8 MsgAcknowledged = 0x4F;
	// 83.3: channel set-up (ANT Message Protocol 9.5): assign, id, period, search timeout, frequency, open
	// and close, network key, extended messages (channel id and RSSI) and the channel scan mode of the list
	constexpr uint8 MsgResponse = 0x40;
	constexpr uint8 MsgAssignChannel = 0x42;
	constexpr uint8 MsgSetChannelPeriod = 0x43;
	constexpr uint8 MsgSetChannelSearchTimeout = 0x44;
	constexpr uint8 MsgSetChannelFrequency = 0x45;
	constexpr uint8 MsgSetNetworkKey = 0x46;
	constexpr uint8 MsgOpenChannel = 0x4B;
	constexpr uint8 MsgCloseChannel = 0x4C;
	constexpr uint8 MsgSetChannelId = 0x51;
	constexpr uint8 MsgScanMode = 0x5B;
	constexpr uint8 MsgEnableExtended = 0x6E;
	// Capabilities byte 4 (advanced options 2), bit 0x04: continuous scan mode — what the device list needs
	constexpr uint8 CapabilityScan = 0x04;
	// The longest message (a broadcast with channel id, RSSI and timestamp) carries 19 data bytes; a "length"
	// above this bound is a stray 0xA4 inside other bytes, not a frame
	constexpr int32 MaxData = 32;

	inline TArray<uint8> Frame(uint8 Id, TConstArrayView<uint8> Data)
	{
		TArray<uint8> Out;
		Out.Add(Sync);
		Out.Add(static_cast<uint8>(Data.Num()));
		Out.Add(Id);
		Out.Append(Data.GetData(), Data.Num());
		uint8 Sum = 0;
		for (const uint8 Byte : Out)
		{
			Sum ^= Byte;
		}
		Out.Add(Sum);
		return Out;
	}

	struct FMessage
	{
		uint8 Id = 0;
		TArray<uint8> Data;
	};

	// Takes the first whole frame off the front of Buffer (the bytes as they came from the stick, USB packets
	// appended). Bytes before a sync byte and frames with a bad checksum are dropped, so the reader finds its
	// step again; false while no whole frame is there yet (the rest stays for the next packet).
	inline bool Next(TArray<uint8>& Buffer, FMessage& Out)
	{
		for (;;)
		{
			const int32 Start = Buffer.IndexOfByKey(Sync);
			if (Start == INDEX_NONE)
			{
				Buffer.Reset();
				return false;
			}
			Buffer.RemoveAt(0, Start, EAllowShrinking::No);
			if (Buffer.Num() < 2)
			{
				return false;
			}
			const int32 Length = Buffer[1];
			if (Length > MaxData)
			{
				Buffer.RemoveAt(0, 1, EAllowShrinking::No);
				continue;
			}
			if (Buffer.Num() < Length + 4)
			{
				return false;
			}
			uint8 Sum = 0;
			for (int32 Index = 0; Index < Length + 3; ++Index)
			{
				Sum ^= Buffer[Index];
			}
			if (Sum != Buffer[Length + 3])
			{
				Buffer.RemoveAt(0, 1, EAllowShrinking::No);
				continue;
			}
			Out.Id = Buffer[2];
			Out.Data = TArray<uint8>(Buffer.GetData() + 3, Length);
			Buffer.RemoveAt(0, Length + 4, EAllowShrinking::No);
			return true;
		}
	}

	// 83.2: device types of the ANT+ profiles (byte 2 of the channel id, without the pairing bit 0x80)
	constexpr uint8 TypePower = 0x0B;
	constexpr uint8 TypeFec = 0x11;
	constexpr uint8 TypeHeartRate = 0x78;
	constexpr uint8 TypeSpeedCadence = 0x79;
	constexpr uint8 TypeCadence = 0x7A;

	// Who sent a broadcast. The device number has 20 bits: the upper 4 come from the transmission type's high nibble
	struct FChannelId
	{
		uint32 Number = 0;
		uint8 Type = 0;
		uint8 TransType = 0;
	};

	// Broadcast or acknowledged data: channel, 8 bytes page, then — with extended messages on — a flag byte with
	// the channel id (0x80) and RSSI (0x40), in this order
	struct FBroadcast
	{
		uint8 Channel = 0;
		uint8 Page[8] = {};
		bool bHasId = false;
		FChannelId Id;
		bool bHasRssi = false;
		int8 Rssi = 0; // dBm
	};

	inline bool Broadcast(const FMessage& Message, FBroadcast& Out)
	{
		const TArray<uint8>& D = Message.Data;
		if ((Message.Id != MsgBroadcast && Message.Id != MsgAcknowledged) || D.Num() < 9)
		{
			return false;
		}
		Out = FBroadcast();
		Out.Channel = D[0];
		FMemory::Memcpy(Out.Page, D.GetData() + 1, 8);
		if (D.Num() < 10)
		{
			return true;
		}
		const uint8 Flag = D[9];
		int32 At = 10;
		if ((Flag & 0x80) && D.Num() >= At + 4)
		{
			Out.bHasId = true;
			Out.Id.TransType = D[At + 3];
			Out.Id.Type = D[At + 2] & 0x7F;
			Out.Id.Number = D[At] | (D[At + 1] << 8) | ((Out.Id.TransType >> 4) << 16);
			At += 4;
		}
		else if (Flag & 0x80)
		{
			return true; // cut short: do not read id bytes as RSSI
		}
		if ((Flag & 0x40) && D.Num() >= At + 3)
		{
			Out.bHasRssi = true;
			Out.Rssi = static_cast<int8>(D[At + 1]); // byte 0 is the measurement type, byte 2 the threshold
		}
		return true;
	}

	// The profile id of an ANT device, next to the BLE UUIDs in the same profile keys: "ant:17:4711". It keeps
	// the 20 bit number but not the low nibble of the transmission type, so a channel opens with transmission
	// type 0 (wildcard) and Number & 0xFFFF; the extended id of the first page then confirms the upper bits
	inline FString DeviceId(uint8 Type, uint32 Number)
	{
		return FString::Printf(TEXT("ant:%u:%u"), Type & 0x7F, Number & 0xFFFFF);
	}

	inline bool ParseDeviceId(const FString& Id, uint8& OutType, uint32& OutNumber)
	{
		TArray<FString> Parts;
		if (Id.ParseIntoArray(Parts, TEXT(":"), false) != 3 || Parts[0] != TEXT("ant") || !Parts[1].IsNumeric()
			|| !Parts[2].IsNumeric() || Parts[1].Contains(TEXT(".")) || Parts[2].Contains(TEXT(".")))
		{
			return false;
		}
		const int64 Type = FCString::Atoi64(*Parts[1]);
		const int64 Number = FCString::Atoi64(*Parts[2]);
		if (Type < 1 || Type > 0x7F || Number < 1 || Number > 0xFFFFF)
		{
			return false; // 0 is the wildcard of a search, not a device
		}
		OutType = static_cast<uint8>(Type);
		OutNumber = static_cast<uint32>(Number);
		return true;
	}

	// What one channel remembers between pages: the power counters and the crank counters
	struct FSensorState
	{
		uint8 Event = 0;
		uint16 Accumulated = 0;
		bool bHasEvent = false;
		WLBleParse::FCrank Crank;
	};

	// Power from the accumulated watts over the event count (both wrap), so lost pages do not falsify it; a
	// repeated event or the first page give the instantaneous power (Instant < 0 = invalid)
	inline bool PowerFromEvents(uint8 Event, uint16 Accumulated, float Instant, FSensorState& State, float& OutWatts)
	{
		const bool bNew = State.bHasEvent && Event != State.Event;
		const uint8 Events = static_cast<uint8>(Event - State.Event);
		const uint16 Watts = static_cast<uint16>(Accumulated - State.Accumulated);
		State.Event = Event;
		State.Accumulated = Accumulated;
		State.bHasEvent = true;
		if (bNew)
		{
			OutWatts = FMath::Min(static_cast<float>(Watts) / Events, 4000.f);
			return true;
		}
		OutWatts = Instant;
		return Instant >= 0.f;
	}

	// One data page of a device of the type into watts, cadence and heart rate; fields the page does not carry
	// stay empty. Speed is left out on purpose: the physics computes it (as in WLBleParse::SpeedCadence).
	inline WLBleParse::FIndoorBike Decode(uint8 Type, const uint8 (&Page)[8], FSensorState& State)
	{
		WLBleParse::FIndoorBike Out;
		const auto Cadence = [&Out](uint8 Rpm)
		{
			if (Rpm != 0xFF)
			{
				Out.Cadence = Rpm;
				Out.bHasCadence = true;
			}
		};
		const auto Crank = [&Out, &State](uint16 Time1024, uint16 Revs)
		{
			Out.bHasCadence = WLBleParse::CadenceFromCrank(Revs, Time1024, State.Crank, Out.Cadence);
		};
		switch (Type & 0x7F)
		{
		case TypePower:
			if (Page[0] == 0x10) // standard power only: event, pedal balance, cadence, accumulated, instantaneous
			{
				Cadence(Page[3]);
				Out.bHasWatts = PowerFromEvents(Page[1], Page[4] | (Page[5] << 8), Page[6] | (Page[7] << 8), State, Out.Watts);
			}
			else if (Page[0] == 0x11 || Page[0] == 0x12) // wheel or crank torque: only the cadence is used
			{
				Cadence(Page[3]);
			}
			break;
		case TypeFec:
			if (Page[0] == 0x19) // page 25, stationary bike: event, cadence, accumulated, 12 bit instantaneous
			{
				Cadence(Page[2]);
				const int32 Instant = Page[5] | ((Page[6] & 0x0F) << 8);
				Out.bHasWatts = PowerFromEvents(Page[1], Page[3] | (Page[4] << 8), Instant == 0xFFF ? -1.f : Instant, State, Out.Watts);
			}
			else if (Page[0] == 0x10 && Page[6] != 0xFF && Page[6] != 0) // general data: heart rate passed through
			{
				Out.HeartRate = Page[6];
				Out.bHasHeartRate = true;
			}
			break;
		case TypeHeartRate:
			if (Page[7] != 0) // every page carries the computed heart rate in byte 7
			{
				Out.HeartRate = Page[7];
				Out.bHasHeartRate = true;
			}
			break;
		case TypeSpeedCadence: // no pages: bytes 0-3 crank event time and revolutions, 4-7 the wheel
			Crank(Page[0] | (Page[1] << 8), Page[2] | (Page[3] << 8));
			break;
		case TypeCadence: // byte 0 page, 1-3 page specific, 4-7 crank event time and revolutions
			Crank(Page[4] | (Page[5] << 8), Page[6] | (Page[7] << 8));
			break;
		default:
			break;
		}
		return Out;
	}

	// FE-C commands, 8 bytes each, sent as acknowledged data; byte for byte as in Scripts/ant_bridge.py.
	// Page 51 track resistance: grade × gear factor in 0.01 % from -200 %, rolling resistance 0.004 × gear factor.
	inline TArray<uint8> TrackResistance(double GradePercent, double GearFactor = 1.0)
	{
		const int32 Grade = FMath::Clamp(FMath::RoundToInt32((FMath::Clamp(GradePercent * GearFactor, -200.0, 200.0) + 200.0) * 100.0), 0, 0xFFFE);
		const uint8 Crr = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(0.0040 * GearFactor / 5e-5), 0, 255));
		return { 0x33, 0xFF, 0xFF, 0xFF, 0xFF, static_cast<uint8>(Grade & 0xFF), static_cast<uint8>(Grade >> 8), Crr };
	}

	// Page 49 target power (ERG) in 0.25 W, at most 4000 W
	inline TArray<uint8> TargetPower(double Watts)
	{
		const int32 Quarter = FMath::Clamp(FMath::RoundToInt32(Watts * 4.0), 0, 16000);
		return { 0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, static_cast<uint8>(Quarter & 0xFF), static_cast<uint8>(Quarter >> 8) };
	}

	// Page 55 user configuration: rider in 0.01 kg, bike in 0.05 kg (12 bit over bytes 4-5, the low nibble of
	// byte 4 is the wheel diameter offset, 0xF = unknown), wheel 0.67 m (700 × 23c, 2096 mm round), gear ratio unknown
	inline TArray<uint8> UserConfiguration(double RiderKg, double BikeKg)
	{
		const int32 Rider = FMath::Clamp(FMath::RoundToInt32(RiderKg * 100.0), 0, 0xFFFE);
		const int32 Bike = FMath::Clamp(FMath::RoundToInt32(BikeKg * 20.0), 0, 1000);
		return { 0x37, static_cast<uint8>(Rider & 0xFF), static_cast<uint8>(Rider >> 8), 0xFF,
			static_cast<uint8>(((Bike & 0x0F) << 4) | 0x0F), static_cast<uint8>(Bike >> 4), 67, 0x00 };
	}

	// 83.7: FE-C calibration request (page 1, bit 6 = zero offset, bit 7 = spindown). The trainer answers
	// page 1 with the same bit set when it is done; a power meter answers page 1 with 0xAC (done) or 0xAF
	// (failed) to the 0xAA request below
	inline TArray<uint8> CalibrationRequest(bool bSpindown)
	{
		return { 0x01, static_cast<uint8>(bSpindown ? 0x80 : 0x40), 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	}

	// 83.7: zero offset request of a power meter (page 1, 0xAA)
	inline TArray<uint8> CalibrationStart()
	{
		return { 0x01, 0xAA, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	}

	// Calibration answer of the device type; false for pages that are no answer. OutState 2 = finished,
	// 3 = failed (a still running FE-C calibration stays false until the bit shows up)
	inline bool CalibrationStatus(uint8 Type, const uint8 (&Page)[8], int32& OutState)
	{
		if (Page[0] != 0x01)
		{
			return false;
		}
		if ((Type & 0x7F) == TypeFec)
		{
			if ((Page[1] & 0xC0) != 0)
			{
				OutState = 2;
				return true;
			}
			return false;
		}
		if (Page[1] == 0xAC || Page[1] == 0xAF)
		{
			OutState = Page[1] == 0xAC ? 2 : 3;
			return true;
		}
		return false;
	}

	// 83.3: Lib Config (0x6E) with 0xC0 switches extended messages on (channel id and RSSI with every
	// broadcast) — the device list needs both; byte 0 is the filler
	inline TArray<uint8> EnableExtendedMessages()
	{
		return { 0x00, 0xC0 };
	}
}
