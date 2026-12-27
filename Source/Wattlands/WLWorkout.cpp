#include "WLWorkout.h"
#include "WLProfile.h"
#include "XmlFile.h"
#include "Algo/AnyOf.h"
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include <charconv>

namespace
{
	// Limits against absurd files: no segment longer than 24 h, at most 1000 repetitions
	constexpr float MaxSeconds = 86400.f;
	constexpr float MaxPower = 10.f;   // 1000 % FTP
	constexpr float MaxCadence = 250.f;
	constexpr float MaxHeart = 250.f; // bpm, the highest the sensors report (WLBleParse::MaxHeartRate)
	constexpr float MaxHeartPct = 110.f; // 115.1: % of the maximum heart rate in HeartLowPct/HeartHighPct
	constexpr float MaxRepeat = 1000.f;
	// Real .zwo files are a few KB. ponytail: 256 KB also limit the depth for the recursive FXmlFile::HookUpNextPtrs
	// to a few 10 k levels (1-2 MB stack, uncritical on the game thread). For threads with a small stack, add
	// a real depth check first.
	constexpr int32 MaxChars = 256 * 1024;

	// .zwo elements: the first six in the order of EWLSegment (export), then aliases for the import
	struct FElement { const TCHAR* Tag; EWLSegment Type; };
	const FElement Elements[] = {
		{ TEXT("SteadyState"), EWLSegment::Steady }, { TEXT("Warmup"), EWLSegment::Warmup }, { TEXT("Ramp"), EWLSegment::Ramp },
		{ TEXT("Cooldown"), EWLSegment::Cooldown }, { TEXT("IntervalsT"), EWLSegment::Intervals }, { TEXT("FreeRide"), EWLSegment::FreeRide },
		{ TEXT("SolidState"), EWLSegment::Steady }, { TEXT("MaxEffort"), EWLSegment::FreeRide }, // MaxEffort: full gas without an ERG target
	};

	// Numeric attribute in [Min, Max]. If missing and optional, Out stays unchanged.
	bool ReadNumber(const FXmlNode& Node, const TCHAR* Name, float Min, float Max, bool bRequired, float& Out, FString& Error)
	{
		const FString Text = Node.GetAttribute(Name).TrimStartAndEnd();
		if (Text.IsEmpty() && !bRequired)
		{
			return true;
		}
		// IsNumeric allows only sign, digits and a dot, even without a digit ("." or "-");
		// huge digit strings become inf and hit Max
		const bool bNumber = Text.IsNumeric() && Algo::AnyOf(Text, [](TCHAR C) { return FChar::IsDigit(C); });
		const float Value = bNumber ? FCString::Atof(*Text) : -1.f;
		if (Text.IsEmpty() || !(Value >= Min && Value <= Max))
		{
			Error = FString::Printf(TEXT("<%s> %s=\"%s\": erwartet Zahl von %g bis %g"), *Node.GetTag(), Name, *Text, Min, Max);
			return false;
		}
		Out = Value;
		return true;
	}

	// Power from Name; if that is missing, the mean of Low/High (many real files, e.g. PowerOnLow/PowerOnHigh for IntervalsT)
	bool ReadPower(const FXmlNode& Node, const TCHAR* Name, const TCHAR* Low, const TCHAR* High, float& Out, FString& Error)
	{
		if (!Node.GetAttribute(Name).IsEmpty() || Node.GetAttribute(Low).IsEmpty())
		{
			return ReadNumber(Node, Name, 0.f, MaxPower, true, Out, Error);
		}
		float LowValue = 0.f;
		float HighValue = -1.f;
		if (!ReadNumber(Node, Low, 0.f, MaxPower, true, LowValue, Error) || !ReadNumber(Node, High, 0.f, MaxPower, false, HighValue, Error))
		{
			return false;
		}
		Out = HighValue < 0.f ? LowValue : (LowValue + HighValue) / 2.f;
		return true;
	}

	// ponytail: FXmlFile collapses whitespace in text content into a single space, line breaks in the description
	// are lost. Good enough for name and description in the HUD; otherwise a custom text reader for <description>.
	FString Unescape(FString Text)
	{
		// FXmlFile decodes only attributes, not the text content
		Text.ReplaceInline(TEXT("&lt;"), TEXT("<"));
		Text.ReplaceInline(TEXT("&gt;"), TEXT(">"));
		Text.ReplaceInline(TEXT("&quot;"), TEXT("\""));
		Text.ReplaceInline(TEXT("&apos;"), TEXT("'"));
		Text.ReplaceInline(TEXT("&amp;"), TEXT("&"));
		return Text;
	}

	FString Escape(FString Text)
	{
		Text.ReplaceInline(TEXT("&"), TEXT("&amp;"));
		Text.ReplaceInline(TEXT("<"), TEXT("&lt;"));
		Text.ReplaceInline(TEXT(">"), TEXT("&gt;"));
		Text.ReplaceInline(TEXT("\""), TEXT("&quot;"));
		return Text;
	}

	// Shortest notation without exponent that reads back as exactly the same float (the import knows no exponent)
	FString Number(float Value)
	{
		ANSICHAR Buffer[128];
		const std::to_chars_result Result = std::to_chars(Buffer, Buffer + UE_ARRAY_COUNT(Buffer), Value, std::chars_format::fixed);
		return Result.ec == std::errc() ? FString(int32(Result.ptr - Buffer), Buffer) : FString(TEXT("0"));
	}
}

float FWLWorkout::Duration() const
{
	float Total = 0.f;
	for (const FWLSegment& S : Segments)
	{
		Total += S.Length();
	}
	return Total;
}

