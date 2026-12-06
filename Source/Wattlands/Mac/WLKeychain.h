#pragma once

#include "CoreMinimal.h"

// Credentials in the user's login keychain (9.4). No plain text in the ini:
// the service is the same for all accounts, the account distinguishes them. Scripts/strava_auth.py
// creates the entry so game and script use the same names.
namespace WLKeychain
{
	inline const TCHAR* StravaService = TEXT("Wattlands-Strava");
	// 92.5: the relay ticket, keyed by the account e-mail. A 30-day bearer token in the ini was readable by
	// any local process and every backup.
	inline const TCHAR* AccountService = TEXT("Wattlands-Account");

#if PLATFORM_MAC
	bool Save(const TCHAR* Service, const FString& Account, const FString& Value);
	bool Load(const TCHAR* Service, const FString& Account, FString& OutValue);
	void Delete(const TCHAR* Service, const FString& Account);
#else
	// Outside Mac there is no storage yet; the Strava upload then reports "no login"
	inline bool Save(const TCHAR*, const FString&, const FString&) { return false; }
	inline bool Load(const TCHAR*, const FString&, FString&) { return false; }
	inline void Delete(const TCHAR*, const FString&) {}
#endif
}
