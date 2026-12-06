#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

// Display settings from the profile: units (km or miles) and language (German/English).
// The keys of the translation table are the German texts (WLSettings.cpp); unknown
// texts stay German. Content such as route, workout and equipment names is not translated.
namespace WLSettings
{
	// Text in the configured language; without an entry the German text comes back
	const TCHAR* T(const TCHAR* German);
	const TCHAR* T(const TCHAR* German, int32 Language); // testable, without profile

	// Text with inserted values: placeholders {0}, {1} … as in FText::Format,
	// the values come in already formatted (numbers via Num)
	FString Format(const TCHAR* German, const TArray<FString>& Args);
	FString Format(const TCHAR* German, const TArray<FString>& Args, int32 Language); // testable
	// Number with a fixed decimal place; FText::Format would otherwise round on its own
	FString Num(float Value, int32 Decimals = 0);

	// true = miles, feet and mph instead of km, Hm and km/h
	bool Imperial();

	// Strava upload and the TrainingPeaks download talk to the services with the player's own browser
	// cookies and API app, which their terms most likely forbid. Off unless Saved/private_services exists
	// (never shipped, never in git); README.md, "Strava and TrainingPeaks".
	bool PrivateServices();
	FString Distance(float Km, int32 Decimals = 1);
	FString Speed(float Kmh);
	FString Elevation(float Meters);

	// Lines of the key list (H); empty = paragraph. Widget and test read the same list,
	// so a missing translation entry stands out.
	const TArray<const TCHAR*>& HelpLines();

	// Typed characters: letters, the number row and the space bar, lower case. Shared by the workout
	// search (18.4) and the chat line (11.4). ponytail: macOS maps the FKey names through the layout's
	// character codes, so umlauts, punctuation and the numpad are not in the table.
	const TArray<TPair<FKey, TCHAR>>& TypedKeys();

	// the same without profile, for tests
	FString DistanceIn(float Km, bool bImperial, int32 Decimals = 1);
	FString SpeedIn(float Kmh, bool bImperial);
	FString ElevationIn(float Meters, bool bImperial);
}
