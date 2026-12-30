#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "WLDownloads.h"
#include "WLContentStore.generated.h"

class FJsonObject;

// 130.2: content packs (Docs/konzept-inhalt-download.md): the base's assets outside the app bundle. The
// website offers them at /content/index.json (Windows: /content/windows/index.json, 130.7), each pack's pak
// set lies under /content/<Id>/<version>/<file> (Windows: under /content/windows/).
// A pack is a chunk of the base cook (package chunk lists, 130.1), its files keep the /Game/ paths; the store
// downloads a pack into Saved/Content/<Id>/<version>/, checks size and sha256 per file, writes pack.json last
// and mounts the set before the first level loads. Pure decisions live in the namespace, so the tests
// (Wattlands.ContentStore.*) need no network and no pak.
namespace WLContentStore
{
	using WLDownloads::FFile;

	// One pack of the index: id, version, files and the entry as JSON (written as pack.json on install)
	struct FPack
	{
		FString Id;
		int32 Version = 0;
		TArray<FFile> Files;
		FString Manifest;
		// 130.6: an optional pack (a built-in world outside the base set, its map and own folders) is not loaded
		// by the gate on first start; the world page downloads it on demand. Absent in the index means required.
		bool bOptional = false;
	};

	enum class EState : uint8
	{
		Unknown,      // neither offered nor installed
		Download,     // offered, not installed
		Downloading,
		Installed,    // installed at the offered version and mounted
		Update,       // installed, the index has a newer version
		Failed,       // the last download or mount of it failed (the log says why)
	};
	const TCHAR* StateName(EState State);

	// A pack id: ASCII letters, digits and _, starting with a letter, at most 64 characters. It becomes a folder
	// name under Saved/Content/.
	bool ValidId(const FString& Id);

	// One index entry (also the manifest written as pack.json): id, version >= 1 and files (WLDownloads::ParseFiles)
	bool ParseManifest(const FString& Json, FPack& Out, FString& Error);

	// GET <source>{ContentPath()}/index.json: {"packs": [<entry>, ...]}. False only without the list; a bad entry is dropped
	// with a warning (WL content: ...) and the rest stays usable.
	bool ParseIndex(const FString& Json, TArray<FPack>& Out, FString& Error);

	// All readable pack.json below Root (<Root>/<Id>/<version>/pack.json); a manifest whose folder does not
	// match its id and version is skipped with a warning (WL content: ...)
	TArray<FPack> ScanInstalled(const FString& Root);

	// Saved/Content, where downloaded packs live
	FString InstallRoot();

	// 130.2: where the packs come from: https://wattlands.fun, or -wlcontentsource=<url> for a test
	// (http only on this machine)
	FString SourceBase(const TCHAR* CommandLine);

	// 130.3: the startup gate runs only in packaged Mac and Windows builds that ship as app + packs
	// ([Wattlands.Content] bContentPacks=True in DefaultGame.ini, 130.4; Windows since 130.7).
	// -wlcontentgate forces it on for a test (also in the editor with -UsePaks), -wlnocontentgate forces
	// it off. An editor run without the flag never gates: it runs on loose Content.
	bool GateEnabled();

	// 130.7: the folder below the source where this platform's packs lie: /content on the Mac, /content/windows
	// on Windows (cooked pak sets differ per platform; package_mac.sh writes Dist/Content, windows.ps1 package
	// writes Dist\Content\windows for https://wattlands.fun/content/windows/).
	const TCHAR* ContentPath();

	// The app release (ProjectVersion in DefaultGame.ini); the cached index is kept per release so an app
	// update does not trust an old pack list
	FString RunningBase();

	// The newest offer / newest installed version of Id; null if there is none
	const FPack* PickOffer(const TArray<FPack>& Offers, const FString& Id);
	const FPack* PickInstalled(const TArray<FPack>& Installed, const FString& Id);

	// State of Id from the index and the installed manifests (without Downloading/Failed, which only the store knows)
	EState StateOf(const TArray<FPack>& Offers, const TArray<FPack>& Installed, const FString& Id);

	// 130.6: whether the gate loads Offer at start: required packs always, optional ones only when already
	// installed (then a newer offer is an update); a world pack that is not installed waits for the world page
	bool AutoDownload(const FPack& Offer, const TArray<FPack>& Installed);

	// Bytes the gate has to download now: all offered packs AutoDownload takes whose newest offer is newer
	// than the newest installed version (a pack offered twice counts only with its newest version)
	int64 MissingBytes(const TArray<FPack>& Offers, const TArray<FPack>& Installed);
}

// The content pack store: index, download, mount. One download at a time. Mounts what is installed when the
// GameInstance starts, which is after engine init and before the first level loads (130.1 proved that the
// mount has to happen before a map is opened).
UCLASS()
class UWLContentStore : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// GET <source>{ContentPath()}/index.json. Only over TLS or loopback, because the index carries the hashes every
	// file is checked against.
	void FetchIndex();
	bool HasIndex() const { return bHasIndex; } // offers from the network or from the cached index
	bool IsIndexFromCache() const { return bOffersFromCache; } // the offers are the cached ones, not a fresh answer
	bool IsIndexPending() const { return bIndexPending; } // a network request runs
	bool IndexFailed() const { return bIndexFailed; }
	bool HasFailed(const FString& Id) const { return FailedIds.Contains(Id); } // the last download or mount of it failed
	const TArray<WLContentStore::FPack>& GetOffers() const { return Offers; }
	const TArray<WLContentStore::FPack>& GetInstalled() const { return Installed; }

	WLContentStore::EState GetState(const FString& Id) const;
	// The newest offer of Id; false while another download runs, there is none or it is installed already.
	// A failed download is tried again; a failed mount of an installed pack retries the mount.
	bool Download(const FString& Id);
	// 0..1 of the running download, by bytes of the whole pack
	float GetProgress() const;
	// Bytes of the running pack already fetched (for the gate's "done / total MB")
	int64 GetRunningBytes() const;
	// Bytes MissingBytes offers the gate now (required packs and installed optional ones, 130.6; for the loading
	// screen, 130.3)
	int64 GetMissingBytes() const;
	bool IsMounted(const FString& Id) const { return MountedPaks.Contains(Id); }

private:
	struct FJob
	{
		WLContentStore::FPack Pack;
		FString Folder;
		TSharedPtr<WLDownloads::FJob, ESPMode::ThreadSafe> Transfer;
	};

	void ScanAndMount();
	bool Mount(const WLContentStore::FPack& Pack);
	void TransferDone(bool bOk, const FString& Error);
	void Fail(const FString& Why);

	TArray<WLContentStore::FPack> Offers;
	TArray<WLContentStore::FPack> Installed;
	TMap<FString, TArray<FString>> MountedPaks;
	bool bHasIndex = false;
	bool bOffersFromCache = false;
	bool bIndexPending = false;
	bool bIndexFailed = false;
	TSharedPtr<FJob, ESPMode::ThreadSafe> Job;
	TSet<FString> FailedIds;
};
