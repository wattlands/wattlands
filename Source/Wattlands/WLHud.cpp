#include "WLHud.h"
#include "WLHudWidget.h"
#include "WLHudStyle.h"
#include "WLBike.h"
#include "WLDayNight.h"
#include "WLSeason.h"
#include "WLLife.h"
#include "WLWeather.h"
#include "WLDetail.h"
#include "WLRoad.h"
#include "WLGameMode.h"
#include "WLProfile.h"
#include "WLAudio.h"
#include "WLHistory.h"
#include "WLStrava.h"
#include "WLRace.h"
#include "WLSettings.h"
#include "WLNet.h"
#include "WLWorlds.h"
#include "WLWorldStore.h"
#include "WLContentStore.h"
#include "WLGear.h"
#include "WLBle.h"
#include "WLAnt.h"
#include "WLPowerSource.h"
#include "WLUpdate.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "InputCoreTypes.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Sound/SoundBase.h"
#include "Containers/Ticker.h"
#include "UnrealClient.h"
#include "UObject/ConstructorHelpers.h"

using WLSettings::T; // UI texts in the configured language (keys = German)

AWLHud::AWLHud()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true; // main and pause menu pause the world
	// 1 kHz ping from engine content, no custom asset needed
	static ConstructorHelpers::FObjectFinder<USoundBase> Ping(TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
	BeepSound = Ping.Object;
}

namespace
{
	// Key 1–4 reloads a map, which creates a new HUD. Only the first one reads -wlworkout,
	// afterwards the running workout (or none, if finished or not loadable) carries over the level change.
	bool bWorkoutCmdRead = false;
	FWLWorkout CarriedWorkout;
	float CarriedElapsed = 0.f;
	bool bCarriedErg = true;
	int32 CarriedPercent = 100; // 35.2: the adjustment survives a world change like the workout itself

	// Main menu: open on first start (unless developer options are used), again after a world change from the menu
	bool bFirstStart = true;
	// Page that reopens after loading a world: main menu or the world/route picker
	AWLHud::EMenu MenuAfterLoad = AWLHud::EMenu::None;

	// 93.1: target type of a started workout for the start log
	const TCHAR* TargetText(const FWLWorkout& Workout)
	{
		switch (WLWorkout::TargetType(Workout))
		{
		case WLWorkout::ETarget::Power: return TEXT("power targets");
		case WLWorkout::ETarget::Heart: return TEXT("heart rate targets");
		case WLWorkout::ETarget::Mixed: return TEXT("heart rate and power targets");
		default: return TEXT("no targets");
		}
	}

	// -1 = value from the post-process volume (build_maps.py), 0 = off
	void SetMenuMotionBlur(bool bOn)
	{
		if (IConsoleVariable* Amount = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
		{
			Amount->Set(bOn ? -1.f : 0.f, ECVF_SetByCode);
		}
	}

	FString WorldNameOf(const FString& Map)
	{
		return FString(T(*WLWorldName(Map)));
	}

	// 117.1: the open world has no time of day to choose
	bool NightOnly(const AActor* Hud)
	{
		return Hud->GetWorld() && WLDayNight::IsAlwaysNight(Hud->GetWorld()->GetMapName());
	}

	// 69.5: the download store of this game instance, null in a bare world
	UWLWorldStore* WorldStore(const AActor* Owner)
	{
		UGameInstance* Game = Owner ? Owner->GetGameInstance() : nullptr;
		return Game ? Game->GetSubsystem<UWLWorldStore>() : nullptr;
	}

	// 130.3: the content pack store of this game instance, null in a bare world
	UWLContentStore* ContentStore(const AActor* Owner)
	{
		UGameInstance* Game = Owner ? Owner->GetGameInstance() : nullptr;
		return Game ? Game->GetSubsystem<UWLContentStore>() : nullptr;
	}

	// 69.5: a pak set's size for the world page; whole MB from 1 MB, KB below it
	FString WorldSize(int64 Bytes)
	{
		return Bytes >= (1 << 20) ? FString::Printf(TEXT("%.0f MB"), double(Bytes) / double(1 << 20))
			: FString::Printf(TEXT("%.0f KB"), double(Bytes) / 1024.0);
	}

	// 130.6: size of an optional world pack from the offers, empty when the index does not list it
	FString WorldPackSize(const AActor* Owner, const FString& Id)
	{
		const UWLContentStore* Store = ContentStore(Owner);
		const WLContentStore::FPack* Offer = Store ? WLContentStore::PickOffer(Store->GetOffers(), Id) : nullptr;
		if (!Offer)
		{
			return FString();
		}
		int64 Bytes = 0;
		for (const WLContentStore::FFile& File : Offer->Files)
		{
			Bytes += File.Size;
		}
		return WorldSize(Bytes);
	}

	const TCHAR* const WorldBackKey = TEXT("<back>"); // 69.7: MenuKey of "Zurück" on the world page; no world id has a '<'

	int32 CurrentWorld(const UObject* Context)
	{
		const FString Map = UGameplayStatics::GetCurrentLevelName(Context);
		for (int32 i = 0; i < WLWorldList().Num(); ++i)
		{
			if (Map == WLWorldList()[i].Map)
			{
				return i;
			}
		}
		return 0;
	}
}

bool AWLHud::OpenWorld(const FString& Map)
{
	for (const FWLWorld& World : WLWorldList())
	{
		if (Map == World.Map)
		{
			if (UWLProfile::Get().Level() < World.UnlockLevel)
			{
				WorkoutMessage = WLSettings::Format(TEXT("{0} ist ab Level {1} frei"), { T(*World.Name), WLSettings::Num(World.UnlockLevel) });
				MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
				return false;
			}
			// 69.5: removed in this menu session; the world list follows at the next level
			const UWLWorldStore* Store = WorldStore(this);
			if (World.bDownloadable && (!Store || !Store->IsMounted(World.Map)))
			{
				WorkoutMessage = WLSettings::Format(TEXT("{0} ist nicht mehr installiert"), { T(*World.Name) });
				MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
				return false;
			}
			// 130.6: an optional world whose pack is not installed downloads in the world page first
			const UWLContentStore* Packs = ContentStore(this);
			if (WLWorlds::NeedsPackDownload(World, Packs && Packs->IsMounted(World.Map)))
			{
				WorkoutMessage = WLSettings::Format(TEXT("{0}: im Weltmenü laden"), { T(*World.Name) });
				MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
				return false;
			}
			break;
		}
	}
	return BeginLoad(Map);
}

AWLHud::EWizardMode AWLHud::PickMode = AWLHud::EWizardMode::Free;
FString AWLHud::PickWorkout;

// 106.5: '#' (Shift+3) writes the moment into Saved/Problems: world, rider pose, camera, look and the window, so
// -wlproblem=<file> can bring the picture back. Everything the image depends on is in the file
void AWLHud::SaveProblemReport()
{
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	if (!Bike)
	{
		return;
	}
	FWLProblem P;
	P.Map = UGameplayStatics::GetCurrentLevelName(this);
	P.Date = FDateTime::UtcNow().ToIso8601();
	GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), P.AppVersion, GGameIni);
	P.EngineVersion = FEngineVersion::Current().ToString();
	P.Location = Bike->GetActorLocation();
	P.Rotation = Bike->GetActorRotation();
	Bike->CaptureCamera(P.CameraLocation, P.CameraRotation, P.Fov);
	P.CameraView = Bike->GetCameraView();
	if (const AWLRoad* Road = Bike->GetRoad())
	{
		if (Road->GetRoutes().IsValidIndex(Road->GetActiveRoute()))
		{
			P.Route = Road->GetRoutes()[Road->GetActiveRoute()].Name;
		}
		// lap distance when on the route, the edge's own distance in the lead-in or off the route
		const float LapCm = Bike->GetLapPositionCm();
		P.Km = (LapCm >= 0.f ? LapCm : Bike->GetRouteDistanceCm()) / 100000.f;
		P.Edge = Bike->GetCurrentEdge();
	}
	const UWLProfile& Profile = UWLProfile::Get();
	P.Detail = WLDetail::Get();
	P.TimeOfDay = Profile.TimeOfDay;
	P.Weather = Profile.Weather;
	P.Season = Profile.Season;
	P.Liveliness = Profile.Liveliness;
	P.Bike = Profile.EquippedBike;
	P.Kit = Profile.EquippedKit;
	P.FpsLimit = Profile.FpsLimit;
	if (const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		const FIntPoint Res = Settings->GetScreenResolution();
		P.ResolutionX = Res.X;
		P.ResolutionY = Res.Y;
		P.RenderScale = FMath::RoundToInt(Settings->ScalabilityQuality.ResolutionQuality);
	}
	FString Json;
	WLProblem::Serialize(P, Json);
	const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Problems"));
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FDateTime Now = FDateTime::UtcNow();
	const FString Name = FString::Printf(TEXT("problem-%s-%s.json"), *P.Map, *Now.ToString(TEXT("%Y%m%d-%H%M%S")));
	// (the millisecond rides in the JSON date; a second save in the same second overwrites the earlier file)
	const FString File = FPaths::Combine(Dir, Name);
	if (!FFileHelper::SaveStringToFile(Json, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL problem: could not write %s"), *File);
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("WL problem: saved %s (%s %.0f, %.0f, %.0f)"), *FPaths::ConvertRelativePathToFull(File), *P.Map,
		P.Location.X, P.Location.Y, P.Location.Z);
	Message(WLSettings::Format(TEXT("Problem gespeichert: {0}"), { Name }), 6.f);
}

// 106.5: the report's look and pose: time of day, weather, season and liveliness go into the profile for this
// session (the old values are put back in EndPlay), the detail level is applied without saving the profile, the
// rider's frame and jersey are put back, the camera stands where it was
void AWLHud::ApplyProblemReport(AWLBike& Bike)
{
	UWLProfile& Profile = UWLProfile::Get();
	if (!bProblemApplied)
	{
		bProblemApplied = true;
		ProblemOldTimeOfDay = Profile.TimeOfDay;
		ProblemOldWeather = Profile.Weather;
		ProblemOldSeason = Profile.Season;
		ProblemOldLiveliness = Profile.Liveliness;
		ProblemOldBike = Profile.EquippedBike;
		ProblemOldKit = Profile.EquippedKit;
		ProblemOldDetail = WLDetail::Get();
		if (const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
		{
			ProblemOldRenderScale = Settings->ScalabilityQuality.ResolutionQuality;
		}
	}
	Profile.TimeOfDay = FMath::Clamp(Problem.TimeOfDay, 0, WLDayNight::NumModes - 1);
	Profile.Weather = FMath::Clamp(Problem.Weather, 0, WLWeather::NumModes - 1);
	Profile.Season = FMath::Clamp(Problem.Season, 0, WLSeason::NumModes - 1);
	const bool bLifeChanged = Profile.Liveliness != FMath::Clamp(Problem.Liveliness, 0, WLLife::NumLevels - 1);
	Profile.Liveliness = FMath::Clamp(Problem.Liveliness, 0, WLLife::NumLevels - 1);
	WLDetail::Set(GetWorld(), FMath::Clamp(Problem.Detail, 0, WLDetail::NumLevels - 1), false, !bLifeChanged);
	const FWLGearItem* Frame = WLGear::Find(Problem.Bike);
	if (Frame && Frame->Slot == EWLGearSlot::Frame && Frame->Id != Profile.EquippedBike)
	{
		Profile.EquippedBike = Frame->Id;
		Bike.ReloadBikeMeshes();
	}
	const FWLGearItem* Kit = WLGear::Find(Problem.Kit);
	if (Kit && Kit->Slot == EWLGearSlot::Jersey && Kit->Id != Profile.EquippedKit)
	{
		Profile.EquippedKit = Kit->Id;
	}
	Bike.RefreshRider();
	if (bLifeChanged)
	{
		// the road lays its decor from the liveliness; a full rebuild covers a detail change as well
		// (Set above skips its own detail rebuild then)
		WLDetail::CancelDeferred();
		WLDetail::Rebuild(GetWorld());
	}
	Bike.ApplyProblem(Problem.Location, Problem.Rotation, Problem.CameraLocation, Problem.CameraRotation,
		FMath::Clamp(Problem.Fov, 10.f, 170.f), Problem.CameraView);
	const UGameUserSettings* NowSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	const FIntPoint NowRes = NowSettings ? NowSettings->GetScreenResolution() : FIntPoint::ZeroValue;
	UE_LOG(LogTemp, Display, TEXT("WL problem: restored %s (%.0f, %.0f, %.0f), detail %d, report %dx%d at %d %% (now %dx%d at %d %%), saved %s, version %s"),
		*Problem.Map, Problem.Location.X, Problem.Location.Y, Problem.Location.Z, WLDetail::Get(), Problem.ResolutionX,
		Problem.ResolutionY, Problem.RenderScale, NowRes.X, NowRes.Y,
		NowSettings ? FMath::RoundToInt(NowSettings->ScalabilityQuality.ResolutionQuality) : 0, *Problem.Date, *Problem.AppVersion);
	Message(WLSettings::Format(TEXT("Problem geladen: {0}"), { Problem.Map }), 5.f);
}

bool AWLHud::BeginLoad(const FString& Map)
{
	if (bLoadPending)
	{
		return false;
	}
	// 106.18: a detail level picked in the pause menu is saved before the world goes; the new map builds with it
	WLDetail::CommitDeferred();
	bLoadPending = true;
	LoadMap = Map;
	LoadFrame = GFrameCounter + 1; // timers do not tick in the pause menu, the HUD does
	LoadingWorld = WorldNameOf(Map);
	bLoadingLevel = false; // the new world's route is only known after loading
	LoadingUntil = GetWorld()->GetUnpausedTimeSeconds() + 30.f;
	UE_LOG(LogTemp, Display, TEXT("WL loading %s"), *Map);
	return true;
}

void AWLHud::LoadWorkoutLibrary()
{
	Workouts.Reset();
	WorkoutGroups.Reset();
	// Duration, average FTP fraction and blocks are shown in the picker (14.3)
	for (const FString& File : FWLWorkout::Files())
	{
		FWLWorkout Loaded;
		FString Error;
		if (!FWLWorkout::Load(File, Loaded, Error))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL workout %s: %s"), *FWLWorkout::ResolvePath(File), *Error);
			continue; // broken file stays out of the list; StartWorkout reports the error if it is called anyway
		}
		const int32 Percent = FMath::RoundToInt32(WLWorkout::Intensity(Loaded) * 100.f);
		FString Value = WLWorkout::Clock(Loaded.Duration());
		if (Percent > 0)
		{
			Value += FString::Printf(TEXT(" · %d %% FTP"), Percent);
		}
		// 93.1: target type, file format and source folder per row — a .fit pulse step holds the ERG at an
		// estimate while a .zwo follows its power targets, and both can share name and length (the two
		// 80-minute entries of 18.11.2026 were confused exactly there)
		const FString Heart = FString(TEXT("♥ ")) + T(TEXT("Puls"));
		FString Marker;
		switch (WLWorkout::TargetType(Loaded))
		{
		case WLWorkout::ETarget::Power: Marker = T(TEXT("Watt")); break;
		case WLWorkout::ETarget::Heart: Marker = Heart; break;
		case WLWorkout::ETarget::Mixed: Marker = Heart + TEXT(" + ") + T(TEXT("Watt")); break;
		default: break; // only free-ride steps: nothing to name
		}
		if (!Marker.IsEmpty())
		{
			Value += FString::Printf(TEXT(" · %s"), *Marker);
		}
		Value += FString::Printf(TEXT(" · %s · %s"), *FPaths::GetExtension(File).ToUpper(),
			FPaths::IsRelative(File) ? TEXT("Workouts") : TEXT("Downloads"));
		Workouts.Add({ File, Loaded.Name.IsEmpty() ? FPaths::GetBaseFilename(File) : Loaded.Name,
			Value, Loaded.Description, WLWorkout::Blocks(Loaded, UWLProfile::Get().MaxHeartRate), Loaded.Category, WLWorkout::Profile(Loaded) });
	}
	// 24.9: group once for the category tiles and the filtered list; each tile shows its first session
	{
		TArray<FString> Categories;
		for (const FWorkoutEntry& Entry : Workouts)
		{
			Categories.Add(Entry.Category);
		}
		for (const TPair<FString, TArray<int32>>& Group : WLWorkout::GroupCategories(Categories))
		{
			const TArray<int32>& Indices = Group.Value;
			WorkoutGroups.Add({ Group.Key, Indices, Workouts[Indices[0]].Profile });
		}
	}
	// 57.1: a reload while the picker is open keeps the selection inside the shorter or longer list
	WorkoutCategory = FMath::Clamp(WorkoutCategory, 0, FMath::Max(WorkoutGroups.Num() - 1, 0));
	if (Menu == EMenu::Workouts)
	{
		MenuIndex = FMath::Clamp(MenuIndex, 0, FMath::Max(MenuRows().Num() - 1, 0));
	}
}

void AWLHud::Message(const FString& Text, float Seconds)
{
	// Append to a still-visible message instead of swallowing it
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < MessageUntil && (WorkoutMessage == Text || WorkoutMessage.EndsWith(FString(TEXT("\n")) + Text)))
	{
		MessageUntil = Now + Seconds; // the same text twice is no news, only the time is extended
		return;
	}
	WorkoutMessage = Now < MessageUntil ? WorkoutMessage + TEXT("\n") + Text : Text;
	MessageUntil = Now + Seconds;
}

void AWLHud::FetchUpdate()
{
	// 114.2: once per program start, never in a check run or an unattended shot (no network there). With the
	// statistics switch on the answer of api/start.php also counts this start (anonymous install id); off
	// only api/version.json is fetched. Either way a newer release shows up as a row in the mode menu.
	static bool bFetched = false;
	if (bFetched || FApp::IsUnattended())
	{
		return;
	}
	bFetched = true;
	FString Base = WLUpdate::DefaultBase();
	FParse::Value(FCommandLine::Get(), TEXT("wlupdatesource="), Base);
	Base.RemoveFromEnd(TEXT("/"));
	// The same rule as the world index and the relay: TLS, or plain HTTP to this machine only
	if (!WLNet::PasswordAllowed(Base))
	{
		return;
	}
	UWLProfile& Profile = UWLProfile::Get();
	const FString Id = Profile.bSendStatistics ? Profile.EnsureInstallId() : FString();
	const FString Version = UWLWorldStore::RunningBase();
	const FString Url = WLUpdate::StartUrl(Base, Id, Version, WLUpdate::PlatformName());
	UE_LOG(LogTemp, Display, TEXT("WL update: asking %s (%s)"), *Url, Id.IsEmpty() ? TEXT("version only") : TEXT("with install id"));
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(WLNet::HttpTimeoutS);
	TWeakObjectPtr<AWLHud> WeakThis(this);
	Request->OnProcessRequestComplete().BindLambda([WeakThis, Version](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!bConnected || !Response.IsValid() || Response->GetResponseCode() != 200)
		{
			UE_LOG(LogTemp, Display, TEXT("WL update: no answer (HTTP %d)"), Response.IsValid() ? Response->GetResponseCode() : 0);
			return;
		}
		WLUpdate::FInfo Info;
		if (!WLUpdate::Parse(Response->GetContentAsString(), Info))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL update: unreadable answer"));
			return;
		}
		const bool bNewer = WLUpdate::IsNewer(Info.Version, Version);
		UE_LOG(LogTemp, Display, TEXT("WL update: latest %s, running %s%s"), *Info.Version, *Version,
			bNewer ? TEXT(" (update available)") : TEXT(""));
		if (!bNewer)
		{
			return;
		}
		// The result is process-wide: a HUD built later (after a level change, or after this answer arrived)
		// reads it from WLUpdate::Result() when it builds the mode page
		WLUpdate::Result() = { true, Info.Version, Info.Url };
		AWLHud* Hud = WeakThis.Get();
		if (!Hud)
		{
			return;
		}
		if (Hud->Menu == EMenu::Main)
		{
			// The row appears right before "Online fahren"; a selection in or below that row moves down with it
			const TArray<FMenuRow> Rows = Hud->MenuRows();
			const int32 Online = Rows.IndexOfByPredicate([](const FMenuRow& Row) { return Row.Item == EItem::Online; });
			if (Online != INDEX_NONE && Hud->MenuIndex >= Online - 1)
			{
				++Hud->MenuIndex;
			}
		}
		Hud->Message(WLSettings::Format(TEXT("Neue Version {0} verfügbar – im Hauptmenü „Download öffnen“"), { Info.Version }), 20.f);
	});
	Request->ProcessRequest();
}

void AWLHud::BeginPlay()
{
	Super::BeginPlay();
	LastLevel = UWLProfile::Get().Level();
	Widget = CreateWidget<UWLHudWidget>(PlayerOwner, UWLHudWidget::StaticClass());
	Widget->Hud = this;
	Widget->AddToViewport();
	// 25.6 -wlframes: a screenshot with the HUD every frame, menus and pauses included, for the demo video
	// (Scripts/make_demo_video.sh). On the core ticker, which also runs while the game is paused; once per run.
	if (!FramesTicker.IsValid() && FParse::Param(FCommandLine::Get(), TEXT("wlframes")))
	{
		FramesTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { FScreenshotRequest::RequestScreenshot(true); return true; }));
	}
	LoadWorkoutLibrary();
	RefreshStravaLogin();
	FetchUpdate();
	RideStartSeconds = GetWorld()->GetTimeSeconds();
	RideStartXp = UWLProfile::Get().Xp;
	FinishedWorkout.Reset(); // a new world starts a new ride
	ApplyFpsLimit(); // the engine does not remember t.MaxFPS itself
	const TCHAR* Cmd = FCommandLine::Get();
	// Loading screen with world and route; it covers the first two seconds of the new world.
	// The start map is no world: it shows the menu right away, without a loading panel over it
	LoadingWorld = WorldNameOf(UGameplayStatics::GetCurrentLevelName(this));
	bLoadingLevel = true;
	const bool bStartMap = UGameplayStatics::GetCurrentLevelName(this) == WLStartMap;
	LoadingUntil = bStartMap ? 0.f : GetWorld()->GetUnpausedTimeSeconds() + 2.f; // menus pause world time
	// 130.3: app + packs: the gate checks the index and loads missing packs before the menu opens. A cached
	// index whose packs are all installed lets the gate pass at once (offline start is a no-op); the index is
	// still fetched in the background to refresh the cache.
	if (bStartMap && WLContentStore::GateEnabled())
	{
		if (UWLContentStore* Store = ContentStore(this))
		{
			Store->FetchIndex();
			if (!Store->HasIndex() || Store->GetMissingBytes() > 0)
			{
				bContentGate = true;
				bContentFailed = false;
				ContentTotalBytes = -1;
				UE_LOG(LogTemp, Display, TEXT("WL content: gate on, %d packs installed"), Store->GetInstalled().Num());
			}
		}
	}
	// 72.6: a route video starts on the start line, the loading panel would cover its first two seconds
	float MovieShot = 0.f;
	bMovie = (FParse::Value(Cmd, TEXT("wlshots="), MovieShot) && MovieShot > 0.f)
		|| (FParse::Value(Cmd, TEXT("wlshotsm="), MovieShot) && MovieShot > 0.f);
	if (bMovie)
	{
		LoadingUntil = 0.f;
	}
	if (FParse::Param(Cmd, TEXT("wlloading")))
	{
		LoadingUntil = GetWorld()->GetUnpausedTimeSeconds() + 3600.f; // for screenshots
	}
	bShowKeys = FParse::Param(Cmd, TEXT("wlkeys")); // key overview for screenshots
	// 130.6: -wlworldpack=<Map>[:N] selects that world on the worlds page and presses Enter N times (default 1;
	// the second press waits for the world's pack to be mounted, for the same-session load)
	FString PackFlag;
	if (FParse::Value(Cmd, TEXT("wlworldpack="), PackFlag))
	{
		FString PackCount;
		if (PackFlag.Split(TEXT(":"), &DevWorldPack, &PackCount) && PackCount.IsNumeric())
		{
			DevWorldPackPresses = FMath::Max(1, FCString::Atoi(*PackCount));
		}
		else
		{
			DevWorldPack = PackFlag;
		}
	}
	bHideAccount = FParse::Param(Cmd, TEXT("wlnoaccount")); // the demo video shows no real account name
	bPointerDev = FParse::Param(Cmd, TEXT("wlpointer")); // 36.2: pointer stays visible, for trying it out
	FParse::Value(Cmd, TEXT("wltip="), DevTipChip); // 40.1: the hover tip of one chip, for screenshots
	DevTipChip = DevTipChip >= 0 && DevTipChip < ChipCount ? DevTipChip : -1;
	PointerPos = FSlateApplication::Get().GetCursorPos(); // no pointer until the mouse really moves
	// 106.5: -wlproblemsave=<s> writes the report of the '#' key at that game second (tests, clips); read once per
	// process, so a world switch does not start the timer again. -wlproblem=<file> is read before the start
	// decision: only a valid report suppresses the start flow, a broken file leaves the normal start
	if (bFirstStart)
	{
		FParse::Value(Cmd, TEXT("wlproblemsave="), DevProblemSaveAt);
	}
	FString ProblemFile;
	const FString ProblemPath = FParse::Value(Cmd, TEXT("wlproblem="), ProblemFile, false) && !ProblemFile.IsEmpty()
		? FPaths::ConvertRelativePathToFull(FPaths::IsRelative(ProblemFile) ? FPaths::Combine(FPaths::ProjectDir(), ProblemFile) : ProblemFile)
		: FString();
	const bool bProblemCommand = !ProblemPath.IsEmpty();
	bool bProblemValid = false;
	if (bProblemCommand)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *ProblemPath))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL problem: %s cannot be read"), *ProblemPath);
		}
		else if (!WLProblem::Parse(Json, Problem))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL problem: %s is no complete problem report"), *ProblemPath);
		}
		else
		{
			const FWLWorld* World = WLWorldForMap(Problem.Map);
			if (!World)
			{
				if (const UWLWorldStore* Store = WorldStore(this))
				{
					World = Store->GetInstalled().FindByPredicate([this](const FWLWorld& W) { return W.Map == Problem.Map; });
				}
			}
			if (Problem.Map == WLStartMap || !World)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL problem: %s names the unknown world %s"), *ProblemPath, *Problem.Map);
			}
			else
			{
				bProblemValid = true;
			}
		}
	}
	const bool bDevStart = FCString::Strifind(Cmd, TEXT("-wlshot=")) || FCString::Strifind(Cmd, TEXT("-wlshots")) /* also -wlshotsm= */
		|| FCString::Strifind(Cmd, TEXT("-wlstartkm=")) || FCString::Strifind(Cmd, TEXT("-wlworkout="))
		|| FCString::Strifind(Cmd, TEXT("-wlftptest=")) || FCString::Strifind(Cmd, TEXT("-wlsummary"))
		|| FCString::Strifind(Cmd, TEXT("-wlriders="))
		|| bProblemValid || FParse::Param(Cmd, TEXT("wlphoto"))
		|| FParse::Param(Cmd, TEXT("wlraceonline"))
		|| FParse::Param(Cmd, TEXT("wlrace")) || FParse::Param(Cmd, TEXT("wlgroup"));
	// measurement runs do not update FTP; the real evaluation comes from the menu
	bDevRide = FCString::Strifind(Cmd, TEXT("-wlshot=")) || FCString::Strifind(Cmd, TEXT("-wlshots")) /* also -wlshotsm= */
		|| FCString::Strifind(Cmd, TEXT("-wlwatts=")) || FCString::Strifind(Cmd, TEXT("-wlstartkm="))
		|| FCString::Strifind(Cmd, TEXT("-wlftptest="))
		|| FCString::Strifind(Cmd, TEXT("-wlsummary")) || FCString::Strifind(Cmd, TEXT("-wlriders="))
		|| bProblemValid || DevProblemSaveAt >= 0.f
		|| FParse::Param(Cmd, TEXT("wlrace")) || FParse::Param(Cmd, TEXT("wlraceonline"))
		|| FParse::Param(Cmd, TEXT("wlgroup"));
	const bool bMain = FParse::Param(Cmd, TEXT("wlmainmenu")) || MenuAfterLoad != EMenu::None || (bFirstStart && !bDevStart);
	// The start flow (24.2) begins at the devices: devices -> mode -> world -> route
	Menu = MenuAfterLoad != EMenu::None ? MenuAfterLoad
		: bMain ? EMenu::Pairing : bFirstStart && FParse::Param(Cmd, TEXT("wlmenu")) ? EMenu::Pause : EMenu::None;
	MenuAfterLoad = EMenu::None;
	if (FParse::Param(Cmd, TEXT("wlgarage")))
	{
		Menu = EMenu::Settings; // for screenshots, like -wlmainmenu
		SettingsTab = 1;
	}
	if (FParse::Param(Cmd, TEXT("wlsettings")))
	{
		Menu = EMenu::Settings; // for screenshots
	}
	// 55.1: the routes page of the world that is open, for screenshots
	if (FParse::Param(Cmd, TEXT("wlroutes")))
	{
		Menu = EMenu::Routes;
	}
	// 50.2: the HUD page on the display tab, for screenshots; -wlhudmode=N opens it on another mode's list
	if (FParse::Param(Cmd, TEXT("wlhudpage")))
	{
		Menu = EMenu::Settings;
		SettingsTab = 3;
		int32 ShownMode = 0;
		FParse::Value(Cmd, TEXT("wlhudmode="), ShownMode);
		HudModeChoice = FMath::Clamp(ShownMode, 0, WLHudElements::NumModes - 1);
		OpenSub(EMenu::Hud);
	}
	if (int32 Tab = 0; FParse::Value(Cmd, TEXT("wltab="), Tab))
	{
		SettingsTab = FMath::Clamp(Tab, 0, SettingsTabCount - 1); // -wltab=2: open on the trainer tab
	}
	if (FParse::Param(Cmd, TEXT("wlpairing")))
	{
		Menu = EMenu::Pairing; // for screenshots; the first tick starts Bluetooth
	}
	// -wldevices opens the device list of a channel for screenshots; the value needs FParse::Value, because
	// FParse::Param only accepts the bare switch (-wldevices=cadence|pulse would be skipped)
	FString DevicesFlag;
	if (FParse::Value(Cmd, TEXT("wldevices="), DevicesFlag) || FParse::Param(Cmd, TEXT("wldevices")))
	{
		Menu = EMenu::Pairing;
		OpenSub(EMenu::Devices);
		DeviceChannel = DevicesFlag.Equals(TEXT("pulse"), ESearchCase::IgnoreCase) ? WLBle::EChannel::HeartRate
			: DevicesFlag.Equals(TEXT("cadence"), ESearchCase::IgnoreCase) ? WLBle::EChannel::Cadence
			: WLBle::EChannel::Power;
	}
	if (FParse::Param(Cmd, TEXT("wlmode")))
	{
		Menu = EMenu::Pairing; // step 2 for screenshots, reached from the devices like in the flow
		OpenSub(EMenu::Main);
	}
	if (FParse::Param(Cmd, TEXT("wlhistory")))
	{
		BuildHistory();
		Menu = EMenu::History; // for screenshots
		MenuIndex = HistoryRows.Num() - 1;
	}
	// Subpages of the main menu (14.1) for screenshots
	if (FParse::Param(Cmd, TEXT("wlworlds")))
	{
		Menu = EMenu::Worlds;
	}
	if (FParse::Param(Cmd, TEXT("wlroutes")))
	{
		Menu = EMenu::Routes;
		MenuIndex = 0; // first route card
	}
	// 84.1: -wlstartpoint=N preselects a start point on the route cards, together with -wlroutes (screenshots)
	if (int32 Start = 0; FParse::Value(Cmd, TEXT("wlstartpoint="), Start))
	{
		RouteStart = FMath::Clamp(Start, 0, FMath::Max(0, WLStartPoints(UGameplayStatics::GetCurrentLevelName(this)).Num() - 1));
	}
	if (FParse::Param(Cmd, TEXT("wlworkouts")))
	{
		Menu = EMenu::Workouts;
		// 24.9: -wlworkoutcat=3 opens the picker on another category tile (for screenshots)
		int32 Tile = 0;
		if (FParse::Value(Cmd, TEXT("wlworkoutcat="), Tile))
		{
			WorkoutCategory = FMath::Clamp(Tile, 0, FMath::Max(0, WorkoutGroups.Num() - 1));
		}
	}
	if (FParse::Param(Cmd, TEXT("wlprofilseite")))
	{
		Menu = EMenu::Profile;
	}
	// 11.6: account page with sample data for screenshots
	if (FParse::Param(Cmd, TEXT("wlaccount")))
	{
		const UWLProfile& Profile = UWLProfile::Get();
		AccountEmailDraft = Profile.AccountEmail.IsEmpty() || bHideAccount ? FString(TEXT("kunde@example.com")) : Profile.AccountEmail;
		AccountPasswordDraft = TEXT("geheim123");
		Menu = EMenu::Account;
		MenuIndex = 1; // the e-mail row, so the text box shows it
		if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
		{
			Net->CheckAccount(); // 11.8: as when the page is opened by hand
		}
	}
	// 58.3: Strava page with a sample client id for screenshots
	if (WLSettings::PrivateServices() && FParse::Param(Cmd, TEXT("wlstrava")))
	{
		StravaClientIdDraft = TEXT("12345");
		StravaSecretDraft = TEXT("geheim");
		Menu = EMenu::Strava;
		MenuIndex = 1; // the client id row, so the text box shows it
	}
	// 11.6: -wllogin sends that account right away instead of typing it (evidence run without hands)
	if (FParse::Param(Cmd, TEXT("wllogin")))
	{
		if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
		{
			Net->Login(AccountEmailDraft, AccountPasswordDraft, false);
		}
	}
	// Mode pages (18.4) for screenshots
	if (FParse::Param(Cmd, TEXT("wlracepage")))
	{
		Menu = EMenu::Race;
	}
	if (FParse::Param(Cmd, TEXT("wlgrouppage")))
	{
		Menu = EMenu::Group;
	}
	if (FParse::Param(Cmd, TEXT("wlftppage")))
	{
		Menu = EMenu::FtpTest;
	}
	// 106.5: -wlproblem=<file>: the report written with '#' comes back. Another world loads first; the HUD of that
	// world reads the flag again and then applies the pose, and this world's HUD waits in bProblemPending for its road
	if (bProblemValid)
	{
		if (Problem.Map != UGameplayStatics::GetCurrentLevelName(this))
		{
			UE_LOG(LogTemp, Display, TEXT("WL problem: loading %s from %s"), *Problem.Map, *ProblemPath);
			BeginLoad(Problem.Map);
		}
		else
		{
			bProblemPending = true;
		}
	}
	else if (bProblemCommand)
	{
		Message(T(TEXT("Problem-Datei nicht gelesen – siehe Log")), 8.f);
	}
	if (Menu == EMenu::Worlds)
	{
		SelectRow(EItem::World, CurrentWorld(this)); // the loaded world is the first row at the top
	}
	if (Menu == EMenu::Workouts)
	{
		SelectRow(EItem::Workout, Workouts.IsEmpty() ? INDEX_NONE : 0); // for the screenshot the first session instead of "Free Ride"
		if (FParse::Value(Cmd, TEXT("wlsearch="), WorkoutQuery) && !WorkoutQuery.IsEmpty())
		{
			MenuIndex = 0; // the filtered list starts at its first hit, not at the old row number
		}
	}
	float SummaryAt = 0.f;
	if (FParse::Value(Cmd, TEXT("wlsummary="), SummaryAt))
	{
		bDevSummary = SummaryAt >= 0.f; // the world keeps running so -wlshot still triggers
		DevSummaryAt = SummaryAt;       // for screenshots: show the summary only after this ride time
	}
	else if (FParse::Param(Cmd, TEXT("wlsummary")))
	{
		bDevSummary = true;
		Menu = EMenu::Summary; // for screenshots; the rows are created in the first tick once the bike is still
	}
	bFirstStart = false;
	float Elapsed = 0.f;
	if (bWorkoutCmdRead)
	{
		Workout = MoveTemp(CarriedWorkout);
		Elapsed = CarriedElapsed;
		bErg = bCarriedErg;
		WorkoutPercent = CarriedPercent;
	}
	else
	{
		bWorkoutCmdRead = true;
		FString Path, Error;
		if (!FParse::Value(Cmd, TEXT("wlworkout="), Path, false))
		{
			// -wlftptest=1|2 starts an FTP test directly (for screenshots)
			int32 DevFtpTest = 0;
			if (FParse::Value(Cmd, TEXT("wlftptest="), DevFtpTest) && DevFtpTest >= 1 && DevFtpTest <= 2)
			{
				StartFtpTest(DevFtpTest == 1 ? EWLFtpTest::Ramp : EWLFtpTest::TwentyMin);
			}
			return;
		}
		if (!FWLWorkout::Load(Path, Workout, Error))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL workout %s: %s"), *FWLWorkout::ResolvePath(Path), *Error);
			WorkoutMessage = WLSettings::Format(TEXT("Workout nicht geladen: {0}\n{1}"), { FPaths::GetCleanFilename(Path), Error });
			MessageUntil = GetWorld()->GetTimeSeconds() + 10.f;
			return;
		}
		FParse::Value(Cmd, TEXT("wlworkoutskip="), Elapsed); // -wlworkoutskip=620: start at second 620 (for screenshots)
	}
	if (Workout.Segments.IsEmpty())
	{
		return;
	}
	WorkoutStart = GetWorld()->GetTimeSeconds() - Elapsed;
	WorkoutTarget = Workout.TargetAt(Elapsed, 1.f);
	// 35.2: -wlbias=104 starts with the workout basis at 104 %, so a screenshot shows the adjustment
	float DevBias = 0.f;
	if (FParse::Value(Cmd, TEXT("wlbias="), DevBias) && DevBias > 0.f)
	{
		WorkoutPercent = FMath::Clamp(FMath::RoundToInt(DevBias), WorkoutPercentMin, WorkoutPercentMax);
	}
	UE_LOG(LogTemp, Display, TEXT("WL workout: %s, %d segments, %.0f min, from %.0f s, %s"),
		*Workout.Name, Workout.Segments.Num(), Workout.Duration() / 60.f, Elapsed, TargetText(Workout));
}

