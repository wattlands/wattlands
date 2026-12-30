#include "WLBleParse.h"

namespace
{
	uint16 ReadU16(const uint8* Data)
	{
		return static_cast<uint16>(Data[0] | (Data[1] << 8));
	}

	int16 ReadS16(const uint8* Data)
	{
		return static_cast<int16>(ReadU16(Data));
	}

	// Skip fields without reading past the packet
	bool NeedBytes(const uint8* Data, int32 Size, int32 Offset, int32 Count)
	{
		return Data && Size >= Offset + Count;
	}

	// Protobuf varint from index; afterwards index points to the next byte
	bool ReadVarint(const uint8* Data, int32 Size, int32& Index, uint32& Out)
	{
		Out = 0;
		for (int32 Shift = 0; Shift < 35; Shift += 7)
		{
			if (Index >= Size)
			{
				return false;
			}
			const uint8 Byte = Data[Index++];
			Out |= static_cast<uint32>(Byte & 0x7F) << Shift;
			if ((Byte & 0x80) == 0)
			{
				return true;
			}
		}
		return false; // more than 5 bytes is not a valid varint
	}
}

WLBleParse::FIndoorBike WLBleParse::IndoorBikeData(const uint8* Data, int32 Size)
{
	FIndoorBike Out;
	if (!NeedBytes(Data, Size, 0, 2))
	{
		return Out;
	}
	const uint16 Flags = ReadU16(Data);
	int32 Offset = 2;
	// Bit 0 set means "no instantaneous speed" (more data)
	if (!(Flags & 0x0001))
	{
		Offset += 2;
	}
	if (Flags & 0x0002)
	{
		Offset += 2; // average speed
	}
	if (Flags & 0x0004)
	{
		if (NeedBytes(Data, Size, Offset, 2))
		{
			Out.Cadence = FMath::Clamp(ReadU16(Data + Offset) * 0.5f, 0.f, 250.f);
			Out.bHasCadence = true;
		}
		Offset += 2;
	}
	if (Flags & 0x0008)
	{
		Offset += 2; // average cadence
	}
	if (Flags & 0x0010)
	{
		Offset += 3; // total distance
	}
	if (Flags & 0x0020)
	{
		Offset += 2; // resistance level
	}
	if (Flags & 0x0040)
	{
		if (NeedBytes(Data, Size, Offset, 2))
		{
			Out.Watts = FMath::Min(static_cast<float>(ReadS16(Data + Offset)), MaxWatts); // 98.4: negative raw values stay
			Out.bHasWatts = true;
		}
		Offset += 2;
	}
	if (Flags & 0x0080)
	{
		Offset += 2; // average power
	}
	if (Flags & 0x0100)
	{
		Offset += 5; // total energy, per hour, per minute
	}
	// 98.4: a trainer without its own pulse sends 0 here; only > 0 is a measurement, so it does not
	// overwrite the strap
	if ((Flags & 0x0200) && NeedBytes(Data, Size, Offset, 1) && Data[Offset] > 0)
	{
		Out.HeartRate = FMath::Min(static_cast<float>(Data[Offset]), MaxHeartRate);
		Out.bHasHeartRate = true;
	}
	return Out;
}

bool WLBleParse::CadenceFromCrank(uint16 Revs, uint16 Time1024, FCrank& State, float& OutCadence)
{
	// Sensors repeat the old event time; then there is nothing to compute (and no division by 0)
	if (!State.bValid || Time1024 == State.Time)
	{
		State.Revs = Revs;
		State.Time = Time1024;
		State.bValid = true;
		return false;
	}
	const uint16 dRevs = static_cast<uint16>(Revs - State.Revs);
	const uint16 dTime = static_cast<uint16>(Time1024 - State.Time);
	State.Revs = Revs;
	State.Time = Time1024;
	if (dTime == 0)
	{
		return false;
	}
	// a counter value right after connecting can have a tiny time difference; as in the
	// UDP path, the display stays in a plausible range
	OutCadence = FMath::Clamp(dRevs * 60.f * 1024.f / dTime, 0.f, 250.f);
	return true;
}

WLBleParse::FIndoorBike WLBleParse::CyclingPower(const uint8* Data, int32 Size, FCrank& Crank)
{
	FIndoorBike Out;
	if (!NeedBytes(Data, Size, 0, 4))
	{
		return Out;
	}
	const uint16 Flags = ReadU16(Data);
	Out.Watts = FMath::Min(static_cast<float>(ReadS16(Data + 2)), MaxWatts); // 98.4
	Out.bHasWatts = true;
	// Flags from bit 0 are optional extra fields; crank data lies behind balance and torque
	int32 Offset = 4;
	if (Flags & 0x0001)
	{
		Offset += 1;
	}
	if (Flags & 0x0004)
	{
		Offset += 2;
	}
	if (Flags & 0x0010)
	{
		Offset += 6;
	}
	if ((Flags & 0x0020) && NeedBytes(Data, Size, Offset, 4))
	{
		float Cadence = 0.f;
		if (CadenceFromCrank(ReadU16(Data + Offset), ReadU16(Data + Offset + 2), Crank, Cadence))
		{
			Out.Cadence = Cadence;
			Out.bHasCadence = true;
		}
	}
	return Out;
}

