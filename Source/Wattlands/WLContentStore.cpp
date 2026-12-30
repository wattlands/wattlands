#include "WLContentStore.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WLNet.h"
#include "WLSaveFile.h"

// ---- pure part ----

const TCHAR* WLContentStore::StateName(EState State)
{
	switch (State)
	{
	case EState::Download: return TEXT("Download");
	case EState::Downloading: return TEXT("Downloading");
	case EState::Installed: return TEXT("Installed");
	case EState::Update: return TEXT("Update");
	case EState::Failed: return TEXT("Failed");
	default: return TEXT("Unknown");
	}
}

bool WLContentStore::ValidId(const FString& Id)
{
	if (Id.IsEmpty() || Id.Len() > 64 || Id[0] >= 128 || !FChar::IsAlpha(Id[0]))
	{
		return false;
	}
	for (const TCHAR C : Id)
	{
		if (C >= 128 || (!FChar::IsAlnum(C) && C != TEXT('_')))
		{
			return false;
		}
	}
	return true;
}

namespace
{
	bool ParsePackEntry(const FJsonObject& Object, WLContentStore::FPack& Out, FString& Error)
	{
		WLContentStore::FPack Pack;
		double Version = 0.0;
		if (!Object.HasTypedField<EJson::String>(TEXT("id")) || !Object.HasTypedField<EJson::Number>(TEXT("version")))
		{
			Error = TEXT("a pack needs id and version");
			return false;
		}
		Object.TryGetStringField(TEXT("id"), Pack.Id);
		Object.TryGetNumberField(TEXT("version"), Version);
		if (!WLContentStore::ValidId(Pack.Id))
		{
			Error = FString::Printf(TEXT("id \"%s\" is not a pack id"), *Pack.Id);
			return false;
		}
		if (!(Version >= 1.0 && Version <= double(MAX_int32)) || Version != FMath::FloorToDouble(Version))
		{
			Error = FString::Printf(TEXT("%s: version is not a whole number from 1"), *Pack.Id);
			return false;
		}
		Pack.Version = int32(Version);
		// 130.6: optional is true or false when present; a missing field means required
		if (Object.HasField(TEXT("optional"))
			&& (!Object.HasTypedField<EJson::Boolean>(TEXT("optional")) || !Object.TryGetBoolField(TEXT("optional"), Pack.bOptional)))
		{
			Error = FString::Printf(TEXT("%s: optional is not true or false"), *Pack.Id);
			return false;
		}
		if (!WLDownloads::ParseFiles(Object, Pack.Files, Error))
		{
			return false;
		}
		Out = MoveTemp(Pack);
		return true;
	}
}

bool WLContentStore::ParseManifest(const FString& Json, FPack& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Error = TEXT("not a JSON object");
		return false;
	}
	return ParsePackEntry(*Root, Out, Error);
}

bool WLContentStore::ParseIndex(const FString& Json, TArray<FPack>& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()
		|| !Root->TryGetArrayField(TEXT("packs"), List))
	{
		Error = TEXT("no {\"packs\": [...]}");
		return false;
	}
	TArray<FPack> Packs;
	for (const TSharedPtr<FJsonValue>& Value : *List)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		FPack Pack;
		FString Why;
		if (!Value.IsValid() || !Value->TryGetObject(Object))
		{
			Why = TEXT("not an object");
		}
		else if (ParsePackEntry(**Object, Pack, Why))
		{
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Pack.Manifest);
			FJsonSerializer::Serialize(Object->ToSharedRef(), Writer);
			Packs.Add(MoveTemp(Pack));
			continue;
		}
		UE_LOG(LogTemp, Warning, TEXT("WL content: index entry skipped: %s"), *Why);
	}
	Out = MoveTemp(Packs);
	return true;
}

