#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "WLRecords.generated.h"

// Local best times and best efforts, stored in Saved/SaveGames/WLBestTimes.sav.
// Entries are "key=value" as in the profile ini; the key is "map/segment" or "map/route",
// and for the power curve the window length in seconds.
UCLASS()
class UWLRecords : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() TArray<FString> SegmentBests;
	UPROPERTY() TArray<FString> RouteBests;
	UPROPERTY() TArray<FString> PowerBests;

	// Loaded record set; on the first call it imports the old segment bests from the profile
	static UWLRecords& Get();
	bool Save(); // false = write error
	// 98.5: Saved/SaveGames/WLBestTimes.sav; written through a temp file, an unreadable file is moved aside
	// (nullptr then, as for a missing file). Path parameters for the test.
	static FString FilePath();
	static UWLRecords* LoadFrom(const FString& Path);
	bool SaveTo(const FString& Path);
	// 92.7: power bests change up to four times a second; writing the save game each time ran on the game
	// thread hundreds of times per ride. The flag is written at most once a minute (FlushIfDue, called from
	// the ride tick) and at the end of the ride (Flush). A crash can cost the bests of the last minute.
	void FlushIfDue();
	void Flush();
	bool bDirty = false;
	double LastSaveAt = 0.0;

	// Pure helpers on one list, no disk; bLowerIsBetter = times, otherwise power (higher wins)
	static float BestIn(const TArray<FString>& Entries, const FString& Key);
	static bool StoreIn(TArray<FString>& Entries, const FString& Key, float Value, bool bLowerIsBetter);

	// 113.5: end of the key for a road that was rebuilt (FWLSegmentDef::Revision): the old entry stays in the file untouched
	static FString RevisionSuffix(int32 Revision) { return Revision > 0 ? FString::Printf(TEXT(" v%d"), Revision) : FString(); }

	static float SegmentBest(const FString& Key);
	static bool StoreSegmentBest(const FString& Key, float Seconds); // true = new best time
	static bool StoreRouteBest(const FString& Key, float Seconds);
	static bool StorePowerBest(int32 Seconds, float Watts);
};
