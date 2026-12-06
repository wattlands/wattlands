#pragma once

#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"

// 98.5: write next to the target and move over it. SaveArrayToFile/SaveStringToFile truncate in place, so a
// kill or crash during the write left a torn file; this way the old file or the new one survives.
// ponytail: no fsync before the rename, so a power cut can still leave an empty renamed file on APFS;
// fsync (F_FULLFSYNC) the temp before the move if a power cut ever loses a save.
namespace WLSaveFile
{
	inline FString TempPath(const FString& Path)
	{
		return Path + TEXT(".tmp");
	}

	// Second half of a write into TempPath(Path): move it over the target, or drop it if the write failed
	inline bool Commit(bool bWritten, const FString& Path)
	{
		const FString Temp = TempPath(Path);
		// rename() replaces the target atomically on the Mac. IFileManager::Move deletes the target first,
		// which leaves a moment without any file.
		// ponytail: Windows' MoveFile refuses an existing target and falls back to Move with that gap;
		// MoveFileEx(MOVEFILE_REPLACE_EXISTING) if a Windows build ever loses files there.
		if (bWritten && (FPlatformFileManager::Get().GetPlatformFile().MoveFile(*Path, *Temp)
			|| IFileManager::Get().Move(*Path, *Temp, true, true)))
		{
			return true;
		}
		IFileManager::Get().Delete(*Temp, false, true, true);
		return false;
	}

	inline bool Write(const TArray<uint8>& Bytes, const FString& Path)
	{
		return Commit(FFileHelper::SaveArrayToFile(Bytes, *TempPath(Path)), Path);
	}

	inline bool Write(const FString& Text, const FString& Path)
	{
		return Commit(FFileHelper::SaveStringToFile(Text, *TempPath(Path), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM), Path);
	}
}
