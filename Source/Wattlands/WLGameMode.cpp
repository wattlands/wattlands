#include "WLGameMode.h"
#include "WLBike.h"
#include "WLHud.h"
#include "WLDetail.h"
#include "WLNet.h"
#include "WLProfile.h"
#include "WLRace.h"
#include "WLRoad.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Components/SplineComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

namespace
{
	const TCHAR* SurfaceName(WLPhysics::ESurface Surface)
	{
		switch (Surface)
		{
		case WLPhysics::ESurface::Cobbles: return TEXT("cobbles");
		case WLPhysics::ESurface::Gravel: return TEXT("gravel");
		case WLPhysics::ESurface::Sand: return TEXT("sand");
		case WLPhysics::ESurface::Snow: return TEXT("snow");
		case WLPhysics::ESurface::Grass: return TEXT("grass");
		case WLPhysics::ESurface::Ice: return TEXT("ice");
		default: return TEXT("asphalt");
		}
	}

	// 11.2: the edge table the relay needs for the sight filter and the plausibility check
	void WriteRouteData(const AWLRoad& Road, const FString& MapName, const FString& Dir)
	{
		const FWLRoadNetwork& Network = Road.GetNetwork();
		const TArray<FWLRoadEdgePath>& Paths = Road.GetEdgePaths();
		FString Json = FString::Printf(TEXT("{\"world\":\"%s\",\"edges\":["), *MapName);
		for (int32 i = 0; i < Network.Edges.Num(); ++i)
		{
			const FWLRoadEdge& Edge = Network.Edges[i];
			const FWLRoadEdgePath& Path = Paths[i];
			// Grade over this edge only; the spline is the whole route, so its length says nothing here
			const float Span = Path.LengthCm();
			float Grade = 0.f;
			if (Path.Spline && Span > 1.f)
			{
				// Local, like AWLRoad::ElevationGainM: the spline's own height is the one the rider feels
				// 104.3: both twins span the spline, the direction and the grade follow SplineCm
				Grade = (Path.Spline->GetLocationAtDistanceAlongSpline(Path.SplineCm(Span), ESplineCoordinateSpace::Local).Z
					- Path.Spline->GetLocationAtDistanceAlongSpline(Path.SplineCm(0.f), ESplineCoordinateSpace::Local).Z) / Span * 100.f;
			}
			Json += FString::Printf(TEXT("%s{\"from\":%d,\"to\":%d,\"start\":%.1f,\"end\":%.1f,\"grade\":%.2f,\"surface\":\"%s\"}"),
				// 104.15: the span along the spline, always 0..Span: the ride direction is in from/to, and a
				// reverse twin's SplineCm(0..Span) runs L..0 (the relay cannot use a negative span)
				i > 0 ? TEXT(",") : TEXT(""), Edge.From, Edge.To, 0.f, Span, Grade, SurfaceName(Path.Surface));
		}
		Json += TEXT("]}");
		// 11.5: the lap as edge order. start/end above are per spline, only the lap order gives the relay
		// the position on the lap (and with it the finish line)
		const TArray<FWLRoute>& Routes = Road.GetRoutes();
		if (Routes.Num() > 0)
		{
			Json.RemoveFromEnd(TEXT("}"));
			Json += TEXT(",\"lap\":[");
			for (int32 i = 0; i < Routes[0].Lap.Num(); ++i)
			{
				Json += FString::Printf(TEXT("%s%d"), i > 0 ? TEXT(",") : TEXT(""), Routes[0].Lap[i]);
			}
			Json += TEXT("]}");
		}
		const FString File = FPaths::Combine(Dir, MapName + TEXT(".json"));
		if (FFileHelper::SaveStringToFile(Json, *File))
		{
			UE_LOG(LogTemp, Display, TEXT("WL route data: %d edges to %s"), Network.Edges.Num(), *File);
		}
	}

	// 75.1: the middles of the lap edges that descend at least 3 % — where oncoming riders meet the player
	// head on. Empty without a lap
	TArray<float> DescentSpots(const AWLRoad& Road)
	{
		TArray<float> Spots;
		const TArray<FWLRoute>& Routes = Road.GetRoutes();
		if (!Routes.IsValidIndex(0))
		{
			return Spots;
		}
		float LapCm = 0.f;
		for (int32 Edge : Routes[0].Lap)
		{
			const FWLRoadEdgePath& Path = Road.GetEdgePaths()[Edge];
			const float Span = Path.LengthCm();
			// Local, like AWLRoad::ElevationGainM and the export: the spline's own height is the one the rider feels
			if (Path.Spline && Span > 1.f)
			{
				const float Grade = (Path.Spline->GetLocationAtDistanceAlongSpline(Path.SplineCm(Span), ESplineCoordinateSpace::Local).Z
					- Path.Spline->GetLocationAtDistanceAlongSpline(Path.SplineCm(0.f), ESplineCoordinateSpace::Local).Z) / Span * 100.f;
				if (Grade <= -3.f)
				{
					Spots.Add(LapCm + Span * 0.5f);
				}
			}
			LapCm += Span;
		}
		return Spots;
	}
}

