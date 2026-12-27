#pragma once

#include "CoreMinimal.h"
#include "WLRide.h"
#include "WLSaveFile.h"

// FIT export (9.2): a recorded ride as an activity in the Garmin FIT format.
// Structure per the FIT protocol: 14-byte header with its own checksum, definitions and data,
// checksum over everything at the end. Tested against the reference parser fitparse (Scripts/fit_check.py).
namespace WLFit
{
	// FIT checksum (table from the FIT protocol); computed separately over header and data
	inline uint16 Crc(const TArray<uint8>& Bytes, int32 Count = -1, uint16 InCrc = 0)
	{
		static const uint16 Table[16] = { 0x0000, 0xCC01, 0xD801, 0x1400, 0xF001, 0x3C00, 0x2800, 0xE401,
			0xA001, 0x6C00, 0x7800, 0xB401, 0x5000, 0x9C01, 0x8801, 0x4400 };
		const int32 Num = Count < 0 ? Bytes.Num() : FMath::Min(Count, Bytes.Num());
		uint16 C = InCrc;
		for (int32 i = 0; i < Num; ++i)
		{
			const uint8 Byte = Bytes[i];
			uint16 Tmp = Table[C & 0xF];
			C = (C >> 4) & 0x0FFF;
			C = C ^ Tmp ^ Table[Byte & 0xF];
			Tmp = Table[C & 0xF];
			C = (C >> 4) & 0x0FFF;
			C = C ^ Tmp ^ Table[(Byte >> 4) & 0xF];
		}
		return C;
	}

	enum EBaseType : uint8
	{
		Enum = 0x00,
		Uint8 = 0x02,
		Uint16 = 0x84,
		Uint32 = 0x86,
		Uint32z = 0x8C,
		String = 0x07,
	};

	struct FField
	{
		uint8 Num;
		uint8 Size;
		uint8 Type;
	};

	// Small writer for the FIT messages (all little endian)
	struct FWriter
	{
		TArray<uint8> Data;

		void U8(uint8 V) { Data.Add(V); }
		void U16(uint16 V) { U8(uint8(V & 0xFF)); U8(uint8(V >> 8)); }
		void U32(uint32 V) { U16(uint16(V & 0xFFFF)); U16(uint16(V >> 16)); }
		// Zero-terminated and padded to Size bytes, the size the definition declares
		void Str(const char* V, int32 Size)
		{
			const int32 Len = FMath::Min(int32(FCStringAnsi::Strlen(V)), Size - 1);
			for (int32 i = 0; i < Size; ++i)
			{
				U8(i < Len ? uint8(V[i]) : 0);
			}
		}

		// Data message: a header byte with the local number, then the fields
		void Msg(uint8 Local) { U8(uint8(Local & 0x0F)); }

		void Def(uint8 Local, uint16 Global, std::initializer_list<FField> Fields)
		{
			U8(uint8(0x40 | Local)); // definition
			U8(0);                   // reserved
			U8(0);                   // little endian
			U16(Global);
			U8(uint8(Fields.size()));
			for (const FField& F : Fields)
			{
				U8(F.Num);
				U8(F.Size);
				U8(F.Type);
			}
		}
	};

	// FIT counts seconds since 1989-12-31, not since 1970
	inline constexpr uint32 FitEpochUnix = 631065600;

	inline uint32 FitTime(uint32 UnixSeconds)
	{
		return UnixSeconds > FitEpochUnix ? UnixSeconds - FitEpochUnix : 0;
	}

	inline uint32 Timestamp(float Seconds, uint32 StartUnix)
	{
		return FitTime(StartUnix) + uint32(FMath::Max(0.f, Seconds));
	}

	// 98.3: a route switch or race line-up moves the rider (WLBike SetRoute/LineUp) between two samples. A step
	// that covers far more ground than the speed allows, or climbs steeper than any road, is such a jump and
	// no climb. ponytail: heuristic (50 m slack, 40 % grade), and only total_ascent/descent skip the jump: the
	// record altitude stream keeps it, so Strava may still count it; a timer stop/start event around the jump if needed.
	inline bool IsTeleport(const FWLRideSample& Q, const FWLRideSample& P)
	{
		const float Ground = FMath::Sqrt(FMath::Square(P.East - Q.East) + FMath::Square(P.North - Q.North));
		const float BySpeed = (P.Speed + Q.Speed) * 0.5f * FMath::Max(0.f, P.T - Q.T);
		return Ground > BySpeed + 50.f || FMath::Abs(P.Altitude - Q.Altitude) > 0.4f * FMath::Max(Ground, BySpeed) + 2.f;
	}