void AWLHud::ApplyHudStyle()
{
	// 39.1: the style is read while the widget builds, so a change rebuilds it. Ride, workout and menu
	// state stay in the HUD; only the displayed look is replaced.
	if (!Widget || !PlayerOwner)
	{
		return;
	}
	Widget->RemoveFromParent();
	Widget->Hud = nullptr;
	Widget = CreateWidget<UWLHudWidget>(PlayerOwner, UWLHudWidget::StaticClass());
	if (!Widget)
	{
		return;
	}
	Widget->Hud = this;
	Widget->AddToViewport();
}

void AWLHud::EndPlay(const EEndPlayReason::Type Reason)
{
	// 106.5: the problem view's look was for this world only; put the profile back (the detail level was never saved)
	if (bProblemApplied)
	{
		bProblemApplied = false;
		UWLProfile& Profile = UWLProfile::Get();
		Profile.TimeOfDay = ProblemOldTimeOfDay;
		Profile.Weather = ProblemOldWeather;
		Profile.Season = ProblemOldSeason;
		Profile.Liveliness = ProblemOldLiveliness;
		Profile.EquippedBike = ProblemOldBike;
		Profile.EquippedKit = ProblemOldKit;
		if (UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
		{
			Settings->SetOverallScalabilityLevel(ProblemOldDetail);
			Settings->SetResolutionScaleValueEx(ProblemOldRenderScale);
		}
	}
	// End of PIE or quit: reset everything, the next PIE session reads the start option again
	bWorkoutCmdRead = Reason != EEndPlayReason::EndPlayInEditor && Reason != EEndPlayReason::Quit;
	CarriedWorkout = bWorkoutCmdRead ? Workout : FWLWorkout();
	CarriedElapsed = GetWorld()->GetTimeSeconds() - WorkoutStart;
	bCarriedErg = bErg;
	CarriedPercent = bWorkoutCmdRead ? WorkoutPercent : 100;
	if (Reason == EEndPlayReason::EndPlayInEditor || Reason == EEndPlayReason::Quit)
	{
		bFirstStart = true; // the next PIE session starts in the main menu again
		// A mode picked but never started must not leak into the next session (the statics survive)
		PickMode = EWizardMode::Free;
		PickWorkout.Reset();
		if (Reason == EEndPlayReason::Quit)
		{
			WLDetail::CommitDeferred(); // 106.18: window close or Cmd+Q still saves a pending detail level
		}
		else
		{
			WLDetail::CancelDeferred(); // 106.18: a PIE session does not carry a pending choice over
		}
	}
	if (IsMenuOpen())
	{
		SetMenuMotionBlur(true); // the cvar is process-wide, otherwise the editor would stay without blur after PIE
		SetMenuInput(false);     // same for the released mouse
	}
	else
	{
		SetPointer(PlayerOwner, false); // 36.2: the ride pointer does not outlive the ride
	}
	if (Widget)
	{
		Widget->RemoveFromParent(); // in case the HUD is replaced without a world change
	}
	// -wlframes: the core ticker outlives the world, drop it here; the next HUD (world switch) adds it again
	if (FramesTicker.IsValid())
	{
		FTSTicker::RemoveTicker(FramesTicker);
		FramesTicker.Reset();
	}
	Super::EndPlay(Reason);
}

void AWLHud::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Cursor and clicks only in menus; without this the mouse stays trapped in the engine capture.
	// Before TickPointer: after a menu closes the ride pointer must see the state it left behind
	if (IsMenuOpen() != bMenuInput)
	{
		SetMenuInput(IsMenuOpen());
	}
	// 36.2: right after that, because photo mode and menus hide it again
	TickPointer(PlayerOwner);
	// 130.3: the content gate blocks the menu until every pack is installed and mounted
	if (bContentGate)
	{
		while (WLBle::TakeButton() != WLBle::EButton::None)
		{
		}
		TickContentGate();
		return;
	}
	// Photo mode: the camera takes the keys, the HUD is idle (no H, E, M, no lane)
	if (const AWLBike* PhotoBike = Cast<AWLBike>(GetOwningPawn()); PhotoBike && PhotoBike->InPhotoMode())
	{
		while (WLBle::TakeButton() != WLBle::EButton::None)
		{
		} // keys pressed in photo mode expire instead of piling up for the ride
		TickWorkout(); // 111.1: the world stands still here too, so the trainer has to let go as in the menu
		return;
	}
	// Scheduled world change: only once the loading screen has been drawn for one frame
	if (bLoadPending && GFrameCounter >= LoadFrame)
	{
		bLoadPending = false;
		const FString Map = LoadMap;
		LoadMap.Reset();
		// 69.2: by the full path, a downloaded world lives under its own mount point (/<Id>/Maps/<Id>)
		const FWLWorld* World = WLWorldForMap(Map);
		// 69.5: a world installed in this menu session mounts at once but joins the list only with the next level
		if (!World)
		{
			if (const UWLWorldStore* Store = WorldStore(this))
			{
				World = Store->GetInstalled().FindByPredicate([&Map](const FWLWorld& W) { return W.Map == Map; });
			}
		}
		UGameplayStatics::OpenLevel(this, World ? FName(*World->MapPath) : FName(*Map));
		while (WLBle::TakeButton() != WLBle::EButton::None)
		{
		} // clicks pressed while the level loads must not fire in the next ride
		return;
	}
	if (DevProblemSaveAt >= 0.f && GetWorld()->GetTimeSeconds() >= DevProblemSaveAt)
	{
		DevProblemSaveAt = -1.f;
		SaveProblemReport();
	}
	// 106.5: a problem report waits for the world's road, then puts rider and camera where the report had them
	if (bProblemPending)
	{
		if (AWLBike* ProblemBike = Cast<AWLBike>(GetOwningPawn()); ProblemBike && ProblemBike->GetRoad())
		{
			bProblemPending = false;
			ApplyProblemReport(*ProblemBike);
		}
	}
	// The ride keys first: E, ±1 % and the skip then apply to this frame's workout target, as they always did
	TickRideActions();
	TickWorkoutButtons(PlayerOwner); // the percent buttons land before the target, like the arrows
	TickWorkout();
	// 101.1: a battery under 10 % is worth one line per device; the device list is small, but copying it
	// every frame is pointless, so this runs every ten seconds
	const float NowSeconds = GetWorld()->GetTimeSeconds();
	if (NowSeconds >= NextLowBatteryCheck)
	{
		NextLowBatteryCheck = NowSeconds + 10.f;
		for (const WLBle::FDevice& Device : WLAnt::AllDevices())
		{
			if (!Device.bConnected || !WLBle::IsLowBattery(Device.Battery) || LowBatteryWarned.Contains(Device.Id))
			{
				continue;
			}
			LowBatteryWarned.Add(Device.Id);
			Message(WLSettings::Format(TEXT("Batterie schwach: {0} ({1} %)"), {
				Device.Name.IsEmpty() ? Device.Id.Left(8) : Device.Name,
				WLSettings::Num(static_cast<float>(Device.Battery)) }), 10.f);
		}
	}
	// Ride traces (24.3) for the power line over the workout bars and the heart rate panel
	if (const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn()))
	{
		TickTraces(*Bike);
	}
	// Report a level-up: the bike awards XP for km, TickWorkout for workouts
	if (const int32 Level = UWLProfile::Get().Level(); Level > LastLevel)
	{
		FString Text = WLSettings::Format(TEXT("Level {0} erreicht"), { WLSettings::Num(Level) });
		for (const FWLWorld& World : WLWorldList())
		{
			if (World.UnlockLevel > LastLevel && World.UnlockLevel <= Level)
			{
				Text += WLSettings::Format(TEXT("\n{0} freigeschaltet"), { T(*World.Name) });
			}
		}
		const float Now = GetWorld()->GetTimeSeconds();
		// Do not swallow the message of a workout that just finished
		WorkoutMessage = Now < MessageUntil ? WorkoutMessage + TEXT("\n") + Text : Text;
		MessageUntil = Now + 10.f;
	}
	LastLevel = UWLProfile::Get().Level();
	APlayerController* PC = PlayerOwner;
	if (!PC)
	{
		return;
	}
	// Cursor and clicks only in menus; without this the mouse stays trapped in the engine capture
	// The chat line keeps letters from acting as keys; H (key overview) is a ride action and checks it too
	const AWLBike* Typing = Cast<AWLBike>(GetOwningPawn());
	const bool bTyping = Typing && Typing->IsTypingChat();
	if (DevSummaryAt >= 0.f && GetWorld()->GetTimeSeconds() >= DevSummaryAt)
	{
		DevSummaryAt = -1.f;
		BuildSummary();
		MenuStack.Reset(); // a dev summary is reached from nowhere, so "back" must not lead into an old page
		Menu = EMenu::Summary;
		MenuIndex = SummaryRows.Num() - 1;
	}
	// Race (8.4): countdown and start signal, then the results list opens by itself
	FWLRace& Race = FWLRace::Get();
	// 11.5: an online race takes its gun and its results from the relay, so this runs before the local tick
	if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
	{
		// -wlraceonline: headless run of the relay race, starting as soon as the relay has a session
		if (!bDevRaceStarted && Net->HasSession() && FParse::Param(FCommandLine::Get(), TEXT("wlraceonline")))
		{
			bDevRaceStarted = true;
			if (AWLGameMode* GameMode = GetWorld()->GetAuthGameMode<AWLGameMode>())
			{
				GameMode->StartRace();
			}
		}
		if (Net->IsRaceWanted())
		{
			TickOnlineRace(*Net);
		}
		else if (Race.bRelay && Race.State != FWLRace::EState::Finished)
		{
			// The relay's race ended without a result (seat lost, relay gone): nothing would ever finish it
			Race = FWLRace();
			Message(T(TEXT("Verbindung zum Server verloren – Rennen beendet.")), 8.f);
		}
	}
	Race.Tick(GetWorld()->GetTimeSeconds());
	if (Race.State == FWLRace::EState::Countdown)
	{
		RaceResultsAt = -1.f;
	}
	else if (Race.State == FWLRace::EState::Finished && RaceResultsAt < 0.f)
	{
		RaceResultsAt = GetWorld()->GetTimeSeconds() + 4.f; // let the finish message be read first
	}
	if (RaceResultsAt >= 0.f && GetWorld()->GetTimeSeconds() >= RaceResultsAt && !IsMenuOpen())
	{
		RaceResultsAt = -1.f;
		BuildSummary();
		Menu = EMenu::Summary;
		MenuIndex = 0; // the result rows are at the top
	}
	if (IsMenuOpen())
	{
		// 131.1: Click remote buttons in the menu: arrows navigate, A confirms like Enter, B goes back
		ClickMenuKeys = 0;
		for (WLBle::EButton Button = WLBle::TakeButton(); Button != WLBle::EButton::None;
			Button = WLBle::TakeButton())
		{
			switch (Button)
			{
			case WLBle::EButton::Up: ClickMenuKeys |= ClickMenuUp; break;
			case WLBle::EButton::Down: ClickMenuKeys |= ClickMenuDown; break;
			case WLBle::EButton::Left: ClickMenuKeys |= ClickMenuLeft; break;
			case WLBle::EButton::Right: ClickMenuKeys |= ClickMenuRight; break;
			case WLBle::EButton::A: ClickMenuKeys |= ClickMenuA; break;
			case WLBle::EButton::B: ClickMenuKeys |= ClickMenuB; break;
			default: break;
			}
		}
		TickMenu(PC);
		return;
	}
	// 131.1: Click remote buttons of this frame: B opens the pause menu like M, the rest are ride actions
	// (left/right steer, up/down and + / - shift gears unless ERG holds the watts, A power-up, Y thumbs up,
	// Z camera). All presses of this frame, collected once so a pause press does not reach the ride.
	bool bButtonLeft = false;
	bool bButtonRight = false;
	bool bButtonPause = false;
	bool bButtonUp = false;
	bool bButtonDown = false;
	bool bButtonPlus = false;
	bool bButtonMinus = false;
	bool bButtonA = false;
	bool bButtonY = false;
	bool bButtonZ = false;
	for (WLBle::EButton Button = WLBle::TakeButton(); Button != WLBle::EButton::None;
		Button = WLBle::TakeButton())
	{
		switch (Button)
		{
		case WLBle::EButton::Left: bButtonLeft = true; break;
		case WLBle::EButton::Right: bButtonRight = true; break;
		case WLBle::EButton::Up: bButtonUp = true; break;
		case WLBle::EButton::Down: bButtonDown = true; break;
		case WLBle::EButton::Plus: bButtonPlus = true; break;
		case WLBle::EButton::Minus: bButtonMinus = true; break;
		case WLBle::EButton::A: bButtonA = true; break;
		case WLBle::EButton::B: bButtonPause = true; break;
		case WLBle::EButton::Y: bButtonY = true; break;
		case WLBle::EButton::Z: bButtonZ = true; break;
		default: break;
		}
	}
	// Not while the chat line is open: an "m" there is a letter, not the pause menu. The right mouse
	// button pauses too, but only while the ride shows the pointer (36.2)
	const bool bRightClick = PC->ShouldShowMouseCursor() && PC->WasInputKeyJustPressed(EKeys::RightMouseButton);
	if (bRightClick && OpenPop >= 0)
	{
		OpenPop = -1; // 36.3: a right click first closes an open dropup, it does not pause
	}
	else if ((PC->WasInputKeyJustPressed(EKeys::M) || PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right)
		|| bRightClick || bButtonPause) && !bTyping)
	{
		PointerSeenAt = -100.f; // the next ride starts without a stray pointer
		Menu = EMenu::Pause;
		MenuIndex = 0;
		return;
	}
	// Left/right select the lane or, at a junction, the path
	if (AWLBike* Bike = Cast<AWLBike>(GetOwningPawn()))
	{
		// 2.8/131.1: Click remote buttons: left/right act like arrow left/right, up/down (and + / -) shift
		// the gears unless ERG holds the watts, A uses a power-up, Y gives a thumbs up, Z switches the camera
		const bool bClickGear = ClickGearEnabled(RideState());
		if (bClickGear && (bButtonUp || bButtonPlus))
		{
			DoRideAction(ERideAction::GearUp);
		}
		if (bClickGear && (bButtonDown || bButtonMinus))
		{
			DoRideAction(ERideAction::GearDown);
		}
		if (bButtonA)
		{
			DoRideAction(ERideAction::PowerUp);
		}
		if (bButtonY)
		{
			DoRideAction(ERideAction::Gesture, 0);
		}
		if (bButtonZ && !Bike->IsProblemView())
		{
			DoRideAction(ERideAction::CameraNext); // as the key path: the problem view keeps its camera
		}
		float JunctionM, Side;
		const float StickX = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
		const float Steer = PC->IsInputKeyDown(EKeys::Right) - PC->IsInputKeyDown(EKeys::Left)
			+ (FMath::Abs(StickX) < 0.2f ? 0.f : StickX);
		if (Bike->UsesSelfSteer())
		{
			// 86.2: arrows and stick turn the bar, also near a junction (the route goes on there until 86.3 lets
			// the side of the road choose); a Click press steers for 0.3 s, a short turn of the bar
			if (bButtonRight || bButtonLeft)
			{
				ClickSteerS = bButtonRight ? 0.3f : -0.3f;
			}
			const float Click = FMath::Sign(ClickSteerS);
			ClickSteerS = Click * FMath::Max(FMath::Abs(ClickSteerS) - DeltaSeconds, 0.f);
			Bike->SetSteerInput(Steer + Click);
		}
		else if (Bike->GetJunction(JunctionM, Side))
		{
			// The arrow toward the junction side takes it, the other stays on the route
			const bool bRight = PC->WasInputKeyJustPressed(EKeys::Right) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right)
				|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Right) || bButtonRight;
			const bool bLeft = PC->WasInputKeyJustPressed(EKeys::Left) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left)
				|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Left) || bButtonLeft;
			const bool bTake = Side > 0.f ? bRight : bLeft;
			const bool bStay = Side > 0.f ? bLeft : bRight;
			if (bTake)
			{
				Bike->ChooseBranch(true);
			}
			else if (bStay)
			{
				Bike->ChooseBranch(false);
			}
		}
		else
		{
			// Gamepad: left stick steers analog, with a dead zone like the power
			Bike->Steer(FMath::Clamp(Steer, -1.f, 1.f), DeltaSeconds);
			// one button press moves the lane by one meter
			if (bButtonRight)
			{
				Bike->Steer(1.f, 0.5f);
			}
			if (bButtonLeft)
			{
				Bike->Steer(-1.f, 0.5f);
			}
		}
	}
	// 36.3: the clicks of the ride bar last, so a chip that opens the pause menu stops this tick
	TickRideBar(PC);
}

int32 AWLHud::RideBarTipChip(int32 Hovered, int32 Last, bool bOnBar, int32 DevTip)
{
	if (DevTip >= 0)
	{
		return DevTip; // -wltip=N: one chip's tip for a screenshot
	}
	if (Hovered >= 0)
	{
		return Hovered;
	}
	// the cursor in the gap between two chips is still on the bar, so the last tip stays
	return bOnBar ? Last : INDEX_NONE;
}

float AWLHud::WorkoutFraction(float Fraction) const
{
	return Fraction * WorkoutPercent / 100.f;
}

float AWLHud::WorkoutWatts(float Fraction) const
{
	return WorkoutFraction(Fraction) * UWLProfile::Get().FtpW;
}

// 36.1: which ride action works right now. The one place for these guards — the keys below read the
// table, a mouse button will read the same table and is greyed out where the key does nothing.
bool AWLHud::RideActionEnabled(ERideAction Id, const FRideState& State)
{
	// The ride keys of the bike need a running world, no menu and no chat line
	const bool bRide = State.bBike && !State.bTyping && !State.bMenu && !State.bPaused;
	// The workout keys never cared for the menu, only for a workout, the FTP test and the chat line
	const bool bWorkout = State.bWorkout && !State.bFtpTest && !State.bTyping;
	switch (Id)
	{
	case ERideAction::Camera:
	case ERideAction::CameraNext:
	case ERideAction::GearUp:
	case ERideAction::GearDown:
	case ERideAction::Photo:
		return bRide;
	case ERideAction::Gesture:
		return bRide && !State.bActivity; // 38.10: the drinking arm is not waving either; 129.5: the dropup's drink and shake wait with it
	case ERideAction::Grip:
		return bRide && State.bGrip; // a bike with one hold has nothing to cycle
	case ERideAction::Drink:
	case ERideAction::Shake:
		return bRide && !State.bGesture; // 38.10: one arm, one thing at a time; 129.5: behind a running activity the wish waits
	case ERideAction::PowerUp:
		return bRide && State.bPowerUp;
	case ERideAction::Keys:
		return !State.bTyping && !State.bWorkoutSearch; // in the workout search H types a letter
	case ERideAction::ErgToggle:
		return bWorkout && !State.bWorkoutSearch; // in the workout search E is a letter like H
	case ERideAction::WorkoutUp:
	case ERideAction::WorkoutDown:
		// Without a trainer the arrows are the pedals, so the same key must not move the target too
		return bRide && bWorkout && State.bTrainer;
	case ERideAction::SkipSegment:
		// On the last segment there is nothing to jump to, so key and button are grey there
		return bRide && bWorkout && State.bSegment && State.bNextSegment;
	}
	return false;
}

bool AWLHud::ClickGearEnabled(const FRideState& State)
{
	const bool bRide = State.bBike && !State.bTyping && !State.bMenu && !State.bPaused;
	return bRide && !State.bErg;
}

uint8 AWLHud::ClickMenuKeyMask(const FKey& Key)
{
	if (Key == EKeys::Up) { return ClickMenuUp; }
	if (Key == EKeys::Down) { return ClickMenuDown; }
	if (Key == EKeys::Left) { return ClickMenuLeft; }
	if (Key == EKeys::Right) { return ClickMenuRight; }
	if (Key == EKeys::Enter) { return ClickMenuA; }
	if (Key == EKeys::Escape) { return ClickMenuB; }
	return 0;
}

bool AWLHud::MenuKeyDown(APlayerController* PC, const FKey& Key) const
{
	if (PC && PC->WasInputKeyJustPressed(Key))
	{
		return true;
	}
	// 131.1: while the account/Strava text box has focus the keys belong to Slate; Click arrows and A
	// must not bypass it (they would change the edited field or confirm with the uncommitted draft)
	const uint8 Mask = ClickMenuKeyMask(Key);
	if (Mask == 0 || (Mask != ClickMenuB && Widget && Widget->IsTypingAccount()))
	{
		return false;
	}
	return (ClickMenuKeys & Mask) != 0;
}

