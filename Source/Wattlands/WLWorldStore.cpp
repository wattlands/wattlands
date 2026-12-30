#include "WLWorldStore.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "ShaderCodeLibrary.h"
#include "WLNet.h"
#include "WLSaveFile.h"

// ---- pure part ----

const TCHAR* WLWorldStore::StateName(EState State)
{
	switch (State)
	{
	case EState::Download: return TEXT("Download");
	case EState::Downloading: return TEXT("Downloading");
	case EState::Installed: return TEXT("Installed");
	case EState::Update: return TEXT("Update");
	case EState::NeedsUpdate: return TEXT("NeedsUpdate");
	case EState::Failed: return TEXT("Failed");
	default: return TEXT("Unknown");
	}
}

bool WLWorldStore::ParseIndex(const FString& Json, TArray<FOffer>& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()
		|| !Root->TryGetArrayField(TEXT("worlds"), List))
	{
		Error = TEXT("no {\"worlds\": [...]}");
		return false;
	}
	TArray<FOffer> Offers;
	for (const TSharedPtr<FJsonValue>& Value : *List)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		FOffer Offer;
		FString Why;
		if (!Value.IsValid() || !Value->TryGetObject(Object))
		{
			Why = TEXT("not an object");
		}
		else if (WLWorlds::ParseManifest(**Object, Offer.World, Why) && ParseFiles(**Object, Offer.Files, Why))
		{
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Offer.Manifest);
			FJsonSerializer::Serialize(Object->ToSharedRef(), Writer);
			Offers.Add(MoveTemp(Offer));
			continue;
		}
		UE_LOG(LogTemp, Warning, TEXT("WL store: index entry skipped: %s"), *Why);
	}
	Out = MoveTemp(Offers);
	return true;
}

FString WLWorldStore::SourceBase(const TCHAR* CommandLine)
{
	FString Base;
	if (!FParse::Value(CommandLine, TEXT("wlworldsource="), Base) || Base.IsEmpty())
	{
		Base = TEXT("https://wattlands.fun");
	}
	Base.RemoveFromEnd(TEXT("/"));
	return Base;
}

void WLWorldStore::KeepPlatform(TArray<FOffer>& Offers, const FString& Platform)
{
	Offers.RemoveAll([&Platform](const FOffer& Offer)
	{
		return Offer.Files.ContainsByPredicate([&](const FFile& File)
		{
			return FPaths::GetBaseFilename(File.Name) != FString::Printf(TEXT("%sWattlands-%s"), *Offer.World.Map, *Platform);
		});
	});
}

const WLWorldStore::FOffer* WLWorldStore::PickOffer(const TArray<FOffer>& Offers, const FString& Id, const FString& Base)
{
	const FOffer* Best = nullptr;
	for (const FOffer& Offer : Offers)
	{
		if (Offer.World.Map == Id && Offer.World.BaseRelease == Base && (!Best || Offer.World.Version > Best->World.Version))
		{
			Best = &Offer;
		}
	}
	return Best;
}

const FWLWorld* WLWorldStore::PickInstalled(const TArray<FWLWorld>& Installed, const FString& Id, const FString& Base)
{
	const FWLWorld* Best = nullptr;
	for (const FWLWorld& World : Installed)
	{
		if (World.Map == Id && World.BaseRelease == Base && (!Best || World.Version > Best->Version))
		{
			Best = &World;
		}
	}
	return Best;
}

WLWorldStore::EState WLWorldStore::StateOf(const TArray<FOffer>& Offers, const TArray<FWLWorld>& Installed, const FString& Id, const FString& Base)
{
	const FOffer* Offer = PickOffer(Offers, Id, Base);
	if (const FWLWorld* Have = PickInstalled(Installed, Id, Base))
	{
		return Offer && Offer->World.Version > Have->Version ? EState::Update : EState::Installed;
	}
	if (Offer)
	{
		return EState::Download;
	}
	// Known at all, but only built against another base: the game or the world needs a new build
	const bool bKnown = Offers.ContainsByPredicate([&](const FOffer& O) { return O.World.Map == Id; })
		|| Installed.ContainsByPredicate([&](const FWLWorld& W) { return W.Map == Id; });
	return bKnown ? EState::NeedsUpdate : EState::Unknown;
}

