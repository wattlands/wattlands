#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "WLGear.h"
#include "WLProfile.h"
#include "Tickable.h"
#include "WLNet.generated.h"

class FSocket;
struct FIPv4Endpoint;
class FUdpSocketReceiver;
class IHttpRequest;

// 11.2 Multiplayer relay: wire format shared by the client and the tests, plus the client that talks to
// the relay (private repo). Little endian, every message starts with version, type, body length.
// The layout is fixed in the private plan; State is 17 B plus the 8-byte cookie (98.6), one rider in a Snapshot is 19 B.
namespace WLNet
{
	// 2 since 11.6: the Hello carries the account token; 3 since 11.7: one Rider message for all;
	// 4 since 34.2: a rider carries the age of its place; 5 since 48.3: a state carries its route;
	// 6 since 38.13: the Hello and every rider info carry the eight look bytes (WLGear::FLook)
	// 7 since 98.6: the Hello carries a seat key from POST /seat instead of the account token; the Welcome
	// ends with the seat's cookie, and every State and Ping repeats it (return routability)
	// 8 since 86.4: a State and every rider in the Snapshot end with the heading to the road (HeadingCdeg)
	constexpr uint8 Version = 8;
	// 98.6: the relay keeps an unused seat key 60 s; a Hello that has gone unanswered this long fetches
	// a fresh one
	constexpr double SeatKeyRefreshS = 30.0;
	// The local relay: UDP on RelayPort, its HTTP side (accounts, chat, races) on the next port; the relay
	// derives that from its UDP port, so both numbers change together (relay option --port)
	constexpr int32 RelayPort = 47800;
	inline constexpr const TCHAR* DefaultHttpBase = TEXT("http://127.0.0.1:47801");
	constexpr float HttpTimeoutS = 5.f; // every request to the relay's HTTP side

	enum class EMsg : uint8
	{
		Hello = 1,   // client -> server: world, name, frame, jersey, weight
		Welcome = 2, // server -> client: own id, start position, riders in sight
		State = 3,   // client -> server, 10 Hz
		Snapshot = 4, // server -> client, 10 Hz: every rider in sight
		Rider = 5,   // server -> client, 1 Hz: name and look of every rider in sight, one datagram
		Ping = 6,
		Pong = 7,
	};

	struct FState
	{
		uint8 Seq = 0;
		uint16 Edge = 0;
		float DistCm = 0.f;
		int16 LateralCm = 0;
		uint16 SpeedCmS = 0;
		uint16 Watts = 0;
		uint8 Gesture = 0;
		// 48.3: which route of the world the place belongs to. The receiver slides the rider along that route
		// instead of its own lap, so two riders on different routes stop jumping at every branch and edge.
		uint8 Route = 0;
		// 86.4: a self-steered rider's heading relative to the road in 1/100 degree (±18000 = riding the edge
		// backwards); 0 for an automatic rider. The receiver turns the rider with it and carries it on backwards
		int16 HeadingCdeg = 0;
	};

	struct FRiderState
	{
		uint16 Id = 0;
		FState State;
		// 34.2: how old the place is at the snapshot's stamp, in ms. The relay stamps a snapshot on its 10 Hz
		// tick, which is up to a tick later than the report inside; without the age a client would take the
		// tick time and the rider would stand for a tenth of a second and then run at double speed.
		uint8 AgeMs = 0;
	};

	struct FRiderInfo
	{
		uint16 Id = 0;
		FString Name;
		FString Frame;
		FString Jersey;
		uint8 WeightKg = 75;
		// 38.13: figure, skin, hair, glasses and the gear colours as catalogue indices, eight bytes on the
		// wire. ReadInfo clamps them, so a look from another build never indexes past a table.
		WLGear::FLook Look;
	};

	struct FSnapshot
	{
		uint32 ServerMs = 0;
		TArray<FRiderState> Riders;
	};

	struct FWelcome
	{
		uint32 Session = 0;
		uint16 PlayerId = 0;
		uint16 Edge = 0;
		float DistCm = 0.f;
		uint32 ServerMs = 0;
		TArray<FRiderState> Riders;
		TArray<FRiderInfo> Infos;
		uint64 Cookie = 0; // 98.6: last on the wire; State and Ping repeat it
	};

