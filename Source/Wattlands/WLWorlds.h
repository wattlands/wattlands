#pragma once

#include "CoreMinimal.h"

class FJsonObject;

// The start map: menu only, no road, no bots. The game boots into it and loads a world from there.
inline constexpr const TCHAR* WLStartMap = TEXT("Menu");

// The worlds of the game: level name, German name, the level from which it is unlocked and the accent that
// stands for it in the menus. One list for menus, map and HUD, so a new world is added in one place.
// 69.2: built-in worlds and the downloaded ones (Saved/Worlds/<Id>/<version>/world.json) share this entry.
// For a downloaded world Map is its id, which is also the short level name of MapPath (/<Id>/Maps/<Id>).
struct FWLWorld
{
	FString Map;
	FString Name;
	int32 UnlockLevel = 0;
	FLinearColor Accent = FLinearColor::Black;
	FString MapPath;          // full package path for OpenLevel
	bool bDownloadable = false;
	int32 Version = 0;        // downloaded worlds: build number of the world, newer wins
	FString BaseRelease;      // downloaded worlds: the base release the world was cooked against
	// 130.6: built-in world outside the base installation: its map and own folders are an optional content pack
	// (Jungle and City are in the base; the other eight download in the world page on demand)
	bool bOptionalPack = false;
};

namespace WLWorlds
{
	// The worlds that ship with the game, in menu order
	const TArray<FWLWorld>& Builtin();

	// 69.2: one manifest (world.json) of a downloaded world. False with a reason for anything the game could not
	// load safely: the id becomes a mount point and a folder name, the map has to live under that mount point.
	bool ParseManifest(const FString& Json, FWLWorld& Out, FString& Error);
	// 69.4: the same for one entry of the store's index
	bool ParseManifest(const FJsonObject& Root, FWLWorld& Out, FString& Error);

	// Built-in worlds first, then the installed ones: the newest version per id, ordered by unlock level and id.
	// An installed world may not replace a built-in one (same id), it is dropped.
	TArray<FWLWorld> Merge(const TArray<FWLWorld>& BuiltinWorlds, const TArray<FWLWorld>& Installed);

	// All readable manifests below Root (<Root>/<Id>/<version>/world.json); a manifest whose folder does not
	// match its id and version is skipped with a warning (WL worlds: …)
	TArray<FWLWorld> ScanInstalled(const FString& Root);

	// Saved/Worlds, where downloaded worlds live
	FString InstallRoot();

	// 69.4: where the cooked pak of a world puts its content (Plugins/Worlds/<Id>/Content/, the plugin path of
	// Scripts/package_world.sh); /<Id>/ is mounted onto it
	FString ContentDir(const FString& Id);

#if WITH_EDITOR
	// 69.6: the download worlds of this checkout (Plugins/Worlds/<Id>/<Id>.uplugin), mounted from the loose files at
	// module start; PluginWorlds() are those whose map is built, for the world list
	TArray<FString> PluginIds();
	TArray<FWLWorld> PluginWorlds();
#endif

	// Rebuilds the list from Builtin() and the installed worlds UWLWorldStore mounted (69.4: only those can be
	// loaded; until the store has run the list is the built-in one). Pointers and indices into the old list die
	// with it, the HUD and its photo cache hold such: only call this between levels.
	void Reload(const TArray<FWLWorld>& Mounted);

	// Photo of the world for the menus: /Game/WorldShots/<Map> or, downloaded, /<Id>/WorldShot
	FString ShotPath(const FWLWorld& World);

	// 130.6: an optional built-in world whose pack is not mounted has to be downloaded before it can load. The
	// editor runs on loose Content/, where every world is there (like WLContentStore::GateEnabled, packaged Mac
	// and Windows builds only; Windows since 130.7).
	inline bool NeedsPackDownload(const FWLWorld& World, bool bPackMounted)
	{
#if WITH_EDITOR
		return false;
#elif PLATFORM_MAC || PLATFORM_WINDOWS
		return World.bOptionalPack && !bPackMounted;
#else
		return false;
#endif
	}
}

// Built-in worlds plus the downloaded ones UWLWorldStore mounted (69.4)
const TArray<FWLWorld>& WLWorldList();

// The entry of a level, null for the start map and unknown levels
const FWLWorld* WLWorldForMap(const FString& Map);

// 84.1: a place where a fixed course can be started; the menu offers them on the routes page. The names are
// places and stay as written, like route and gear names.
struct FWLStartPoint
{
	const TCHAR* Name;
	float Km; // lap kilometre as the game measures it (along the spline, climb included)
};

// Start points per world. Only the recorded courses have any: their lap runs over named places, so a start
// there gives the same road a different first climb. The seeded worlds build their lap from a seed and have
// nowhere to start but the start gate.
inline const TArray<FWLStartPoint>& WLStartPoints(const FString& Map)
{
	// Stelvio: Prad (the valley, the whole 1 841 m climb), Trafoi (village under the first hairpin at 8.6)
	// and the pass itself (24.92: descend first, climb back). Sella Ronda: the start gate at the fork above
	// Canazei and the four pass summits of the ring.
	static const TArray<FWLStartPoint> None;
	static const TArray<FWLStartPoint> Stelvio = {
		{ TEXT("Prad"), 0.f },
		{ TEXT("Trafoi"), 8.20f },
		{ TEXT("Passhöhe"), 24.92f } };
	static const TArray<FWLStartPoint> Sella = {
		{ TEXT("Gabelung"), 0.f },
		{ TEXT("Passo Sella"), 5.30f },
		{ TEXT("Passo Gardena"), 16.04f },
		{ TEXT("Passo Campolongo"), 31.05f },
		{ TEXT("Passo Pordoi"), 43.62f } };
	if (Map == TEXT("Stelvio"))
	{
		return Stelvio;
	}
	if (Map == TEXT("Sella"))
	{
		return Sella;
	}
	return None;
}

// German name of a level; an unknown level keeps its name
inline FString WLWorldName(const FString& Map)
{
	if (Map == WLStartMap)
	{
		return TEXT("Start"); // the start map is the menu page, not a world
	}
	if (const FWLWorld* World = WLWorldForMap(Map))
	{
		return World->Name;
	}
	return Map;
}