float FWLWorkout::SegmentStart(int32 Index) const
{
	float Total = 0.f;
	for (int32 i = 0; i < Index && i < Segments.Num(); ++i)
	{
		Total += Segments[i].Length();
	}
	return Total;
}

FWLWorkoutTarget FWLWorkout::TargetAt(float Seconds, float Ftp) const
{
	FWLWorkoutTarget Out;
	float Local = FMath::Max(Seconds, 0.f);
	for (int32 i = 0; i < Segments.Num(); ++i)
	{
		const FWLSegment& S = Segments[i];
		const float Length = S.Length();
		if (Local >= Length)
		{
			Local -= Length;
			continue;
		}
		Out.Segment = i;
		Out.NextSegment = i + 1 < Segments.Num() ? i + 1 : INDEX_NONE;
		Out.Remaining = Length - Local;
		Out.Cadence = S.Cadence;
		Out.HeartLow = S.HeartLow;
		Out.HeartHigh = S.HeartHigh;
		float Power = S.Power;
		switch (S.Type)
		{
		case EWLSegment::Warmup:
		case EWLSegment::Ramp:
		case EWLSegment::Cooldown:
			Power = FMath::Lerp(S.Power, S.PowerEnd, Local / Length);
			break;
		case EWLSegment::Intervals:
		{
			const float Period = S.Duration + S.OffDuration;
			Out.Repeat = FMath::Min(FMath::FloorToInt32(Local / Period), S.Repeat - 1);
			const float InPeriod = Local - Out.Repeat * Period;
			Out.bOn = InPeriod < S.Duration;
			Out.Remaining = (Out.bOn ? S.Duration : Period) - InPeriod;
			if (!Out.bOn)
			{
				Power = S.PowerEnd;
				Out.Cadence = S.CadenceOff;
			}
			break;
		}
		case EWLSegment::FreeRide:
			Power = 0.f;
			break;
		default:
			break;
		}
		Out.Watts = Power * Ftp;
		return Out;
	}
	Out.bFinished = true;
	return Out;
}

