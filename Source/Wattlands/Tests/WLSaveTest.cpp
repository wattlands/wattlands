#include "WLSaveFile.h"
#include "WLProfile.h"
#include "WLRecords.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// 98.5: every test works in its own folder, never on the player's ini or best times
	FString TestDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("WLSaveTest"), FGuid::NewGuid().ToString());
	}
}

// 98.5: write next to the target and move over it; no temp stays behind, a second write replaces the first
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLSaveAtomicTest, "Wattlands.Save.Atomic",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLSaveAtomicTest::RunTest(const FString& Parameters)
{
	const FString Dir = TestDir();
	const FString Path = FPaths::Combine(Dir, TEXT("file.txt"));
	FString Text;
	TestTrue(TEXT("text written"), WLSaveFile::Write(FString(TEXT("one")), Path));
	TestTrue(TEXT("text reads back"), FFileHelper::LoadFileToString(Text, *Path) && Text == TEXT("one"));
	TestTrue(TEXT("second write"), WLSaveFile::Write(FString(TEXT("two")), Path));
	TestTrue(TEXT("second write replaces the first"), FFileHelper::LoadFileToString(Text, *Path) && Text == TEXT("two"));
	TestFalse(TEXT("no temp left behind"), IFileManager::Get().FileExists(*WLSaveFile::TempPath(Path)));

	const TArray<uint8> Bytes = { 1, 2, 3, 0, 255 };
	TArray<uint8> Read;
	TestTrue(TEXT("bytes written"), WLSaveFile::Write(Bytes, Path));
	TestTrue(TEXT("bytes read back"), FFileHelper::LoadFileToArray(Read, *Path) && Read == Bytes);
	TestFalse(TEXT("a failed write reports false"), WLSaveFile::Commit(false, Path));
	TestTrue(TEXT("a failed write keeps the old file"), FFileHelper::LoadFileToArray(Read, *Path) && Read == Bytes);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 98.5: the profile ini keeps a last-good copy; an ini without the profile section (torn or missing) is
// restored from it, a copy is only taken from an ini that holds the profile
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLSaveProfileBackupTest, "Wattlands.Save.ProfileBackup",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLSaveProfileBackupTest::RunTest(const FString& Parameters)
{
	const FString Dir = TestDir();
	const FString Ini = FPaths::Combine(Dir, TEXT("GameUserSettings.ini"));
	const FString Bak = UWLProfile::BackupPath(Ini);
	const FString Good = TEXT("[/Script/Engine.GameUserSettings]\nbUseVSync=False\n\n[/Script/Wattlands.WLProfile]\nXp=1234\nWattPoints=77\nOwnedGear=bike_a\nOwnedGear=bike_b\n");
	const FString Torn = TEXT("[/Script/Engine.GameUserSettings]\nbUse");

	TestFalse(TEXT("no ini, no backup: nothing to restore"), UWLProfile::NeedsRestore(Ini));
	TestTrue(TEXT("good ini written"), FFileHelper::SaveStringToFile(Good, *Ini));
	TestTrue(TEXT("a good ini is backed up"), UWLProfile::KeepBackup(Ini));
	FString Text;
	TestTrue(TEXT("backup equals the ini"), FFileHelper::LoadFileToString(Text, *Bak) && Text == Good);
	TestFalse(TEXT("a good ini needs no restore"), UWLProfile::NeedsRestore(Ini));

	TestTrue(TEXT("torn ini written"), FFileHelper::SaveStringToFile(Torn, *Ini));
	TestFalse(TEXT("a torn ini is not backed up"), UWLProfile::KeepBackup(Ini));
	TestTrue(TEXT("the backup survives a torn ini"), FFileHelper::LoadFileToString(Text, *Bak) && Text == Good);
	TestTrue(TEXT("a torn ini is restored"), UWLProfile::NeedsRestore(Ini));
	IFileManager::Get().Delete(*Ini);
	TestTrue(TEXT("a missing ini is restored"), UWLProfile::NeedsRestore(Ini));

	// the restore reads the profile from the backup into the object
	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->Xp = 1;
	TestTrue(TEXT("restore runs"), UWLProfile::RestoreFromBackup(*Profile, Ini));
	TestEqual(TEXT("XP from the backup"), Profile->Xp, 1234);
	TestEqual(TEXT("watt points from the backup"), Profile->WattPoints, 77);
	TestEqual(TEXT("array lines from the backup"), Profile->OwnedGear, TArray<FString>{ TEXT("bike_a"), TEXT("bike_b") });
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 98.5: best times are written through a temp file; an unreadable file is moved aside instead of being
// replaced by an empty record set on the next save
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLSaveRecordsTest, "Wattlands.Save.Records",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLSaveRecordsTest::RunTest(const FString& Parameters)
{
	const FString Dir = TestDir();
	const FString Path = FPaths::Combine(Dir, TEXT("WLBestTimes.sav"));
	auto BrokenCount = [&Dir]()
	{
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *FPaths::Combine(Dir, TEXT("WLBestTimes.sav.*.broken")), true, false);
		return Found.Num();
	};

	TestNull(TEXT("missing file: no records"), UWLRecords::LoadFrom(Path));
	TestEqual(TEXT("missing file is nothing to move aside"), BrokenCount(), 0);

	UWLRecords* Records = NewObject<UWLRecords>();
	Records->SegmentBests.Add(TEXT("Jungle/Sprint=42.50"));
	TestTrue(TEXT("records saved"), Records->SaveTo(Path));
	TestFalse(TEXT("no temp left behind"), IFileManager::Get().FileExists(*WLSaveFile::TempPath(Path)));
	const UWLRecords* Loaded = UWLRecords::LoadFrom(Path);
	TestTrue(TEXT("records read back"), Loaded && Loaded->SegmentBests == Records->SegmentBests);

	// an empty file (killed during the old in-place write) is moved aside
	TestTrue(TEXT("empty file written"), FFileHelper::SaveArrayToFile(TArray<uint8>(), *Path));
	TestNull(TEXT("empty file: no records"), UWLRecords::LoadFrom(Path));
	TestFalse(TEXT("empty file no longer at the slot"), IFileManager::Get().FileExists(*Path));
	TestEqual(TEXT("empty file moved aside"), BrokenCount(), 1);

	// a header naming an unknown class (bytes damaged) gives no record set either; the first .broken goes
	// first because both moves fall into the same second and share a name
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	TArray<uint8> Damaged;
	TestTrue(TEXT("records serialized"), UGameplayStatics::SaveGameToMemory(Records, Damaged));
	const FTCHARToUTF8 ClassName(TEXT("WLRecords"));
	bool bRenamed = false;
	for (int32 i = 0; !bRenamed && i + ClassName.Length() <= Damaged.Num(); ++i)
	{
		if (FMemory::Memcmp(Damaged.GetData() + i, ClassName.Get(), ClassName.Length()) == 0)
		{
			Damaged[i + ClassName.Length() - 1] = uint8('z'); // WLRecordz
			bRenamed = true;
		}
	}
	TestTrue(TEXT("class name found in the header"), bRenamed);
	TestTrue(TEXT("damaged save written"), FFileHelper::SaveArrayToFile(Damaged, *Path));
	TestNull(TEXT("unknown class: no records"), UWLRecords::LoadFrom(Path));
	TestFalse(TEXT("unknown class no longer at the slot"), IFileManager::Get().FileExists(*Path));
	TestEqual(TEXT("unknown class moved aside too"), BrokenCount(), 1);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif
