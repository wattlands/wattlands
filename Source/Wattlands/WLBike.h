#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "WLHairpins.h"
#include "WLNet.h"
#include "WLBikeLight.h"
#include "WLCameraDirector.h"
#include "WLPhysics.h"
#include "WLPowerUp.h"
#include "WLPose.h"
#include "WLRoadNetwork.h" // 86.4: FWLLapGate, FWLSegmentClock
#include "WLBike.generated.h"

class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UPoseableMeshComponent;
class UPointLightComponent;
class USpotLightComponent;
class URectLightComponent;
class USpringArmComponent;
class UCameraComponent;
class USplineComponent;
class UWLPowerSource;
class UWLSynthComponent;
class UWLAmbienceComponent;
class UAudioComponent;
class UMaterialInstanceDynamic;
class UTextRenderComponent;
class USkeletalMesh;
class USkinnedAsset;
class AWLRoad;
struct FWLSegmentDef;
enum class EWLSegmentKind : uint8;

// Segment display for the HUD: running sprint/climb, else the lap, else nothing
struct FWLSegmentStatus
{
	FString Name;
	FLinearColor Color = FLinearColor::White;
	bool bRunning = false;
	float Elapsed = 0.f; // running: elapsed so far, finished: the last time
	float Best = -1.f;   // < 0 = no best time yet
	float Progress = 0.f; // 0 … 1 within the segment
};

UCLASS()
class AWLBike : public APawn
{
	GENERATED_BODY()

public:
	AWLBike();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	float GetWatts() const { return LastWatts; }
	float GetSpeedKmh() const { return SpeedMps * 3.6f; }
	float GetGradePercent() const { return GradePercent; }
	float GetDistanceKm() const { return DistanceM / 1000.f; }
	// 11.2: what this rider puts on the wire
	WLNet::FState NetState() const;
	float GetCadence() const { return LastCadence; }
	// 106.25: what the sensor reports, 0 = none (LastCadence falls back to 80 rpm while pushing, which is no
	// sign of pedalling for the ERG stop guard)
	float GetMeasuredCadence() const { return MeasuredCadence; }
	float GetWatts3s() const { return PowerAverage.Get(); }
	// FTP test: rebuild and evaluate the power curve from the test start
	void ResetPowerCurve() { PowerCurve = WLPhysics::FPowerCurve(); AnnouncedPowerBests.Reset(); }
	float GetBestPower(int32 Seconds) const { return PowerCurve.Best(Seconds); }
	float GetAveragePower() const { return PowerCurve.Average(); }
	// Seconds per power zone 1–6 since the start (index 0 unused); for the summary
	float GetZoneSeconds(int32 Zone) const { return ZoneSeconds[FMath::Clamp(Zone, 0, 6)]; }
	// Seconds per heart rate zone 1–5 since the start (index 0 unused); without a sensor everything stays 0
	float GetHeartZoneSeconds(int32 Zone) const { return HeartSeconds[FMath::Clamp(Zone, 0, 5)]; }
	// Best session time per segment kind in seconds (index = EWLSegmentKind), negative = none yet
	float GetSessionBest(int32 Kind) const { return SessionBests[FMath::Clamp(Kind, 0, 2)]; }
	float GetHeartRate() const; // 0 = no sensor
	float GetClimbedM() const { return ClimbedM; }
	// Position on the lap of the active route in cm; -1 on the lead-in or off the lap
	float GetLapPositionCm() const;
	// Position on the whole course (lead-in then lap) in cm; -1 off the route
	float GetCoursePositionCm() const;
	int32 GetGear() const; // 0 without a trainer
	bool IsTrainerActive() const;
	// Device choice in the pairing screen: from now on the bike rides over Bluetooth instead of the UDP bridge
	void UseBlePower();
	// Choice back to Automatic: ride over the UDP bridge again (except with -wlble)
	void UseUdpPower();
	bool IsSupertuck() const { return bSupertuck; }
	// ERG target for the trainer (workout), 0 = free simulation
	void SetTrainerErgWatts(float Watts);
	float PausedErgWatts = 0.f; // 111.1: last target sent while the menu pauses the ride
	// Lane choice: -1 left, +1 right; animated smoothly and clamped to the road
	void Steer(float Direction, float DeltaSeconds);
	// 86.2: steering by hand ("Lenken: Selbst" or -wlsteer, the player only): the bike holds its heading and
	// the bar input of this frame (-1..1) turns it; lane changes and the corner brake are off then
	bool UsesSelfSteer() const;
	// 86.3: a self-steered bike facing back down its edge. 86.4: also a relay rider whose heading says so
	bool RidesBackwards() const;
	// 104.5: the road runs against the riding direction on a reverse twin, like an oncoming rider
	bool RidesAgainstSpline() const;
	// 86.4: the bike faces its own heading (SteerState): the self-steered player, or a relay rider that steers itself
	bool FacesOwnHeading() const { return UsesSelfSteer() || (bRemote && SteerState.HeadingDeg != 0.f); }
	void SetSteerInput(float Input) { SteerInput = FMath::IsFinite(Input) ? FMath::Clamp(Input, -1.f, 1.f) : 0.f; }
	const AWLRoad* GetRoad() const { return Road; }
	// Spline the rider is currently on (main lap or side path)
	USplineComponent* GetCurrentSpline() const;
	float GetRouteDistanceCm() const; // distance along this spline
	// Junction ahead: distance to the node in m and side (+1 right, -1 left); false = none
	bool GetJunction(float& OutDistanceM, float& OutSide) const;
	void ChooseBranch(bool bTake) { bTakeBranch = bTake; }
	// Pick the world's route: places the rider at the start of its lead-in. 84.1: StartCm moves the start
	// point onto the lap (from WLStartPoints); the lead-in then does not apply
	void SetRoute(int32 Index, float StartCm = 0.f);
	// Re-read the rider profile (after a change in the main menu)
	void RefreshRider();
	// 20.1: a new frame in the garage loads its own model (LoadBikeMeshes) instead of keeping the old one
	void ReloadBikeMeshes();
	// 21.2: detail level (0 low, 1 mid, 2 high) for a camera distance; bots always ride low. The
	// current level widens the thresholds by a metre so a bike does not swap back and forth at the line.
	static int32 RiderLodForDistance(float DistanceM, bool bBot, int32 CurrentLevel);
	// Running segment time for the HUD; false = no segment on this route
	bool GetSegmentStatus(FWLSegmentStatus& Out) const;
	// Power-ups: collected at arches, activated with Space
	EWLPowerUp GetPowerUpHeld() const { return PowerUp; }
	EWLPowerUp GetPowerUpActive() const; // None when none is running or it has expired
	float GetPowerUpRemaining() const;