bool FWLWorkout::FromZwo(const FString& Xml, FWLWorkout& Out, FString& OutError, float MaxBpm)
{
	if (Xml.Len() > MaxChars)
	{
		OutError = FString::Printf(TEXT("Datei zu groß (über %d KB)"), MaxChars / 1024);
		return false;
	}
	const FXmlFile File(Xml, EConstructMethod::ConstructFromBuffer);
	const FXmlNode* Root = File.GetRootNode();
	// FString comparisons are case-insensitive, also GetAttribute and FindChildNode
	if (!Root || Root->GetTag() != TEXT("workout_file"))
	{
		OutError = Root ? TEXT("kein <workout_file>") : File.GetLastError();
		return false;
	}
	const FXmlNode* Steps = Root->FindChildNode(TEXT("workout"));
	if (!Steps)
	{
		OutError = TEXT("kein <workout>");
		return false;
	}

	FWLWorkout Result;
	if (const FXmlNode* Node = Root->FindChildNode(TEXT("name")))
	{
		Result.Name = Unescape(Node->GetContent());
	}
	if (const FXmlNode* Node = Root->FindChildNode(TEXT("description")))
	{
		Result.Description = Unescape(Node->GetContent());
	}
	// 19.2: the first tag with a name is the category; attributes arrive decoded, only text is escaped
		if (const FXmlNode* Tags = Root->FindChildNode(TEXT("tags")))
		{
			for (const FXmlNode* Tag : Tags->GetChildrenNodes())
			{
				if (Tag->GetTag() != TEXT("tag"))
				{
					continue;
				}
				Result.Category = Tag->GetAttribute(TEXT("name")).TrimStartAndEnd();
				if (!Result.Category.IsEmpty())
				{
					break;
				}
			}
		}

	for (const FXmlNode* Node : Steps->GetChildrenNodes())
	{
		const FElement* Element = Algo::FindByPredicate(Elements, [Node](const FElement& E) { return Node->GetTag() == E.Tag; });
		if (!Element)
		{
			continue; // timeless (textevent etc.) or unknown: skip
		}
		FWLSegment S;
		S.Type = Element->Type;
		bool bOk = ReadNumber(*Node, TEXT("Cadence"), 0.f, MaxCadence, false, S.Cadence, OutError)
			// A heart band in bpm (own files may carry it); Power then is only the ERG estimate
			&& ReadNumber(*Node, TEXT("HeartLow"), 0.f, MaxHeart, false, S.HeartLow, OutError)
			&& ReadNumber(*Node, TEXT("HeartHigh"), 0.f, MaxHeart, false, S.HeartHigh, OutError);
		// 115.1: the catalog's heart-rate sessions give the band as % of the maximum heart rate instead
		float HeartLowPct = 0.f;
		float HeartHighPct = 0.f;
		bOk = bOk
			&& ReadNumber(*Node, TEXT("HeartLowPct"), 0.f, MaxHeartPct, false, HeartLowPct, OutError)
			&& ReadNumber(*Node, TEXT("HeartHighPct"), 0.f, MaxHeartPct, false, HeartHighPct, OutError);
		switch (S.Type)
		{
		case EWLSegment::Steady:
			bOk = bOk && ReadNumber(*Node, TEXT("Duration"), 1.f, MaxSeconds, true, S.Duration, OutError)
				&& ReadPower(*Node, TEXT("Power"), TEXT("PowerLow"), TEXT("PowerHigh"), S.Power, OutError);
			break;
		case EWLSegment::Intervals:
		{
			float Repeat = 1.f;
			bOk = bOk && ReadNumber(*Node, TEXT("Repeat"), 1.f, MaxRepeat, true, Repeat, OutError)
				&& ReadNumber(*Node, TEXT("OnDuration"), 1.f, MaxSeconds, true, S.Duration, OutError)
				&& ReadNumber(*Node, TEXT("OffDuration"), 1.f, MaxSeconds, true, S.OffDuration, OutError)
				&& ReadPower(*Node, TEXT("OnPower"), TEXT("PowerOnLow"), TEXT("PowerOnHigh"), S.Power, OutError)
				&& ReadPower(*Node, TEXT("OffPower"), TEXT("PowerOffLow"), TEXT("PowerOffHigh"), S.PowerEnd, OutError)
				&& ReadNumber(*Node, TEXT("CadenceResting"), 0.f, MaxCadence, false, S.CadenceOff, OutError);
			S.Repeat = int32(Repeat);
			if (bOk && (float(S.Repeat) != Repeat || S.Length() > MaxSeconds))
			{
				OutError = TEXT("<IntervalsT>: Repeat nicht ganzzahlig oder länger als 24 h");
				bOk = false;
			}
			break;
		}
		case EWLSegment::FreeRide:
			bOk = bOk && ReadNumber(*Node, TEXT("Duration"), 1.f, MaxSeconds, true, S.Duration, OutError);
			break;
		default: // ramps
			bOk = bOk && ReadNumber(*Node, TEXT("Duration"), 1.f, MaxSeconds, true, S.Duration, OutError)
				&& ReadNumber(*Node, TEXT("PowerLow"), 0.f, MaxPower, true, S.Power, OutError)
				&& ReadNumber(*Node, TEXT("PowerHigh"), 0.f, MaxPower, true, S.PowerEnd, OutError);
			break;
		}
		// Percent of the maximum heart rate becomes bpm with the profile's value; one side alone is a band of
		// zero width, as with the bpm attributes
		if (bOk && (HeartLowPct > 0.f || HeartHighPct > 0.f))
		{
			if (S.HeartLow > 0.f || S.HeartHigh > 0.f)
			{
				OutError = TEXT("Pulsband nicht in Prozent und bpm zugleich");
				bOk = false;
			}
			else if (MaxBpm <= 0.f)
			{
				OutError = TEXT("Pulsband in Prozent braucht die maximale Herzfrequenz");
				bOk = false;
			}
			else
			{
				S.HeartLow = (HeartLowPct > 0.f ? HeartLowPct : HeartHighPct) * MaxBpm / 100.f;
				S.HeartHigh = (HeartHighPct > 0.f ? HeartHighPct : HeartLowPct) * MaxBpm / 100.f;
				if (S.HeartHigh > MaxHeart)
				{
					OutError = TEXT("Pulsband über der höchsten messbaren Herzfrequenz");
					bOk = false;
				}
			}
		}
		// One side alone is a band of zero width, as in a .fit target
		if (S.HeartLow > 0.f || S.HeartHigh > 0.f)
		{
			S.HeartLow = S.HeartLow > 0.f ? S.HeartLow : S.HeartHigh;
			S.HeartHigh = S.HeartHigh > 0.f ? S.HeartHigh : S.HeartLow;
			if (bOk && S.HeartHigh < S.HeartLow)
			{
				OutError = TEXT("Pulsband: obere Grenze liegt unter der unteren");
				bOk = false;
			}
		}
		if (!bOk)
		{
			OutError = FString::Printf(TEXT("Abschnitt %d: %s"), Result.Segments.Num() + 1, *OutError);
			return false;
		}
		Result.Segments.Add(S);
	}
	if (Result.Segments.IsEmpty())
	{
		OutError = TEXT("Workout ohne Abschnitte");
		return false;
	}
	Out = MoveTemp(Result);
	return true;
}

