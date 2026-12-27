#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WLPhysics.h"
#include "WLGear.h"
#include "WLHudElements.h"
#include "WLProfile.generated.h"

// Rider profile, stored in Saved/Config/<Platform>/GameUserSettings.ini, section [/Script/Wattlands.WLProfile].
// Values outside the ranges (e.g. entered by hand) are clamped when loading.
UCLASS(config = GameUserSettings)
class UWLProfile : public UObject
{
	GENERATED_BODY()

public:
	UWLProfile();

	UPROPERTY(config) float WeightKg = 75.f;  // 30 to 200
	UPROPERTY(config) float HeightCm = 178.f; // 120 to 220
	UPROPERTY(config) float FtpW = 200.f;     // 50 to 600
	UPROPERTY(config) float MaxHeartRate = 190.f; // 120 to 220; the heart rate zones count from it
	UPROPERTY(config) float BikeKg = 8.f;     // frame plus wheels, see RefreshGear
	UPROPERTY(config) float TrainerDifficultyPct = 50.f; // 0 to 100; only scales the grade on the trainer
	// 86.2: 0 = the bike follows the road (lanes with left/right), 1 = steered by hand ("Lenken: Selbst")
	UPROPERTY(config) int32 SteerMode = 0;
	// Race (22.1): number of bots and their field strength
	UPROPERTY(config) int32 RaceBots = 5;             // 1 to 20
	UPROPERTY(config) float RaceStrengthWkg = 3.3f;   // 2.7 to 3.9, the middle of the field
	// Display settings (WLSettings.h)
	UPROPERTY(config) int32 Units = 0;       // 0 = km, 1 = miles
	UPROPERTY(config) int32 Language = 0;    // 0 = German, 1 = English
	UPROPERTY(config) int32 HudMode = 0;     // old scope, 0 = all, 1 = slim, 2 = off; see HudShown
	// 50.1: shown HUD elements per ride mode (EWLHudMode), a bit mask of EWLHudElement. Old profiles
	// without these keys keep the standard set of their mode; "off" still comes from HudMode
	UPROPERTY(config) uint16 HudShown[5];
	// 50.3: -wlhudmask=<bits> for screenshot runs; not a config field, so the stored profile keeps its
	// own set (a dev run must not overwrite the player's choice)
	int32 DevHudMask = INDEX_NONE;
	// 39.1: look of the ride HUD, 0 = Comic, 1 = Classic, 2 = Panorama, 3 = Arcade (WLHudStyle.h)
	UPROPERTY(config) int32 HudStyle = 1;
	UPROPERTY(config) bool bSound = true;    // sounds in the HUD (workout change), master for all channels
	// 11.4: lines of the other riders and the notes of their cheers; off hides them and stops the polling
	UPROPERTY(config) bool bChat = true;
	// 107.1: the camera widens with speed and rolls slightly into a bend; off for riders who get motion sick
	UPROPERTY(config) bool bCameraMotion = true;
	// 114.2: anonymous start ping (WLUpdate.h). InstallId is a random UUID made on the first start and kept
	// here; bSendStatistics is the switch "Anonyme Statistik" in the display tab. Off: the check only fetches
	// api/version.json, without id.
	UPROPERTY(config) bool bSendStatistics = true;
	UPROPERTY(config) FString InstallId;
	UPROPERTY(config) bool bOnline = false; // 31.3: "Online fahren" stays chosen across starts
	// 11.6: the account that opens the multiplayer; the token is the ticket, the mail only names it
	UPROPERTY(config) FString AccountEmail;
	// 92.5: only for profiles from before the keychain change. UWLNet::AccountToken moves it into the
	// keychain once and clears it; nothing writes it any more.
	UPROPERTY(config) FString AccountToken;
	UPROPERTY(config) int32 VolumeMusic = 10;   // music volume in percent (10.4); the menu steps by 10, so 10 is the lowest audible step
	UPROPERTY(config) int32 VolumeEffects = 10; // ride sound volume in percent (10.4)
	UPROPERTY(config) int32 VolumeAmbience = -1; // 108.2: the world's sounds in percent; -1 = never set, takes over VolumeEffects
	UPROPERTY(config) int32 FpsLimit = 0;    // 0 = unlimited, otherwise t.MaxFPS
	UPROPERTY(config) int32 TimeOfDay = 0;   // 0 = real time, 1 = morning, 2 = noon, 3 = evening, 4 = night (WLDayNight)
	UPROPERTY(config) int32 Weather = 0;     // 0 = sun, 1 = cloudy, 2 = rain, 3 = fog (WLWeather)
	UPROPERTY(config) int32 Season = 0;      // 0 = automatic, 1 = summer, 2 = autumn, 3 = winter (WLSeason)
	UPROPERTY(config) int32 Liveliness = 1;  // 0 = little, 1 = normal, 2 = lots (WLLife, 23.5)
	// Experience, collected over km and workouts. A fresh install starts at level 99 (114,660 XP total
	// to reach it; the step from 99 to 100 costs 2,160) with half a bar into that level, so the level line
	// and every world are there from the first start. An existing profile keeps its own value
	UPROPERTY(config) int32 Xp = 115740;
	UPROPERTY(config) int32 WattPoints = 0; // currency from power and elevation gain
	// Badges: progress and awarded IDs from WLBadges.h
	UPROPERTY(config) int32 TotalKm = 0;          // total kilometers ridden
	UPROPERTY(config) int32 Koms = 0;             // completed climbs
	UPROPERTY(config) TArray<FString> RidesDone;  // one ridden lap per entry "Map/Route"
	UPROPERTY(config) TArray<FString> Badges;
	UPROPERTY(config) int32 PlanDone = 0; // completed workouts, advances the training plan (WLPlan.h)
	// Garage: purchased gear and what is currently being ridden (IDs from WLGear.h)
	UPROPERTY(config) TArray<FString> OwnedGear = { TEXT("bike_standard"), TEXT("wheels_standard"), TEXT("kit_blau"),
		TEXT("helm_weiss"), TEXT("brille_schwarz"), TEXT("schuhe_weiss") };
	UPROPERTY(config) FString EquippedBike = TEXT("bike_standard"); // frame
	UPROPERTY(config) FString EquippedWheels = TEXT("wheels_standard");
	UPROPERTY(config) FString EquippedKit = TEXT("kit_blau");
	UPROPERTY(config) FString EquippedHelmet = TEXT("helm_weiss");
	UPROPERTY(config) FString EquippedGlasses = TEXT("brille_schwarz");
	UPROPERTY(config) FString EquippedShoes = TEXT("schuhe_weiss");
	// 38.12: the rider's look apart from the gear — figure, skin tone, hairstyle, hair colour and whether
	// the glasses show, so the garage can list them as their own rows. Indices into the tables of WLGear.h,
	// clamped in Clamp()
	UPROPERTY(config) int32 RiderFigure = 0; // 0 male, 1 female
	UPROPERTY(config) int32 SkinTone = 4;    // 0-9, skin type I to VI (WLGear::SkinTones)
	UPROPERTY(config) int32 Hairstyle = 0;   // 0 short, 1 ponytail
	UPROPERTY(config) int32 HairColor = 1;   // 0-3 (WLGear::HairColors)
	UPROPERTY(config) int32 GlassesOn = 1;   // 0 without, 1 with the equipped glasses
	UPROPERTY(config) float Aero = 1.f; // CdA factor from frame and wheels, computed from the parts
	// Legacy: best times lived in the ini; UWLRecords takes them over on first start and clears the list
	UPROPERTY(config) TArray<FString> SegmentBests;
	// Device selection (2.5): id and name per channel, "" = automatic, "off" = off (WLBle::Assign)
	UPROPERTY(config) FString BlePowerId;
	UPROPERTY(config) FString BlePowerName;
	UPROPERTY(config) FString BlePulseId;
	UPROPERTY(config) FString BlePulseName;
	UPROPERTY(config) FString BleCadenceId;
	UPROPERTY(config) FString BleCadenceName;
	// Autoconnect of the remembered device (24.8, Space in the device list): off keeps the device but
	// connects nothing at start, so another app can use it until it is picked again
	UPROPERTY(config) bool bBlePowerAuto = true;
	UPROPERTY(config) bool bBlePulseAuto = true;
	UPROPERTY(config) bool bBleCadenceAuto = true;

