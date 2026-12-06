#pragma once

#include "CoreMinimal.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// Ride history (9.3): one line per completed ride in Saved/Rides/history.tsv.
// Written when the recording is saved (WLRide.h), read by the "Rides" menu.
struct FWLHistoryEntry
{
	uint32 Unix = 0;     // start time in Unix seconds (UTC)
	FString Map;
	float Seconds = 0.f;
	float Km = 0.f;
	float AvgPower = 0.f;
	FString Started;     // yyyymmdd-hhmmss in local time, display only
};

struct FWLHistory
{
	struct FTotals
	{
		int32 Rides = 0;
		float Km = 0.f;
		float Seconds = 0.f;
	};

	static FString FilePath()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Rides"), TEXT("history.tsv"));
	}

	static FString Line(const FWLHistoryEntry& E)
	{
		return FString::Printf(TEXT("%u\t%s\t%.0f\t%.3f\t%.0f\t%s\n"), E.Unix, *E.Map, E.Seconds, E.Km, E.AvgPower, *E.Started);
	}

	static bool ParseLine(const FString& Text, FWLHistoryEntry& Out)
	{
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT("\t"), false); // keep empty fields, otherwise the columns shift
		// IsNumeric also considers the empty string a number
		auto IsNumber = [](const FString& S) { return !S.IsEmpty() && FCString::IsNumeric(*S); };
		if ((Parts.Num() != 5 && Parts.Num() != 6) || !IsNumber(Parts[0]) || !IsNumber(Parts[2])
			|| !IsNumber(Parts[3]) || !IsNumber(Parts[4]))
		{
			return false;
		}
		Out.Unix = uint32(FCString::Strtoui64(*Parts[0], nullptr, 10));
		Out.Map = Parts[1];
		Out.Seconds = FCString::Atof(*Parts[2]);
		Out.Km = FCString::Atof(*Parts[3]);
		Out.AvgPower = FCString::Atof(*Parts[4]);
		Out.Started = Parts.IsValidIndex(5) ? Parts[5] : FString();
		return Out.Unix > 0;
	}

	// 92.4: is this ride already in the history? Map and start time name it; Recover uses this to add the
	// line once when a kill came between the ride file and its history write.
	static bool Has(const FString& Map, const FString& Started)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *FilePath()))
		{
			return false;
		}
		for (const FString& Line : Lines)
		{
			FWLHistoryEntry Entry;
			if (ParseLine(Line, Entry) && Entry.Map == Map && Entry.Started == Started)
			{
				return true;
			}
		}
		return false;
	}

	static void Append(const FWLHistoryEntry& E)
	{
		FString Text = Line(E);
		// If a crash left the file without a newline in the middle of an append, add one,
		// otherwise the new line merges with the fragment
		FString Existing;
		if (FFileHelper::LoadFileToString(Existing, *FilePath()) && !Existing.IsEmpty() && !Existing.EndsWith(TEXT("\n")))
		{
			Text = TEXT("\n") + Text;
		}
		FFileHelper::SaveStringToFile(Text, *FilePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
	}

	// FIT file of the ride (9.2/9.4); old lines without a start text have none
	static FString RidePath(const FWLHistoryEntry& E)
	{
		return E.Started.IsEmpty() ? FString()
			: FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Rides"), E.Map + TEXT("-") + E.Started + TEXT(".fit"));
	}

	static TArray<FWLHistoryEntry> Load()
	{
		TArray<FString> Lines;
		FFileHelper::LoadFileToStringArray(Lines, *FilePath());
		TArray<FWLHistoryEntry> Out;
		for (const FString& Text : Lines)
		{
			FWLHistoryEntry Entry;
			if (ParseLine(Text, Entry))
			{
				Out.Add(Entry);
			}
		}
		return Out;
	}

	// Total of the last Days days (Days <= 0: all). Rolling window instead of a calendar week,
	// so no month- or week-boundary special case is needed.
	static FTotals Sum(const TArray<FWLHistoryEntry>& Entries, int32 Days, uint32 NowUnix)
	{
		FTotals Totals;
		const uint32 Span = Days > 0 ? uint32(Days) * 86400u : MAX_uint32;
		for (const FWLHistoryEntry& E : Entries)
		{
			if (E.Unix <= NowUnix && NowUnix - E.Unix <= Span)
			{
				++Totals.Rides;
				Totals.Km += E.Km;
				Totals.Seconds += E.Seconds;
			}
		}
		return Totals;
	}
};