bool WLWorldStore::CanRemove(const FString& Id, const FString& LoadedPackage)
{
	return !LoadedPackage.StartsWith(FString::Printf(TEXT("/%s/"), *Id), ESearchCase::IgnoreCase);
}

// ---- the store ----

struct UWLWorldStore::FJob
{
	WLWorldStore::FOffer Offer;
	FString Folder;
	TSharedPtr<WLDownloads::FJob, ESPMode::ThreadSafe> Transfer;
};

FString UWLWorldStore::RunningBase()
{
	FString Base;
	GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Base, GGameIni);
	return Base;
}

void UWLWorldStore::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ScanAndMount();
	// Before the first level: nothing holds an index into the world list yet
	WLWorlds::Reload(MountedWorlds());
	WorldInitHandle = FWorldDelegates::OnPreWorldInitialization.AddWeakLambda(this, [this](UWorld* World, const UWorld::InitializationValues)
	{
		// Between two levels: the old one with its HUD is gone, the new one has not begun
		if (bListStale && World && World->IsGameWorld())
		{
			bListStale = false;
			WLWorlds::Reload(MountedWorlds());
		}
	});
	if (FParse::Value(FCommandLine::Get(), TEXT("wlworldtest="), DevWorld) && !DevWorld.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("WL store: test of %s: index, download, mount, remove"), *DevWorld);
		FetchIndex();
	}
}

void UWLWorldStore::Deinitialize()
{
	FWorldDelegates::OnPreWorldInitialization.Remove(WorldInitHandle);
	if (Job.IsValid() && Job->Transfer.IsValid())
	{
		Job->Transfer->Cancel(); // stops the request; its callback finds no store and the temp file is dropped
	}
	Job.Reset();
	Super::Deinitialize();
}

TArray<FWLWorld> UWLWorldStore::MountedWorlds() const
{
	TArray<FWLWorld> Worlds;
	for (const TPair<FString, FMount>& Pair : Mounted)
	{
		Worlds.Add(Pair.Value.World);
	}
	return Worlds;
}

FString UWLWorldStore::LoadedPackage() const
{
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	return World ? World->GetPackage()->GetName() : FString();
}

void UWLWorldStore::ScanAndMount()
{
	Installed = WLWorlds::ScanInstalled(WLWorlds::InstallRoot());
	const FString Base = RunningBase();
#if WITH_EDITOR
	// 69.6: the worlds of this checkout are mounted already (Wattlands.cpp); no pak, so nothing to unmount either
	for (const FWLWorld& World : WLWorlds::PluginWorlds())
	{
		Mounted.Add(World.Map, { World, {} });
	}
#endif
	TSet<FString> Ids;
	for (const FWLWorld& World : Installed)
	{
		Ids.Add(World.Map);
	}
	for (const FString& Id : Ids)
	{
		if (IsMounted(Id))
		{
			continue;
		}
		if (const FWLWorld* World = WLWorldStore::PickInstalled(Installed, Id, Base))
		{
			if (Mount(*World))
			{
				// An update downloaded while the older version was the loaded level waited for this start
				for (const FWLWorld& Old : Installed)
				{
					if (Old.Map == Id && Old.BaseRelease == Base && Old.Version < World->Version)
					{
						IFileManager::Get().DeleteDirectory(*(WLWorlds::InstallRoot() / Id / FString::FromInt(Old.Version)), false, true);
					}
				}
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("WL store: %s is installed only for another base release, this game is %s: not mounted"), *Id, *Base);
		}
	}
}