float WLBleParse::HeartRate(const uint8* Data, int32 Size)
{
	if (!NeedBytes(Data, Size, 0, 2))
	{
		return 0.f;
	}
	const uint8 Flags = Data[0];
	if (Flags & 0x01)
	{
		return NeedBytes(Data, Size, 1, 2) ? FMath::Min(static_cast<float>(ReadU16(Data + 1)), MaxHeartRate) : 0.f; // 98.4
	}
	return FMath::Min(static_cast<float>(Data[1]), MaxHeartRate);
}

WLBleParse::FIndoorBike WLBleParse::SpeedCadence(const uint8* Data, int32 Size, FCrank& Crank)
{
	FIndoorBike Out;
	if (!NeedBytes(Data, Size, 0, 1))
	{
		return Out;
	}
	const uint8 Flags = Data[0];
	int32 Offset = 1;
	if (Flags & 0x01)
	{
		Offset += 6; // wheel revolutions and time
	}
	if ((Flags & 0x02) && NeedBytes(Data, Size, Offset, 4))
	{
		float Cadence = 0.f;
		if (CadenceFromCrank(ReadU16(Data + Offset), ReadU16(Data + Offset + 2), Crank, Cadence))
		{
			Out.Cadence = Cadence;
			Out.bHasCadence = true;
		}
	}
	return Out;
}

TArray<uint8> WLBleParse::SpinDown(uint8 Control)
{
	// 0x13 spindown control (FTMS 4.16.2.20): 0x01 start, 0x02 ignore
	return { 0x13, Control };
}

bool WLBleParse::SpinDownStatus(const uint8* Data, int32 Size, uint8& OutStatus)
{
	// Fitness Machine Status 0x2ADA: 0x14 <status>
	if (!NeedBytes(Data, Size, 0, 2) || Data[0] != 0x14)
	{
		return false;
	}
	OutStatus = Data[1];
	return true;
}

TArray<uint8> WLBleParse::RequestControl()
{
	return { 0x00 };
}

TArray<uint8> WLBleParse::TargetPower(float Watts)
{
	const int16 Target = static_cast<int16>(FMath::Clamp(FMath::RoundToInt(Watts), 0, 32767));
	return { 0x05, static_cast<uint8>(Target & 0xFF), static_cast<uint8>((Target >> 8) & 0xFF) };
}

TArray<uint8> WLBleParse::Simulation(float GradePercent, float Crr, float Cw)
{
	const int16 Grade = static_cast<int16>(FMath::Clamp(FMath::RoundToInt(GradePercent * 100.f), -32768, 32767));
	const uint8 CrrByte = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Crr * 10000.f), 0, 255));
	const uint8 CwByte = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Cw * 100.f), 0, 255));
	return { 0x11, 0x00, 0x00, // Wind 0
		static_cast<uint8>(Grade & 0xFF), static_cast<uint8>((Grade >> 8) & 0xFF), CrrByte, CwByte };
}

bool WLBleParse::IsControlResponse(const uint8* Data, int32 Size, uint8& OutOp, bool& bOutOk)
{
	if (!NeedBytes(Data, Size, 0, 3) || Data[0] != 0x80)
	{
		return false;
	}
	OutOp = Data[1];
	bOutOk = Data[2] == 0x01;
	return true;
}

TArray<uint8> WLBleParse::ClickHandshake()
{
	// The Click remote (v1) only opens the buttons after this plain-text command
	return { 'R', 'i', 'd', 'e', 'O', 'n' };
}

bool WLBleParse::ClickButton(const uint8* Data, int32 Size, bool& bOutPlus, bool& bOutMinus)
{
	bOutPlus = false;
	bOutMinus = false;
	if (!NeedBytes(Data, Size, 0, 2) || Data[0] != 0x37)
	{
		return false;
	}
	// Frame: 0x37 + protobuf fields (1 = plus, 2 = minus); both 0/1, 0 means pressed.
	// Padding bytes after the frame or a foreign wire type end it without discarding
	// what has already been read.
	bool bSeen = false;
	int32 Index = 1;
	while (Index < Size)
	{
		uint32 Key = 0;
		uint32 Value = 0;
		if (!ReadVarint(Data, Size, Index, Key) || Key == 0 || (Key & 7) != 0
			|| !ReadVarint(Data, Size, Index, Value))
		{
			break;
		}
		const uint32 Field = Key >> 3;
		if (Field == 1)
		{
			bOutPlus = Value == 0;
			bSeen = true;
		}
		else if (Field == 2)
		{
			bOutMinus = Value == 0;
			bSeen = true;
		}
	}
	return bSeen;
}

