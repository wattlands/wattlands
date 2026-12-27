#include "WLWorlds.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString Manifest(const TCHAR* Id, int32 Version, const TCHAR* Map = nullptr, const TCHAR* Accent = TEXT("[0.35, 0.6, 0.9]"))
	{
		const FString Path = Map ? FString(Map) : FString::Printf(TEXT("/%s/Maps/%s"), Id, Id);
		return FString::Printf(TEXT("{\"id\": \"%s\", \"name\": \"Test %s\", \"version\": %d, \"baseRelease\": \"1.1\", ")
			TEXT("\"unlockLevel\": 4, \"accent\": %s, \"map\": \"%s\"}"), Id, Id, Version, Accent, *Path);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldsManifestTest, "Wattlands.Worlds.Manifest",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldsManifestTest::RunTest(const FString& Parameters)
{
	// The template of Scripts/templates/world_plugin/world.json.in with its placeholders filled in
	FWLWorld World;
	FString Error;
	TestTrue(TEXT("template parses"), WLWorlds::ParseManifest(Manifest(TEXT("SellaRonda"), 3), World, Error));
	TestEqual(TEXT("id is the level name"), World.Map, FString(TEXT("SellaRonda")));
	TestEqual(TEXT("name"), World.Name, FString(TEXT("Test SellaRonda")));
	TestEqual(TEXT("version"), World.Version, 3);
	TestEqual(TEXT("unlock"), World.UnlockLevel, 4);
	TestEqual(TEXT("base release"), World.BaseRelease, FString(TEXT("1.1")));
	TestEqual(TEXT("map path"), World.MapPath, FString(TEXT("/SellaRonda/Maps/SellaRonda")));
	TestTrue(TEXT("downloadable"), World.bDownloadable);
	TestTrue(TEXT("accent"), World.Accent.Equals(FLinearColor(0.35f, 0.6f, 0.9f), 1e-4f));
	TestEqual(TEXT("photo under the mount point"), WLWorlds::ShotPath(World), FString(TEXT("/SellaRonda/WorldShot.WorldShot")));

	// What the game must not load: each one a reason, never a half-filled entry
	struct FBad { const TCHAR* What; FString Json; };
	const FBad Bad[] = {
		{ TEXT("not JSON"), TEXT("world") },
		{ TEXT("field missing"), TEXT("{\"id\": \"A\", \"name\": \"A\", \"version\": 1}") },
		{ TEXT("id with a slash"), Manifest(TEXT("../Game"), 1, TEXT("/../Game/Maps/../Game")) },
		{ TEXT("id with a space"), Manifest(TEXT("Sella Ronda"), 1) },
		{ TEXT("id outside ASCII"), Manifest(TEXT("Wüste"), 1) },
		{ TEXT("id is the game's own root"), Manifest(TEXT("Game"), 1) },
		{ TEXT("id is the engine's root, any case"), Manifest(TEXT("engine"), 1) },
		{ TEXT("id is a mounted plugin"), Manifest(TEXT("Niagara"), 1) },
		{ TEXT("id as a number"), Manifest(TEXT("Spike"), 1).Replace(TEXT("\"id\": \"Spike\""), TEXT("\"id\": 5")) },
		{ TEXT("version as a bool"), Manifest(TEXT("Spike"), 1).Replace(TEXT("\"version\": 1"), TEXT("\"version\": true")) },
		{ TEXT("map in another case"), Manifest(TEXT("Spike"), 1, TEXT("/spike/maps/Spike")) },
		{ TEXT("map outside its mount point"), Manifest(TEXT("Spike"), 1, TEXT("/Game/Maps/Desert")) },
		{ TEXT("map with another level name"), Manifest(TEXT("Spike"), 1, TEXT("/Spike/Maps/Other")) },
		{ TEXT("version 0"), Manifest(TEXT("Spike"), 0) },
		{ TEXT("version not whole"), Manifest(TEXT("Spike"), 1).Replace(TEXT("\"version\": 1"), TEXT("\"version\": 1.5")) },
		{ TEXT("negative unlock"), Manifest(TEXT("Spike"), 1).Replace(TEXT("\"unlockLevel\": 4"), TEXT("\"unlockLevel\": -1")) },
		{ TEXT("accent with two numbers"), Manifest(TEXT("Spike"), 1, nullptr, TEXT("[0.1, 0.2]")) },
		{ TEXT("accent above 1"), Manifest(TEXT("Spike"), 1, nullptr, TEXT("[0.1, 0.2, 3]")) },
		{ TEXT("accent NaN"), Manifest(TEXT("Spike"), 1, nullptr, TEXT("[NaN, 0.2, 0.3]")) },
		{ TEXT("accent as text"), Manifest(TEXT("Spike"), 1, nullptr, TEXT("[\"0.1\", 0.2, 0.3]")) },
		{ TEXT("empty name"), Manifest(TEXT("Spike"), 1).Replace(TEXT("\"Test Spike\""), TEXT("\"  \"")) },
		{ TEXT("empty base release"), Manifest(TEXT("Spike"), 1).Replace(TEXT("\"1.1\""), TEXT("\"\"")) } };
	for (const FBad& Case : Bad)
	{
		FWLWorld Out;
		Out.Map = TEXT("untouched");
		Error.Reset();
		TestFalse(FString::Printf(TEXT("rejects: %s"), Case.What), WLWorlds::ParseManifest(Case.Json, Out, Error));
		TestFalse(FString::Printf(TEXT("names a reason: %s"), Case.What), Error.IsEmpty());
		TestEqual(FString::Printf(TEXT("leaves the entry alone: %s"), Case.What), Out.Map, FString(TEXT("untouched")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldsMergeTest, "Wattlands.Worlds.Merge",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldsMergeTest::RunTest(const FString& Parameters)
{
	auto Make = [this](const TCHAR* Id, int32 Version, int32 Unlock)
	{
		FWLWorld World;
		FString Error;
		TestTrue(FString::Printf(TEXT("%s parses"), Id), WLWorlds::ParseManifest(Manifest(Id, Version), World, Error));
		World.UnlockLevel = Unlock;
		return World;
	};
	const TArray<FWLWorld>& Builtin = WLWorlds::Builtin();
	TestEqual(TEXT("ten built-in worlds"), Builtin.Num(), 10);
	TestEqual(TEXT("built-in map path"), Builtin[0].MapPath, FString(TEXT("/Game/Maps/Jungle")));
	TestFalse(TEXT("built-in is not downloadable"), Builtin[0].bDownloadable);
	TestEqual(TEXT("built-in photo"), WLWorlds::ShotPath(Builtin[0]), FString(TEXT("/Game/WorldShots/Jungle.Jungle")));

	AddExpectedError(TEXT("WL worlds: (Stelvio|CITY) is a built-in world"), EAutomationExpectedErrorFlags::Contains, 2);
	const TArray<FWLWorld> Merged = WLWorlds::Merge(Builtin, {
		Make(TEXT("Zeta"), 1, 40), Make(TEXT("Alpha"), 2, 40), Make(TEXT("Alpha"), 5, 40), Make(TEXT("alpha"), 3, 40),
		Make(TEXT("Early"), 1, 2), Make(TEXT("Stelvio"), 9, 0), Make(TEXT("CITY"), 9, 0) });
	// The built-in worlds keep their place; Stelvio and CITY may not replace them
	TestEqual(TEXT("three worlds added"), Merged.Num(), Builtin.Num() + 3);
	for (int32 i = 0; i < Builtin.Num(); ++i)
	{
		TestEqual(FString::Printf(TEXT("built-in %d first"), i), Merged[i].Map, Builtin[i].Map);
		TestFalse(FString::Printf(TEXT("built-in %d stays built-in"), i), Merged[i].bDownloadable);
	}
	// Then by unlock level and id; of Alpha/alpha only the newest version
	const int32 N = Builtin.Num();
	TestEqual(TEXT("lowest unlock first"), Merged[N].Map, FString(TEXT("Early")));
	TestEqual(TEXT("then by id"), Merged[N + 1].Map, FString(TEXT("Alpha")));
	TestEqual(TEXT("newest version wins"), Merged[N + 1].Version, 5);
	TestEqual(TEXT("last"), Merged[N + 2].Map, FString(TEXT("Zeta")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldsScanTest, "Wattlands.Worlds.Scan",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldsScanTest::RunTest(const FString& Parameters)
{
	// A throwaway install root: <Root>/<Id>/<version>/world.json, plus every way a folder can be wrong
	const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation") / (TEXT("Worlds-") + FGuid::NewGuid().ToString());
	auto Put = [&Root](const FString& Rel, const FString& Text) { FFileHelper::SaveStringToFile(Text, *(Root / Rel)); };
	Put(TEXT("Spike/1/world.json"), Manifest(TEXT("Spike"), 1));
	Put(TEXT("Spike/2/world.json"), Manifest(TEXT("Spike"), 2));
	Put(TEXT("Other/1/world.json"), Manifest(TEXT("Spike"), 1));      // folder says Other, manifest Spike
	Put(TEXT("Spike/7/world.json"), Manifest(TEXT("Spike"), 3));      // folder says version 7
	Put(TEXT("Broken/1/world.json"), TEXT("{ not json"));
	Put(TEXT("Flat/world.json"), Manifest(TEXT("Flat"), 1));          // one level too shallow
	Put(TEXT("Deep/1/x/world.json"), Manifest(TEXT("Deep"), 1));      // one level too deep

	AddExpectedError(TEXT("WL worlds:"), EAutomationExpectedErrorFlags::Contains, 5);
	const TArray<FWLWorld> Found = WLWorlds::ScanInstalled(Root);
	TestEqual(TEXT("only the two good manifests"), Found.Num(), 2);
	for (const FWLWorld& World : Found)
	{
		TestEqual(TEXT("found Spike"), World.Map, FString(TEXT("Spike")));
	}
	const TArray<FWLWorld> Merged = WLWorlds::Merge(WLWorlds::Builtin(), Found);
	TestEqual(TEXT("one world added"), Merged.Num(), WLWorlds::Builtin().Num() + 1);
	TestEqual(TEXT("its newest version"), Merged.Last().Version, 2);
	TestEqual(TEXT("nothing installed is nothing found"), WLWorlds::ScanInstalled(Root / TEXT("missing")).Num(), 0);
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

#endif