	// true if the device selection names at least one device; then the bike rides over Bluetooth
	static bool IsBleDevice(const FString& Id) { return !Id.IsEmpty() && Id != TEXT("off"); }
	// 83.5: an ANT+ device from the same list ("ant:<type>:<number>")
	static bool IsAntDevice(const FString& Id) { return Id.StartsWith(TEXT("ant:")); }
	// The remembered device counts only with autoconnect on, otherwise nothing would answer
	bool UsesBlePower() const { return IsBleDevice(BlePowerId) && bBlePowerAuto; }
	// 83.5: ANT+ on a channel; UsesBle() leaves ANT out so a pure ANT profile starts no Bluetooth
	bool UsesAntPower() const { return IsAntDevice(BlePowerId) && bBlePowerAuto; }
	bool UsesAnt() const { return UsesAntPower() || (IsAntDevice(BlePulseId) && bBlePulseAuto)
		|| (IsAntDevice(BleCadenceId) && bBleCadenceAuto); }
	bool UsesBle() const { return (UsesBlePower() && !IsAntDevice(BlePowerId))
		|| (IsBleDevice(BlePulseId) && !IsAntDevice(BlePulseId) && bBlePulseAuto)
		|| (IsBleDevice(BleCadenceId) && !IsAntDevice(BleCadenceId) && bBleCadenceAuto); }

	// Level 1–100; advancing from level n needs 200 + 20·(n−1) XP
	int32 Level() const;
	int32 XpInLevel() const;       // since the last level-up
	int32 XpForNextLevel() const;  // 0 at level 100
	void AddXp(int32 Amount);
	void AddWattPoints(int32 Amount);
	// Watt points for full kilometers: 10 to 50 per km depending on power/FTP, plus 1 per meter of elevation
	static int32 WattPointsForKm(int32 Km, float AvgW, float FtpW, float ClimbM);

	// Badges and ridden routes; the add methods do not save, the caller calls SaveConfig
	bool HasBadge(const FString& Id) const;
	bool AwardBadge(const FString& Id); // true = newly awarded
	int32 BadgeCount() const;           // catalog achievements and route badges
	bool HasRide(const FString& Key) const;
	bool MarkRide(const FString& Key);  // true = new

	bool Owns(const FString& Id) const;
	void Buy(const FWLGearItem& Item); // only if enough watt points; also equips it
	void Equip(const FString& Id);     // only purchased items
	FString& EquippedSlot(EWLGearSlot Slot);
	const FString& EquippedId(EWLGearSlot Slot) const { return const_cast<UWLProfile*>(this)->EquippedSlot(Slot); }
	FLinearColor EquippedColor(EWLGearSlot Slot) const; // jersey, helmet, glasses, shoes
	FLinearColor KitColor() const { return EquippedColor(EWLGearSlot::Jersey); }
	// 38.13: figure, skin, hair and the three gear colours as indices, as the Hello puts them on the wire
	WLGear::FLook RiderLook() const
	{
		WLGear::FLook Look;
		Look.Figure = uint8(FMath::Clamp(RiderFigure, 0, 1));
		Look.Skin = uint8(FMath::Clamp(SkinTone, 0, WLGear::SkinTones().Num() - 1));
		Look.Hairstyle = uint8(FMath::Clamp(Hairstyle, 0, 1));
		Look.HairColor = uint8(FMath::Clamp(HairColor, 0, WLGear::HairColors().Num() - 1));
		Look.GlassesOn = GlassesOn ? 1 : 0;
		Look.Helmet = WLGear::SlotIndex(EWLGearSlot::Helmet, EquippedHelmet);
		Look.Glasses = WLGear::SlotIndex(EWLGearSlot::Glasses, EquippedGlasses);
		Look.Shoes = WLGear::SlotIndex(EWLGearSlot::Shoes, EquippedShoes);
		return Look;
	}

	// Loaded, clamped profile. On the first call, set the -wlweight= -wlheight= -wlftp= -wldifficulty= -wlxp= values and save them.
	static UWLProfile& Get();
	// 98.5: shadows UObject::SaveConfig, so every caller also keeps a last-good copy of the ini (.bak). The engine
	// writes the ini in place; a crash or power cut during that write lost XP, gear, badges and devices.
	void SaveConfig();
	static FString IniPath(); // the GameUserSettings.ini the profile lives in
	static FString BackupPath(const FString& Ini);
	static bool KeepBackup(const FString& Ini);   // copies the ini to the backup if it holds the profile
	static bool NeedsRestore(const FString& Ini); // ini missing or without the profile, backup with it
	static bool RestoreFromBackup(UWLProfile& Profile, const FString& Ini); // true = read from the backup
	void Clamp();
	// Weight and aero from frame plus wheels
	void RefreshGear();
	// 114.2: the random UUID of the anonymous start ping, made on first use and saved; a damaged value is replaced
	FString EnsureInstallId();
	WLPhysics::FRider Rider() const { return WLPhysics::MakeRider(WeightKg, HeightCm, BikeKg, Aero); }
};
