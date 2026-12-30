#pragma once

#include "CoreMinimal.h"
#include "Serialization/Archive.h"
#include <atomic>

class FJsonObject;
class IHttpRequest;

// 130.2: shared by the two download stores (worlds, 69.4; content packs, 130.2): the file list of a pak set,
// its size and sha256 check, the streaming download of one pak set into a folder and mounting it. The stores
// add their manifests, states, install roots and mount points.
namespace WLDownloads
{
	// One file of a pak set, as the index lists it
	struct FFile
	{
		FString Name;
		int64 Size = 0;
		FString Sha256; // lower-case hex
	};

	// A file name inside <Id>/<version>/: ASCII letters, digits, _ . -, not starting with a dot, at most 128
	// characters, a pak set extension (.pak, .ucas, .utoc). It becomes a path, so nothing else gets through.
	bool ValidFileName(const FString& Name);

	// The files of one index entry: valid names, each once, sizes from 1 byte to MaxFileBytes, a sha256 of 64
	// hex digits, exactly one .pak
	constexpr int64 MaxFileBytes = 16ll << 30;
	bool ParseFiles(const FJsonObject& Entry, TArray<FFile>& Out, FString& Error);

	// Second half of a downloaded file: it went to WLSaveFile::TempPath(Final); it replaces Final only with the
	// expected size and hash, otherwise it is deleted. Error says what did not match.
	bool FinishFile(const FString& Final, int64 Received, const FString& Sha256, const FFile& Expected, FString& Error);

	// SHA-256 in pieces (OpenSSL from the engine), for a download that never sits in memory whole
	class FSha256
	{
	public:
		FSha256();
		~FSha256();
		void Update(const uint8* Data, int64 Bytes);
		FString FinalHex(); // lower-case hex; the hasher is spent afterwards
	private:
		void* Context = nullptr;
	};

	// One pak set on its way into Folder: fetches Urls[i] into Folder/Files[i].Name one after another (on the
	// HTTP thread straight to disk and into the hash, never the whole file in memory), checks size and sha256
	// and renames each file into place. Start() returns false when the first file cannot be opened (Error says
	// why); failures later call OnFinished(false, Error) on the game thread, a complete set calls
	// OnFinished(true, empty). The caller keeps the job alive; dropping it without Cancel() lets the request
	// finish the remaining files (no manifest is written, so the folder is never taken as installed).
	class FJob : public TSharedFromThis<FJob, ESPMode::ThreadSafe>
	{
	public:
		FJob(const FString& InFolder, TArray<FFile> InFiles, TArray<FString> InUrls);
		bool Start();
		void Cancel(); // stops a running request; the current temp file is dropped, finished files stay in Folder
		int64 GetTotal() const { return Total; }
		int64 GetDone() const { return Done + Received.load(); }
		float GetProgress() const;
		const FString& GetError() const { return Error; }
		TFunction<void(bool bOk, const FString& Error)> OnFinished;

	private:
		bool StartFile();
		void FileDone(bool bConnected, int32 Status);
		void Fail(const FString& Why);

		FString Folder;
		TArray<FFile> Files;
		TArray<FString> Urls;
		FString Error;
		int32 Index = 0;
		int64 Done = 0;
		int64 Total = 0;
		TWeakPtr<IHttpRequest, ESPMode::ThreadSafe> CurrentRequest;
		TUniquePtr<FArchive> Writer;
		TUniquePtr<FSha256> Hash;
		std::atomic<int64> Received { 0 };
		std::atomic<bool> Cancelled { false };
	};

	// Mounts every .pak of Folder (each with its IoStore container next to it) at order 0, below the base's
	// paks: a set adds files, it never replaces one of the app. Returns the mounted pak paths; on failure it
	// unmounts what it mounted and fills Error. An empty folder or no pak file system fails too.
	bool MountPakSet(const FString& Folder, TArray<FString>& OutPaks, FString& Error);
	void UnmountPakSet(const TArray<FString>& Paks);
}
