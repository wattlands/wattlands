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
#include <atomic>

THIRD_PARTY_INCLUDES_START
#include <openssl/sha.h>
THIRD_PARTY_INCLUDES_END

// ---- pure part ----

WLWorldStore::FSha256::FSha256()
	: Context(new SHA256_CTX)
{
	SHA256_Init(static_cast<SHA256_CTX*>(Context));
}

WLWorldStore::FSha256::~FSha256()
{
	delete static_cast<SHA256_CTX*>(Context);
}

void WLWorldStore::FSha256::Update(const uint8* Data, int64 Bytes)
{
	SHA256_Update(static_cast<SHA256_CTX*>(Context), Data, size_t(Bytes));
}

FString WLWorldStore::FSha256::FinalHex()
{
	uint8 Digest[SHA256_DIGEST_LENGTH];
	SHA256_Final(Digest, static_cast<SHA256_CTX*>(Context));
	return BytesToHex(Digest, SHA256_DIGEST_LENGTH).ToLower();
}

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

bool WLWorldStore::ValidFileName(const FString& Name)
{
	if (Name.IsEmpty() || Name.Len() > 128 || Name[0] == TEXT('.'))
	{
		return false;
	}
	for (const TCHAR C : Name)
	{
		if (C >= 128 || (!FChar::IsAlnum(C) && C != TEXT('_') && C != TEXT('.') && C != TEXT('-')))
		{
			return false;
		}
	}
	const FString Ext = FPaths::GetExtension(Name);
	return Ext == TEXT("pak") || Ext == TEXT("ucas") || Ext == TEXT("utoc");
}

bool WLWorldStore::ParseFiles(const FJsonObject& Entry, TArray<FFile>& Out, FString& Error)
{
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!Entry.TryGetArrayField(TEXT("files"), List) || List->IsEmpty())
	{
		Error = TEXT("no files");
		return false;
	}
	TArray<FFile> Files;
	int32 Paks = 0;
	for (const TSharedPtr<FJsonValue>& Value : *List)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		FFile File;
		double Size = 0.0;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !(*Object)->HasTypedField<EJson::String>(TEXT("name"))
			|| !(*Object)->HasTypedField<EJson::Number>(TEXT("size")) || !(*Object)->HasTypedField<EJson::String>(TEXT("sha256")))
		{
			Error = TEXT("a file needs name, size and sha256");
			return false;
		}
		(*Object)->TryGetStringField(TEXT("name"), File.Name);
		(*Object)->TryGetNumberField(TEXT("size"), Size);
		(*Object)->TryGetStringField(TEXT("sha256"), File.Sha256);
		if (!ValidFileName(File.Name))
		{
			Error = FString::Printf(TEXT("file name \"%s\" is not a pak set file"), *File.Name);
			return false;
		}
		if (Files.ContainsByPredicate([&](const FFile& F) { return F.Name.Equals(File.Name, ESearchCase::IgnoreCase); }))
		{
			Error = FString::Printf(TEXT("%s listed twice"), *File.Name);
			return false;
		}
		// Written as "inside", so a NaN fails too
		if (!(Size >= 1.0 && Size <= double(MaxFileBytes)) || Size != FMath::FloorToDouble(Size))
		{
			Error = FString::Printf(TEXT("%s: size is not a whole number of bytes up to 16 GB"), *File.Name);
			return false;
		}
		File.Size = int64(Size);
		bool bHex = File.Sha256.Len() == 64;
		for (const TCHAR C : File.Sha256)
		{
			bHex &= (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f'));
		}
		if (!bHex)
		{
			Error = FString::Printf(TEXT("%s: sha256 is not 64 lower-case hex digits"), *File.Name);
			return false;
		}
		Paks += File.Name.EndsWith(TEXT(".pak"));
		Files.Add(MoveTemp(File));
	}
	if (Paks != 1)
	{
		Error = TEXT("a world is one pak set: exactly one .pak");
		return false;
	}
	Out = MoveTemp(Files);
	return true;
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

bool WLWorldStore::FinishFile(const FString& Final, int64 Received, const FString& Sha256, const FFile& Expected, FString& Error)
{
	Error.Reset();
	if (Received != Expected.Size)
	{
		Error = FString::Printf(TEXT("%s: %lld bytes, the index says %lld"), *Expected.Name, Received, Expected.Size);
	}
	else if (!Sha256.Equals(Expected.Sha256, ESearchCase::CaseSensitive))
	{
		Error = FString::Printf(TEXT("%s: sha256 %s, the index says %s"), *Expected.Name, *Sha256, *Expected.Sha256);
	}
	if (!WLSaveFile::Commit(Error.IsEmpty(), Final) && Error.IsEmpty())
	{
		Error = FString::Printf(TEXT("%s: could not be moved into place"), *Expected.Name);
	}
	return Error.IsEmpty();
}

// ---- the store ----

struct UWLWorldStore::FJob
{
	WLWorldStore::FOffer Offer;
	FString Folder;
	FString HttpBase;
	int32 Index = 0;   // file in Offer.Files being fetched
	int64 Done = 0;    // bytes of the files before it
	int64 Total = 0;
	// Written by the HTTP thread while one file streams, read by the game thread once it completed
	TUniquePtr<FArchive> Writer;
	TUniquePtr<WLWorldStore::FSha256> Hash;
	std::atomic<int64> Received { 0 };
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
	Job.Reset(); // a running request completes into a weak pointer and does nothing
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
	// The pak file system exists in a packaged game; an editor build has it only with -UsePaks
	if (!FCoreDelegates::MountPak.IsBound())
	{
		UE_LOG(LogTemp, Warning, TEXT("WL store: %s not mounted: no pak file system (an editor build without -UsePaks)"), *World.Map);
		return false;
	}
	const FString Folder = WLWorlds::InstallRoot() / World.Map / FString::FromInt(World.Version);
	TArray<FString> Names;
	IFileManager::Get().FindFiles(Names, *(Folder / TEXT("*.pak")), true, false);
	TArray<FString> Paks;
	for (const FString& Name : Names)
	{
		// Order 0, below the base's paks: a world adds files, it never replaces one of the base. The pak keeps
		// the mount point it was cooked with (../../../Wattlands/Plugins/Worlds/<Id>/Content/…); its IoStore
		// container (.utoc/.ucas next to it) is mounted with it.
		const FString Path = Folder / Name;
		if (!FCoreDelegates::MountPak.Execute(Path, 0))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL store: %s: %s did not mount"), *World.Map, *Name);
			for (const FString& Done : Paks)
			{
				FCoreDelegates::OnUnmountPak.Execute(Done);
			}
			return false;
		}
		Paks.Add(Path);
	}
	if (Paks.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("WL store: %s: no .pak in %s"), *World.Map, *Folder);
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
	for (const FString& Pak : Mount->Paks)
	{
		if (FCoreDelegates::OnUnmountPak.IsBound())
		{
			FCoreDelegates::OnUnmountPak.Execute(Pak);
		}
	}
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
	return Job.IsValid() && Job->Total > 0 ? float(double(Job->Done + Job->Received.load()) / double(Job->Total)) : 0.f;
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
	Job->HttpBase = WLWorldStore::SourceBase(FCommandLine::Get());
	Job->Folder = WLWorlds::InstallRoot() / Id / FString::FromInt(Offer->World.Version);
	for (const WLWorldStore::FFile& File : Offer->Files)
	{
		Job->Total += File.Size;
	}
	FailedIds.Remove(Id);
	IFileManager::Get().MakeDirectory(*Job->Folder, true);
	UE_LOG(LogTemp, Display, TEXT("WL store: downloading %s v%d, %d files, %lld bytes"), *Id, Offer->World.Version,
		Offer->Files.Num(), Job->Total);
	StartFile();
	return Job.IsValid(); // StartFile fails at once on a full disk, and Fail has dropped the job then
}

void UWLWorldStore::StartFile()
{
	const WLWorldStore::FFile& File = Job->Offer.Files[Job->Index];
	const FString Temp = WLSaveFile::TempPath(Job->Folder / File.Name);
	Job->Writer.Reset(IFileManager::Get().CreateFileWriter(*Temp));
	Job->Hash = MakeUnique<WLWorldStore::FSha256>();
	Job->Received = 0;
	if (!Job->Writer)
	{
		Fail(FString::Printf(TEXT("cannot write %s"), *Temp));
		return;
	}
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(FString::Printf(TEXT("%s/worlds/%s/%d/%s"), *Job->HttpBase, *Job->Offer.World.Map,
		Job->Offer.World.Version, *File.Name));
	Request->SetVerb(TEXT("GET"));
	// No total timeout (the engine's default is none): a big pak may take long. Connect and activity keep
	// their 30 s, so a relay that stops sending ends the request.
	const TSharedPtr<FJob, ESPMode::ThreadSafe> Running = Job;
	const int64 Size = File.Size;
	// On the HTTP thread: straight to disk and into the hash, never the whole file in memory. More bytes than
	// the index says end the request.
	Request->SetResponseBodyReceiveStreamDelegateV2(FHttpRequestStreamDelegateV2::CreateLambda([Running, Size](void* Ptr, int64& Length)
	{
		if (Running->Received.load() + Length > Size)
		{
			Length = 0;
			return;
		}
		Running->Writer->Serialize(Ptr, Length);
		if (Running->Writer->IsError())
		{
			Length = 0;
			return;
		}
		Running->Hash->Update(static_cast<const uint8*>(Ptr), Length);
		Running->Received += Length;
	}));
	TWeakObjectPtr<UWLWorldStore> Self(this);
	Request->OnProcessRequestComplete().BindLambda([Self, Running](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		// A removed or replaced job completes into nothing
		if (Self.IsValid() && Self->Job == Running)
		{
			Self->FileDone(bConnected, Response.IsValid() ? Response->GetResponseCode() : 0);
		}
	});
	Request->ProcessRequest();
}

void UWLWorldStore::FileDone(bool bConnected, int32 Status)
{
	const WLWorldStore::FFile File = Job->Offer.Files[Job->Index];
	const FString Final = Job->Folder / File.Name;
	Job->Writer.Reset(); // closes the file
	const FString Hash = Job->Hash->FinalHex();
	FString Error;
	if (!bConnected || Status != 200)
	{
		WLSaveFile::Commit(false, Final); // drops the temp file
		Fail(FString::Printf(TEXT("%s: HTTP %d"), *File.Name, Status));
		return;
	}
	if (!WLWorldStore::FinishFile(Final, Job->Received.load(), Hash, File, Error))
	{
		Fail(Error);
		return;
	}
	Job->Done += File.Size;
	if (++Job->Index < Job->Offer.Files.Num())
	{
		StartFile();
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
