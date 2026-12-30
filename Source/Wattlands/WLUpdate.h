#pragma once

#include "CoreMinimal.h"

// 114.2: update check and anonymous start ping. At each start the game asks
// https://wattlands.fun/api/start.php?id=<install id>&ver=<version>&os=<os> and gets the latest release
// back; with the statistics switch off it fetches api/version.json itself, without an id. Both name the
// latest version and the download URLs. No account is involved; the install id is a random UUID made on the first
// start with the statistics switch on (privacy page: wattlands.fun/datenschutz.html). Pure decisions live
// here, so the tests (Wattlands.Update.*) need no network.
namespace WLUpdate
{
	struct FInfo
	{
		FString Version;
		FString Url;
	};

	// 114.2: the last answer of this program run (one check per start). It lives here, not in the HUD, so the
	// mode page of a HUD built after a level change still shows the row.
	struct FResult
	{
		bool bNewer = false;
		FString Version;
		FString Url;
	};
	FResult& Result();

	// "1.4" is newer than "1.3", "1.10" newer than "1.9", "2" newer than "1.3"; anything unreadable (empty,
	// letters, more than four parts) is not newer, and the same version is not either
	bool IsNewer(const FString& Latest, const FString& Current);

	// A version as ProjectVersion writes it: one to four dot-separated numbers, each up to four digits
	bool IsVersion(const FString& Text);

	// "mac", "win" or "linux"; other systems send "other" and get the same answer.
	FString PlatformName();

	// A UUID made by the game: 36 characters of lower-case hex and dashes in the 8-4-4-4-12 shape
	bool IsInstallId(const FString& Text);

	// Parses the answer of api/start.php or api/version.json: version and this system's download (an https URL;
	// field "win" on Windows, "mac" everywhere else) are required, other fields (ok, notes_de, notes_en) are
	// ignored. False when the answer names no usable release, also while there is no Windows package yet.
	bool Parse(const FString& Json, FInfo& Out, const FString& Os = PlatformName());

	// <base>/api/start.php?id=…&ver=…&os=…; without an install id (statistics switched off) plain <base>/api/version.json
	FString StartUrl(const FString& Base, const FString& InstallId, const FString& Version, const FString& Os);
	FString VersionUrl(const FString& Base);

	// The server default; -wlupdatesource=<url> points the check elsewhere (tests with a local server)
	FString DefaultBase();
}