TArray<AWLHud::FRideAction> AWLHud::RideActionsFor(const FRideState& State)
{
	TArray<FRideAction> Actions;
	auto Add = [&Actions, &State](ERideAction Id, const FKey& Key, const FKey& PadKey = FKey(), int32 Index = 0)
	{
		Actions.Add({ Id, Key, PadKey, Index, RideActionEnabled(Id, State) });
	};
	// Camera views 1–8 (85.1: 8 is the dynamic camera) and the automatic camera on 9; the world changes stay
	// on F1–F9 in the bike (not a mouse target)
	const FKey ViewKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven,
		EKeys::Eight };
	for (int32 View = 0; View < UE_ARRAY_COUNT(ViewKeys); ++View)
	{
		Add(ERideAction::Camera, ViewKeys[View], FKey(), View);
	}
	// The dropup's row after the eight views is the automatic camera; the key that reaches it is the ninth.
	// 54.14: the numeric keypad's key does the same, so a keypad player finds it too
	Add(ERideAction::Camera, EKeys::Nine, FKey(), CameraViewCount);
	Add(ERideAction::Camera, EKeys::NumPadNine, FKey(), CameraViewCount);
	Add(ERideAction::CameraNext, FKey(), EKeys::Gamepad_FaceButton_Top); // gamepad Y
	Add(ERideAction::Photo, EKeys::P);
	// Actions 1-5 (38.9): R thumb up, G wave, B elbow, V victory; the point gesture is on the chip only,
	// so it has no row here (DoRideAction reads it from the dropup index)
	Add(ERideAction::Gesture, EKeys::R, FKey(), 0);
	Add(ERideAction::Gesture, EKeys::G, FKey(), 1);
	Add(ERideAction::Gesture, EKeys::B, FKey(), 2);
	Add(ERideAction::Gesture, EKeys::V, FKey(), 3);
	Add(ERideAction::GearUp, EKeys::PageUp, EKeys::Gamepad_RightShoulder);
	Add(ERideAction::GearDown, EKeys::PageDown, EKeys::Gamepad_LeftShoulder);
	Add(ERideAction::PowerUp, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Left);
	Add(ERideAction::Keys, EKeys::H);
	Add(ERideAction::ErgToggle, EKeys::E);
	Add(ERideAction::WorkoutUp, EKeys::Up, EKeys::Gamepad_DPad_Up);
	Add(ERideAction::WorkoutDown, EKeys::Down, EKeys::Gamepad_DPad_Down);
	Add(ERideAction::SkipSegment, EKeys::N);
	Add(ERideAction::Grip, EKeys::L);
	// 38.10: T drinks, X shakes the arms off; both also sit in the gesture dropup
	Add(ERideAction::Drink, EKeys::T);
	Add(ERideAction::Shake, EKeys::X);
	return Actions;
}

AWLHud::FRideState AWLHud::RideState() const
{
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	FRideState State;
	State.bBike = Bike != nullptr;
	State.bTyping = Bike && Bike->IsTypingChat();
	State.bMenu = IsMenuOpen();
	State.bPaused = GetWorld() && GetWorld()->IsPaused();
	State.bTrainer = Bike && Bike->IsTrainerActive();
	State.bWorkout = !Workout.Segments.IsEmpty();
	State.bFtpTest = FtpTest != EWLFtpTest::None;
	State.bSegment = WorkoutTarget.Segment != INDEX_NONE;
	State.bNextSegment = WorkoutTarget.NextSegment != INDEX_NONE;
	State.bWorkoutSearch = Menu == EMenu::Workouts;
	// 48.2: a held power-up cannot be started while one runs, so it must not look clickable either
	State.bPowerUp = Bike && Bike->GetPowerUpHeld() != EWLPowerUp::None && Bike->GetPowerUpActive() == EWLPowerUp::None;
	State.bGrip = Bike && Bike->HasGripChoice();
	State.bActivity = Bike && Bike->IsActivityRunning();
	State.bGesture = Bike && Bike->IsGestureRunning();
	State.bErg = ErgApplied > 0.f; // 131.1: TickWorkout sends a target only while ERG holds the watts
	return State;
}

TArray<AWLHud::FRideAction> AWLHud::RideActions() const
{
	return RideActionsFor(RideState());
}

EWLHudMode AWLHud::CurrentHudMode() const
{
	const FRideState State = RideState();
	// The group ride has no flag of its own on the player; its leader and riders carry it. AllBikes()
	// is process wide, so another world's group must not switch this HUD
	bool bGroup = false;
	for (const TWeakObjectPtr<AWLBike>& Other : AWLBike::AllBikes())
	{
		if (Other.IsValid() && Other->GetWorld() == GetWorld()
			&& (Other->IsGroupLeader() || Other->IsGroupRider()))
		{
			bGroup = true;
			break;
		}
	}
	return WLHudElements::ModeFor(State.bWorkout, State.bFtpTest, FWLRace::Get().State != FWLRace::EState::None, bGroup);
}

bool AWLHud::DoRideAction(ERideAction Id, int32 Index)
{
	// Copy the entry: the table is a temporary and a pointer into it would dangle
	FRideAction Action;
	bool bFound = false;
	for (const FRideAction& Candidate : RideActions())
	{
		if (Candidate.Id == Id && Candidate.Index == Index)
		{
			Action = Candidate;
			bFound = true;
			break;
		}
	}
	// Gestures have no key row past V: the dropup names them by index alone, so the chip click makes
	// its entry up here (without this the pointing hand was on the chip but did nothing)
	if (!bFound && Id == ERideAction::Gesture && IsGestureIndex(Index))
	{
		// 38.10: the dropup's last two rows are the drink and the shake, so they are held back while one
		// already runs like their keys are, not like a gesture
		const ERideAction Wanted = Index >= WLPose::ActionCount
			? (Index == WLPose::ActionCount ? ERideAction::Drink : ERideAction::Shake) : Id;
		Action.Id = Id;
		Action.Index = Index;
		Action.bEnabled = RideActionEnabled(Wanted, RideState());
		bFound = true;
	}
	if (!bFound || !Action.bEnabled)
	{
		return false;
	}
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	if (Id == ERideAction::Keys)
	{
		bShowKeys = !bShowKeys;
		return true;
	}
	if (Id == ERideAction::ErgToggle)
	{
		bErg = !bErg;
		return true;
	}
	if (Id == ERideAction::WorkoutUp || Id == ERideAction::WorkoutDown)
	{
		WorkoutPercent = FMath::Clamp(WorkoutPercent + (Id == ERideAction::WorkoutUp ? 1 : -1), WorkoutPercentMin, WorkoutPercentMax);
		return true;
	}
	if (Id == ERideAction::SkipSegment)
	{
		SkipWorkoutSegment();
		return true;
	}
	if (!Bike)
	{
		return false;
	}
	switch (Id)
	{
	case ERideAction::Camera:
		// 54.1: the row after the eight views turns the automatic camera on
		if (Index >= CameraViewCount)
		{
			Bike->SetCameraAuto();
			// 54.14: the line a ride log needs to tell whether key 9 or the dropup reached the camera at all
			UE_LOG(LogTemp, Display, TEXT("WL camera: automatic view on"));
		}
		else
		{
			Bike->SetCameraView(Index);
		}
		break;
	case ERideAction::CameraNext: Bike->NextCameraView(); break;
	case ERideAction::Gesture:
		// 38.10: the dropup's last two rows are the drink and the shake, not gestures
		if (Index >= WLPose::ActionCount)
		{
			if (Index == WLPose::ActionCount)
			{
				Bike->DoDrink();
			}
			else
			{
				Bike->DoShake();
			}
		}
		else
		{
			Bike->DoGesture(Index);
		}
		break;
	case ERideAction::Drink: Bike->DoDrink(); break;
	case ERideAction::Shake: Bike->DoShake(); break;
	case ERideAction::Grip: Bike->CycleGrip(); break;
	case ERideAction::GearUp: Bike->ShiftGear(1); break;
	case ERideAction::GearDown: Bike->ShiftGear(-1); break;
	case ERideAction::PowerUp: Bike->UsePowerUp(); break;
	case ERideAction::Photo: Bike->EnterPhotoMode(PlayerOwner); break;
	default: break;
	}
	return true;
}

void AWLHud::TickRideActions()
{
	APlayerController* PC = PlayerOwner;
	if (!PC)
	{
		return;
	}
	// 106.5: '#' writes the problem report of this moment: Shift+3 on US layouts, the '#' key itself on German
	// ones (Shift+3 is Shift+3 there, the hash sits right of Ä); Shift+3 must not switch to view 3 while it does
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	const AWLBike* KeyBike = Cast<AWLBike>(GetOwningPawn());
	static const FKey HashKey = FInputKeyManager::Get().GetKeyFromCodes(0, '#');
	const bool bHash = (bShift && PC->WasInputKeyJustPressed(EKeys::Three))
		|| (HashKey.IsValid() && HashKey != EKeys::Three && PC->WasInputKeyJustPressed(HashKey));
	if (bHash && !IsMenuOpen() && !(KeyBike && KeyBike->IsTypingChat()))
	{
		SaveProblemReport();
		return;
	}
	for (const FRideAction& Action : RideActions())
	{
		if (!Action.bEnabled
			|| (bShift && Action.Id == ERideAction::Camera && Action.Index == 2)
			|| (KeyBike && KeyBike->IsProblemView() && (Action.Id == ERideAction::Camera || Action.Id == ERideAction::CameraNext)))
		{
			continue;
		}
		if ((Action.Key.IsValid() && PC->WasInputKeyJustPressed(Action.Key))
			|| (Action.PadKey.IsValid() && PC->WasInputKeyJustPressed(Action.PadKey)))
		{
			DoRideAction(Action.Id, Action.Index);
			if (Action.Id == ERideAction::Photo)
			{
				return; // photo mode takes the keys, as it did in the bike
			}
		}
	}
}

void AWLHud::SkipWorkoutSegment()
{
	// Jump to the start of the next segment: the whole interval block, not just its next on/off part.
	// The trace starts over — the skipped seconds were not ridden and must not appear as power
	WorkoutStart = GetWorld()->GetTimeSeconds() - Workout.SegmentStart(WorkoutTarget.Segment + 1);
	PowerTrace.Reset();
	PowerTraceFirst = INDEX_NONE;
}

void AWLHud::TickWorkout()
{
	if (Workout.Segments.IsEmpty())
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	const FWLWorkoutTarget Target = Workout.TargetAt(Now - WorkoutStart, 1.f);
	if (const int32 Beep = WLWorkout::Beep(WorkoutTarget, Target))
	{
		// Countdown 1 kHz, change higher. Without an audio device (-nullrhi, -nosound) PlaySound2D simply plays nothing.
		// The beep follows the effects volume too (0 % = silent), not only the master switch
		const float BeepVolume = WLAudio::ChannelVolume(UWLProfile::Get().bSound, UWLProfile::Get().VolumeEffects) * 0.6f;
		if (BeepVolume > 0.f)
		{
			UGameplayStatics::PlaySound2D(this, BeepSound, BeepVolume, Beep == 2 ? 1.5f : 1.f);
		}
		// 59.2: every rising target gets the big "Go", every falling one "Rest", for a moment; an unchanged
		// target and the end of the workout show no call. A ramp that starts on the old value counts by the
		// second after the switch (WLWorkout::ChangeDirection)
		if (Beep == 2 && !Target.bFinished)
		{
			const float Ahead = Workout.TargetAt(Now - WorkoutStart + 1.f, 1.f).Watts;
			const int32 Direction = WLWorkout::ChangeDirection(WorkoutTarget.Watts, Target.Watts, Ahead);
			bWorkoutCallHarder = Direction > 0;
			WorkoutCallUntil = Direction != 0 ? Now + 2.f : 0.f;
		}
	}
	WorkoutTarget = Target;
	// ERG: the trainer holds the target watts; in SIM mode or without a target the grade applies again.
	// ERG is off during the FTP test, otherwise the trainer would hold every step of the ramp test by itself.
	if (Bike)
	{
		const float Dt = GetWorld()->GetDeltaSeconds();
		float ErgWatts = FtpTest == EWLFtpTest::None && bErg && !Target.bFinished ? WorkoutWatts(Target.Watts) : 0.f;
		// 88.1: a pulse step starts on its estimate and moves the watts until the heart rate is in the band.
		// 106.25: not while the rider is stopped (the pulse falls for another reason then) and the 150 s
		// settle starts again after a stop (SettleTime)
		if (ErgWatts > 0.f && Target.HeartHigh > 0.f)
		{
			if (!ErgRamp.bStopped)
			{
				HeartAdjust = WLWorkout::HeartErg(HeartAdjust, Bike->GetHeartRate(), Target.HeartLow, Target.HeartHigh,
					ErgRamp.SettleTime(Workout.Segments[Target.Segment].Length() - Target.Remaining), Dt, 0.3f * UWLProfile::Get().FtpW);
			}
			ErgWatts = FMath::Max(ErgWatts + HeartAdjust, 30.f);
		}
		// 54.3: every new step of the target goes into the log with the basis it came from — a target that
		// does not match the workout step is then a matter of one line, not of guesswork on the bike. Keyed
		// by step, basis and FTP, not by the watts: a ramp moves its target every second. With ERG off there is
		// one key, so the ramp test and the percent keys write "off" once and not per step
		const FErgStep Step = ErgWatts > 0.f
			? FErgStep(Target.Segment, Target.Repeat, Target.bOn, WorkoutPercent, UWLProfile::Get().FtpW, true,
				Target.HeartHigh > 0.f ? FMath::RoundToInt(HeartAdjust / 10.f) : 0)
			: FErgStep(INDEX_NONE, 0, false, 0, 0.f, false, 0);
		if (Step != LastErgStep)
		{
			if (ErgWatts > 0.f && Target.HeartHigh > 0.f) // 88.1: a pulse step logs its band and the correction per 10 W
			{
				UE_LOG(LogTemp, Display, TEXT("WL workout ERG %.0f W (pulse step %.0f-%.0f bpm, estimate %.0f %% of FTP %.0f W, adjust %+.0f W)"),
					ErgWatts, Target.HeartLow, Target.HeartHigh, Target.Watts * 100.f, UWLProfile::Get().FtpW, HeartAdjust);
			}
			else if (ErgWatts > 0.f)
			{
				UE_LOG(LogTemp, Display, TEXT("WL workout ERG %.0f W (step %.0f %% of FTP %.0f W, basis %d %%)"),
					ErgWatts, Target.Watts * 100.f, UWLProfile::Get().FtpW, WorkoutPercent);
			}
			else
			{
				UE_LOG(LogTemp, Display, TEXT("WL workout ERG off"));
			}
			LastErgStep = Step;
		}
		// 106.25: the trainer never gets a jumped target — ErgRamp limits the rate and drops to the spin-up
		// watts while the rider is stopped, so getting back on the bike is always easy to pedal
		if (ErgWatts > 0.f)
		{
			const bool bWasStopped = ErgRamp.bStopped;
			const float Held = WLWorkout::ErgRamp(ErgRamp, ErgWatts, Bike->GetMeasuredCadence(), Bike->GetWatts(), Dt,
				GetWorld()->IsPaused()); // this HUD ticks in the menu too, the bike's values stand still there
			if (!bWasStopped && ErgRamp.bStopped)
			{
				UE_LOG(LogTemp, Display, TEXT("WL workout ERG stopped (spin-up %.0f W)"), WLWorkout::ErgSpinUp);
			}
			else if (bWasStopped && !ErgRamp.bStopped)
			{
				UE_LOG(LogTemp, Display, TEXT("WL workout ERG resumed (%.0f W)"), Held);
			}
			ErgApplied = Held;
		}
		else
		{
			ErgRamp = WLWorkout::FErgRamp();
			ErgApplied = 0.f;
		}
		Bike->SetTrainerErgWatts(ErgApplied);
	}
	if (Target.bFinished)
	{
		// ponytail: XP for the planned duration, so skipping to the end pays the whole session (and -wlworkoutskip
		// does too, screenshots only). Fine while XP is solo progression; a ridden-seconds counter belongs here
		// once levels start to matter
		const int32 Xp = FMath::RoundToInt(Workout.Duration() / 6.f); // 10 XP per workout minute
		UWLProfile& Profile = UWLProfile::Get();
		const int32 BeforeXp = Profile.Xp;
		Profile.AddXp(Xp);
		// 19.3: the summary names the session that was completed on this ride
		FinishedWorkout = Workout.Category.IsEmpty()
			? FString::Printf(TEXT("%s · %s"), *Workout.Name, *WLWorkout::Clock(Workout.Duration()))
			: FString::Printf(TEXT("%s · %s · %s"), *Workout.Name, *Workout.Category, *WLWorkout::Clock(Workout.Duration()));
		if (FtpTest != EWLFtpTest::None)
		{
			// Ramp test from the best minute, 20-min test from the average since the test started
			const float BestMinute = Bike ? Bike->GetBestPower(60) : -1.f;
			const float Average = Bike ? Bike->GetAveragePower() : 0.f;
			const int32 NewFtp = bDevRide ? 0 : WLFtpTest::Evaluate(FtpTest, BestMinute, Average);
			if (NewFtp > 0)
			{
				const float BeforeFtp = Profile.FtpW;
				Profile.FtpW = NewFtp;
				WorkoutMessage = WLSettings::Format(TEXT("{0} beendet: FTP {1} W (vorher {2} W, +{3} XP)"),
					{ Workout.Name, WLSettings::Num(Profile.FtpW), WLSettings::Num(BeforeFtp), WLSettings::Num(Profile.Xp - BeforeXp) });
			}
			else
			{
				WorkoutMessage = bDevRide
					? WLSettings::Format(TEXT("{0} beendet: Messlauf, FTP bleibt bei {1} W"), { Workout.Name, WLSettings::Num(Profile.FtpW) })
					: WLSettings::Format(TEXT("{0} beendet: kein gültiges Ergebnis, FTP bleibt bei {1} W"), { Workout.Name, WLSettings::Num(Profile.FtpW) });
			}
			FtpTest = EWLFtpTest::None;
		}
		else
		{
			WorkoutMessage = WLSettings::Format(TEXT("Workout beendet: {0} (+{1} XP)"), { Workout.Name, WLSettings::Num(Profile.Xp - BeforeXp) });
			// Every finished session advances the training plan by one step
			if (!bDevRide)
			{
				++Profile.PlanDone;
			}
		}
		Profile.SaveConfig();
		MessageUntil = Now + 10.f;
		Workout = FWLWorkout(); // continue as a free ride
	}
}

void AWLHud::StartFtpTest(EWLFtpTest Test)
{
	FtpTest = Test;
	bErg = false; // in the test the rider sets the power, not the trainer
	WorkoutCallUntil = 0.f; // 59.2: the call belongs to the session that just ended
	LastErgStep = NoErgStep; // 54.3: the new session logs its first step
	HeartAdjust = 0.f;       // 88.1: the pulse correction belongs to the session
	ErgRamp = WLWorkout::FErgRamp(); // 106.25: the ramp and its standstill guard belong to the session
	ErgApplied = 0.f;
	WorkoutPercent = 100; // the test starts on the plain FTP, adjustments belong to normal workouts
	if (AWLBike* Bike = Cast<AWLBike>(GetOwningPawn()))
	{
		Bike->ResetPowerCurve();
	}
	Workout = WLFtpTest::Program(Test, UWLProfile::Get().FtpW);
	WorkoutStart = GetWorld()->GetTimeSeconds();
	WorkoutTarget = Workout.TargetAt(0.f, 1.f);
	PowerTrace.Reset();
	PowerTraceFirst = INDEX_NONE;
	// ponytail: a world change in the middle of the test loses the test state; the workout keeps running
	Message(WLSettings::Format(TEXT("{0}: 20 Minuten, die FTP wird danach übernommen"), { Workout.Name }), 8.f);
}

void AWLHud::StartWorkout(const FString& File)
{
	FtpTest = EWLFtpTest::None; // a normal workout replaces a running test
	bErg = true;                // the end of a test left ERG off; the new workout starts in ERG
	WorkoutPercent = 100;       // a new session starts unadjusted
	WorkoutCallUntil = 0.f;     // 59.2: the call belongs to the session that just ended
	LastErgStep = NoErgStep; // 54.3: the new session logs its first step
	HeartAdjust = 0.f;       // 88.1: the pulse correction belongs to the session
	ErgRamp = WLWorkout::FErgRamp(); // 106.25: the ramp and its standstill guard belong to the session
	ErgApplied = 0.f;
	if (AWLBike* Bike = Cast<AWLBike>(GetOwningPawn()))
	{
		Bike->SetTrainerErgWatts(0.f); // no stale target watts until the first tick (also for "Free")
	}
	if (File.IsEmpty())
	{
		Workout = FWLWorkout(); // free ride without the workout panel
		// 54.3: the trainer was just set to 0 W; a log that ended on the last target would say otherwise
		UE_LOG(LogTemp, Display, TEXT("WL workout ERG off"));
		return;
	}
	FString Error;
	if (!FWLWorkout::Load(File, Workout, Error))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL workout %s: %s"), *FWLWorkout::ResolvePath(File), *Error);
		Workout = FWLWorkout();
		Message(WLSettings::Format(TEXT("Workout nicht geladen: {0}\n{1}"), { FPaths::GetCleanFilename(File), Error }), 10.f);
		return;
	}
	WorkoutStart = GetWorld()->GetTimeSeconds();
	WorkoutTarget = Workout.TargetAt(0.f, 1.f);
	// 93.1: which file actually runs — the picker can offer two sessions with the same name and length
	UE_LOG(LogTemp, Display, TEXT("WL workout %s: \"%s\", %d segments, %.0f min, %s"),
		*FWLWorkout::ResolvePath(File), *Workout.Name, Workout.Segments.Num(), Workout.Duration() / 60.f,
		TargetText(Workout));
	PowerTrace.Reset(); // the line starts with the session, not with the last one
	PowerTraceFirst = INDEX_NONE;
	Message(WLSettings::Format(TEXT("{0}: {1} min"), { Workout.Name, WLSettings::Num(Workout.Duration() / 60.f) }), 8.f);
}

void AWLHud::ApplyFpsLimit()
{
	// in the editor t.MaxFPS would stick globally to the engine
	if (GEngine && !GIsEditor)
	{
		GEngine->Exec(GetWorld(), *FString::Printf(TEXT("t.MaxFPS %d"), UWLProfile::Get().FpsLimit));
	}
}

void AWLHud::TickTraces(const AWLBike& Bike)
{
	const float Now = GetWorld()->GetTimeSeconds();
	// Power (24.3): index = second of the workout, so the line stays over the bars also after a frame drop
	if (!Workout.Segments.IsEmpty() && PowerTrace.Num() < TraceMaxSeconds)
	{
		const int32 Second = FMath::FloorToInt32(Now - WorkoutStart);
		if (PowerTraceFirst == INDEX_NONE)
		{
			PowerTraceFirst = Second; // resumed workout: no invented samples for the part before this run
		}
		while (PowerTraceFirst + PowerTrace.Num() <= Second && PowerTrace.Num() < TraceMaxSeconds)
		{
			PowerTrace.Add(Bike.GetWatts());
		}
	}
	// Heart rate: one sample per second, only the last minutes stay (the panel shows them)
	if (Bike.GetHeartRate() > 0.f && Now - PulseSampleAt >= 1.f)
	{
		PulseSampleAt = Now;
		PulseTrace.Add(Bike.GetHeartRate());
		if (PulseTrace.Num() > PulseSeconds)
		{
			PulseTrace.RemoveAt(0, PulseTrace.Num() - PulseSeconds);
		}
	}
}

FString AWLHud::ZoneTimes(bool bHeart) const
{
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	FString Times;
	if (!Bike)
	{
		return Times;
	}
	for (int32 Zone = 1; Zone <= (bHeart ? 5 : 6); ++Zone)
	{
		const int32 Seconds = FMath::FloorToInt32(bHeart ? Bike->GetHeartZoneSeconds(Zone) : Bike->GetZoneSeconds(Zone));
		if (Seconds > 0)
		{
			Times += FString::Printf(TEXT("%sZ%d %d:%02d"), Times.IsEmpty() ? TEXT("") : TEXT(" · "), Zone, Seconds / 60, Seconds % 60);
		}
	}
	return Times;
}

// 11.5: the relay's race. It owns the gun and the finish line; here the rider is lined up at the lap
// start and the local race object is filled from the relay's answers, so every client shows one order.
// A place made up by this client would be a second result list, so it records none.
void AWLHud::TickOnlineRace(UWLNet& Net)
{
	const WLNet::FRaceInfo& Info = Net.GetRace();
	if (!Info.bValid)
	{
		OnlineRaceGun = -1.f; // joining cleared the answer: the next round lines up from scratch
		if (FWLRace::Get().State == FWLRace::EState::Countdown)
		{
			// Still waiting for the relay (a round can stay open for hours): the local countdown must not run out
			FWLRace::Get().GoAt = FMath::Max(FWLRace::Get().GoAt, GetWorld()->GetTimeSeconds() + 3600.f);
		}
		return;
	}
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	if (!Bike || !Bike->GetRoad())
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	FWLRace& Race = FWLRace::Get();
	auto LineUp = [Bike, &Race, Now](float Gun, float LengthM)
	{
		Race = FWLRace();
		Race.bRelay = true;
		Race.Start(Now, LengthM);
		Race.GoAt = Gun; // the relay's gun; in the past, Race.Tick starts the race at once
		Bike->SetRoute(0);
		Bike->LineUp(0.f, 0.f); // the relay's line is the start of the lap
		Bike->StartRaceProgress();
	};
	if (!Info.bJoined)
	{
		// The relay's round goes on without us (a new one after ours, or we were dropped): done here.
		// A finished race keeps its list; one without a result ends with a message below
		Net.LeaveRace();
		return;
	}
	if (Info.bLineup)
	{
		// The answer is up to a poll old: its countdown has run on since, or the gun would slip back each frame
		const float Gun = Now + Info.StartInS - float(FPlatformTime::Seconds() - Info.ReceivedAt);
		if (OnlineRaceGun < 0.f || FMath::Abs(Gun - OnlineRaceGun) > 3.f)
		{
			LineUp(Gun, Info.LengthM); // a new round
			UE_LOG(LogTemp, Display, TEXT("WL race: lineup of %.0f m, gun in %.0f s"), Info.LengthM, Info.StartInS);
		}
		// The relay's clock is the one that counts: every answer pulls the countdown back in line
		Race.GoAt = Gun;
		OnlineRaceGun = Gun;
	}
	else if (OnlineRaceGun < 0.f && Info.LengthM > 0.f)
	{
		// Joined while the round was already running: no countdown, the lap counts from the relay's gun.
		// Not Now - 1: right after loading the world clock is below 1 s, and a negative gun means "not lined up"
		LineUp(Now, Info.LengthM);
		OnlineRaceGun = Now;
		UE_LOG(LogTemp, Display, TEXT("WL race: late entry into the round"));
	}
	if (Info.Entries > 0)
	{
		Race.Racers = FMath::Max(Info.Entries, Race.Results.Num());
	}
	if (!Info.Results.IsEmpty())
	{
		const int32 Rows = Race.Results.Num();
		Race.Results.Reset();
		// The own row by the relay's place, not by the player id: that is 0 while the seat is being renewed
		for (int32 i = 0; i < Info.Results.Num(); ++i)
		{
			Race.Results.Add({ Info.Results[i].Name, Info.Results[i].Seconds, i + 1 == Info.Place });
		}
		Race.Racers = FMath::Max(Race.Racers, Info.Results.Num());
		if (Race.Results.Num() != Rows)
		{
			FString Order;
			for (const WLNet::FRaceResult& Result : Info.Results)
			{
				Order += FString::Printf(TEXT(" %s %.1f s;"), *Result.Name, Result.Seconds);
			}
			UE_LOG(LogTemp, Display, TEXT("WL race: results%s"), *Order);
		}
		if (Info.Place > 0)
		{
			// 38.9: the relay's winner raises both arms at the line (concept 3.10); the leader trigger in
			// AWLBike stays offline, because online only the relay knows the order. Like offline, a gesture
			// the rider started at the line plays out instead of snapping into the victory
			if (Info.Place == 1 && Race.State != FWLRace::EState::Finished && !Bike->IsGestureRunning())
			{
				Bike->DoGesture(3); // victory
			}
			Race.State = FWLRace::EState::Finished; // the relay has the result: the list may open
			if (Menu == EMenu::Summary && Race.Results.Num() != Rows)
			{
				BuildSummary(); // riders behind us still come in: the open list keeps up
			}
			if (Race.Results.Num() >= Info.Entries)
			{
				Net.LeaveRace(); // every entry has its result: this round is read out
			}
		}
	}
}