bool UWLWorldStore::Mount(const FWLWorld& World)
{
	const FString Folder = WLWorlds::InstallRoot() / World.Map / FString::FromInt(World.Version);
	// Order 0, below the base's paks: a world adds files, it never replaces one of the base. The pak keeps
	// the mount point it was cooked with (../../../Wattlands/Plugins/Worlds/<Id>/Content/…); its IoStore
	// container (.utoc/.ucas next to it) is mounted with it.
	TArray<FString> Paks;
	FString Why;
	if (!WLDownloads::MountPakSet(Folder, Paks, Why))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL store: %s not mounted: %s"), *World.Map, *Why);
		return false;
	}
	// The package root /<Id>/ on the content folder the pak brings: what the plugin manager does for a content
	// plugin, without the base knowing the plugin (concept 6a).
	// ponytail: the pak's AssetRegistry.bin is not merged; OpenLevel and LoadObject do not need it. Merge it
	// (FAssetRegistryState::Load + IAssetRegistry::AppendState) once a menu searches a world's assets by class.
	FPackageName::RegisterMountPoint(FString::Printf(TEXT("/%s/"), *World.Map), WLWorlds::ContentDir(World.Map));
	// 69.6: the materials only this world uses have their shaders in a library of the world's name. The plugin manager
	// opens it for a plugin; without one it is up to us, or they render as the default material
	if (FShaderCodeLibrary::IsEnabled())
	{
		const bool bOpen = FShaderCodeLibrary::OpenLibrary(World.Map, WLWorlds::ContentDir(World.Map), /*bMonolithicOnly*/ true);
		UE_LOG(LogTemp, Display, TEXT("WL store: %s %s"), *World.Map, bOpen ? TEXT("brings its own shaders") : TEXT("has no shader library"));
	}
	Mounted.Add(World.Map, { World, Paks });
	UE_LOG(LogTemp, Display, TEXT("WL store: %s v%d mounted at /%s/ (%d pak), map %s"), *World.Map, World.Version, *World.Map,
		Paks.Num(), FPackageName::DoesPackageExist(World.MapPath) ? TEXT("found") : TEXT("not found"));
	return true;
}

void UWLWorldStore::Unmount(const FString& Id)
{
	const FMount* Mount = Mounted.Find(Id);
	if (!Mount)
	{
		return;
	}
	if (FShaderCodeLibrary::IsEnabled())
	{
		FShaderCodeLibrary::CloseLibrary(Id);
	}
	FPackageName::UnRegisterMountPoint(FString::Printf(TEXT("/%s/"), *Id), WLWorlds::ContentDir(Id));
	WLDownloads::UnmountPakSet(Mount->Paks);
	Mounted.Remove(Id);
	UE_LOG(LogTemp, Display, TEXT("WL store: %s unmounted"), *Id);
}

void UWLWorldStore::FetchIndex()
{
	const FString Base = WLWorldStore::SourceBase(FCommandLine::Get());
	// The index carries the sha256 every file is checked against; a forged index makes any file pass. So the
	// index travels the way a password does: TLS, or a server on this machine.
	if (bHasIndex || bIndexPending)
	{
		return; // one index per session; the world page asks again after a failed try
	}
	if (!WLNet::PasswordAllowed(Base))
	{
		bIndexFailed = true;
		UE_LOG(LogTemp, Warning, TEXT("WL store: no index from another machine without TLS (-wlworldsource=https://…)"));
		return;
	}
	bIndexPending = true;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Base + TEXT("/worlds/index.json"));
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(WLNet::HttpTimeoutS);
	TWeakObjectPtr<UWLWorldStore> Self(this);
	Request->OnProcessRequestComplete().BindLambda([Self, Base](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!Self.IsValid())
		{
			return;
		}
		Self->bIndexPending = false;
		FString Error = TEXT("no answer");
		TArray<WLWorldStore::FOffer> Got;
		// A redirect must not lead the index off TLS either
		if (bConnected && Response.IsValid() && Response->GetResponseCode() == 200
			&& (Response->GetEffectiveURL().IsEmpty() || WLNet::PasswordAllowed(Response->GetEffectiveURL()))
			&& WLWorldStore::ParseIndex(Response->GetContentAsString(), Got, Error))
		{
			WLWorldStore::KeepPlatform(Got, ANSI_TO_TCHAR(FPlatformProperties::IniPlatformName()));
			Self->Offers = MoveTemp(Got);
			Self->bHasIndex = true;
			Self->bIndexFailed = false;
			UE_LOG(LogTemp, Display, TEXT("WL store: index of %s: %d worlds"), *Base, Self->Offers.Num());
		}
		else
		{
			Self->bIndexFailed = true;
			UE_LOG(LogTemp, Warning, TEXT("WL store: index of %s failed: %s (HTTP %d)"), *Base, *Error,
				Response.IsValid() ? Response->GetResponseCode() : 0);
		}
		Self->DevStep();
	});
	Request->ProcessRequest();
}