bool FWLWorkout::FromFit(const TArray<uint8>& Data, float Ftp, float MaxBpm, FWLWorkout& Out, FString& OutError)
{
	// FIT: header (12 or 14 bytes, size in byte 0, data length in bytes 4..7), then records. A definition
	// record tells the field layout of a local message type, data records use it. ponytail: no CRC check, the
	// reader only stays inside the buffer; a broken file fails on its steps or loads garbage targets.
	if (Data.Num() < 12 || Data[0] < 12 || Data[8] != '.' || Data[9] != 'F' || Data[10] != 'I' || Data[11] != 'T')
	{
		OutError = TEXT("keine FIT-Datei");
		return false;
	}
	const int64 DataSize = int64(Data[4]) | int64(Data[5]) << 8 | int64(Data[6]) << 16 | int64(Data[7]) << 24;
	const int32 End = int32(FMath::Min<int64>(Data.Num(), Data[0] + DataSize));
	struct FField { uint8 Num, Size, Base; };
	struct FDefinition { bool bBig = false; uint16 Global = 0xFFFF; TArray<FField> Fields; int32 DevBytes = 0; };
	FDefinition Defs[16];
	using FValues = TMap<uint8, uint32>; // field number -> value of the number fields
	TArray<FValues> Steps;
	FString Name;

	int32 At = Data[0];
	while (At < End)
	{
		const uint8 Header = Data[At++];
		// bit 7: compressed timestamp header, a data record of local type 0..3; bit 6: definition
		if (!(Header & 0x80) && (Header & 0x40))
		{
			if (At + 5 > End)
			{
				break;
			}
			FDefinition& D = Defs[Header & 0x0F];
			D = FDefinition();
			D.bBig = Data[At + 1] == 1;
			D.Global = D.bBig ? uint16(Data[At + 2] << 8 | Data[At + 3]) : uint16(Data[At + 2] | Data[At + 3] << 8);
			const int32 Count = Data[At + 4];
			At += 5;
			if (At + Count * 3 > End)
			{
				break;
			}
			for (int32 i = 0; i < Count; ++i, At += 3)
			{
				D.Fields.Add({ Data[At], Data[At + 1], Data[At + 2] });
			}
			if (Header & 0x20) // developer fields: only skipped
			{
				if (At >= End)
				{
					break;
				}
				const int32 DevCount = Data[At++];
				for (int32 i = 0; i < DevCount && At + 3 <= End; ++i, At += 3)
				{
					D.DevBytes += Data[At + 1];
				}
			}
			continue;
		}
		const FDefinition& D = Defs[Header & 0x80 ? (Header >> 5) & 0x03 : Header & 0x0F];
		FValues Values;
		for (const FField& F : D.Fields)
		{
			if (At + F.Size > End)
			{
				At = End;
				break;
			}
			if ((F.Base & 0x1F) == 7) // string: only the workout name (26/8) is read, right here inside the buffer
			{
				if (D.Global == 26 && F.Num == 8)
				{
					int32 Len = 0;
					while (Len < F.Size && Data[At + Len] != 0)
					{
						++Len;
					}
					const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Data.GetData() + At), Len);
					Name = FString(Converted.Length(), Converted.Get());
				}
			}
			else if (F.Size >= 1 && F.Size <= 4)
			{
				uint32 Value = 0;
				for (int32 i = 0; i < F.Size; ++i)
				{
					Value |= uint32(Data[At + (D.bBig ? F.Size - 1 - i : i)]) << (8 * i);
				}
				const uint32 Invalid = F.Size == 4 ? 0xFFFFFFFFu : (1u << (8 * F.Size)) - 1;
				if (Value != Invalid) // all bits set is "no value" for the unsigned types used here
				{
					Values.Add(F.Num, Value);
				}
			}
			At += F.Size;
		}
		At += D.DevBytes;
		if (D.Global == 27) // workout_step
		{
			if (Steps.Num() >= int32(MaxRepeat))
			{
				OutError = TEXT("mehr als 1000 Schritte");
				return false;
			}
			Steps.Add(MoveTemp(Values));
		}
	}

	// Steps to segments. A repeat step (duration type 6) repeats the steps from its duration value up to itself.
	FWLWorkout Result;
	Result.Name = Name;
	TArray<int32> FirstSegment; // per step: index of its first segment
	const auto Get = [](const FValues& V, uint8 Num, uint32 Default = 0) { const uint32* Value = V.Find(Num); return Value ? *Value : Default; };
	// FIT zones 1..7 (power) and 1..5 (heart rate) as FTP fraction and heart rate fraction (band middle)
	static const float PowerZone[] = { 0.5f, 0.65f, 0.83f, 0.98f, 1.13f, 1.35f, 1.6f };
	for (int32 i = 0; i < Steps.Num(); ++i)
	{
		const FValues& V = Steps[i];
		// repeat steps point at message_index; Garmin and TrainingPeaks write it as the position, others are refused
		if (Get(V, 254, i) != uint32(i))
		{
			OutError = FString::Printf(TEXT("Schritt %d: message_index nicht fortlaufend"), i + 1);
			return false;
		}
		FirstSegment.Add(Result.Segments.Num());
		const uint32 DurationType = Get(V, 1);
		if (DurationType == 6)
		{
			const int32 From = int32(Get(V, 2, MAX_uint32));
			const int32 Repeat = int32(FMath::Min(Get(V, 4, 1), uint32(MaxRepeat)));
			if (From < 0 || From >= i)
			{
				OutError = FString::Printf(TEXT("Schritt %d: Wiederholung ohne gültigen Startschritt"), i + 1);
				return false;
			}
			const int32 First = FirstSegment[From];
			const int32 Count = Result.Segments.Num() - First;
			if (Result.Segments.Num() + Count * int64(Repeat - 1) > MaxRepeat * 10) // total, not per repeat step
			{
				OutError = FString::Printf(TEXT("Schritt %d: zu viele Abschnitte"), i + 1);
				return false;
			}
			const TArray<FWLSegment> Block(Result.Segments.GetData() + First, Count); // a copy: Append may reallocate
			for (int32 r = 1; r < Repeat; ++r)
			{
				Result.Segments.Append(Block);
			}
			continue;
		}
		if (DurationType == 5) // open: until the lap key, which the game does not have
		{
			continue;
		}
		const float Seconds = Get(V, 2) / 1000.f;
		if (DurationType != 0 || Seconds < 1.f || Seconds > MaxSeconds)
		{
			OutError = FString::Printf(TEXT("Schritt %d: nur Schritte mit Zeitdauer bis 24 h werden unterstützt"), i + 1);
			return false;
		}
		FWLSegment S;
		S.Duration = Seconds;
		const uint32 Intensity = Get(V, 7);
		S.Type = Intensity == 2 ? EWLSegment::Warmup : Intensity == 3 ? EWLSegment::Cooldown : EWLSegment::Steady;
		const auto Middle = [&](uint8 Low, uint8 High) { return (Get(V, Low) + Get(V, High, Get(V, Low))) / 2.f; };
		const uint32 Zone = Get(V, 4);
		switch (Get(V, 3, 2))
		{
		case 4: // power: 0..1000 = % FTP, above = W + 1000
		{
			const float Value = Zone ? 0.f : Middle(5, 6);
			S.Power = Zone ? PowerZone[FMath::Clamp(int32(Zone), 1, 7) - 1] : Value > 1000.f ? (Value - 1000.f) / FMath::Max(Ftp, 1.f) : Value / 100.f;
			break;
		}
		case 1: // heart rate: 0..100 = % of the maximum, above = bpm + 100; a zone is a 10 % band from 50 %
		{
			float Low = Get(V, 5), High = Get(V, 6, Get(V, 5));
			if (Zone)
			{
				Low = (40.f + 10.f * FMath::Clamp(int32(Zone), 1, 5)) * MaxBpm / 100.f;
				High = Low + MaxBpm / 10.f;
			}
			else
			{
				Low = Low > 100.f ? Low - 100.f : Low * MaxBpm / 100.f;
				High = High > 100.f ? High - 100.f : High * MaxBpm / 100.f;
			}
			if (!(Low > 0.f) || High < Low)
			{
				OutError = FString::Printf(TEXT("Schritt %d: ungültiges Pulsziel"), i + 1);
				return false;
			}
			S.HeartLow = Low;
			S.HeartHigh = High;
			S.Power = WLWorkout::HeartToFtp((Low + High) / 2.f / FMath::Max(MaxBpm, 1.f));
			break;
		}
		case 3: // cadence only
			S.Cadence = Middle(5, 6);
			S.Type = EWLSegment::FreeRide;
			break;
		default: // open, speed and the rest: no target
			S.Type = EWLSegment::FreeRide;
			break;
		}
		if (Get(V, 19) == 3) // secondary target cadence (rpm)
		{
			S.Cadence = Middle(21, 22);
		}
		S.Power = FMath::Clamp(S.Power, 0.f, MaxPower);
		S.PowerEnd = S.Power;
		S.Cadence = FMath::Clamp(S.Cadence, 0.f, MaxCadence);
		Result.Segments.Add(S);
	}
	if (Result.Segments.IsEmpty())
	{
		OutError = TEXT("Workout ohne Abschnitte");
		return false;
	}
	Out = MoveTemp(Result);
	return true;
}

