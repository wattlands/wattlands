#include "WLWorldStore.h"
#include "WLSaveFile.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* ShaAbc = TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

	FString FileJson(const TCHAR* Name, const TCHAR* Size = TEXT("3"), const TCHAR* Sha = ShaAbc)
	{
		return FString::Printf(TEXT("{\"name\": \"%s\", \"size\": %s, \"sha256\": \"%s\"}"), Name, Size, Sha);
	}

	// One index entry: world.json as Scripts/world_package.py writes it
	FString Entry(const TCHAR* Id, int32 Version, const TCHAR* Base, const FString& Files)
	{
		return FString::Printf(TEXT("{\"id\": \"%s\", \"name\": \"%s\", \"version\": %d, \"baseRelease\": \"%s\", \"unlockLevel\": 0, ")
			TEXT("\"accent\": [0.35, 0.6, 0.9], \"map\": \"/%s/Maps/%s\", \"files\": [%s]}"), Id, Id, Version, Base, Id, Id, *Files);
	}

	FString PakSet(const TCHAR* Id)
	{
		return FileJson(*FString::Printf(TEXT("%sWattlands-Mac.pak"), Id)) + TEXT(", ")
			+ FileJson(*FString::Printf(TEXT("%sWattlands-Mac.ucas"), Id), TEXT("32534000")) + TEXT(", ")
			+ FileJson(*FString::Printf(TEXT("%sWattlands-Mac.utoc"), Id));
	}

	WLWorldStore::FOffer Offer(const TCHAR* Id, int32 Version, const TCHAR* Base)
	{
		WLWorldStore::FOffer Out;
		Out.World.Map = Id;
		Out.World.Version = Version;
		Out.World.BaseRelease = Base;
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldStoreShaTest, "Wattlands.WorldStore.Sha256",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldStoreShaTest::RunTest(const FString& Parameters)
{
	// FIPS 180-2 test vectors; a file arrives in pieces, so the pieces must give the same hash
	WLWorldStore::FSha256 Empty;
	TestEqual(TEXT("empty"), Empty.FinalHex(), FString(TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")));
	WLWorldStore::FSha256 Abc;
	Abc.Update(reinterpret_cast<const uint8*>("a"), 1);
	Abc.Update(reinterpret_cast<const uint8*>("bc"), 2);
	TestEqual(TEXT("abc in two pieces"), Abc.FinalHex(), FString(ShaAbc));
	TArray<uint8> A;
	A.Init(uint8('a'), 1000000);
	WLWorldStore::FSha256 Million;
	for (int32 At = 0; At < A.Num(); At += 65536)
	{
		Million.Update(A.GetData() + At, FMath::Min(65536, A.Num() - At));
	}
	TestEqual(TEXT("a million a"), Million.FinalHex(), FString(TEXT("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldStoreIndexTest, "Wattlands.WorldStore.Index",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldStoreIndexTest::RunTest(const FString& Parameters)
{
	// The index of the relay (GET /worlds): the 69.3 pak set of a world in two versions
	TArray<WLWorldStore::FOffer> Offers;
	FString Error;
	const FString Good = FString::Printf(TEXT("{\"worlds\": [%s, %s]}"), *Entry(TEXT("Spike"), 1, TEXT("1.2"), PakSet(TEXT("Spike"))),
		*Entry(TEXT("Spike"), 2, TEXT("1.3"), PakSet(TEXT("Spike"))));
	TestTrue(TEXT("index parses"), WLWorldStore::ParseIndex(Good, Offers, Error));
	if (!TestEqual(TEXT("two offers"), Offers.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("id"), Offers[0].World.Map, FString(TEXT("Spike")));
	TestEqual(TEXT("base"), Offers[1].World.BaseRelease, FString(TEXT("1.3")));
	TestEqual(TEXT("three files"), Offers[0].Files.Num(), 3);
	TestEqual(TEXT("file name"), Offers[0].Files[1].Name, FString(TEXT("SpikeWattlands-Mac.ucas")));
	TestEqual(TEXT("file size"), Offers[0].Files[1].Size, int64(32534000));
	TestEqual(TEXT("file hash"), Offers[0].Files[2].Sha256, FString(ShaAbc));
	// The entry is written as world.json on install: ScanInstalled must read it back as the same world
	FWLWorld Back;
	TestTrue(TEXT("manifest of the entry parses"), WLWorlds::ParseManifest(Offers[1].Manifest, Back, Error));
	TestEqual(TEXT("manifest keeps the version"), Back.Version, 2);
	TestTrue(TEXT("manifest keeps the files"), Offers[1].Manifest.Contains(TEXT("SpikeWattlands-Mac.utoc")));

	// 69.7: the website, unless a test names another source
	TestEqual(TEXT("public source"), WLWorldStore::SourceBase(TEXT("-game")), FString(TEXT("https://wattlands.fun")));
	TestEqual(TEXT("test source"), WLWorldStore::SourceBase(TEXT("-wlworldsource=http://127.0.0.1:47931/ -game")), FString(TEXT("http://127.0.0.1:47931")));

	// 69.6: a Windows game is not offered the pak set of a Mac
	TArray<WLWorldStore::FOffer> Same = Offers;
	WLWorldStore::KeepPlatform(Same, TEXT("Mac"));
	TestEqual(TEXT("own platform stays"), Same.Num(), 2);
	WLWorldStore::KeepPlatform(Same, TEXT("Windows"));
	TestEqual(TEXT("another platform goes"), Same.Num(), 0);

	TestFalse(TEXT("not JSON"), WLWorldStore::ParseIndex(TEXT("<html>"), Offers, Error));
	TestFalse(TEXT("no list"), WLWorldStore::ParseIndex(TEXT("{\"worlds\": 5}"), Offers, Error));
	TestTrue(TEXT("empty list"), WLWorldStore::ParseIndex(TEXT("{\"worlds\": []}"), Offers, Error) && Offers.IsEmpty());

	// Each bad entry is dropped and the good one next to it stays
	struct FBad { const TCHAR* What; FString Json; };
	const FBad Bad[] = {
		{ TEXT("not an object"), TEXT("5") },
		{ TEXT("no files"), Entry(TEXT("Bad"), 1, TEXT("1.2"), TEXT("")) },
		{ TEXT("bad manifest"), Entry(TEXT("Game"), 1, TEXT("1.2"), PakSet(TEXT("Game"))) },
		{ TEXT("path in a name"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("../Bad.pak"))) },
		{ TEXT("name starts with a dot"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT(".pak"))) },
		{ TEXT("not a pak set file"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak")) + TEXT(", ") + FileJson(TEXT("run.sh"))) },
		{ TEXT("name outside ASCII"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Wüste.pak"))) },
		{ TEXT("size 0"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak"), TEXT("0"))) },
		{ TEXT("size not whole"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak"), TEXT("1.5"))) },
		{ TEXT("size over 16 GB"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak"), TEXT("17179869185"))) },
		{ TEXT("size as text"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak"), TEXT("\"3\""))) },
		{ TEXT("hash upper case"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak"), TEXT("3"), *FString(ShaAbc).ToUpper())) },
		{ TEXT("hash too short"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak"), TEXT("3"), *FString(ShaAbc).LeftChop(1))) },
		{ TEXT("no pak"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.ucas"))) },
		{ TEXT("two paks"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak")) + TEXT(", ") + FileJson(TEXT("Other.pak"))) },
		{ TEXT("a name twice"), Entry(TEXT("Bad"), 1, TEXT("1.2"), FileJson(TEXT("Bad.pak")) + TEXT(", ") + FileJson(TEXT("Bad.pak"))) } };
	AddExpectedError(TEXT("WL store: index entry skipped"), EAutomationExpectedErrorFlags::Contains, UE_ARRAY_COUNT(Bad));
	for (const FBad& Case : Bad)
	{
		const FString Index = FString::Printf(TEXT("{\"worlds\": [%s, %s]}"), *Case.Json, *Entry(TEXT("Spike"), 1, TEXT("1.2"), PakSet(TEXT("Spike"))));
		TestTrue(FString::Printf(TEXT("index stays usable: %s"), Case.What), WLWorldStore::ParseIndex(Index, Offers, Error));
		TestTrue(FString::Printf(TEXT("only the good entry: %s"), Case.What), Offers.Num() == 1 && Offers[0].World.Map == TEXT("Spike"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldStoreStateTest, "Wattlands.WorldStore.State",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldStoreStateTest::RunTest(const FString& Parameters)
{
	using WLWorldStore::EState;
	TestFalse(TEXT("the game knows its base release"), UWLWorldStore::RunningBase().IsEmpty());
	const TArray<WLWorldStore::FOffer> Offers = { Offer(TEXT("Alpha"), 1, TEXT("1.2")), Offer(TEXT("Alpha"), 2, TEXT("1.2")),
		Offer(TEXT("Alpha"), 3, TEXT("1.3")), Offer(TEXT("Beta"), 1, TEXT("1.3")) };
	TestEqual(TEXT("newest offer for this base"), WLWorldStore::PickOffer(Offers, TEXT("Alpha"), TEXT("1.2"))->World.Version, 2);
	TestEqual(TEXT("newest offer for the next base"), WLWorldStore::PickOffer(Offers, TEXT("Alpha"), TEXT("1.3"))->World.Version, 3);
	TestNull(TEXT("no offer for an old base"), WLWorldStore::PickOffer(Offers, TEXT("Beta"), TEXT("1.2")));

	auto Have = [](const TCHAR* Id, int32 Version, const TCHAR* Base) { return Offer(Id, Version, Base).World; };
	const FString Base = TEXT("1.2");
	TestEqual(TEXT("offered, not installed"), WLWorldStore::StateOf(Offers, {}, TEXT("Alpha"), Base), EState::Download);
	TestEqual(TEXT("an older version installed"), WLWorldStore::StateOf(Offers, { Have(TEXT("Alpha"), 1, TEXT("1.2")) }, TEXT("Alpha"), Base), EState::Update);
	TestEqual(TEXT("the newest installed"), WLWorldStore::StateOf(Offers, { Have(TEXT("Alpha"), 2, TEXT("1.2")) }, TEXT("Alpha"), Base), EState::Installed);
	TestEqual(TEXT("installed without an index"), WLWorldStore::StateOf({}, { Have(TEXT("Alpha"), 1, TEXT("1.2")) }, TEXT("Alpha"), Base), EState::Installed);
	// 69.2 review: a world for another base is listed nowhere as playable
	TestEqual(TEXT("offered only for another base"), WLWorldStore::StateOf(Offers, {}, TEXT("Beta"), Base), EState::NeedsUpdate);
	TestEqual(TEXT("installed only for another base"), WLWorldStore::StateOf({}, { Have(TEXT("Gamma"), 4, TEXT("1.1")) }, TEXT("Gamma"), Base), EState::NeedsUpdate);
	TestNull(TEXT("not picked for this base"), WLWorldStore::PickInstalled({ Have(TEXT("Gamma"), 4, TEXT("1.1")) }, TEXT("Gamma"), Base));
	TestEqual(TEXT("never heard of"), WLWorldStore::StateOf(Offers, {}, TEXT("Delta"), Base), EState::Unknown);

	TestFalse(TEXT("the loaded level stays mounted"), WLWorldStore::CanRemove(TEXT("Alpha"), TEXT("/Alpha/Maps/Alpha")));
	TestTrue(TEXT("removable from the menu"), WLWorldStore::CanRemove(TEXT("Alpha"), TEXT("/Game/Maps/Menu")));
	TestTrue(TEXT("another world with the same start"), WLWorldStore::CanRemove(TEXT("Alpha"), TEXT("/AlphaTwo/Maps/AlphaTwo")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldStoreFilesTest, "Wattlands.WorldStore.Files",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldStoreFilesTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("pak"), WLWorldStore::ValidFileName(TEXT("SpikeWattlands-Mac.pak")));
	TestTrue(TEXT("utoc"), WLWorldStore::ValidFileName(TEXT("Spike_2.Wattlands-Mac.utoc")));
	for (const TCHAR* Bad : { TEXT(""), TEXT(".pak"), TEXT("../x.pak"), TEXT("a/b.pak"), TEXT("a\\b.pak"), TEXT("x.pak.tmp"),
		TEXT("world.json"), TEXT("x .pak"), TEXT("x:.pak") })
	{
		TestFalse(FString::Printf(TEXT("refused: %s"), Bad), WLWorldStore::ValidFileName(Bad));
	}

	// A downloaded file lands in TempPath(Final) and replaces Final only with the size and hash of the index
	const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation") / (TEXT("Store-") + FGuid::NewGuid().ToString());
	const FString Final = Root / TEXT("SpikeWattlands-Mac.pak");
	auto Put = [&](const char* Bytes) { FFileHelper::SaveStringToFile(FString(UTF8_TO_TCHAR(Bytes)), *WLSaveFile::TempPath(Final)); };
	const WLWorldStore::FFile Expected { TEXT("SpikeWattlands-Mac.pak"), 3, ShaAbc };
	FString Error;
	Put("abd");
	TestFalse(TEXT("wrong hash"), WLWorldStore::FinishFile(Final, 3, TEXT("0000"), Expected, Error));
	TestTrue(TEXT("names the hash"), Error.Contains(TEXT("sha256")));
	TestFalse(TEXT("nothing in place"), IFileManager::Get().FileExists(*Final));
	TestFalse(TEXT("temp dropped"), IFileManager::Get().FileExists(*WLSaveFile::TempPath(Final)));
	Put("ab");
	TestFalse(TEXT("short file"), WLWorldStore::FinishFile(Final, 2, ShaAbc, Expected, Error));
	TestTrue(TEXT("names the size"), Error.Contains(TEXT("bytes")));
	TestFalse(TEXT("nothing in place after a short file"), IFileManager::Get().FileExists(*Final));
	Put("abc");
	TestTrue(TEXT("matching file"), WLWorldStore::FinishFile(Final, 3, ShaAbc, Expected, Error));
	TestEqual(TEXT("in place"), IFileManager::Get().FileSize(*Final), int64(3));
	TestFalse(TEXT("temp moved"), IFileManager::Get().FileExists(*WLSaveFile::TempPath(Final)));
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLWorldStoreMountPointTest, "Wattlands.WorldStore.MountPoint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLWorldStoreMountPointTest::RunTest(const FString& Parameters)
{
	// A mounted world owns /<Id>/ on its content folder: its manifest (index, rescan) must still parse. A root
	// on any other folder is someone else's and stays refused (69.2).
	auto Parses = [](const TCHAR* Id)
	{
		FWLWorld World;
		FString Error;
		return WLWorlds::ParseManifest(FString::Printf(TEXT("{\"id\": \"%s\", \"name\": \"T\", \"version\": 1, \"baseRelease\": \"1.2\", ")
			TEXT("\"unlockLevel\": 0, \"accent\": [0, 0, 0], \"map\": \"/%s/Maps/%s\"}"), Id, Id, Id), World, Error);
	};
	const TCHAR* Own = TEXT("WLStoreTestOwn");
	const TCHAR* Clash = TEXT("WLStoreTestClash");
	FPackageName::RegisterMountPoint(TEXT("/WLStoreTestOwn/"), WLWorlds::ContentDir(Own));
	FPackageName::RegisterMountPoint(TEXT("/WLStoreTestClash/"), FPaths::ProjectContentDir() / TEXT("WLStoreTestClash/"));
	TestTrue(TEXT("own mount point"), Parses(Own));
	TestFalse(TEXT("someone else's root"), Parses(Clash));
	FPackageName::UnRegisterMountPoint(TEXT("/WLStoreTestOwn/"), WLWorlds::ContentDir(Own));
	FPackageName::UnRegisterMountPoint(TEXT("/WLStoreTestClash/"), FPaths::ProjectContentDir() / TEXT("WLStoreTestClash/"));
	TestTrue(TEXT("unmounted"), Parses(Clash));
	return true;
}

#endif
