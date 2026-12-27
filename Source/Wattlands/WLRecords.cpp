#include "WLRecords.h"
#include "WLProfile.h"
#include "WLSaveFile.h"
#include "Kismet/GameplayStatics.h"

FString UWLRecords::FilePath()
{
	// the path UGameplayStatics' slot "WLBestTimes" used, so existing best times stay
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames"), TEXT("WLBestTimes.sav"));
}

UWLRecords* UWLRecords::LoadFrom(const FString& Path)
{
	if (!IFileManager::Get().FileExists(*Path))
	{
		return nullptr;
	}
	TArray<uint8> Bytes;
	UWLRecords* Records = FFileHelper::LoadFileToArray(Bytes, *Path)
		? Cast<UWLRecords>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
	if (!Records)
	{
		// 98.5: an unreadable file used to be replaced by an empty set on the next save - every best time gone.
		// Moved aside it can still be rescued by hand.
		// ponytail: a file torn by an older build still loads partially (the engine reports no read error);
		// a checksum in our own header if that ever matters.
		const FString Aside = Path + FDateTime::Now().ToString(TEXT(".%Y%m%d-%H%M%S")) + TEXT(".broken");
		IFileManager::Get().Move(*Aside, *Path, true, true);
		UE_LOG(LogTemp, Warning, TEXT("WL best times: %s unreadable, moved to %s"), *Path, *Aside);
	}
	return Records;
}

UWLRecords& UWLRecords::Get()
{
	static UWLRecords* Records = nullptr;
	if (Records)
	{
		return *Records;
	}
	Records = LoadFrom(FilePath());
	if (!Records)
	{
		Records = Cast<UWLRecords>(UGameplayStatics::CreateSaveGameObject(UWLRecords::StaticClass()));
	}
	Records->AddToRoot(); // lives until the process ends
	// One-time import of segment bests from the profile ini.
	UWLProfile& Profile = UWLProfile::Get();
	if (Records->SegmentBests.IsEmpty() && !Profile.SegmentBests.IsEmpty())
	{
		Records->SegmentBests = Profile.SegmentBests;
		// Save first, then clear the old list: if the write fails, the times stay in the ini.
		if (Records->Save())
		{
			Profile.SegmentBests.Reset();
			Profile.SaveConfig();
		}
	}
	return *Records;
}

bool UWLRecords::SaveTo(const FString& Path)
{
	// 98.5: through a temp file; SaveGameToSlot truncated the .sav in place
	TArray<uint8> Bytes;
	return UGameplayStatics::SaveGameToMemory(this, Bytes) && WLSaveFile::Write(Bytes, Path);
}

bool UWLRecords::Save()
{
	if (!SaveTo(FilePath()))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL best times: %s not saved"), *FilePath());
		return false;
	}
	// 92.7: a segment best writes everything that was dirty; a later FlushIfDue must not repeat the file
	bDirty = false;
	LastSaveAt = FPlatformTime::Seconds();
	return true;
}

float UWLRecords::BestIn(const TArray<FString>& Entries, const FString& Key)
{
	for (const FString& Entry : Entries)
	{
		FString Name, Value;
		if (Entry.Split(TEXT("="), &Name, &Value) && Name == Key)
		{
			// Empty or broken entries count as no value
			const float Best = FCString::Atof(*Value);
			return FMath::IsFinite(Best) && Best > 0.f ? Best : -1.f;
		}
	}
	return -1.f;
}

bool UWLRecords::StoreIn(TArray<FString>& Entries, const FString& Key, float Value, bool bLowerIsBetter)
{
	if (!FMath::IsFinite(Value) || Value <= 0.f)
	{
		return false;
	}
	const float Old = BestIn(Entries, Key);
	if (Old > 0.f && (bLowerIsBetter ? Value >= Old : Value <= Old))
	{
		return false;
	}
	const FString Entry = FString::Printf(TEXT("%s=%.2f"), *Key, Value);
	for (FString& Stored : Entries)
	{
		FString Name, StoredValue;
		if (Stored.Split(TEXT("="), &Name, &StoredValue) && Name == Key)
		{
			Stored = Entry;
			return true;
		}
	}
	Entries.Add(Entry);
	return true;
}

float UWLRecords::SegmentBest(const FString& Key)
{
	return BestIn(Get().SegmentBests, Key);
}

bool UWLRecords::StoreSegmentBest(const FString& Key, float Seconds)
{
	UWLRecords& Records = Get();
	if (!StoreIn(Records.SegmentBests, Key, Seconds, true))
	{
		return false;
	}
	Records.Save();
	return true;
}

bool UWLRecords::StoreRouteBest(const FString& Key, float Seconds)
{
	UWLRecords& Records = Get();
	if (!StoreIn(Records.RouteBests, Key, Seconds, true))
	{
		return false;
	}
	Records.Save();
	return true;
}

bool UWLRecords::StorePowerBest(int32 Seconds, float Watts)
{
	UWLRecords& Records = Get();
	if (!StoreIn(Records.PowerBests, FString::FromInt(Seconds), Watts, false))
	{
		return false;
	}
	Records.bDirty = true; // 92.7: written by FlushIfDue/Flush, not once per improvement
	return true;
}

void UWLRecords::FlushIfDue()
{
	const double Now = FPlatformTime::Seconds();
	if (!bDirty || Now - LastSaveAt < 60.0)
	{
		return;
	}
	Flush();
}

void UWLRecords::Flush()
{
	if (!bDirty)
	{
		return;
	}
	LastSaveAt = FPlatformTime::Seconds(); // a failed write retries after the next window
	if (Save())
	{
		bDirty = false;
	}
}
