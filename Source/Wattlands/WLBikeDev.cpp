// Tech debt #3: the developer side of AWLBike, out of WLBike.cpp so screenshot and clip rounds do not touch
// the ride code: the -wlshot/-wlwatts screenshot mode with its measurement lines and the rider draw stats.
#include "WLBike.h"
#include "WLAudio.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "WLDayNight.h"
#include "WLDevCycle.h"
#include "WLParticles.h"
#include "WLSeason.h"
#include "WLWeather.h"
#include "WLDetail.h"
#include "WLHud.h"
#include "WLPhysics.h"
#include "WLPowerSource.h"
#include "WLProfile.h"
#include "WLGear.h"
#include "WLSettings.h"
#include "WLWorlds.h"
#include "WLBadges.h"
#include "WLRecords.h"
#include "WLWorkout.h"
#include "WLRoad.h"
#include "WLTracks.h"
#include "WLRace.h"
#include "WLRide.h"
#include "WLFit.h"
#include "WLBle.h"
#include "Components/SplineComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectArray.h"
#include "HAL/PlatformMemory.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "HAL/IConsoleManager.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeExit.h"
#include "Algo/Count.h"
#include "UnrealClient.h"
#include "UObject/ConstructorHelpers.h"

// 21.3: what the riders submit in one frame. Every render section of a skeletal mesh is a draw call,
// so the number grows with the riders and their material slots, not with the LOD (all levels keep 9).
// Hidden riders (head view) are left out, so the count matches the logged rider number.
void AWLBike::LogRiderDrawStats()
{
	int32 Riders = 0;
	int32 Draws = 0;
	int32 Triangles = 0;
	for (const TWeakObjectPtr<AWLBike>& Other : AllBikes())
	{
		if (!Other.IsValid() || Other->GetWorld() != GetWorld() || !Other->RiderMesh->IsVisible())
		{
			continue;
		}
		++Riders;
		Draws += Other->RiderMesh->GetNumMaterials();
		const USkeletalMesh* Asset = Cast<USkeletalMesh>(Other->RiderMesh->GetSkinnedAsset());
		const FSkeletalMeshRenderData* Data = Asset ? Asset->GetResourceForRendering() : nullptr;
		if (Data && !Data->LODRenderData.IsEmpty())
		{
			for (const FSkelMeshRenderSection& Section : Data->LODRenderData[0].RenderSections)
			{
				Triangles += Section.NumTriangles;
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL scene: %d riders, %d rider draw calls, %d rider triangles"),
		Riders, Draws, Triangles);
}

// Developer mode for screenshots without clicking:
//   -wlwatts=250 -wlstartkm=2.5 -wlshot=8  -> rides at fixed power, screenshot after 8 s, exits 2 s later
void AWLBike::TickDevShot(float DeltaSeconds)
{
	if (bBot)
	{
		return; // -wlwatts applies only to the player's bike
	}
	const TCHAR* Cmd = FCommandLine::Get();
	// 38.1: pose time of all riders in the frame that just ended (the player's tick order does not matter for
	// the window averages below)
	const double PoseMs = FPlatformTime::ToMilliseconds64(PoseCycles);
	PoseCycles = 0;
	float Value = 0.f;
	if (FParse::Value(Cmd, TEXT("wlwatts="), Value))
	{
		LastWatts = Value;
	}
	if (FParse::Value(Cmd, TEXT("wlhr="), Value))
	{
		DevHeartRate = FMath::Clamp(Value, 0.f, 250.f); // simulated pulse, GetHeartRate adds the swing
	}
	FParse::Value(Cmd, TEXT("wlstopat="), DevStop);
	FParse::Value(Cmd, TEXT("wlbrake="), DevBrake);
	FParse::Value(Cmd, TEXT("wlholdat="), DevHold);
	if (FParse::Value(Cmd, TEXT("wlcrank="), Value))
	{
		DevCrankRad = FMath::DegreesToRadians(Value); // -wlcrank=135: hold the crank, e.g. to photograph the lean
	}
	DevShotTime += DeltaSeconds;
	// 80.2 The demo cycle runs on the ride clock, the one -wlshot counts: a clip keeps the last seconds of
	// the ride, so its states line up with the video instead of with the world clock that started at load
	WLDevCycle::Current() = WLDevCycle::BlendAt(DevShotTime, WLDevCycle::SecondsPerStep());
	// 82.3: -wlglasses puts the glasses on the demo rider without touching the saved profile. Checked every
	// frame, because a gear step's RefreshRider reads the look back from the profile; the menu pauses the
	// world, so the pose is solved at once or the garage preview would keep the bare face
	if (FParse::Param(Cmd, TEXT("wlglasses")))
	{
		if (!RiderGlassesOn)
		{
			RiderGlassesOn = 1;
			PoseNow();
		}
		// Logged once and regardless of the profile: the video script drops the clip when the line is missing
		if (!bGlassesLogged)
		{
			bGlassesLogged = true;
			UE_LOG(LogTemp, Display, TEXT("WL Dev: glasses on"));
		}
	}
	// 55.1: -wlpostcard: the scenery alone — no riders and no HUD, for the photos in the route menu. Applied
	// every frame, so riders that join later in the run are hidden as well
	if (FParse::Param(Cmd, TEXT("wlpostcard")))
	{
		const APlayerController* PC = Cast<APlayerController>(GetController());
		if (AHUD* Hud = PC ? PC->GetHUD() : nullptr)
		{
			Hud->bShowHUD = false;
		}
		for (TActorIterator<AWLBike> It(GetWorld()); It; ++It)
		{
			It->SetActorHiddenInGame(true);
		}
	}
	// 99.3: -wlnohud hides only the ride HUD; the rider stays, for the 4K photos on the website
	if (FParse::Param(Cmd, TEXT("wlnohud")))
	{
		const APlayerController* PC = Cast<APlayerController>(GetController());
		if (AHUD* Hud = PC ? PC->GetHUD() : nullptr)
		{
			Hud->bShowHUD = false;
		}
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlarm="), Value))
	{
		// -wlarm=3000: camera 30 m back and steeply from above, for overview shots
		SpringArm->TargetArmLength = Value;
		SpringArm->SetRelativeRotation(FRotator(-25.f, 0.f, 0.f));
		bDevCamera = true; // otherwise TickCamera pulls the camera back to the view
		// 82.5: logged so a clip that asks for the arm view cannot silently keep the riding view
		UE_LOG(LogTemp, Display, TEXT("WL Dev: camera arm length %.0f cm"), Value);
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlarmyaw="), Value))
	{
		// -wlarmyaw=90: camera from the side, e.g. to check the rider's posture
		SpringArm->SetRelativeRotation(SpringArm->GetRelativeRotation() + FRotator(0.f, Value, 0.f));
		bDevCamera = true;
		UE_LOG(LogTemp, Display, TEXT("WL Dev: camera arm yaw %.0f"), Value);
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlarmpitch="), Value))
	{
		// -wlarmpitch=-8: flatter than the -25 of -wlarm, e.g. to photograph the wheels from the side
		SpringArm->SetRelativeRotation(FRotator(Value, SpringArm->GetRelativeRotation().Yaw, 0.f));
		bDevCamera = true;
		UE_LOG(LogTemp, Display, TEXT("WL Dev: camera arm pitch %.0f"), Value);
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlaim="), Value))
	{
		// -wlaim=58: arm pivot 58 cm forward, from the bottom bracket to the front axle, so the wheel fills
		// a close-up (-wlarmyaw=90 to the side)
		SpringArm->SetRelativeLocation(FVector(Value, 0.f, 0.f));
		bDevCamera = true;
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlaimz="), Value))
	{
		// -wlaimz=34: camera at 34 cm height instead of the 120 of the riding view, at axle height for wheels
		SpringArm->SocketOffset = FVector(0.f, 0.f, Value);
		bDevCamera = true;
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlview="), Value))
	{
		// -wlview=4: view 4 (side) instantly, without transition; replaces -wlarm/-wlarmyaw
		// 54.1: -wlview=0 asks for the automatic camera, the one that changes the view once a minute
		if (FMath::RoundToInt(Value) <= 0)
		{
			SetCameraAuto();
		}
		else
		{
			CameraView = static_cast<ECameraView>(FMath::Clamp(FMath::RoundToInt(Value) - 1, 0, int32(ECameraView::Count) - 1));
		}
		bCameraSnap = true;
		bDevCamera = false;
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlviewphase="), Value))
	{
		// 94.12: -wlviewphase=<s> starts the dynamic camera <s> seconds into its sequence, so two clips with
		// the director do not both open on the glide
		if (CameraView == ECameraView::Dynamic && Value > 0.f)
		{
			CameraDirector.Skip(Value);
			UE_LOG(LogTemp, Display, TEXT("WL Dev: camera phase %.1f s, shot %d at %.1f s"), Value,
				int32(CameraDirector.Shot()), CameraDirector.Clock);
		}
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlviewarm="), Value))
	{
		// 54.13: -wlviewarm=480 moves the view of -wlview back to 480 cm, offset and field of view as they
		// are: e.g. the side view of the workout clip, so the workout panel does not cover the rider's head
		DevViewArm = FMath::Max(Value, 0.f); // 0 and below is off: the view keeps its own arm
		if (DevViewArm > 0.f)
		{
			UE_LOG(LogTemp, Display, TEXT("WL Dev: view arm %.0f cm"), DevViewArm);
		}
	}
	FString RouteArg;
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlroute="), RouteArg)) // before wlstartkm, which then starts on this route
	{
		// 72.6: a number is the route's place in the route menu (1 = the lap), a name its first word — names
		// with spaces cannot be passed whole, and two routes sharing a first word give the first of them
		int32 RouteIndex = FMath::RoundToInt(FCString::Atof(*RouteArg)) - 1;
		if (RouteArg.Len() > 0 && !FChar::IsDigit(RouteArg[0]) && Road)
		{
			RouteIndex = INDEX_NONE;
			for (int32 i = 0; i < Road->GetRoutes().Num() && RouteIndex < 0; ++i)
			{
				if (Road->GetRoutes()[i].Name.StartsWith(RouteArg, ESearchCase::IgnoreCase))
				{
					RouteIndex = i;
				}
			}
		}
		if (!Road || !Road->GetRoutes().IsValidIndex(RouteIndex))
		{
			// A video of the wrong route would cost a whole run, so it stops here instead of recording the lap
			UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlroute=%s is no route of this world"), *RouteArg);
			if ((FParse::Value(Cmd, TEXT("wlshots="), Value) && Value > 0.f) || (FParse::Value(Cmd, TEXT("wlshotsm="), Value) && Value > 0.f))
			{
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: route video aborted, the route does not exist"));
				FPlatformMisc::RequestExit(false);
			}
			RouteIndex = 0;
		}
		SetRoute(RouteIndex);
		SpeedMps = LastWatts > 0.f ? 9.f : 0.f;
		UE_LOG(LogTemp, Display, TEXT("WL Dev: route %d"), RouteIndex + 1);
	}
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlstartkm="), Value))
	{
		if (Road)
		{
			LeadInIndex = INDEX_NONE; // straight onto the lap, not along the lead-in
			Road->LocateOnDefaultRoute(Value * 100000.f, CurrentEdge, EdgeDistanceCm);
			RouteEdgeIndex = Road->GetDefaultRoute().IndexOfByKey(CurrentEdge); // 104.5: the list goes on from here
			ResetSegments(); // the jump is not a pass through a mark
			UE_LOG(LogTemp, Display, TEXT("WL Dev: jump to km %.2f (edge %d)"), Value, CurrentEdge);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlstartkm without a road"));
		}
		SpeedMps = LastWatts > 0.f ? 9.f : 0.f;
	}
	// Demo: -wlspeed=<m/s> sets the speed after the start jump. The jump alone starts at 9 m/s as soon as a
	// power is set, which is too fast for a clip that has to show a U-turn (turning needs ~13 km/h or less)
	float StartSpeed = 0.f;
	if (DevShotTime == DeltaSeconds && FParse::Value(Cmd, TEXT("wlspeed="), StartSpeed))
	{
		SpeedMps = FMath::Max(StartSpeed, 0.f);
		UE_LOG(LogTemp, Display, TEXT("WL Dev: start speed %.1f m/s"), SpeedMps);
	}
	// 72.6: -wlshots=<s> rides the route as a video: a screenshot with the HUD every s seconds of ride time,
	// ending with the lap, because the next one would only repeat the first. Scripts/make_route_video.sh
	// joins the frames into one film.
	if (!IsRouteMovie() && DevShotTime == DeltaSeconds
		&& ((FParse::Value(Cmd, TEXT("wlshotsm="), Value) && Value > 0.f) || (FParse::Value(Cmd, TEXT("wlshots="), Value) && Value > 0.f)))
	{
		// wlshotsm= wins when both are given: one frame every Value metres of ridden distance
		float Metres = 0.f;
		if (FParse::Value(Cmd, TEXT("wlshotsm="), Metres) && Metres > 0.f)
		{
			MovieEveryCm = FMath::Max(Metres, 0.1f) * 100.f;
			MovieShotAtCm = 0.f; // the first frame on the start line
		}
		else
		{
			MovieShotEvery = FMath::Max(Value, 0.05f);
			MovieShotAt = MovieShotEvery;
		}
		MoviePrevCm = GetLapPositionCm();
		if (!FParse::Value(Cmd, TEXT("wlmoviedir="), MovieDir) || MovieDir.IsEmpty())
		{
			MovieDir = FPaths::ProjectSavedDir() / TEXT("Video");
		}
		// The screenshot writer does not create the folder, and a missing folder drops the frames without a word
		IFileManager::Get().MakeDirectory(*MovieDir, true);
		if (MovieEveryCm > 0.f)
		{
			UE_LOG(LogTemp, Display, TEXT("WL Dev: route video, a frame every %.1f m into %s"), MovieEveryCm / 100.f, *MovieDir);
		}
		else
		{
			UE_LOG(LogTemp, Display, TEXT("WL Dev: route video, a frame every %.2f s into %s"), MovieShotEvery, *MovieDir);
		}
	}
	if (IsRouteMovie())
	{
		bool bShoot = false;
		if (MovieEveryCm > 0.f)
		{
			// One screenshot per rendered frame at most: when a step rides past more than one mark, the marks in
			// between are dropped (said once in the log) and the next one is the first ahead of the rider
			if (MovieQuitAt < 0.f && MovieRiddenCm >= MovieShotAtCm)
			{
				bShoot = true;
				MovieShotAtCm += MovieEveryCm;
				if (MovieRiddenCm >= MovieShotAtCm)
				{
					if (!bMovieFramesSkipped)
					{
						UE_LOG(LogTemp, Warning, TEXT("WL Dev: route video rides %.1f m per rendered frame, more than the %.1f m spacing; frames are dropped (raise --step or the spacing)"),
							SpeedMps * DeltaSeconds, MovieEveryCm / 100.f);
						bMovieFramesSkipped = true;
					}
					MovieShotAtCm += FMath::FloorToFloat((MovieRiddenCm - MovieShotAtCm) / MovieEveryCm + 1.f) * MovieEveryCm;
				}
			}
			MovieRiddenCm += SpeedMps * 100.f * DeltaSeconds;
		}
		else if (MovieQuitAt < 0.f && DevShotTime >= MovieShotAt)
		{
			bShoot = true;
			MovieShotAt += MovieShotEvery;
		}
		if (bShoot)
		{
			// With the UI, like -wlshot, but JPEG: the PNG write blocks the game thread for seconds at 4K, and
			// the video encode recompresses the picture anyway
			FScreenshotRequest::RequestScreenshot(
				FString::Printf(TEXT("%s/frame-%05d.jpg"), *MovieDir, MovieShotIndex++), true, /*bAddFilenameSuffix*/ false);
		}
		const float LapCm = GetLapPositionCm();
		if (MovieQuitAt < 0.f && Road && Road->GetRoutes().IsValidIndex(Road->GetActiveRoute()))
		{
			// The end of the whole course, not of the first lap: the last lap of a multi-lap route. A
			// point-to-point course ends in TickBadges, where the finish gate is reported
			const FWLRoute& Route = Road->GetRoutes()[Road->GetActiveRoute()];
			if (WLCrossedLapMark(MoviePrevCm, LapCm, 0.f, Road->GetNetwork().RouteLengthM(Road->GetDefaultRoute()) * 100.f)
				&& WLCountedLap(Route.Laps, MovieLapsDone))
			{
				MovieQuitAt = DevShotTime + 2.f; // the last frame is written before the exit, as with -wlshot
				UE_LOG(LogTemp, Display, TEXT("WL Dev: route video complete at %.1f s"), DevShotTime);
			}
		}
		MoviePrevCm = LapCm;
		if (MovieQuitAt >= 0.f && DevShotTime >= MovieQuitAt)
		{
			FPlatformMisc::RequestExit(false);
		}
	}
	// 54.11: -wllane=<m> swings the bike into another lane one second before the screenshot, so the yaw a
	// lane change gives is on the picture. Needs -wlshot for the time; repeated each frame, same target.
	// 54.13: -wllaneat=<s> sets the lane at that game time instead, and -wllane=<from>,<to> holds <from> before
	// it — the online clip starts the rider in the right lane and swerves him left to pass there.
	float DevShot = 0.f, DevLaneAt = -1.f;
	FString DevLaneArg;
	if (FParse::Value(Cmd, TEXT("wllane="), DevLaneArg, /*bShouldStopOnSeparator*/ false)
		&& FParse::Value(Cmd, TEXT("wlshot="), DevShot))
	{
		FParse::Value(Cmd, TEXT("wllaneat="), DevLaneAt);
		TArray<FString> Lanes;
		DevLaneArg.ParseIntoArray(Lanes, TEXT(","), /*InCullEmpty*/ true);
		const bool bSet = DevShotTime >= (DevLaneAt >= 0.f ? DevLaneAt : DevShot - 1.f);
		const float Wanted = Lanes.Num() > 1 ? FCString::Atof(*Lanes[bSet ? 1 : 0]) : FCString::Atof(*DevLaneArg);
		const float Target = FMath::Clamp(Wanted, -MaxLaneOffsetM(), MaxLaneOffsetM());
		if (LaneTargetM != Target)
		{
			// The time, not only the lane: the video script checks that the second lane comes at -wllaneat,
			// and without the time a broken -wllaneat would just fall back to one second before the shot
			UE_LOG(LogTemp, Display, TEXT("WL Dev: lane target %.2f m at %.1f s"), Target, DevShotTime);
		}
		LaneTargetM = Target;
	}
	// 56.2: -wlfakeconnectat=<s>: the demo devices of -wlfakedevices connect at that game time, so the device
	// clip shows the cards turning green; logged with the time for the video script's check list
	if (float FakeAt = -1.f; !bFakeConnected && FParse::Value(Cmd, TEXT("wlfakeconnectat="), FakeAt) && DevShotTime >= FakeAt)
	{
		bFakeConnected = true;
		if (WLBle::SetFakeConnected(true)) // without -wlfakedevices no log, so the video check fails the clip
		{
			UE_LOG(LogTemp, Display, TEXT("WL Dev: fake devices connected at %.1f s"), DevShotTime);
		}
	}
	// 35.1: -wlperf=60 writes one line per minute — frame rate, thread times, memory and object count. A ride
	// that gets slower has to show that in numbers, not only in the feeling after an hour; without the flag
	// nothing is counted here.
	float PerfEvery = 0.f;
	if (FParse::Value(Cmd, TEXT("wlperf="), PerfEvery) && PerfEvery > 0.f)
	{
		// 54.8: a minute's mean hides the stutter a ride shows after 40 minutes. The peak frame and every frame
		// over 100 ms (what reads as a stall) are counted and logged with their game time.
		// The wall clock, not DeltaSeconds: the world time stops at MaxUndilatedFrameTime (0.4 s), so a two
		// second stall would be reported as 400 ms. The first frame of the run falls back to DeltaSeconds.
		const double Wall = FPlatformTime::Seconds();
		const float FrameMs = PerfLastWall > 0.0 ? float((Wall - PerfLastWall) * 1000.0) : DeltaSeconds * 1000.f;
		PerfLastWall = Wall;
		PerfPeakMs = FMath::Max(PerfPeakMs, FrameMs);
		if (FrameMs > 100.f)
		{
			++PerfHitches;
			// Who stalls: a game-thread stall has a small game time and no render wait, a content stall shows
			// up as a long render or RHI frame
			UE_LOG(LogTemp, Warning, TEXT("WL hitch %.0f ms at %.1f min  game %.0f ms  render %.0f ms  RHI %.0f ms  GPU %.0f ms"),
				FrameMs, DevShotTime / 60.f, FPlatformTime::ToMilliseconds(GGameThreadTime),
				FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(GRHIThreadTime),
				FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
		}
		++PerfFrames;
		PerfMs[0] += FPlatformTime::ToMilliseconds(GGameThreadTime);
		PerfMs[1] += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		PerfMs[2] += FPlatformTime::ToMilliseconds(GRHIThreadTime);
		PerfMs[3] += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		PerfMs[4] += PoseMs;
		PerfTime += FrameMs / 1000.f; // real time, so the frame rate does not flatter a ride with stalls
		if (PerfTime >= PerfEvery)
		{
			const double N = FMath::Max(PerfFrames, 1);
			const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
			UE_LOG(LogTemp, Display, TEXT("WL perf %.1f fps  game %.1f ms  render %.1f ms  RHI %.1f ms  GPU %.1f ms  pose %.2f ms  peak %.0f ms  hitches %d  memory %d MB  %d objects"),
				PerfFrames / PerfTime, PerfMs[0] / N, PerfMs[1] / N, PerfMs[2] / N, PerfMs[3] / N, PerfMs[4] / N,
				PerfPeakMs, PerfHitches,
				int32(Memory.UsedPhysical / (1024 * 1024)), GUObjectArray.GetObjectArrayNumMinusAvailable());
			PerfFrames = 0;
			PerfTime = 0.f;
			PerfPeakMs = 0.f;
			PerfHitches = 0;
			FMemory::Memzero(PerfMs, sizeof(PerfMs));
		}
	}
	float ShotAt = 0.f;
	if (!FParse::Value(Cmd, TEXT("wlshot="), ShotAt))
	{
		return;
	}
	// 51.3: -wlcampan=7,1,8: from view 7 (drone) to view 1 (behind) in 8 s, ending at the screenshot.
	// The clip keeps the last seconds before -wlshot, so the pan fills exactly the kept window.
	if (DevShotTime == DeltaSeconds && !bCamPan)
	{
		FString Pan;
		// false: by default a comma ends the value, and the value is a comma list
		if (FParse::Value(Cmd, TEXT("wlcampan="), Pan, false))
		{
			TArray<FString> PanParts;
			Pan.ParseIntoArray(PanParts, TEXT(","), true);
			// 54.13: <from>,<to>,<s>[,<to>,<s>...] — every further pair is one more leg of the pan
			if (PanParts.Num() >= 3 && PanParts.Num() % 2 == 1)
			{
				CamPanLegs.Reset();
				for (int32 i = 0; i + 2 < PanParts.Num(); i += 2)
				{
					FCamPanLeg Leg;
					Leg.From = i == 0
						? FMath::Clamp(FCString::Atoi(*PanParts[0]) - 1, 0, int32(ECameraView::Count) - 1)
						: CamPanLegs.Last().To;
					Leg.To = FMath::Clamp(FCString::Atoi(*PanParts[i + 1]) - 1, 0, int32(ECameraView::Count) - 1);
					Leg.Seconds = FMath::Max(FCString::Atof(*PanParts[i + 2]), 0.1f);
					CamPanLegs.Add(Leg);
				}
				float Total = 0.f;
				for (const FCamPanLeg& Leg : CamPanLegs)
				{
					Total += Leg.Seconds;
				}
				if (ShotAt > 0.f && Total > ShotAt)
				{
					// A pan longer than the run would end the clip in the middle of the movement
					UE_LOG(LogTemp, Warning, TEXT("WL Dev: camera pan %.1f s is longer than the %.1f s until the shot, shortened"), Total, ShotAt);
					for (FCamPanLeg& Leg : CamPanLegs)
					{
						Leg.Seconds *= ShotAt / Total;
					}
					Total = ShotAt;
				}
				CamPanStart = FMath::Max(ShotAt - Total, 0.f);
				// The rider hiding and the HUD chip follow the view from the start, not only after the pan
				CameraView = static_cast<ECameraView>(CamPanLegs[0].From);
				bCamPan = true;
				bCameraAuto = false; // 54.1: a pan is a view picked by hand, the automatic camera ends
				bDevCamera = false;
				FString Legs;
				for (const FCamPanLeg& Leg : CamPanLegs)
				{
					Legs += FString::Printf(TEXT("%s%d -> %d in %.1f s"), Legs.IsEmpty() ? TEXT("") : TEXT(", "),
						Leg.From + 1, Leg.To + 1, Leg.Seconds);
				}
				UE_LOG(LogTemp, Display, TEXT("WL Dev: camera pan %s, ending at %.1f s"), *Legs, ShotAt);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlcampan needs <from>,<to>,<s>[,<to>,<s>...]"));
			}
		}
	}
	// Demo: -wlorbit=<s>: one full circle around the rider in <s> seconds, ending behind at the screenshot
	if (DevShotTime == DeltaSeconds)
	{
		float Orbit;
		if (FParse::Value(Cmd, TEXT("wlorbit="), Orbit))
		{
			if (bCamPan || FParse::Param(Cmd, TEXT("wlgarage")))
			{
				// One camera script per run: the garage stands still and the pan is already set
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlorbit ignored, another camera script is set"));
			}
			else
			{
				CamOrbitSeconds = FMath::Max(Orbit, 0.1f);
				if (ShotAt > 0.f && CamOrbitSeconds > ShotAt)
				{
					UE_LOG(LogTemp, Warning, TEXT("WL Dev: camera orbit %.1f s is longer than the %.1f s until the shot, shortened"), CamOrbitSeconds, ShotAt);
					CamOrbitSeconds = ShotAt;
				}
				CamOrbitStart = FMath::Max(ShotAt - CamOrbitSeconds, 0.f);
				bCamOrbit = true;
				bCameraAuto = false;
				bDevCamera = false;
				UE_LOG(LogTemp, Display, TEXT("WL Dev: camera orbit in %.1f s, ending at %.1f s"), CamOrbitSeconds, ShotAt);
			}
		}
		// Demo: -wlviewsteps=1,2,3: one camera view after another over the kept clip window. Unlike the
		// pan it cuts from view to view instead of driving the camera through the riders — the pan left
		// zoom artifacts in the Stelvio clip (82.6)
		FString ViewList;
		if (FParse::Value(Cmd, TEXT("wlviewsteps="), ViewList, false))
		{
			if (bCamPan || bCamOrbit || FParse::Param(Cmd, TEXT("wlgarage")))
			{
				// One camera script per run: the garage stands still and another script already moves it
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlviewsteps ignored, another camera script is set"));
			}
			else
			{
				ViewSteps.Reset();
				TArray<FString> ViewParts;
				ViewList.ParseIntoArray(ViewParts, TEXT(","), true);
				for (const FString& Part : ViewParts)
				{
					ViewSteps.Add(FMath::Clamp(FCString::Atoi(*Part), 1, int32(ECameraView::Count)));
				}
				FParse::Value(Cmd, TEXT("wlviewshow="), ViewShow);
				ViewShow = FMath::Max(ViewShow, 0.1f);
				if (ShotAt > 0.f && ViewShow > ShotAt)
				{
					// The window cannot open before the run: the first views would be missing from the clip
					UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlviewsteps: -wlviewshow %.1f s is longer than the %.1f s until the shot, shortened"), ViewShow, ShotAt);
					ViewShow = ShotAt;
				}
				ViewStepShown = INDEX_NONE; // the first view is set when the window opens
			}
		}
		// Demo: -wlgaragesteps=id,id,...: one piece of gear after another over the kept clip window
		FString Steps;
		if (FParse::Value(Cmd, TEXT("wlgaragesteps="), Steps, false))
		{
			Steps.ParseIntoArray(GarageSteps, TEXT(","), true);
			FParse::Value(Cmd, TEXT("wlgarageshow="), GarageShow);
			GarageShow = FMath::Max(GarageShow, 0.1f);
			if (ShotAt > 0.f && GarageShow > ShotAt)
			{
				// The window cannot open before the run: the first steps would be missing from the clip
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlgarageshow %.1f s is longer than the %.1f s until the shot, shortened"), GarageShow, ShotAt);
				GarageShow = ShotAt;
			}
			GarageStepShown = INDEX_NONE; // the first step is put on when the window opens
		}
		// Demo: -wlmenusteps=devices,mode,worlds,routes,settings0,...: one page after another over the kept
		// clip window, so the clip walks the start flow or the settings once
		FString Pages;
		if (FParse::Value(Cmd, TEXT("wlmenusteps="), Pages, false))
		{
			Pages.ParseIntoArray(MenuSteps, TEXT(","), true);
			FParse::Value(Cmd, TEXT("wlmenushow="), MenuShow);
			MenuShow = FMath::Max(MenuShow, 0.1f);
			if (ShotAt > 0.f && MenuShow > ShotAt)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlmenusteps: -wlmenushow %.1f s is longer than the %.1f s until the shot, shortened"), MenuShow, ShotAt);
				MenuShow = ShotAt;
			}
			if (ShotAt <= 0.f)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlmenusteps: needs -wlshot, no page is opened"));
			}
			MenuStepShown = INDEX_NONE; // the first page is opened when the window opens
		}
	}
	// The steps run over the last GarageShow seconds, evenly spread, so the clip shows each piece equally long
	if (GarageSteps.Num() > 0 && ShotAt > 0.f && DevShotTime >= ShotAt - GarageShow)
	{
		const int32 Step = FMath::Clamp(int32((DevShotTime - (ShotAt - GarageShow)) / (GarageShow / GarageSteps.Num())),
			0, GarageSteps.Num() - 1);
		if (Step != GarageStepShown)
		{
			GarageStepShown = Step;
			// Only what the rider wears: a frame or a jersey; anything else would pass unnoticed
			const FWLGearItem* Item = WLGear::Find(GarageSteps[Step]);
			const bool bBike = Item && Item->Slot == EWLGearSlot::Frame;
			const bool bKit = Item && Item->Slot == EWLGearSlot::Jersey;
			if (bBike || bKit)
			{
				if (bBike)
				{
					UWLProfile::Get().EquippedBike = Item->Id;
					ReloadBikeMeshes();
				}
				else
				{
					UWLProfile::Get().EquippedKit = Item->Id;
				}
				RefreshRider();
				UE_LOG(LogTemp, Display, TEXT("WL Dev: garage step %d: %s"), Step + 1, *GarageSteps[Step]);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlgaragesteps: %s is no frame and no jersey"), *GarageSteps[Step]);
			}
		}
	}
	// The pages are spread the same way, so the clip shows each of them equally long
	if (MenuSteps.Num() > 0 && ShotAt > 0.f && DevShotTime >= ShotAt - MenuShow)
	{
		const int32 Step = FMath::Clamp(int32((DevShotTime - (ShotAt - MenuShow)) / (MenuShow / MenuSteps.Num())),
			0, MenuSteps.Num() - 1);
		if (Step != MenuStepShown)
		{
			MenuStepShown = Step;
			APlayerController* PC = Cast<APlayerController>(GetController());
			AWLHud* Hud = PC ? Cast<AWLHud>(PC->GetHUD()) : nullptr;
			if (!Hud)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlmenusteps: the HUD is not there yet, step %d skipped"), Step + 1);
			}
			else if (Hud->DevMenuStep(MenuSteps[Step]))
			{
				UE_LOG(LogTemp, Display, TEXT("WL Dev: menu step %d: %s"), Step + 1, *MenuSteps[Step]);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("WL Dev: -wlmenusteps: %s is no page of the start flow, no settings tab and no gear:<frame|jersey id>"), *MenuSteps[Step]);
			}
		}
	}
	// The frame right after a cut gets its motion blur back; -1 is the game's own setting (as ExitPhoto)
	if (ViewStepBlurFrames > 0 && --ViewStepBlurFrames == 0)
	{
		if (IConsoleVariable* Amount = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
		{
			Amount->Set(-1.f, ECVF_SetByCode);
		}
	}
	// The views are spread the same way, so the clip shows each of them equally long
	if (ViewSteps.Num() > 0 && ShotAt > 0.f && DevShotTime >= ShotAt - ViewShow)
	{
		const int32 Step = FMath::Clamp(int32((DevShotTime - (ShotAt - ViewShow)) / (ViewShow / ViewSteps.Num())),
			0, ViewSteps.Num() - 1);
		if (Step != ViewStepShown)
		{
			ViewStepShown = Step;
			CameraView = static_cast<ECameraView>(ViewSteps[Step] - 1);
			bCameraSnap = true; // a cut, not a ride: the switch itself is what the clip shows
			bCameraAuto = false;
			bDevCamera = false;
			// A cut teleports the camera; with motion blur on, that one frame smears over the whole picture.
			// Three frames: the render thread runs a frame behind the game thread, so a one-frame switch
			// would be back on before the cut frame is drawn
			if (IConsoleVariable* Amount = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
			{
				Amount->Set(0.f, ECVF_SetByCode);
				ViewStepBlurFrames = 3;
			}
			UE_LOG(LogTemp, Display, TEXT("WL Dev: view step %d: %d"), Step + 1, ViewSteps[Step]);
		}
	}
	// 108: -wlrecordaudio=12 writes the last 12 s before the shot as Saved/BouncedWavFiles/<world>.wav, with
	// -DeterministicAudio instead of -nosound without touching the speakers. That renderer drops every sound with a
	// direction, so the places need the real device; -benchmark has no sound at all
	if (float Record = 0.f; FParse::Value(Cmd, TEXT("wlrecordaudio="), Record) && Record > 0.f)
	{
		const float From = FMath::Max(ShotAt - Record, 0.1f); // not 0, the first frame is already past it
		if (DevShotTime >= From && DevShotTime - DeltaSeconds < From)
		{
			UAudioMixerBlueprintLibrary::StartRecordingOutput(this, Record);
			UE_LOG(LogTemp, Display, TEXT("WL Dev: recording %.0f s of sound"), Record);
		}
		if (DevShotTime >= ShotAt && DevShotTime - DeltaSeconds < ShotAt)
		{
			UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, MapName, FString());
		}
	}
	// Frame rate and thread times (like "stat unit") of the last 5 s before the screenshot, for comparing detail levels
	if (DevShotTime > ShotAt - 5.f && DevShotTime <= ShotAt)
	{
		++DevShotFrames;
		DevShotMs[0] += FPlatformTime::ToMilliseconds(GGameThreadTime);
		DevShotMs[1] += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		DevShotMs[2] += FPlatformTime::ToMilliseconds(GRHIThreadTime);
		DevShotMs[3] += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		DevShotMs[4] += PoseMs;
		DevFrameMs.Add(DeltaSeconds * 1000.f);
	}
	if (DevShotTime >= ShotAt && DevShotTime - DeltaSeconds < ShotAt)
	{
		if (FParse::Param(Cmd, TEXT("wlpostcard")) || FParse::Param(Cmd, TEXT("wlnohud")))
		{
			// 55.1: the postcard renders at 4K whatever the window, and never with the UI
			// HighResShot is a command of the viewport client, the engine's own Exec does not know it
			if (APlayerController* ShotPC = Cast<APlayerController>(GetController()))
			{
				ShotPC->ConsoleCommand(TEXT("HighResShot 3840x2160"));
			}
		}
		else
		{
			FScreenshotRequest::RequestScreenshot(true); // with UI: the HUD is UMG and sits above the game image
		}
		// 76.1: where the shot really stands — a jump can land somewhere else while the world is still building,
		// and then the picture is of another place than the km it was asked for. On a lead-in the lap has not
		// begun, so the course's kilometre (counted from the lead-in's start) stands in its place
		const float LapCm = GetLapPositionCm();
		UE_LOG(LogTemp, Display, TEXT("WL Dev: shot at %.3f km (edge %d), grade %.1f %%, %.1f km/h"),
			(LapCm >= 0.f ? LapCm : GetCoursePositionCm()) / 100000.f, CurrentEdge, GetGradePercent(), GetSpeedKmh());
		const double N = FMath::Max(DevShotFrames, 1);
		const double Fps = N / FMath::Min(5.f, ShotAt);
		UE_LOG(LogTemp, Display, TEXT("WL fps %.1f (detail level %d)  game %.1f ms  render %.1f ms  RHI %.1f ms  GPU %.1f ms  pose %.2f ms"),
			Fps, WLDetail::Get(), DevShotMs[0] / N, DevShotMs[1] / N, DevShotMs[2] / N, DevShotMs[3] / N, DevShotMs[4] / N);
		// 38.1: a 5-s mean hides stutter; p99, the worst frame and hitches (> 2x median) show it
		if (!DevFrameMs.IsEmpty())
		{
			DevFrameMs.Sort();
			const float Median = DevFrameMs[DevFrameMs.Num() / 2];
			const float P99 = DevFrameMs[FMath::Min(DevFrameMs.Num() - 1, FMath::FloorToInt32(DevFrameMs.Num() * 0.99f))];
			const int32 Hitches = Algo::CountIf(DevFrameMs, [Median](float Ms) { return Ms > 2.f * Median; });
			UE_LOG(LogTemp, Display, TEXT("WL frames: median %.1f ms  p99 %.1f ms  max %.1f ms  hitches %d"), Median, P99, DevFrameMs.Last(), Hitches);
		}
		// 21.3: what all riders submit in this frame, for the many-riders measurement
		LogRiderDrawStats();
		// 38.1: joint positions in bike space (cm), so a rewrite of the pose can be compared in numbers
		if (FParse::Param(Cmd, TEXT("wlposedump")) && RiderMesh->GetSkinnedAsset())
		{
			UE_LOG(LogTemp, Display, TEXT("WL stop: alpha %.2f, stand %d, crank %.0f deg"), StopClock.Stop, StandSide, FMath::RadiansToDegrees(CrankAngle));
			const FTransform& ToWorld = LeanPivot->GetComponentTransform();
			for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("spine_04"), TEXT("head"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("lowerarm_r"),
				TEXT("hand_r"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r") })
			{
				const FVector P = ToWorld.InverseTransformPosition(RiderMesh->GetBoneLocationByName(Bone, EBoneSpaces::WorldSpace));
				UE_LOG(LogTemp, Display, TEXT("WL posedump %s %.2f %.2f %.2f"), Bone, P.X, P.Y, P.Z);
			}
		}
		// Budget from 12.2: measurement runs should report a missed target frame rate in the log, not only when comparing by hand
		const int32 Budget = WLDetail::BudgetFps(WLDetail::Get());
		if (Fps < Budget)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL budget missed: %.1f fps, target %d fps (detail level %d)"), Fps, Budget, WLDetail::Get());
		}
		if (FParse::Param(Cmd, TEXT("wlprofile")))
		{
			GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); // GPU times per pass into the log
		}
	}
	if (DevShotTime >= ShotAt + 2.f)
	{
		FPlatformMisc::RequestExit(false);
	}
}
