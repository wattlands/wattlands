#include "WLProfile.h"
#include "WLHudStyle.h"
#include "WLBadges.h"
#include "WLDayNight.h"
#include "WLGear.h"
#include "WLLife.h"
#include "WLRace.h"
#include "WLSaveFile.h"
#include "WLSeason.h"
#include "WLWeather.h"
#include "WLUpdate.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"

UWLProfile::UWLProfile()
{
	// 50.1: a fresh profile and every mode the ini does not name start with the mode's standard set
	for (int32 Mode = 0; Mode < WLHudElements::NumModes; ++Mode)
	{
		HudShown[Mode] = WLHudElements::DefaultMask(EWLHudMode(Mode));
	}
}

namespace
{
	bool HasProfileSection(const FString& Ini)
	{
		FString Text;
		return FFileHelper::LoadFileToString(Text, *Ini)
			&& Text.Contains(TEXT("[") + UWLProfile::StaticClass()->GetPathName() + TEXT("]"));
	}
}

FString UWLProfile::IniPath()
{
	return GGameUserSettingsIni;
}

FString UWLProfile::BackupPath(const FString& Ini)
{
	return Ini + TEXT(".bak");
}

void UWLProfile::SaveConfig()
{
	Super::SaveConfig();
	KeepBackup(IniPath());
}

bool UWLProfile::KeepBackup(const FString& Ini)
{
	// only a complete ini becomes the backup: a write that went wrong must not replace the last good copy
	if (!HasProfileSection(Ini))
	{
		return false;
	}
	const FString Bak = BackupPath(Ini);
	return WLSaveFile::Commit(IFileManager::Get().Copy(*WLSaveFile::TempPath(Bak), *Ini) == COPY_OK, Bak);
}

bool UWLProfile::NeedsRestore(const FString& Ini)
{
	// ponytail: an ini torn inside the profile section keeps its first keys and is not detected; an end
	// marker or checksum if that ever happens
	return !HasProfileSection(Ini) && HasProfileSection(BackupPath(Ini));
}

bool UWLProfile::RestoreFromBackup(UWLProfile& Profile, const FString& Ini)
{
	if (!NeedsRestore(Ini))
	{
		return false;
	}
	// ponytail: only the profile comes back; engine sections of a lost ini (window, scalability) start at
	// their defaults
	// 116.1: UE 5.9 looks the file up in GConfig under the path given here for every property; a relative
	// path misses the entry (keyed by the normalized path) and can read another cached file instead
	Profile.LoadConfig(nullptr, *FConfigCacheIni::NormalizeConfigIniPath(BackupPath(Ini)));
	UE_LOG(LogTemp, Warning, TEXT("WL profile: %s has no profile, restored from %s"), *Ini, *BackupPath(Ini));
	return true;
}

UWLProfile& UWLProfile::Get()
{
	UWLProfile* Profile = GetMutableDefault<UWLProfile>();
	static bool bLoaded = false;
	if (!bLoaded)
	{
		bLoaded = true;
		// 98.5: the ini lost the profile (crash while writing): take it from the last good copy and write it back
		if (RestoreFromBackup(*Profile, IniPath()))
		{
			Profile->SaveConfig();
		}
		const TCHAR* Cmd = FCommandLine::Get();
		bool bChanged = FParse::Value(Cmd, TEXT("wlweight="), Profile->WeightKg);
		bChanged |= FParse::Value(Cmd, TEXT("wlheight="), Profile->HeightCm);
		bChanged |= FParse::Value(Cmd, TEXT("wlftp="), Profile->FtpW);
		bChanged |= FParse::Value(Cmd, TEXT("wlmaxhr="), Profile->MaxHeartRate);
		bChanged |= FParse::Value(Cmd, TEXT("wldifficulty="), Profile->TrainerDifficultyPct);
		bChanged |= FParse::Value(Cmd, TEXT("wlxp="), Profile->Xp); // for screenshots and testing a level
		bChanged |= FParse::Value(Cmd, TEXT("wlunits="), Profile->Units);
		bChanged |= FParse::Value(Cmd, TEXT("wllang="), Profile->Language);
		// 50.1: -wlhud=0/1 stays the abbreviation of the old scope and sets the masks for this run;
		// 2 ("off") is only the main switch and leaves the chosen elements as they are
		int32 HudArg = INDEX_NONE;
		if (FParse::Value(Cmd, TEXT("wlhud="), HudArg))
		{
			Profile->HudMode = HudArg;
			WLHudElements::ApplyAbbreviation(HudArg, Profile->HudShown);
		}
		bChanged |= HudArg != INDEX_NONE;
		// 50.3: -wlhudmask=<bits> shows any combination in every mode for this run; it stays out of the
		// stored profile (HudShown is a config field, the next save would write it back)
		int32 MaskArg = INDEX_NONE;
		if (FParse::Value(Cmd, TEXT("wlhudmask="), MaskArg))
		{
			Profile->DevHudMask = int32(WLHudElements::Clean(uint16(MaskArg)));
		}
		bChanged |= FParse::Value(Cmd, TEXT("wlhudstyle="), Profile->HudStyle);
		// 30.1: the currency had another key before its rename; taken over once, SaveConfig no longer
		// writes the old key
		const FString Section = Profile->GetClass()->GetPathName();
		const FString File = Profile->GetClass()->GetConfigName();
		int32 OldPoints = 0;
		if (GConfig->GetInt(*Section, TEXT("Drops"), OldPoints, File))
		{
			Profile->WattPoints = FMath::Max(Profile->WattPoints, OldPoints);
			GConfig->RemoveKey(*Section, TEXT("Drops"), File);
			bChanged = true;
		}
		Profile->Clamp();
		if (bChanged)
		{
			Profile->SaveConfig();
		}
	}
	return *Profile;
}