TArray<WLContentStore::FPack> WLContentStore::ScanInstalled(const FString& Root)
{
	TArray<FPack> Found;
	TArray<FString> Files;
	const FString Base = FPaths::ConvertRelativePathToFull(Root);
	IFileManager::Get().FindFilesRecursive(Files, *Base, TEXT("pack.json"), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		// <Root>/<Id>/<version>/pack.json and nothing deeper or shallower
		FString Rel = File;
		if (!FPaths::MakePathRelativeTo(Rel, *(Base / TEXT(""))))
		{
			continue;
		}
		TArray<FString> Parts;
		Rel.ParseIntoArray(Parts, TEXT("/"));
		FString Json;
		FPack Pack;
		FString Error;
		if (Parts.Num() != 3)
		{
			Error = TEXT("not in <Id>/<version>/pack.json");
		}
		else if (!FFileHelper::LoadFileToString(Json, *File))
		{
			Error = TEXT("unreadable");
		}
		else if (ParseManifest(Json, Pack, Error)
			&& (Parts[0] != Pack.Id || Parts[1] != FString::FromInt(Pack.Version)))
		{
			Error = FString::Printf(TEXT("folder %s/%s does not match id %s version %d"), *Parts[0], *Parts[1], *Pack.Id, Pack.Version);
		}
		if (!Error.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("WL content: %s skipped: %s"), *Rel, *Error);
			continue;
		}
		Found.Add(MoveTemp(Pack));
	}
	return Found;
}

FString WLContentStore::InstallRoot()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Content"));
}

FString WLContentStore::SourceBase(const TCHAR* CommandLine)
{
	FString Base;
	if (!FParse::Value(CommandLine, TEXT("wlcontentsource="), Base) || Base.IsEmpty())
	{
		Base = TEXT("https://wattlands.fun");
	}
	Base.RemoveFromEnd(TEXT("/"));
	return Base;
}

FString WLContentStore::RunningBase()
{
	FString Base;
	GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Base, GGameIni);
	return Base;
}

namespace
{
	// The cached index of the running app release: Saved/Content/index-<release>.json
	FString CachePath()
	{
		return WLContentStore::InstallRoot() / FString::Printf(TEXT("index-%s.json"), *WLContentStore::RunningBase());
	}
}

bool WLContentStore::GateEnabled()
{
	const TCHAR* Cmd = FCommandLine::Get();
	if (FParse::Param(Cmd, TEXT("wlnocontentgate")))
	{
		return false;
	}
	if (FParse::Param(Cmd, TEXT("wlcontentgate")))
	{
		return true;
	}
#if WITH_EDITOR
	return false; // an editor run without the flag is on loose Content, there is nothing to fetch
#elif PLATFORM_MAC || PLATFORM_WINDOWS
	// 130.4: [Wattlands.Content] bContentPacks=True in DefaultGame.ini names the package layout (small app +
	// packs, Scripts/package_mac.sh; Windows since 130.7, Scripts/windows.ps1 package)
	bool bPacks = false;
	GConfig->GetBool(TEXT("Wattlands.Content"), TEXT("bContentPacks"), bPacks, GGameIni);
	return bPacks;
#else
	return false;
#endif
}

const TCHAR* WLContentStore::ContentPath()
{
#if PLATFORM_WINDOWS
	return TEXT("/content/windows");
#else
	return TEXT("/content");
#endif
}

const WLContentStore::FPack* WLContentStore::PickOffer(const TArray<FPack>& Offers, const FString& Id)
{
	const FPack* Best = nullptr;
	for (const FPack& Offer : Offers)
	{
		if (Offer.Id == Id && (!Best || Offer.Version > Best->Version))
		{
			Best = &Offer;
		}
	}
	return Best;
}

const WLContentStore::FPack* WLContentStore::PickInstalled(const TArray<FPack>& Installed, const FString& Id)
{
	const FPack* Best = nullptr;
	for (const FPack& Have : Installed)
	{
		if (Have.Id == Id && (!Best || Have.Version > Best->Version))
		{
			Best = &Have;
		}
	}
	return Best;
}

WLContentStore::EState WLContentStore::StateOf(const TArray<FPack>& Offers, const TArray<FPack>& Installed, const FString& Id)
{
	const FPack* Offer = PickOffer(Offers, Id);
	if (const FPack* Have = PickInstalled(Installed, Id))
	{
		return Offer && Offer->Version > Have->Version ? EState::Update : EState::Installed;
	}
	return Offer ? EState::Download : EState::Unknown;
}

bool WLContentStore::AutoDownload(const FPack& Offer, const TArray<FPack>& Installed)
{
	return !Offer.bOptional || PickInstalled(Installed, Offer.Id) != nullptr;
}