	// Codec. Every function returns false on a truncated, foreign or wrong version message and leaves Out alone
	// 11.6: the ticket comes first; without it the relay gives no seat. 98.6: that ticket is a seat key
	// from POST /seat, never the account token. 38.13: the look comes last, eight fixed bytes (WLGear::FLook)
	bool PackHello(const FString& SeatKey, const FString& World, const FString& Name, const FString& Frame, const FString& Jersey, uint8 WeightKg, const WLGear::FLook& Look, TArray<uint8>& Out);
	bool UnpackHello(const TArray<uint8>& In, FString& OutSeatKey, FString& OutWorld, FString& OutName, FString& OutFrame, FString& OutJersey, uint8& OutWeightKg, WLGear::FLook& OutLook);
	bool PackWelcome(const FWelcome& In, TArray<uint8>& Out);
	bool UnpackWelcome(const TArray<uint8>& In, FWelcome& Out);
	// 98.6: State and Ping end with the seat's cookie from the Welcome
	bool PackState(const FState& In, uint64 Cookie, TArray<uint8>& Out);
	bool UnpackState(const TArray<uint8>& In, FState& Out, uint64& OutCookie);
	bool PackSnapshot(const FSnapshot& In, TArray<uint8>& Out);
	bool UnpackSnapshot(const TArray<uint8>& In, FSnapshot& Out);
	bool PackRiders(const TArray<FRiderInfo>& In, TArray<uint8>& Out);
	bool UnpackRiders(const TArray<uint8>& In, TArray<FRiderInfo>& Out);
	bool PackPing(uint32 ClientMs, uint64 Cookie, TArray<uint8>& Out);
	bool PackPong(uint32 ClientMs, uint32 ServerMs, TArray<uint8>& Out);
	bool UnpackPing(const TArray<uint8>& In, uint32& OutClientMs, uint64& OutCookie);
	bool UnpackPong(const TArray<uint8>& In, uint32& OutClientMs, uint32& OutServerMs);
	// Type and body length of a received message; false if the header itself is broken
	bool Header(const TArray<uint8>& In, EMsg& OutType, int32& OutBodyBytes);

	// 54.5: the clock the riders from the relay live on. Their places are sampled in real time, and the
	// crank and the wheel of a remote rider turn with the same real time. A fixed-step session (the demo's
	// frame dump, a benchmark) advances one 1/30 s step per frame while the wall clock runs at render
	// speed — six times faster on a heavy city scene (198 ms a frame). There the game clock is the real
	// time, otherwise the riders next to the bike pedal several times too fast.
	bool IsFixedClock();
	double NetClock();

	// Chat (11.4) does not travel over UDP but over HTTP next to the relay: a line must arrive, a lost
	// cheer does not matter. One line as the server sends it; JSON, so the text stays readable.
	struct FChatLine
	{
		uint32 Seq = 0;
		uint16 From = 0; // rider id: the own lines come back as well
		FString Name;
		FString Text;
	};
	bool UnpackChat(const FString& Json, TArray<FChatLine>& Out); // {"lines":[{seq,id,name,text}, …]}

	// Race (11.5): the relay sets the gun and counts the finishes, so both clients show one order.
	// Results arrive in finishing order; the own row is the one at Place, timed from the gun.
	struct FRaceResult
	{
		FString Name;
		float Seconds = 0.f;
	};
	struct FRaceInfo
	{
		bool bValid = false;  // an answer from the relay arrived
		bool bLineup = false; // the gun is still ahead, joining is open
		float StartInS = 0.f;
		float LengthM = 0.f;
		int32 Entries = 0;
		bool bJoined = false;
		int32 Place = 0; // own place, 0 = not finished
		TArray<FRaceResult> Results;
		double ReceivedAt = 0.0; // FPlatformTime of the answer: StartInS is that much older now
	};
	bool UnpackRace(const FString& Json, FRaceInfo& Out);

	// 48.1: a password over plain HTTP is readable on the way. Only a relay on this machine may see one
	// without TLS; for a remote one the account endpoint has to be https:// (-wlserver=https://…, -wltls
	// or -wlhttp=https://…). 98.6: the UDP Hello no longer carries the account token, only a seat key that
	// POST /seat hands out under the same rule - so a remote relay without TLS gives no seat at all.
	bool PasswordAllowed(const FString& HttpBase);
	// 98.6: the key of a POST /seat answer {"key", "ttl"}; false without one or with one too long for the Hello
	bool UnpackSeatKey(const FString& Json, FString& OutKey, int32& OutVersion);

	// The lap is the road's continuous coordinate: (edge, distance) jumps at every boundary and a city edge
	// is only a few metres long, so a rider would step forward once per edge instead of rolling. Built from
	// the road's own edge lengths, so the conversion back lands on the same spot the bike rides on.
	struct FLapMap
	{
		TArray<float> StartOfEdge;  // cm on the lap where the edge starts, -1 for an edge off the lap
		TArray<float> LengthOfEdge; // cm of the edge, parallel to StartOfEdge
		TArray<uint16> LapEdge;     // the lap in order
		TArray<float> LapStart;     // start of each lap edge, ascending, parallel to LapEdge
		float Total = 0.f;

		bool IsEmpty() const { return LapEdge.Num() == 0; }
		bool ToLap(const FState& In, float& OutCm) const; // false: the edge is not on the lap
		FState FromLap(float Cm, const FState& In) const;
	};
	FLapMap BuildLapMap(const TArray<int32>& LapEdges, const TArray<float>& EdgeLengthCm);
	// 48.3: the line a rider of this route rides — the feeder first, because a point-to-point course rides it
	// and never laps the ring, then the lap. Feeder edges the lap does not carry come first: such a course is
	// one continuous line. A lap that carries only part of the feeder cannot be closed at all (its own wrap
	// passes through the side path), so that route keeps one seam per lap at the feeder's hand-over.
	FLapMap BuildRouteMap(const TArray<int32>& LeadIn, const TArray<int32>& Lap, const TArray<float>& EdgeLengthCm);

	// What the game shows between two snapshots. Push each snapshot with the time its place was measured
	// (the stamp minus the age the relay puts on it, 34.2), then ask for the state 100 ms behind now: late or
	// lost packets are absorbed instead of making the rider jump.
	struct FInterpBuffer
	{
		static constexpr double Delay = 0.1;
		static constexpr double MaxExtrapolation = 0.25;

		void Push(const FState& In, double At, const FLapMap* Lap = nullptr);
		// Lap turns (edge, distance) into one continuous line along the road. Without it a changed edge is a
		// step; with it the rider slides across the boundary like everywhere else.
		FState Sample(double Now, const FLapMap* Lap = nullptr) const;

		// The step from the older to the newer held place along the lap. False: the two are not on one line (a
		// changed edge without the lap map), so there is nothing in between and no pace to take from them.
		bool HeldStep(const FLapMap* Lap, float& From, float& Delta) const;
		// A step the road cannot explain (spawn, race start, a corrected rider) is not riding
		bool Rides(float Delta) const;

		bool bHas = false;
		FState Newest;
		double NewestAt = 0.0;
		FState Previous;
		double PreviousAt = 0.0;
		// How fast the held places travel in cm per second of the clock they are stamped in, smoothed: the
		// places step with the sender's frames, so a single pair swings by a third even at a steady pace.
		float PaceCmS = 0.f;
		bool bHasPace = false;
	};
}

