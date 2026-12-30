#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameFramework/HUD.h"
#include "InputCoreTypes.h"
#include "WLWorkout.h"
#include "WLFtpTest.h"
#include "WLPlan.h"
#include "WLHistory.h"
#include "WLBle.h"
#include "WLPose.h"
#include "WLHudElements.h"
#include "WLProblem.h"
#include "WLHud.generated.h"

class USoundBase;
class UWLHudWidget;
class UWLProfile;

// Input (lane, junction, menu) and workout flow; everything is displayed by UWLHudWidget (UMG)
UCLASS()
class AWLHud : public AHUD
{
	GENERATED_BODY()

public:
	AWLHud();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	// Main menu (at startup) and pause menu (M) pause the world. Rows with label, value and action; greyed out = not available yet
	enum class EMenu : uint8 { None, Main, Pause, Summary, Settings, Hud, Pairing, History, Worlds, Routes, Workouts, Profile, Account, Race, Group, FtpTest, Devices, Strava };
	enum class EItem : uint8 { World, WorldDownload, Route, Weight, Ftp, FtpTest, Workout, Plan, Trainer, Garage, Detail, Info, Difficulty, Zone, Ride, Resume, EndRide, Quit, Gear, Back, Summary, SummaryDone, Units, Language, Hud, HudStyle, Sound, Music, Effects, Ambience, TimeOfDay, Weather, Season, Resolution, RenderScale, Fps, BlePower, BleCadence, BlePulse, BleControl, BleCalibration, BleStatus, Race, GroupRide, History, Profile, Header, RaceBots, RaceStrength, BleDevice, Life, Online, Chat, CameraMotion,
		Account, AccountEmail, AccountPassword, AccountLogin, AccountRegister, AccountSubscribe,
		// 58.3: the Strava page - client id and secret of the player's own API app, login and logout
		Strava, StravaClientId, StravaSecret, StravaLogin, StravaLogout,
		MaxHeartRate, // tech debt #8: maximum heart rate of the profile
		// 38.12: the rider's own rows in the garage (figure, skin tone, hairstyle, hair colour, glasses)
		Figure, SkinTone, Hairstyle, HairColor, GlassesOn,
		// 50.2: the HUD page - the mode whose elements are listed, the main switch and one row per element
		HudRideMode, HudMaster, HudElement, HudReset, SteerMode,
		// 114.2: anonymous start ping switch (display tab) and the "new version" row of the mode page
		Statistics, Update,
		// info row: the running app version (ProjectVersion), not selectable
		Version };
	static constexpr int32 MaxMenuRows = 15; // row cells the widget builds; longer lists scroll into view
	static constexpr int32 GarageRows = MaxMenuRows; // the widget builds this many row cells; a bigger window leaves rows unreachable
	// 24.9: the workout picker shows fewer rows while the category strip sits above the list
	static constexpr int32 WorkoutListRows = MaxMenuRows - 5;
	// 59.1: the device list puts the info on a second line, so its rows are taller and fewer fit
	static constexpr int32 DeviceRows = MaxMenuRows - 4;
	// Settings (18.3): five tabs as in the draft, each with its own rows; the garage is one of them
	static constexpr int32 SettingsTabCount = 5;
	// 27.12.2026: workout basis limits in percent of FTP; below 10 % is pointless
	static constexpr int32 WorkoutPercentMin = 10;
	static constexpr int32 WorkoutPercentMax = 200;
	static const TCHAR* SettingsTabName(int32 Tab);
	// Gear: in the garage the index into WLGear::Catalog(), in the world picker the world index, on the routes page the
	// route index, in the rides menu the index into HistoryRides, in the workout picker the index into Workouts, otherwise INDEX_NONE
	// Header rows (EItem::Header) are display only: no value, not selectable, drawn in ink like a title.
	// 69.5: Key names the world id of a download row (WorldDownload); it is no display text.
	struct FMenuRow { EItem Item; FString Label; FString Value; bool bEnabled = true; int32 Gear = INDEX_NONE; FString Key; };
	TArray<FMenuRow> MenuRows() const;
	// Tech debt #1: the selected row after the input of one frame. Clicked is an enabled row or INDEX_NONE, Page
	// counts only on a page that scrolls (PageSize rows per window), Step is up/down; headers and locked rows are skipped
	static int32 NavigateMenu(const TArray<FMenuRow>& Rows, int32 Index, int32 Clicked, int32 Page, int32 PageSize, int32 Step);
	// 90.1: left/right on the worlds page - the next world in Side's direction, around the end; from "Zurück"
	// the step starts at Pick, the world still on the stage. The world rows lead the list
	static int32 StepWorld(const TArray<FMenuRow>& Rows, int32 Index, int32 Side, int32 Pick);
	// 106.1: long lists keep their own window instead of centring the selection, so a row does not move away
	// under the pointer. FollowWindow moves the first visible row only as far as Index needs to be seen;
	// ScrollMenu scrolls the window by Scroll rows (+ = down) and drags the selection along to the nearest
	// enabled row inside it
	static int32 FollowWindow(int32 First, int32 Index, int32 Window, int32 Count);
	static void ScrollMenu(const TArray<FMenuRow>& Rows, int32& Index, int32& First, int32 Window, int32 Scroll);
	static constexpr int32 WheelRows = 3; // rows one wheel notch scrolls
	// 106.1: a row whose value is drawn as "‹ value ›" and steps with left/right: a click on the left or right
	// half of the value steps it. Rows that only open a page carry the arrows as decoration and are left out
	static bool IsStepRow(const FMenuRow& Row);
	bool IsMenuOpen() const { return Menu != EMenu::None; }
	bool InGarage() const { return Menu == EMenu::Settings && SettingsTab == 1; }
	// 94.13: the bike shows the smart trainer on the start flow's steps 1 and 2 (devices, mode and its subpages),
	// so it stays on when "Weiter" leads from the devices to the mode page
	bool ShowsTrainer() const
	{
		return Menu == EMenu::Pairing || Menu == EMenu::Devices || Menu == EMenu::Main || Menu == EMenu::Race
			|| Menu == EMenu::Group || Menu == EMenu::FtpTest || Menu == EMenu::Workouts;
	}
	// 100.5: the garage cursor is on one of the rider's own rows (figure to glasses): the preview frames the face
	bool GarageOnRider() const;
	// World switch (F1–F9 and menu): locked worlds report the required level instead of loading (false)
	bool OpenWorld(const FString& Map);
	// Start flow (24.2): devices -> mode -> world -> route. The mode picked on the mode page waits until a
	// route starts; it is static because the world loads in between and rebuilds the HUD
	enum class EWizardMode : uint8 { Free, Workout, Race, Group, FtpRamp, FtpTwenty };
	// Shows the loading screen and loads in the next frame (otherwise the old image would remain);
	// false if a switch is already pending
	bool BeginLoad(const FString& Map);
	// Message in the panel at the top center (power-ups, level-up, workout end)
	void Message(const FString& Text, float Seconds = 6.f);
	bool HasMessage() const { return GetWorld()->GetTimeSeconds() < MessageUntil; } // 122
	// 56.1: one page of the start flow (devices, mode, worlds, routes) or one settings tab
	// ("settings0" … "settings4"), opened the way a player reaches it; false = none of those
	// 56.2: "gear:bike_aero" marks that row of the garage tab and rides it, without saving the profile
	bool DevMenuStep(const FString& Page);
	// 56.2: set by a "mode:N" step: the mode page shows only its cards, for the demo clip
	bool bDevModeCardsOnly = false;
	bool DevGearStep(const FString& Id);
	// The page a step name of -wlmenusteps stands for, EMenu::None if it is no page of the flow; Tab goes
	// with EMenu::Settings; Row (56.2, "mode:2") is the row to mark, INDEX_NONE without one
	static EMenu MenuStepPage(const FString& Page, int32& Tab, int32* Row = nullptr);
	// The pages from the start of the flow down to Page, the stack a player builds on the way there
	static TArray<EMenu> MenuStepPath(EMenu Page);
	// 56.2: a few sentences on what a mode of the mode page does, for the card on the right; empty otherwise
	static FString ModeExplanation(EItem Item);

	// 36.1: the keys of the ride as actions - keyboard, gamepad and (later) the mouse all ask this one
	// table, so "which key works when" stands in one place instead of three
	enum class ERideAction : uint8 { Camera, CameraNext, GearUp, GearDown, PowerUp, Gesture, Photo,
		Keys, ErgToggle, WorkoutUp, WorkoutDown, SkipSegment, Grip, Drink, Shake };
	struct FRideAction
	{
		ERideAction Id = ERideAction::Keys;
		FKey Key;             // keyboard key, invalid = none
		FKey PadKey;          // gamepad button, invalid = none
		int32 Index = 0;      // camera view or gesture number where the action has several
		bool bEnabled = false; // false = the key does nothing right now (a mouse button is drawn greyed out)
	};
	// Everything the ride keys depend on, filled once per frame; the test fills it by hand
	struct FRideState
	{
		bool bBike = false;         // sitting on a bike
		bool bTyping = false;       // the chat line is open
		bool bMenu = false;         // a menu is open
		bool bPaused = false;       // the world stands still
		bool bTrainer = false;      // a trainer is connected; without one Up/Down are the pedals
		bool bWorkout = false;      // a workout is running
		bool bFtpTest = false;      // the FTP test runs as measured, no ERG and no skipping
		bool bSegment = false;      // a workout segment is running, so there is something to skip
		bool bNextSegment = false;  // a segment follows the running one, so skipping leads somewhere
		bool bWorkoutSearch = false; // the workout search field takes H as a letter
		bool bPowerUp = false;      // a power-up is in the bag
		bool bGrip = false;         // the bike has more than one hand position (38.6)
		bool bActivity = false;     // a drink, a shake or a wipe is running: no gesture (38.10)
		bool bGesture = false;      // a gesture runs: a drink or a shake waits as well (38.10)
		bool bErg = false;          // 131.1: ERG holds the target watts right now (ErgApplied > 0), so the gear does nothing
	};
	static bool RideActionEnabled(ERideAction Id, const FRideState& State);
	// 131.1: the Click remote's up/down (and + / -) shift gears only while ERG does not hold the watts
	static bool ClickGearEnabled(const FRideState& State);
	// 131.1: Click remote buttons as menu keys: arrows navigate, A confirms (Enter), B goes back (Escape)
	enum EClickMenuKey : uint8 { ClickMenuUp = 1, ClickMenuDown = 2, ClickMenuLeft = 4, ClickMenuRight = 8,
		ClickMenuA = 16, ClickMenuB = 32 };
	static uint8 ClickMenuKeyMask(const FKey& Key);
	static TArray<FRideAction> RideActionsFor(const FRideState& State);
	TArray<FRideAction> RideActions() const;
	// Apply an action; false = unknown or not available right now
	bool DoRideAction(ERideAction Id, int32 Index = 0);
	// 50.1: the mode of the ride for the HUD element masks - the running workout, the FTP test, the
	// state of the race and the group leader/riders of the group ride
	EWLHudMode CurrentHudMode() const;
	// 50.2: the HUD page - its rows for one mode, the way back and the five modes as a pure step, so the
	// menu test can follow rows, toggles and the way back without a HUD
	static TArray<FMenuRow> HudPageRows(const UWLProfile& Profile, int32 Mode);
	static EMenu BackTarget(EMenu Page);
	static int32 HudModeStep(int32 Mode, int32 Dir);
	// 36.2: whether the ride shows the pointer; pure, so the test can check it
	static bool PointerVisible(float IdleSeconds, bool bPhoto, bool bPaused, bool bDev);
	// 40.1: whether this frame counts as mouse use. A left-button press wakes the pointer like
	// movement does, or the first click after the three idle seconds was swallowed - the bar looked
	// like it needed a double click. Pure, so the test can check it
	static bool PointerWakes(bool bMoved, bool bPressed);
	// The whole ride layer hides together - HUD "off", a hidden HUD, the loading screen, the menu and
	// the photo mode. Pure, so the test can check it: everything clickable on the layer follows it
	static bool RideLayerVisible(bool bShowHUD, int32 HudMode, bool bMenu, bool bPhoto, bool bLoading);
	// 48.2: the chip whose tip the bar shows. A cursor in the gap between two chips is still on the
	// bar, so the tip of the last chip stays; off the bar it goes. Pure, so the test can check it
	static int32 RideBarTipChip(int32 Hovered, int32 Last, bool bOnBar, int32 DevTip);