namespace
{
	// XP it takes to level up from level n; level 100 is the end
	int32 XpNeed(int32 Level)
	{
		return Level < 100 ? 200 + 20 * (Level - 1) : 0;
	}
}

namespace
{
	// Level for an XP number and the remainder since the last level-up
	int32 LevelFor(int32 Total, int32& OutRest)
	{
		int32 Level = 1;
		for (OutRest = Total; Level < 100 && OutRest >= XpNeed(Level); ++Level)
		{
			OutRest -= XpNeed(Level);
		}
		return Level;
	}
}

int32 UWLProfile::Level() const
{
	int32 Rest;
	return LevelFor(Xp, Rest);
}

int32 UWLProfile::XpInLevel() const
{
	int32 Rest;
	LevelFor(Xp, Rest);
	return Rest;
}

int32 UWLProfile::XpForNextLevel() const
{
	return XpNeed(Level());
}

void UWLProfile::AddXp(int32 Amount)
{
	Xp = FMath::Max(0, Xp + Amount);
	Clamp();
}

void UWLProfile::AddWattPoints(int32 Amount)
{
	// int64 so a manipulated ini does not overflow at the upper bound
	WattPoints = static_cast<int32>(FMath::Clamp<int64>(static_cast<int64>(WattPoints) + Amount, 0, TNumericLimits<int32>::Max()));
}

int32 UWLProfile::WattPointsForKm(int32 Km, float AvgW, float FtpW, float ClimbM)
{
	return FMath::RoundToInt(Km * (10.f + 20.f * FMath::Clamp(AvgW / FMath::Max(FtpW, 1.f), 0.f, 2.f)))
		+ FMath::RoundToInt(ClimbM);
}

bool UWLProfile::HasBadge(const FString& Id) const
{
	return Badges.Contains(Id);
}

bool UWLProfile::AwardBadge(const FString& Id)
{
	if (HasBadge(Id) || (!WLBadges::Find(Id) && !WLBadges::IsRoute(Id)))
	{
		return false;
	}
	Badges.Add(Id);
	return true;
}

int32 UWLProfile::BadgeCount() const
{
	return Badges.Num(); // catalog achievements plus route badges
}

bool UWLProfile::HasRide(const FString& Key) const
{
	return RidesDone.Contains(Key);
}

bool UWLProfile::MarkRide(const FString& Key)
{
	if (HasRide(Key))
	{
		return false;
	}
	RidesDone.Add(Key);
	return true;
}

bool UWLProfile::Owns(const FString& Id) const
{
	return OwnedGear.Contains(Id);
}

void UWLProfile::Buy(const FWLGearItem& Item)
{
	if (Owns(Item.Id) || WattPoints < Item.Price)
	{
		return;
	}
	WattPoints -= Item.Price;
	OwnedGear.Add(Item.Id);
	Equip(Item.Id);
}

void UWLProfile::Equip(const FString& Id)
{
	const FWLGearItem* Item = WLGear::Find(Id);
	if (!Item || !Owns(Id))
	{
		return;
	}
	switch (Item->Slot)
	{
	case EWLGearSlot::Frame: EquippedBike = Id; break;
	case EWLGearSlot::Wheels: EquippedWheels = Id; break;
	case EWLGearSlot::Jersey: EquippedKit = Id; break;
	case EWLGearSlot::Helmet: EquippedHelmet = Id; break;
	case EWLGearSlot::Glasses: EquippedGlasses = Id; break;
	default: EquippedShoes = Id; break;
	}
	RefreshGear();
}

FString& UWLProfile::EquippedSlot(EWLGearSlot Slot)
{
	switch (Slot)
	{
	case EWLGearSlot::Frame: return EquippedBike;
	case EWLGearSlot::Wheels: return EquippedWheels;
	case EWLGearSlot::Jersey: return EquippedKit;
	case EWLGearSlot::Helmet: return EquippedHelmet;
	case EWLGearSlot::Glasses: return EquippedGlasses;
	default: return EquippedShoes;
	}
}

FLinearColor UWLProfile::EquippedColor(EWLGearSlot Slot) const
{
	if (const FWLGearItem* Item = WLGear::Find(EquippedId(Slot)); Item && Item->Slot == Slot)
	{
		return Item->Color;
	}
	return WLGear::Default(Slot).Color;
}