WLWorldStore::EState UWLWorldStore::GetState(const FString& Id) const
{
	if (Job.IsValid() && Job->Offer.World.Map == Id)
	{
		return WLWorldStore::EState::Downloading;
	}
	if (FailedIds.Contains(Id))
	{
		return WLWorldStore::EState::Failed;
	}
	const WLWorldStore::EState State = WLWorldStore::StateOf(Offers, Installed, Id, RunningBase());
	// Installed but not mounted (an editor build, a broken pak): not playable
	if ((State == WLWorldStore::EState::Installed || State == WLWorldStore::EState::Update) && !IsMounted(Id))
	{
		return WLWorldStore::EState::Failed;
	}
	return State;
}

float UWLWorldStore::GetProgress() const
{
	return Job.IsValid() && Job->Transfer.IsValid() ? Job->Transfer->GetProgress() : 0.f;
}

bool UWLWorldStore::Download(const FString& Id)
{
	const FString Base = RunningBase();
	const WLWorldStore::FOffer* Offer = WLWorldStore::PickOffer(Offers, Id, Base);
	const FWLWorld* Have = WLWorldStore::PickInstalled(Installed, Id, Base);
	if (Job.IsValid() || !Offer || (Have && Have->Version >= Offer->World.Version))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL store: %s not downloaded: %s"), *Id, Job.IsValid() ? TEXT("another download runs")
			: !Offer ? *FString::Printf(TEXT("no offer for base release %s"), *Base) : TEXT("already installed"));
		return false;
	}
	Job = MakeShared<FJob, ESPMode::ThreadSafe>();
	Job->Offer = *Offer;
	Job->Folder = WLWorlds::InstallRoot() / Id / FString::FromInt(Offer->World.Version);
	const FString HttpBase = WLWorldStore::SourceBase(FCommandLine::Get());
	TArray<FString> Urls;
	for (const WLWorldStore::FFile& File : Offer->Files)
	{
		Urls.Add(FString::Printf(TEXT("%s/worlds/%s/%d/%s"), *HttpBase, *Offer->World.Map, Offer->World.Version, *File.Name));
	}
	Job->Transfer = MakeShared<WLDownloads::FJob, ESPMode::ThreadSafe>(Job->Folder, Offer->Files, MoveTemp(Urls));
	FailedIds.Remove(Id);
	IFileManager::Get().MakeDirectory(*Job->Folder, true);
	UE_LOG(LogTemp, Display, TEXT("WL store: downloading %s v%d, %d files, %lld bytes"), *Id, Offer->World.Version,
		Offer->Files.Num(), Job->Transfer->GetTotal());
	TWeakObjectPtr<UWLWorldStore> Self(this);
	const TWeakPtr<FJob, ESPMode::ThreadSafe> WeakJob = Job;
	Job->Transfer->OnFinished = [Self, WeakJob](bool bOk, const FString& Error)
	{
		// A removed or replaced job completes into nothing; weak, so the job does not hold itself alive
		if (Self.IsValid() && Self->Job.IsValid() && Self->Job == WeakJob.Pin())
		{
			Self->TransferDone(bOk, Error);
		}
	};
	if (!Job->Transfer->Start())
	{
		Fail(Job->Transfer->GetError());
		return false;
	}
	return true;
}