void AWLHud::BuildSummary()
{
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	const UWLProfile& Profile = UWLProfile::Get();
	// Race (8.4): place and finishers at the top, riders still out with their deficit
	FWLRace& Race = FWLRace::Get();
	const bool bRaceDone = Race.State == FWLRace::EState::Finished && Race.PlayerPlace() > 0;
	// "Zeit" is the race time in a race, otherwise the ride time since the start; in a race rounded down like the result rows
	const int32 Seconds = bRaceDone ? FMath::FloorToInt32(Race.Results[Race.PlayerPlace() - 1].TimeS)
		: FMath::Max(0, FMath::RoundToInt(GetWorld()->GetTimeSeconds() - RideStartSeconds));
	SummaryRows.Reset();
	SummaryTop.Reset();
	auto Add = [this](const TCHAR* Label, const FString& Value) { SummaryRows.Add({ EItem::Summary, T(Label), Value }); };
	// The three numbers a rider looks at first get their own tiles (18.6), the rest stays a row list
	auto AddTop = [this](const TCHAR* Label, const FString& Value) { SummaryTop.Add({ EItem::Summary, T(Label), Value }); };
	const FString Dash = TEXT("–");
	if (bRaceDone)
	{
		Add(TEXT("Rennen"), WLSettings::Format(TEXT("Platz {0} von {1}"), { WLSettings::Num(Race.PlayerPlace()), WLSettings::Num(Race.Racers) }));
		int32 Place = 0;
		for (const FWLRace::FResult& Result : Race.Results)
		{
			const int32 Total = FMath::FloorToInt32(Result.TimeS);
			Add(*FString::Printf(TEXT("%d. %s"), ++Place, *Result.Name), FString::Printf(TEXT("%d:%02d"), Total / 60, Total % 60));
		}
		for (const TWeakObjectPtr<AWLBike>& Other : AWLBike::AllBikes())
		{
			if (Other.IsValid() && Other->GetWorld() == GetWorld() && Other->IsRacer() && !Other->IsRaceDone())
			{
				Add(*Other->GetRiderName(), WLSettings::Format(TEXT("noch {0}"), { WLSettings::Distance(Other->GetRaceRemainingM() / 1000.f, 2) }));
			}
		}
	}
	// The card wraps at the comma; the non-breaking space keeps "1234 Hm" in one piece
	auto Card = [](FString Text) { Text.ReplaceInline(TEXT(" "), TEXT(" ")); return Text; };
	AddTop(TEXT("Strecke"), Bike ? FString::Printf(TEXT("%s, %s"), *Card(WLSettings::Distance(Bike->GetDistanceKm(), 2)),
		*Card(WLSettings::Elevation(Bike->GetClimbedM()))) : Dash);
	AddTop(TEXT("Zeit"), FString::Printf(TEXT("%d:%02d"), Seconds / 60, Seconds % 60));
	const float Average = Bike ? Bike->GetAveragePower() : 0.f;
	AddTop(TEXT("Leistung"), Bike ? FString::Printf(TEXT("Ø %.0f W, %.1f W/kg"), Average, Average / FMath::Max(Profile.WeightKg, 1.f)) : Dash);
	// Power curve: only the windows the ride was long enough for
	FString Bests;
	if (Bike)
	{
		for (const int32 Window : WLPhysics::FPowerCurve::Windows())
		{
			const float Best = Bike->GetBestPower(Window);
			if (Best > 0.f)
			{
				Bests += FString::Printf(TEXT("%s%s %.0f W"), Bests.IsEmpty() ? TEXT("") : TEXT(" · "), *WLPhysics::FPowerCurve::WindowName(Window), Best);
			}
		}
	}
	Add(TEXT("Bestleistungen"), Bests.IsEmpty() ? Dash : Bests);
	const FString PowerZones = ZoneTimes(false);
	Add(TEXT("Zonen"), PowerZones.IsEmpty() ? Dash : PowerZones);
	const FString HeartZones = ZoneTimes(true);
	Add(TEXT("Pulszonen"), HeartZones.IsEmpty() ? Dash : HeartZones);
	// Session bests per segment kind (sprint, climb, lap); negative = not ridden on this ride
	FString SegmentBests;
	if (Bike)
	{
		static const TCHAR* const Kinds[] = { TEXT("Sprint"), TEXT("Berg"), TEXT("Runde") };
		for (int32 Kind = 0; Kind < UE_ARRAY_COUNT(Kinds); ++Kind)
		{
			const float Best = Bike->GetSessionBest(Kind);
			if (Best >= 0.f)
			{
				SegmentBests += FString::Printf(TEXT("%s%s %d:%02d"), SegmentBests.IsEmpty() ? TEXT("") : TEXT(" · "), T(Kinds[Kind]),
					FMath::FloorToInt32(Best) / 60, FMath::FloorToInt32(Best) % 60);
			}
		}
	}
	Add(TEXT("Bestzeiten"), SegmentBests.IsEmpty() ? Dash : SegmentBests);
	// 19.3: which workout was completed; the workout itself is cleared when it ends
	if (!FinishedWorkout.IsEmpty())
	{
		Add(TEXT("Workout"), FinishedWorkout);
	}
	Add(TEXT("Erfahrung"), FString::Printf(TEXT("+%d XP"), FMath::Max(0, Profile.Xp - RideStartXp)));
	SummaryRows.Add({ EItem::SummaryDone, T(TEXT("Weiter")), T(TEXT("zurück zum Hauptmenü")) });
}

void AWLHud::BuildHistory()
{
	HistoryRows.Reset();
	HistoryRides.Reset();
	const TArray<FWLHistoryEntry> Entries = FWLHistory::Load();
	const uint32 Now = uint32(FDateTime::UtcNow().ToUnixTimestamp());
	auto RideCount = [](int32 Rides)
	{
		return Rides == 1 ? FString(T(TEXT("eine Fahrt"))) : WLSettings::Format(TEXT("{0} Fahrten"), { WLSettings::Num(Rides) });
	};
	// Week and month as rolling windows (7 and 30 days), no calendar-change special case
	auto AddTotals = [this, &Entries, Now, &RideCount](const TCHAR* Label, int32 Days)
	{
		const FWLHistory::FTotals Totals = FWLHistory::Sum(Entries, Days, Now);
		const int32 Minutes = FMath::RoundToInt(Totals.Seconds / 60.f);
		const FString Time = FString::Printf(TEXT("%d:%02d h"), Minutes / 60, Minutes % 60);
		HistoryRows.Add({ EItem::History, Label,
			WLSettings::Format(TEXT("{0} · {1} · {2}"), { RideCount(Totals.Rides), WLSettings::Distance(Totals.Km), Time }) });
	};
	AddTotals(T(TEXT("Diese Woche")), 7);
	AddTotals(T(TEXT("Dieser Monat")), 30);
	AddTotals(T(TEXT("Gesamt")), 0);
	if (Entries.IsEmpty())
	{
		HistoryRows.Add({ EItem::History, T(TEXT("Noch keine Fahrt aufgezeichnet")), TEXT("") });
	}
	// The latest rides, newest first; the "Back" row is always kept. More than a window,
	// so older rides stay reachable by scrolling (18.7)
	constexpr int32 MaxRides = 60;
	for (int32 i = Entries.Num() - 1; i >= 0 && HistoryRows.Num() < MaxRides; --i)
	{
		const FWLHistoryEntry& Entry = Entries[i];
		FString When = Entry.Started;
		if (When.Len() >= 13) // yyyymmdd-hhmmss → dd.mm. hh:mm
		{
			When = FString::Printf(TEXT("%s.%s. %s:%s"), *When.Mid(6, 2), *When.Mid(4, 2), *When.Mid(9, 2), *When.Mid(11, 2));
		}
		const int32 Minutes = FMath::RoundToInt(Entry.Seconds / 60.f);
		// under an hour in minutes, otherwise as h:mm — "1:30 min" for 90 minutes reads wrong
		const FString Duration = Minutes < 60 ? FString::Printf(TEXT("%d min"), Minutes)
			: FString::Printf(TEXT("%d:%02d h"), Minutes / 60, Minutes % 60);
		// Gear carries the ride index for the Strava upload on Enter; 58.1: a ride on Strava says so
		FString Value = WLSettings::Format(TEXT("{0} · {1} · {2} · {3} W"), { WorldNameOf(Entry.Map), Duration, WLSettings::Distance(Entry.Km), WLSettings::Num(Entry.AvgPower) });
		const FString Fit = FWLHistory::RidePath(Entry);
		if (!Fit.IsEmpty() && WLStrava::LoadState(Fit).ActivityId > 0)
		{
			Value += FString(TEXT(" · ")) + T(TEXT("auf Strava"));
		}
		HistoryRows.Add({ EItem::History, When, Value, true, HistoryRides.Add(Entry) });
	}
	HistoryRows.Add({ EItem::Back, T(TEXT("Zurück")), TEXT("") });
}

void AWLHud::UploadToStrava(const FWLHistoryEntry& Entry)
{
	if (!WLSettings::PrivateServices())
	{
		return;
	}
	if (bStravaBusy)
	{
		Message(T(TEXT("Strava: Upload läuft noch")), 3.f);
		return;
	}
	const FString Path = FWLHistory::RidePath(Entry);
	if (Path.IsEmpty() || !FPaths::FileExists(Path))
	{
		Message(T(TEXT("Strava: keine FIT-Datei zu dieser Fahrt")), 6.f);
		return;
	}
	Message(T(TEXT("Strava: lade hoch …")), 4.f);
	bStravaBusy = true;
	const FString Name = FString::Printf(TEXT("%s %s"), *WorldNameOf(Entry.Map), *Entry.Started);
	TWeakObjectPtr<AWLHud> WeakThis(this);
	WLStrava::Upload(Path, Name, [WeakThis](bool bOk, const FString& Text)
	{
		if (AWLHud* Hud = WeakThis.Get())
		{
			Hud->bStravaBusy = false;
		}
		UE_LOG(LogTemp, Log, TEXT("WL Strava: %s"), *Text);
		if (AWLHud* Hud = WeakThis.Get())
		{
			Hud->Message(Text, bOk ? 6.f : 10.f); // the response already contains "Strava: …"
			if (Hud->Menu == EMenu::History)
			{
				// 58.1: the ride's row now says "auf Strava"; the cursor stays where it was
				const int32 Index = Hud->MenuIndex;
				Hud->BuildHistory();
				Hud->MenuIndex = FMath::Clamp(Index, 0, Hud->HistoryRows.Num() - 1);
			}
		}
	});
}

FString AWLHud::WorkoutHelp(const FMenuRow& Row) const
{
	const FWorkoutEntry* Entry = nullptr;
	if (Row.Item == EItem::Workout && Workouts.IsValidIndex(Row.Gear))
	{
		Entry = &Workouts[Row.Gear];
	}
	else if (Row.Item == EItem::Plan)
	{
		// The plan shows the same summary as the library, provided the file is listed there
		const FString Next = WLPlan::NextFile(UWLProfile::Get().PlanDone);
		for (const FWorkoutEntry& E : Workouts)
		{
			if (E.File == Next)
			{
				Entry = &E;
				break;
			}
		}
	}
	if (!Entry)
	{
		return Row.Item == EItem::Workout ? FString(T(TEXT("ohne Sollwerte: du fährst nach Gefühl"))) : FString();
	}
	const FString Blocks = Entry->Blocks.IsEmpty() ? FString() : WLSettings::Format(TEXT("Blöcke: {0}"), { Entry->Blocks });
	return Blocks.IsEmpty() ? Entry->Description
		: Entry->Description.IsEmpty() ? Blocks : Entry->Description + TEXT("\n") + Blocks;
}

FString AWLHud::FtpTestHelp(const FMenuRow& Row) const
{
	if (Row.Item != EItem::FtpTest)
	{
		return FString();
	}
	return T(Row.Gear == 1
		? TEXT("20 Minuten frei fahren, so gleichmäßig wie möglich. Die FTP ist 95 % des Schnitts.")
		: TEXT("Jede Minute 20 Watt mehr, bis du aussteigst. Die FTP ist 75 % der besten Minute."));
}

TArray<AWLHud::FMenuRow> AWLHud::HudPageRows(const UWLProfile& Profile, int32 Mode)
{
	// 50.2: the HUD page - the mode whose elements are listed, the main switch, the style, one row per
	// element and the reset to the mode's standard set. The texts take the language of the profile that
	// is handed in, so the menu test does not depend on the stored one
	const int32 Shown = FMath::Clamp(Mode, 0, WLHudElements::NumModes - 1);
	const uint16 Mask = Profile.HudShown[Shown];
	const int32 Language = Profile.Language;
	auto SwitchValue = [Language](bool bOn)
	{
		return FString::Printf(TEXT("‹ %s ›"), WLSettings::T(bOn ? TEXT("An") : TEXT("Aus"), Language));
	};
	TArray<FMenuRow> Rows = {
		{ EItem::HudRideMode, WLSettings::T(TEXT("Fahrmodus"), Language),
			FString::Printf(TEXT("‹ %s ›"), WLSettings::T(WLHudElements::ModeName(EWLHudMode(Shown)), Language)) },
		// The old "Aus" is the main switch now; the elements below keep their state while it is off
		{ EItem::HudMaster, WLSettings::T(TEXT("Hauptschalter"), Language), SwitchValue(Profile.HudMode < 2) },
		{ EItem::HudStyle, WLSettings::T(TEXT("HUD-Stil"), Language),
			FString::Printf(TEXT("‹ %s ›"), WLSettings::T(WlHudStyleName(Profile.HudStyle), Language)) },
		{ EItem::Header, WLSettings::T(TEXT("Anzeigen"), Language), TEXT(""), false },
	};
	for (int32 Index = 0; Index < WLHudElements::NumElements; ++Index)
	{
		const EWLHudElement Element = EWLHudElement(Index);
		Rows.Add({ EItem::HudElement, WLSettings::T(WLHudElements::Name(Element), Language),
			SwitchValue(WLHudElements::Shows(Mask, Element)), true, Index });
	}
	Rows.Add({ EItem::HudReset, WLSettings::T(TEXT("Zurücksetzen"), Language),
		WLSettings::T(TEXT("Standard für diesen Modus"), Language) });
	Rows.Add({ EItem::Back, WLSettings::T(TEXT("Zurück"), Language), TEXT("") });
	return Rows;
}

int32 AWLHud::HudModeStep(int32 Mode, int32 Dir)
{
	return (Mode + Dir + WLHudElements::NumModes) % WLHudElements::NumModes;
}

AWLHud::EMenu AWLHud::BackTarget(EMenu Page)
{
	// 50.2: the HUD page comes from the settings' display tab, also when it is opened directly; every other
	// page without a stack leads to the main menu, as before
	return Page == EMenu::Hud ? EMenu::Settings : EMenu::Main;
}

TArray<AWLHud::FMenuRow> AWLHud::MenuRows() const
{
	if (Menu == EMenu::Summary)
	{
		return SummaryRows;
	}
	if (Menu == EMenu::History)
	{
		return HistoryRows;
	}
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	const AWLRoad* Road = Bike ? Bike->GetRoad() : nullptr;
	const UWLProfile& Profile = UWLProfile::Get();
	FString Route = TEXT("-");
	if (Road && Road->GetRoutes().IsValidIndex(Road->GetActiveRoute()))
	{
		const FWLRoute& R = Road->GetRoutes()[Road->GetActiveRoute()];
		Route = FString::Printf(TEXT("%s, %s, %s"), *R.Name, *WLSettings::Distance(R.LengthM / 1000.f), *WLSettings::Elevation(R.ElevationM));
		if (!R.bFree && Road->GetLeadInLengthM() > 0.f)
		{
			Route += FString::Printf(TEXT(", %s %s"), T(TEXT("Zubringer")), *WLSettings::Distance(Road->GetLeadInLengthM() / 1000.f));
		}
	}
	const FMenuRow RouteRow{ EItem::Route, T(TEXT("Route")), FString::Printf(TEXT("‹ %s ›"), *Route) };
	const FMenuRow DetailRow{ EItem::Detail, T(TEXT("Grafik")), FString::Printf(TEXT("‹ %s ›"), T(WLDetail::Name(WLDetail::GetShown()))) };
	const FMenuRow DifficultyRow{ EItem::Difficulty, T(TEXT("Trainer-Schwierigkeit")), FString::Printf(TEXT("‹ %.0f %% ›"), Profile.TrainerDifficultyPct) };
	// 86.2: follow the road or steer by hand
	const FMenuRow SteerRow{ EItem::SteerMode, T(TEXT("Lenken")), FString::Printf(TEXT("‹ %s ›"), T(Profile.SteerMode == 1 ? TEXT("Selbst") : TEXT("Automatisch"))) };
	// The FTP test only starts on Enter; the row is locked during a test
	const FMenuRow FtpTestRow{ EItem::FtpTest, T(TEXT("FTP-Test")),
		FtpTest != EWLFtpTest::None ? FString(T(TEXT("läuft")))
			: FString::Printf(TEXT("‹ %s ›"), FtpTestChoice == 0 ? T(TEXT("Rampentest")) : T(TEXT("20-min-Test"))),
		FtpTest == EWLFtpTest::None };
	const FMenuRow QuitRow{ EItem::Quit, T(TEXT("Beenden")), TEXT("") };
	const FMenuRow BackRow{ EItem::Back, T(TEXT("Zurück")), TEXT("") };
	const FMenuRow WeightRow{ EItem::Weight, T(TEXT("Gewicht")), FString::Printf(TEXT("‹ %.0f kg ›"), Profile.WeightKg) };
	const FMenuRow AccountRow{ EItem::Account, T(TEXT("Konto")), AccountText() };
	// 58.3: no athlete name in the demo video (-wlnoaccount), like the e-mail
	const FMenuRow StravaRow{ EItem::Strava, TEXT("Strava"), !bStravaLoggedIn ? FString(T(TEXT("nicht verbunden")))
		: bHideAccount || StravaAthlete.IsEmpty() ? FString(T(TEXT("verbunden")))
		: WLSettings::Format(TEXT("verbunden als {0}"), { StravaAthlete }) };
	const FMenuRow FtpRow{ EItem::Ftp, TEXT("FTP"), FString::Printf(TEXT("‹ %.0f W ›"), Profile.FtpW) };
	const FMenuRow MaxHrRow{ EItem::MaxHeartRate, T(TEXT("Maximaler Puls")), FString::Printf(TEXT("‹ %.0f bpm ›"), Profile.MaxHeartRate) };
	const FMenuRow PlanRow{ EItem::Plan, T(TEXT("Nächste Einheit")),
		WLSettings::Format(TEXT("‹ Woche {0}, {1}/{2}: {3} ›"), { WLSettings::Num(WLPlan::Week(Profile.PlanDone)),
			WLSettings::Num(WLPlan::Unit(Profile.PlanDone)), WLSettings::Num(WLPlan::UnitsPerWeek),
			FPaths::GetBaseFilename(WLPlan::NextFile(Profile.PlanDone)) }) };
	// Ridden routes of the loaded world: the world page shows them as progress
	const FString Map = UGameplayStatics::GetCurrentLevelName(this);
	int32 Ridden = 0, Routes = 0;
	if (Road)
	{
		for (const FWLRoute& R : Road->GetRoutes())
		{
			if (R.bFree)
			{
				continue;
			}
			++Routes;
			Ridden += Profile.HasRide(Map + TEXT("/") + R.Name) ? 1 : 0;
		}
	}
	const FMenuRow TrainerRow{ EItem::Trainer, T(TEXT("Geräte")), (Bike && Bike->IsTrainerActive()) || WLBle::IsConnected()
		? (WLBle::IsConnected() && !WLBle::ConnectedName().IsEmpty() ? WLBle::ConnectedName() : FString(T(TEXT("verbunden"))))
		: FString(T(TEXT("nicht verbunden: Geräte wählen"))) };
	// Subpages: world, route, workout, profile (14.1/14.2)
	if (Menu == EMenu::Worlds)
	{
		// Step 3: the worlds; picking one loads it and opens its routes (step 4).
		// 90.1: the page shows them on a stage and a strip; the rows start at the first world, Gear = index
		// 69.5: after them the index's offers (download, progress, update, "update needed")
		TArray<FMenuRow> Rows;
		UWLWorldStore* Store = WorldStore(this);
		// On the start map no world is loaded: no row says "geladen", and Enter loads the picked one
		const int32 Current = Road ? CurrentWorld(this) : INDEX_NONE;
		for (int32 i = 0; i < WLWorldList().Num(); ++i)
		{
			const FWLWorld& World = WLWorldList()[i];
			// 69.5: a world removed on this page leaves the list only at the next level
			if (World.bDownloadable && (!Store || !Store->IsMounted(World.Map)))
			{
				continue;
			}
			const bool bUnlocked = Profile.Level() >= World.UnlockLevel;
			const UWLContentStore* Packs = ContentStore(this);
			const bool bNeedsPack = WLWorlds::NeedsPackDownload(World, Packs && Packs->IsMounted(World.Map));
			FString Value;
			if (!bUnlocked)
			{
				Value = WLSettings::Format(TEXT("ab Level {0}"), { WLSettings::Num(World.UnlockLevel) });
			}
			else if (i == Current)
			{
				Value = WLSettings::Format(TEXT("geladen · {0}/{1} Routen"), { WLSettings::Num(Ridden), WLSettings::Num(Routes) });
			}
			else if (bNeedsPack)
			{
				// 130.6: optional world pack not installed: its size (the stage pill starts the download)
				Value = WorldPackSize(this, World.Map);
				if (Value.IsEmpty())
				{
					Value = FString(T(TEXT("nicht erreichbar")));
				}
			}
			else
			{
				// Only the loaded map knows the routes of other worlds; there the number of rides counts
				const FString Prefix = FString(World.Map) + TEXT("/");
				int32 Count = 0;
				for (const FString& Ride : Profile.RidesDone)
				{
					Count += Ride.StartsWith(Prefix) ? 1 : 0;
				}
				// Other worlds only know the routes with a ride on record; the count is distinct routes,
				// not rides, because RidesDone keeps one entry per route (18.5)
				Value = Count == 1 ? FString(T(TEXT("eine Route gefahren")))
					: WLSettings::Format(TEXT("{0} Routen gefahren"), { WLSettings::Num(Count) });
			}
			// 90.1: a locked world can be looked at on the stage; Enter names the level it needs (OpenWorld)
			Rows.Add({ EItem::World, T(*World.Name), Value, true, i });
		}
		if (Store)
		{
			// One row per world of the index that is not playable with this base yet. A mounted world is on the
			// stage already; a newer offer for it becomes an update row.
			const FString Base = UWLWorldStore::RunningBase();
			TSet<FString> Seen;
			for (const WLWorldStore::FOffer& Offer : Store->GetOffers())
			{
				const FString& Id = Offer.World.Map;
				if (Seen.Contains(Id))
				{
					continue;
				}
				const WLWorldStore::FOffer* Best = WLWorldStore::PickOffer(Store->GetOffers(), Id, Base);
				const FWLWorld* Have = WLWorldStore::PickInstalled(Store->GetInstalled(), Id, Base);
				if (Have && (!Best || Have->Version >= Best->World.Version))
				{
					continue; // installed for this base: the stage shows it, or the log says why it did not mount
				}
				if (!Have && Store->IsMounted(Id))
				{
					continue; // 69.6: an editor build has the worlds of its checkout on the stage without a download
				}
				const WLWorldStore::FOffer& Shown = Best ? *Best : Offer;
				int64 Bytes = 0;
				for (const WLWorldStore::FFile& File : Shown.Files)
				{
					Bytes += File.Size;
				}
				const FString Size = WorldSize(Bytes);
				const WLWorldStore::EState State = Store->GetState(Id);
				FString Value;
				bool bEnabled = true;
				switch (State)
				{
				case WLWorldStore::EState::Downloading:
					// Selectable, so the selection stays on the running download and its bar; Enter does nothing
					Value = WLSettings::Format(TEXT("Lädt … {0} %"), { WLSettings::Num(Store->GetProgress() * 100.f, 0) });
					break;
				case WLWorldStore::EState::Failed:
					Value = WLSettings::Format(TEXT("{0} · fehlgeschlagen · Enter: erneut laden"), { Size });
					break;
				case WLWorldStore::EState::Update:
					Value = WLSettings::Format(TEXT("{0} · Enter: Update laden"), { Size });
					break;
				case WLWorldStore::EState::NeedsUpdate:
					// Selectable only when something is installed to remove; Enter has nothing to do
					Value = WLSettings::Format(TEXT("Update nötig · Basis {0}"), { Shown.World.BaseRelease });
					bEnabled = Store->GetInstalled().ContainsByPredicate([&Id](const FWLWorld& W) { return W.Map == Id; });
					break;
				default:
					Value = WLSettings::Format(TEXT("{0} · Enter: laden"), { Size });
					break;
				}
				Seen.Add(Id);
				Rows.Add({ EItem::WorldDownload, T(*Shown.World.Name), Value, bEnabled, int32(State), Id });
			}
			// Installed, but not on the stage: just downloaded in this session (the list follows with the next
			// level) or built for another base (not mounted). The latter still says why it is not drivable.
			for (const FWLWorld& World : Store->GetInstalled())
			{
				const FWLWorld* Listed = WLWorldList().FindByPredicate([&World](const FWLWorld& W) { return W.Map == World.Map; });
				const bool bOnStage = Listed && (!Listed->bDownloadable || Store->IsMounted(World.Map));
				if (Seen.Contains(World.Map) || bOnStage)
				{
					continue;
				}
				Seen.Add(World.Map);
				const WLWorldStore::EState State = Store->GetState(World.Map);
				if (State == WLWorldStore::EState::Installed)
				{
					Rows.Add({ EItem::WorldDownload, T(*World.Name), FString(T(TEXT("installiert · Enter: laden"))), true, int32(State), World.Map });
				}
				else if (State == WLWorldStore::EState::NeedsUpdate)
				{
					// Selectable, so Entf can remove it; Enter has nothing to do
					Rows.Add({ EItem::WorldDownload, T(*World.Name),
						WLSettings::Format(TEXT("Update nötig · Basis {0}"), { World.BaseRelease }), true, int32(State), World.Map });
				}
				else if (State == WLWorldStore::EState::Failed)
				{
					// Installed but not mounted (an editor without -UsePaks, a broken pak): removable all the same
					Rows.Add({ EItem::WorldDownload, T(*World.Name), FString(T(TEXT("nicht eingehängt · Entf: entfernen"))),
						true, int32(State), World.Map });
				}
			}
			// 69.7: without the index nothing hints at the worlds to download
			if (Store->IndexFailed())
			{
				Rows.Add({ EItem::WorldDownload, T(TEXT("Weitere Welten")), FString(T(TEXT("nicht erreichbar"))), false,
					int32(WLWorldStore::EState::Unknown) });
			}
		}
		Rows.Add(BackRow);
		return Rows;
	}
	if (Menu == EMenu::Routes)
	{
		// Step 4: the routes of the loaded world; Enter starts the ride with the picked mode.
		// 24.5: the page shows them as cards, so the rows start at the first route and follow the card grid
		TArray<FMenuRow> Rows;
		if (!Road)
		{
			Rows.Add({ EItem::Info, T(TEXT("Keine Welt geladen")), TEXT(""), false });
			Rows.Add(BackRow);
			return Rows;
		}
		for (int32 i = 0; i < Road->GetRoutes().Num(); ++i)
		{
			const FWLRoute& R = Road->GetRoutes()[i];
			// Per route: the lead-in of the active route says nothing about the others
			const float FeederKm = Road->GetNetwork().RouteLengthM(R.LeadIn) / 1000.f;
			FString Value = FString::Printf(TEXT("%s · %s"), *WLSettings::Distance(R.LengthM / 1000.f), *WLSettings::Elevation(R.ElevationM));
			if (!R.bFree && FeederKm > 0.f)
			{
				Value += FString::Printf(TEXT(" · %s %s"), T(TEXT("Zubringer")), *WLSettings::Distance(FeederKm));
			}
			if (i == Road->GetActiveRoute())
			{
				Value += WLSettings::Format(TEXT(" · {0}"), { T(TEXT("aktiv")) });
			}
			if (Profile.HasRide(Map + TEXT("/") + R.Name))
			{
				Value += TEXT(" · ✓"); // ridden, counts for progress and badges
			}
			// Route names are data and stay German, like workout and gear names
			Rows.Add({ EItem::Route, R.Name, Value, true, i });
		}
		Rows.Add(BackRow);
		return Rows;
	}
	if (Menu == EMenu::Workouts)
	{
		TArray<FMenuRow> Rows;
		// 19.2: the library is grouped by category (catalog order), files without a tag end up under "Weitere"
		auto AddGrouped = [this, &Rows](const TArray<int32>& Indices)
		{
			TArray<FString> Categories;
			for (int32 Index : Indices)
			{
				Categories.Add(Workouts[Index].Category);
			}
			for (const TPair<FString, TArray<int32>>& Group : WLWorkout::GroupCategories(Categories))
			{
				const FString Header = Group.Key.IsEmpty() ? T(TEXT("Weitere")) : Group.Key;
				Rows.Add({ EItem::Header, Header, TEXT(""), false });
				for (int32 Index : Group.Value)
				{
					const FWorkoutEntry& W = Workouts[Indices[Index]];
					Rows.Add({ EItem::Workout, W.Label, W.Value, true, Indices[Index] });
				}
			}
		};
		if (!WorkoutQuery.IsEmpty())
		{
			// 18.4: the search narrows the library; the query itself stands in the help line
			TArray<int32> Hits;
			for (int32 i = 0; i < Workouts.Num(); ++i)
			{
				const FWorkoutEntry& W = Workouts[i];
				if (WLWorkout::Matches(WorkoutQuery, WLWorkout::SearchText(W.Label, W.Category, W.Value, W.Description, W.Blocks)))
				{
					Hits.Add(i);
				}
			}
			AddGrouped(Hits);
			if (Rows.IsEmpty())
			{
				Rows.Add({ EItem::Info, T(TEXT("Kein Workout passt")), TEXT(""), false });
			}
			Rows.Add(BackRow);
			return Rows;
		}
		// 24.9: the tiles above the list pick the category, so only its sessions are listed; free ride and
		// training plan belong to none of them and follow under "Weitere"
		if (WorkoutGroups.IsValidIndex(WorkoutCategory))
		{
			for (int32 Index : WorkoutGroups[WorkoutCategory].Indices)
			{
				const FWorkoutEntry& W = Workouts[Index];
				Rows.Add({ EItem::Workout, W.Label, W.Value, true, Index });
			}
		}
		if (Rows.IsEmpty())
		{
			Rows.Add({ EItem::Info, T(TEXT("Keine Workouts gefunden")), TEXT(""), false });
		}
		Rows.Add({ EItem::Header, T(TEXT("Weitere")), TEXT(""), false });
		Rows.Add({ EItem::Workout, T(TEXT("Freie Fahrt")), T(TEXT("ohne Sollwerte")), true, INDEX_NONE });
		Rows.Add(PlanRow);
		Rows.Add(BackRow);
		return Rows;
	}
	if (Menu == EMenu::Race)
	{
		// 18.4: the field and the run as facts, below the start row; same values as AWLGameMode::StartRace
		TArray<FMenuRow> Rows;
		Rows.Add({ EItem::Header, T(TEXT("Feld")), TEXT(""), false });
		Rows.Add({ EItem::Info, T(TEXT("Du")), T(TEXT("deine Leistung")), false });
		// 22.2: count and strength as steppers; the start row shows the field they produce, so what you see
		// at the line is what the page promised
		const int32 Bots = FMath::Clamp(Profile.RaceBots, 1, FWLRace::MaxBots);
		Rows.Add({ EItem::RaceBots, T(TEXT("Anzahl")), FString::Printf(TEXT("‹ %d ›"), Bots) });
		Rows.Add({ EItem::RaceStrength, T(TEXT("Stärke")),
			FString::Printf(TEXT("‹ %.1f W/kg ›"), Profile.RaceStrengthWkg) });
		Rows.Add({ EItem::Header, T(TEXT("Ablauf")), TEXT(""), false });
		Rows.Add({ EItem::Info, T(TEXT("Kurs")), T(TEXT("eine Runde")), false });
		Rows.Add({ EItem::Info, T(TEXT("Start")),
			WLSettings::Format(TEXT("{0} s Countdown"), { WLSettings::Num(FWLRace::CountdownS) }), false });
		// 22.2: the start row shows the field the steppers produce, as a range from first to last rider
		const float FirstWkg = FWLRace::BotWkgAt(0, Bots, Profile.RaceStrengthWkg);
		const float LastWkg = FWLRace::BotWkgAt(Bots - 1, Bots, Profile.RaceStrengthWkg);
		Rows.Add({ EItem::Race, T(TEXT("Rennen starten")),
			Bots > 1 ? WLSettings::Format(TEXT("{0} + {1} {2} · {3}–{4} W/kg"),
				{ T(TEXT("Du")), WLSettings::Num(Bots), T(TEXT("Bots")), WLSettings::Num(FirstWkg, 1), WLSettings::Num(LastWkg, 1) })
				: WLSettings::Format(TEXT("{0} + 1 {1} · {2} W/kg"),
					{ T(TEXT("Du")), T(TEXT("Bot")), WLSettings::Num(FirstWkg, 1) }) });
		Rows.Add(BackRow);
		return Rows;
	}
	if (Menu == EMenu::Group)
	{
		// 18.4: what AWLGameMode::StartGroupRide puts on the road (leader 2.5 W/kg, three riders, waits at 40 m)
		return {
			{ EItem::Header, T(TEXT("Feld")), TEXT(""), false },
			{ EItem::Info, T(TEXT("Gruppenleiter")), TEXT("2.5 W/kg"), false },
			{ EItem::Info, T(TEXT("Mitfahrer")), T(TEXT("drei, nebeneinander")), false },
			{ EItem::Header, T(TEXT("Ablauf")), TEXT(""), false },
			{ EItem::Info, T(TEXT("Warten")), T(TEXT("hält, wenn du mehr als 40 m zurückliegst")), false },
			{ EItem::GroupRide, T(TEXT("Gruppenfahrt starten")), TEXT("") },
			BackRow,
		};
	}
	if (Menu == EMenu::FtpTest)
	{
		// 18.4: both tests with their description in the help line; Enter starts the selected one
		return {
			{ EItem::Header, T(TEXT("Tests")), TEXT(""), false },
			{ EItem::FtpTest, T(TEXT("Rampentest")), T(TEXT("20 min · Rampe")), true, 0 },
			{ EItem::FtpTest, T(TEXT("20-min-Test")), T(TEXT("20 min · Zeitfahren")), true, 1 },
			BackRow,
		};
	}
	if (Menu == EMenu::Profile)
	{
		const FMenuRow VersionRow{ EItem::Version, T(TEXT("Version")), UWLWorldStore::RunningBase(), false };
		return WLSettings::PrivateServices() ? TArray<FMenuRow>{ WeightRow, FtpRow, MaxHrRow, FtpTestRow, AccountRow, StravaRow, VersionRow, BackRow }
			: TArray<FMenuRow>{ WeightRow, FtpRow, MaxHrRow, FtpTestRow, AccountRow, VersionRow, BackRow };
	}
	if (Menu == EMenu::Account)
	{
		// 11.6: typing happens in the text box of the selected row (the widget owns it), Enter logs in
		const UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr;
		const FString Status = Net ? Net->GetAccountInfo() : FString();
		TArray<FMenuRow> AccountRows = {
			{ EItem::Header, T(TEXT("Konto")), AccountText(), false },
			{ EItem::AccountEmail, T(TEXT("E-Mail")), AccountEmailDraft },
			{ EItem::AccountPassword, T(TEXT("Passwort")), FString::ChrN(AccountPasswordDraft.Len(), TEXT('*')) },
			{ EItem::AccountLogin, T(TEXT("Anmelden")), Status.IsEmpty() ? FString(T(TEXT("Enter"))) : Status },
			{ EItem::AccountRegister, T(TEXT("Registrieren")), TEXT("") },
			// 11.8: always in its place, so the answer of /me moves no row under the cursor; Subscribe says
			// why it does nothing for a paid or locked account
			{ EItem::AccountSubscribe, T(TEXT("Abo abschließen")), TEXT("") },
			BackRow,
		};
		return AccountRows;
	}
	if (Menu == EMenu::Strava)
	{
		// 58.3: the player's own Strava API app (strava.com/settings/api, callback domain "localhost");
		// the secret is typed like the password and only shown as stars
		const FString LoginValue = WLStrava::IsLoginExchanging() ? FString(T(TEXT("Strava prüft …")))
			: WLStrava::IsLoginRunning() ? FString(T(TEXT("Browser geöffnet – dort bestätigen")))
			: !StravaLoginStatus.IsEmpty() ? StravaLoginStatus : FString(T(TEXT("Enter")));
		TArray<FMenuRow> StravaRows = {
			{ EItem::Info, T(TEXT("Status")), StravaRow.Value, false },
			{ EItem::StravaClientId, T(TEXT("Client-ID")), StravaClientIdDraft },
			{ EItem::StravaSecret, T(TEXT("Client-Secret")), FString::ChrN(StravaSecretDraft.Len(), TEXT('*')) },
			{ EItem::StravaLogin, T(TEXT("Anmelden")), LoginValue },
		};
		if (bStravaLoggedIn)
		{
			StravaRows.Add({ EItem::StravaLogout, T(TEXT("Abmelden")), TEXT("") });
		}
		StravaRows.Add(BackRow);
		return StravaRows;
	}
	if (Menu == EMenu::Devices)
	{
		// 24.8: the found devices of the channel with name, manufacturer and type; Enter picks one, Space
		// switches its autoconnect. Options 0 and 1 are "automatic" and "off", the list starts after them
		const TArray<WLBle::FDevice> Found = WLAnt::AllDevices();
		const FString& Chosen = DeviceChannel == WLBle::EChannel::Power ? Profile.BlePowerId
			: DeviceChannel == WLBle::EChannel::Cadence ? Profile.BleCadenceId : Profile.BlePulseId;
		// 48.2: the same list as the key handling below, chosen device included - otherwise the rows shift
		const TArray<FString> Options = WLBle::Choices(DeviceChannel, Found, Chosen);
		const bool bAuto = DeviceChannel == WLBle::EChannel::Power ? Profile.bBlePowerAuto
			: DeviceChannel == WLBle::EChannel::Cadence ? Profile.bBleCadenceAuto : Profile.bBlePulseAuto;
		// Screenshot run with sample devices (Mac/WLBleMac.mm): the first one counts as chosen, so the list shows
		// its autoconnect state. Only the display changes, the profile is untouched.
		static const bool bFakeChosen = FParse::Param(FCommandLine::Get(), TEXT("wlfakedevices"));
		TArray<FMenuRow> Rows;
		for (int32 i = 2; i < Options.Num(); ++i)
		{
			const WLBle::FDevice* Device = Found.FindByPredicate([&Options, i](const WLBle::FDevice& Candidate)
			{
				return Candidate.Id.Equals(Options[i], ESearchCase::IgnoreCase);
			});
			if (!Device)
			{
				continue;
			}
			const bool bChosen = bFakeChosen ? i == 2
				: !Chosen.IsEmpty() && Chosen.Equals(Options[i], ESearchCase::IgnoreCase);
			const FString Name = Device->Name.IsEmpty() ? FString(T(TEXT("Unbenanntes Gerät"))) : Device->Name;
			FString Value = WLBle::DeviceKind(*Device, Profile.Language);
			if (Device->Rssi != INDEX_NONE)
			{
				Value += FString::Printf(TEXT(" · %d dBm"), Device->Rssi);
			}
			// 101.1: the battery service is only readable while connected, so most rows stay without one
			const FString Battery = WLBle::BatteryLabel(Device->Battery, Profile.Language);
			if (!Battery.IsEmpty())
			{
				Value += FString(TEXT(" · ")) + Battery;
			}
			// 101.1: macOS keeps a pairing the device has dropped; retrying cannot help, the entry has to go
			if (Device->bPairingStale)
			{
				Value += FString(T(TEXT(" · Paarung veraltet – Gerät in macOS entfernen")));
			}
			if (bChosen)
			{
				Value += bAuto ? FString(T(TEXT(" · Autoconnect an"))) : FString(T(TEXT(" · Autoconnect aus")));
			}
			Rows.Add({ EItem::BleDevice, (bChosen ? FString(TEXT("✓ ")) : FString()) + Name, Value });
		}
		if (Rows.IsEmpty())
		{
			// say why the list stays empty instead of promising a search that cannot run
			const FString Hint = WLBle::GetState() == WLBle::EState::Ready ? FString(T(TEXT("Suche läuft …")))
				: FString(T(WLBle::StateName(WLBle::GetState())));
			Rows.Add({ EItem::Info, T(TEXT("Keine Geräte gefunden")), Hint, false });
		}
		Rows.Add(BackRow);
		return Rows;
	}
	if (Menu == EMenu::Pairing)
	{
		// 2.5: device picker per channel; left/right cycles through Automatic, Off and the found devices
		const TArray<WLBle::FDevice> Found = WLAnt::AllDevices();
		// 83.5: "automatisch" also names the ANT+ device that serves the channel
		const bool bPowerConnected = WLBle::IsConnected() || WLAnt::IsConnected(WLBle::EChannel::Power);
		const FString PowerName = WLBle::IsConnected() ? WLBle::ConnectedName() : WLAnt::ConnectedName(WLBle::EChannel::Power);
		auto ChannelValue = [&Found, bPowerConnected, &PowerName, &Profile](WLBle::EChannel Channel, const FString& ProfileId, const FString& Name, bool bAuto)
		{
			const FString Id = WLBle::IsDemoAutoconnect() ? FString() : ProfileId; // 56.2: the demo shows the autoconnect
			// 101.1: battery of the device that serves the channel, once it is connected and reported one;
			// the cadence card may show the trainer, which reports cadence itself
			auto BatterySuffix = [&Profile](const WLBle::FDevice* Device)
			{
				const FString Label = Device ? WLBle::BatteryLabel(Device->Battery, Profile.Language) : FString();
				return Label.IsEmpty() ? FString() : FString(TEXT(" · ")) + Label;
			};
			if (Id.IsEmpty())
			{
				// 56.2: automatic shows what it found, so the autoconnect is visible on the card
				const FString Device = WLBle::ChannelDevice(Channel, Found, bPowerConnected, PowerName);
				if (Device.IsEmpty())
				{
					return FString(T(TEXT("‹ Automatisch ›")));
				}
				const WLBle::FDevice* Serving = WLBle::ChannelDeviceInfo(Channel, Found);
				if (Serving == nullptr && Channel == WLBle::EChannel::Cadence)
				{
					Serving = WLBle::ChannelDeviceInfo(WLBle::EChannel::Power, Found); // the trainer stands in for cadence
				}
				return WLSettings::Format(TEXT("‹ Automatisch · {0}{1} ›"), { Device, BatterySuffix(Serving) });
			}
			if (Id == WLBle::OffDevice)
			{
				return FString(T(TEXT("‹ Aus ›")));
			}
			const WLBle::FDevice* Chosen = Found.FindByPredicate([&Id](const WLBle::FDevice& Device)
			{
				return Device.bConnected && Device.Id.Equals(Id, ESearchCase::IgnoreCase);
			});
			const bool bFound = Found.ContainsByPredicate([&Id](const WLBle::FDevice& Device)
			{
				return Device.Id.Equals(Id, ESearchCase::IgnoreCase);
			});
			const FString Suffix = bFound ? (bAuto ? FString() : FString(T(TEXT(", Autoconnect aus"))))
				: FString(T(TEXT(", nicht gefunden")));
			return FString::Printf(TEXT("‹ %s%s%s ›"), *WLBle::DeviceLabel(Found, Id, Name), *Suffix, *BatterySuffix(Chosen));
		};
		FString Control = T(TEXT("–"));
		if (WLBle::ControlAvailable() || WLAnt::ControlAvailable())
		{
			Control = T(TEXT("über die Leistungsquelle"));
		}
		else if (WLBle::IsConnected() || WLAnt::IsConnected(WLBle::EChannel::Power))
		{
			Control = T(TEXT("nicht verfügbar (Powermeter)"));
		}
		// Spindown/calibration (2.6/83.7): status from the fitness machine notification or the ANT+ answer
		const bool bAntCalibration = WLAnt::CalibrationAvailable();
		FString Calibration;
		switch (bAntCalibration ? WLAnt::CalibrationState() : WLBle::SpinDownState())
		{
		case 1: Calibration = T(TEXT("läuft: treten, dann ausrollen lassen")); break;
		case 2: Calibration = T(TEXT("fertig")); break;
		case 3: Calibration = T(TEXT("fehlgeschlagen oder nicht unterstützt")); break;
		case 4: Calibration = T(TEXT("nicht treten")); break;
		default:
			Calibration = bAntCalibration || WLBle::ControlAvailable() ? FString(T(TEXT("Enter: Spindown starten")))
				: FString(T(TEXT("nur mit Trainer (Control Point)")));
			break;
		}
		TArray<FMenuRow> Rows = {
			{ EItem::Header, T(TEXT("Sensoren")), TEXT(""), false },
			{ EItem::BlePower, T(TEXT("Leistung")), ChannelValue(WLBle::EChannel::Power, Profile.BlePowerId, Profile.BlePowerName, Profile.bBlePowerAuto) },
			{ EItem::BleCadence, T(TEXT("Trittfrequenz")), ChannelValue(WLBle::EChannel::Cadence, Profile.BleCadenceId, Profile.BleCadenceName, Profile.bBleCadenceAuto) },
			{ EItem::BlePulse, T(TEXT("Puls")), ChannelValue(WLBle::EChannel::HeartRate, Profile.BlePulseId, Profile.BlePulseName, Profile.bBlePulseAuto) },
			{ EItem::Header, T(TEXT("Trainer")), TEXT(""), false },
			{ EItem::BleControl, T(TEXT("Steuerung")), Control, false },
			{ EItem::BleCalibration, T(TEXT("Kalibrieren")), Calibration, WLBle::ControlAvailable() || WLAnt::CalibrationAvailable() },
			{ EItem::BleStatus, T(TEXT("Status")),
				WLSettings::Format(TEXT("{0} · {1} Geräte"), { FString(T(WLBle::StateName(WLBle::GetState()))), WLSettings::Num(Found.Num()) }), false },
			// 83.5: the stick on the same page — "kein USB-Stick", "Stick belegt", "Netzwerkschlüssel fehlt" …
			{ EItem::Info, TEXT("ANT+"),
				WLSettings::Format(TEXT("ANT+: {0}"), { FString(T(WLAnt::StateName(WLAnt::GetState()))) }), false },
			// 24.2: step 1 leads to the mode, whichever devices are connected
			{ EItem::Ride, T(TEXT("Weiter")), T(TEXT("Modus")) },
		};
		// This page is the root of the start flow; from the settings or the Modus page it goes back
		if (!MenuStack.IsEmpty())
		{
			Rows.Add({ EItem::Back, T(TEXT("Zurück")), TEXT("") });
		}
		return Rows;
	}
	if (Menu == EMenu::Pause)
	{
		// Time per power zone, only zones with time; the summary shows the same row in more detail
		const FString Zones = ZoneTimes(false);
		const FMenuRow ZoneRow{ EItem::Zone, T(TEXT("Zonen")), Zones.IsEmpty() ? FString(TEXT("–")) : FString::Printf(TEXT("‹ %s ›"), *Zones) };
		return { { EItem::Resume, T(TEXT("Weiterfahren")), TEXT("") }, RouteRow, DetailRow, DifficultyRow, SteerRow, ZoneRow,
			{ EItem::EndRide, T(TEXT("Fahrt beenden")), T(TEXT("zurück zum Hauptmenü")) }, QuitRow };
	}
	if (Menu == EMenu::Hud)
	{
		return HudPageRows(Profile, HudModeChoice); // 50.2
	}
	if (Menu == EMenu::Settings)
	{
		// Five tabs as in the draft; every row is one of the real settings, "Zurück" returns to the page the gear came from
		const FString FpsText = Profile.FpsLimit > 0 ? WLSettings::Num(Profile.FpsLimit) : FString(T(TEXT("Unbegrenzt")));
		const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
		const FIntPoint Res = Settings ? Settings->GetScreenResolution() : FIntPoint(1600, 900);
		TArray<FMenuRow> Rows;
		switch (SettingsTab)
		{
		case 1: // garage: the whole catalog next to the rider
		{
			// 38.12: the rider's own look first — who rides, how the skin, the hair and its colour look
			Rows.Add({ EItem::Figure, T(TEXT("Figur")), FString::Printf(TEXT("‹ %s ›"), T(WLGear::FigureName(Profile.RiderFigure))) });
			Rows.Add({ EItem::SkinTone, T(TEXT("Hautton")), WLSettings::Format(TEXT("‹ {0} von {1} ›"),
				{ WLSettings::Num(Profile.SkinTone + 1), WLSettings::Num(WLGear::SkinTones().Num()) }) });
			Rows.Add({ EItem::Hairstyle, T(TEXT("Frisur")), FString::Printf(TEXT("‹ %s ›"), T(WLGear::HairstyleName(Profile.Hairstyle))) });
			Rows.Add({ EItem::HairColor, T(TEXT("Haarfarbe")), FString::Printf(TEXT("‹ %s ›"), T(WLGear::HairColorName(Profile.HairColor))) });
			Rows.Add({ EItem::GlassesOn, T(TEXT("Brille")), Profile.GlassesOn ? T(TEXT("‹ An ›")) : T(TEXT("‹ Aus ›")) });
			const TArray<FWLGearItem>& Catalog = WLGear::Catalog();
			for (int32 i = 0; i < Catalog.Num(); ++i)
			{
				const FWLGearItem& Item = Catalog[i];
				const bool bOwned = Profile.Owns(Item.Id);
				const bool bEquipped = Profile.EquippedId(Item.Slot) == Item.Id;
				// Frames and wheels show their values, colors need none
				const FString Name = WLGear::IsBike(Item.Slot)
					? FString::Printf(TEXT("%s · %.1f kg · CdA %.0f %%"), Item.Name, Item.Kg, Item.Aero * 100.f)
					: FString(Item.Name);
				Rows.Add({ EItem::Gear, Name,
					bEquipped ? FString(T(TEXT("ausgerüstet"))) : bOwned ? FString(T(TEXT("ausrüsten"))) : WLSettings::Format(TEXT("{0} Watt-Punkte"), { WLSettings::Num(Item.Price) }),
					bOwned || Profile.WattPoints >= Item.Price, i });
			}
			break;
		}
		case 2: // trainer
			Rows = { TrainerRow, DifficultyRow, SteerRow };
			break;
		case 3: // display
			Rows = {
				// 50.2: the on/off page replaces the three-step "HUD-Umfang"; "HUD-Stil" moved there too
				{ EItem::Hud, T(TEXT("HUD")), TEXT("›") },
				{ EItem::Units, T(TEXT("Einheiten")), FString::Printf(TEXT("‹ %s ›"), Profile.Units == 0 ? TEXT("km") : TEXT("mi")) },
				{ EItem::Language, T(TEXT("Sprache")), FString::Printf(TEXT("‹ %s ›"), Profile.Language == 0 ? TEXT("Deutsch") : TEXT("English")) },
				{ EItem::Resolution, T(TEXT("Auflösung")), FString::Printf(TEXT("‹ %d × %d ›"), Res.X, Res.Y) },
				{ EItem::RenderScale, T(TEXT("Renderauflösung")), FString::Printf(TEXT("‹ %d %% ›"),
					FMath::RoundToInt(Settings ? Settings->ScalabilityQuality.ResolutionQuality : 100.f)) },
				{ EItem::Fps, T(TEXT("Bildrate")), FString::Printf(TEXT("‹ %s ›"), *FpsText) },
				{ EItem::Sound, T(TEXT("Ton")), FString::Printf(TEXT("‹ %s ›"), T(Profile.bSound ? TEXT("An") : TEXT("Aus"))) },
				{ EItem::CameraMotion, T(TEXT("Kamerabewegung")), FString::Printf(TEXT("‹ %s ›"), T(Profile.bCameraMotion ? TEXT("An") : TEXT("Aus"))) },
				{ EItem::Chat, T(TEXT("Chat")), FString::Printf(TEXT("‹ %s ›"), T(Profile.bChat ? TEXT("An") : TEXT("Aus"))) },
				{ EItem::Statistics, T(TEXT("Anonyme Statistik")), FString::Printf(TEXT("‹ %s ›"), T(Profile.bSendStatistics ? TEXT("An") : TEXT("Aus"))) },
				{ EItem::Music, T(TEXT("Musik")), FString::Printf(TEXT("‹ %d %% ›"), Profile.VolumeMusic) },
				{ EItem::Effects, T(TEXT("Effekte")), FString::Printf(TEXT("‹ %d %% ›"), Profile.VolumeEffects) },
				{ EItem::Ambience, T(TEXT("Umgebung")), FString::Printf(TEXT("‹ %d %% ›"), Profile.VolumeAmbience) },
			};
			break;
		case 4: // world and graphics
			Rows = {
				DetailRow,
				{ EItem::TimeOfDay, T(TEXT("Tageszeit")), NightOnly(this) ? FString(T(TEXT("Nacht (fest)")))
					: FString::Printf(TEXT("‹ %s ›"), T(WLDayNight::Name(Profile.TimeOfDay))) },
				{ EItem::Weather, T(TEXT("Wetter")), FString::Printf(TEXT("‹ %s ›"), T(WLWeather::Name(Profile.Weather, GetWorld() ? GetWorld()->GetMapName() : FString()))) },
				{ EItem::Season, T(TEXT("Jahreszeit")), FString::Printf(TEXT("‹ %s ›"), T(WLSeason::Name(Profile.Season))) },
				{ EItem::Life, T(TEXT("Lebendigkeit")), FString::Printf(TEXT("‹ %s ›"), T(WLLife::Name(Profile.Liveliness))) },
			};
			break;
		default: // profile; 31.2: the account too, the login was only reachable via Modus → Profil
			Rows = { WeightRow, FtpRow, MaxHrRow, FtpTestRow, AccountRow };
			if (WLSettings::PrivateServices())
			{
				Rows.Add(StravaRow);
			}
			// info row: the running app version from ProjectVersion, not selectable
			Rows.Add({ EItem::Version, T(TEXT("Version")), UWLWorldStore::RunningBase(), false });
		}
		Rows.Add({ EItem::Back, T(TEXT("Zurück")), TEXT("") });
		return Rows;
	}
	// Modus (24.3): the five modes are cards on the page in the draft's order, the collections and the
	// system rows follow below
	TArray<FMenuRow> Rows = {
		{ EItem::Ride, T(TEXT("Freie Fahrt")), T(TEXT("Ohne Vorgabe über die Runde – Pacer-Gruppen fahren immer mit.")) },
		{ EItem::Workout, T(TEXT("Workout")), T(TEXT("Strukturierte Einheit aus der Bibliothek, im ERG-Modus.")) },
		{ EItem::FtpTest, T(TEXT("FTP-Test")), T(TEXT("Rampentest oder 20-Minuten-Test – die FTP wird danach übernommen.")) },
		{ EItem::Race, T(TEXT("Rennen")), T(TEXT("Eine Runde gegen das eingestellte Feld, mit Countdown und Ergebnisliste.")) },
		{ EItem::GroupRide, T(TEXT("Gruppenfahrt")), T(TEXT("Ein Gruppenleiter, der auf Nachzügler wartet.")) },
		{ EItem::Header, T(TEXT("Sammlung")), TEXT(""), false },
		{ EItem::Garage, T(TEXT("Garage")), FString::Printf(TEXT("‹ %s ›"), *WLSettings::Format(TEXT("{0} Watt-Punkte"), { WLSettings::Num(Profile.WattPoints) })) },
		{ EItem::History, T(TEXT("Fahrten")), T(TEXT("Historie und Umfang")) },
		{ EItem::Profile, T(TEXT("Profil")), FString::Printf(TEXT("‹ %.0f kg · %.0f W ›"), Profile.WeightKg, Profile.FtpW) },
		{ EItem::Header, T(TEXT("System")), TEXT(""), false },
		{ EItem::Online, T(TEXT("Online fahren")), OnlineValue() },
		TrainerRow,
		QuitRow,
	};
	// 114.2: a newer release found at start, first row of the system block; Enter opens its download in the
	// browser. Not among the five mode cards: the page draws its first rows as cards
	if (const WLUpdate::FResult& Update = WLUpdate::Result(); Update.bNewer)
	{
		const int32 Online = Rows.IndexOfByPredicate([](const FMenuRow& Row) { return Row.Item == EItem::Online; });
		if (Online != INDEX_NONE)
		{
			Rows.Insert({ EItem::Update, WLSettings::Format(TEXT("Neue Version {0} verfügbar"), { Update.Version }), T(TEXT("Download öffnen")) }, Online);
		}
	}
	// Reached from the devices page, Modus steps back instead of being the root (after a ride it is the root)
	if (!MenuStack.IsEmpty())
	{
		Rows.Add(BackRow);
	}
	return Rows;
}

// 36.2: whether the ride shows the pointer; photo mode and the pause hide the HUD. In menus the menu
// owns the cursor (SetMenuInput), so TickPointer does not touch it there at all
bool AWLHud::PointerVisible(float IdleSeconds, bool bPhoto, bool bPaused, bool bDev)
{
	return !bPhoto && (bDev || (!bPaused && IdleSeconds < PointerIdleSeconds));
}

bool AWLHud::PointerWakes(bool bMoved, bool bPressed)
{
	return bMoved || bPressed;
}

bool AWLHud::RideLayerVisible(bool bShowHUD, int32 HudMode, bool bMenu, bool bPhoto, bool bLoading)
{
	// Loading last: the loading panel covers the layer, so its buttons must not take clicks either
	return bShowHUD && HudMode < 2 && !bMenu && !bPhoto && !bLoading;
}

void AWLHud::SetPointer(APlayerController* PC, bool bShow)
{
	// No own flag: the player controller holds the cursor state, so a menu opening mid-frame cannot
	// leave the two out of step
	if (PC && bShow != PC->ShouldShowMouseCursor())
	{
		PC->SetShowMouseCursor(bShow); // the setter logs the change in LogViewport
		if (bPointerDev)
		{
			UE_LOG(LogTemp, Display, TEXT("WL pointer %s"), bShow ? TEXT("on") : TEXT("off"));
		}
	}
}

void AWLHud::TickPointer(APlayerController* PC)
{
	if (!PC || IsMenuOpen())
	{
		return; // in a menu the menu owns the cursor, see SetMenuInput
	}
	// Movement and a fresh left press keep the pointer awake; the press is why a click on a chip
	// still lands in the same frame it wakes the pointer (40.1)
	// Unpaused time, so a pointer that was awake before the pause does not stay for the rest of it
	const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
	const float Now = GetWorld() ? GetWorld()->GetUnpausedTimeSeconds() : 0.f;
	// 40.1: a left press counts like movement. Otherwise the pointer stayed asleep while the user
	// clicked without moving, the click was dropped as blind and the bar seemed to need a double click.
	// Only the press, not the held button: the click that closed the pause menu must not pop the
	// pointer up again for three seconds, and the right click keeps the 36.2 guard
	const bool bPressed = PC->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	if (PointerWakes(!Cursor.Equals(PointerPos), bPressed))
	{
		PointerPos = Cursor;
		PointerSeenAt = Now;
	}
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	SetPointer(PC, PointerVisible(Now - PointerSeenAt, Bike && Bike->InPhotoMode(),
		GetWorld() && GetWorld()->IsPaused(), bPointerDev));
}

// 36.3: the ride bar. One chip per ride action; the chip knows its action, so the guards and the
// execution stay in the table from 36.1 and the bar only adds the click
AWLHud::ERideAction AWLHud::ChipAction(EChip Chip)
{
	switch (Chip)
	{
	case EChip::Camera:   return ERideAction::Camera;
	case EChip::GearDown: return ERideAction::GearDown;
	case EChip::GearUp:   return ERideAction::GearUp;
	case EChip::Erg:      return ERideAction::ErgToggle;
	case EChip::Photo:    return ERideAction::Photo;
	case EChip::Gestures: return ERideAction::Gesture;
	case EChip::Grip:     return ERideAction::Grip;
	case EChip::Keys:     return ERideAction::Keys;
	case EChip::Pause:
	default:
		return ERideAction::Keys; // never asked: the pause chip opens the menu, see ChipEnabled
	}
}

bool AWLHud::ChipEnabled(EChip Chip, const FRideState& State)
{
	if (Chip == EChip::Pause)
	{
		// the one guard of M above: a typed "m" is a letter, nothing else blocks the pause
		return !State.bTyping;
	}
	return RideActionEnabled(ChipAction(Chip), State);
}

FString AWLHud::ChipLabel(EChip Chip) const
{
	switch (Chip)
	{
	case EChip::Camera:   return T(TEXT("Kamera"));
	case EChip::GearDown: return FString(TEXT("-"));
	case EChip::GearUp:   return FString(TEXT("+"));
	case EChip::Erg:      return FString(bErg ? TEXT("ERG") : TEXT("SIM"));
	case EChip::Photo:    return T(TEXT("Foto"));
	case EChip::Gestures: return T(TEXT("Gesten"));
	case EChip::Grip:     return GripName(); // the position itself, like ERG shows its state
	case EChip::Keys:     return T(TEXT("Tasten"));
	case EChip::Pause:    return T(TEXT("Pause"));
	}
	return FString();
}

FString AWLHud::CameraViewName(int32 View)
{
	static_assert(CameraViewCount == int32(AWLBike::ECameraView::Count), "the dropup names every view of the bike");
	static const TCHAR* Names[CameraViewCount] = { TEXT("hinten"), TEXT("nah"), TEXT("Kopf"), TEXT("Seite"),
		TEXT("vorn"), TEXT("Vogel"), TEXT("Drohne"), TEXT("dynamisch") };
	// 54.1: the last row of the camera dropup is no view but the automatic camera
	if (View >= CameraViewCount)
	{
		return T(TEXT("automatisch"));
	}
	return T(Names[FMath::Clamp(View, 0, CameraViewCount - 1)]);
}

FString AWLHud::GestureName(int32 Index)
{
	static const TCHAR* Names[GestureCount] = { TEXT("Daumen hoch"), TEXT("Winken"), TEXT("Ellbogen"),
		TEXT("Siegerpose"), TEXT("Zeigen"), TEXT("Trinken"), TEXT("Arme ausschütteln") };
	return T(Names[FMath::Clamp(Index, 0, GestureCount - 1)]);
}

bool AWLHud::IsGestureIndex(int32 Index)
{
	return Index >= 0 && Index < GestureCount;
}

// 38.6: the hand position on the bar, named as the research and the concept name it
FString AWLHud::GripName() const
{
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	if (!Bike)
	{
		return T(TEXT("Bremsgriffe"));
	}
	const bool bTimeTrial = Bike->GetGripKind() == WLBikeContacts::EGripPose::AeroEnd;
	if (Bike->GetGripKind() == WLBikeContacts::EGripPose::Flat)
	{
		return T(TEXT("Gerader Griff")); // one hold, the chip only names it
	}
	switch (Bike->GetGripPose())
	{
	case 1:  return T(bTimeTrial ? TEXT("Aero") : TEXT("Oberlenker"));
	case 2:  return T(TEXT("Unterlenker"));
	default: return T(bTimeTrial ? TEXT("Basislenker") : TEXT("Bremsgriffe"));
	}
}

FString AWLHud::ChipValue(EChip Chip) const
{
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	if (Chip != EChip::Camera || !Bike)
	{
		return FString();
	}
	// 54.1: the automatic camera shows the view it just switched to, marked as automatic
	const FString Name = CameraViewName(Bike->GetCameraView());
	return Bike->IsCameraAuto() ? WLSettings::Format(TEXT("{0} · auto"), { Name }) : Name;
}

FString AWLHud::GearText() const
{
	const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	const int32 Gear = Bike ? Bike->GetGear() : 0;
	if (Gear <= 0)
	{
		return FString(TEXT("–")); // gear 0: no bike, nothing to shift
	}
	return WLSettings::Format(TEXT("{0}/{1}"), { WLSettings::Num(Gear), WLSettings::Num(UWLTrainerPower::MaxGear) });
}

FString AWLHud::ChipTip(EChip Chip) const
{
	switch (Chip)
	{
	case EChip::Camera:   return WLSettings::Format(TEXT("Kamera: {0} · Tasten 1–9"), { ChipValue(Chip) });
	case EChip::GearDown:
	case EChip::GearUp:   return WLSettings::Format(TEXT("Gang {0} · Bild auf/ab"), { GearText() });
	case EChip::Erg:      return T(TEXT("ERG/SIM umschalten · E"));
	case EChip::Photo:    return T(TEXT("Fotomodus · P"));
	case EChip::Gestures: return T(TEXT("Geste wählen · R, G, B, V"));
	case EChip::Grip:     return T(TEXT("Griff wechseln · L"));
	case EChip::Keys:     return T(TEXT("Tastenübersicht · H"));
	case EChip::Pause:    return T(TEXT("Pause · M oder Rechtsklick"));
	}
	return FString();
}

void AWLHud::DoChip(EChip Chip)
{
	if (!ChipEnabled(Chip, RideState()))
	{
		return; // greyed out: the key would not work either
	}
	if (Chip == EChip::Pause)
	{
		PointerSeenAt = -100.f; // as with M: the next ride starts without a stray pointer
		Menu = EMenu::Pause;
		MenuIndex = 0;
		return;
	}
	if (Chip == EChip::Camera || Chip == EChip::Gestures)
	{
		const int32 Pop = Chip == EChip::Camera ? 0 : 1;
		OpenPop = OpenPop == Pop ? -1 : Pop; // a second click closes the dropup again
		PopStart = GetWorld() ? GetWorld()->GetUnpausedTimeSeconds() : 0.f;
		return;
	}
	DoRideAction(ChipAction(Chip));
}

void AWLHud::TickRideBar(APlayerController* PC)
{
	const float Now = GetWorld() ? GetWorld()->GetUnpausedTimeSeconds() : 0.f;
	if (OpenPop >= 0 && Now - PopStart > PopupSeconds)
	{
		OpenPop = -1; // closes by itself, so a dropup never sits in a screenshot for long
	}
	const bool bDown = PC && PC->IsInputKeyDown(EKeys::LeftMouseButton);
	if (!bDown)
	{
		HoldChip = INDEX_NONE; // released: no repeat, and the next press starts fresh
	}
	if (PC && PC->ShouldShowMouseCursor())
	{
		// A fresh click woke the pointer just before this frame (40.1), so none is lost; a hold that is
		// already running keeps repeating even after the pointer hid again (three idle seconds)
		const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
		auto Hit = [&Cursor](const TArray<FBox2D>& Rects)
		{
			for (int32 i = 0; i < Rects.Num(); ++i)
			{
				if (Rects[i].bIsValid != 0 && Rects[i].IsInside(Cursor))
				{
					return i;
				}
			}
			return -1;
		};
		if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			const int32 PopHit = OpenPop >= 0 ? Hit(PopRects) : INDEX_NONE;
			const int32 ChipHit = Hit(ChipRects);
			if (PopHit != INDEX_NONE)
			{
				const bool bCamera = OpenPop == 0;
				DoRideAction(bCamera ? ERideAction::Camera : ERideAction::Gesture, PopHit);
				OpenPop = -1;
			}
			else if (ChipHit != INDEX_NONE)
			{
				DoChip(static_cast<EChip>(ChipHit));
				HoldChip = ChipHit;
				HoldNext = Now + HoldDelay;
			}
			else if (PowerUpRect.bIsValid && PowerUpRect.IsInside(Cursor))
			{
				OpenPop = -1;
				DoRideAction(ERideAction::PowerUp); // 36.5: the power-up row, while one waits in the bag
			}
			else
			{
				OpenPop = -1; // a click beside the dropup closes it
			}
		}
	}
	// Hold the chip: one step after HoldDelay, then every HoldEvery, so "ten down" is not ten clicks.
	// The camera cycles its views while held; the click opened the dropup, the first repeat closes it
	if (HoldChip != INDEX_NONE && Now >= HoldNext)
	{
		const EChip Chip = static_cast<EChip>(HoldChip);
		if (Chip == EChip::GearUp || Chip == EChip::GearDown)
		{
			DoRideAction(ChipAction(Chip));
			HoldNext = Now + HoldEvery;
		}
		else if (Chip == EChip::Camera)
		{
			OpenPop = -1;
			DoRideAction(ERideAction::CameraNext);
			HoldNext = Now + HoldEvery;
		}
	}
}

// 36.4: the workout panel's buttons ask the same table as the keys, so they are greyed and executed alike
AWLHud::ERideAction AWLHud::WorkoutAction(EWorkoutButton Button)
{
	switch (Button)
	{
	case EWorkoutButton::Down: return ERideAction::WorkoutDown;
	case EWorkoutButton::Up:   return ERideAction::WorkoutUp;
	case EWorkoutButton::Skip: return ERideAction::SkipSegment;
	}
	return ERideAction::WorkoutUp;
}

bool AWLHud::WorkoutButtonEnabled(EWorkoutButton Button, const FRideState& State)
{
	return RideActionEnabled(WorkoutAction(Button), State);
}

void AWLHud::DoWorkoutButton(EWorkoutButton Button)
{
	if (WorkoutButtonEnabled(Button, RideState()))
	{
		DoRideAction(WorkoutAction(Button));
	}
}

void AWLHud::TickWorkoutButtons(APlayerController* PC)
{
	// The pointer rules are the bar's: the 40.1 wake in TickPointer ran first, so a fresh click still
	// lands; a running hold keeps repeating on its own
	const float Now = GetWorld() ? GetWorld()->GetUnpausedTimeSeconds() : 0.f;
	const bool bDown = PC && PC->IsInputKeyDown(EKeys::LeftMouseButton);
	// Released, or the panel went away (workout over, ride layer hidden): no repeat, the next press starts fresh
	if (!bDown || !WorkoutRects.IsValidIndex(HoldWorkout))
	{
		HoldWorkout = INDEX_NONE;
	}
	if (PC && PC->ShouldShowMouseCursor() && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
		const int32 Hit = WorkoutRects.IndexOfByPredicate([&Cursor](const FBox2D& Rect)
		{
			return Rect.bIsValid != 0 && Rect.IsInside(Cursor);
		});
		HoldWorkout = INDEX_NONE;
		if (WorkoutRects.IsValidIndex(Hit))
		{
			const EWorkoutButton Button = static_cast<EWorkoutButton>(Hit);
			DoWorkoutButton(Button);
			if (WorkoutButtonEnabled(Button, RideState()) && Button != EWorkoutButton::Skip)
			{
				HoldWorkout = Hit; // the percent steps repeat while held, the skip jumps once
				WorkoutHoldNext = Now + HoldDelay;
			}
		}
	}
	if (HoldWorkout != INDEX_NONE && Now >= WorkoutHoldNext)
	{
		DoWorkoutButton(static_cast<EWorkoutButton>(HoldWorkout));
		WorkoutHoldNext = Now + HoldEvery;
	}
}

void AWLHud::SetMenuInput(bool bMenu)
{
	APlayerController* PC = PlayerOwner;
	if (!PC)
	{
		return;
	}
	bMenuInput = bMenu;
	PC->bShowMouseCursor = bMenu;
	if (bMenu)
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
	else
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->CurrentMouseCursor = EMouseCursor::Default; // 106.1: the menu's hand must not stay on the ride's pointer
		HoverPage = -1; // reopening the same page waits for its layout again
	}
}

void AWLHud::CloseMenu(APlayerController* PC)
{
	ClosePairing(); // leaving the devices page must end its scan, however the menu is closed
	if (Menu == EMenu::Workouts)
	{
		WorkoutQuery.Reset(); // the next visit starts with the whole library
	}
	Menu = EMenu::None;
	MenuStack.Reset(); // the next menu starts at its root, not on the path of the last one
	MenuKey.Reset(); // 69.5: a download row of the last visit must not mark a row of the next one
	PickMode = EWizardMode::Free; // a mode picked but never started must not leak into the next ride
	PickWorkout.Reset();
	// 106.18: a detail level chosen while stepping through the pause menu is applied to the road's decor
	// once here, not on every step
	WLDetail::FlushDeferred(GetWorld());
	ApplyFpsLimit(); // ApplySettings resets t.MaxFPS to the engine's (empty) FrameRateLimit
	PC->SetPause(false);
	SetMenuMotionBlur(true);
}

void AWLHud::OpenSub(EMenu Next)
{
	MenuStack.Add(Menu);
	Menu = Next;
	MenuIndex = 0;
	MenuKey.Reset(); // 69.5: the page starts on row 0, not on a download row of the last visit
	// 69.7: the world page shows the store's index: asked on the first visit, again after a failed try
	if (Next == EMenu::Worlds)
	{
		if (UWLWorldStore* Store = WorldStore(this))
		{
			Store->FetchIndex();
		}
	}
}

void AWLHud::BackMenu()
{
	MenuKey.Reset(); // 69.5: the page we return to starts on its own row 0
	if (Menu == EMenu::Workouts)
	{
		WorkoutQuery.Reset(); // the next visit starts with the whole library
	}
	// The routes page can be the root after a world load: back then means the world picker, as in the draft
	if (Menu == EMenu::Routes && MenuStack.IsEmpty())
	{
		Menu = EMenu::Worlds;
		MenuIndex = 0;
		if (UWLWorldStore* Store = WorldStore(this))
		{
			Store->FetchIndex(); // as in OpenSub
		}
		if (const AWLBike* Pawn = Cast<AWLBike>(GetOwningPawn()); Pawn && Pawn->GetRoad())
		{
			SelectRow(EItem::World, CurrentWorld(this));
		}
		return;
	}
	Menu = MenuStack.Num() ? MenuStack.Pop() : BackTarget(Menu);
	MenuIndex = 0;
}

// The account on the profile page; -wlnoaccount keeps the real e-mail out of the demo video
FString AWLHud::AccountText() const
{
	const FString& Email = UWLProfile::Get().AccountEmail;
	return bHideAccount || Email.IsEmpty() ? FString(T(TEXT("nicht angemeldet"))) : Email;
}

static const TCHAR* MenuName(AWLHud::EMenu Page)
{
	switch (Page)
	{
	case AWLHud::EMenu::Main: return TEXT("Modus");
	case AWLHud::EMenu::Pause: return TEXT("Pause");
	case AWLHud::EMenu::Summary: return TEXT("Zusammenfassung");
	case AWLHud::EMenu::Settings: return TEXT("Einstellungen");
	case AWLHud::EMenu::Hud: return TEXT("HUD");
	case AWLHud::EMenu::Pairing: return TEXT("Geräte");
	case AWLHud::EMenu::Devices: return TEXT("Gerät wählen");
	case AWLHud::EMenu::History: return TEXT("Fahrten");
	case AWLHud::EMenu::Worlds: return TEXT("Welt");
	case AWLHud::EMenu::Routes: return TEXT("Strecken"); // plural: "Strecke" is the distance row of the summary
	case AWLHud::EMenu::Workouts: return TEXT("Workout");
	case AWLHud::EMenu::Profile: return TEXT("Profil");
	case AWLHud::EMenu::Account: return TEXT("Konto");
	case AWLHud::EMenu::Strava: return TEXT("Strava");
	case AWLHud::EMenu::Race: return TEXT("Rennen");
	case AWLHud::EMenu::Group: return TEXT("Gruppenfahrt");
	case AWLHud::EMenu::FtpTest: return TEXT("FTP-Test");
	default: return TEXT("");
	}
}

const TCHAR* AWLHud::SettingsTabName(int32 Tab)
{
	static const TCHAR* const Names[SettingsTabCount] = { TEXT("Profil"), TEXT("Garage"), TEXT("Trainer"), TEXT("Anzeige"), TEXT("Welt & Grafik") };
	return Names[FMath::Clamp(Tab, 0, SettingsTabCount - 1)];
}

void AWLHud::OpenSettings(int32 Tab)
{
	OpenSub(EMenu::Settings);
	SettingsTab = FMath::Clamp(Tab, 0, SettingsTabCount - 1);
}

// 56.1: one page of the start flow for the demo video, opened with the steps of the flow underneath, so
// "back" leaves it the way the player came
bool AWLHud::DevMenuStep(const FString& Page)
{
	if (const FString Step = Page.TrimStartAndEnd(); Step.StartsWith(TEXT("gear:")))
	{
		return DevGearStep(Step.Mid(5));
	}
	int32 Tab = 0;
	int32 Row = INDEX_NONE;
	const EMenu Wanted = MenuStepPage(Page, Tab, &Row);
	if (Wanted == EMenu::None)
	{
		return false;
	}
	ClosePairing(); // a scan started for the devices page ends before the next page opens
	// Walk the path a player takes, so the stack and "Back" are the same as after real clicks
	const TArray<EMenu> Path = MenuStepPath(Wanted);
	MenuStack.Reset();
	Menu = Path[0];
	MenuIndex = 0;
	for (int32 i = 1; i < Path.Num(); ++i)
	{
		OpenSub(Path[i]);
		if (Path[i] == EMenu::Worlds)
		{
			SelectRow(EItem::World, CurrentWorld(this)); // the world that is open stays the marked card
		}
	}
	if (Wanted == EMenu::Settings)
	{
		SettingsTab = Tab;
	}
	if (Row != INDEX_NONE)
	{
		MenuIndex = FMath::Clamp(Row, 0, FMath::Max(MenuRows().Num() - 1, 0));
	}
	bDevModeCardsOnly = Wanted == EMenu::Main && Row != INDEX_NONE;
	if (Wanted == EMenu::Routes && Row == INDEX_NONE)
	{
		if (const AWLBike* StepBike = Cast<AWLBike>(GetOwningPawn()); StepBike && StepBike->GetRoad())
		{
			SelectRow(EItem::Route, StepBike->GetRoad()->GetActiveRoute()); // the route that is ridden stays the marked row
		}
	}
	return true;
}

// 56.2: the garage tab with the frame or jersey marked and ridden; the profile is not saved, so the demo
// leaves the player's gear as it was
bool AWLHud::DevGearStep(const FString& Id)
{
	const int32 Index = WLGear::Catalog().IndexOfByPredicate([&Id](const FWLGearItem& Item) { return Id == Item.Id; });
	if (Index == INDEX_NONE || (WLGear::Catalog()[Index].Slot != EWLGearSlot::Frame && WLGear::Catalog()[Index].Slot != EWLGearSlot::Jersey))
	{
		return false; // only what the rider shows: a frame or a jersey
	}
	if (Menu != EMenu::Settings || SettingsTab != 1)
	{
		DevMenuStep(TEXT("settings1"));
	}
	const FWLGearItem& Item = WLGear::Catalog()[Index];
	UWLProfile& Profile = UWLProfile::Get();
	(Item.Slot == EWLGearSlot::Frame ? Profile.EquippedBike : Profile.EquippedKit) = Item.Id;
	SelectRow(EItem::Gear, Index);
	if (AWLBike* GearBike = Cast<AWLBike>(GetOwningPawn()))
	{
		if (Item.Slot == EWLGearSlot::Frame)
		{
			GearBike->ReloadBikeMeshes();
		}
		GearBike->RefreshRider();
	}
	return true;
}

void AWLHud::RefreshStravaLogin()
{
	bStravaLoggedIn = WLSettings::PrivateServices() && WLStrava::IsLoggedIn(); // off: no keychain access at all
	StravaAthlete = bStravaLoggedIn ? WLStrava::AthleteName() : FString();
}

AWLHud::EMenu AWLHud::MenuStepPage(const FString& Page, int32& Tab, int32* Row)
{
	// 56.2: "mode:2" opens the page and marks its third row (the clip walks through the modes this way)
	FString Wanted = Page.TrimStartAndEnd().ToLower();
	Tab = 0;
	if (Row)
	{
		*Row = INDEX_NONE;
	}
	FString Name, RowText;
	if (Wanted.Split(TEXT(":"), &Name, &RowText))
	{
		if (!Row || !RowText.IsNumeric() || RowText.Contains(TEXT("-")) || RowText.Contains(TEXT(".")))
		{
			return EMenu::None; // a row needs a caller that takes it, and a whole number
		}
		*Row = FCString::Atoi(*RowText);
		Wanted = Name;
	}
	if (Wanted == TEXT("devices"))
	{
		return EMenu::Pairing; // step 1 of the flow: the device overview, not the per-channel list
	}
	if (Wanted == TEXT("mode"))
	{
		return EMenu::Main;
	}
	if (Wanted == TEXT("worlds"))
	{
		return EMenu::Worlds;
	}
	if (Wanted == TEXT("routes"))
	{
		return EMenu::Routes;
	}
	// The settings, one tab per step: settings0 … settings4 in the order of the tabs
	for (int32 Index = 0; Index < SettingsTabCount; ++Index)
	{
		if (Wanted == FString::Printf(TEXT("settings%d"), Index))
		{
			Tab = Index;
			return EMenu::Settings;
		}
	}
	return EMenu::None;
}

FString AWLHud::ModeExplanation(EItem Item)
{
	switch (Item)
	{
	case EItem::Ride:
		return T(TEXT("Fahr, wie du willst: keine Vorgabe, keine Uhr. Die Pacer-Gruppen mit 2, 3 und 4 W/kg sind immer unterwegs – häng dich rein oder fahr allein durch die Welt."));
	case EItem::Workout:
		return T(TEXT("Über hundert strukturierte Einheiten von Erholung bis VO2max. Der Trainer hält im ERG-Modus die Zielwatt, das HUD zeigt Abschnitt, Ziel und Restzeit."));
	case EItem::FtpTest:
		return T(TEXT("Rampentest oder 20-Minuten-Test: am Ende steht deine neue FTP, und alle Workouts rechnen ab dann mit ihr."));
	case EItem::Race:
		return T(TEXT("Countdown, Start, eine Runde gegen das eingestellte Feld. Windschatten zählt, am Ziel gibt es die Ergebnisliste."));
	case EItem::GroupRide:
		return T(TEXT("Gemeinsam fahren: der Gruppenleiter hält das Tempo und wartet auf Nachzügler, damit niemand allein bleibt."));
	default:
		return FString();
	}
}

TArray<AWLHud::EMenu> AWLHud::MenuStepPath(EMenu Page)
{
	// The start flow: devices, then mode; worlds, routes and the settings open from the mode page
	TArray<EMenu> Path{ EMenu::Pairing };
	if (Page == EMenu::Pairing)
	{
		return Path;
	}
	Path.Add(EMenu::Main);
	if (Page == EMenu::Routes)
	{
		Path.Add(EMenu::Worlds);
	}
	if (Page != EMenu::Main)
	{
		Path.Add(Page);
	}
	return Path;
}

// 11.2: the row says whether the relay is on and what it sees; Enter toggles it
FString AWLHud::OnlineValue() const
{
	const UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr;
	if (Net && !Net->IsConnected() && Net->AccountToken().IsEmpty())
	{
		return FString(T(TEXT("nicht angemeldet")));
	}
	if (!Net || !Net->IsConnected())
	{
		return UWLProfile::Get().bOnline || (Net && !Net->GetError().IsEmpty())
			? FString(T(TEXT("keine Verbindung"))) : FString(T(TEXT("aus")));
	}
	if (Net->WaitsForWorld())
	{
		return FString(T(TEXT("an · startet mit der Fahrt"))); // 31.3
	}
	if (!Net->HasSession())
	{
		// 98.6: no seat key (relay too old, no TLS) says why; otherwise UDP opens even without a relay there
		return Net->GetSeatInfo().IsEmpty() ? FString(T(TEXT("keine Antwort vom Server"))) : Net->GetSeatInfo();
	}
	return WLSettings::Format(TEXT("an · {0} in Sicht · {1} ms"), { WLSettings::Num(Net->GetRidersInSight()),
		WLSettings::Num(FMath::RoundToInt(Net->GetPingMs())) });
}

FString AWLHud::MenuPath() const
{
	// Pages opened directly (-wlsettings) or after a level change (the stack does not survive it) get their
	// parent from here. Pause and the summary come from a ride, not from the start page, so they stand alone.
	TArray<EMenu> Pages = MenuStack;
	const bool bFromRide = Menu == EMenu::Pause || Menu == EMenu::Summary;
	if (Pages.IsEmpty() && !bFromRide)
	{
		Pages.Add(Menu == EMenu::Pairing || Menu == EMenu::Devices ? EMenu::Pairing
			: Menu == EMenu::Routes ? EMenu::Worlds : BackTarget(Menu));
	}
	if (Pages.IsEmpty() || Pages.Last() != Menu)
	{
		Pages.Add(Menu);
	}
	FString Path;
	for (const EMenu Page : Pages)
	{
		if (!Path.IsEmpty())
		{
			Path += TEXT(" › ");
		}
		Path += WLSettings::T(MenuName(Page));
	}
	// A single page is already the title above the rows; the path only says where a subpage sits
	return Pages.Num() > 1 ? Path : FString();
}

bool AWLHud::GarageOnRider() const
{
	if (!InGarage())
	{
		return false;
	}
	// ponytail: builds the garage rows every frame while it is open; cache the item if the menu ever shows up in a profile
	const TArray<FMenuRow> Rows = MenuRows();
	return Rows.IsValidIndex(MenuIndex) && Rows[MenuIndex].Item >= EItem::Figure && Rows[MenuIndex].Item <= EItem::GlassesOn;
}

void AWLHud::SelectRow(EItem Item, int32 Gear)
{
	// Header rows shift the row numbers; therefore search by item instead of computing
	const TArray<FMenuRow> Rows = MenuRows();
	MenuIndex = 0;
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		if (Rows[i].Item == Item && Rows[i].Gear == Gear)
		{
			MenuIndex = i;
			return;
		}
	}
}

void AWLHud::ClosePairing()
{
	if (const AWLBike* Bike = Cast<AWLBike>(GetOwningPawn()))
	{
		if (UWLBlePower* Ble = Bike->FindComponentByClass<UWLBlePower>())
		{
			Ble->StopPairing();
		}
	}
}

int64 AWLHud::ContentDoneBytes() const
{
	const UWLContentStore* Store = ContentStore(this);
	if (!Store || ContentTotalBytes <= 0)
	{
		return 0;
	}
	const int64 Done = ContentTotalBytes - Store->GetMissingBytes() + Store->GetRunningBytes();
	return FMath::Clamp(Done, int64(0), ContentTotalBytes);
}

void AWLHud::TickContentGate()
{
	UWLContentStore* Store = ContentStore(this);
	if (!Store)
	{
		bContentGate = false;
		return;
	}
	APlayerController* PC = PlayerOwner;
	const bool bRetry = PC && (PC->WasInputKeyJustPressed(EKeys::Enter) || PC->WasInputKeyJustPressed(EKeys::SpaceBar)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom));
	if (Store->IsIndexPending())
	{
		bContentFailed = false;
		return;
	}
	if (!Store->HasIndex())
	{
		bContentFailed = true;
		if (PC && (PC->WasInputKeyJustPressed(EKeys::Escape) || PC->WasInputKeyJustPressed(EKeys::M)))
		{
			FPlatformMisc::RequestExit(false);
			return;
		}
		if (bRetry)
		{
			bContentFailed = false;
			Store->FetchIndex();
		}
		return;
	}
	if (ContentTotalBytes < 0)
	{
		ContentTotalBytes = Store->GetMissingBytes();
		UE_LOG(LogTemp, Display, TEXT("WL content: gate, %lld MB to load"), ContentTotalBytes >> 20);
	}
	bContentFailed = false;
	// Every offered pack once, in index order; one download runs at a time, a failed one waits for Enter while
	// the remaining packs are still loaded
	TArray<FString> Ids;
	for (const WLContentStore::FPack& Offer : Store->GetOffers())
	{
		// 130.6: optional world packs that are not installed wait for the world page; installed ones update here
		if (!WLContentStore::AutoDownload(Offer, Store->GetInstalled()))
		{
			continue;
		}
		Ids.AddUnique(Offer.Id);
	}
	FString Next;
	FString Failed;
	FString FailedOptional;
	for (const FString& Id : Ids)
	{
		const WLContentStore::EState State = Store->GetState(Id);
		if (State == WLContentStore::EState::Downloading)
		{
			return;
		}
		// A failed update of a mounted pack still shows Update: HasFailed names it as failed, not as work to start
		if (State == WLContentStore::EState::Failed || Store->HasFailed(Id))
		{
			// 130.6: a failed optional world pack (update, mount) does not hold the base game: it stays for the
			// next start or the world page, the gate closes with the rest
			const WLContentStore::FPack* Offer = WLContentStore::PickOffer(Store->GetOffers(), Id);
			if (Offer && Offer->bOptional)
			{
				FailedOptional = Id;
			}
			else if (Failed.IsEmpty())
			{
				Failed = Id;
			}
		}
		else if ((State == WLContentStore::EState::Download || State == WLContentStore::EState::Update) && Next.IsEmpty())
		{
			Next = Id;
		}
	}
	if (!Next.IsEmpty())
	{
		Store->Download(Next);
		return;
	}
	if (!Failed.IsEmpty())
	{
		bContentFailed = true;
		if (PC && (PC->WasInputKeyJustPressed(EKeys::Escape) || PC->WasInputKeyJustPressed(EKeys::M)))
		{
			FPlatformMisc::RequestExit(false);
			return;
		}
		if (bRetry)
		{
			bContentFailed = false;
			if (Store->IsIndexFromCache())
			{
				// A cached index may be stale (app or pack update): ask for the real one, sizes start over
				ContentTotalBytes = -1;
				Store->FetchIndex();
			}
			else
			{
				Store->Download(Failed); // a failed download starts again, a failed mount retries the mount
			}
		}
		return;
	}
	// Every pack the gate loads is installed and mounted (or the index lists none): the menu opens
	if (!FailedOptional.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("WL content: optional %s failed, the next start or the world page tries again"), *FailedOptional);
	}
	bContentGate = false;
	UE_LOG(LogTemp, Display, TEXT("WL content: gate done, %lld MB loaded, %d packs"), ContentTotalBytes >> 20, Ids.Num());
}

void AWLHud::TickMenu(APlayerController* PC)
{
	if (!PC->IsPaused() && !bDevSummary && GetWorld()->GetTimeSeconds() > 0.5f)
	{
		PC->SetPause(true); // the world is frozen while the menu is open; only after 0.5 s so the camera settles behind the rider
		SetMenuMotionBlur(false); // otherwise the motion blur of the last frame remains
	}
	// Back: M, Esc, gamepad B, right mouse button or the mouse's back button
	const bool bBack = PC->WasInputKeyJustPressed(EKeys::M) || MenuKeyDown(PC, EKeys::Escape)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right) || PC->WasInputKeyJustPressed(EKeys::RightMouseButton)
		|| PC->WasInputKeyJustPressed(EKeys::ThumbMouseButton); // 106.1: the mouse's back button
	if (Menu == EMenu::Pause && bBack)
	{
		CloseMenu(PC);
		return;
	}
	// Workout search (18.4): typed letters and digits filter the library; Backspace deletes, Esc/M clear the query first
	if (Menu == EMenu::Workouts)
	{
		bool bTyped = false;
		for (const TPair<FKey, TCHAR>& Key : WLSettings::TypedKeys())
		{
			// A leading space would only show an empty search line
			if (PC->WasInputKeyJustPressed(Key.Key) && (Key.Value != TEXT(' ') || !WorkoutQuery.IsEmpty()))
			{
				WorkoutQuery.AppendChar(Key.Value);
				bTyped = true;
			}
		}
		if (PC->WasInputKeyJustPressed(EKeys::BackSpace) && !WorkoutQuery.IsEmpty())
		{
			WorkoutQuery.LeftChopInline(1);
			bTyped = true;
		}
		if (bTyped)
		{
			MenuIndex = 0;
			return; // the key was text: no back, no O (settings), no Enter for M, H or a letter
		}
		if (bBack && !WorkoutQuery.IsEmpty())
		{
			WorkoutQuery.Reset();
			MenuIndex = 0;
			return;
		}
	}
	// Subpages go back one level, "Back" does the same; the stack keeps the whole way (main menu → subpage →
	// devices), so every page returns to where it came from. The devices page is the root of the start flow and
	// so is Modus when the flow was entered after a ride, so those have nothing to go back to.
	const bool bRootDevices = Menu == EMenu::Pairing && MenuStack.IsEmpty();
	const bool bRootMode = Menu == EMenu::Main && MenuStack.IsEmpty();
	if (Menu != EMenu::Pause && Menu != EMenu::Summary && !bRootDevices && !bRootMode && bBack)
	{
		if (Menu == EMenu::Pairing)
		{
			ClosePairing();
		}
		BackMenu();
		return;
	}
	// Settings tabs (18.3): click, Tab/shift+Tab and the shoulder buttons switch the five tabs; the gear in the
	// header opens the settings from every other page and closes them again here
	const bool bGear = PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && GearRect.bIsValid
		&& GearRect.IsInside(FSlateApplication::Get().GetCursorPos());
	if (Menu == EMenu::Settings)
	{
		int32 TabStep = 0;
		if (PC->WasInputKeyJustPressed(EKeys::Tab) || PC->WasInputKeyJustPressed(EKeys::Gamepad_RightShoulder)
			|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder))
		{
			const bool bBackwards = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift)
				|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder);
			TabStep = bBackwards ? -1 : 1;
		}
		if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
			for (int32 i = 0; i < TabRects.Num(); ++i)
			{
				if (TabRects[i].bIsValid && TabRects[i].IsInside(Cursor))
				{
					TabStep = i - SettingsTab;
				}
			}
		}
		if (TabStep)
		{
			SettingsTab = (SettingsTab + TabStep + SettingsTabCount) % SettingsTabCount;
			MenuIndex = 0;
		}
		if (bGear || PC->WasInputKeyJustPressed(EKeys::O))
		{
			BackMenu(); // the gear is a toggle: here it means "done"
		}
	}
	else if (bGear || PC->WasInputKeyJustPressed(EKeys::O))
	{
		OpenSettings(0);
	}
	if (Menu == EMenu::Summary && SummaryRows.IsEmpty())
	{
		BuildSummary(); // -wlsummary opens the summary without a ride
		MenuIndex = SummaryRows.Num() - 1;
	}
	// 106.2: a click on the ‹ or › pill at the end of a strip (worlds, workout categories) steps it: -1, +1 or 0
	const FVector2D StripCursor = FSlateApplication::Get().GetCursorPos();
	const int32 StripClick = !PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) || StripArrowRects.Num() != 2 ? 0
		: StripArrowRects[0].bIsValid && StripArrowRects[0].IsInside(StripCursor) ? -1
		: StripArrowRects[1].bIsValid && StripArrowRects[1].IsInside(StripCursor) ? 1 : 0;
	// 106.2: the wheel over the category tiles steps the category instead of working on the rows below
	bool bStripWheel = false;
	// Workout tiles (24.9): left/right steps the category and a click on a tile picks it. Both run before the rows
	// are built — the rows list the selected category, so the first session is the new selection
	if (Menu == EMenu::Workouts && WorkoutQuery.IsEmpty() && !WorkoutGroups.IsEmpty())
	{
		bStripWheel = WorkoutStripRect.bIsValid && WorkoutStripRect.IsInside(StripCursor);
		const int32 StripWheel = bStripWheel
			? PC->WasInputKeyJustPressed(EKeys::MouseScrollDown) - PC->WasInputKeyJustPressed(EKeys::MouseScrollUp) : 0;
		int32 TileStep = (MenuKeyDown(PC, EKeys::Right) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right)
			|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Right))
			- (MenuKeyDown(PC, EKeys::Left) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left)
				|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Left))
			+ StripClick + StripWheel;
		if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && !StripClick) // a button click is not a tile click
		{
			const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
			for (int32 i = 0; i < WorkoutTileRects.Num(); ++i)
			{
				if (WorkoutTileRects[i].bIsValid && WorkoutTileRects[i].IsInside(Cursor))
				{
					TileStep = WorkoutTileFirst + i - WorkoutCategory;
				}
			}
		}
		if (TileStep)
		{
			WorkoutCategory = (WorkoutCategory + TileStep + WorkoutGroups.Num()) % WorkoutGroups.Num();
			MenuIndex = 0;
		}
	}
	const TArray<FMenuRow> Rows = MenuRows();
	// 69.5: keep the selection on the same download row while the list changes under it (a download finishes,
	// the index arrives)
	if (Menu == EMenu::Worlds && !MenuKey.IsEmpty())
	{
		int32 Found = Rows.IndexOfByPredicate([this](const FMenuRow& Row)
		{
			return Row.Item == EItem::Back ? MenuKey == WorldBackKey : Row.Item == EItem::WorldDownload && Row.Key == MenuKey;
		});
		if (Found == INDEX_NONE)
		{
			// The offer became the world on the stage (an update): stay on it
			Found = Rows.IndexOfByPredicate([this](const FMenuRow& Row)
			{
				return Row.Item == EItem::World && WLWorldList().IsValidIndex(Row.Gear) && WLWorldList()[Row.Gear].Map == MenuKey;
			});
		}
		if (Found != INDEX_NONE)
		{
			MenuIndex = Found;
		}
		MenuKey.Reset();
	}
	// 90.1: worlds page - left/right, the wheel and a click on a thumbnail step through the worlds, around
	// the end; only the stage loads
	if (Menu == EMenu::Worlds)
	{
		MenuIndex = StepWorld(Rows, MenuIndex, (MenuKeyDown(PC, EKeys::Right) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right)
			|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Right) || PC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
			- (MenuKeyDown(PC, EKeys::Left) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left)
			|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Left) || PC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
			+ StripClick, WorldPick);
		if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && !StripClick) // a pill lies over the end thumbnails
		{
			const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
			for (int32 i = 0; i < WorldThumbRects.Num(); ++i)
			{
				const int32 Index = WorldThumbFirst + i;
				if (WorldThumbRects[i].bIsValid && WorldThumbRects[i].IsInside(Cursor)
					&& Rows.IsValidIndex(Index) && Rows[Index].Item == EItem::World)
				{
					MenuIndex = Index;
				}
			}
		}
	}
	// Up/down selects the row (greyed-out ones are skipped), left/right changes, Enter activates
	// The workout picker shows fewer rows while its category strip is above the list (24.9);
	// the device rows are two lines tall, so that page shows fewer of them (59.1)
	const bool bWorkoutTiles = Menu == EMenu::Workouts && WorkoutQuery.IsEmpty() && !WorkoutGroups.IsEmpty();
	const int32 PageSize = InGarage() ? GarageRows : bWorkoutTiles ? WorkoutListRows
		: Menu == EMenu::Devices ? DeviceRows : MaxMenuRows;
	// The worlds page steps its worlds with the wheel (above); everywhere else the wheel works on the rows
	const int32 Wheel = Menu == EMenu::Worlds || bStripWheel ? 0
		: PC->WasInputKeyJustPressed(EKeys::MouseScrollUp) - PC->WasInputKeyJustPressed(EKeys::MouseScrollDown);
	// A page that shows only a window of its rows scrolls with the wheel and the page keys
	const bool bScroll = Rows.Num() > PageSize;
	// The route cards have their own window in the widget: there the wheel always steps the selection like up/down
	const bool bRouteCards = Menu == EMenu::Routes;
	const int32 Step = (MenuKeyDown(PC, EKeys::Down) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Down)) - (MenuKeyDown(PC, EKeys::Up)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Up) || PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Up))
		- (bRouteCards ? Wheel : 0);
	const int32 Page = (PC->WasInputKeyJustPressed(EKeys::PageDown) ? 1 : 0) - (PC->WasInputKeyJustPressed(EKeys::PageUp) ? 1 : 0);
	// 106.1: the enabled row under the pointer (the widget fills the areas) is the target of hover, clicks and the wheel
	const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
	const bool bMoved = !Cursor.Equals(PointerPos);
	PointerPos = Cursor;
	int32 Under = INDEX_NONE;
	for (int32 i = 0; i < RowRects.Num() && i < Rows.Num(); ++i)
	{
		if (RowRects[i].bIsValid && RowRects[i].IsInside(Cursor) && Rows[i].bEnabled)
		{
			Under = i;
		}
	}
	auto Hit = [&Cursor](const TArray<FBox2D>& Rects)
	{
		return Rects.ContainsByPredicate([&Cursor](const FBox2D& Rect) { return Rect.bIsValid && Rect.IsInside(Cursor); });
	};
	PC->CurrentMouseCursor = Under != INDEX_NONE || Hit(TabRects) || (GearRect.bIsValid && GearRect.IsInside(Cursor))
		|| (bWorkoutTiles && (Hit(WorkoutTileRects) || Hit(StripArrowRects)))
		|| (Menu == EMenu::Worlds && (Hit(WorldThumbRects) || Hit(StripArrowRects)))
		? EMouseCursor::Hand : EMouseCursor::Default;
	// A click on the ‹ › value of a step row steps it to that side; anywhere else a click selects and activates
	const bool bClick = PC->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	const bool bOnStep = Under != INDEX_NONE && StepRects.IsValidIndex(Under) && StepRects[Under].bIsValid
		&& StepRects[Under].IsInside(Cursor);
	const int32 ClickDir = bClick && bOnStep ? (Cursor.X < StepRects[Under].GetCenter().X ? -1 : 1) : 0;
	const int32 Clicked = bClick && !bOnStep ? Under : INDEX_NONE;
	// A new page (or a menu just opened) still has the old page's areas for a frame or two, until the widget has laid
	// out its rows: hover waits that long, otherwise a resting pointer would pick a row of the old layout
	const int32 PageKey = int32(Menu) << 8 | SettingsTab;
	if (PageKey != HoverPage)
	{
		HoverPage = PageKey;
		HoverPageFrame = GFrameCounter;
		MenuFirst = FMath::Max(0, MenuIndex - PageSize / 2); // a page opened mid-list shows the rows around it
	}
	// A moved pointer, or a list that scrolled under it, selects the row it is on, so the help follows the mouse;
	// on a short page the wheel steps the value of that row. Hover leaves the account and Strava fields alone: the
	// box above the rows edits the selected field, and the way to it crosses the other fields
	const bool bField = Under != INDEX_NONE && (Rows[Under].Item == EItem::AccountEmail || Rows[Under].Item == EItem::AccountPassword
		|| Rows[Under].Item == EItem::StravaClientId || Rows[Under].Item == EItem::StravaSecret);
	const bool bTypingAccount = Widget && Widget->IsTypingAccount();
	const bool bHover = !bTypingAccount && !bField && GFrameCounter > HoverPageFrame + 2
		&& (bMoved || bHoverPending || (Wheel && !bScroll && !bRouteCards));
	const int32 Pointed = bClick || bHover ? Under : INDEX_NONE;
	bHoverPending = false;
	MenuIndex = NavigateMenu(Rows, MenuIndex, Pointed, bScroll ? Page : 0, PageSize, Step);
	// A long list scrolls under the pointer; the rects move with the widget, so the row under it is picked next frame
	if (bScroll && Wheel && !bRouteCards)
	{
		ScrollMenu(Rows, MenuIndex, MenuFirst, PageSize, -Wheel * WheelRows);
		bHoverPending = true;
	}
	MenuFirst = FollowWindow(MenuFirst, MenuIndex, PageSize, Rows.Num());
	// 130.6: -wlworldpack=<Map> presses Enter on that world, for screenshots of the on-demand pack download
	bool bDevWorldPack = false;
	if (Menu == EMenu::Worlds && !DevWorldPack.IsEmpty() && DevWorldPackPressed < DevWorldPackPresses)
	{
		const int32 DevRow = Rows.IndexOfByPredicate([this](const FMenuRow& Row)
		{
			return Row.Item == EItem::World && WLWorldList().IsValidIndex(Row.Gear) && WLWorldList()[Row.Gear].Map == DevWorldPack;
		});
		const UWLContentStore* PackStore = ContentStore(this);
		// the first press acts (starts the download); a later press waits until the pack is mounted
		if (DevRow != INDEX_NONE && (DevWorldPackPressed == 0 || (PackStore && PackStore->IsMounted(DevWorldPack))))
		{
			MenuIndex = DevRow;
			++DevWorldPackPressed;
			bDevWorldPack = true;
		}
	}
	const bool bOnPointed = Under != INDEX_NONE && MenuIndex == Under;
	if (Menu == EMenu::Worlds && Rows[MenuIndex].Item == EItem::World)
	{
		WorldPick = Rows[MenuIndex].Gear; // 90.1: the stage keeps it while "Zurück" is marked
	}
	// 69.7: "Zurück" too: the index arrives while the page is open, and Enter must not hit the download that took its place
	MenuKey = Menu != EMenu::Worlds ? FString() : Rows[MenuIndex].Item == EItem::Back ? FString(WorldBackKey)
		: Rows[MenuIndex].Item == EItem::WorldDownload ? Rows[MenuIndex].Key : FString();
	// Outside a long list the mouse wheel changes the value of the row under the pointer like left/right
	const int32 Dir = FMath::Clamp((MenuKeyDown(PC, EKeys::Right) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Right)) - (MenuKeyDown(PC, EKeys::Left)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left) || PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftStick_Left))
		+ (!bScroll && !bRouteCards && bOnPointed ? Wheel : 0) + (bOnPointed ? ClickDir : 0), -1, 1);
	const bool bSpace = PC->WasInputKeyJustPressed(EKeys::SpaceBar);
	// Space types in the workout search and switches autoconnect in the device list, elsewhere it acts like Enter
	const bool bEnter = MenuKeyDown(PC, EKeys::Enter)
		|| (bSpace && (Menu != EMenu::Workouts || WorkoutQuery.IsEmpty()) && Menu != EMenu::Devices)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom) || Clicked != INDEX_NONE || bDevWorldPack;
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	// -wlpairing, -wldevices or a HUD already showing the device pages: start Bluetooth on demand
	if ((Menu == EMenu::Pairing || Menu == EMenu::Devices) && Bike)
	{
		if (UWLBlePower* Ble = Bike->FindComponentByClass<UWLBlePower>(); Ble && !Ble->IsStarted())
		{
			Ble->StartPairing();
		}
	}
	// D on the device page drops the connection of this channel's device, from any row. Autoconnect goes
	// off with it, otherwise the search would bring the device straight back; the choice stays remembered,
	// so Enter on the device connects again at once. Without a chosen device (automatic) there is nothing
	// to remember: the channel turns to "Aus", so the pairing page shows what happened.
	if (Menu == EMenu::Devices && PC->WasInputKeyJustPressed(EKeys::D))
	{
		if (UWLProfile::IsBleDevice(ChannelId(DeviceChannel)))
		{
			SetAutoconnect(DeviceChannel, false);
		}
		else
		{
			ChooseDevice(DeviceChannel, WLBle::OffDevice);
		}
		return;
	}
	// 69.5: Entf (on a Mac keyboard Backspace) removes a download world: the one on the stage or a row the index
	// shows as installed. The store refuses while the world is the loaded level.
	if (Menu == EMenu::Worlds && (PC->WasInputKeyJustPressed(EKeys::Delete) || PC->WasInputKeyJustPressed(EKeys::BackSpace))
		&& Rows.IsValidIndex(MenuIndex))
	{
		const FMenuRow& Row = Rows[MenuIndex];
		UWLWorldStore* Store = WorldStore(this);
		FString Id;
		if (Row.Item == EItem::World && WLWorldList().IsValidIndex(Row.Gear) && WLWorldList()[Row.Gear].bDownloadable)
		{
			Id = WLWorldList()[Row.Gear].Map;
		}
		else if (Row.Item == EItem::WorldDownload && Store
			&& Store->GetInstalled().ContainsByPredicate([&Row](const FWLWorld& W) { return W.Map == Row.Key; }))
		{
			const WLWorldStore::EState State = WLWorldStore::EState(Row.Gear);
			if (State == WLWorldStore::EState::Installed || State == WLWorldStore::EState::NeedsUpdate
				|| State == WLWorldStore::EState::Failed)
			{
				Id = Row.Key;
			}
		}
		if (!Id.IsEmpty() && Store && !Store->Remove(Id))
		{
			WorkoutMessage = WLSettings::Format(TEXT("{0} lässt sich nicht entfernen"), { Row.Label });
			MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
		}
	}
	// Tech debt #1: the selected row acts in the function of its group
	if (!ActivateProfileRow(PC, Rows, Dir, bEnter) && !ActivateSettingsRow(PC, Rows, Dir, bEnter)
		&& !ActivateDeviceRow(PC, Rows, Dir, bEnter, bSpace))
	{
		ActivateFlowRow(PC, Rows, Dir, bEnter);
	}
}

// Tech debt #1: the helpers of the menu rows, formerly lambdas in TickMenu
// 24.8: the remembered device and its autoconnect per channel
FString& AWLHud::ChannelId(WLBle::EChannel Channel)
{
	UWLProfile& Profile = UWLProfile::Get();
	return Channel == WLBle::EChannel::Power ? Profile.BlePowerId
		: Channel == WLBle::EChannel::Cadence ? Profile.BleCadenceId : Profile.BlePulseId;
}

bool& AWLHud::ChannelAuto(WLBle::EChannel Channel)
{
	UWLProfile& Profile = UWLProfile::Get();
	return Channel == WLBle::EChannel::Power ? Profile.bBlePowerAuto
		: Channel == WLBle::EChannel::Cadence ? Profile.bBleCadenceAuto : Profile.bBlePulseAuto;
}

// 24.8: pick a device for a channel; autoconnect turns on, because a picked device should come back
void AWLHud::ChooseDevice(WLBle::EChannel Channel, const FString& Id)
{
	UWLProfile& Profile = UWLProfile::Get();
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	ChannelId(Channel) = Id;
	ChannelAuto(Channel) = true;
	FString& Name = Channel == WLBle::EChannel::Power ? Profile.BlePowerName
		: Channel == WLBle::EChannel::Cadence ? Profile.BleCadenceName : Profile.BlePulseName;
	Name.Reset();
	for (const WLBle::FDevice& Device : WLAnt::AllDevices())
	{
		if (Device.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			Name = Device.Name;
		}
	}
	Profile.SaveConfig();
	// 83.5: one radio per channel — an "ant:" id opens the ANT+ channel, Bluetooth gets "off"
	const bool bAnt = UWLProfile::IsAntDevice(Id);
	WLAnt::Assign(Channel, bAnt ? Id : FString());
	WLBle::Assign(Channel, bAnt ? FString(WLBle::OffDevice) : Id);
	// a power device switches the ride to Bluetooth, automatic and off switch back (as left/right does)
	if (Bike && Channel == WLBle::EChannel::Power)
	{
		if (UWLProfile::IsBleDevice(Id))
		{
			Bike->UseBlePower();
		}
		else
		{
			Bike->UseUdpPower();
		}
	}
}

// Autoconnect: on connects the remembered device, off drops the connection but keeps the device
void AWLHud::SetAutoconnect(WLBle::EChannel Channel, bool bAuto)
{
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	ChannelAuto(Channel) = bAuto;
	UWLProfile::Get().SaveConfig();
	// 83.5: each radio only hears its own ids, the other side stays off
	const bool bAnt = UWLProfile::IsAntDevice(ChannelId(Channel));
	WLAnt::Assign(Channel, bAuto && bAnt ? ChannelId(Channel) : FString());
	WLBle::Assign(Channel, bAuto && !bAnt ? ChannelId(Channel) : FString(WLBle::OffDevice));
	if (Bike && Channel == WLBle::EChannel::Power)
	{
		if (bAuto && UWLProfile::IsBleDevice(ChannelId(Channel)))
		{
			Bike->UseBlePower();
		}
		else
		{
			Bike->UseUdpPower();
		}
	}
}

void AWLHud::ChangeProfile(float& Value, float Delta)
{
	UWLProfile& Profile = UWLProfile::Get();
	Value += Delta;
	Profile.Clamp();
	Profile.SaveConfig();
	if (AWLBike* Bike = Cast<AWLBike>(GetOwningPawn()))
	{
		Bike->RefreshRider();
	}
}

// Start flow (24.2): the mode picked on the Modus page is remembered until a route starts. It stays in
// statics because the world loads in between, which rebuilds the HUD.
void AWLHud::Pick(EWizardMode Mode, const FString& WorkoutFile)
{
	PickMode = Mode;
	PickWorkout = WorkoutFile;
	OpenSub(EMenu::Worlds);
	// The loaded world is preselected, so Enter opens its routes instead of loading another world
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	if (Bike && Bike->GetRoad())
	{
		SelectRow(EItem::World, CurrentWorld(this));
	}
}

// Header rows and locked rows are not targets; every menu has at least one enabled row (Back)
int32 AWLHud::NavigateMenu(const TArray<FMenuRow>& Rows, int32 Index, int32 Clicked, int32 Page, int32 PageSize, int32 Step)
{
	if (Rows.IsEmpty())
	{
		return 0;
	}
	Index = FMath::Clamp(Index, 0, Rows.Num() - 1);
	auto SkipDisabled = [&](int32 Direction)
	{
		for (int32 i = 0; i < Rows.Num() && !Rows[Index].bEnabled; ++i)
		{
			Index = (Index + Direction + Rows.Num()) % Rows.Num();
		}
	};
	SkipDisabled(1);
	if (Clicked != INDEX_NONE)
	{
		Index = Clicked;
	}
	else if (Page)
	{
		Index = FMath::Clamp(Index + Page * PageSize, 0, Rows.Num() - 1);
		SkipDisabled(Page < 0 ? -1 : 1); // a locked row at the target keeps the page direction
	}
	else if (Step)
	{
		// Wheel and arrows step by one, also over the end of the list
		Index = (Index + FMath::Clamp(Step, -1, 1) + Rows.Num()) % Rows.Num();
		SkipDisabled(Step < 0 ? -1 : 1);
	}
	return Index;
}

int32 AWLHud::FollowWindow(int32 First, int32 Index, int32 Window, int32 Count)
{
	First = FMath::Clamp(First, FMath::Max(0, Index - Window + 1), FMath::Max(Index, 0));
	return FMath::Clamp(First, 0, FMath::Max(0, Count - Window));
}

void AWLHud::ScrollMenu(const TArray<FMenuRow>& Rows, int32& Index, int32& First, int32 Window, int32 Scroll)
{
	First = FMath::Clamp(First + Scroll, 0, FMath::Max(0, Rows.Num() - Window));
	const int32 Last = FMath::Min(First + Window, Rows.Num()) - 1;
	if (Index >= First && Index <= Last)
	{
		return;
	}
	// The edge the selection fell over, then inwards past headers and locked rows
	const int32 Inward = Index < First ? 1 : -1;
	for (int32 Target = Index < First ? First : Last; Target >= First && Target <= Last; Target += Inward)
	{
		if (Rows[Target].bEnabled)
		{
			Index = Target;
			return;
		}
	}
}

bool AWLHud::IsStepRow(const FMenuRow& Row)
{
	// Garage, profile and plan only open their page; their arrows say "there is more"
	return Row.bEnabled && Row.Value.StartsWith(TEXT("‹")) && Row.Value.EndsWith(TEXT("›"))
		&& Row.Item != EItem::Garage && Row.Item != EItem::Profile && Row.Item != EItem::Plan && Row.Item != EItem::Zone;
}

int32 AWLHud::StepWorld(const TArray<FMenuRow>& Rows, int32 Index, int32 Side, int32 Pick)
{
	int32 Count = 0;
	while (Rows.IsValidIndex(Count) && Rows[Count].Item == EItem::World)
	{
		++Count;
	}
	if (!Side || !Count)
	{
		return Index;
	}
	// 69.5: Pick is a world index; the world rows may skip a world removed in this session
	int32 From = Index >= 0 && Index < Count ? Index : Rows.IndexOfByPredicate([Pick](const FMenuRow& Row)
	{
		return Row.Item == EItem::World && Row.Gear == Pick;
	});
	if (From == INDEX_NONE)
	{
		From = FMath::Clamp(Pick, 0, Count - 1); // a pick out of range is clamped (90.1)
	}
	return (From + FMath::Clamp(Side, -1, 1) + Count) % Count;
}

// Tech debt #1, out of TickMenu: The start flow, the ride pages, the garage and the end of a ride; false for a row of another group
bool AWLHud::ActivateFlowRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter)
{
	UWLProfile& Profile = UWLProfile::Get();
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	switch (Rows[MenuIndex].Item)
	{
	case EItem::World:
	{
		// Step 3: Enter on a world opens its routes; a world that is not loaded is loaded first
		const int32 Wanted = Rows[MenuIndex].Gear;
		if (!bEnter || !Rows[MenuIndex].bEnabled || Wanted == INDEX_NONE)
		{
			break;
		}
		const AWLRoad* WorldRoad = Bike ? Bike->GetRoad() : nullptr;
		RouteStart = 0; // 84.1: another world starts its courses at their own gate
		if (WorldRoad && CurrentWorld(this) == Wanted)
		{
			OpenSub(EMenu::Routes);
			SelectRow(EItem::Route, WorldRoad->GetActiveRoute());
		}
		else
		{
			const FWLWorld& Target = WLWorldList()[Wanted];
			UWLContentStore* Packs = ContentStore(this);
			if (WLWorlds::NeedsPackDownload(Target, Packs && Packs->IsMounted(Target.Map)))
			{
				// 130.6: optional world pack: Enter starts or retries its download; once mounted, Enter loads the world
				if (Profile.Level() < Target.UnlockLevel)
				{
					WorkoutMessage = WLSettings::Format(TEXT("{0} ist ab Level {1} frei"), { T(*Target.Name), WLSettings::Num(Target.UnlockLevel) });
					MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
				}
				else if (Packs && WLContentStore::PickOffer(Packs->GetOffers(), Target.Map)
					&& Packs->GetState(Target.Map) != WLContentStore::EState::Downloading && !Packs->Download(Target.Map))
				{
					WorkoutMessage = FString(T(TEXT("Es lädt bereits eine Welt")));
					MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
				}
				break;
			}
			// The routes page opens once the world is there; a locked world only reports its level (90.1)
			if (OpenWorld(Target.Map))
			{
				MenuAfterLoad = EMenu::Routes;
			}
		}
		break;
	}
	case EItem::WorldDownload:
	{
		// 69.5: Enter downloads an offer; a world just installed in this menu session loads instead
		if (!bEnter || !Rows[MenuIndex].bEnabled)
		{
			break;
		}
		UWLWorldStore* Store = WorldStore(this);
		if (!Store)
		{
			break;
		}
		const FString& Id = Rows[MenuIndex].Key;
		const WLWorldStore::EState State = WLWorldStore::EState(Rows[MenuIndex].Gear);
		if (State == WLWorldStore::EState::Downloading || State == WLWorldStore::EState::NeedsUpdate)
		{
			break; // already running, or built for another base: nothing to fetch with this game
		}
		if (State == WLWorldStore::EState::Failed)
		{
			// A failed download of a newer offer may retry; a world installed as new as the offer (Failed only
			// because it did not mount) has nothing left to fetch and belongs to Entf
			const FWLWorld* Have = WLWorldStore::PickInstalled(Store->GetInstalled(), Id, UWLWorldStore::RunningBase());
			const WLWorldStore::FOffer* Best = WLWorldStore::PickOffer(Store->GetOffers(), Id, UWLWorldStore::RunningBase());
			if (Have && (!Best || Have->Version >= Best->World.Version))
			{
				break;
			}
		}
		if (State == WLWorldStore::EState::Installed)
		{
			const FWLWorld* Have = Store->GetInstalled().FindByPredicate([&Id](const FWLWorld& W) { return W.Map == Id; });
			if (!Have)
			{
				break;
			}
			if (Profile.Level() < Have->UnlockLevel)
			{
				WorkoutMessage = WLSettings::Format(TEXT("{0} ist ab Level {1} frei"), { T(*Have->Name), WLSettings::Num(Have->UnlockLevel) });
				MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
				break;
			}
			RouteStart = 0;
			if (BeginLoad(Id))
			{
				MenuAfterLoad = EMenu::Routes;
			}
		}
		else if (!Store->Download(Id))
		{
			// One download at a time; another row said "Enter: laden" while it runs
			WorkoutMessage = FString(T(TEXT("Es lädt bereits eine Welt")));
			MessageUntil = GetWorld()->GetTimeSeconds() + 5.f;
		}
		break;
	}
	case EItem::Route:
	{
		const AWLRoad* Road = Bike ? Bike->GetRoad() : nullptr;
		if (!Road)
		{
			break;
		}
		// Pause menu: the row shows the active route, left/right switches it (step 4 carries the index as Gear)
		if (Rows[MenuIndex].Gear == INDEX_NONE)
		{
			const int32 Num = Road->GetRoutes().Num();
			if (Dir && Num > 1)
			{
				Bike->SetRoute((Road->GetActiveRoute() + Dir + Num) % Num);
			}
			break;
		}
		// 84.1: fixed courses start where the user says — left/right picks the start point before Enter.
		// A race and a group ride line up at the gate, so the keys do nothing there
		const TArray<FWLStartPoint>& Starts = WLStartPoints(UGameplayStatics::GetCurrentLevelName(this));
		if (Dir && Starts.Num() > 1 && PickMode != EWizardMode::Race && PickMode != EWizardMode::Group)
		{
			RouteStart = (RouteStart + Dir + Starts.Num()) % Starts.Num();
			UE_LOG(LogTemp, Display, TEXT("WL route: start at %s (km %.2f)"), Starts[RouteStart].Name, Starts[RouteStart].Km);
			break;
		}
		if (!bEnter || !Road->GetRoutes().IsValidIndex(Rows[MenuIndex].Gear))
		{
			break;
		}
		// Step 4: the picked mode starts on this route, then the menu closes
		const float StartCm = Starts.IsValidIndex(RouteStart) ? Starts[RouteStart].Km * 100000.f : 0.f;
		Bike->SetRoute(Rows[MenuIndex].Gear, StartCm);
		RouteStart = 0; // the next ride starts at the route's own gate again
		FWLRace::Get() = FWLRace();
		RaceResultsAt = -1.f;
		OnlineRaceGun = -1.f; // a new online race lines up from the relay's gun, not from the last one
		// 11.5: whoever picks another mode leaves the relay's race, so the round does not wait for them
		if (UWLNet* Net = GetGameInstance()->GetSubsystem<UWLNet>(); Net && PickMode != EWizardMode::Race)
		{
			Net->LeaveRace();
		}
		const EWizardMode Picked = PickMode;
		const FString WorkoutFile = PickWorkout;
		PickMode = EWizardMode::Free;
		PickWorkout.Reset();
		switch (Picked)
		{
		case EWizardMode::Race:
			if (AWLGameMode* GameMode = GetWorld()->GetAuthGameMode<AWLGameMode>())
			{
				GameMode->StartRace();
			}
			break;
		case EWizardMode::Group:
			if (AWLGameMode* GameMode = GetWorld()->GetAuthGameMode<AWLGameMode>())
			{
				GameMode->StartGroupRide();
			}
			break;
		case EWizardMode::FtpRamp:
			StartFtpTest(EWLFtpTest::Ramp);
			break;
		case EWizardMode::FtpTwenty:
			StartFtpTest(EWLFtpTest::TwentyMin);
			break;
		case EWizardMode::Workout:
			StartWorkout(WorkoutFile);
			break;
		default:
			break; // free ride
		}
		CloseMenu(PC);
		break;
	}
	case EItem::FtpTest:
		if (Menu == EMenu::FtpTest)
		{
			if (bEnter)
			{
				FtpTestChoice = Rows[MenuIndex].Gear == 1 ? 1 : 0;
				Pick(FtpTestChoice == 1 ? EWizardMode::FtpTwenty : EWizardMode::FtpRamp);
			}
			break;
		}
		// Profile: left/right picks the default, Enter opens the page with both tests. The mode card shows the
		// description instead of the choice, so it must not flip the default silently
		if (Dir && (Menu == EMenu::Profile || Menu == EMenu::Settings))
		{
			FtpTestChoice = 1 - FtpTestChoice;
		}
		if (bEnter)
		{
			OpenSub(EMenu::FtpTest);
			SelectRow(EItem::FtpTest, FtpTestChoice);
		}
		break;
	case EItem::Workout:
		if (Menu != EMenu::Workouts)
		{
			// Card on the mode page: Enter opens the picker on the last chosen session
			if (bEnter)
			{
				// 24.9: on the tile of that session too, otherwise its row is not in the selected category's list
				if (Workouts.IsValidIndex(WorkoutChoice - 1))
				{
					for (int32 i = 0; i < WorkoutGroups.Num(); ++i)
					{
						if (WorkoutGroups[i].Indices.Contains(WorkoutChoice - 1))
						{
							WorkoutCategory = i;
							break;
						}
					}
				}
				OpenSub(EMenu::Workouts);
				SelectRow(EItem::Workout, WorkoutChoice - 1); // 0 = free ride, whose row carries Gear INDEX_NONE
			}
			break;
		}
		if (bEnter)
		{
			const int32 Choice = Rows[MenuIndex].Gear;
			const bool bWorkout = Workouts.IsValidIndex(Choice);
			WorkoutChoice = bWorkout ? Choice + 1 : 0;
			// The session starts once the world and the route are picked; on the start map it carries over
			Pick(EWizardMode::Workout, bWorkout ? Workouts[Choice].File : FString());
		}
		break;
	case EItem::Plan:
		if (bEnter)
		{
			Pick(EWizardMode::Workout, WLPlan::NextFile(Profile.PlanDone));
		}
		break;
	case EItem::History:
		if (bEnter)
		{
			if (Menu == EMenu::History)
			{
				// in the list Enter uploads the selected ride to Strava; totals and "Back" have no index
				const int32 Ride = Rows.IsValidIndex(MenuIndex) ? Rows[MenuIndex].Gear : INDEX_NONE;
				if (HistoryRides.IsValidIndex(Ride))
				{
					UploadToStrava(HistoryRides[Ride]);
				}
			}
			else
			{
				BuildHistory();
				OpenSub(EMenu::History);
				MenuIndex = HistoryRows.Num() - 1; // "Back" is already under Enter
			}
		}
		break;
	case EItem::Ride:
		if (bEnter)
		{
			if (Menu == EMenu::Pairing)
			{
				PickMode = EWizardMode::Free; // step 1 done: on to the mode
				PickWorkout.Reset();
				// Opened from Modus (gear or devices row) it steps back instead of pushing a second Modus
				if (MenuStack.Num() && MenuStack.Last() == EMenu::Main)
				{
					BackMenu();
				}
				else
				{
					OpenSub(EMenu::Main);
				}
			}
			else
			{
				// Free ride: the world and the route come next
				Pick(EWizardMode::Free);
			}
		}
		break;
	case EItem::Resume:
		if (bEnter)
		{
			CloseMenu(PC);
		}
		break;
	case EItem::Online:
		// The relay of -wlserver=, otherwise this machine (127.0.0.1:47800)
		if (bEnter)
		{
			// 31.3: the choice stays in the profile; the Hello itself waits until a world is loaded
			UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr;
			if (Profile.bOnline || (Net && Net->IsConnected()))
			{
				Profile.bOnline = false;
				if (Net)
				{
					Net->Disconnect();
				}
			}
			else if (Net && Net->AccountToken().IsEmpty())
			{
				Message(T(TEXT("Erst unter Profil → Konto anmelden"))); // 31.2: instead of "no answer" later
			}
			else if (Net)
			{
				Profile.bOnline = true;
				if (!Net->Reconnect())
				{
					Message(T(*Net->GetError()));
				}
			}
			Profile.SaveConfig();
		}
		break;
	case EItem::RaceBots:
		// 22.2: left/right steps the field, kept in the profile like every other setting
		if (Dir)
		{
			Profile.RaceBots = FMath::Clamp(Profile.RaceBots + Dir, 1, FWLRace::MaxBots);
			Profile.SaveConfig();
		}
		break;
	case EItem::RaceStrength:
		// Only the bots use it, so no RefreshRider like ChangeProfile does
		if (Dir)
		{
			Profile.RaceStrengthWkg = FMath::Clamp(Profile.RaceStrengthWkg + Dir * 0.1f, FWLRace::MinBotWkg, FWLRace::MaxBotWkg);
			Profile.SaveConfig();
		}
		break;
	case EItem::Race:
		if (Menu != EMenu::Race)
		{
			if (bEnter)
			{
				OpenSub(EMenu::Race); // facts and field first, the start row begins the race
			}
			break;
		}
		if (bEnter)
		{
			// The race starts once the world and the route are picked (step 3 and 4)
			Pick(EWizardMode::Race);
		}
		break;
	case EItem::GroupRide:
		if (Menu != EMenu::Group)
		{
			if (bEnter)
			{
				OpenSub(EMenu::Group);
			}
			break;
		}
		if (bEnter)
		{
			Pick(EWizardMode::Group);
		}
		break;
	case EItem::Profile:
		if (bEnter)
		{
			OpenSub(EMenu::Profile);
		}
		break;
	case EItem::Garage:
		if (bEnter)
		{
			OpenSettings(1); // the garage is a tab of the settings now
		}
		break;
	case EItem::Gear:
		if (bEnter && WLGear::Catalog().IsValidIndex(Rows[MenuIndex].Gear))
		{
			const FWLGearItem& Item = WLGear::Catalog()[Rows[MenuIndex].Gear];
			if (Profile.Owns(Item.Id))
			{
				Profile.Equip(Item.Id);
			}
			else
			{
				Profile.Buy(Item);
			}
			Profile.SaveConfig();
			if (Bike)
			{
				if (Item.Slot == EWLGearSlot::Frame)
				{
					Bike->ReloadBikeMeshes(); // 20.1: every frame has its own model
				}
				Bike->RefreshRider(); // apply bike weight and jersey color immediately
			}
		}
		break;
	case EItem::Figure:
	case EItem::SkinTone:
	case EItem::Hairstyle:
	case EItem::HairColor:
	case EItem::GlassesOn:
		// 38.12: the rider's look steps left/right like every other setting; a figure change swaps the mesh
		if (Dir)
		{
			if (Rows[MenuIndex].Item == EItem::Figure)
			{
				Profile.RiderFigure = (Profile.RiderFigure + 2 + Dir) % 2;
			}
			else if (Rows[MenuIndex].Item == EItem::SkinTone)
			{
				const int32 Count = WLGear::SkinTones().Num();
				Profile.SkinTone = (Profile.SkinTone + Count + Dir) % Count;
			}
			else if (Rows[MenuIndex].Item == EItem::Hairstyle)
			{
				Profile.Hairstyle = (Profile.Hairstyle + 2 + Dir) % 2;
			}
			else if (Rows[MenuIndex].Item == EItem::GlassesOn)
			{
				Profile.GlassesOn = Profile.GlassesOn ? 0 : 1;
			}
			else
			{
				const int32 Count = WLGear::HairColors().Num();
				Profile.HairColor = (Profile.HairColor + Count + Dir) % Count;
			}
			Profile.SaveConfig();
			if (Bike)
			{
				Bike->RefreshRider();
			}
		}
		break;
	case EItem::Back:
		if (bEnter)
		{
			if (Menu == EMenu::Pairing)
			{
				ClosePairing(); // the device list underneath still scans
			}
			BackMenu();
		}
		break;
	case EItem::EndRide:
		if (bEnter)
		{
			// End ride shows the summary first; "Continue" loads the main menu
			BuildSummary();
			Menu = EMenu::Summary;
			MenuIndex = SummaryRows.Num() - 1; // "Continue" is already under Enter
		}
		break;
	case EItem::SummaryDone:
		if (bEnter)
		{
			Workout = FWLWorkout(); // do not carry it over the level change
			MenuAfterLoad = EMenu::Main;
			BeginLoad(WLWorldList()[CurrentWorld(this)].Map);
		}
		break;
	case EItem::Quit:
		if (bEnter)
		{
			WLDetail::CommitDeferred(); // 106.18: save a pending detail level before the process ends
			UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false);
		}
		break;
	default:
		return false;
	}
	return true;
}

// Tech debt #1, out of TickMenu: Profile values, the multiplayer account and Strava; false for a row of another group
bool AWLHud::ActivateProfileRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter)
{
	UWLProfile& Profile = UWLProfile::Get();
	switch (Rows[MenuIndex].Item)
	{
	case EItem::Weight:
		if (Dir) ChangeProfile(Profile.WeightKg, Dir);
		break;
	case EItem::Ftp:
		if (Dir) ChangeProfile(Profile.FtpW, Dir * 5.f);
		break;
	case EItem::MaxHeartRate:
		if (Dir) ChangeProfile(Profile.MaxHeartRate, Dir);
		break;
	case EItem::Account:
		// 11.6: the account page starts with the stored e-mail, the password is typed again
		if (bEnter)
		{
			AccountEmailDraft = bHideAccount ? FString() : Profile.AccountEmail; // -wlnoaccount: no real e-mail in a clip
			AccountPasswordDraft.Reset();
			if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
			{
				Net->CheckAccount(); // 11.8: does the token still live, until when is it paid
			}
			OpenSub(EMenu::Account);
		}
		break;
	case EItem::AccountEmail:
	case EItem::AccountPassword:
		// 11.6: Enter on a field row starts typing in the box – "@" only comes from a real text field
		if (bEnter)
		{
			AccountFocusRow = Rows[MenuIndex].Item == EItem::AccountPassword ? 2 : 1;
		}
		break;
	case EItem::AccountLogin:
	case EItem::AccountRegister:
		if (bEnter)
		{
			if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
			{
				Net->Login(AccountEmailDraft, AccountPasswordDraft, Rows[MenuIndex].Item == EItem::AccountRegister);
			}
		}
		break;
	case EItem::Strava: // the row is hidden when off; the guard also keeps login and keychain shut
		if (bEnter && WLSettings::PrivateServices())
		{
			RefreshStravaLogin(); // the script may have logged in meanwhile
			FString Stored;
			StravaClientIdDraft = WLKeychain::Load(WLKeychain::StravaService, WLStrava::ClientIdAccount, Stored) ? Stored : FString();
			StravaSecretDraft.Reset(); // typed again, like the password
			StravaLoginStatus.Reset();
			OpenSub(EMenu::Strava);
		}
		break;
	case EItem::StravaClientId:
	case EItem::StravaSecret:
		if (bEnter)
		{
			AccountFocusRow = Rows[MenuIndex].Item == EItem::StravaSecret ? 4 : 3;
		}
		break;
	case EItem::StravaLogin:
		if (bEnter && WLSettings::PrivateServices())
		{
			if (StravaClientIdDraft.TrimStartAndEnd().IsEmpty() || StravaSecretDraft.TrimStartAndEnd().IsEmpty())
			{
				StravaLoginStatus = T(TEXT("Client-ID und Secret eintragen"));
				break;
			}
			StravaLoginStatus.Reset();
			TWeakObjectPtr<AWLHud> WeakThis(this);
			WLStrava::Login(StravaClientIdDraft.TrimStartAndEnd(), StravaSecretDraft.TrimStartAndEnd(), [WeakThis](bool bOk, const FString& Text)
			{
				UE_LOG(LogTemp, Log, TEXT("WL Strava login: %s"), *Text);
				if (AWLHud* Hud = WeakThis.Get())
				{
					Hud->StravaLoginStatus = Text;
					Hud->StravaSecretDraft.Reset(); // in the keychain now, or to be typed again
					Hud->RefreshStravaLogin();
					Hud->Message(Text, bOk ? 6.f : 10.f);
				}
			});
		}
		break;
	case EItem::StravaLogout:
		if (bEnter && WLSettings::PrivateServices())
		{
			WLStrava::Logout();
			RefreshStravaLogin();
			StravaLoginStatus = T(TEXT("abgemeldet"));
			MenuIndex = FMath::Min(MenuIndex, MenuRows().Num() - 1); // the logout row is gone
		}
		break;
	case EItem::AccountSubscribe:
		if (bEnter)
		{
			if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
			{
				Net->Subscribe();
			}
		}
		break;
	default:
		return false;
	}
	return true;
}

// Tech debt #1, out of TickMenu: Display, sound, world and graphics settings; false for a row of another group
bool AWLHud::ActivateSettingsRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter)
{
	UWLProfile& Profile = UWLProfile::Get();
	switch (Rows[MenuIndex].Item)
	{
	case EItem::Detail:
		if (Dir && FMath::Clamp(WLDetail::GetShown() + Dir, 0, WLDetail::NumLevels - 1) != WLDetail::GetShown())
		{
			// 106.18: the level shows at once; the scalability and the road's decor follow when the menu
			// closes (applying a lower level costs the engine over three seconds per call)
			WLDetail::Step(GetWorld(), WLDetail::GetShown() + Dir);
			ApplyFpsLimit();
		}
		if (bEnter)
		{
			WLDetail::AutoDetect(GetWorld()); // hardware test picks the level
			ApplyFpsLimit();
		}
		break;
	case EItem::Difficulty:
		if (Dir) ChangeProfile(Profile.TrainerDifficultyPct, Dir * 10.f);
		break;
	case EItem::SteerMode:
		if (Dir || bEnter)
		{
			Profile.SteerMode = Profile.SteerMode == 1 ? 0 : 1;
			Profile.SaveConfig();
			UE_LOG(LogTemp, Display, TEXT("WL steer: %s"), Profile.SteerMode == 1 ? TEXT("by hand") : TEXT("automatic"));
		}
		break;
	case EItem::Units:
		if (Dir)
		{
			Profile.Units = FMath::Clamp(Profile.Units + Dir, 0, 1);
			Profile.SaveConfig();
		}
		break;
	case EItem::Language:
		if (Dir)
		{
			Profile.Language = FMath::Clamp(Profile.Language + Dir, 0, 1);
			Profile.SaveConfig();
			// 93.1: the library values carry translated markers ("Puls"/"Watt") and are built only on load
			LoadWorkoutLibrary();
			// 48.2: the labels built once carry the old language - rebuilding is what the style change does
			ApplyHudStyle();
		}
		break;
	case EItem::Hud:
		// 50.2: the display tab opens the HUD page on the mode of the ride
		if (bEnter)
		{
			HudModeChoice = int32(CurrentHudMode());
			OpenSub(EMenu::Hud);
		}
		break;
	case EItem::HudRideMode:
		if (Dir || bEnter)
		{
			HudModeChoice = HudModeStep(HudModeChoice, Dir ? Dir : 1);
		}
		break;
	case EItem::HudMaster:
		// The old "Aus" (HudMode 2) is the switch; the chosen elements stay as they are, everything off
		// shows nothing, everything on shows exactly the set chosen for the mode
		if (Dir || bEnter)
		{
			Profile.HudMode = Profile.HudMode < 2 ? 2 : 0;
			Profile.SaveConfig();
		}
		break;
	case EItem::HudElement:
		if (Dir || bEnter)
		{
			const int32 Element = Rows[MenuIndex].Gear;
			if (Element >= 0 && Element < WLHudElements::NumElements)
			{
				Profile.HudShown[HudModeChoice] = WLHudElements::Toggle(Profile.HudShown[HudModeChoice], EWLHudElement(Element));
				Profile.SaveConfig();
			}
		}
		break;
	case EItem::HudReset:
		if (Dir || bEnter)
		{
			Profile.HudShown[HudModeChoice] = WLHudElements::DefaultMask(EWLHudMode(HudModeChoice));
			Profile.SaveConfig();
		}
		break;
	case EItem::HudStyle:
		if (Dir)
		{
			Profile.HudStyle = (Profile.HudStyle + Dir + int32(EWlHudStyle::Count)) % int32(EWlHudStyle::Count);
			Profile.SaveConfig();
			ApplyHudStyle();
		}
		break;
	case EItem::Sound:
		if (Dir || bEnter)
		{
			Profile.bSound = !Profile.bSound;
			Profile.SaveConfig();
		}
		break;
	case EItem::CameraMotion:
		if (Dir || bEnter)
		{
			Profile.bCameraMotion = !Profile.bCameraMotion;
			Profile.SaveConfig();
		}
		break;
	case EItem::Chat:
		// 11.4: off hides the chat panel and the cheer notes and stops the polling
		if (Dir || bEnter)
		{
			Profile.bChat = !Profile.bChat;
			Profile.SaveConfig();
		}
		break;
	case EItem::Statistics:
		// 114.2: off = the start check only fetches api/version.json, without the install id
		if (Dir || bEnter)
		{
			Profile.bSendStatistics = !Profile.bSendStatistics;
			Profile.SaveConfig();
		}
		break;
	case EItem::Update:
		if (const FString& Url = WLUpdate::Result().Url; bEnter && Url.StartsWith(TEXT("https://")))
		{
			FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
			UE_LOG(LogTemp, Display, TEXT("WL update: opened %s"), *Url);
		}
		break;
	case EItem::Music:
		if (Dir)
		{
			// in ten-percent steps from 0 to 100
			Profile.VolumeMusic = FMath::Clamp(Profile.VolumeMusic + Dir * 10, 0, 100);
			Profile.SaveConfig();
		}
		break;
	case EItem::Effects:
		if (Dir)
		{
			Profile.VolumeEffects = FMath::Clamp(Profile.VolumeEffects + Dir * 10, 0, 100);
			Profile.SaveConfig();
		}
		break;
	case EItem::Ambience:
		if (Dir)
		{
			Profile.VolumeAmbience = FMath::Clamp(Profile.VolumeAmbience + Dir * 10, 0, 100);
			Profile.SaveConfig();
		}
		break;
	case EItem::TimeOfDay:
		if (Dir && !NightOnly(this)) // 117.1
		{
			Profile.TimeOfDay = (Profile.TimeOfDay + Dir + WLDayNight::NumModes) % WLDayNight::NumModes;
			Profile.SaveConfig();
		}
		break;
	case EItem::Weather:
		if (Dir)
		{
			Profile.Weather = (Profile.Weather + Dir + WLWeather::NumModes) % WLWeather::NumModes;
			Profile.SaveConfig();
		}
		break;
	case EItem::Season:
		if (Dir)
		{
			Profile.Season = (Profile.Season + Dir + WLSeason::NumModes) % WLSeason::NumModes;
			Profile.SaveConfig();
		}
		break;
	case EItem::Life:
		// 23.5: no wrap-around, little and lots are the ends; the road rebuilds its decor with the new density
		if (Dir && FMath::Clamp(Profile.Liveliness + Dir, 0, WLLife::NumLevels - 1) != Profile.Liveliness)
		{
			Profile.Liveliness += Dir;
			Profile.SaveConfig();
			WLDetail::Rebuild(GetWorld());
		}
		break;
	case EItem::Resolution:
		if (Dir)
		{
			// ponytail: fixed presets, plus windowed size instead of fullscreen
			static const FIntPoint Presets[] = { { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 } };
			UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
			if (Settings)
			{
				const FIntPoint Current = Settings->GetScreenResolution();
				int32 Index = INDEX_NONE;
				for (int32 i = 0; i < UE_ARRAY_COUNT(Presets); ++i)
				{
					Index = Presets[i] == Current ? i : Index;
				}
				// unknown size: start from the beginning or the end
				Index = Index == INDEX_NONE ? (Dir > 0 ? 0 : UE_ARRAY_COUNT(Presets) - 1)
					: (Index + Dir + UE_ARRAY_COUNT(Presets)) % UE_ARRAY_COUNT(Presets);
				Settings->SetScreenResolution(Presets[Index]);
				Settings->ApplyResolutionSettings(false);
				Settings->SaveSettings();
			}
		}
		break;
	case EItem::RenderScale:
		if (Dir)
		{
			// Percent of the window; TSR upscales the 3D image, HUD and menus stay at full resolution.
			// Measured in the city at 1600x900, detail 3 (Apple M4 Pro): 100 % 45 fps, 85 % 49 fps, 67 % 61 fps
			static const int32 Scales[] = { 50, 67, 85, 100 };
			UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
			if (Settings)
			{
				const int32 Current = FMath::RoundToInt(Settings->ScalabilityQuality.ResolutionQuality);
				// Step from the nearest preset: the hardware test picks values of its own (71, 87)
				int32 Index = 0;
				for (int32 i = 1; i < UE_ARRAY_COUNT(Scales); ++i)
				{
					Index = FMath::Abs(Scales[i] - Current) < FMath::Abs(Scales[Index] - Current) ? i : Index;
				}
				Index = (Index + Dir + UE_ARRAY_COUNT(Scales)) % UE_ARRAY_COUNT(Scales);
				Settings->SetResolutionScaleValueEx(float(Scales[Index]));
				Settings->ApplySettings(false); // also saves
				ApplyFpsLimit(); // ApplySettings resets t.MaxFPS to the engine's (empty) FrameRateLimit
			}
		}
		break;
	case EItem::Fps:
		if (Dir)
		{
			static const int32 Limits[] = { 0, 30, 60, 120 };
			int32 Index = INDEX_NONE;
			for (int32 i = 0; i < UE_ARRAY_COUNT(Limits); ++i)
			{
				Index = Limits[i] == Profile.FpsLimit ? i : Index;
			}
			Index = Index == INDEX_NONE ? (Dir > 0 ? 0 : UE_ARRAY_COUNT(Limits) - 1)
				: (Index + Dir + UE_ARRAY_COUNT(Limits)) % UE_ARRAY_COUNT(Limits);
			Profile.FpsLimit = Limits[Index];
			Profile.SaveConfig();
			ApplyFpsLimit();
		}
		break;
	default:
		return false;
	}
	return true;
}

// Tech debt #1, out of TickMenu: Trainer and Bluetooth devices; false for a row of another group
bool AWLHud::ActivateDeviceRow(APlayerController* PC, const TArray<FMenuRow>& Rows, int32 Dir, bool bEnter, bool bSpace)
{
	AWLBike* Bike = Cast<AWLBike>(GetOwningPawn());
	switch (Rows[MenuIndex].Item)
	{
	case EItem::Trainer:
		if (bEnter && Bike)
		{
			OpenSub(EMenu::Pairing);
			if (UWLBlePower* Ble = Bike->FindComponentByClass<UWLBlePower>())
			{
				Ble->StartPairing();
			}
			WLBle::ForgetDevices(); // fresh scan instead of stale signal strengths
			WLAnt::ForgetDevices();
		}
		break;
	case EItem::BlePower:
	case EItem::BleCadence:
	case EItem::BlePulse:
	{
		const WLBle::EChannel Channel = Rows[MenuIndex].Item == EItem::BlePower ? WLBle::EChannel::Power
			: Rows[MenuIndex].Item == EItem::BleCadence ? WLBle::EChannel::Cadence : WLBle::EChannel::HeartRate;
		if (Dir)
		{
			// 2.5: left/right cycles through Automatic, Off and the found devices without opening the list
			const TArray<FString> Options = WLBle::Choices(Channel, WLAnt::AllDevices(), ChannelId(Channel));
			int32 Choice = Options.IndexOfByKey(ChannelId(Channel));
			// selected device not in the current scan: start from the beginning or the end
			Choice = Choice == INDEX_NONE ? (Dir > 0 ? -1 : 0) : Choice;
			Choice = (Choice + Dir + Options.Num()) % Options.Num();
			ChooseDevice(Channel, Options[Choice]);
		}
		else if (bEnter)
		{
			// 24.8: the list of the found devices for this channel
			DeviceChannel = Channel;
			OpenSub(EMenu::Devices);
		}
		break;
	}
	case EItem::BleDevice:
	{
		// 24.8: Enter picks the device (autoconnect turns on), Space switches autoconnect of the chosen one.
		// One device per channel: Space on another row would silently pair it, so it stays inert there
		if (!bSpace && !bEnter)
		{
			break;
		}
		const TArray<FString> Options = WLBle::Choices(DeviceChannel, WLAnt::AllDevices(), ChannelId(DeviceChannel));
		const int32 Choice = MenuIndex + 2; // the first two options are automatic and off
		if (!Options.IsValidIndex(Choice))
		{
			break;
		}
		const FString& Id = Options[Choice];
		if (bSpace)
		{
			if (ChannelId(DeviceChannel).Equals(Id, ESearchCase::IgnoreCase))
			{
				SetAutoconnect(DeviceChannel, !ChannelAuto(DeviceChannel));
			}
		}
		else
		{
			ChooseDevice(DeviceChannel, Id);
			BackMenu(); // back to the devices page
		}
		break;
	}
	case EItem::BleCalibration:
		if (bEnter)
		{
			// Start the spindown; progress and errors come back as status (2.6/83.7)
			if (WLAnt::CalibrationAvailable())
			{
				WLAnt::StartCalibration();
			}
			else if (WLBle::ControlAvailable())
			{
				WLBle::SpinDown(true);
			}
		}
		break;
	default:
		return false;
	}
	return true;
}