void UWLProfile::RefreshGear()
{
	const FWLGearItem* Frame = WLGear::Find(EquippedBike);
	const FWLGearItem* Wheels = WLGear::Find(EquippedWheels);
	const bool bFrame = Frame && Frame->Slot == EWLGearSlot::Frame;
	const bool bWheels = Wheels && Wheels->Slot == EWLGearSlot::Wheels;
	BikeKg = (bFrame ? Frame->Kg : WLGear::Default(EWLGearSlot::Frame).Kg)
		+ (bWheels ? Wheels->Kg : WLGear::Default(EWLGearSlot::Wheels).Kg);
	Aero = (bFrame ? Frame->Aero : WLGear::Default(EWLGearSlot::Frame).Aero)
		* (bWheels ? Wheels->Aero : WLGear::Default(EWLGearSlot::Wheels).Aero);
}

void UWLProfile::Clamp()
{
	// Even NaN (e.g. "WeightKg=nan" in the ini) becomes a boundary value, see test
	WeightKg = FMath::Clamp(WeightKg, 30.f, 200.f);
	HeightCm = FMath::Clamp(HeightCm, 120.f, 220.f);
	FtpW = FMath::Clamp(FtpW, 50.f, 600.f);
	MaxHeartRate = FMath::Clamp(MaxHeartRate, 120.f, 220.f);
	TrainerDifficultyPct = FMath::Clamp(TrainerDifficultyPct, 0.f, 100.f);
	RaceBots = FMath::Clamp(RaceBots, 1, FWLRace::MaxBots);
	RaceStrengthWkg = FMath::Clamp(RaceStrengthWkg, FWLRace::MinBotWkg, FWLRace::MaxBotWkg);
	// 116,820 XP in total up to level 100; more does not gain another level
	Xp = FMath::Clamp(Xp, 0, 116820);
	WattPoints = FMath::Max(WattPoints, 0);
	TotalKm = FMath::Max(TotalKm, 0);
	Koms = FMath::Max(Koms, 0);
	PlanDone = FMath::Max(PlanDone, 0);
	Units = FMath::Clamp(Units, 0, 1);
	Language = FMath::Clamp(Language, 0, 1);
	HudMode = FMath::Clamp(HudMode, 0, 2);
	for (uint16& Mask : HudShown)
	{
		Mask = WLHudElements::Clean(Mask);
	}
	HudStyle = FMath::Clamp(HudStyle, 0, int32(EWlHudStyle::Count) - 1);
	FpsLimit = FMath::Clamp(FpsLimit, 0, 240);
	VolumeMusic = FMath::Clamp(VolumeMusic, 0, 100);
	VolumeEffects = FMath::Clamp(VolumeEffects, 0, 100);
	VolumeAmbience = VolumeAmbience < 0 ? VolumeEffects : FMath::Min(VolumeAmbience, 100);
	TimeOfDay = FMath::Clamp(TimeOfDay, 0, WLDayNight::NumModes - 1);
	Weather = FMath::Clamp(Weather, 0, WLWeather::NumModes - 1);
	Season = FMath::Clamp(Season, 0, WLSeason::NumModes - 1);
	Liveliness = FMath::Clamp(Liveliness, 0, WLLife::NumLevels - 1);
	RiderFigure = FMath::Clamp(RiderFigure, 0, 1);
	SkinTone = FMath::Clamp(SkinTone, 0, WLGear::SkinTones().Num() - 1);
	Hairstyle = FMath::Clamp(Hairstyle, 0, 1);
	HairColor = FMath::Clamp(HairColor, 0, WLGear::HairColors().Num() - 1);
	GlassesOn = FMath::Clamp(GlassesOn, 0, 1);
	// Unknown badges (e.g. from an older version) do not count; duplicate entries collapse
	Badges.RemoveAll([](const FString& Id) { return !WLBadges::Find(Id) && !WLBadges::IsRoute(Id); });
	Badges = TSet<FString>(Badges).Array();
	// Broken or partially restored config: the default per slot is always included,
	// and only an owned item of the correct slot can be equipped
	for (EWLGearSlot Slot : { EWLGearSlot::Frame, EWLGearSlot::Wheels, EWLGearSlot::Jersey,
		EWLGearSlot::Helmet, EWLGearSlot::Glasses, EWLGearSlot::Shoes })
	{
		const FWLGearItem Standard = WLGear::Default(Slot);
		if (!OwnedGear.Contains(Standard.Id))
		{
			OwnedGear.Add(Standard.Id);
		}
		const FWLGearItem* Item = WLGear::Find(EquippedId(Slot));
		if (!Item || Item->Slot != Slot || !Owns(Item->Id))
		{
			EquippedSlot(Slot) = Standard.Id;
		}
	}
	RefreshGear();
}

FString UWLProfile::EnsureInstallId()
{
	// 114.2: lower-case UUID as WLUpdate::IsInstallId wants it; the server refuses anything else
	if (!WLUpdate::IsInstallId(InstallId))
	{
		InstallId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens).ToLower();
		SaveConfig();
	}
	return InstallId;
}