	// Bot riders (8.1): ride the road network on their own, with their own power and own draft
	void PrepareBot() { bBot = true; } // before FinishSpawning: the power sources check it in their BeginPlay
	// Pacer groups (8.2): pacers at fixed W/kg, group riders hold the gap via power
	void MakePacer(int32 GroupIndex, float Wkg);
	void JoinPacer(AWLBike* Leader, int32 Slot);
	// Group ride (8.5): leader at fixed W/kg who waits for the player; riders hold the gap via
	// GroupPaceFactor and pull back riders who dropped behind
	void MakeGroupLeader(float Wkg);
	void JoinGroupRide(AWLBike* Leader, int32 Slot);
	// Race (8.4): starting grid side by side at the line, attacks and final sprint
	void MakeRacer(int32 Index, float Wkg, float LaneM, float BackM = 0.f);
	// 21.3: a plain rider for the many-riders measurement (-wlriders): own spot on the lap, no role
	void MakeCrowdRider(int32 Index, float Wkg, float StartCm, float LaneM);
	// 75.1: oncoming rider: rides the lap the other way round on the other lane, so it meets the player
	// head on instead of following it; StartLapCm is its spot on the lap, counted down every frame
	void MakeOncoming(int32 Index, float Wkg, float StartLapCm);
	// 11.2: a rider from the relay (multiplayer). No physics, no power model: the network says where it is.
	// PrepareRemote before FinishSpawning, ApplyRemoteProfile once its name and look are known.
	void PrepareRemote() { bBot = true; bRemote = true; }
	void ApplyRemoteProfile(const WLNet::FRiderInfo& In);
	void SetRemoteState(const WLNet::FState& In) { RemoteState = In; bHasRemoteState = true; }
	bool IsRemote() const { return bRemote; }
	// Weight of that rider, for W/kg in the list of riders nearby
	float GetRemoteWeightKg() const { return RemoteWeightKg; }
	void LineUp(float LaneM, float BackM = 0.f); // to the start of the lap, without pedaling
	void StartRaceProgress(); // reset distance and clock for this race
	bool IsBot() const { return bBot; }
	bool IsPacer() const { return bPacer; }
	bool IsOncoming() const { return bOncoming; }
	// 50.1: group ride leader or follower, for the mode of the HUD elements
	bool IsGroupLeader() const { return bGroupLeader; }
	bool IsGroupRider() const { return bGroupRider; }
	bool IsRacer() const { return bRacer; }
	bool IsRaceDone() const { return bRaceDone; }
	// 86.4: progress along the course, not the odometer: circling or riding back gains nothing
	float GetRaceProgressM() const { return CourseM - RaceStartM; }
	float GetRaceRemainingM() const;
	const FString& GetRiderName() const { return BotName; }
	float GetBotWkg() const { return BotWkg; }
	static const TArray<TWeakObjectPtr<AWLBike>>& AllBikes();

	// Camera views (keys 1–8, key 9 = automatic), smoothly followed. 85.1: Dynamic is the director of
	// WLCameraDirector.h, a camera that keeps moving
	enum class ECameraView : uint8 { Behind, Near, Head, Side, Front, Bird, Drone, Dynamic, Count };
	// 54.1: the automatic camera changes the view once a minute and walks through all of them
	static constexpr float CameraAutoSeconds = 60.f;
	static int32 NextCameraViewIndex(int32 View) { return (View + 1) % int32(ECameraView::Count); }
	// One tick of the automatic camera: the clock runs on, and the view that shows after the tick comes back
	static int32 StepCameraAuto(int32 View, float& Clock, float DeltaSeconds)
	{
		Clock += DeltaSeconds;
		if (Clock < CameraAutoSeconds)
		{
			return View;
		}
		Clock = FMath::Fmod(Clock, CameraAutoSeconds);
		return NextCameraViewIndex(View);
	}
	// 36.1: what the ride keys do; the keys themselves are a table in AWLHud::RideActions()
	void SetCameraView(int32 View)
	{
		bCamPan = false;
		bCamOrbit = false;
		bCameraAuto = false;
		const ECameraView Next = static_cast<ECameraView>(FMath::Clamp(View, 0, static_cast<int32>(ECameraView::Count) - 1));
		if (Next == ECameraView::Dynamic && CameraView != ECameraView::Dynamic)
		{
			CameraDirector = WLCamera::FDirector(); // 85.1: picked by hand, the dynamic camera starts on its first shot
		}
		CameraView = Next;
	}
	void NextCameraView() { SetCameraView(NextCameraViewIndex(int32(CameraView))); }
	// The "automatic" row of the camera dropup: from here on the view follows the clock, it keeps the one shown
	void SetCameraAuto() { bCamPan = false; bCamOrbit = false; bCameraAuto = true; CameraAutoClock = 0.f; }
	bool IsCameraAuto() const { return bCameraAuto; }
	int32 GetCameraView() const { return static_cast<int32>(CameraView); } // 36.3: the camera chip shows the view
	int32 GetCurrentEdge() const { return CurrentEdge; } // 106.5: the problem report names the road edge
	// 106.5: the ride camera as it stands now (the '#' report) and the problem view (-wlproblem=<file>): the
	// saved pose and camera stand still, so the same picture comes back
	void CaptureCamera(FVector& Location, FRotator& Rotation, float& Fov) const;
	void ApplyProblem(const FVector& Location, const FRotator& Rotation, const FVector& CameraLocation,
		const FRotator& CameraRotation, float Fov, int32 View);
	bool IsProblemView() const { return bProblemView; }
	void ShiftGear(int32 Direction);
	void UsePowerUp() { ActivatePowerUp(); }
	// 0 thumb up, 1 wave, 2 elbow, 3 victory, 4 point
	void DoGesture(int32 Index) { StartGesture(static_cast<EWLGesture>(FMath::Clamp(Index, 0, WLPose::ActionCount - 1) + 1)); }
	bool IsGestureRunning() const { return Gesture != EWLGesture::None; }
	// 38.10: keys T and X, and the gesture chip's last two rows
	void DoDrink() { StartActivity(WLPose::EActivity::Drink); }
	void DoShake() { StartActivity(WLPose::EActivity::Shake); }
	bool IsActivityRunning() const { return Activity != WLPose::EActivity::None; }
	// 38.6: the hand position (key L and its chip): hoods -> tops -> drops, or base bar <-> aero on a time
	// trial bike. The choice holds for a few minutes against the automatic schedule
	void CycleGrip();
	int32 GetGripPose() const { return Grip.Pose; }
	bool HasGripChoice() const { return WLPose::PoseCount(*Fit) > 1; } // road and time trial bikes (38.6)
	WLBikeContacts::EGripPose GetGripKind() const { return WLPose::GripKind(*Fit); }
	void EnterPhotoMode(APlayerController* PC) { EnterPhoto(PC); }
	bool InPhotoMode() const { return bPhotoMode; } // the HUD hides itself for this
	// 11.4: the HUD shows the typed line under the chat
	bool IsTypingChat() const { return bChatTyping; }
	const FString& GetChatDraft() const { return ChatDraft; }
	// 54.11: the axes of the road, without the steering yaw. Gaps and lanes are measured in the road's frame,
	// not the body's — a 12° lane change would shift every gap by a metre at five metres' distance
	FVector RoadForward() const
	{
		return GetActorForwardVector().RotateAngleAxis(-LaneYawDeg, FVector::UpVector);
	}
	FVector RoadRight() const
	{
		return GetActorRightVector().RotateAngleAxis(-LaneYawDeg, FVector::UpVector);
	}
	// 86.4: the road's axis the way the bike rides it: back down the road for a bike turned round
	FVector RideForward() const { return RidesBackwards() ? -RoadForward() : RoadForward(); }

protected:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Body;