FString FWLWorkout::ResolvePath(const FString& Path)
{
	return FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Path) ? FPaths::ProjectDir() / TEXT("Workouts") / Path : Path);
}

bool FWLWorkout::Load(const FString& Path, FWLWorkout& Out, FString& OutError)
{
	const UWLProfile& Profile = UWLProfile::Get();
	if (Path.EndsWith(TEXT(".fit")))
	{
		TArray<uint8> Data;
		if (IFileManager::Get().FileSize(*ResolvePath(Path)) > MaxChars || !FFileHelper::LoadFileToArray(Data, *ResolvePath(Path)))
		{
			OutError = TEXT("Datei nicht lesbar");
			return false;
		}
		if (!FromFit(Data, Profile.FtpW, Profile.MaxHeartRate, Out, OutError))
		{
			return false;
		}
		if (Out.Name.IsEmpty())
		{
			Out.Name = FPaths::GetBaseFilename(Path);
		}
		return true;
	}
	FString Xml;
	if (!FFileHelper::LoadFileToString(Xml, *ResolvePath(Path)))
	{
		OutError = TEXT("Datei nicht lesbar");
		return false;
	}
	return FromZwo(Xml, Out, OutError, Profile.MaxHeartRate);
}

TArray<FString> FWLWorkout::Files()
{
	TArray<FString> Names;
	IFileManager::Get().FindFiles(Names, *ResolvePath(TEXT("*.zwo")), true, false);
	IFileManager::Get().FindFiles(Names, *ResolvePath(TEXT("*.fit")), true, false); // 88.1; FindFiles appends
	Names.Sort();
	// 57.1: downloaded workouts live in Saved/Workouts, absolute so ResolvePath keeps them
	const FString Downloads = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Workouts"));
	TArray<FString> Downloaded;
	IFileManager::Get().FindFiles(Downloaded, *(Downloads / TEXT("*.zwo")), true, false);
	IFileManager::Get().FindFiles(Downloaded, *(Downloads / TEXT("*.fit")), true, false);
	Downloaded.Sort();
	for (const FString& Name : Downloaded)
	{
		Names.Add(Downloads / Name);
	}
	return Names;
}

TArray<FString> FWLWorkout::CatalogFiles()
{
	// catalog.txt is written by make_workouts.py and lists the generated workouts; own .zwo files a
	// player drops in are not part of it (they need not have warmup, description or tags)
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *ResolvePath(TEXT("catalog.txt"))))
	{
		return {};
	}
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines);
	Lines.RemoveAll([](const FString& Line) { return !Line.EndsWith(TEXT(".zwo")); });
	return Lines;
}

FString FWLWorkout::ToZwo() const
{
	FString Xml = FString::Printf(TEXT("<workout_file>\n    <name>%s</name>\n    <description>%s</description>\n")
		TEXT("    <sportType>bike</sportType>\n"), *Escape(Name), *Escape(Description));
	if (!Category.IsEmpty())
	{
		Xml += FString::Printf(TEXT("    <tags>\n        <tag name=\"%s\" />\n    </tags>\n"), *Escape(Category));
	}
	Xml += TEXT("    <workout>\n");
	for (const FWLSegment& S : Segments)
	{
		const TCHAR* Tag = Elements[int32(S.Type)].Tag;
		switch (S.Type)
		{
		case EWLSegment::Steady:
			Xml += FString::Printf(TEXT("        <%s Duration=\"%s\" Power=\"%s\""), Tag, *Number(S.Duration), *Number(S.Power));
			break;
		case EWLSegment::Intervals:
			Xml += FString::Printf(TEXT("        <%s Repeat=\"%d\" OnDuration=\"%s\" OffDuration=\"%s\" OnPower=\"%s\" OffPower=\"%s\""),
				Tag, S.Repeat, *Number(S.Duration), *Number(S.OffDuration), *Number(S.Power), *Number(S.PowerEnd));
			if (S.CadenceOff > 0.f)
			{
				Xml += FString::Printf(TEXT(" CadenceResting=\"%s\""), *Number(S.CadenceOff));
			}
			break;
		case EWLSegment::FreeRide:
			Xml += FString::Printf(TEXT("        <%s Duration=\"%s\""), Tag, *Number(S.Duration));
			break;
		default:
			Xml += FString::Printf(TEXT("        <%s Duration=\"%s\" PowerLow=\"%s\" PowerHigh=\"%s\""),
				Tag, *Number(S.Duration), *Number(S.Power), *Number(S.PowerEnd));
			break;
		}
		if (S.HeartHigh > 0.f)
		{
			Xml += FString::Printf(TEXT(" HeartLow=\"%s\" HeartHigh=\"%s\""), *Number(S.HeartLow), *Number(S.HeartHigh));
		}
		if (S.Cadence > 0.f)
		{
			Xml += FString::Printf(TEXT(" Cadence=\"%s\""), *Number(S.Cadence));
		}
		Xml += TEXT("/>\n");
	}
	return Xml + TEXT("    </workout>\n</workout_file>\n");
}