	// 36.3: the ride bar - one chip per ride action, clicked with the pointer. The widget draws it and
	// fills the rects; the HUD reads the clicks, because GameOnly keeps the mouse in the game
	enum class EChip : uint8 { Camera, GearDown, GearUp, Erg, Photo, Gestures, Grip, Keys, Pause };

	// 36.4: the buttons of the workout panel. Their click areas are filled by the widget like the chips;
	// a hold repeats the percent step, the skip button is one step
	enum class EWorkoutButton : uint8 { Down, Up, Skip };
	static constexpr int32 WorkoutButtonCount = 3;
	static ERideAction WorkoutAction(EWorkoutButton Button);
	static bool WorkoutButtonEnabled(EWorkoutButton Button, const FRideState& State);
	static constexpr int32 ChipCount = 9;
	static constexpr int32 CameraViewCount = 8;
	static constexpr int32 GestureCount = WLPose::ActionCount + 2; // 38.9/38.10: the five gestures, the drink and the shake; the wipe comes by itself (129.5)
	static constexpr float PopupSeconds = 4.f; // a dropup closes by itself after this
	static constexpr float HoldDelay = 0.5f;   // hold a chip this long, then it repeats
	static constexpr float HoldEvery = 0.15f;  // repeat interval while held
	static ERideAction ChipAction(EChip Chip); // the pause chip has none: it opens the menu, as M does
	static bool ChipEnabled(EChip Chip, const FRideState& State); // the same guards as the key behind it
	FString ChipLabel(EChip Chip) const;       // text on the chip
	static FString CameraViewName(int32 View); // the eight views of the camera dropup
	static FString GestureName(int32 Index);   // thumb up, wave, elbow, victory, point, drink, shake
	static bool IsGestureIndex(int32 Index);   // a dropup row the chip can run (key row or not)
	FString ChipValue(EChip Chip) const;       // the small value in the chip, empty = none
	FString GripName() const;                  // 38.6: the hand position the rider holds
	FString GearText() const;                  // the gear between the two halves of the gear chip
	FString ChipTip(EChip Chip) const;         // hover text: what it does and which key does the same