void UWLWorldStore::TransferDone(bool bOk, const FString& Error)
{
	if (!bOk)
	{
		Fail(Error);
		return;
	}
	// world.json last: ScanInstalled sees a version folder only once its whole set is there
	if (!WLSaveFile::Write(Job->Offer.Manifest, Job->Folder / TEXT("world.json")))
	{
		Fail(TEXT("cannot write world.json"));
		return;
	}
	const FWLWorld World = Job->Offer.World;
	Job.Reset();
	UE_LOG(LogTemp, Display, TEXT("WL store: %s v%d installed, sha256 of every file checked"), *World.Map, World.Version);
	if (IsMounted(World.Map) && !WLWorldStore::CanRemove(World.Map, LoadedPackage()))
	{
		// The older version is the loaded level: the new one mounts at the next start
		Installed = WLWorlds::ScanInstalled(WLWorlds::InstallRoot());
		UE_LOG(LogTemp, Display, TEXT("WL store: %s is loaded, v%d mounts at the next start"), *World.Map, World.Version);
	}
	else
	{
		// One version per world on disk: the older ones go
		Unmount(World.Map);
		TArray<FString> Versions;
		IFileManager::Get().FindFiles(Versions, *(WLWorlds::InstallRoot() / World.Map / TEXT("*")), false, true);
		for (const FString& Version : Versions)
		{
			if (Version != FString::FromInt(World.Version))
			{
				IFileManager::Get().DeleteDirectory(*(WLWorlds::InstallRoot() / World.Map / Version), false, true);
			}
		}
		Installed = WLWorlds::ScanInstalled(WLWorlds::InstallRoot());
		if (!Mount(World))
		{
			FailedIds.Add(World.Map);
		}
		bListStale = true;
	}
	DevStep();
}

void UWLWorldStore::Fail(const FString& Why)
{
	UE_LOG(LogTemp, Warning, TEXT("WL store: download of %s failed: %s"), *Job->Offer.World.Map, *Why);
	FailedIds.Add(Job->Offer.World.Map);
	// The version folder has no world.json yet (Download refuses an installed version): nothing in it is used
	IFileManager::Get().DeleteDirectory(*Job->Folder, false, true);
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Job->Folder), false, false); // the id folder, if now empty
	Job.Reset();
	DevStep();
}

bool UWLWorldStore::Remove(const FString& Id)
{
	// Only an id that ScanInstalled read (and ParseManifest checked) becomes a path to delete
	if (!Installed.ContainsByPredicate([&](const FWLWorld& W) { return W.Map == Id; })
		|| (Job.IsValid() && Job->Offer.World.Map == Id) || !WLWorldStore::CanRemove(Id, LoadedPackage()))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL store: %s not removed (not installed, downloading or the loaded level)"), *Id);
		return false;
	}
	Unmount(Id);
	IFileManager::Get().DeleteDirectory(*(WLWorlds::InstallRoot() / Id), false, true);
	Installed = WLWorlds::ScanInstalled(WLWorlds::InstallRoot());
	FailedIds.Remove(Id);
	bListStale = true;
	UE_LOG(LogTemp, Display, TEXT("WL store: %s removed"), *Id);
	return true;
}

void UWLWorldStore::DevStep()
{
	if (DevWorld.IsEmpty() || Job.IsValid())
	{
		return;
	}
	const WLWorldStore::EState State = GetState(DevWorld);
	if (bHasIndex && State == WLWorldStore::EState::Download)
	{
		if (Download(DevWorld))
		{
			return;
		}
	}
	const bool bMounted = IsMounted(DevWorld);
	UE_LOG(LogTemp, Display, TEXT("WL store: test of %s: %s, mounted %s"), *DevWorld, WLWorldStore::StateName(State), bMounted ? TEXT("yes") : TEXT("no"));
	// 69.6: -wlworldkeep leaves it installed, so that the next run can ride it
	if (!FParse::Param(FCommandLine::Get(), TEXT("wlworldkeep"))
		&& Installed.ContainsByPredicate([this](const FWLWorld& W) { return W.Map == DevWorld; }))
	{
		Remove(DevWorld);
		UE_LOG(LogTemp, Display, TEXT("WL store: test of %s: after removal %s, folder %s"), *DevWorld, WLWorldStore::StateName(GetState(DevWorld)),
			IFileManager::Get().DirectoryExists(*(WLWorlds::InstallRoot() / DevWorld)) ? TEXT("left") : TEXT("gone"));
	}
	DevWorld.Reset();
	FPlatformMisc::RequestExit(false);
}