AWLGameMode::AWLGameMode()
{
	DefaultPawnClass = AWLBike::StaticClass();
	HUDClass = AWLHud::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
}

void AWLGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SyncNet();
}

void AWLGameMode::SyncNet()
{
	UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr;
	TSet<uint16> Seen;
	TArray<WLNet::FRiderState> Riders;
	if (Net && Net->IsConnected())
	{
		if (AWLBike* Player = Cast<AWLBike>(UGameplayStatics::GetPlayerPawn(this, 0)))
		{
			Net->SetLocalState(Player->NetState());
			// 34.1: once per world the routes as lines, so the interpolator slides a rider across an edge change
			// instead of stepping forward at every boundary (a city edge is only a few metres long). 48.3: one
			// line per route, because a rider reports which route it rides.
			if (!bRouteMapsSent && Player->GetRoad())
			{
				const AWLRoad* Road = Player->GetRoad();
				TArray<float> Lengths;
				Lengths.SetNum(Road->GetNetwork().Edges.Num());
				for (int32 i = 0; i < Lengths.Num(); ++i)
				{
					Lengths[i] = Road->GetEdgeLengthCm(i);
				}
				const TArray<FWLRoute>& Routes = Road->GetRoutes();
				TArray<WLNet::FLapMap> Maps;
				Maps.SetNum(Routes.Num());
				for (int32 i = 0; i < Routes.Num() && i < 256; ++i)
				{
					// The feeder belongs to the line: a point-to-point course rides it before its lap
					Maps[i] = WLNet::BuildRouteMap(Routes[i].LeadIn, Routes[i].Lap, Lengths);
				}
				// No lap yet (a road still building): try again next tick rather than stepping for the session
				Net->SetRouteMaps(MoveTemp(Maps));
				bRouteMapsSent = Routes.IsValidIndex(0) && !Routes[0].Lap.IsEmpty();
			}
		}
		Net->GetRemoteRiders(Riders);
	}
	for (const WLNet::FRiderState& Rider : Riders)
	{
		Seen.Add(Rider.Id);
		AWLBike* Bike = RemoteBikes.FindRef(Rider.Id).Get();
		if (!Bike)
		{
			WLNet::FRiderInfo Info;
			if (!Net->GetRiderInfo(Rider.Id, Info))
			{
				continue; // name and look not here yet: spawn once they are, no blank rider
			}
			Bike = GetWorld()->SpawnActorDeferred<AWLBike>(AWLBike::StaticClass(), FTransform::Identity);
			if (!Bike)
			{
				continue;
			}
			Bike->AutoPossessPlayer = EAutoReceiveInput::Disabled;
			Bike->PrepareRemote();
			Bike->FinishSpawning(FTransform::Identity);
			Bike->ApplyRemoteProfile(Info);
			RemoteBikes.Add(Rider.Id, Bike);
			UE_LOG(LogTemp, Display, TEXT("WL net: rider %u %s appears"), Rider.Id, *Info.Name);
		}
		Bike->SetRemoteState(Rider.State);
	}
	// Out of the snapshot means out of sight (and offline means all of them): the rider leaves the world
	for (auto It = RemoteBikes.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()) || !It.Value().IsValid())
		{
			if (AWLBike* Gone = It.Value().Get())
			{
				Gone->Destroy();
			}
			It.RemoveCurrent();
		}
	}
}

AWLBike* AWLGameMode::SpawnBot()
{
	AWLBike* Bot = GetWorld()->SpawnActorDeferred<AWLBike>(AWLBike::StaticClass(), FTransform::Identity);
	if (Bot)
	{
		Bot->AutoPossessPlayer = EAutoReceiveInput::Disabled;
		Bot->PrepareBot();
		Bot->FinishSpawning(FTransform::Identity);
	}
	return Bot;
}