	// total_ascent/descent without the teleports
	inline void Climb(const TArray<FWLRideSample>& S, float& Ascent, float& Descent)
	{
		Ascent = Descent = 0.f;
		for (int32 i = 1; i < S.Num(); ++i)
		{
			if (!IsTeleport(S[i - 1], S[i]))
			{
				const float Step = S[i].Altitude - S[i - 1].Altitude;
				(Step > 0.f ? Ascent : Descent) += FMath::Abs(Step);
			}
		}
	}

	// Ride as a FIT activity: file_id, one record per point, lap, session, activity
	inline TArray<uint8> FromRide(const FWLRide& Ride)
	{
		const TArray<FWLRideSample>& S = Ride.Samples;
		const int32 N = S.Num();
		if (N < 2)
		{
			return {};
		}

		// Key figures for lap and session
		float Ascent = 0.f, Descent = 0.f;
		Climb(S, Ascent, Descent);
		float MaxSpeed = 0.f, MaxPower = 0.f, MaxHeart = 0.f, MaxCadence = 0.f;
		double DistM = 0.0, SumPower = 0.0, SumHeart = 0.0, SumCadence = 0.0;
		int32 HeartCount = 0, CadenceCount = 0;
		TArray<uint32> Distances;
		Distances.SetNum(N);
		for (int32 i = 0; i < N; ++i)
		{
			const FWLRideSample& P = S[i];
			if (i > 0)
			{
				const FWLRideSample& Q = S[i - 1];
				// Distance from speed, not from positions: a route change moves the rider
				// by kilometers, which would distort the track
				DistM += double(P.Speed + Q.Speed) * 0.5 * FMath::Max(0.f, P.T - Q.T);
			}
			Distances[i] = uint32(DistM * 100.0);
			MaxSpeed = FMath::Max(MaxSpeed, P.Speed);
			MaxPower = FMath::Max(MaxPower, P.Power);
			MaxCadence = FMath::Max(MaxCadence, P.Cadence);
			SumPower += P.Power;
			if (P.Cadence > 0.f)
			{
				SumCadence += P.Cadence;
				++CadenceCount;
			}
			if (P.Heart > 0.f)
			{
				MaxHeart = FMath::Max(MaxHeart, P.Heart);
				SumHeart += P.Heart;
				++HeartCount;
			}
		}

		const uint32 StartUnix = Ride.UnixStart;
		const uint32 EndUnix = Timestamp(S[N - 1].T, StartUnix);
		const uint32 Elapsed = uint32(FMath::Max(0.f, S[N - 1].T) * 1000.f);
		const uint16 AvgPower = uint16(FMath::Clamp(SumPower / N, 0.0, 65534.0));
		const uint16 AvgSpeed = uint16(FMath::Clamp(DistM / FMath::Max(1.f, S[N - 1].T) * 1000.0, 0.0, 65534.0));
		// 0xFF is "no value" in FIT; without a heart rate strap there would otherwise be a 0-bpm trace in the file
		const uint8 AvgHeart = HeartCount ? uint8(FMath::Clamp(SumHeart / HeartCount, 0.0, 254.0)) : 0xFF;
		const uint8 MaxHeartByte = HeartCount ? uint8(FMath::Clamp(MaxHeart, 0.f, 254.f)) : 0xFF;
		const uint8 AvgCadence = CadenceCount ? uint8(FMath::Clamp(SumCadence / CadenceCount, 0.0, 254.0)) : 0xFF;
		const uint8 MaxCadenceByte = CadenceCount ? uint8(FMath::Clamp(MaxCadence, 0.f, 254.f)) : 0xFF;
		const uint16 MaxSpeedScaled = uint16(FMath::Clamp(MaxSpeed * 1000.f, 0.f, 65534.f));

		FWriter W;
		// file_id (0): activity from a development device
		W.Def(0, 0, { { 0, 1, Enum }, { 1, 2, Uint16 }, { 2, 2, Uint16 }, { 3, 4, Uint32z }, { 4, 4, Uint32 }, { 8, 10, String } });
		W.Msg(0);
		W.U8(4); // activity
		W.U16(255); // manufacturer: development
		W.U16(1);   // product, the same as in device_info
		W.U32(1); // serial number; 0 counts as "invalid"
		W.U32(FitTime(StartUnix));
		W.Str("Wattlands", 10); // product_name (58.2): services take the source from file_id (name + NUL)

		// device_info (23), 58.2: the game is the recording device, so Strava names the source
		W.Def(5, 23, { { 253, 4, Uint32 }, { 0, 1, Uint8 }, { 2, 2, Uint16 }, { 4, 2, Uint16 }, { 5, 2, Uint16 }, { 27, 10, String } });
		W.Msg(5);
		W.U32(FitTime(StartUnix));
		W.U8(0);     // device_index: creator
		W.U16(255);  // manufacturer: development
		W.U16(1);    // product
		W.U16(100);  // software_version 1.00 (scale 100)
		W.Str("Wattlands", 10);

		// record (20): time, altitude (5/mm, +500 m offset), heart rate, cadence, distance, speed, power.
		// 58.2: no position: a ride on the trainer has none, and a made-up track would draw a map on Strava
		W.Def(1, 20, { { 253, 4, Uint32 }, { 2, 2, Uint16 }, { 3, 1, Uint8 },
			{ 4, 1, Uint8 }, { 5, 4, Uint32 }, { 6, 2, Uint16 }, { 7, 2, Uint16 } });
		for (int32 i = 0; i < N; ++i)
		{
			const FWLRideSample& P = S[i];
			W.Msg(1);
			W.U32(Timestamp(P.T, StartUnix));
			W.U16(uint16(FMath::Clamp((P.Altitude + 500.f) * 5.f, 0.f, 65534.f)));
			W.U8(P.Heart > 0.f ? uint8(FMath::Clamp(P.Heart, 0.f, 254.f)) : 0xFF);
			W.U8(CadenceCount ? uint8(FMath::Clamp(P.Cadence, 0.f, 254.f)) : 0xFF); // 98.3: no sensor, no value
			W.U32(Distances[i]);
			W.U16(uint16(FMath::Clamp(P.Speed * 1000.f, 0.f, 65534.f)));
			W.U16(uint16(FMath::Clamp(P.Power, 0.f, 65534.f)));
		}

		// lap (19): one lap over the whole ride
		W.Def(2, 19, { { 253, 4, Uint32 }, { 0, 1, Enum }, { 1, 1, Enum }, { 2, 4, Uint32 }, { 7, 4, Uint32 },
			{ 8, 4, Uint32 }, { 9, 4, Uint32 }, { 13, 2, Uint16 }, { 14, 2, Uint16 }, { 15, 1, Uint8 }, { 16, 1, Uint8 },
			{ 17, 1, Uint8 }, { 18, 1, Uint8 }, { 19, 2, Uint16 }, { 20, 2, Uint16 }, { 21, 2, Uint16 }, { 22, 2, Uint16 },
			{ 25, 1, Enum }, { 39, 1, Enum } });
		W.Msg(2);
		W.U32(EndUnix);
		W.U8(9);  // event: lap
		W.U8(1);  // event_type: stop
		W.U32(FitTime(StartUnix));
		W.U32(Elapsed);
		W.U32(Elapsed);
		W.U32(Distances[N - 1]);
		W.U16(AvgSpeed);
		W.U16(MaxSpeedScaled);
		W.U8(AvgHeart);
		W.U8(MaxHeartByte);
		W.U8(AvgCadence);
		W.U8(MaxCadenceByte);
		W.U16(AvgPower);
		W.U16(uint16(FMath::Clamp(MaxPower, 0.f, 65534.f)));
		W.U16(uint16(FMath::Clamp(Ascent, 0.f, 65534.f)));
		W.U16(uint16(FMath::Clamp(Descent, 0.f, 65534.f)));
		W.U8(2);  // sport: cycling
		W.U8(58); // sub_sport: virtual_activity (58.2: Strava shows "Virtual Ride")

		// session (18)
		W.Def(3, 18, { { 253, 4, Uint32 }, { 0, 1, Enum }, { 1, 1, Enum }, { 2, 4, Uint32 }, { 5, 1, Enum }, { 6, 1, Enum },
			{ 7, 4, Uint32 }, { 8, 4, Uint32 }, { 9, 4, Uint32 }, { 14, 2, Uint16 }, { 15, 2, Uint16 }, { 16, 1, Uint8 },
			{ 17, 1, Uint8 }, { 18, 1, Uint8 }, { 19, 1, Uint8 }, { 20, 2, Uint16 }, { 21, 2, Uint16 }, { 22, 2, Uint16 },
			{ 23, 2, Uint16 }, { 25, 2, Uint16 }, { 26, 2, Uint16 } });
		W.Msg(3);
		W.U32(EndUnix);
		W.U8(8);  // event: session
		W.U8(1);  // event_type: stop
		W.U32(FitTime(StartUnix));
		W.U8(2);  // sport: cycling
		W.U8(58); // sub_sport: virtual_activity
		W.U32(Elapsed);
		W.U32(Elapsed);
		W.U32(Distances[N - 1]);
		W.U16(AvgSpeed);
		W.U16(MaxSpeedScaled);
		W.U8(AvgHeart);
		W.U8(MaxHeartByte);
		W.U8(AvgCadence);
		W.U8(MaxCadenceByte);
		W.U16(AvgPower);
		W.U16(uint16(FMath::Clamp(MaxPower, 0.f, 65534.f)));
		W.U16(uint16(FMath::Clamp(Ascent, 0.f, 65534.f)));
		W.U16(uint16(FMath::Clamp(Descent, 0.f, 65534.f)));
		W.U16(0); // first_lap_index
		W.U16(1); // num_laps

		// activity (34): one session, ended by hand
		W.Def(4, 34, { { 253, 4, Uint32 }, { 0, 4, Uint32 }, { 1, 2, Uint16 }, { 2, 1, Enum }, { 3, 1, Enum }, { 4, 1, Enum }, { 5, 4, Uint32 } });
		W.Msg(4);
		W.U32(EndUnix);
		W.U32(Elapsed);
		W.U16(1);
		W.U8(0);  // type: manual
		W.U8(26); // event: activity
		W.U8(1);  // event_type: stop
		W.U32(EndUnix);

		// header and trailer
		TArray<uint8> File;
		File.Add(14);
		File.Add(0x10); // protocol 1.0
		File.Add(uint8(2100 & 0xFF)); // profile 21.00
		File.Add(uint8(2100 >> 8));
		const uint32 Size = uint32(W.Data.Num());
		File.Add(uint8(Size & 0xFF));
		File.Add(uint8((Size >> 8) & 0xFF));
		File.Add(uint8((Size >> 16) & 0xFF));
		File.Add(uint8((Size >> 24) & 0xFF));
		for (const char* C = ".FIT"; *C; ++C)
		{
			File.Add(uint8(*C));
		}
		const uint16 HeaderCrc = Crc(File);
		File.Add(uint8(HeaderCrc & 0xFF));
		File.Add(uint8(HeaderCrc >> 8));
		File.Append(W.Data);
		const uint16 FileCrc = Crc(File);
		File.Add(uint8(FileCrc & 0xFF));
		File.Add(uint8(FileCrc >> 8));
		return File;
	}

	// Storage for third-party services (TrainingPeaks, intervals.icu, Strava upload): the FIT file also
	// lands under Saved/Export and can be read from there by the respective app
	inline FString ExportPath(const FString& FitPath)
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Export"), FPaths::GetCleanFilename(FitPath));
	}

	inline bool Write(const TArray<uint8>& Bytes, const FString& FitPath)
	{
		if (Bytes.Num() == 0)
		{
			return false;
		}
		// 98.5: both through a temp file, so a kill mid-write leaves no torn FIT for an upload app to pick up
		if (!WLSaveFile::Write(Bytes, FitPath))
		{
			return false;
		}
		// the export copy is incidental: if it fails, the ride is still saved
		const FString Copy = ExportPath(FitPath);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Copy), true);
		WLSaveFile::Write(Bytes, Copy);
		return true;
	}

	// next to the JSON recording to Saved/Rides/<Map>-<Start>.fit
	inline bool Save(const FWLRide& Ride)
	{
		return Write(FromRide(Ride), FPaths::ChangeExtension(Ride.FilePath(), TEXT("fit")));
	}
}
