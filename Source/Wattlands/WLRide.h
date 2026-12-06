#pragma once

#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "WLHistory.h"
#include "WLSaveFile.h"

// Ride recording (9.1): one sample per second, written to Saved/Rides at the end of the ride.
// The values are stored as the FIT export (9.2) needs them.
struct FWLRideSample
{
	float T = 0.f;       // seconds since the start
	float Power = 0.f;   // W
	float Heart = 0.f;   // bpm, 0 = no sensor
	float Cadence = 0.f; // rpm
	float Speed = 0.f;   // m/s
	float Altitude = 0.f; // m
	float East = 0.f;    // world position in m, mapped to a map in the export
	float North = 0.f;
};

// Process-wide singleton like FWLRace: one ride at a time, one Begin per level
struct FWLRide
{
	static constexpr float IntervalS = 1.f;

	FString Map;
	FString Started; // yyyymmdd-hhmmss
	uint32 UnixStart = 0; // start time in Unix seconds, for the timestamps of the FIT export
	TArray<FWLRideSample> Samples;

	// 54.8: the checkpoint text so far (header + points) and how many points are in it. Game thread only.
	// The cache trusts that Samples grows through Add() and is emptied through Begin() — that is the only way
	// the ride is used (WLBike.cpp). A reset behind Begin's back would need the text rebuilt from scratch.
	mutable FString CachedText;
	mutable FString CachedHeader;
	mutable int32 CachedCount = 0;

	static FWLRide& Get()
	{
		static FWLRide Ride;
		return Ride;
	}

	// new ride: discard old points (world change, PIE restart)
	void Begin(const FString& InMap)
	{
		Map = InMap;
		const FDateTime Now = FDateTime::Now();
		Started = Now.ToString(TEXT("%Y%m%d-%H%M%S"));
		UnixStart = uint32(FDateTime::UtcNow().ToUnixTimestamp()); // Now() is local time, its ticks would be wrong as UTC
		Samples.Reset();
		CachedText.Empty();
		CachedCount = 0;
	}

	void Add(const FWLRideSample& Sample)
	{
		Samples.Add(Sample);
	}

	float Seconds() const { return Samples.Num() ? Samples.Last().T : 0.f; }

	// Distance from speed instead of positions: a route change moves the rider by kilometers
	float DistanceKm() const
	{
		double Meters = 0.0;
		for (int32 i = 1; i < Samples.Num(); ++i)
		{
			Meters += double(Samples[i].Speed + Samples[i - 1].Speed) * 0.5 * FMath::Max(0.f, Samples[i].T - Samples[i - 1].T);
		}
		return float(Meters / 1000.0);
	}

	float AveragePower() const
	{
		float Sum = 0.f;
		for (const FWLRideSample& Sample : Samples)
		{
			Sum += Sample.Power;
		}
		return Samples.Num() ? Sum / Samples.Num() : 0.f;
	}