TArray<uint8> WLBleParse::ClickV2Open()
{
	return { 'R', 'i', 'd', 'e', 'O', 'n', 0x02, 0x03 };
}

TArray<uint8> WLBleParse::ClickV2Step1()
{
	return { 0x00, 0x08, 0x00 };
}

TArray<uint8> WLBleParse::ClickV2Step2()
{
	return { 0x00, 0x08, 0x10 };
}

TArray<uint8> WLBleParse::ClickV2Ack()
{
	return { 0xFF, 0x04, 0x00 };
}

TArray<uint8> WLBleParse::ClickReset()
{
	return { 0x18 };
}

bool WLBleParse::ClickV2Button(const uint8* Data, int32 Size, uint32& OutPressed)
{
	OutPressed = 0;
	if (!NeedBytes(Data, Size, 0, 1) || Data[0] != 0x23)
	{
		return false;
	}
	// protobuf body: field 1 (varint) carries the mask; other fields (analog paddles of a Ride) are skipped
	int32 Index = 1;
	while (Index < Size)
	{
		uint32 Key = 0;
		if (!ReadVarint(Data, Size, Index, Key) || Key == 0)
		{
			return false;
		}
		const uint32 Field = Key >> 3;
		switch (Key & 7)
		{
		case 0:
		{
			uint32 Value = 0;
			if (!ReadVarint(Data, Size, Index, Value))
			{
				return false;
			}
			if (Field == 1)
			{
				OutPressed = (~Value) & ClickKnown;
				return true;
			}
			break;
		}
		case 1: Index += 8; break;
		case 2:
		{
			uint32 Length = 0;
			if (!ReadVarint(Data, Size, Index, Length) || Length > static_cast<uint32>(Size - Index))
			{
				return false;
			}
			Index += static_cast<int32>(Length);
			break;
		}
		case 5: Index += 4; break;
		default: return false;
		}
	}
	return false;
}

bool WLBleParse::ClickV2Challenge(const uint8* Data, int32 Size)
{
	return NeedBytes(Data, Size, 0, 2) && Data[0] == 0xFF && Data[1] == 0x03;
}

bool WLBleParse::ClickV2Stopped(const uint8* Data, int32 Size)
{
	// FF 05 00 EA 05 <len> <protobuf>: field 2 is the lock state; 0 right after the start (the pod is fine),
	// 1 when it stopped sending buttons (locked without a Zwift unlock), field 3 the countdown value.
	// FF 05 00 FA 05 is a periodic heartbeat with other fields (measured on a real pair, field 2 is no state).
	if (!NeedBytes(Data, Size, 0, 6) || Data[0] != 0xFF || Data[1] != 0x05 || Data[2] != 0x00
		|| Data[3] != 0xEA || Data[4] != 0x05)
	{
		return false;
	}
	int32 Index = 6;
	while (Index < Size)
	{
		uint32 Key = 0;
		if (!ReadVarint(Data, Size, Index, Key) || Key == 0)
		{
			return false;
		}
		const uint32 Field = Key >> 3;
		switch (Key & 7)
		{
		case 0:
		{
			uint32 Value = 0;
			if (!ReadVarint(Data, Size, Index, Value))
			{
				return false;
			}
			if (Field == 2)
			{
				return Value != 0;
			}
			break;
		}
		case 1: Index += 8; break;
		case 2:
		{
			uint32 Length = 0;
			if (!ReadVarint(Data, Size, Index, Length) || Length > static_cast<uint32>(Size - Index))
			{
				return false;
			}
			Index += static_cast<int32>(Length);
			break;
		}
		case 5: Index += 4; break;
		default: return false;
		}
	}
	return false;
}

uint32 WLBleParse::FClickButtons::Update(int32 Link, uint32 Pressed)
{
	if (Link < 0 || Link > 1)
	{
		return 0;
	}
	Pressed &= ClickKnown;
	const uint32 Before = Held[Link];
	Held[Link] = Pressed;
	const uint32 Other = Held[1 - Link];
	// ponytail: a release still in flight on the other pod can swallow a very fast re-press of the same
	// button (~one frame); the pod's burst repeats make that rare. Per-button release timestamps if it ever shows.
	return Pressed & ~Before & ~Other;
}

void WLBleParse::FClickButtons::Reset(int32 Link)
{
	if (Link >= 0 && Link <= 1)
	{
		Held[Link] = 0;
	}
}