int64 WLContentStore::MissingBytes(const TArray<FPack>& Offers, const TArray<FPack>& Installed)
{
	int64 Bytes = 0;
	TArray<FString> Ids;
	for (const FPack& Offer : Offers)
	{
		Ids.AddUnique(Offer.Id);
	}
	for (const FString& Id : Ids)
	{
		const FPack* Offer = PickOffer(Offers, Id);
		const FPack* Have = PickInstalled(Installed, Id);
		if (Offer && (!Have || Offer->Version > Have->Version) && AutoDownload(*Offer, Installed))
		{
			for (const FFile& File : Offer->Files)
			{
				Bytes += File.Size;
			}
		}
	}
	return Bytes;
}

// ---- the store ----

void UWLContentStore::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// 130.3: the last index of this app release lets an offline start pass the gate; FetchIndex still asks the
	// network for a newer one
	FString Cached;
	if (FFileHelper::LoadFileToString(Cached, *CachePath()))
	{
		TArray<WLContentStore::FPack> Got;
		FString Error;
		if (WLContentStore::ParseIndex(Cached, Got, Error))
		{
			Offers = MoveTemp(Got);
			bHasIndex = true;
			bOffersFromCache = true;
			UE_LOG(LogTemp, Display, TEXT("WL content: cached index: %d packs"), Offers.Num());
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("WL content: cached index unreadable: %s"), *Error);
		}
	}
	ScanAndMount();
}

void UWLContentStore::Deinitialize()
{
	if (Job.IsValid() && Job->Transfer.IsValid())
	{
		Job->Transfer->Cancel(); // stops the request; its callback finds no store and the temp file is dropped
	}
	Job.Reset();
	Super::Deinitialize();
}

void UWLContentStore::ScanAndMount()
{
	Installed = WLContentStore::ScanInstalled(WLContentStore::InstallRoot());
	TSet<FString> Ids;
	for (const WLContentStore::FPack& Pack : Installed)
	{
		Ids.Add(Pack.Id);
	}
	for (const FString& Id : Ids)
	{
		if (IsMounted(Id))
		{
			continue;
		}
		if (const WLContentStore::FPack* Pack = WLContentStore::PickInstalled(Installed, Id))
		{
			if (Mount(*Pack))
			{
				// One version per pack on disk: older ones go once the newest is mounted (none of them is mounted)
				TArray<FString> Versions;
				IFileManager::Get().FindFiles(Versions, *(WLContentStore::InstallRoot() / Id / TEXT("*")), false, true);
				for (const FString& Version : Versions)
				{
					if (Version != FString::FromInt(Pack->Version))
					{
						IFileManager::Get().DeleteDirectory(*(WLContentStore::InstallRoot() / Id / Version), false, true);
					}
				}
				Installed = WLContentStore::ScanInstalled(WLContentStore::InstallRoot());
			}
			else
			{
				FailedIds.Add(Id);
			}
		}
	}
}

bool UWLContentStore::Mount(const WLContentStore::FPack& Pack)
{
	const FString Folder = WLContentStore::InstallRoot() / Pack.Id / FString::FromInt(Pack.Version);
	// The chunk keeps the /Game/ paths of the base cook, so no mount point has to be registered. The container's
	// shader archive, if it has one, mounts with it. No AssetRegistry merge: the runtime AssetRegistry.bin of
	// chunk 0 lists the packages of all chunks, and the clean-profile run (130.5, Saved/PacksProof/) loaded City
	// and text-path assets (people, vehicles, traffic signs) from packs without one.
	TArray<FString> Paks;
	FString Why;
	if (!WLDownloads::MountPakSet(Folder, Paks, Why))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL content: %s not mounted: %s"), *Pack.Id, *Why);
		return false;
	}
	MountedPaks.Add(Pack.Id, Paks);
	FailedIds.Remove(Pack.Id);
	UE_LOG(LogTemp, Display, TEXT("WL content: %s v%d mounted (%d pak)"), *Pack.Id, Pack.Version, Paks.Num());
	return true;
}