	// Bike and rider lean together in corners, the camera stays level on the body
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> LeanPivot;

	// Front wheel, fork and handlebar turn around the steering axis
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> SteerPivot;

	// Wheels, roll with the speed (0 rear, 1 front)
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> WheelPivots[2];

	// 41.1: the model's crankset turns with the crank angle around the bottom bracket axle
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> CrankPivot;

	// Rider: the Blender figure from Scripts/make_rider_model.py (/Game/Rider); pose via WLPose in C++
	// instead of an animation blueprint
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPoseableMeshComponent> RiderMesh;

	// 29.1: fill light on the own face at detail level "Niedrig" only
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> FaceFill;

	// 100.1: key, fill and rim on lighting channel 1 on a rig at the bike's origin that turns with the boom, made
	// on first entering the garage; on only there, where the bike leaves channel 0 so the map's low sun (a warm
	// morning or evening) does not colour the preview
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> StudioRig;
	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<URectLightComponent>> StudioLights;
	bool bStudioLit = false;
	// 94.10: the direct-drive trainer that replaces the rear wheel while the devices page (EMenu::Pairing) frames
	// the bike, and everywhere with -wltrainer. No entry in Parts, those get the frame's tint material; the trainer
	// keeps its own.
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> TrainerMesh;
	TArray<TObjectPtr<UStaticMeshComponent>> TrainerHiddenParts; // the rear wheel parts ShowTrainer hid, for showing them again
	void ShowTrainer(bool bShow);
	bool bTrainerLoadTried = false; // a missing trainer is not looked for again every frame
	bool bTrainerForced = false;    // -wltrainer: the trainer stays on whatever the camera shows

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UWLPowerSource> KeyboardPower;

	// Power source for the ride; with -wlble or a power device choice it points to BlePower (FTMS),
	// otherwise to the UDP bridge (UdpPower)
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UWLPowerSource> TrainerPower;

	// The UDP bridge stays as a component even when TrainerPower points to BlePower
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UWLPowerSource> UdpPower;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UWLPowerSource> BlePower;

	// Ride on the right: distance from the road center in m
	UPROPERTY(EditAnywhere, Category = "Route")
	float LaneOffsetM = 2.f;

	// Target of the lane choice; LaneOffsetM follows it smoothly
	float LaneTargetM = 2.f;

	// 54.11: the angle the bike points at during a lane change (degrees, + = to the right). It comes from
	// the sideways motion, so it is 0 in a straight line, while standing and at the end of a change.
	float LaneYawDeg = 0.f;
	// The lane of the frame before; the difference is the sideways motion (set along with every placement
	// that jumps the lane, so a jump does not read as a turn)
	float LastLaneOffsetM = 2.f;

	// 86.2: heading relative to the road, lane and bar curvature of the self-steered bike (WLPhysics::SteerStep);
	// the bar input of the frame, and whether the bike scraped the kerb the frame before (log and rumble once)
	WLPhysics::FSteerState SteerState;
	float SteerInput = 0.f;
	bool bKerbContact = false;
	// 86.3: log a dead end once per edge and riding backwards once per run, not every frame or edge
	int32 LastDeadEndEdge = INDEX_NONE;
	bool bBackLogged = false;

private:
	UStaticMeshComponent* AddPart(const TCHAR* Name, UStaticMesh* Mesh, const FVector& Location, const FRotator& Rotation, const FVector& Scale, const FLinearColor& Color, USceneComponent* Parent);
	void FollowRoad();
	// 54.11: take the yaw of this frame from the sideways motion, smooth it and keep the front wheel on
	// the road. Called once per frame after LaneOffsetM changed (own rider, bots, remote riders)
	void UpdateLaneYaw(float DeltaSeconds);
	void AdvanceEdge();
	// 86.3: backwards onto the edge that ends where this one starts; false at a dead end (the rider stays)
	bool RetreatEdge();
	void StartRoute();
	// 23.9: lay and fade the tire tracks (player and bots alike); needs the surface of this frame
	void TickTracks(float DeltaSeconds, WLPhysics::ESurface Surface);
	float CurveLimitMps(WLPhysics::ESurface Surface) const; // 23.4: the surface's grip decides the corner speed
	FVector RouteTangentAt(float DistanceCm) const;
	// 20.3: colour and dot pattern of a catalog jersey; bots get theirs from WLGear::BotItem, group
	// riders copy their leader's
	void WearJerseyItem(const FString& Id);
	// 20.2: frame and wheels of a bot from the catalog, picked by its name (WLGear::BotItem); group
	// riders pass their slot seed so the riders behind one pacer do not ride the same bike
	void WearBotBike(const FString& Seed = FString());
	// 38.11: skin, helmet, glasses, shoes, build and posture of a bot from its seed (WLGear::BotLook);
	// group riders pass their slot along so the two behind a pacer do not look the same
	void ApplyBotLook(const FString& Seed);
	// 38.12: figure, hair and skin tone from the profile (garage), or from a bot's look
	void ApplyProfileLook();
	void SetRiderLook(uint8 Figure, uint8 Hairstyle, const FLinearColor& Skin, const FLinearColor& Hair);
	void PlaceBotAt(float StartCm, bool bOnLap = false); // place a bot at a spot on the lap (no lead-in)
	float SignedCurvature() const; // 1/m; left turn negative (UE: X forward, Y right)
	float MaxLaneOffsetM() const;
	void SetSupertuck(bool bNew) { bSupertuck = bNew; }
	void TickDevShot(float DeltaSeconds); // WLBikeDev.cpp, like LogRiderDrawStats
	// Tech debt #5: the parts of Tick
	void TickWorldKeys(APlayerController* PC, class AWLHud* Hud);
	void TickBotPower();
	bool TickPlayerPower(float DeltaSeconds);
	void TickPowerBests(float DeltaSeconds);
	void TickRaceFinish();
	void TickRideRecording();
	void TickKmRewards(float Travel);
	static inline uint64 PoseCycles = 0; // 38.1: cycles spent in UpdatePose by all riders since the player's last TickDevShot
	// 21.3: log the riders' draw calls and triangles for the many-riders measurement
	void LogRiderDrawStats();
	void TickCamera(float DeltaSeconds);
	void TickStudioLight(bool bGarage);
	float DraftFromOthers() const; // draft behind another rider, 1 = free
	void TickSegments(float DeltaSeconds);
	void TickHairpins(float LapCm); // 122
	void TickPowerUps(float LapCm, float LapLengthCm); // PrevLapCm is the position of the previous frame
	void TickBadges(); // check ridden routes and badges
	void ActivatePowerUp();
	void Message(const FString& Text, float Seconds = 6.f); // message in the HUD panel
	void ResetSegments(); // re-read the route's segments, best times from UWLRecords
	FString SegmentKey(const FWLSegmentDef& Segment) const;
	FString RouteKeySuffix() const; // 84.1: "" at the start gate, else the start point in metres
	// Jersey of this session's best-time holder: sprint green, climb polka-dot, lap orange
	void WearJersey(EWLSegmentKind Kind);
	// Cranks and rider posture from crank angle, tuck and standing. 38.1: a rider that is not on screen
	// keeps its last pose unless bForce.
	void UpdatePose(bool bForce = false);
	// 38.1: pose and show it at once, also while paused or in a menu (no tick then); after asset swaps
	void PoseNow();
	void TickRemote(float DeltaSeconds); // 11.2: pose of a rider from the relay
	void TickPosture(float DeltaSeconds, float FtpW, WLPhysics::ESurface Surface); // 38.2: own, bot and relay riders
	void ApplyExposure(); // 107.1: exposure of the world and hour on the ride camera (WLLook.h)
	void TickNameTag(); // 11.3: the name above every other rider, facing the camera
	// 11.4: the chat line. Returns true while the line is open, then no key may ride.
	bool TickChat(APlayerController* PC);

	bool bChatTyping = false;
	FString ChatDraft;
	FString DevChat; // -wlchat=<text>: one line after the start, then empty
	bool bDevReport = false; // -wlreport: one report after the start
	double LastCheerNote = 0.0; // the last cheer note, so a toggling rider cannot stack them
	void ApplyGearColors(); // helmet, glasses and shoes from the profile
	void ApplyGlow(); // 23.2: Neon world only, frame, rims, helmet and kit emissive
	// Bike model from Scripts/make_bike_models.py (/Game/Bikes): replaces the primitive frame and wheels
	void LoadBikeMeshes();
	// Own rider figure from Scripts/make_rider_model.py (/Game/Rider); without it no rider shows
	void LoadRiderMesh();
	// 21.2: swap the rider mesh by camera distance; the three levels share bones, slots and UVs
	void TickRiderLod();
	// 38.12: one cache per figure and level (rider_<figure>_<lod>.glb)
	static USkeletalMesh* LoadRiderLod(uint8 Figure, int32 Level);
	static void PlaceRod(UStaticMeshComponent* Rod, const FVector& A, const FVector& B, float WidthM, float DepthM = 0.f);

	float DevShotTime = 0.f;
	float DevHeartRate = -1.f; // -wlhr=<bpm>: simulated pulse for screenshots, -1 = from the sensor
	float DevStop = -1.f, DevBrake = -1.f, DevHold = -1.f; // 129.3: -wlstopat, -wlbrake, -wlholdat (0..1): hold that moment for screenshots
	float DevCrankRad = -1.f; // -wlcrank=<deg>: holds the crank there for screenshots, -1 = free
	int32 DevShotFrames = 0;
	double DevShotMs[5] = {}; // game, render, RHI, GPU, pose of all riders
	TArray<float> DevFrameMs; // 38.1: frame times of the measurement window, for p99, max and hitches
	// 72.6: -wlshots=<s> rides the route as a video — a screenshot with the HUD every s seconds of ride time,
	// ending with the lap. Scripts/make_route_video.sh joins the frames into one film.
	float MovieShotEvery = 0.f;
	float MovieShotAt = 0.f; // next frame in DevShotTime seconds
	// -wlshotsm=<m>: a frame every so many metres of ridden distance instead (make_route_video.sh --every),
	// so climbs and descents get the same number of frames per kilometre
	float MovieEveryCm = 0.f;
	float MovieRiddenCm = 0.f; // distance since the start of the video, from speed x time (no lap wrap)
	float MovieShotAtCm = 0.f; // next frame at this ridden distance
	bool bMovieFramesSkipped = false; // a step covered more than one spacing; warned once
	bool IsRouteMovie() const { return MovieShotEvery > 0.f || MovieEveryCm > 0.f; }
	float MoviePrevCm = -1.f; // lap position of the last frame, for the finish mark
	float MovieQuitAt = -1.f; // set once the lap is complete, the exit follows two seconds later
	FString MovieDir; // -wlmoviedir: folder of the frames, written as JPEG (a PNG at 4K takes seconds)
	int32 MovieShotIndex = 0;
	int32 MovieLapsDone = 0; // laps of a multi-lap course, the video ends after the last one
	// 35.1: -wlperf=<s>, the same figures once per interval so a long ride can be compared in the log
	float PerfTime = 0.f;
	int32 PerfFrames = 0;
	float PerfPeakMs = 0.f;  // 54.8: longest frame of the interval
	int32 PerfHitches = 0;   // 54.8: frames over 100 ms in the interval
	double PerfLastWall = 0.0; // 54.8: wall clock of the last frame, for the real frame time
	double PerfMs[5] = {}; // game, render, RHI, GPU, pose of all riders

	UPROPERTY(Transient)
	TObjectPtr<AWLRoad> Road;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;

	// Frame whose model and color this bike shows: the equipped one, for bots their own (20.2)
	FString BikeFrame;

	// Jersey whose colour and pattern this rider wears: the equipped one, for bots their own (20.3)
	FString JerseyId;

	// Frame, steered part, wheels and crankset of the imported model (empty without /Game/Bikes)
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BikeMeshParts;

	// 126.4: front and rear lamp on their mounts of this bike (WLBikeContacts), seen in the dark only. Not in BikeMeshParts,
	// ApplyGlow would tint them. Only the own bike throws light: the beam and a red glow, made when first needed
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Lamps[2];
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LampLenses[2];
	UPROPERTY(Transient)
	TObjectPtr<USpotLightComponent> LampBeam;
	UPROPERTY(Transient)
	TObjectPtr<USpotLightComponent> LampRear;
	WLBikeLight::FSwitch LampSwitch;
	float LampShown = -1.f;      // the power the lamps show now, -1 = not set yet
	float LampClock = 0.f;       // seconds to the next look at the shade
	bool bLampRoof = false;
	bool bLampShade = false;
	void HangLamps();
	void TickLamps(float DeltaSeconds);
	// Roof, night and (bLookForShade) shade at a point of the road (world, cm); Along: the way it runs there
	WLBikeLight::EReason LampReason(int32 Edge, float EdgeCm, const FVector& At, const FVector& Along, bool bLookForShade = true) const;
	void LogLampRide() const; // -wlshaderide: every road of the world at once, for the log

	// Session bests per segment kind (sprint, climb, lap); whoever holds them wears the jersey
	float SessionBests[3] = { -1.f, -1.f, -1.f };
	bool bWonJersey = false; // a segment jersey overrides the jersey change in the garage

	// Kit material on the rider mesh
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RiderJersey;

	// 38.1: rig of the current rider asset, rebuilt when the asset changes; bones in bike space from the last solve
	WLPose::FRig PoseRig;
	TWeakObjectPtr<const USkinnedAsset> PoseRigAsset;
	TArray<FTransform> PoseBike;
	// 38.4: where the rider touches this bike (saddle, grips, torso angle), set with its model
	const WLBikeContacts::FBike* Fit = &WLBikeContacts::Bikes[0];
	int32 RiderLod = 2; // 21.2: current detail level (0 low, 1 mid, 2 high); INDEX_NONE = no figure
	// Slots of the figure by name (make_rider_model.py); INDEX_NONE without a figure
	int32 RiderSkinSlot = INDEX_NONE;
	int32 RiderJerseySlot = INDEX_NONE;
	int32 RiderHelmetSlot = INDEX_NONE;
	int32 RiderGlassesSlot = INDEX_NONE;
	int32 RiderShoesSlot = INDEX_NONE;
	int32 RiderShortsSlot = INDEX_NONE, RiderSocksSlot = INDEX_NONE; // 129.5
	int32 RiderHairSlot = INDEX_NONE; // 38.12: Rider_Hair, worn by the short cut and the ponytail alike
	// 38.12: figure (0 male, 1 female) and hairstyle (0 short, 1 ponytail) of this rider's mesh
	uint8 RiderFigure = 0;
	uint8 RiderHairstyle = 0;
	uint8 RiderGlassesOn = 1; // 38.12: the garage can take the glasses off; a bot wears its own
	bool bGlassesLogged = false; // 82.3: -wlglasses says so once, whatever the profile already wears
	// 38.12: -wlbody overrides the profile's figure for screenshots; it has to survive ApplyProfileLook
	int32 DevFigure = INDEX_NONE;
	// 38.12: the tail lags behind the ride: a smooth offset of its tip in cm, from the frame's speed and turn
	FVector TailSwing = FVector::ZeroVector;
	float TailYaw = 0.f;
	bool bTailSeeded = false;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RiderHelmet;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RiderGlasses;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RiderShoes;
	// 38.11: bots get their own skin over M_RiderSkin, their own build and a posture streak; the player
	// keeps the profile's gear, build 1 and an upright torso
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RiderSkin;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RiderHair;
	float RiderTorsoDeg = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Cranks[2];
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> PedalBodies[2]; // 38.4: the shoe stands on them, beside the crank arm

	float CrankAngle = 0.f;
	float WheelAngle = 0.f; // degrees, drives both wheels
	// 38.8: a rider who stops puts a foot down and leans the bike towards it (Docs/konzept-fahrer.md, stop
	// sequence). StandSide comes from the rider's seed like the grip habit
	WLPose::FStopClock StopClock; // 129.3: with the brakes and the start
	uint8 StandSide = 0;   // 0 the left foot goes down, 1 the right
	bool bStandSeeded = false;
	void TickStop(float DeltaSeconds);
	bool bBrakeKey = false, bBendBrake = false; // 129.3: what slows the ride: the rider, the limit of a bend
	bool bCoastBend = false; // 129.2: the cranks rest for a bend, the inner pedal up
	// 129.2: life (TickLife)
	WLPose::FLookClock LookClock;
	WLPose::FStretchClock StretchClock;
	float LifeTime = 0.f, BreathPhase = 0.f, CoastAlpha = 0.f, HeadYaw = 0.f, HeadRoll = 0.f;
	void TickLife(float DeltaSeconds);
	// 23.9: tire tracks on soft ground — one instanced segment per SpacingM of travel, fading over LifeSeconds
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> TrackTrail;
	TArray<float> TrackAges;
	TArray<FTransform> TrackWorld; // where each segment lies in the world
	TArray<FTransform> TrackLocal; // the same points in the bike frame, rebuilt every frame
	int32 TrackNext = 0;
	float TrackDistanceCm = 0.f; // travelled since the last segment
	bool bTrackAssetsMissing = false; // looked up once: setup_materials not run, so no tracks this session
	float LeanAngle = 0.f;  // degrees, negative = left turn (positive roll tips right in UE)
	float PedalLeanAmp = 0.f; // degrees, 23.10: smoothed amplitude of the rocking with the pedal stroke
	float SteerAngle = 0.f; // degrees, handlebar steering angle
	bool bSupertuck = false;
	bool bStanding = false;  // out of the saddle on climbs and in sprints
	float StandAlpha = 0.f;  // 0 seated … 1 standing, smoothly followed
	float TuckAlpha = 0.f;   // 0 upright … 1 supertuck, smoothly followed
	float EffortAlpha = 0.f; // smoothed power / FTP: the torso leans forward with effort
	// 38.6: hand position on the bar: the rule forces the drops in a sprint or on a descent and the tops on a
	// climb; otherwise the rider's own habit wins, switched by itself every 3-10 minutes from the seeded
	// stream. Key L holds a choice for 3 min. The schedule itself lives in WLPose::FGripClock
	WLPose::FGripClock Grip;
	void TickGrip(float DeltaSeconds, float FtpW);
	// 94.10: the dynamic camera (the director with its trackside shots) is the default since 16.12.2026; the
	// garage and the start map fall back to the behind pose, the one they are composed for
	ECameraView CameraView = ECameraView::Dynamic;
	// 54.1: the automatic camera's clock; a view picked by hand (key, chip, gamepad) switches it off again
	bool bCameraAuto = false;
	float CameraAutoClock = 0.f;
	bool bCameraSnap = false; // -wlview: view instantly instead of smoothly
	// 106.5: the problem view: the normal camera and the road follow stay out of the way
	bool bProblemView = false;
	FVector ProblemCameraLocation = FVector::ZeroVector;
	FRotator ProblemCameraRotation = FRotator::ZeroRotator;
	float ProblemCameraFov = 90.f;
	// 85.1: the dynamic camera's director, and the trackside camera it placed in the world (world location,
	// the route direction there, whether the spring arm currently stands in the world)
	WLCamera::FDirector CameraDirector;
	FVector TracksideLocation = FVector::ZeroVector;
	const USplineComponent* TracksideSpline = nullptr; // the edge the camera stands beside; compare only, never dereference
	float TracksideRouteCm = 0.f;                       // and where along it
	bool bTracksideShot = false;
	// The world shot's camera: place it beside the route ahead, aim it at the rider. False if the route
	// ahead is too short (a side path ending at its node)
	bool CanPlaceTrackside() const;
	bool PlaceTrackside();
	bool TracksidePassed() const;
	void LeaveTrackside();
	void TickDynamicCamera(float DeltaSeconds, WLCamera::FView& View);
	float DevViewArm = 0.f; // 54.13: -wlviewarm=<cm> moves the current view back along its own line
	// 51.3: -wlcampan=<from>,<to>,<s> pans from one view to another and ends at the screenshot time.
	// 54.13: further pairs of <to>,<s> chain a second and third leg, e.g. 7,1,5,4,3 (drone -> behind in 5 s,
	// then behind -> side in 3 s), each starting exactly on the view the leg before ended on
	struct FCamPanLeg
	{
		int32 From = 0;
		int32 To = 0;
		float Seconds = 1.f;
	};
	bool bCamPan = false;
	TArray<FCamPanLeg> CamPanLegs;
	float CamPanStart = 0.f; // in DevShotTime seconds, so the pan ends at -wlshot
	// Demo: -wlorbit=<s> circles once around the rider in <s> seconds, ending at the screenshot
	bool bCamOrbit = false;
	float CamOrbitSeconds = 0.f;
	float CamOrbitStart = 0.f; // in DevShotTime seconds, like the pan
	// 82.6: -wlviewsteps=1,2,3 cuts from view to view, evenly spread over the last -wlviewshow=<s> before
	// the screenshot (the clip window). No pan: that drove the camera through the riders and left artifacts
	TArray<int32> ViewSteps;
	float ViewShow = 8.f;
	int32 ViewStepShown = INDEX_NONE;
	int32 ViewStepBlurFrames = 0; // 82.6: the cut frame runs without motion blur, restored three frames later
	// Demo: -wlgaragesteps=id,id,... puts on the gear one piece after another, evenly spread over the last
	// -wlgarageshow=<s> before the screenshot (the clip window); the last piece is worn at the screenshot
	TArray<FString> GarageSteps;
	float GarageShow = 8.f;
	int32 GarageStepShown = INDEX_NONE;
	// Demo: -wlmenusteps=devices,mode,worlds,routes,settings0,... opens one page after another, evenly
	// spread over the last -wlmenushow=<s> before the screenshot (the clip window)
	TArray<FString> MenuSteps;
	float MenuShow = 8.f;
	bool bFakeConnected = false; // 56.2: -wlfakeconnectat has switched the demo devices to connected
	int32 MenuStepShown = INDEX_NONE;
	bool bBot = false;       // bot rider: no keys, no camera, no best times and no profile
	bool bRemote = false;    // 11.2: rider from the relay; position comes from the network, no physics
	bool bHasRemoteState = false;
	double RemoteTickAt = 0.0; // 48.4: wall clock of the last remote tick, the clock the crank and wheel turn by
	bool bHasRemoteTick = false;
	bool bHadDraft = false; // 11.3: the draft log follows the crossing, not every frame
	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> NameTag;
	FString NameTagShown;
	float RemoteWeightKg = 75.f; // weight that rider reported, not the player's
	static constexpr float RemoteFtpWkg = 3.f; // 38.2: assumed FTP of a relay rider for the posture thresholds
	WLNet::FState RemoteState;
	bool bCrowd = false;     // 21.3: plain rider without a role (-wlriders, -wloncoming), keeps quiet in the log
	bool bPacer = false;     // pacer: leads a group at fixed W/kg
	// 75.1: oncoming rider (-wloncoming), its distance on the lap counted down each frame
	bool bOncoming = false;
	float OncomingLapCm = 0.f;
	// Group ride (8.5): leader (waits for the player) and riders (wide gap clamp)
	bool bGroupLeader = false;
	bool bGroupRider = false;
	bool bGroupWaiting = false;
	float BotWatts = 0.f;    // target power of the bot
	float BotWkg = 0.f;      // target power in W/kg of rider weight
	float BotStartCm = 0.f;  // starting spot on the lap so the group lines up behind
	FString BotName;
	TWeakObjectPtr<AWLBike> Pacer;      // group rider: the rider ahead whose gap it holds
	float TargetGapM = 5.f;             // desired gap to the pacer
	TWeakObjectPtr<AWLBike> HintedPacer; // last pacer reported (player)
	void TickPacerHint();               // player near a pacer: report name and W/kg once
	float HomeLaneM = 0.f;              // own lane to return to after avoiding
	TWeakObjectPtr<AWLBike> AvoidTarget; // obstacle currently being passed (side kept until passed)
	float AvoidTargetLaneM = 0.f;       // avoidance lane for this obstacle
	float AvoidAltLaneM = 0.f;          // the other side if the avoidance lane is occupied
	float BotSpeedCapMps = TNumericLimits<float>::Max();  // spacer: not faster than the rider ahead
	float BotTravelCapM = TNumericLimits<float>::Max();   // and no further than just behind it
	void TickAvoidance(float DeltaSeconds); // 8.3: ride around an obstacle ahead

	// Race (8.4)
	bool bRacer = false;
	int32 RaceIndex = 0;
	float RaceStartM = 0.f;   // CourseM at the start signal, plus the start offset of a back row
	float RaceBackM = 0.f;    // how far behind the line a racer started (22.1)
	bool bRaceDone = false;
	float NextAttackAt = 0.f;  // world time of the next attack
	float AttackUntil = 0.f;
	// 54.13: -wlracelanes=<s> for the demo: every s seconds a racer moves its home lane 1.6 m to the side,
	// alternating, so the field shows the steering of 54.11. 0 = off, the game's own racing unchanged
	float RaceLaneEveryS = 0.f;
	float NextRaceLaneAt = 0.f;
	int32 RaceLaneSwings = 0;
	void FinishRace(float Now); // record the finish (player: end the race and report)
	bool IsRaceLeader() const;  // 38.9: no other racer ahead on the way to the line

	// Ride recording (9.1)
	float RideRecordStartS = 0.f; // world time at the start
	float NextRideSampleS = 0.f;  // world time of the next sample

	float GarageYaw = 150.f;  // garage preview: camera revolves around the bike
	bool bGaragePose = false; // 38.4: the garage shows a set pose, taken once on entering it
	bool bDevCamera = false;  // -wlarm/-wlarmyaw set the camera directly

	// Actions 1-5 (38.9): thumb up, wave, elbow, victory, point. The right arm leaves the bar for them; the
	// victory uses both. The ids are the wire's (WLNet rider state, one byte)
	using EWLGesture = WLPose::EAction;
	EWLGesture Gesture = EWLGesture::None;
	WLPose::FGestureClock GestureClock;
	int32 DevGesture = 0;    // -wlgesture=1..5 shows the action permanently (screenshots)
	TArray<float> DevTurnAt; // 86.3: -wlturn=10,70 — a self-steered test run turns round at these seconds
	int32 DevTurnLogged = 0; // 86.3: how many of those turns the log has named
	bool bVictoryArmed = true; // 38.9: the leader's victory before the line fires once per race
	int32 DevPose = 0;       // -wlpose=1..3: hold a hand position (screenshots)
	float DevSteerDeg = 0.f; // 97.3: -wlsteerdeg=8 turns the bar this far and holds it (grip close-ups); 0 = free
	// if a gesture is already running, the blend stays put (WLPose::FGestureClock::Fade) instead of
	// snapping back to the bar
	void StartGesture(EWLGesture New)
	{
		if (ActivityClock.Running())
		{
			return; // 38.10: the drinking arm is not waving
		}
		if (Gesture != EWLGesture::None)
		{
			GestureFrom = GestureShown;
			GestureCross = GestureFrom.IsSet() ? 0.f : 1.f;
		}
		else
		{
			GestureCross = 1.f;
		}
		GestureClock.Start(Gesture != EWLGesture::None, New == EWLGesture::Victory);
		Gesture = New;
	}
	// 129.2: the pose last shown with a gesture; one that replaces another glides over from there, also when that one was
	// itself still on its way. And how far the change has come
	TOptional<WLPose::FInput> GestureShown, GestureFrom;
	float GestureCross = 1.f;
	EWLGesture MissedGesture = EWLGesture::None; // 129.2: a relay rider's, sent while the drink ran here
	float MissedLeft = 0.f;