	// 11.6: the account page. The two fields are typed into a Slate text box (the widget draws it), so
	// e-mail and password get their "@" and punctuation; the rows only show what stands in them.
	// AccountFocusRow hands the keyboard to that box: 1 = e-mail, 2 = password, 3/4 = Strava client id and
	// secret (58.3), 0 = nothing to do
	FString AccountEmailDraft;
	FString AccountPasswordDraft;
	int32 AccountFocusRow = 0;
	FString StravaClientIdDraft;
	FString StravaSecretDraft;

private:
	friend UWLHudWidget; // reads menu and workout state
	friend class FWLHudPagesTest; // tech debt #1: builds the rows of every page

	void TickMenu(APlayerController* PC);
	// 131.1: the key was pressed on keyboard/gamepad or by a Click button collected for this menu frame
	bool MenuKeyDown(APlayerController* PC, const FKey& Key) const;
	// 130.3: content pack gate: fetch index, download missing packs, retry on Enter
	void TickContentGate();
	int64 ContentDoneBytes() const;
	// Tech debt #1: the selected row acts in one of these; each returns false for a row of another group
	bool ActivateFlowRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter);
	bool ActivateProfileRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter);
	bool ActivateSettingsRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter);
	bool ActivateDeviceRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter, bool bSpace);
	// The remembered device and its autoconnect per channel (24.8), in the profile
	static FString& ChannelId(WLBle::EChannel Channel);
	static bool& ChannelAuto(WLBle::EChannel Channel);
	void ChooseDevice(WLBle::EChannel Channel, const FString& Id);
	void SetAutoconnect(WLBle::EChannel Channel, bool bAuto);
	// Change a profile value, clamp, save and hand it to the rider
	void ChangeProfile(float& Value, float Delta);
	void Pick(EWizardMode Mode, const FString& WorkoutFile = FString());
	void CloseMenu(APlayerController* PC);
	// Close the device picker: search on demand again instead of permanently
	void ClosePairing();
	// Open a subpage; "Back" therefore always returns to where you came from (18.1: a stack, not one level)
	void OpenSub(EMenu Next);
	void BackMenu();
	// Header line of the menu: "Start › Einstellungen"
	FString MenuPath() const;
	// The account on the profile page: -wlnoaccount keeps the real e-mail out of the demo video
	FString AccountText() const;
	// Value of the "Online fahren" row: off, unreachable or what the relay sees
	FString OnlineValue() const;
	// Settings open from the gear in the header or the garage row, always on a given tab
	void OpenSettings(int32 Tab);
	// 39.1: rebuild the widget after the HUD style changed; the ride state lives here, not in the widget
	void ApplyHudStyle();
	// Select a row regardless of header rows: first row with this item and this gear
	void SelectRow(EItem Item, int32 Gear);
	EMenu Menu = EMenu::None;
	TArray<EMenu> MenuStack; // pages below the current one, root first; "Back" pops one, empty means the main menu
	int32 MenuIndex = 0;
	// 69.5: Key of the selected download row, so the page keeps the selection while its rows change (a download
	// finishes, the index arrives); empty on every other row
	FString MenuKey;
	int32 SettingsTab = 0; // profile, garage, trainer, display, world & graphics
	int32 HudModeChoice = 0; // 50.2: the mode the HUD page lists the elements of, not stored in the profile
	// Device list (24.8): the channel whose devices are shown while EMenu::Devices is open
	WLBle::EChannel DeviceChannel = WLBle::EChannel::Power;

	// Workout via -wlworkout=file.zwo: targets, remaining time, session bars, beep on change
	void TickWorkout();
	// 36.1: read the ride keys from the action table and run the ones that are pressed
	void TickRideActions();
	// 106.5: the '#' report of the current ride (world, pose, camera, look) into Saved/Problems, and
	// -wlproblem=<file>: the world and pose of a report come back (-wlproblem= waits in bProblemPending for its road)
	void SaveProblemReport();
	void ApplyProblemReport(class AWLBike& Bike);
	FRideState RideState() const;
	void SkipWorkoutSegment();
	// 35.2: an FTP fraction of the workout with the live adjustment applied, and the same as watts
	float WorkoutFraction(float Fraction) const;
	float WorkoutWatts(float Fraction) const;
	void StartFtpTest(EWLFtpTest Test);
	// Empty file = free ride; load errors are reported in the panel
	void StartWorkout(const FString& File);
	// Ride summary: snapshot at the end, rows as in the menu
	void BuildSummary();
	// 11.5: the relay's race - gun, line and results come from the server, this only shows them
	void TickOnlineRace(class UWLNet& Net);
	// Ride history (9.3): week/month totals and the latest rides from Saved/Rides/history.tsv
	void BuildHistory();
	TArray<FMenuRow> HistoryRows;
	// Rides in row order (HistoryRows[i].Gear points here); Enter uploads to Strava
	TArray<FWLHistoryEntry> HistoryRides;
	bool bStravaBusy = false; // one upload at a time, otherwise every Enter starts another
	// 58.3: read from the keychain when the page opens and after login/logout, not in every frame
	void RefreshStravaLogin();
	bool bStravaLoggedIn = false;
	FString StravaAthlete;
	FString StravaLoginStatus; // the last answer of a login, shown on the login row
	void UploadToStrava(const FWLHistoryEntry& Entry);
	// Times per zone as "Z1 1:23 · Z2 2:34", empty = none; bHeart selects heart rate instead of power zones
	FString ZoneTimes(bool bHeart) const;
	// t.MaxFPS from the profile; the engine does not store it
	void ApplyFpsLimit();
	// Key overview (H) and click areas of the menu rows (filled by the widget every frame)
	bool bShowKeys = false;
	TArray<FBox2D> RowRects;
	TArray<FBox2D> StepRects; // 106.1: value area of a step row (IsStepRow), invalid on every other row
	int32 MenuFirst = 0;      // 106.1: first visible row of a long list (FollowWindow), shared with the widget
	bool bHoverPending = false; // 106.1: the list scrolled under the pointer, select the row under it next frame
	int32 HoverPage = -1;       // 106.1: page the hover last saw (menu and settings tab) and the frame it opened
	uint64 HoverPageFrame = 0;
	TArray<FBox2D> TabRects; // settings tab bar, filled by the widget while the settings are open
	FBox2D GearRect;         // gear in the menu header, filled by the widget
	// Route row under the cursor on the routes page (set with the rows each frame), INDEX_NONE otherwise;
	// the map next to the menu shows that route's shape
	int32 SelectedRoute = INDEX_NONE;
	// Menus: cursor and released mouse (GameAndUI), GameOnly while riding
	void SetMenuInput(bool bMenu);
	bool bMenuInput = false;
	// 36.2: pointer while riding. The world keeps running (GameOnly), only the OS cursor appears; it hides
	// again after PointerIdleSeconds without movement or a click, so a picture without a hand on the
	// mouse stays clean
	static constexpr float PointerIdleSeconds = 3.f;
	void TickPointer(APlayerController* PC);
	void SetPointer(APlayerController* PC, bool bShow);
	FVector2D PointerPos = FVector2D::ZeroVector;
	float PointerSeenAt = -100.f; // unpaused world time of the last cursor movement
	// 86.2: a Click button steers a self-steered bike for this long (s, sign = side) instead of moving the lane
	float ClickSteerS = 0.f;
	bool bPointerDev = false;     // -wlpointer: keep it visible (trying the mouse out)
	int32 DevTipChip = -1;        // -wltip=N: show the hover tip of chip N, for screenshots (40.1)
	// 36.3: the ride bar. The widget fills the click areas every frame; the HUD reads the clicks here
	TArray<FBox2D> ChipRects;  // screen pixels, one per AWLHud::EChip
	TArray<FBox2D> PopRects;   // rows of the open dropup
	int32 OpenPop = -1;        // 0 = camera, 1 = gestures
	float PopStart = 0.f;      // world time the dropup opened
	int32 HoldChip = -1;       // chip the button is held on, -1 = none
	float HoldNext = 0.f;      // world time of the next repeat
	void TickRideBar(APlayerController* PC);
	void DoChip(EChip Chip);
	FBox2D PowerUpRect; // 36.5: the power-up row while one waits in the bag, empty when there is none
	// 36.4: the workout panel's buttons, same split as the chips
	TArray<FBox2D> WorkoutRects;    // screen pixels, one per AWLHud::EWorkoutButton
	int32 HoldWorkout = INDEX_NONE; // button the mouse is held on, -1 = none
	float WorkoutHoldNext = 0.f;    // world time of the next repeat
	void TickWorkoutButtons(APlayerController* PC);
	void DoWorkoutButton(EWorkoutButton Button);
	// Loading screen: name of the target world, visible until LoadingUntil
	FString LoadingWorld;
	// 130.3: content pack gate before the menu (app + packs, first start or newer packs)
	bool bContentGate = false;
	bool bContentFailed = false;
	int64 ContentTotalBytes = -1; // missing bytes when the index arrived, -1 until then
	float LoadingUntil = 0.f;
	bool bLoadingLevel = false;  // the displayed world is loaded, its route is in the text
	bool bLoadPending = false;   // OpenLevel is scheduled for the next frame
	FString LoadMap;             // target world of the scheduled switch
	uint64 LoadFrame = 0;        // frame in which loading happens (the loading screen is drawn before)
	// Start flow (24.2): the mode picked on the Modus page, applied when a route starts
	static EWizardMode PickMode;
	static FString PickWorkout;        // .zwo picked in the library, empty = free ride
	int32 RouteStart = 0;              // 84.1: start point picked on the routes page (index into WLStartPoints)
	// Ride traces (24.3): one sample per second. The power line lies over the workout bars for the whole session,
	// the pulse line fills its own small panel and keeps the last minutes
	static constexpr int32 TraceMaxSeconds = 3 * 60 * 60; // a workout longer than 3 h loses its late samples
	static constexpr int32 PulseSeconds = 300;
	TArray<float> PowerTrace; // index = second since the workout start
	int32 PowerTraceFirst = INDEX_NONE; // second of the first sample; > 0 when a workout was resumed
	TArray<float> PulseTrace; // last PulseSeconds seconds, oldest first
	void TickTraces(const class AWLBike& Bike);
	float PulseSampleAt = -1.f; // world time of the last pulse sample
	TArray<FMenuRow> SummaryRows;
	TArray<FMenuRow> SummaryTop;    // 18.6: distance, time and power as tiles above the list
	float RideStartSeconds = 0.f;   // world time at ride start (for the ride time)
	int32 RideStartXp = 0;          // XP at start, for the experience row in the summary
	float DevSummaryAt = -1.f;      // -wlsummary=<seconds>: ride that long, then show the summary
	bool bDevSummary = false;       // opened via -wlsummary: the world keeps running for the screenshot
	// 130.6: -wlworldpack=<Map>[:N] selects that world on the worlds page and presses Enter N times (pack test)
	FString DevWorldPack;
	int32 DevWorldPackPresses = 1;
	int32 DevWorldPackPressed = 0;
	float RaceResultsAt = -1.f;     // race (8.4): world time at which the results list opens
	float OnlineRaceGun = -1.f;     // 11.5: world time of the relay's gun, -1 = no round lined up yet
	bool bDevRaceStarted = false;   // -wlraceonline: started once the relay had a session
	FWLWorkout Workout;              // empty = free ride
	FWLWorkoutTarget WorkoutTarget;  // targets as FTP fraction (TargetAt with FTP 1)
	// 59.2: the big call at a target change stays visible for a moment, so "Go"/"Rest" is readable after the switch
	float WorkoutCallUntil = 0.f;    // world time until the change text is shown
	bool bWorkoutCallHarder = false; // true = "Go" (target rose), false = "Rest" (target fell)
	EWLFtpTest FtpTest = EWLFtpTest::None; // running FTP test, otherwise None
	int32 FtpTestChoice = 0;         // menu choice: 0 ramp test, 1 20-min test
	int32 WorkoutChoice = 0;         // 0 = free ride, otherwise index into Workouts + 1
	// Workout library for the picker (14.3): file, name, duration and summary, loaded once in BeginPlay
	struct FWorkoutEntry
	{
		FString File;
		FString Label;
		FString Value;       // "45:00 · 73 % FTP · Watt · ZWO · Workouts" (93.1: type, format, source)
		FString Description; // from the .zwo, for the help line
		FString Blocks;      // "10:00 Z2 · 3× 10:00 Z4 · 5:00 Z1"
		FString Category;    // 19.2: <tags> of the .zwo, empty = "Weitere"
		TArray<FVector2D> Profile; // 24.9: target as FTP fraction over the session, for the row preview
	};
	TArray<FWorkoutEntry> Workouts;
	// 24.9: the library grouped by category — the tiles above the picker and the rows they filter
	struct FWorkoutGroup
	{
		FString Name;              // tag of the files, English data like workout names
		TArray<int32> Indices;     // into Workouts
		TArray<FVector2D> Profile; // the category's first session as its tile image
	};
	TArray<FWorkoutGroup> WorkoutGroups;
	void LoadWorkoutLibrary(); // reads Workouts/ and Saved/Workouts, groups by category
	void FetchUpdate();        // 114.2: update check and anonymous start ping at program start (result: WLUpdate::Result())
	int32 WorkoutCategory = 0;       // selected tile
	int32 WorkoutTileFirst = 0;      // first tile of the visible window (set by the widget)
	TArray<FBox2D> WorkoutTileRects; // click areas of the visible tiles, filled by the widget
	TArray<FBox2D> StripArrowRects;  // 106.2: ‹ and › pills of the open strip (worlds or workout tiles), invalid while hidden
	FBox2D WorkoutStripRect;         // 106.2: the whole category strip with its gaps and buttons, the wheel's area
	int32 WorldPick = 0;             // 90.1: the world on the stage; it stays while "Zurück" is marked
	int32 WorldThumbFirst = 0;       // 90.1: first world row in the visible strip (set by the widget)
	TArray<FBox2D> WorldThumbRects;  // click areas of the strip's thumbnails, filled by the widget
	FString WorkoutQuery; // 18.4: typed search, filters the library by name, category, duration, description and blocks
	// Help line of the workout picker for the selected row (free ride, session or plan); empty on "Back"
	FString WorkoutHelp(const FMenuRow& Row) const;
	// Help line of the FTP test page: what the selected test does
	FString FtpTestHelp(const FMenuRow& Row) const;
	float WorkoutStart = 0.f;        // world time at workout second 0
	// 54.3: the step the last ERG log line was written for: segment, repeat, on/off, basis %, FTP, ERG on
	using FErgStep = TTuple<int32, int32, bool, int32, float, bool, int32>; // 88.1: last = HeartAdjust in 10 W
	inline static const FErgStep NoErgStep = FErgStep(INDEX_NONE - 1, 0, false, 0, 0.f, false, 0); // no line yet
	FErgStep LastErgStep = NoErgStep;
	// 19.3: session finished on this ride as "name · category · 45:00" for the summary; empty = none
	FString FinishedWorkout;
	int32 LastLevel = 0;             // for the level-up message
	FString WorkoutMessage;          // load error or "workout finished" (lines with \n), visible until MessageUntil
	float MessageUntil = 0.f;
	// 101.1: devices already told about a low battery, and when the list is looked at next (not every frame)
	TSet<FString> LowBatteryWarned;
	float NextLowBatteryCheck = 0.f;
	bool bErg = true;                // E: ERG (trainer holds target watts) or SIM (grade and gear)
	uint8 ClickMenuKeys = 0;         // 131.1: Click buttons collected for the open menu this frame (EClickMenuKey)
	int32 WorkoutPercent = 100;      // 35.2: Up/Down move the workout basis (FTP) live, 10 … 200 %
	float HeartAdjust = 0.f;         // 88.1: W the heart-rate ERG adds to the estimate of a pulse step (whole session)
	WLWorkout::FErgRamp ErgRamp;     // 106.25: ramp + standstill guard between target and trainer
	float ErgApplied = 0.f;          // 106.25: W last handed to the trainer (HUD header of a pulse step)
	bool bProblemPending = false;    // 106.5: -wlproblem=<file> is read, waiting for the bike's road
	// 106.5: what the problem view changed in the profile, to put it back when the world ends
	bool bProblemApplied = false;
	int32 ProblemOldTimeOfDay = 0, ProblemOldWeather = 0, ProblemOldSeason = 0, ProblemOldLiveliness = 1;
	int32 ProblemOldDetail = 0;
	float ProblemOldRenderScale = 100.f;
	FString ProblemOldBike, ProblemOldKit;
	float DevProblemSaveAt = -1.f;   // 106.5: -wlproblemsave=<s> writes the report at that second (key '#' for people)
	FWLProblem Problem;              // 106.5: what -wlproblem=<file> holds
	bool bDevRide = false;           // measurement run with -wlshot/-wlwatts/-wlstartkm/-wlftptest: no FTP update
	bool bMovie = false;             // -wlshots/-wlshotsm: a route video; the ride computer names the place in metres
	bool bHideAccount = false;       // -wlnoaccount: the profile page shows no e-mail (demo video)
	FTSTicker::FDelegateHandle FramesTicker; // -wlframes demo video: removed again in EndPlay

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> BeepSound;

	UPROPERTY(Transient)
	TObjectPtr<UWLHudWidget> Widget;
};
