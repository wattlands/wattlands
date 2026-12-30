#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "WLDownloads.h"
#include "WLWorlds.h"
#include "WLWorldStore.generated.h"

class FJsonObject;

// 69.4: worlds to download (Docs/konzept-welt-download.md, section 7). The website offers them (69.7):
// /worlds/index.json holds every world.json, each file lies under /worlds/<Id>/<version>/<file>. The store downloads a world's
// pak set into WLWorlds::InstallRoot()/<Id>/<version>/, checks size and sha256 per file, writes world.json last,
// mounts the set and hands the list of mounted worlds to WLWorlds. Pure decisions live in the namespace, so the
// tests (Wattlands.WorldStore.*) need no network and no pak.
namespace WLWorldStore
{
	// 130.2: the file list, checks and download job live in WLDownloads, shared with the content store
	using WLDownloads::FFile;
	using WLDownloads::FSha256;
	using WLDownloads::MaxFileBytes;
	using WLDownloads::ValidFileName;
	using WLDownloads::ParseFiles;
	using WLDownloads::FinishFile;

	// One entry of the index: the manifest, its files and the entry as JSON (written as world.json on install)
	struct FOffer
	{
		FWLWorld World;
		TArray<FFile> Files;
		FString Manifest;
	};

	// What the menu (69.5) shows for a world id (StateName: the enum's name, for logs)
	enum class EState : uint8
	{
		Unknown,      // neither offered nor installed
		Download,     // offered for the running base, not installed
		Downloading,
		Installed,    // installed for the running base and mounted
		Update,       // installed, the index has a newer version for the running base
		NeedsUpdate,  // only for another base release: offered or installed, but not playable with this game
		Failed,       // the last download or mount of it failed (the log says why)
	};
	const TCHAR* StateName(EState State);

	// GET /worlds: {"worlds": [<world.json>, ...]}. False only without the list; a bad entry is dropped with a
	// warning (WL store: ...) and the rest stays usable.
	bool ParseIndex(const FString& Json, TArray<FOffer>& Out, FString& Error);

	// 69.7: where the worlds come from: https://wattlands.fun, or -wlworldsource=<url> for a test (http only on this machine)
	FString SourceBase(const TCHAR* CommandLine);

	// 69.6: drops the offers cooked for another platform; the pak set is named <Id>Wattlands-<Platform>.*
	void KeepPlatform(TArray<FOffer>& Offers, const FString& Platform);

	// The newest offer of Id built for Base; null if there is none
	const FOffer* PickOffer(const TArray<FOffer>& Offers, const FString& Id, const FString& Base);

	// The newest installed version of Id built for Base; null if there is none
	const FWLWorld* PickInstalled(const TArray<FWLWorld>& Installed, const FString& Id, const FString& Base);

	// State of Id from the index, the installed manifests and the running base (without Downloading/Failed,
	// which only the store knows)
	EState StateOf(const TArray<FOffer>& Offers, const TArray<FWLWorld>& Installed, const FString& Id, const FString& Base);

	// A world may only be unmounted and removed while none of its packages is the loaded level
	bool CanRemove(const FString& Id, const FString& LoadedPackage);

}

// The download store: index, download, mount, remove. One download at a time.
UCLASS()
class UWLWorldStore : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// 69.7: GET <source>/worlds/index.json, from the website and not from the relay: a world is free and needs no
	// account and no game server. Only over TLS or loopback, because the index carries the hashes every file is
	// checked against. Asked when the world page opens, so a game that never goes there contacts nobody.
	void FetchIndex();
	bool HasIndex() const { return bHasIndex; }
	bool IndexFailed() const { return bIndexFailed; } // the last try got no index: the page says so
	const TArray<WLWorldStore::FOffer>& GetOffers() const { return Offers; }
	// 69.5: every installed manifest, also one built for another base that is therefore not mounted
	const TArray<FWLWorld>& GetInstalled() const { return Installed; }

	WLWorldStore::EState GetState(const FString& Id) const;
	// The newest offer for the running base; false while another download runs or there is none
	bool Download(const FString& Id);
	// 0..1 of the running download, by bytes of the whole set
	float GetProgress() const;
	// Unmounts and deletes <InstallRoot>/<Id>; refused while the world is the loaded level
	bool Remove(const FString& Id);
	bool IsMounted(const FString& Id) const { return Mounted.Contains(Id); }

	// The game's base release (ProjectVersion in DefaultGame.ini); a world cooked against another one does not load
	static FString RunningBase();

private:
	struct FJob;
	struct FMount
	{
		FWLWorld World;
		TArray<FString> Paks;
	};

	void TransferDone(bool bOk, const FString& Error);
	void Fail(const FString& Why);
	void ScanAndMount();
	bool Mount(const FWLWorld& World);
	void Unmount(const FString& Id);
	TArray<FWLWorld> MountedWorlds() const;
	FString LoadedPackage() const; // package of the level now loaded, empty without one
	void DevStep(); // -wlworldtest=<Id>: index, download, mount, remove, quit

	TArray<WLWorldStore::FOffer> Offers;
	bool bHasIndex = false;
	bool bIndexPending = false;
	bool bIndexFailed = false;
	TArray<FWLWorld> Installed;            // every readable manifest below InstallRoot(), any base
	TMap<FString, FMount> Mounted;          // id -> the mounted version and its pak files
	TSharedPtr<FJob, ESPMode::ThreadSafe> Job;
	TSet<FString> FailedIds;
	bool bListStale = false; // WLWorlds' list waits for the next level (the HUD holds indices into it)
	FDelegateHandle WorldInitHandle;
	FString DevWorld;
};