	// 38.10: the local activities (Docs/konzept-fahrer.md 3.10): the drink with the bottle off the down tube
	// and the shake of a hanging arm. The plan is the rider's own (WLPose::FActivityClock); the keys start one
	WLPose::FActivityClock ActivityClock;
	WLPose::EActivity Activity = WLPose::EActivity::None; // the clock's, mirrored for the pose
	float ActivityLeanMax = -1.f; // rad the reach needs, measured once from the seated pose
	TArray<FTransform> PoseScratch, PoseScratchBike; // the pose without the activity, for the shoulder and mouth
	int32 DevActivity = 0; // -wlactivity=1 drink, 2 shake, 3 wipe: runs it at once (screenshots)
	WLPose::EActivity WantedActivity = WLPose::EActivity::None; // 129.2: the key's, until it fits
	float WantedLeft = 0.f;
	bool bActivityAllowed = false; // 129.2: of the last frame, for TickGrip
	bool bWishFits = false;        // 129.2: the ride leaves room for the key's drink but for the hands
	void StartActivity(WLPose::EActivity New);
	void BeginActivity(WLPose::EActivity New);
	void TickActivity(float DeltaSeconds, float FtpW);

	// Photo mode (4.6): free camera with the world stopped, depth of field on the rider
	bool bPhotoMode = false;
	bool bPhotoDevDone = false; // -wlphoto: enter photo mode once at the start (screenshots)
	FVector PhotoLocation = FVector::ZeroVector; // world coordinates
	FRotator PhotoRotation = FRotator::ZeroRotator;
	void EnterPhoto(APlayerController* PC);
	void ExitPhoto(APlayerController* PC);
	void TickPhoto(APlayerController* PC, float DeltaSeconds);
	void UpdatePausedCamera(APlayerController* PC, float DeltaSeconds); // update the camera manager while paused

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BaseMaterial;

	// 47.1: M_Bike with the drawn textures for the bike model at detail level 3; the levels below keep
	// BaseMaterial with flat colours
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> TexturedMaterial;

	// Kit material with base color and dots for the polka-dot jersey, plus the weave and the print
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> JerseyMaterial;

	// Skin with pores on the rider's skin slot
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> SkinMaterial;

	// 100.4: hair with strands on the rider's hair slot
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> HairMaterial;

	TArray<FLinearColor> PartColors;

	WLPhysics::FRider Rider; // from the rider profile, in BeginPlay
	float SpeedMps = 0.f;
	float GradePercent = 0.f;
	float LastWatts = 0.f;
	float LastCadence = 0.f;
	float MeasuredCadence = 0.f; // 98.3: what the trainer reports, 0 = no sensor; the ride records this
	float DistanceM = 0.f;
	// 86.4: metres along the road, signed: a self-steered bike riding back takes them off again (the odometer
	// DistanceM counts every metre). Equals DistanceM's growth for every other rider
	float CourseM = 0.f;
	float XpDistanceM = 0.f; // since the last XP credit; survives a route change
	float PointsWattM = 0.f;   // sum of watts × meters for the watt points average per km
	float PointsClimbM = 0.f;  // elevation gain at the last watt points credit
	float ClimbedM = 0.f;
	WLPhysics::FPowerAverage PowerAverage;
	WLPhysics::FPowerCurve PowerCurve; // one value per second, for the best efforts
	// Windows (seconds) that already announced a record this ride. The running best of a window creeps up
	// almost every second, so each new value counts as a record; only the first one over the record that
	// stood before the ride is worth a message, otherwise the panel never hides again. Keep StorePowerBest
	// first in the check, it must run for every improvement even after the message was announced
	TSet<int32> AnnouncedPowerBests;
	// Current network edge and distance along it; the edge determines spline and direction
	int32 CurrentEdge = INDEX_NONE;
	float EdgeDistanceCm = 0.f;
	int32 LeadInIndex = INDEX_NONE; // index into the route's lead-in; INDEX_NONE = on the lap
	int32 RouteEdgeIndex = INDEX_NONE; // 104.5: position in the route's edge list, so a figure-eight can pass a node twice
	bool bTakeBranch = false;

	// Segment times, parallel to Road->GetSegments()
	struct FWLSegmentState : FWLSegmentClock // the clock itself (Elapsed, bRunning) is tested in Wattlands.Road.SteerLaps (WLRoadNetwork.h), 86.4
	{
		float Last = -1.f;
		float Best = -1.f;
		float FinishedAt = -1.f; // world time of the finish, for the display afterwards
	};
	TArray<FWLSegmentState> SegmentStates;
	TArray<WLHairpins::FBend> Hairpins; // 122: of the world, filled on the first tick
	bool bHairpinsRead = false;
	float PrevLapCm = -1.f; // lap position in the previous frame, to detect the marks
	float PrevRouteCm = -1.f; // the same on the active route, for the badges
	FWLLapGate LapGate; // 86.4: where the lap counts from, in course cm (no lap from circling on the gate)
	float RouteStartTime = -1.f; // world time at the start gate; negative = lap not stopped yet
	float RouteStartCm = 0.f; // 84.1: where the lap starts (0 = the route's own start gate)
	int32 RouteStartKey = 0; // 84.1: the start point in whole metres, for the record keys of the route and the lap
	int32 RouteLapsDone = 0; // laps of the chosen route in the current run (multi-lap courses)
	bool bReachedRouteEnd = false; // point-to-point course: the rider passed the finish gate
	bool bDevRide = false; // -wlshot/-wlwatts/-wlstartkm/-wlftptest/-wlsummary: dev runs write no best times
	float ZoneSeconds[7] = {}; // time per power zone, index = WLWorkout::Zone
	float HeartSeconds[6] = {}; // time per heart rate zone, index = WLWorkout::HeartZone
	FString MapName;        // key of the best times in UWLRecords
	UPROPERTY(Transient)
	UWLSynthComponent* Synth = nullptr; // 10.3: wind, tires, chain
	UPROPERTY(Transient)
	UWLAmbienceComponent* Ambience = nullptr; // 108.2: how the world sounds
	UPROPERTY(Transient)
	UAudioComponent* Music = nullptr; // 56.3: the menu and ride music (looping SoundWave /Game/Music)

	// Power-up in stock (waits for Space) and the one currently running
	EWLPowerUp PowerUp = EWLPowerUp::None;
	TOptional<float> PowerUpCourseM; // 86.4: CourseM at the last pick-up
	EWLPowerUp ActivePowerUp = EWLPowerUp::None;
	float PowerUpUntil = 0.f;
	bool bHiddenByPowerUp = false; // invisibility hides the rider
};
