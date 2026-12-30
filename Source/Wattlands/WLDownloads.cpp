#include "WLDownloads.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "WLSaveFile.h"

THIRD_PARTY_INCLUDES_START
#include <openssl/sha.h>
THIRD_PARTY_INCLUDES_END

WLDownloads::FSha256::FSha256()
	: Context(new SHA256_CTX)
{
	SHA256_Init(static_cast<SHA256_CTX*>(Context));
}

WLDownloads::FSha256::~FSha256()
{
	delete static_cast<SHA256_CTX*>(Context);
}

void WLDownloads::FSha256::Update(const uint8* Data, int64 Bytes)
{
	SHA256_Update(static_cast<SHA256_CTX*>(Context), Data, size_t(Bytes));
}

FString WLDownloads::FSha256::FinalHex()
{
	uint8 Digest[SHA256_DIGEST_LENGTH];
	SHA256_Final(Digest, static_cast<SHA256_CTX*>(Context));
	return BytesToHex(Digest, SHA256_DIGEST_LENGTH).ToLower();
}

bool WLDownloads::ValidFileName(const FString& Name)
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

bool WLDownloads::ParseFiles(const FJsonObject& Entry, TArray<FFile>& Out, FString& Error)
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
		Error = TEXT("a pak set is exactly one .pak");
		return false;
	}
	Out = MoveTemp(Files);
	return true;
}

bool WLDownloads::FinishFile(const FString& Final, int64 Received, const FString& Sha256, const FFile& Expected, FString& Error)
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

// ---- the streaming job ----

WLDownloads::FJob::FJob(const FString& InFolder, TArray<FFile> InFiles, TArray<FString> InUrls)
	: Folder(InFolder)
	, Files(MoveTemp(InFiles))
	, Urls(MoveTemp(InUrls))
{
	check(Files.Num() == Urls.Num());
	for (const FFile& File : Files)
	{
		Total += File.Size;
	}
}

float WLDownloads::FJob::GetProgress() const
{
	return Total > 0 ? float(double(GetDone()) / double(Total)) : 0.f;
}

bool WLDownloads::FJob::Start()
{
	return StartFile();
}

void WLDownloads::FJob::Cancel()
{
	Cancelled = true;
	if (const TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request = CurrentRequest.Pin())
	{
		Request->CancelRequest();
	}
}

bool WLDownloads::FJob::StartFile()
{
	const FFile& File = Files[Index];
	const FString Temp = WLSaveFile::TempPath(Folder / File.Name);
	Writer.Reset(IFileManager::Get().CreateFileWriter(*Temp));
	Hash = MakeUnique<FSha256>();
	Received = 0;
	if (!Writer)
	{
		Error = FString::Printf(TEXT("cannot write %s"), *Temp);
		return false;
	}
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	CurrentRequest = Request;
	Request->SetURL(Urls[Index]);
	Request->SetVerb(TEXT("GET"));
	// No total timeout (the engine's default is none): a big pak may take long. Connect and activity keep
	// their 30 s, so a server that stops sending ends the request.
	const TSharedRef<FJob, ESPMode::ThreadSafe> Running = AsShared();
	const int64 Size = File.Size;
	// On the HTTP thread: straight to disk and into the hash, never the whole file in memory. More bytes than
	// the index says end the request.
	Request->SetResponseBodyReceiveStreamDelegateV2(FHttpRequestStreamDelegateV2::CreateLambda([Running, Size](void* Ptr, int64& Length)
	{
		if (Running->Cancelled.load() || Running->Received.load() + Length > Size)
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
	// The request keeps the job alive until it completes; a store that dropped its pointer gets nothing
	Request->OnProcessRequestComplete().BindLambda([Running](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		Running->FileDone(bConnected, Response.IsValid() ? Response->GetResponseCode() : 0);
	});
	Request->ProcessRequest();
	return true;
}

void WLDownloads::FJob::FileDone(bool bConnected, int32 Status)
{
	const FFile File = Files[Index];
	const FString Final = Folder / File.Name;
	CurrentRequest.Reset();
	Writer.Reset(); // closes the file
	if (Cancelled.load())
	{
		WLSaveFile::Commit(false, Final); // drops the temp file, no OnFinished: the caller is gone
		return;
	}
	const FString Sha = Hash->FinalHex();
	if (!bConnected || Status != 200)
	{
		WLSaveFile::Commit(false, Final); // drops the temp file
		Fail(FString::Printf(TEXT("%s: HTTP %d"), *File.Name, Status));
		return;
	}
	FString Why;
	if (!FinishFile(Final, Received.load(), Sha, File, Why))
	{
		Fail(Why);
		return;
	}
	Done += File.Size;
	if (++Index < Files.Num())
	{
		if (!StartFile())
		{
			const FString StartWhy = Error;
			Fail(StartWhy);
		}
		return;
	}
	if (OnFinished)
	{
		OnFinished(true, FString());
	}
}

void WLDownloads::FJob::Fail(const FString& Why)
{
	Error = Why;
	if (OnFinished)
	{
		OnFinished(false, Error);
	}
}

// ---- mounting ----

bool WLDownloads::MountPakSet(const FString& Folder, TArray<FString>& OutPaks, FString& Error)
{
	OutPaks.Reset();
	Error.Reset();
	// The pak file system exists in a packaged game; an editor build has it only with -UsePaks
	if (!FCoreDelegates::MountPak.IsBound())
	{
		Error = TEXT("no pak file system (an editor build without -UsePaks)");
		return false;
	}
	TArray<FString> Names;
	IFileManager::Get().FindFiles(Names, *(Folder / TEXT("*.pak")), true, false);
	for (const FString& Name : Names)
	{
		const FString Path = Folder / Name;
		if (!FCoreDelegates::MountPak.Execute(Path, 0))
		{
			Error = FString::Printf(TEXT("%s did not mount"), *Name);
			UnmountPakSet(OutPaks);
			OutPaks.Reset();
			return false;
		}
		OutPaks.Add(Path);
	}
	if (OutPaks.IsEmpty())
	{
		Error = FString::Printf(TEXT("no .pak in %s"), *Folder);
		return false;
	}
	return true;
}

void WLDownloads::UnmountPakSet(const TArray<FString>& Paks)
{
	for (const FString& Pak : Paks)
	{
		if (FCoreDelegates::OnUnmountPak.IsBound())
		{
			FCoreDelegates::OnUnmountPak.Execute(Pak);
		}
	}
}