void UWLContentStore::FetchIndex()
{
	const FString Base = WLContentStore::SourceBase(FCommandLine::Get());
	// The index carries the sha256 every file is checked against; a forged index makes any file pass. So the
	// index travels the way a password does: TLS, or a server on this machine.
	if (bIndexPending)
	{
		return; // one request at a time
	}
	if (!WLNet::PasswordAllowed(Base))
	{
		bIndexFailed = true;
		UE_LOG(LogTemp, Warning, TEXT("WL content: no index from another machine without TLS (-wlcontentsource=https://…)"));
		return;
	}
	bIndexPending = true;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Base + FString(WLContentStore::ContentPath()) + TEXT("/index.json"));
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(WLNet::HttpTimeoutS);
	TWeakObjectPtr<UWLContentStore> Self(this);
	Request->OnProcessRequestComplete().BindLambda([Self, Base](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!Self.IsValid())
		{
			return;
		}
		Self->bIndexPending = false;
		FString Error = TEXT("no answer");
		TArray<WLContentStore::FPack> Got;
		// A redirect must not lead the index off TLS either
		if (bConnected && Response.IsValid() && Response->GetResponseCode() == 200
			&& (Response->GetEffectiveURL().IsEmpty() || WLNet::PasswordAllowed(Response->GetEffectiveURL()))
			&& WLContentStore::ParseIndex(Response->GetContentAsString(), Got, Error))
		{
			Self->Offers = MoveTemp(Got);
			Self->bHasIndex = true;
			Self->bOffersFromCache = false;
			Self->bIndexFailed = false;
			Self->FailedIds.Reset(); // a fresh index starts the attempts anew
			IFileManager::Get().MakeDirectory(*WLContentStore::InstallRoot(), true);
			const FString Cache = CachePath();
			if (WLSaveFile::Write(Response->GetContentAsString(), Cache))
			{
				// Only the running release's cache stays
				TArray<FString> Old;
				IFileManager::Get().FindFiles(Old, *(WLContentStore::InstallRoot() / TEXT("index-*.json")), false, false);
				for (const FString& Name : Old)
				{
					if (Name != FPaths::GetCleanFilename(Cache))
					{
						IFileManager::Get().Delete(*(WLContentStore::InstallRoot() / Name), false, true, true);
					}
				}
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("WL content: cannot write the cached index"));
			}
			UE_LOG(LogTemp, Display, TEXT("WL content: index of %s: %d packs"), *Base, Self->Offers.Num());
		}
		else if (Self->bHasIndex)
		{
			// Offline start: the cached index says what is installed; no update check this time
			Self->bIndexFailed = false;
			UE_LOG(LogTemp, Display, TEXT("WL content: index of %s failed (%s), using the cached index"), *Base, *Error);
		}
		else
		{
			Self->bIndexFailed = true;
			UE_LOG(LogTemp, Warning, TEXT("WL content: index of %s failed: %s (HTTP %d)"), *Base, *Error,
				Response.IsValid() ? Response->GetResponseCode() : 0);
		}
	});
	if (!Request->ProcessRequest())
	{
		// No request started: answer like a failed one, so the gate is not left waiting
		Request->OnProcessRequestComplete().ExecuteIfBound(Request, nullptr, false);
	}
}

WLContentStore::EState UWLContentStore::GetState(const FString& Id) const
{
	if (Job.IsValid() && Job->Pack.Id == Id)
	{
		return WLContentStore::EState::Downloading;
	}
	const WLContentStore::EState State = WLContentStore::StateOf(Offers, Installed, Id);
	// A working mounted version stays usable after a failed download or update; Download() tries again
	if (FailedIds.Contains(Id) && !(IsMounted(Id) && (State == WLContentStore::EState::Installed || State == WLContentStore::EState::Update)))
	{
		return WLContentStore::EState::Failed;
	}
	// Installed but not mounted (an editor build without -UsePaks, a broken pak): not usable
	if ((State == WLContentStore::EState::Installed || State == WLContentStore::EState::Update) && !IsMounted(Id))
	{
		return WLContentStore::EState::Failed;
	}
	return State;
}

float UWLContentStore::GetProgress() const
{
	return Job.IsValid() && Job->Transfer.IsValid() ? Job->Transfer->GetProgress() : 0.f;
}

int64 UWLContentStore::GetRunningBytes() const
{
	return Job.IsValid() && Job->Transfer.IsValid() ? Job->Transfer->GetDone() : 0;
}

int64 UWLContentStore::GetMissingBytes() const
{
	return WLContentStore::MissingBytes(Offers, Installed);
}