// Client of the relay: one UDP socket, a 10 Hz send tick, receive queue drained on the game thread.
// Started by the command line (-wlserver=host:port); the account page (11.6) registers and logs in over
// the relay's HTTP port, and the token then opens the seat in the Hello.
UCLASS()
class UWLNet : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool Connect(const FString& Host, int32 Port);
	// 31.3: again to the address of -wlserver= or the last Connect (127.0.0.1:47800 by default)
	bool Reconnect() { return Connect(ServerHost, ServerPort); }
	void Disconnect();
	// 31.3: connected, but the loaded map is no world (start menu): the Hello waits for the ride
	bool WaitsForWorld() const;
	bool IsConnected() const { return Socket != nullptr; }
	const FString& GetError() const { return Error; }
	// The stored login (or -wltoken=); empty: the relay would refuse the Hello without a word (31.2)
	FString AccountToken() const;
	// 98.6: why no seat key came (relay too old, no TLS, token refused); empty otherwise. Already translated
	const FString& GetSeatInfo() const { return SeatInfo; }
	// 69.4: the relay's HTTP side (the world store fetches its index and files there)
	const FString& GetHttpBase() const { return HttpBase; }

	// Who we are; sent in the Hello, which repeats once a second until the Welcome arrives
	void SetIdentity(const FString& InName, const FString& InFrame, const FString& InJersey, uint8 InWeightKg)
	{
		Name = InName;
		Frame = InFrame;
		Jersey = InJersey;
		WeightKg = InWeightKg;
	}

	// Own state, sent in the tick at 10 Hz
	void SetLocalState(const WLNet::FState& In) { LocalState = In; bHasLocal = true; }
	// Riders in sight, interpolated 100 ms behind the newest snapshot; names and looks come separately
	void GetRemoteRiders(TArray<WLNet::FRiderState>& Out) const;
	// The road's routes, one line each, so the interpolator carries a rider across an edge change along the
	// route it reports (34.1, 48.3); an empty map: that route's edges step
	void SetRouteMaps(TArray<WLNet::FLapMap> In) { RouteMaps = MoveTemp(In); }
	bool GetRiderInfo(uint16 Id, WLNet::FRiderInfo& Out) const;
	uint16 GetPlayerId() const { return PlayerId; }
	// False while the relay does not answer: the socket is open, but no Welcome came back
	bool HasSession() const { return Session != 0; }
	float GetPingMs() const { return PingMs; }
	int32 GetRidersInSight() const { return Remote.Num(); }

	// 11.4: chat over the relay's HTTP port (UDP port + 1). Send posts a line, poll every 2 s brings the
	// new ones; the panel shows them. Reported goes to the server's log and its admin list.
	void SendChat(const FString& Text);
	void ReportChat();
	void GetChatLines(TArray<WLNet::FChatLine>& Out) const { Out = Chat; }
	// Answer of the last send or report; empty while there is nothing to say (shown in the chat panel)
	const FString& GetChatInfo() const { return ChatInfo; }

	// 11.6: register or log in over the relay's HTTP port; on success the token lands in the profile and
	// the next Hello carries it. The answer text is for the account page.
	void Login(const FString& Email, const FString& Password, bool bRegister);
	const FString& GetAccountInfo() const { return AccountInfo; }
	// 11.8: opening the account page asks the relay (/me) whether the token still lives and until when the
	// account is paid; a token that ran out is dropped. Subscribe opens the relay's checkout in the browser.
	void CheckAccount();
	void Subscribe();

	// 11.5: join the relay's race and poll it every 2 s. The relay owns the start time and the result
	// list; the game lines the rider up at the lap line and shows what the relay says.
	void JoinRace();
	void LeaveRace(); // tells the relay, so a rider who switched to another mode holds no round open
	bool IsRaceWanted() const { return bRaceWanted; }
	const WLNet::FRaceInfo& GetRace() const { return RaceInfo; }

	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { return TStatId(); }
	virtual bool IsTickable() const override { return Socket != nullptr; }
	// The switch sits in the start menu, where the world is paused: the session has to live there too
	virtual bool IsTickableWhenPaused() const override { return Socket != nullptr; }
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }

private:
	struct FRemote
	{
		WLNet::FInterpBuffer Buffer;
		WLNet::FRiderInfo Info;
		bool bHasInfo = false;
	};

	void Handle(const TArray<uint8>& Data);
	void Send(const TArray<uint8>& Data);
	void PollChat(double Now);
	void PollRace(double Now);
	void SendRaceLeave();
	// 98.6: POST /seat with the account token over TLS; the answer's key opens the next Hello
	void RequestSeatKey(double Now);
	// POST with a JSON body to a chat or account endpoint; Answer gets the status code (0 = no connection)
	void PostJson(const TCHAR* Path, const FString& Json, TFunction<void(int32, const FString&)> Answer);
	// 11.8: every HTTP request carries a token as "Authorization: Bearer", the relay checks it. The seat's
	// requests (chat, race) carry the token of the Hello that opened it, also after a new login meanwhile
	void Authorize(IHttpRequest& Request, const FString& Token); // 92.5: TLS-gated, uses HttpBase
	// Server time to the local clock the interpolator samples on. Double on purpose: a float loses whole
	// seconds at the size of FPlatformTime::Seconds() (measured since boot), and 0.1 s has to hold.
	double Stamp(uint32 ServerMs) const { return (double(ServerMs) - ClockOffsetMs) * 0.001; }
	// 48.3: the line of the route a rider reports; nullptr when that route has no line (edges then step)
	const WLNet::FLapMap* MapFor(uint8 Route) const
	{
		return RouteMaps.IsValidIndex(Route) && !RouteMaps[Route].IsEmpty() ? &RouteMaps[Route] : nullptr;
	}

	FSocket* Socket = nullptr;
	FUdpSocketReceiver* Receiver = nullptr;
	FCriticalSection InboxLock;
	TArray<TArray<uint8>> Inbox;

	FString Error;
	FString World;
	FString ServerHost = TEXT("127.0.0.1");
	int32 ServerPort = WLNet::RelayPort;
	FString Name;
	FString Frame;
	FString Jersey;
	uint8 WeightKg = 75;
	WLGear::FLook Look; // 38.13: figure, skin, hair and gear of the Hello, taken from the profile on connect
	TSharedPtr<FIPv4Endpoint, ESPMode::ThreadSafe> Endpoint;
	uint32 Session = 0;
	uint16 PlayerId = 0;
	uint8 Seq = 0;
	WLNet::FState LocalState;
	bool bHasLocal = false;
	double NextSend = 0.0;
	double NextPing = 0.0;
	double PingSentAt = 0.0;
	float PingMs = 0.f;
	double ClockOffsetMs = 0.0;
	double LastHeardAt = 0.0; // last message from the relay: a silence means the session is gone
	TMap<uint16, FRemote> Remote;
	TArray<WLNet::FLapMap> RouteMaps; // set once per world by AWLGameMode, empty until then; index = route
	// 11.4 chat: HTTP endpoint next to the relay, the lines seen so far and the poll clock
	FString HttpBase;
	TArray<WLNet::FChatLine> Chat;
	uint32 LastChatSeq = 0;
	double NextChatPoll = 0.0;
	bool bChatPolling = false;
	FString ChatInfo;
	FString AccountInfo; // answer of the last login or registration, shown on the account page
	FString CheckoutUrl; // 11.8: the relay's payment link from /me, empty if it sells nothing
	FString SeatToken; // 11.8: the account token behind the last seat key; the seat's HTTP requests carry it
	FString SeatKey; // 98.6: the key for the next Hello, spent by the Welcome
	double SeatKeyAt = 0.0; // when it came; older than WLNet::SeatKeyRefreshS without a Welcome: fetch anew
	bool bSeatKeyPending = false; // one request at a time
	FString SeatInfo;
	uint64 Cookie = 0; // 98.6: the Welcome's cookie, repeated in every State and Ping
	bool bAccountActive = false; // the last /me: paying twice or for a locked account helps nobody
	bool bAccountLocked = false;
	FString HttpOverride; // 11.8: -wlhttp=https://… when a proxy with TLS sits in front of the relay
	bool bTls = false; // 48.1: -wlserver=https://… or -wltls: the relay's HTTP port speaks TLS
	bool bLoginPending = false; // one request at a time: a second Enter would race the first answer
	// 11.5 race: joined (again, until the relay confirms it), then polled every 2 s; the answer is what the HUD shows
	bool bRaceWanted = false;
	FString DevToken; // -wltoken= for headless tests, never written to the profile
	uint32 RaceSession = 0; // the seat the race was joined with: the same seat back after a hiccup keeps it
	uint16 RacePid = 0;
	bool bLeaveOwed = false; // left while the seat was silent: sent once the same seat is back
	bool bRacePending = false; // one request at a time, like the login
	double NextRacePoll = 0.0;
	WLNet::FRaceInfo RaceInfo;
};