namespace WLWorkout
{
	int32 Zone(float FtpFraction)
	{
		static const float Lower[] = { 0.6f, 0.76f, 0.9f, 1.05f, 1.19f }; // lower bounds of zone 2 to 6
		return FtpFraction > 0.f ? 1 + int32(Algo::CountIf(Lower, [FtpFraction](float L) { return FtpFraction >= L; })) : 0;
	}

	bool Matches(const FString& Query, const FString& Text)
	{
		TArray<FString> Words;
		Query.ParseIntoArrayWS(Words);
		for (const FString& Word : Words)
		{
			if (!Text.Contains(Word, ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
		return true; // an empty query matches everything
	}

	const TArray<FString>& CategoryOrder()
	{
		// Same order as the catalog in Scripts/make_workouts.py
		static const TArray<FString> Order = { TEXT("FTP Build"), TEXT("Sweet Spot"), TEXT("Threshold"), TEXT("VO2max"),
			TEXT("Sprint"), TEXT("Endurance"), TEXT("Recovery"), TEXT("Climbs"), TEXT("Race Prep"), TEXT("Heart Rate") };
		return Order;
	}

	TArray<TPair<FString, TArray<int32>>> GroupCategories(const TArray<FString>& Categories)
	{
		TArray<TPair<FString, TArray<int32>>> Groups;
		for (const FString& Name : CategoryOrder())
		{
			Groups.Emplace(Name, TArray<int32>());
		}
		TPair<FString, TArray<int32>> Untagged{ FString(), TArray<int32>() }; // no tag or empty tag: one group at the end
		for (int32 i = 0; i < Categories.Num(); ++i)
		{
			const FString& Category = Categories[i];
			if (Category.IsEmpty())
			{
				Untagged.Value.Add(i);
				continue;
			}
			// Unknown categories keep their name and appear in the order of their first file
			TPair<FString, TArray<int32>>* Group = Groups.FindByPredicate(
				[&Category](const TPair<FString, TArray<int32>>& G) { return G.Key.Equals(Category, ESearchCase::IgnoreCase); });
			if (!Group)
			{
				Groups.Emplace(Category, TArray<int32>());
				Group = &Groups.Last();
			}
			Group->Value.Add(i);
		}
		Groups.RemoveAll([](const TPair<FString, TArray<int32>>& G) { return G.Value.IsEmpty(); });
		if (!Untagged.Value.IsEmpty())
		{
			Groups.Add(MoveTemp(Untagged));
		}
		return Groups;
	}

	FString SearchText(const FString& Name, const FString& Category, const FString& Value, const FString& Description, const FString& Blocks)
	{
		return FString::Printf(TEXT("%s %s %s %s %s"), *Name, *Category, *Value, *Description, *Blocks);
	}

	float HeartErg(float Adjust, float Bpm, float Low, float High, float InStep, float Dt, float Limit)
	{
		// ponytail: plain integral controller, 0.05 W/s per bpm off the middle, at most 0.5 W/s. The pulse lags
		// 1-2 min behind the watts, so the first HeartSettle seconds of a step only hold (no windup while the
		// pulse is still rising); short pulse steps therefore never correct. A PI controller if it overshoots
		if (Bpm > 0.f && InStep >= HeartSettle && (Bpm < Low || Bpm > High))
		{
			Adjust += FMath::Clamp(((Low + High) / 2.f - Bpm) * 0.05f, -0.5f, 0.5f) * Dt;
		}
		return FMath::Clamp(Adjust, -Limit, Limit);
	}

	float HeartToFtp(float HeartFraction)
	{
		// ponytail: linear through the usual zone limits (60 % HRmax ~ 55 % FTP, 90 % ~ 100 %); only the start,
		// HeartErg corrects the rest
		return FMath::Clamp(0.55f + (HeartFraction - 0.6f) * 1.5f, 0.3f, 1.2f);
	}

	float ErgRamp(FErgRamp& S, float Desired, float Cadence, float Watts, float Dt, bool bPaused)
	{
		// 106.25: hysteresis between standstill (cadence and power near zero) and pedalling, so a shifting
		// gap or a sensor dropout does not trigger the guard
		const bool bStill = bPaused || (Cadence < 5.f && Watts < 5.f);
		const bool bPedaling = !bPaused && (Cadence >= 20.f || Watts >= 20.f);
		if (!S.bStopped)
		{
			S.StillTime = bStill ? S.StillTime + Dt : 0.f;
			if (S.StillTime >= ErgStillDelay)
			{
				S.bStopped = true;
				S.bEverStopped = true;
				S.Applied = FMath::Min(S.Applied, ErgSpinUp); // at once: a quick restart must not meet the old watts
				S.StillTime = 0.f;
				S.PedalTime = 0.f;
				S.SinceResume = 0.f;
			}
		}
		else
		{
			S.PedalTime = bPedaling ? S.PedalTime + Dt : 0.f;
			if (S.PedalTime >= ErgPedalDelay)
			{
				S.bStopped = false;
				S.PedalTime = 0.f;
				S.StillTime = 0.f;
				S.SinceResume = 0.f;
			}
		}
		if (S.bEverStopped && !S.bStopped)
		{
			S.SinceResume += Dt;
		}
		const float Goal = FMath::Max(S.bStopped ? ErgSpinUp : Desired, 0.f);
		const float Step = (Goal >= S.Applied ? ErgRampUp : ErgRampDown) * FMath::Max(Dt, 0.f);
		S.Applied = FMath::Clamp(Goal, S.Applied - Step, S.Applied + Step);
		return S.Applied;
	}

	int32 HeartZone(float Bpm, float MaxBpm)
	{
		static const float Lower[] = { 0.6f, 0.7f, 0.8f, 0.9f }; // lower bounds of heart rate zone 2 to 5
		// 0 is the power source's sentinel for "no heart rate", a real reading counts from 1.
		return Bpm > 0.f ? 1 + int32(Algo::CountIf(Lower, [Pct = Bpm / FMath::Max(MaxBpm, 1.f)](float L) { return Pct >= L; })) : 0;
	}

	int32 Deviation(float Watts, float Target)
	{
		const float Off = Target > 0.f ? FMath::Abs(Watts / Target - 1.f) : 0.f;
		return Off <= 0.05f ? 0 : Off <= 0.15f ? 1 : 2;
	}

	int32 Beep(const FWLWorkoutTarget& Before, const FWLWorkoutTarget& Now)
	{
		if (Now.Segment != Before.Segment || Now.Repeat != Before.Repeat || Now.bOn != Before.bOn)
		{
			return 2;
		}
		// Smallest whole second that was crossed since the last frame (Remaining is always > 0 within a segment)
		const int32 Second = FMath::CeilToInt32(Now.Remaining);
		return Second <= 3 && Second < Before.Remaining ? 1 : 0;
	}

	int32 CountdownSeconds(const FWLWorkoutTarget& Now)
	{
		// Remaining is > 0 within a part; the last five seconds read 5 (from 5.0 s), 4, 3, 2, 1
		const int32 Second = FMath::CeilToInt32(FMath::Max(Now.Remaining, 0.f));
		return Second >= 1 && Second <= 5 ? Second : 0;
	}

	int32 ChangeDirection(float OldWatts, float NewWatts, float AheadWatts)
	{
		if (!FMath::IsNearlyEqual(NewWatts, OldWatts))
		{
			return NewWatts > OldWatts ? 1 : -1;
		}
		// Same target at the switch (a steady part into a ramp): the second after it decides
		if (!FMath::IsNearlyEqual(AheadWatts, OldWatts))
		{
			return AheadWatts > OldWatts ? 1 : -1;
		}
		return 0;
	}

	FString Clock(float Seconds)
	{
		const int32 Total = FMath::Max(FMath::RoundToInt32(Seconds), 0);
		return FString::Printf(TEXT("%d:%02d"), Total / 60, Total % 60);
	}

	namespace
	{
		// Mean FTP fraction of a segment (ramps: midpoint, Intervals: on and off weighted by duration), 0 = no target
		float MeanPower(const FWLSegment& S)
		{
			switch (S.Type)
			{
			case EWLSegment::Intervals:
				return S.Duration + S.OffDuration > 0.f
					? (S.Duration * S.Power + S.OffDuration * S.PowerEnd) / (S.Duration + S.OffDuration) : S.Power;
			case EWLSegment::Warmup:
			case EWLSegment::Ramp:
			case EWLSegment::Cooldown:
				return 0.5f * (S.Power + S.PowerEnd);
			default:
				return S.Power;
			}
		}
	}

	ETarget TargetType(const FWLWorkout& Workout)
	{
		bool bPower = false;
		bool bHeart = false;
		for (const FWLSegment& S : Workout.Segments)
		{
			if (S.HeartHigh > 0.f)
			{
				bHeart = true;
			}
			else if (S.Power > 0.f || S.PowerEnd > 0.f) // ramps and intervals carry the second value
			{
				bPower = true;
			}
		}
		return bHeart ? (bPower ? ETarget::Mixed : ETarget::Heart) : bPower ? ETarget::Power : ETarget::None;
	}

	float Intensity(const FWLWorkout& Workout)
	{
		// Freeride has no target and stays out, otherwise it would drag the average down artificially
		float Weighted = 0.f;
		float Total = 0.f;
		for (const FWLSegment& S : Workout.Segments)
		{
			const float Power = MeanPower(S);
			if (Power > 0.f)
			{
				Weighted += Power * S.Length();
				Total += S.Length();
			}
		}
		return Total > 0.f ? Weighted / Total : 0.f;
	}

	FString Blocks(const FWLWorkout& Workout, float MaxBpm)
	{
		// Repeated segments collapse: identical ones as "3× 10:00 Z4", a repeating on/off pattern as
		// "3× (10:00 ♥Z3 · 4:00 ♥Z2)". Freeride drops out (no target). A heart-rate segment names its heart
		// zone when MaxBpm is known, otherwise its power zone (115.1)
		TArray<FString> Parts;
		const TArray<FWLSegment>& Segments = Workout.Segments;
		const int32 Num = Segments.Num();
		const auto Same = [&Segments](int32 A, int32 B, int32 Count)
		{
			for (int32 k = 0; k < Count; ++k)
			{
				if (!(Segments[A + k] == Segments[B + k]))
				{
					return false;
				}
			}
			return true;
		};
		for (int32 i = 0; i < Num;)
		{
			// Smallest period repeating at least twice right here; at most eight segments per pattern
			int32 Period = 1;
			int32 Repeats = 1;
			for (int32 P = 1; P <= 8 && i + 2 * P <= Num; ++P)
			{
				int32 R = 1;
				while (i + (R + 1) * P <= Num && Same(i, i + R * P, P))
				{
					++R;
				}
				if (R >= 2)
				{
					Period = P;
					Repeats = R;
					break;
				}
			}
			TArray<FString> Inner;
			for (int32 k = 0; k < Period; ++k)
			{
				const FWLSegment& S = Segments[i + k];
				const bool bHeart = S.HeartHigh > 0.f && MaxBpm > 0.f;
				// Zone of the on part so an interval keeps its actual zone
				const int32 Level = bHeart ? HeartZone((S.HeartLow + S.HeartHigh) / 2.f, MaxBpm)
					: Zone(S.Type == EWLSegment::Intervals ? S.Power : MeanPower(S));
				if (Level <= 0)
				{
					continue;
				}
				// Intervals: only the on part with the number of repetitions, otherwise the whole duration
				const bool bIntervals = S.Type == EWLSegment::Intervals;
				const int32 Repeat = (Period == 1 ? Repeats : 1) * (bIntervals ? S.Repeat : 1);
				const FString Body = FString::Printf(TEXT("%s %sZ%d"), *Clock(bIntervals ? S.Duration : S.Length()),
					bHeart ? TEXT("♥") : TEXT(""), Level);
				Inner.Add(Repeat > 1 ? FString::Printf(TEXT("%d× %s"), Repeat, *Body) : Body);
			}
			if (Inner.Num() == 1)
			{
				// A period whose other segments were freeride still repeats; Period 1 already folded Repeats into the item
				Parts.Add(Period > 1 && Repeats > 1 ? FString::Printf(TEXT("%d× %s"), Repeats, *Inner[0]) : Inner[0]);
			}
			else if (Inner.Num() > 1)
			{
				Parts.Add(Repeats > 1 ? FString::Printf(TEXT("%d× (%s)"), Repeats, *FString::Join(Inner, TEXT(" · "))) : FString::Join(Inner, TEXT(" · ")));
			}
			i += Period * Repeats;
		}
		return FString::Join(Parts, TEXT(" · "));
	}

	FString CategoryDescription(const FString& Category, int32 Language)
	{
		// UI copy for the ten catalog categories; an unknown tag gets a generic line below
		struct FEntry { const TCHAR* Name; const TCHAR* German; const TCHAR* English; };
		static const FEntry Entries[] = {
			{ TEXT("FTP Build"), TEXT("Schwelle über Wochen aufbauen"), TEXT("Build threshold power over weeks") },
			{ TEXT("Sweet Spot"), TEXT("Knapp unter der Schwelle, viel Ertrag"), TEXT("Just below threshold, high return") },
			{ TEXT("Threshold"), TEXT("Halten, was das Rennen verlangt"), TEXT("Hold what the race demands") },
			{ TEXT("VO2max"), TEXT("Kurze, harte Intervalle für die Spitze"), TEXT("Short, hard intervals for the top end") },
			{ TEXT("Sprint"), TEXT("Explosivität für den Zielsprint"), TEXT("Explosiveness for the final sprint") },
			{ TEXT("Endurance"), TEXT("Lange Fahrten im ruhigen Bereich"), TEXT("Long rides at an easy pace") },
			{ TEXT("Recovery"), TEXT("Locker treten, Beine öffnen"), TEXT("Spin easy, open the legs") },
			{ TEXT("Climbs"), TEXT("Klettern am Limit"), TEXT("Climbing at the limit") },
			{ TEXT("Race Prep"), TEXT("Renntempo mit Antritten"), TEXT("Race pace with surges") },
			{ TEXT("Heart Rate"), TEXT("Nach Pulsband statt nach Watt trainieren"), TEXT("Train by heart-rate band instead of power") },
		};
		for (const FEntry& Entry : Entries)
		{
			if (Category.Equals(Entry.Name, ESearchCase::IgnoreCase))
			{
				return Language == 1 ? FString(Entry.English) : FString(Entry.German);
			}
		}
		// 48.2: a tag outside the catalog (a user's own .zwo) gets a line too; the untagged group stays
		// without one, it shows its count instead
		if (!Category.IsEmpty())
		{
			return Language == 1 ? FString(TEXT("Custom category")) : FString(TEXT("Eigene Kategorie"));
		}
		return FString();
	}

	TArray<FVector2D> Profile(const FWLWorkout& Workout, int32 Samples)
	{
		TArray<FVector2D> Points;
		const float Duration = Workout.Duration();
		if (Duration <= 0.f || Samples < 2)
		{
			return Points;
		}
		Points.Reserve(Samples);
		for (int32 i = 0; i < Samples; ++i)
		{
			// Midpoints: the last sample stays inside the workout instead of hitting its zero target
			const float Seconds = Duration * (i + 0.5f) / Samples;
			const FWLWorkoutTarget Target = Workout.TargetAt(Seconds, 1.f);
			Points.Add(FVector2D(float(i) / (Samples - 1), Target.Watts));
		}
		return Points;
	}
}