void AWLGameMode::StartPlay()
{
	FWLRace::Get() = FWLRace(); // new world, new race: an old result must not pop up again
	// 11.5: and the relay's race ends too, even when the same map loads again ("Fahrt beenden")
	if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
	{
		Net->LeaveRace();
	}
	WLDetail::Init(); // before BeginPlay so the route builds with the right detail level right away
	// The engine stretches every frame to at least 0.5 ms; above 2000 fps (headless, -nullrhi) game time
	// then outruns the clock. The relay times races on its clock, so game time must stay real time.
	GetWorldSettings()->MinUndilatedFrameTime = 0.f;
	Super::StartPlay();
	// The start map has no road: only the menu and the player's bike, no pacer groups
	TActorIterator<AWLRoad> Road(GetWorld());
	if (!Road)
	{
		return;
	}
	// 11.2: -wlexportroute=<dir> writes this world's edge table for the relay and quits at once
	// (Scripts/export_route_data.py starts one run per map)
	FString ExportDir;
	if (FParse::Value(FCommandLine::Get(), TEXT("wlexportroute="), ExportDir))
	{
		FString MapName = GetWorld()->GetMapName();
		MapName.RemoveFromStart(GetWorld()->StreamingLevelsPrefix);
		WriteRouteData(**Road, MapName, ExportDir);
		FGenericPlatformMisc::RequestExit(false);
		return;
	}
	// Pacer groups (8.2): 2.0, 3.0 and 4.0 W/kg, one pacer with two riders in the draft each
	static const float PacerWkg[] = { 2.f, 3.f, 4.f };
	for (int32 Group = 0; Group < UE_ARRAY_COUNT(PacerWkg); ++Group)
	{
		AWLBike* Leader = SpawnBot();
		if (!Leader)
		{
			continue;
		}
		Leader->MakePacer(Group, PacerWkg[Group]);
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			if (AWLBike* Follower = SpawnBot())
			{
				Follower->JoinPacer(Leader, Slot);
			}
		}
	}
	// -wlrace: straight into a race (screenshots); only here because rider and road exist only after Super::StartPlay
	const bool bDevRace = FParse::Param(FCommandLine::Get(), TEXT("wlrace"));
	const bool bDevGroup = FParse::Param(FCommandLine::Get(), TEXT("wlgroup"));
	int32 DevRiders = 0; // -wlriders=N, see below
	const bool bDevMany = FParse::Value(FCommandLine::Get(), TEXT("wlriders="), DevRiders) && DevRiders > 0;
	if (bDevRace)
	{
		StartRace();
	}
	else if (bDevGroup)
	{
		StartGroupRide();
	}
	// 21.3: -wlriders=N fills the lap ahead of the player with plain riders for the many-riders
	// measurement: 10 m apart in five lanes. Not alongside a race or group ride, they bring their own
	// field; -wlstartkm does not combine either (it moves the player away on the first tick).
	else if (bDevMany)
	{
		DevRiders = FMath::Min(DevRiders, 200);
		if (AWLBike* Player = Cast<AWLBike>(UGameplayStatics::GetPlayerPawn(this, 0)))
		{
			Player->LineUp(-2.5f);
		}
		static const float Lanes[] = { -2.f, -1.f, 0.f, 1.f, 2.f };
		for (int32 i = 0; i < DevRiders; ++i)
		{
			if (AWLBike* Rider = SpawnBot())
			{
				Rider->MakeCrowdRider(i, 2.2f + 0.1f * (i % 20), (20.f + 10.f * i) * 100.f, Lanes[i % UE_ARRAY_COUNT(Lanes)]);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("WL many: %d riders on the lap"), DevRiders);
	}
	// 75.1: oncoming riders on the other lane. A race, a group ride and the many-riders run bring their own
	// field, so the traffic stays out of those. -wloncoming=N changes the number, 0 turns it off
	if (!bDevRace && !bDevGroup && !bDevMany)
	{
		int32 Oncoming = 8;
		FParse::Value(FCommandLine::Get(), TEXT("wloncoming="), Oncoming);
		Oncoming = FMath::Clamp(Oncoming, 0, 200);
		// On the descents first: that is where free riding meets the traffic head on. Without descent spots
		// (no lap, no edge with that grade) the riders spread evenly over the lap instead
		const TArray<float> Spots = DescentSpots(**Road);
		const float LapCm = Road->GetLapLengthCm();
		for (int32 i = 0; i < Oncoming && LapCm > 0.f; ++i)
		{
			float StartLapCm = LapCm * (i + 0.5f) / Oncoming;
			if (Spots.Num() > 0)
			{
				// Evenly across the descent list, not its first spots: the riders spread over the whole lap.
				// Several riders on one descent stand 20 m apart so they do not ride in one spot
				const float SpotCm = Spots[(i * Spots.Num()) / Oncoming];
				StartLapCm = FMath::Fmod(SpotCm + (i / Spots.Num()) * 2000.f, LapCm > 0.f ? LapCm : 1.f);
			}
			if (AWLBike* Rider = SpawnBot())
			{
				Rider->MakeOncoming(i, 2.8f + 0.3f * (i % 5), StartLapCm);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("WL oncoming: %d rider(s) on the other lane, %d descent spot(s)"),
			Oncoming, Spots.Num());
	}
}

// Race (8.4, 22.1): pacer groups out, player and the configured field at the start line
void AWLGameMode::StartRace()
{
	UWorld* World = GetWorld();
	AWLBike* Player = Cast<AWLBike>(UGameplayStatics::GetPlayerPawn(this, 0));
	const AWLRoad* Road = Player ? Player->GetRoad() : nullptr;
	if (!World || !Player || !Road)
	{
		return;
	}
	ClearBots();
	// ponytail: one lap on the world's lap; -wlracedist=km shortens it for screenshots
	float LengthM = Road->GetLapLengthCm() / 100.f;
	float DevKm = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("wlracedist="), DevKm) && DevKm > 0.f)
	{
		LengthM = DevKm * 1000.f;
	}
	FWLRace& Race = FWLRace::Get();
	// 11.5: online, the relay sets the gun and counts the finishes; the local start is only what the HUD
	// shows until the first answer of the relay arrives
	UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr;
	Race = FWLRace();
	Race.bRelay = Net && Net->HasSession();
	if (Net && !Race.bRelay)
	{
		// Offline against bots: an online race kept over a lost link must not take this one over. Only here:
		// online, a leave sent right before the join could reach the relay after it and undo the join
		Net->LeaveRace();
	}
	Race.Start(World->GetTimeSeconds(), LengthM);
	// Lap 0 as route: otherwise the field would follow the last chosen route at junctions
	Player->SetRoute(0);
	Player->LineUp(-2.5f);
	Player->StartRaceProgress();
	if (Race.bRelay)
	{
		Race.GoAt = World->GetTimeSeconds() + 3600.f; // held at the line until the relay names its gun
		Net->JoinRace(); // no bots: the field is made of the riders of the relay
		UE_LOG(LogTemp, Display, TEXT("WL race: relay, one lap of %.0f m"), LengthM);
		return;
	}
	// Field (22.1): the profile's bot count and strength, five per row. Rows sit 1 m apart across the road
	// (the road is 8 m wide, the lane margin caps at 3 m), and every row starts one lane further round and
	// 2.5 m behind the one before, so the start is staggered instead of a straight wall
	const UWLProfile& Profile = UWLProfile::Get();
	int32 Bots = FMath::Clamp(Profile.RaceBots, 1, FWLRace::MaxBots);
	int32 DevBots = 0; // -wlracebots=N for screenshots of a full field
	if (FParse::Value(FCommandLine::Get(), TEXT("wlracebots="), DevBots) && DevBots > 0)
	{
		Bots = FMath::Clamp(DevBots, 1, FWLRace::MaxBots);
	}
	constexpr int32 PerRow = 5;
	for (int32 i = 0; i < Bots; ++i)
	{
		if (AWLBike* Bot = SpawnBot())
		{
			const int32 Lane = (i + i / PerRow) % PerRow;
			Bot->MakeRacer(i, FWLRace::BotWkgAt(i, Bots, Profile.RaceStrengthWkg), -1.5f + Lane, 2.5f * (i / PerRow));
			Bot->StartRaceProgress();
			++Race.Racers;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL race: %d riders, %.0f m"), Race.Racers, LengthM);
}

// Group ride (8.5): leader (2.5 W/kg) and three followers side by side at the start line; the leader
// waits while the player is more than 40 m behind
void AWLGameMode::StartGroupRide()
{
	UWorld* World = GetWorld();
	AWLBike* Player = Cast<AWLBike>(UGameplayStatics::GetPlayerPawn(this, 0));
	const AWLRoad* Road = Player ? Player->GetRoad() : nullptr;
	if (!World || !Player || !Road)
	{
		return;
	}
	ClearBots();
	FWLRace::Get() = FWLRace(); // race lines off in case a race ran before
	Player->SetRoute(0);
	Player->LineUp(-2.5f);
	// 11.5: online the group is made of the riders of the relay, not of bots
	if (UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr; Net && Net->HasSession())
	{
		UE_LOG(LogTemp, Display, TEXT("WL group ride: relay, no bots"));
		return;
	}
	AWLBike* Leader = SpawnBot();
	if (!Leader)
	{
		return;
	}
	Leader->MakeGroupLeader(2.5f);
	int32 Riders = 1;
	for (int32 i = 0; i < 3; ++i)
	{
		if (AWLBike* Member = SpawnBot())
		{
			Member->JoinGroupRide(Leader, i);
			++Riders;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("WL group ride: %d riders"), Riders);
}

void AWLGameMode::ClearBots()
{
	for (TActorIterator<AWLBike> It(GetWorld()); It; ++It)
	{
		if (It->IsBot() && !It->IsRemote())
		{
			It->Destroy();
		}
	}
}
