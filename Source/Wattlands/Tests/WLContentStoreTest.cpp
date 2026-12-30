#include "WLContentStore.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* ContentShaAbc = TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

	FString ContentFileJson(const TCHAR* Name, const TCHAR* Size = TEXT("3"), const TCHAR* Sha = ContentShaAbc)
	{
		return FString::Printf(TEXT("{\"name\": \"%s\", \"size\": %s, \"sha256\": \"%s\"}"), Name, Size, Sha);
	}

	// One pack entry as Scripts/content_package.py will write it; Extra adds fields after version (130.6: ", \"optional\": true")
	FString PackEntry(const TCHAR* Id, const TCHAR* Version, const FString& Files, const TCHAR* Extra = TEXT(""))
	{
		return FString::Printf(TEXT("{\"id\": \"%s\", \"version\": %s%s, \"files\": [%s]}"), Id, Version, Extra, *Files);
	}

	FString PackSet(const TCHAR* Id)
	{
		return ContentFileJson(*FString::Printf(TEXT("%sWattlands-Mac.pak"), Id)) + TEXT(", ")
			+ ContentFileJson(*FString::Printf(TEXT("%sWattlands-Mac.ucas"), Id), TEXT("32534000")) + TEXT(", ")
			+ ContentFileJson(*FString::Printf(TEXT("%sWattlands-Mac.utoc"), Id));
	}

	WLContentStore::FPack InstalledPack(const TCHAR* Id, int32 Version)
	{
		WLContentStore::FPack Pack;
		Pack.Id = Id;
		Pack.Version = Version;
		return Pack;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLContentStoreIndexTest, "Wattlands.ContentStore.Index",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLContentStoreIndexTest::RunTest(const FString& Parameters)
{
	TArray<WLContentStore::FPack> Packs;
	FString Error;
	TestFalse(TEXT("not JSON"), WLContentStore::ParseIndex(TEXT("nope"), Packs, Error));
	TestFalse(TEXT("no packs list"), WLContentStore::ParseIndex(TEXT("{\"worlds\": []}"), Packs, Error));

	// Two good packs and eight bad entries: each bad one is dropped, the good ones stay
	const FString Good = FString::Printf(TEXT("{\"packs\": [%s, %s]}"), *PackEntry(TEXT("Nature"), TEXT("2"), PackSet(TEXT("Nature"))),
		*PackEntry(TEXT("Roads"), TEXT("1"), PackSet(TEXT("Roads"))));
	TestTrue(TEXT("index parses"), WLContentStore::ParseIndex(Good, Packs, Error));
	if (TestEqual(TEXT("two packs"), Packs.Num(), 2))
	{
		TestEqual(TEXT("first id"), Packs[0].Id, FString(TEXT("Nature")));
		TestEqual(TEXT("first version"), Packs[0].Version, 2);
		TestEqual(TEXT("three files"), Packs[0].Files.Num(), 3);
		TestEqual(TEXT("ucas size"), Packs[0].Files[1].Size, int64(32534000));

		// The entry is written as pack.json on install: ParseManifest reads it back as the same pack
		WLContentStore::FPack Written;
		TestTrue(TEXT("manifest parses"), WLContentStore::ParseManifest(Packs[0].Manifest, Written, Error));
		TestEqual(TEXT("manifest id"), Written.Id, Packs[0].Id);
		TestEqual(TEXT("manifest version"), Written.Version, Packs[0].Version);
		TestEqual(TEXT("manifest files"), Written.Files.Num(), Packs[0].Files.Num());
		TestFalse(TEXT("manifest must be an object"), WLContentStore::ParseManifest(TEXT("[1, 2]"), Written, Error));
	}

	const FString Bad = FString::Printf(TEXT("{\"packs\": [%s, %s, %s, %s, %s, %s, %s, %s, %s]}"),
		*PackEntry(TEXT("Nature"), TEXT("1"), PackSet(TEXT("Nature"))),
		*PackEntry(TEXT("9bad"), TEXT("1"), PackSet(TEXT("Nature"))),
		*PackEntry(TEXT("a/b"), TEXT("1"), PackSet(TEXT("Nature"))),
		*PackEntry(TEXT("Roads"), TEXT("0"), PackSet(TEXT("Roads"))),
		*PackEntry(TEXT("Roads"), TEXT("1.5"), PackSet(TEXT("Roads"))),
		*PackEntry(TEXT("Roads"), TEXT("1"), ContentFileJson(TEXT("RoadsWattlands-Mac.ucas"))),
		*PackEntry(TEXT("Roads"), TEXT("1"), PackSet(TEXT("Roads")) + TEXT(", ") + ContentFileJson(TEXT("RoadsWattlands-Mac.pak"))),
		*PackEntry(TEXT("Roads"), TEXT("1"), ContentFileJson(TEXT("RoadsWattlands-Mac.pak"), TEXT("3"), TEXT("abc"))),
		TEXT("17"));
	TestTrue(TEXT("bad entries do not fail the index"), WLContentStore::ParseIndex(Bad, Packs, Error));
	TestEqual(TEXT("only the good entry stays"), Packs.Num(), 1);
	if (Packs.Num() == 1)
	{
		TestEqual(TEXT("good id"), Packs[0].Id, FString(TEXT("Nature")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLContentStoreStateTest, "Wattlands.ContentStore.State",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLContentStoreStateTest::RunTest(const FString& Parameters)
{
	TArray<WLContentStore::FPack> Offers;
	Offers.Add(InstalledPack(TEXT("Nature"), 1));
	Offers.Add(InstalledPack(TEXT("Nature"), 3));
	Offers.Add(InstalledPack(TEXT("Roads"), 2));
	const WLContentStore::FPack* Newest = WLContentStore::PickOffer(Offers, TEXT("Nature"));
	TestTrue(TEXT("newest offer"), Newest && Newest->Version == 3);
	TestNull(TEXT("no offer for City"), WLContentStore::PickOffer(Offers, TEXT("City")));

	TArray<WLContentStore::FPack> Installed;
	Installed.Add(InstalledPack(TEXT("Nature"), 2));
	Installed.Add(InstalledPack(TEXT("Nature"), 1));
	const WLContentStore::FPack* Have = WLContentStore::PickInstalled(Installed, TEXT("Nature"));
	TestTrue(TEXT("newest installed"), Have && Have->Version == 2);

	TestTrue(TEXT("unknown"), WLContentStore::StateOf(Offers, Installed, TEXT("City")) == WLContentStore::EState::Unknown);
	TestTrue(TEXT("download"), WLContentStore::StateOf(Offers, Installed, TEXT("Roads")) == WLContentStore::EState::Download);
	TestTrue(TEXT("update"), WLContentStore::StateOf(Offers, Installed, TEXT("Nature")) == WLContentStore::EState::Update);
	Installed.Add(InstalledPack(TEXT("Roads"), 2));
	TestTrue(TEXT("installed"), WLContentStore::StateOf(Offers, Installed, TEXT("Roads")) == WLContentStore::EState::Installed);
	Installed.Add(InstalledPack(TEXT("Roads"), 3));
	TestTrue(TEXT("newer installed than offered stays installed"), WLContentStore::StateOf(Offers, Installed, TEXT("Roads")) == WLContentStore::EState::Installed);
	TestEqual(TEXT("state name"), FString(WLContentStore::StateName(WLContentStore::EState::Update)), FString(TEXT("Update")));

	// MissingBytes: only the newest offer per id counts, and only when it is newer than what is installed
	TArray<WLContentStore::FPack> MissingOffers;
	auto AddOffer = [&MissingOffers](const TCHAR* Id, int32 Version, int64 Bytes)
	{
		WLContentStore::FPack Pack = InstalledPack(Id, Version);
		WLContentStore::FFile File;
		File.Name = TEXT("x.pak");
		File.Size = Bytes;
		Pack.Files.Add(File);
		MissingOffers.Add(Pack);
	};
	AddOffer(TEXT("Nature"), 1, 100);
	AddOffer(TEXT("Nature"), 3, 300);
	AddOffer(TEXT("Roads"), 2, 200);
	TArray<WLContentStore::FPack> MissingInstalled;
	MissingInstalled.Add(InstalledPack(TEXT("Nature"), 2));
	TestEqual(TEXT("older offer and missing pack"), WLContentStore::MissingBytes(MissingOffers, MissingInstalled), int64(500));
	MissingInstalled.Add(InstalledPack(TEXT("Nature"), 3));
	TestEqual(TEXT("Nature current, Roads missing"), WLContentStore::MissingBytes(MissingOffers, MissingInstalled), int64(200));
	MissingInstalled.Add(InstalledPack(TEXT("Roads"), 2));
	TestEqual(TEXT("all current"), WLContentStore::MissingBytes(MissingOffers, MissingInstalled), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLContentStoreOptionalTest, "Wattlands.ContentStore.Optional",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLContentStoreOptionalTest::RunTest(const FString& Parameters)
{
	// 130.6: optional world packs are parsed strictly and stay out of MissingBytes until installed
	TArray<WLContentStore::FPack> Packs;
	FString Error;
	const FString Index = FString::Printf(TEXT("{\"packs\": [%s, %s, %s, %s, %s]}"),
		*PackEntry(TEXT("Nature"), TEXT("1"), PackSet(TEXT("Nature"))),
		*PackEntry(TEXT("Coast"), TEXT("1"), PackSet(TEXT("Coast")), TEXT(", \"optional\": true")),
		*PackEntry(TEXT("Desert"), TEXT("1"), PackSet(TEXT("Desert")), TEXT(", \"optional\": false")),
		*PackEntry(TEXT("Ice"), TEXT("1"), PackSet(TEXT("Ice")), TEXT(", \"optional\": \"yes\"")),
		*PackEntry(TEXT("Station"), TEXT("1"), PackSet(TEXT("Station")), TEXT(", \"optional\": 1")));
	TestTrue(TEXT("index parses"), WLContentStore::ParseIndex(Index, Packs, Error));
	TestEqual(TEXT("non-boolean optional entries are dropped"), Packs.Num(), 3);
	if (Packs.Num() == 3)
	{
		TestFalse(TEXT("absent optional is required"), Packs[0].bOptional);
		TestTrue(TEXT("optional true"), Packs[1].bOptional);
		TestFalse(TEXT("optional false is required"), Packs[2].bOptional);
		WLContentStore::FPack Written;
		TestTrue(TEXT("manifest parses"), WLContentStore::ParseManifest(Packs[1].Manifest, Written, Error));
		TestTrue(TEXT("manifest keeps optional"), Written.bOptional);
	}

	// AutoDownload: required always, optional only when already installed (then a newer offer is an update)
	WLContentStore::FPack Required = InstalledPack(TEXT("Nature"), 1);
	WLContentStore::FPack WorldPack = InstalledPack(TEXT("Coast"), 1);
	WorldPack.bOptional = true;
	const TArray<WLContentStore::FPack> None;
	TArray<WLContentStore::FPack> WithCoast;
	WithCoast.Add(InstalledPack(TEXT("Coast"), 1));
	TestTrue(TEXT("required auto-downloads"), WLContentStore::AutoDownload(Required, None));
	TestFalse(TEXT("optional waits for the world page"), WLContentStore::AutoDownload(WorldPack, None));
	TestTrue(TEXT("installed optional may update"), WLContentStore::AutoDownload(WorldPack, WithCoast));

	TArray<WLContentStore::FPack> Offers;
	auto AddFile = [](WLContentStore::FPack Pack, int64 Bytes)
	{
		WLContentStore::FFile File;
		File.Name = TEXT("x.pak");
		File.Size = Bytes;
		Pack.Files.Add(File);
		return Pack;
	};
	Offers.Add(AddFile(InstalledPack(TEXT("Nature"), 1), 100));
	WLContentStore::FPack CoastOffer = AddFile(InstalledPack(TEXT("Coast"), 2), 400);
	CoastOffer.bOptional = true;
	Offers.Add(CoastOffer);
	TestEqual(TEXT("optional not installed is not missing"), WLContentStore::MissingBytes(Offers, None), int64(100));
	TArray<WLContentStore::FPack> Coast1;
	Coast1.Add(InstalledPack(TEXT("Coast"), 1));
	TestEqual(TEXT("installed optional updates in the gate"), WLContentStore::MissingBytes(Offers, Coast1), int64(500));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLContentStoreIdTest, "Wattlands.ContentStore.PackId",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLContentStoreIdTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Nature"), WLContentStore::ValidId(TEXT("Nature")));
	TestTrue(TEXT("World_City2"), WLContentStore::ValidId(TEXT("World_City2")));
	TestTrue(TEXT("64 chars"), WLContentStore::ValidId(FString::ChrN(64, TEXT('A'))));
	for (const TCHAR* Bad : {TEXT(""), TEXT("9City"), TEXT("_City"), TEXT("a-b"), TEXT("a.b"), TEXT("a b"), TEXT("a/b"), TEXT("City+1")})
	{
		TestFalse(FString::Printf(TEXT("refused: %s"), Bad), WLContentStore::ValidId(Bad));
	}
	TestFalse(TEXT("65 chars"), WLContentStore::ValidId(FString::ChrN(65, TEXT('A'))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLContentStoreInstalledTest, "Wattlands.ContentStore.Installed",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLContentStoreInstalledTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation") / (TEXT("ContentStore-") + FGuid::NewGuid().ToString());
	auto Put = [&Root](const TCHAR* Path, const FString& Text)
	{
		const FString Full = Root / Path;
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Full), true);
		FFileHelper::SaveStringToFile(Text, *Full);
	};
	Put(TEXT("Nature/2/pack.json"), PackEntry(TEXT("Nature"), TEXT("2"), PackSet(TEXT("Nature"))));
	Put(TEXT("Nature/1/pack.json"), PackEntry(TEXT("Nature"), TEXT("1"), PackSet(TEXT("Nature"))));
	// Folder does not match the manifest: skipped
	Put(TEXT("Roads/1/pack.json"), PackEntry(TEXT("Nature"), TEXT("2"), PackSet(TEXT("Nature"))));
	// Broken manifest: skipped
	Put(TEXT("Audio/1/pack.json"), TEXT("nope"));
	// Deeper than <Id>/<version>/pack.json: skipped
	Put(TEXT("Rider/1/sub/pack.json"), PackEntry(TEXT("Rider"), TEXT("1"), PackSet(TEXT("Rider"))));

	const TArray<WLContentStore::FPack> Found = WLContentStore::ScanInstalled(Root);
	TestEqual(TEXT("two readable packs"), Found.Num(), 2);
	if (Found.Num() == 2)
	{
		TestEqual(TEXT("sorted by path: Nature 1"), Found[0].Id, FString(TEXT("Nature")));
		TestEqual(TEXT("version 1"), Found[0].Version, 1);
		TestEqual(TEXT("version 2"), Found[1].Version, 2);
	}
	TestTrue(TEXT("install root is Saved/Content"), WLContentStore::InstallRoot().EndsWith(TEXT("/Saved/Content")));
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

#endif