	// Saved/Rides/<Map>-<Start>.json; one point per line so the file can be read and compared
	FString FilePath() const
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Rides"), Map + TEXT("-") + Started + TEXT(".json"));
	}

	// State for a crash (9.5): the same file with the extension .part, taken over on the next start
	FString PartialPath() const
	{
		return FilePath() + TEXT(".part");
	}

	// 92.4: the recording is written here first and then moved over the target. A kill in between leaves
	// either the old file or none - never a torn one that would make Recover() throw the .part away.
	FString TempPath() const
	{
		return WLSaveFile::TempPath(FilePath());
	}

	// One point as a line, so the file can be read and compared
	static void AppendSample(FString& Out, const FWLRideSample& S, bool bFirst)
	{
		Out += FString::Printf(TEXT("%s\n{\"t\":%.2f,\"w\":%.0f,\"hr\":%.0f,\"cad\":%.0f,\"v\":%.2f,\"alt\":%.1f,\"e\":%.1f,\"n\":%.1f}"),
			bFirst ? TEXT("") : TEXT(","), S.T, S.Power, S.Heart, S.Cadence, S.Speed, S.Altitude, S.East, S.North);
	}

	FString Header() const
	{
		return FString::Printf(TEXT("{\"map\":\"%s\",\"started\":\"%s\",\"unix\":%u,\"samples\":["),
			*Map, *Started, UnixStart);
	}

	FString ToJson() const
	{
		FString Out = Header();
		for (int32 i = 0; i < Samples.Num(); ++i)
		{
			AppendSample(Out, Samples[i], i == 0);
		}
		return Out + TEXT("\n]}\n");
	}

	// Crash state: write the file at most every 15 s (WLBike.cpp), so only the last stretch is lost.
	// 54.8: the text is kept between checkpoints and only the new points are added — a long ride must not
	// rebuild the whole recording every 15 s, that cost grew with the length of the ride. The file itself is
	// still written whole; the rebuild of the text was the expensive part.
	void Checkpoint() const
	{
		if (!Map.IsEmpty() && Samples.Num() > 1)
		{
			const FString Head = Header();
			// fewer points than last time or another ride in the same object: start the text over
			if (CachedCount > Samples.Num() || Head != CachedHeader)
			{
				CachedText = Head;
				CachedHeader = Head;
				CachedCount = 0;
			}
			for (int32 i = CachedCount; i < Samples.Num(); ++i)
			{
				AppendSample(CachedText, Samples[i], i == 0);
			}
			CachedCount = Samples.Num();
			// 98.5: through a temp file, a kill during the checkpoint keeps the previous one
			WLSaveFile::Write(CachedText + TEXT("\n]}\n"), PartialPath());
		}
	}

	bool Save(bool bAppendHistory = true) const
	{
		if (!Map.IsEmpty() && Samples.Num() > 1) // half a second of riding is no recording
		{
			// 92.4: next to the target and then moved over it. SaveStringToFile truncates in place; a kill
			// during the write left a torn .json, and Recover() then deleted the good .part because a file
			// with that name existed - ride, history and FIT were gone.
			if (!WLSaveFile::Write(ToJson(), FilePath()))
			{
				return false;
			}
			if (bAppendHistory) // the test writes the file without leaving a line in the player's Rides menu
			{
				FWLHistoryEntry Entry;
				Entry.Unix = UnixStart;
				Entry.Map = Map;
				Entry.Seconds = Seconds();
				Entry.Km = DistanceKm();
				Entry.AvgPower = AveragePower();
				Entry.Started = Started;
				FWLHistory::Append(Entry); // ride history (9.3), one line per ride
			}
			// and only now the crash state: a kill in between leaves the ride in the list; deleting it first
			// left a complete file the Rides menu never showed
			IFileManager::Get().Delete(*PartialPath(), false, true, true);
			return true;
		}
		return false;
	}

	// Number after a key like "\"t\":": the lines have a fixed structure, splitting into fields is not worth it
	static bool Field(const FString& Text, const TCHAR* Key, float& Out)
	{
		const int32 At = Text.Find(Key, ESearchCase::CaseSensitive);
		if (At == INDEX_NONE)
		{
			return false;
		}
		Out = FCString::Atof(*Text + At + FCString::Strlen(Key));
		return true;
	}

	// Read the recording (including the crash state) back; missing fields stay 0, lines without "t" are
	// skipped. A half-written end discards only the last point.
	static bool FromJson(const FString& Text, FString& OutMap, FString& OutStarted, uint32& OutUnix,
		TArray<FWLRideSample>& OutSamples)
	{
		auto Quoted = [&Text](const TCHAR* Key, FString& Out)
		{
			const int32 At = Text.Find(Key, ESearchCase::CaseSensitive);
			if (At == INDEX_NONE)
			{
				return false;
			}
			const int32 From = At + FCString::Strlen(Key);
			const int32 To = Text.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
			if (To == INDEX_NONE)
			{
				return false;
			}
			Out = Text.Mid(From, To - From);
			return true;
		};
		if (!Quoted(TEXT("\"map\":\""), OutMap) || !Quoted(TEXT("\"started\":\""), OutStarted))
		{
			return false;
		}
		// read as integer: 1.8 billion seconds loses the last digits as float
		const int32 AtUnix = Text.Find(TEXT("\"unix\":"), ESearchCase::CaseSensitive);
		OutUnix = AtUnix == INDEX_NONE ? 0u : uint32(FCString::Strtoui64(*Text + AtUnix + 7, nullptr, 10));
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		OutSamples.Reset();
		for (const FString& Line : Lines)
		{
			FWLRideSample Sample;
			// Points end with "}," (all but the last) or "}"; a point torn off mid-write
			// has no closing brace and is discarded. Header and trailer lines
			// drop out at the missing "t"
			FString Point = Line;
			Point.RemoveFromEnd(TEXT(","));
			if (!Point.EndsWith(TEXT("}")) || !Field(Point, TEXT("\"t\":"), Sample.T))
			{
				continue;
			}
			Field(Line, TEXT("\"w\":"), Sample.Power);
			Field(Line, TEXT("\"hr\":"), Sample.Heart);
			Field(Line, TEXT("\"cad\":"), Sample.Cadence);
			Field(Line, TEXT("\"v\":"), Sample.Speed);
			Field(Line, TEXT("\"alt\":"), Sample.Altitude);
			Field(Line, TEXT("\"e\":"), Sample.East);
			Field(Line, TEXT("\"n\":"), Sample.North);
			OutSamples.Add(Sample);
		}
		return OutSamples.Num() > 0;
	}

	// 92.4: only a target that parses and is at least as complete as the .part may replace it. A torn file
	// (older build) or a shorter one (killed mid-write before the temp+move save) is worth less.
	static bool IsCompleteRecording(const FString& Text, int32 AtLeastSamples = 2)
	{
		FString Map, Started;
		uint32 Unix = 0;
		TArray<FWLRideSample> Samples;
		return FromJson(Text, Map, Started, Unix, Samples) && Samples.Num() >= FMath::Max(AtLeastSamples, 2);
	}

	// Take over the crash state of the last run: read the .part and store it as a normal recording
	// including the history entry; unreadable remnants disappear so they do not accompany every start.
	// Returns the recovered rides so the caller can still catch up on the FIT export (WLBike.cpp).
	// 98.3: Prefix and bAppendHistory let the test recover only its own files without a line in the Rides menu.
	static TArray<FWLRide> Recover(const FString& Prefix = FString(), bool bAppendHistory = true)
	{
		TArray<FWLRide> Recovered;
		const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Rides"));
		// 98.5: temp files of writes that were killed halfway are worthless; the target or the .part is intact
		TArray<FString> Temps;
		IFileManager::Get().FindFiles(Temps, *FPaths::Combine(Dir, Prefix + TEXT("*.tmp")), true, false);
		for (const FString& Name : Temps)
		{
			IFileManager::Get().Delete(*FPaths::Combine(Dir, Name), false, true, true);
		}
		TArray<FString> Parts;
		IFileManager::Get().FindFiles(Parts, *FPaths::Combine(Dir, Prefix + TEXT("*.json.part")), true, false);
		for (const FString& Name : Parts)
		{
			const FString Path = FPaths::Combine(Dir, Name);
			FString Text, Map, Started;
			uint32 Unix = 0;
			TArray<FWLRideSample> Samples;
			if (!FFileHelper::LoadFileToString(Text, *Path) || !FromJson(Text, Map, Started, Unix, Samples)
				|| Samples.Num() < 2)
			{
				IFileManager::Get().Delete(*Path, false, true, true);
				continue;
			}
			FWLRide Ride;
			Ride.Map = Map;
			Ride.Started = Started;
			Ride.UnixStart = Unix;
			Ride.Samples = MoveTemp(Samples); // Samples is empty from here on: compare with Ride.Samples (98.3)
			// Crash between the move and the history line, or between that and deleting the .part: the ride is
			// already there. Only a target that parses and holds at least as many samples may replace the
			// .part (92.4); a missing history line is added once.
			FString Existing, ExistingMap, ExistingStarted;
			uint32 ExistingUnix = 0;
			FWLRide Complete = Ride;
			if (IFileManager::Get().FileExists(*Ride.FilePath()) && FFileHelper::LoadFileToString(Existing, *Ride.FilePath())
				&& IsCompleteRecording(Existing, Ride.Samples.Num())
				&& FromJson(Existing, ExistingMap, ExistingStarted, ExistingUnix, Complete.Samples))
			{
				if (bAppendHistory && !FWLHistory::Has(Ride.Map, Ride.Started))
				{
					FWLHistoryEntry Entry;
					Entry.Unix = Complete.UnixStart;
					Entry.Map = Complete.Map;
					Entry.Seconds = Complete.Seconds();
					Entry.Km = Complete.DistanceKm();
					Entry.AvgPower = Complete.AveragePower();
					Entry.Started = Complete.Started;
					FWLHistory::Append(Entry);
				}
				IFileManager::Get().Delete(*Path, false, true, true);
				// 98.3: the FIT is written after the JSON, so this crash window lost it too; hand the ride back so
				// the caller writes it
				if (!IFileManager::Get().FileExists(*FPaths::ChangeExtension(Ride.FilePath(), TEXT("fit"))))
				{
					Recovered.Add(MoveTemp(Complete));
				}
				continue;
			}
			if (Ride.Save(bAppendHistory)) // deletes the .part in the process
			{
				UE_LOG(LogTemp, Display, TEXT("WL ride recovered after crash: %s, %.1f km"), *Ride.Map, Ride.DistanceKm());
				Recovered.Add(MoveTemp(Ride));
			}
		}
		return Recovered;
	}
};