bool UWLContentStore::Download(const FString& Id)
{
	const WLContentStore::FPack* Offer = WLContentStore::PickOffer(Offers, Id);
	const WLContentStore::FPack* Have = WLContentStore::PickInstalled(Installed, Id);
	if (Job.IsValid() || !Offer)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL content: %s not downloaded: %s"), *Id, Job.IsValid() ? TEXT("another download runs") : TEXT("no offer"));
		return false;
	}
	if (Have && Have->Version >= Offer->Version)
	{
		// Already installed: a failed mount is retried here, there is nothing to download
		if (!IsMounted(Id))
		{
			FailedIds.Remove(Id);
			if (Mount(*Have))
			{
				return true;
			}
			FailedIds.Add(Id);
		}
		UE_LOG(LogTemp, Warning, TEXT("WL content: %s not downloaded: already installed"), *Id);
		return false;
	}
	Job = MakeShared<FJob, ESPMode::ThreadSafe>();
	Job->Pack = *Offer;
	Job->Folder = WLContentStore::InstallRoot() / Id / FString::FromInt(Offer->Version);
	const FString HttpBase = WLContentStore::SourceBase(FCommandLine::Get());
	TArray<FString> Urls;
	for (const WLContentStore::FFile& File : Offer->Files)
	{
		Urls.Add(FString::Printf(TEXT("%s%s/%s/%d/%s"), *HttpBase, WLContentStore::ContentPath(), *Id, Offer->Version, *File.Name));
	}
	Job->Transfer = MakeShared<WLDownloads::FJob, ESPMode::ThreadSafe>(Job->Folder, Offer->Files, MoveTemp(Urls));
	FailedIds.Remove(Id);
	IFileManager::Get().MakeDirectory(*Job->Folder, true);
	UE_LOG(LogTemp, Display, TEXT("WL content: downloading %s v%d, %d files, %lld bytes"), *Id, Offer->Version,
		Offer->Files.Num(), Job->Transfer->GetTotal());
	TWeakObjectPtr<UWLContentStore> Self(this);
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

void UWLContentStore::TransferDone(bool bOk, const FString& Error)
{
	if (!bOk)
	{
		Fail(Error);
		return;
	}
	// pack.json last: ScanInstalled sees a version folder only once its whole set is there
	if (!WLSaveFile::Write(Job->Pack.Manifest, Job->Folder / TEXT("pack.json")))
	{
		Fail(TEXT("cannot write pack.json"));
		return;
	}
	const WLContentStore::FPack Pack = Job->Pack;
	Job.Reset();
	UE_LOG(LogTemp, Display, TEXT("WL content: %s v%d installed, sha256 of every file checked"), *Pack.Id, Pack.Version);
	Installed = WLContentStore::ScanInstalled(WLContentStore::InstallRoot());
	if (IsMounted(Pack.Id))
	{
		// The older version is mounted already: the new one mounts at the next start (no unmount under a loaded
		// base, and the mounted version's folder stays until then)
		UE_LOG(LogTemp, Display, TEXT("WL content: %s is mounted, v%d mounts at the next start"), *Pack.Id, Pack.Version);
		return;
	}
	if (!Mount(Pack))
	{
		FailedIds.Add(Pack.Id);
		return;
	}
	// One version per pack on disk: older ones go (none of them is mounted)
	TArray<FString> Versions;
	IFileManager::Get().FindFiles(Versions, *(WLContentStore::InstallRoot() / Pack.Id / TEXT("*")), false, true);
	for (const FString& Version : Versions)
	{
		if (Version != FString::FromInt(Pack.Version))
		{
			IFileManager::Get().DeleteDirectory(*(WLContentStore::InstallRoot() / Pack.Id / Version), false, true);
		}
	}
	Installed = WLContentStore::ScanInstalled(WLContentStore::InstallRoot());
}

void UWLContentStore::Fail(const FString& Why)
{
	UE_LOG(LogTemp, Warning, TEXT("WL content: download of %s failed: %s"), *Job->Pack.Id, *Why);
	FailedIds.Add(Job->Pack.Id);
	// The version folder has no pack.json yet (Download refuses an installed version): nothing in it is used
	IFileManager::Get().DeleteDirectory(*Job->Folder, false, true);
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Job->Folder), false, false); // the id folder, if now empty
	Job.Reset();
}
