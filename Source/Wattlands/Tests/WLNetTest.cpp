#include "WLNet.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	WLNet::FState MakeState(uint8 Seq, uint16 Edge, float DistCm, int16 LateralCm, uint16 SpeedCmS, uint16 Watts, uint8 Gesture,
		uint8 Route = 0)
	{
		WLNet::FState State;
		State.Seq = Seq;
		State.Edge = Edge;
		State.DistCm = DistCm;
		State.LateralCm = LateralCm;
		State.SpeedCmS = SpeedCmS;
		State.Watts = Watts;
		State.Gesture = Gesture;
		State.Route = Route;
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetCodecTest, "Wattlands.Net.Codec",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetCodecTest::RunTest(const FString& Parameters)
{
	// 98.6: protocol 7 - seat key in the Hello, cookie in Welcome, State and Ping (the relay's version)
	// 86.4: protocol 8 - State and Snapshot riders end with the heading to the road
	TestEqual(TEXT("protocol version of the relay"), int32(WLNet::Version), 8);
	// A State is 17 B of body plus the 4 B header; the plan and the relay count on exactly that.
	// 98.6: plus the seat's 8-byte cookie from the Welcome, so a forged source address cannot report a place
	WLNet::FState Sent = MakeState(7, 1234, 987654.5f, -35, 950, 250, 3, 4);
	Sent.HeadingCdeg = -17950; // 86.4: turned round, a little to the left
	const uint64 Cookie = 0x0123456789abcdefull;
	TArray<uint8> Bytes;
	TestTrue(TEXT("state packs"), WLNet::PackState(Sent, Cookie, Bytes));
	TestEqual(TEXT("state is 29 B on the wire"), Bytes.Num(), 29);
	WLNet::FState Back;
	uint64 CookieBack = 0;
	TestTrue(TEXT("state unpacks"), WLNet::UnpackState(Bytes, Back, CookieBack));
	TestEqual(TEXT("state carries the cookie"), CookieBack, Cookie);
	TestEqual(TEXT("cookie is little endian after the body"), int32(Bytes[21]), 0xef);
	TestEqual(TEXT("seq"), int32(Back.Seq), int32(Sent.Seq));
	TestEqual(TEXT("edge keeps 5171 edges in range"), int32(Back.Edge), 1234);
	TestEqual(TEXT("distance in cm"), Back.DistCm, Sent.DistCm);
	TestEqual(TEXT("lateral is signed"), int32(Back.LateralCm), -35);
	TestEqual(TEXT("speed"), int32(Back.SpeedCmS), 950);
	TestEqual(TEXT("power"), int32(Back.Watts), 250);
	TestEqual(TEXT("gesture"), int32(Back.Gesture), 3);
	TestEqual(TEXT("route"), int32(Back.Route), 4);
	TestEqual(TEXT("heading is signed"), int32(Back.HeadingCdeg), -17950);

	// A truncated datagram must be rejected, not read into garbage
	TArray<uint8> Cut = Bytes;
	Cut.SetNum(Cut.Num() - 1);
	TestFalse(TEXT("truncated state is rejected"), WLNet::UnpackState(Cut, Back, CookieBack));
	TArray<uint8> Foreign = Bytes;
	Foreign[0] = uint8(WLNet::Version + 1); // a version this build does not speak
	TestFalse(TEXT("other protocol version is rejected"), WLNet::UnpackState(Foreign, Back, CookieBack));
	Foreign = Bytes;
	Foreign[1] = uint8(WLNet::EMsg::Snapshot);
	TestFalse(TEXT("wrong message type is rejected"), WLNet::UnpackState(Foreign, Back, CookieBack));
	TestFalse(TEXT("empty datagram is rejected"), WLNet::UnpackState(TArray<uint8>(), Back, CookieBack));

	// Hello carries name and look; umlauts survive as UTF-8. 38.13: the look follows the weight in eight
	// fixed bytes (figure, skin, hairstyle, hair colour, glasses, helmet, glasses, shoes)
	WLGear::FLook HelloLook;
	HelloLook.Figure = 1;
	HelloLook.Skin = 7;
	HelloLook.Hairstyle = 1;
	HelloLook.HairColor = 2;
	HelloLook.GlassesOn = 0;
	HelloLook.Helmet = 2;
	HelloLook.Glasses = 1;
	HelloLook.Shoes = 2;
	TArray<uint8> Hello;
	TestTrue(TEXT("hello packs"), WLNet::PackHello(TEXT("abcdefghijklmnopqrstuvwxyz012345"), TEXT("Alps"),
		TEXT("Jürgen"), TEXT("Aero"), TEXT("Rot"), 78, HelloLook, Hello));
	FString Token;
	FString World;
	FString Name;
	FString Frame;
	FString Jersey;
	uint8 Weight = 0;
	WLGear::FLook LookBack;
	TestTrue(TEXT("hello unpacks"), WLNet::UnpackHello(Hello, Token, World, Name, Frame, Jersey, Weight, LookBack));
	TestEqual(TEXT("token"), Token, FString(TEXT("abcdefghijklmnopqrstuvwxyz012345")));
	TestEqual(TEXT("world"), World, FString(TEXT("Alps")));
	TestEqual(TEXT("name"), Name, FString(TEXT("Jürgen")));
	TestEqual(TEXT("frame"), Frame, FString(TEXT("Aero")));
	TestEqual(TEXT("jersey"), Jersey, FString(TEXT("Rot")));
	TestEqual(TEXT("weight"), int32(Weight), 78);
	TestEqual(TEXT("figure"), int32(LookBack.Figure), 1);
	TestEqual(TEXT("skin tone"), int32(LookBack.Skin), 7);
	TestEqual(TEXT("hairstyle"), int32(LookBack.Hairstyle), 1);
	TestEqual(TEXT("hair colour"), int32(LookBack.HairColor), 2);
	TestEqual(TEXT("glasses off"), int32(LookBack.GlassesOn), 0);
	TestEqual(TEXT("helmet"), int32(LookBack.Helmet), 2);
	TestEqual(TEXT("glasses colour"), int32(LookBack.Glasses), 1);
	TestEqual(TEXT("shoes"), int32(LookBack.Shoes), 2);

	// 38.13: a look from another build is not rejected, only clamped: every index outside its table becomes
	// the default of that part, so neither a table nor a material slot is ever indexed past its end
	WLGear::FLook ForeignLook;
	ForeignLook.Figure = 9;
	ForeignLook.Skin = 200;
	ForeignLook.Hairstyle = 3;
	ForeignLook.HairColor = 9;
	ForeignLook.GlassesOn = 2;
	ForeignLook.Helmet = 200;
	ForeignLook.Glasses = 9;
	ForeignLook.Shoes = 200;
	TestTrue(TEXT("a foreign look still packs"), WLNet::PackHello(TEXT("abcdefghijklmnopqrstuvwxyz012345"), TEXT("Alps"),
		TEXT("Jürgen"), TEXT("Aero"), TEXT("Rot"), 78, ForeignLook, Hello));
	TestTrue(TEXT("a foreign look still unpacks"), WLNet::UnpackHello(Hello, Token, World, Name, Frame, Jersey, Weight, LookBack));
	TestEqual(TEXT("an unknown figure becomes male"), int32(LookBack.Figure), 0);
	TestEqual(TEXT("an unknown skin becomes 4"), int32(LookBack.Skin), 4);
	TestEqual(TEXT("an unknown hairstyle becomes short"), int32(LookBack.Hairstyle), 0);
	TestEqual(TEXT("an unknown hair colour becomes brown"), int32(LookBack.HairColor), 1);
	TestEqual(TEXT("glasses are on or off"), int32(LookBack.GlassesOn), 1);
	TestEqual(TEXT("an unknown helmet becomes its slot's default"), int32(LookBack.Helmet), 0);
	TestEqual(TEXT("unknown glasses become their slot's default"), int32(LookBack.Glasses), 0);
	TestEqual(TEXT("unknown shoes become their slot's default"), int32(LookBack.Shoes), 0);

	// Snapshot: server time plus 19 B per rider
	WLNet::FSnapshot Snapshot;
	Snapshot.ServerMs = 123456;
	WLNet::FRiderState One;
	One.Id = 1;
	One.State = MakeState(1, 10, 1000.f, 0, 800, 200, 0);
	WLNet::FRiderState Two;
	Two.Id = 2;
	Two.State = MakeState(2, 5170, 2000.f, 120, 700, 180, 1, 2);
	Two.AgeMs = 87; // the place is 87 ms older than the tick that carries it (34.2)
	Two.State.HeadingCdeg = 18000; // 86.4: riding the edge backwards
	Snapshot.Riders = { One, Two };
	TArray<uint8> SnapshotBytes;
	TestTrue(TEXT("snapshot packs"), WLNet::PackSnapshot(Snapshot, SnapshotBytes));
	TestEqual(TEXT("snapshot is 4 + 1 + 2 * 19 B plus header"), SnapshotBytes.Num(), 4 + 4 + 1 + 38);
	WLNet::FSnapshot SnapBack;
	TestTrue(TEXT("snapshot unpacks"), WLNet::UnpackSnapshot(SnapshotBytes, SnapBack));
	TestEqual(TEXT("server time"), int32(SnapBack.ServerMs), 123456);
	TestEqual(TEXT("two riders"), SnapBack.Riders.Num(), 2);
	TestEqual(TEXT("edge of the second rider"), int32(SnapBack.Riders[1].State.Edge), 5170);
	TestEqual(TEXT("lateral of the second rider"), int32(SnapBack.Riders[1].State.LateralCm), 120);
	TestEqual(TEXT("age of the place"), int32(SnapBack.Riders[1].AgeMs), 87);
	TestEqual(TEXT("route of the second rider"), int32(SnapBack.Riders[1].State.Route), 2);
	TestEqual(TEXT("a fresh place has no age"), int32(SnapBack.Riders[0].AgeMs), 0);
	TestEqual(TEXT("heading of the second rider"), int32(SnapBack.Riders[1].State.HeadingCdeg), 18000);
	TestEqual(TEXT("an automatic rider faces along the road"), int32(SnapBack.Riders[0].State.HeadingCdeg), 0);

	// Rider info and welcome
	WLNet::FRiderInfo Info;
	Info.Id = 42;
	Info.Name = TEXT("Anna");
	Info.Frame = TEXT("Gravel");
	Info.Jersey = TEXT("Blau");
	Info.WeightKg = 63;
	Info.Look.Figure = 1;
	Info.Look.Skin = 8;
	Info.Look.Hairstyle = 1;
	Info.Look.HairColor = 3;
	Info.Look.GlassesOn = 1;
	Info.Look.Helmet = 1;
	Info.Look.Glasses = 2;
	Info.Look.Shoes = 1;
	WLNet::FRiderInfo Other = Info;
	Other.Id = 43;
	Other.Name = TEXT("Jürgen");
	Other.Look.Helmet = 200; // outside the slot: the reader clamps it to the slot's default
	TArray<uint8> InfoBytes;
	TestTrue(TEXT("riders pack"), WLNet::PackRiders({ Info, Other }, InfoBytes));
	TArray<WLNet::FRiderInfo> InfoBack;
	TestTrue(TEXT("riders unpack"), WLNet::UnpackRiders(InfoBytes, InfoBack));
	TestEqual(TEXT("two riders in one message"), InfoBack.Num(), 2);
	TestEqual(TEXT("rider id"), int32(InfoBack[0].Id), 42);
	TestEqual(TEXT("rider name"), InfoBack[0].Name, Info.Name);
	TestEqual(TEXT("second rider name"), InfoBack[1].Name, Other.Name);
	TestEqual(TEXT("rider figure"), int32(InfoBack[0].Look.Figure), 1);
	TestEqual(TEXT("rider skin"), int32(InfoBack[0].Look.Skin), 8);
	TestEqual(TEXT("rider hair"), int32(InfoBack[0].Look.HairColor), 3);
	TestEqual(TEXT("rider helmet"), int32(InfoBack[0].Look.Helmet), 1);
	TestEqual(TEXT("rider shoes"), int32(InfoBack[0].Look.Shoes), 1);
	TestEqual(TEXT("an out-of-range helmet in a rider info is clamped"), int32(InfoBack[1].Look.Helmet), 0);
	// 38.13: the size the chunking rests on — one info is 102 B even at its longest, so 10 of them plus
	// the counter and the header are 1025 B and fit one datagram without IP fragments
	WLNet::FRiderInfo Long = Info;
	Long.Name = TEXT("ABCDEFGHIJKLMNOPQRSTUVWX");          // 24 bytes, the longest name
	Long.Frame = TEXT("ABCDEFGHIJKLMNOPQRSTUVWXYZ012345");  // 32 bytes, the longest item id
	Long.Jersey = Long.Frame;
	TArray<WLNet::FRiderInfo> Crowd;
	for (int32 Index = 0; Index < 10; ++Index)
	{
		Crowd.Add(Long);
	}
	TArray<uint8> Bulk;
	TestTrue(TEXT("ten longest riders pack"), WLNet::PackRiders(Crowd, Bulk));
	TestEqual(TEXT("a Rider message of ten longest infos is 1025 B"), Bulk.Num(), 1025);
	InfoBytes.Pop();
	TestFalse(TEXT("a cut rider message is refused"), WLNet::UnpackRiders(InfoBytes, InfoBack));

	WLNet::FWelcome Welcome;
	Welcome.Session = 99;
	Welcome.PlayerId = 7;
	Welcome.Edge = 3;
	Welcome.DistCm = 4200.f;
	Welcome.ServerMs = 555;
	Welcome.Cookie = 0xfedcba9876543210ull;
	Welcome.Riders = { One };
	Welcome.Infos = { Info };
	TArray<uint8> WelcomeBytes;
	TestTrue(TEXT("welcome packs"), WLNet::PackWelcome(Welcome, WelcomeBytes));
	WLNet::FWelcome WelcomeBack;
	TestTrue(TEXT("welcome unpacks"), WLNet::UnpackWelcome(WelcomeBytes, WelcomeBack));
	TestEqual(TEXT("session"), int32(WelcomeBack.Session), 99);
	TestEqual(TEXT("player id"), int32(WelcomeBack.PlayerId), 7);
	TestEqual(TEXT("welcome distance"), WelcomeBack.DistCm, 4200.f);
	TestEqual(TEXT("riders in sight"), WelcomeBack.Riders.Num(), 1);
	TestEqual(TEXT("infos in sight"), WelcomeBack.Infos.Num(), 1);
	TestEqual(TEXT("info name"), WelcomeBack.Infos[0].Name, FString(TEXT("Anna")));
	TestEqual(TEXT("98.6: the welcome carries the seat's cookie"), WelcomeBack.Cookie, Welcome.Cookie);
	// The relay's Welcome: empty sight lists, then the cookie - 30 B (Server/relay_logic.py _welcome)
	WLNet::FWelcome Bare = Welcome;
	Bare.Riders.Reset();
	Bare.Infos.Reset();
	TestTrue(TEXT("bare welcome packs"), WLNet::PackWelcome(Bare, WelcomeBytes));
	TestEqual(TEXT("the relay's welcome is 30 B"), WelcomeBytes.Num(), 30);
	TestEqual(TEXT("its cookie is the last eight bytes"), int32(WelcomeBytes[22]), 0x10);
	WelcomeBytes.SetNum(22);
	WelcomeBytes[2] = 18;
	TestFalse(TEXT("a welcome without a cookie (protocol 6) is refused"), WLNet::UnpackWelcome(WelcomeBytes, WelcomeBack));

	// Ping and Pong, the base of the clock offset
	TArray<uint8> PingBytes;
	TestTrue(TEXT("ping packs"), WLNet::PackPing(1234, Cookie, PingBytes));
	TestEqual(TEXT("98.6: a ping is 16 B with its cookie"), PingBytes.Num(), 16);
	uint32 ClientMs = 0;
	CookieBack = 0;
	TestTrue(TEXT("ping unpacks"), WLNet::UnpackPing(PingBytes, ClientMs, CookieBack));
	TestEqual(TEXT("client ms"), int32(ClientMs), 1234);
	TestEqual(TEXT("ping carries the cookie"), CookieBack, Cookie);
	TArray<uint8> PongBytes;
	TestTrue(TEXT("pong packs"), WLNet::PackPong(1234, 99999, PongBytes));
	uint32 ServerMs = 0;
	TestTrue(TEXT("pong unpacks"), WLNet::UnpackPong(PongBytes, ClientMs, ServerMs));
	TestEqual(TEXT("pong echoes the client time"), int32(ClientMs), 1234);
	TestEqual(TEXT("pong carries the server time"), int32(ServerMs), 99999);

	// Header is what the relay checks before it parses
	WLNet::EMsg Type = WLNet::EMsg::Hello;
	int32 Body = 0;
	TestTrue(TEXT("header of a state"), WLNet::Header(WelcomeBytes, Type, Body));
	TestEqual(TEXT("type"), int32(Type), int32(WLNet::EMsg::Welcome));
	TestEqual(TEXT("body length"), Body, WelcomeBytes.Num() - 4);
	TestFalse(TEXT("header of two bytes is rejected"), WLNet::Header({ 1, 3 }, Type, Body));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetInterpTest, "Wattlands.Net.Interpolation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetInterpTest::RunTest(const FString& Parameters)
{
	// A rider at 8 m/s sending at 10 Hz, 5 % of the packets lost, every packet 0 to 200 ms late, some swapped.
	// Rendered at 60 Hz the position must never jump, so a lost packet reads as a short slide, not a teleport.
	// Samples are stamped with the server time they carry, which is what keeps network jitter out of the picture.
	WLNet::FInterpBuffer Buffer;
	FRandomStream Random(20261027);
	const double SpeedCmS = 800.0;
	double SendAt = 0.0;
	double LastDist = -1.0;
	float WorstJump = 0.f;
	int32 Lost = 0;
	int32 Samples = 0;
	TArray<TPair<double, WLNet::FState>> InFlight; // arrival time, state stamped with the send time
	for (int32 Frame = 0; Frame < 600; ++Frame)
	{
		const double Now = Frame / 60.0;
		while (SendAt <= Now)
		{
			if (Random.FRand() < 0.05f)
			{
				++Lost;
			}
			else
			{
				InFlight.Add(TPair<double, WLNet::FState>(SendAt + Random.FRand() * 0.2,
					MakeState(0, 5, float(SendAt * SpeedCmS), 0, uint16(SpeedCmS), 200, 0)));
			}
			SendAt += 0.1;
		}
		int32 Earliest = INDEX_NONE;
		for (int32 i = 0; i < InFlight.Num(); ++i)
		{
			if (InFlight[i].Key <= Now && (Earliest == INDEX_NONE || InFlight[i].Key < InFlight[Earliest].Key))
			{
				Earliest = i;
			}
		}
		if (Earliest != INDEX_NONE)
		{
			// The state is stamped with the send time: recover it from the distance the rider covered
			Buffer.Push(InFlight[Earliest].Value, InFlight[Earliest].Value.DistCm / SpeedCmS);
			InFlight.RemoveAt(Earliest);
		}
		const WLNet::FState Shown = Buffer.Sample(Now);
		if (LastDist >= 0.0 && Now > 0.5)
		{
			WorstJump = FMath::Max(WorstJump, FMath::Abs(Shown.DistCm - float(LastDist)));
			++Samples;
		}
		LastDist = Shown.DistCm;
	}
	AddInfo(FString::Printf(TEXT("worst jump between two frames: %.1f cm, %d frames, %d packets lost"),
		WorstJump, Samples, Lost));
	TestTrue(TEXT("5 % of the packets were lost"), Lost >= 3 && Lost <= 15);
	TestTrue(TEXT("rider is never still while packets flow"), LastDist > 5000.0);
	TestTrue(TEXT("no jump over 50 cm between two frames"), WorstJump < 50.f);

	// A single packet is shown as it is, and an empty buffer is harmless
	WLNet::FInterpBuffer Single;
	Single.Push(MakeState(0, 5, 100.f, 0, 800, 200, 0), 10.0);
	TestEqual(TEXT("one sample is held"), Single.Sample(10.05).DistCm, 100.f);
	TestEqual(TEXT("extrapolation stops after 250 ms"), Single.Sample(11.0).DistCm, 100.f + 0.25f * 800.f);
	TestEqual(TEXT("empty buffer returns zero"), WLNet::FInterpBuffer().Sample(5.0).DistCm, 0.f);

	// 86.4: a self-steered rider turned round rides its edge backwards and its places count down. Between two
	// places it slides back, a dry buffer carries it on backwards, and the heading turns the short way across
	// 180 degrees instead of spinning back through 0
	WLNet::FInterpBuffer Backwards;
	WLNet::FState BackFrom = MakeState(0, 5, 9000.f, 0, 400, 200, 0);
	BackFrom.HeadingCdeg = 17000;
	WLNet::FState BackTo = MakeState(0, 5, 8960.f, 0, 400, 200, 0);
	BackTo.HeadingCdeg = -17000;
	Backwards.Push(BackFrom, 10.0);
	Backwards.Push(BackTo, 10.1);
	TestEqual(TEXT("a rider riding back slides back between two places"), Backwards.Sample(10.15).DistCm, 8980.f);
	TestEqual(TEXT("the heading turns the short way across 180 degrees"), FMath::Abs(int32(Backwards.Sample(10.15).HeadingCdeg)), 18000);
	TestNearlyEqual(TEXT("a dry buffer carries a rider riding back on backwards"), Backwards.Sample(10.25).DistCm, 8940.f, 0.5f);
	TestEqual(TEXT("its wheel still turns forwards"), int32(Backwards.Sample(10.25).SpeedCmS), 400);
	WLNet::FInterpBuffer TurnedSingle;
	WLNet::FState Turned = MakeState(0, 5, 100.f, 0, 800, 200, 0);
	Turned.HeadingCdeg = 18000;
	TurnedSingle.Push(Turned, 10.0);
	TestNearlyEqual(TEXT("without a measured pace the reported speed carries a turned rider backwards"),
		TurnedSingle.Sample(10.15).DistCm, 100.f - 0.05f * 800.f, 0.5f);
	// 86.5: the smoothed pace follows a U-turn at once. The first place after the turn still lies ahead (the arc
	// of the turn), smoothing alone would carry the rider on forwards at 370 cm/s; facing back it holds its place
	WLNet::FInterpBuffer UTurn;
	UTurn.Push(MakeState(0, 5, 9000.f, 0, 400, 200, 0), 10.0);
	UTurn.Push(MakeState(0, 5, 9040.f, 0, 400, 200, 0), 10.1);
	UTurn.Push(MakeState(0, 5, 9080.f, 0, 400, 200, 0), 10.2);
	WLNet::FState Round = MakeState(0, 5, 9100.f, 0, 200, 200, 0);
	Round.HeadingCdeg = 18000;
	UTurn.Push(Round, 10.3);
	TestNearlyEqual(TEXT("a rider just turned round is not carried on forwards"), UTurn.Sample(10.45).DistCm, 9100.f, 0.5f);

	// A client whose clock runs slower than the wall clock (measured 28.10.2026: -benchmark draws 12.6 frames a
	// second, so 0.42 s of game time per second) reports 945 cm/s while its places travel 400 cm/s of wall time.
	// Carrying the rider on at the reported speed shot it 30 cm ahead and the next packet snapped it back, three
	// times a second — the judder the players saw.
	WLNet::FInterpBuffer Slow;
	Slow.Push(MakeState(0, 5, 9000.f, 0, 945, 250, 0), 10.0);
	Slow.Push(MakeState(0, 5, 9040.f, 0, 945, 250, 0), 10.1);
	// Target 10.15: 50 ms past the newest place, which would be 9040 + 0.05 * 945 at the reported speed
	TestTrue(TEXT("a dry buffer carries on with the pace its own places show"),
		FMath::Abs(Slow.Sample(10.25).DistCm - 9060.f) < 1.f);

	// The places step with the sender's frames, so a single pair swings by a third even at a steady pace. The
	// carried pace is smoothed over the last places, not taken from the last pair alone (which would be 33 cm)
	WLNet::FInterpBuffer Steps;
	Steps.Push(MakeState(0, 5, 9000.f, 0, 400, 250, 0), 10.0);
	Steps.Push(MakeState(0, 5, 9033.f, 0, 400, 250, 0), 10.1); // 330 cm/s
	Steps.Push(MakeState(0, 5, 9099.f, 0, 400, 250, 0), 10.2); // 660 cm/s
	Steps.Push(MakeState(0, 5, 9132.f, 0, 400, 250, 0), 10.3); // 330 cm/s
	Steps.Push(MakeState(0, 5, 9198.f, 0, 400, 250, 0), 10.4); // 660 cm/s
	const float Carried = Steps.Sample(10.55).DistCm - 9198.f;
	TestTrue(TEXT("the carried pace is smoothed instead of following the last pair"),
		Carried > 15.f && Carried < 26.f);

	// A jump is not carried on either: the dry tail holds the newest place instead of shooting 5 m ahead
	WLNet::FInterpBuffer Teleport;
	Teleport.Push(MakeState(0, 5, 1000.f, 0, 800, 250, 0), 10.0);
	Teleport.Push(MakeState(0, 5, 4000.f, 0, 800, 250, 0), 10.1); // 30 m in a tenth of a second
	TestEqual(TEXT("a jump is not carried on"), Teleport.Sample(10.25).DistCm, 4000.f);

	// A late packet does not turn the rider around
	WLNet::FInterpBuffer Late;
	Late.Push(MakeState(1, 5, 1000.f, 0, 800, 200, 0), 10.1);
	Late.Push(MakeState(0, 5, 900.f, 0, 800, 200, 0), 10.0);
	TestEqual(TEXT("late packet is ignored"), Late.Newest.DistCm, 1000.f);
	TestEqual(TEXT("late packet does not become the previous sample"), Late.Previous.DistCm, 1000.f);

	// A rider that stops reports the same place again, with a newer measuring time: a sample of zero length.
	// It moves the window on without moving the rider — neither back over the old segment (a stop would show a
	// step backwards) nor, when the rider starts again, the whole first step in one frame.
	WLNet::FInterpBuffer Stop;
	Stop.Push(MakeState(0, 5, 920.f, 0, 800, 200, 0), 10.0);
	Stop.Push(MakeState(0, 5, 1000.f, 0, 800, 200, 0), 10.1);
	TestEqual(TEXT("rolling, half a tick later the rider is halfway"), Stop.Sample(10.15).DistCm, 960.f);
	Stop.Push(MakeState(0, 5, 1000.f, 0, 800, 900, 0), 10.2); // stopped, newer measuring time and power
	TestEqual(TEXT("a rider that stops does not rewind"), Stop.Sample(10.2).DistCm, 1000.f);
	TestEqual(TEXT("a repeated place takes over the power"), int32(Stop.Newest.Watts), 900);
	Stop.Push(MakeState(0, 5, 1080.f, 0, 800, 900, 0), 10.3); // and moves on
	TestEqual(TEXT("the first step after a standstill slides over one tick"),
		Stop.Sample(10.35).DistCm, 1000.f + 0.5f * 80.f);

	// The relay resends its last place with the time it was measured: that is the same anchor again, not a
	// sample. The place and its time stay, power and lane are taken over.
	WLNet::FInterpBuffer Resend;
	Resend.Push(MakeState(0, 5, 920.f, 0, 800, 200, 0), 10.0);
	Resend.Push(MakeState(0, 5, 1000.f, 0, 800, 200, 0), 10.1);
	Resend.Push(MakeState(0, 5, 1000.f, 60, 800, 900, 80), 10.1);
	TestTrue(TEXT("a resent place does not become a sample"), Resend.NewestAt == 10.1);
	TestEqual(TEXT("a resent place takes over the power"), int32(Resend.Newest.Watts), 900);
	TestEqual(TEXT("and the lane"), int32(Resend.Newest.LateralCm), 60);
	TestEqual(TEXT("a resent place keeps what is shown"), Resend.Sample(10.15).DistCm, 960.f);
	// Older than the newest sample: a late packet changes nothing at all
	Resend.Push(MakeState(0, 5, 1000.f, 0, 400, 100, 80), 9.9);
	TestEqual(TEXT("a late repeat does not touch the speed"), int32(Resend.Newest.SpeedCmS), 800);
	TestEqual(TEXT("a late repeat does not touch the power"), int32(Resend.Newest.Watts), 900);

	// The relay stamps a snapshot on every 10 Hz tick with whatever place it has, so a lost report comes back as
	// the old place, stamped a tick late. The place itself says how old it is (34.2); stamped with that, the
	// rider rolls evenly — every tenth of a second its 80 cm, nothing less and nothing more, even with one
	// report in twenty lost. Without the age the shown speed alternated between nothing and double.
	WLNet::FInterpBuffer Relay;
	FRandomStream RelayRandom(20261028);
	const double RelaySpeed = 800.0;
	double RelaySendAt = 0.0;
	double MeasuredAt = 0.0;
	float LastReported = 0.f;
	double TickAt = 0.0;
	float MinSpan = 1e9f;
	float MaxSpan = 0.f;
	TArray<float> Shown;
	for (int32 Frame = 0; Frame <= 400; ++Frame) // 6.7 s at 60 Hz
	{
		const double Now = Frame / 60.0;
		if (Now >= RelaySendAt - 1e-9) // the client's fixed 10 Hz send grid
		{
			if (RelayRandom.FRand() >= 0.05f) // a lost report: the relay keeps the old place and its time
			{
				LastReported = float(Now * RelaySpeed);
				MeasuredAt = Now;
			}
			RelaySendAt += 0.1;
		}
		while (TickAt <= Now)
		{
			Relay.Push(MakeState(0, 5, LastReported, 0, uint16(RelaySpeed), 250, 0), MeasuredAt);
			TickAt += 0.1;
		}
		Shown.Add(Relay.Sample(Now).DistCm);
		if (Frame >= 36)
		{
			const float Span = Shown[Frame] - Shown[Frame - 6]; // what the rider covered in a tenth of a second
			MinSpan = FMath::Min(MinSpan, Span);
			MaxSpan = FMath::Max(MaxSpan, Span);
		}
	}
	AddInfo(FString::Printf(TEXT("per tenth of a second the shown rider covers %.1f to %.1f cm, at 8 m/s it is 80"),
		MinSpan, MaxSpan));
	// The acceptance was "80 cm per tenth of a second, nothing below, nothing doubled": the spans hold that,
	// so the band only leaves room for the rounding of the relay's 10 Hz grid against the 60 fps client
	TestTrue(TEXT("a repeated place never stops the rider"), MinSpan > 75.f);
	TestTrue(TEXT("and never makes it run at double speed"), MaxSpan < 85.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetEdgeCrossingTest, "Wattlands.Net.InterpolationAcrossEdges",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetEdgeCrossingTest::RunTest(const FString& Parameters)
{
	// A city lap out of three short edges (6, 5 and 7 m). A rider at 25 km/h changes the edge about once a
	// second. The road is one continuous line; only the pair (edge, distance) jumps at a boundary, so the
	// shown position must slide across it — a sample taken right after the boundary may not be ahead of the
	// last one by more than a frame's worth of travel.
	const TArray<float> Lengths = { 600.f, 500.f, 700.f };
	auto ToLap = [&Lengths](const WLNet::FState& In) -> float
	{
		float Cm = In.DistCm;
		for (int32 i = 0; i < Lengths.Num() && i < int32(In.Edge); ++i)
		{
			Cm += Lengths[i];
		}
		return Cm;
	};
	auto AtLap = [&Lengths](float Cm, uint8 Seq, uint16 SpeedCmS) -> WLNet::FState
	{
		uint16 Edge = 0;
		while (Edge + 1 < Lengths.Num() && Cm > Lengths[Edge])
		{
			Cm -= Lengths[Edge];
			++Edge;
		}
		return MakeState(Seq, Edge, Cm, 0, SpeedCmS, 250, 0);
	};

	WLNet::FInterpBuffer Buffer;
	const WLNet::FLapMap Map = WLNet::BuildLapMap({ 0, 1, 2 }, Lengths);
	TestEqual(TEXT("the lap is 18 m long"), Map.Total, 1800.f);
	float LapCm = 0.f;
	TestTrue(TEXT("an edge on the lap converts"), Map.ToLap(MakeState(0, 1, 100.f, 0, 0, 0, 0), LapCm));
	TestEqual(TEXT("its start is the first edge's length"), LapCm, 700.f);
	TestFalse(TEXT("an edge off the lap does not"), Map.ToLap(MakeState(0, 9, 100.f, 0, 0, 0, 0), LapCm));
	int32 BackEdge = INDEX_NONE;
	float BackCm = 0.f;
	const WLNet::FState Back = Map.FromLap(1750.f, MakeState(0, 0, 0.f, 0, 0, 0, 0));
	BackEdge = Back.Edge;
	BackCm = Back.DistCm;
	TestEqual(TEXT("1750 cm lie on the third edge"), int32(BackEdge), 2);
	TestEqual(TEXT("and 650 cm into it"), BackCm, 650.f);
	const WLNet::FState Wrapped = Map.FromLap(1810.f, MakeState(0, 0, 0.f, 0, 0, 0, 0));
	TestEqual(TEXT("past the line the lap starts again"), int32(Wrapped.Edge), 0);
	TestEqual(TEXT("10 cm in"), Wrapped.DistCm, 10.f);

	const double SpeedCmS = 700.0;
	double NextSend = 0.0;
	double LastLap = -1.0;
	uint16 LastEdge = 0;
	float Worst = 0.f;
	float WorstWithoutMap = 0.f;
	int32 Crossings = 0;
	for (int32 Frame = 0; Frame <= 144; ++Frame) // 2.4 s at 60 Hz, 16.8 m: both boundaries are crossed
	{
		const double Now = Frame / 60.0;
		while (NextSend <= Now + 1e-9)
		{
			Buffer.Push(AtLap(float(NextSend * SpeedCmS), uint8(NextSend * 10.0), uint16(SpeedCmS)), NextSend, &Map);
			NextSend += 0.1;
		}
		const WLNet::FState Shown = Buffer.Sample(Now, &Map);
		const float ShownLap = ToLap(Shown);
		if (LastLap >= 0.0 && Now > 0.5)
		{
			Worst = FMath::Max(Worst, FMath::Abs(ShownLap - float(LastLap)));
			WorstWithoutMap = FMath::Max(WorstWithoutMap, FMath::Abs(ToLap(Buffer.Sample(Now)) - float(LastLap)));
			Crossings += Shown.Edge != LastEdge ? 1 : 0;
		}
		LastLap = ShownLap;
		LastEdge = Shown.Edge;
	}
	AddInfo(FString::Printf(TEXT("worst step between two frames across %d edge changes: %.1f cm on the lap, "
		"%.1f cm without it (a frame is %.1f cm)"), Crossings, Worst, WorstWithoutMap, SpeedCmS / 60.0));
	TestEqual(TEXT("the rider changed edge twice"), Crossings, 2);
	TestTrue(TEXT("without the lap the rider steps at every boundary"), WorstWithoutMap > 50.f);
	TestTrue(TEXT("no step over 50 cm between two frames at an edge change"), Worst < 50.f);

	// Across the lap line the ride continues at the lap's start, not back at its end
	WLNet::FInterpBuffer Line;
	Line.Push(AtLap(1750.f, 20, uint16(SpeedCmS)), 10.0);
	Line.Push(AtLap(1810.f, 21, uint16(SpeedCmS)), 10.1);
	const WLNet::FState Slid = Line.Sample(10.15, &Map);
	TestEqual(TEXT("half way across the line is still the last edge"), int32(Slid.Edge), 2);
	TestEqual(TEXT("30 cm before the line"), Slid.DistCm, 680.f);

	// A dry buffer carries the rider on with its own speed, over the lap line as well
	WLNet::FInterpBuffer Dry;
	Dry.Push(AtLap(1700.f, 9, uint16(SpeedCmS)), 10.0);
	const WLNet::FState Rolled = Dry.Sample(10.35, &Map);
	TestEqual(TEXT("the extrapolation crosses the lap line"), int32(Rolled.Edge), 0);
	TestEqual(TEXT("and 75 cm into the first edge"), Rolled.DistCm, 75.f);

	// The pace is measured across the lap line as well: 110 cm forward in a tick, not 1690 cm back
	WLNet::FInterpBuffer Wrapping;
	Wrapping.Push(AtLap(1700.f, 30, uint16(SpeedCmS)), 10.0, &Map);
	Wrapping.Push(AtLap(1810.f, 31, uint16(SpeedCmS)), 10.1, &Map);
	const WLNet::FState Over = Wrapping.Sample(10.25, &Map);
	TestEqual(TEXT("a dry buffer rolls on across the lap line"), int32(Over.Edge), 0);
	TestEqual(TEXT("at the pace its own places show"), Over.DistCm, 65.f);

	// 48.4: a braking rider's last place still reports the old speed. The wheel has to turn with the pace the
	// two places measured — 50 cm in a tenth of a second, not the 1000 cm/s still in the state — also when the
	// place is slid along the route's line: FromLap would carry the reported speed over otherwise
	WLNet::FInterpBuffer Braking;
	Braking.Push(AtLap(100.f, 50, uint16(1000)), 10.0, &Map);
	Braking.Push(AtLap(150.f, 51, uint16(1000)), 10.1, &Map);
	const WLNet::FState Coasted = Braking.Sample(10.25, &Map);
	TestEqual(TEXT("a dry buffer reports the pace its places measured"), int32(Coasted.SpeedCmS), 500);
	TestEqual(TEXT("and still carries the rider on along the line"), Coasted.DistCm, 175.f);

	// A jump the road cannot explain (a spawn, a race start, a corrected rider) is shown as it is, not slid
	const TArray<float> Long = { 20000.f, 20000.f, 700.f };
	const WLNet::FLapMap LongMap = WLNet::BuildLapMap({ 0, 1, 2 }, Long);
	WLNet::FInterpBuffer Jump;
	Jump.Push(MakeState(0, 0, 19000.f, 0, 700, 250, 0), 10.0);
	Jump.Push(MakeState(1, 1, 19000.f, 0, 700, 250, 0), 10.1); // 200 m further on, in a tenth of a second
	const WLNet::FState Stepped = Jump.Sample(10.15, &LongMap);
	TestEqual(TEXT("a jump over 100 m shows the newest state"), int32(Stepped.Edge), 1);
	TestEqual(TEXT("and is not slid along the lap"), Stepped.DistCm, 19000.f);

	// An edge off the lap (a side path) keeps the old step instead of landing somewhere on the lap
	WLNet::FInterpBuffer Off;
	Off.Push(MakeState(0, 9, 100.f, 0, 700, 250, 0), 10.0);
	Off.Push(MakeState(1, 10, 100.f, 0, 700, 250, 0), 10.1);
	TestEqual(TEXT("an edge off the lap steps as before"), int32(Off.Sample(10.15, &Map).Edge), 10);

	// 48.3: two routes are two lines, even where they share edges. The first rider turns off onto a side path;
	// its place belongs to route 1, the second's to the ring. Slid along one line the first would cross the
	// grass between the two — so a change of route steps to the newest place instead.
	WLNet::FInterpBuffer Branch;
	Branch.Push(AtLap(1700.f, 40, uint16(SpeedCmS)), 10.0);
	WLNet::FState OffRoute = AtLap(300.f, 41, uint16(SpeedCmS));
	OffRoute.Route = 1;
	Branch.Push(OffRoute, 10.1);
	const WLNet::FState Turned = Branch.Sample(10.15, &Map);
	TestEqual(TEXT("a change of route is not slid along the lap"), int32(Turned.Edge), 0);
	TestEqual(TEXT("but shown where the rider reports it"), Turned.DistCm, 300.f);

	// 48.3: a route rides its feeder before the lap — a point-to-point course never laps the ring, so its line
	// has to carry the feeder or the rider steps along it again. A side-path lap brings the feeder's end round
	// itself; that end stays on the lap, so the round has no seam.
	const TArray<float> Five = { 600.f, 500.f, 700.f, 400.f, 300.f };
	const WLNet::FLapMap Course = WLNet::BuildRouteMap({ 0, 1 }, { 3, 4 }, Five);
	TestEqual(TEXT("the feeder is on the line"), Course.Total, 1800.f);
	float FeederCm = -1.f;
	TestTrue(TEXT("a place on the feeder converts"), Course.ToLap(MakeState(0, 0, 100.f, 0, 0, 0, 0), FeederCm));
	TestEqual(TEXT("100 cm into the first feeder edge"), FeederCm, 100.f);
	float SideCm = -1.f;
	TestTrue(TEXT("a place past the feeder converts"), Course.ToLap(MakeState(0, 3, 50.f, 0, 0, 0, 0), SideCm));
	TestEqual(TEXT("the side path follows the feeder"), SideCm, 1150.f);
	const WLNet::FLapMap Ring = WLNet::BuildRouteMap({ 0, 1 }, { 3, 4, 0, 1 }, Five);
	TestEqual(TEXT("a feeder edge the lap carries is not prepended"), Ring.Total, 1800.f);
	float RoundCm = -1.f;
	TestTrue(TEXT("it keeps its place on the lap"), Ring.ToLap(MakeState(0, 0, 100.f, 0, 0, 0, 0), RoundCm));
	TestEqual(TEXT("700 cm into the third lap edge"), RoundCm, 800.f);
	const WLNet::FState Closed = Ring.FromLap(1800.f, MakeState(0, 0, 0.f, 0, 0, 0, 0));
	TestEqual(TEXT("past its end the line is back at its start"), int32(Closed.Edge), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetChatTest, "Wattlands.Net.Chat",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetChatTest::RunTest(const FString& Parameters)
{
	// The relay answers GET /chat with this shape; names and text are UTF-8, a line knows its sender
	TArray<WLNet::FChatLine> Lines;
	TestTrue(TEXT("chat lines parse"), WLNet::UnpackChat(
		TEXT("{\"lines\":[{\"seq\":7,\"id\":3,\"name\":\"J\u00fcrgen\",\"text\":\"Hallo Runde\"}]}"), Lines));
	TestEqual(TEXT("one line"), Lines.Num(), 1);
	TestEqual(TEXT("sequence number"), int32(Lines[0].Seq), 7);
	TestEqual(TEXT("sender id"), int32(Lines[0].From), 3);
	TestEqual(TEXT("umlaut survives"), Lines[0].Name, FString(TEXT("Jürgen")));
	TestEqual(TEXT("text"), Lines[0].Text, FString(TEXT("Hallo Runde")));

	// Nothing to say is an empty list, not an error; an error answer of the relay is no list at all
	TArray<WLNet::FChatLine> Empty;
	TestTrue(TEXT("empty list parses"), WLNet::UnpackChat(TEXT("{\"lines\":[]}"), Empty));
	TestEqual(TEXT("no lines"), Empty.Num(), 0);
	TestFalse(TEXT("error answer is rejected"), WLNet::UnpackChat(TEXT("{\"error\":\"rate\"}"), Lines));
	TestFalse(TEXT("missing field is rejected"), WLNet::UnpackChat(TEXT("{\"lines\":[{\"seq\":1}]}"), Lines));
	TestFalse(TEXT("garbage is rejected"), WLNet::UnpackChat(TEXT("no json"), Lines));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetRaceTest, "Wattlands.Net.Race",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetRaceTest::RunTest(const FString& Parameters)
{
	// 11.5: the relay answers /race with the state, the countdown to its gun, the lap and the results
	WLNet::FRaceInfo Info;
	TestTrue(TEXT("race answer parses"), WLNet::UnpackRace(TEXT("{\"state\":\"lineup\",\"start_in\":30.0,"
		"\"length_m\":25927.4,\"entries\":2,\"joined\":true,\"place\":0,\"seconds\":0,\"results\":[]}"), Info));
	TestTrue(TEXT("lineup"), Info.bLineup);
	TestEqual(TEXT("gun in 30 s"), Info.StartInS, 30.f);
	TestEqual(TEXT("two starters"), Info.Entries, 2);
	TestTrue(TEXT("joined"), Info.bJoined);
	TestEqual(TEXT("no place yet"), Info.Place, 0);
	TestTrue(TEXT("no results yet"), Info.Results.IsEmpty());

	// Racing: the order is the relay's, the names are UTF-8 and both clients read the same list
	TestTrue(TEXT("racing answer parses"), WLNet::UnpackRace(TEXT("{\"state\":\"racing\",\"start_in\":0,"
		"\"length_m\":1000,\"entries\":2,\"joined\":true,\"place\":2,\"seconds\":123.4,\"results\":["
		"{\"place\":1,\"id\":3,\"name\":\"Jürgen\",\"seconds\":120.5},"
		"{\"place\":2,\"id\":7,\"name\":\"Du\",\"seconds\":123.4}]}"), Info));
	TestFalse(TEXT("racing"), Info.bLineup);
	TestEqual(TEXT("two results"), Info.Results.Num(), 2);
	TestEqual(TEXT("winner"), Info.Results[0].Name, FString(TEXT("Jürgen")));
	TestEqual(TEXT("winner time"), Info.Results[0].Seconds, 120.5f);
	TestEqual(TEXT("own place"), Info.Place, 2);

	// An error answer and a missing field are no race, not half a one
	TestFalse(TEXT("error answer is rejected"), WLNet::UnpackRace(TEXT("{\"error\":\"no session\"}"), Info));
	TestFalse(TEXT("missing field is rejected"), WLNet::UnpackRace(TEXT("{\"state\":\"lineup\",\"results\":[]}"), Info));
	TestFalse(TEXT("garbage is rejected"), WLNet::UnpackRace(TEXT("no json"), Info));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetCredentialsTest, "Wattlands.Net.Credentials",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetCredentialsTest::RunTest(const FString& Parameters)
{
	// 48.1: a password goes out over TLS, or to a relay on this machine — never in clear to a remote one
	TestTrue(TEXT("https is fine"), WLNet::PasswordAllowed(TEXT("https://relay.example.com:47801")));
	TestTrue(TEXT("loopback"), WLNet::PasswordAllowed(TEXT("http://127.0.0.1:47801")));
	TestTrue(TEXT("localhost"), WLNet::PasswordAllowed(TEXT("http://localhost:47801")));
	TestTrue(TEXT("localhost without a port"), WLNet::PasswordAllowed(TEXT("http://localhost")));
	TestTrue(TEXT("localhost with a path"), WLNet::PasswordAllowed(TEXT("http://localhost:47801/api")));
	TestTrue(TEXT("IPv6 loopback"), WLNet::PasswordAllowed(TEXT("http://[::1]:47801")));
	TestTrue(TEXT("empty base is the local default"), WLNet::PasswordAllowed(TEXT("")));
	TestFalse(TEXT("remote over http"), WLNet::PasswordAllowed(TEXT("http://192.168.1.10:47801")));
	TestFalse(TEXT("hostname over http"), WLNet::PasswordAllowed(TEXT("http://relay.example.com:47801")));
	// A host that only starts like the loopback is not the loopback
	TestFalse(TEXT("lookalike host"), WLNet::PasswordAllowed(TEXT("http://localhost.example.com:47801")));
	TestFalse(TEXT("userinfo hides the host"), WLNet::PasswordAllowed(TEXT("http://localhost:47801@evil.example.com")));
	TestFalse(TEXT("backslash hides the host"), WLNet::PasswordAllowed(TEXT("http://localhost\\@evil.example.com")));
	TestFalse(TEXT("junk after the IPv6 bracket"), WLNet::PasswordAllowed(TEXT("http://[::1]evil.example.com")));
	TestFalse(TEXT("scheme written oddly"), WLNet::PasswordAllowed(TEXT("ftp://relay.example.com")));

	// 98.6: the Hello carries a seat key from POST /seat (over TLS), not the 30-day token
	FString Key;
	int32 RelayVersion = -1;
	TestTrue(TEXT("seat key answer"), WLNet::UnpackSeatKey(TEXT("{\"key\": \"0123456789abcdef0123456789abcdef\", \"ttl\": 60}"), Key, RelayVersion));
	TestEqual(TEXT("86.4: a relay before 86.4 names no version"), RelayVersion, 0);
	TestTrue(TEXT("seat key answer with version"), WLNet::UnpackSeatKey(TEXT("{\"key\": \"0123456789abcdef0123456789abcdef\", \"ttl\": 60, \"version\": 8}"), Key, RelayVersion));
	TestEqual(TEXT("86.4: the relay's protocol version"), RelayVersion, 8);
	TestEqual(TEXT("seat key"), Key, FString(TEXT("0123456789abcdef0123456789abcdef")));
	TestFalse(TEXT("no key in the answer"), WLNet::UnpackSeatKey(TEXT("{\"error\": \"no token\"}"), Key, RelayVersion));
	TestFalse(TEXT("an empty key"), WLNet::UnpackSeatKey(TEXT("{\"key\": \"\"}"), Key, RelayVersion));
	TestFalse(TEXT("a key longer than the Hello's field"), WLNet::UnpackSeatKey(TEXT("{\"key\": \"0123456789abcdef0123456789abcdef0\"}"), Key, RelayVersion));
	TestFalse(TEXT("no JSON"), WLNet::UnpackSeatKey(TEXT("<html>"), Key, RelayVersion));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLNetClockTest, "Wattlands.Net.Clock",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLNetClockTest::RunTest(const FString& Parameters)
{
	// 54.5: the two clocks are set ten seconds apart first, so each check can only pass on its own clock
	const double GameTime = FApp::GetCurrentTime();
	const bool bWasBenchmarking = FApp::IsBenchmarking();
	const bool bWasFixedStep = FApp::UseFixedTimeStep();
	FApp::SetCurrentTime(FPlatformTime::Seconds() - 10.0);
	FApp::SetBenchmarking(false);
	FApp::SetUseFixedTimeStep(false);
	// An ordinary session lives on the wall clock, the one the relay stamps its places with
	TestFalse(TEXT("an ordinary session is no fixed-step session"), WLNet::IsFixedClock());
	TestTrue(TEXT("an ordinary session runs on the wall clock"),
		FMath::Abs(WLNet::NetClock() - FPlatformTime::Seconds()) < 0.05);
	// A benchmark session advances one fixed step per frame while the wall clock runs at render speed; there
	// the game clock is the real time, otherwise the riders next to the bike pedal six times too fast
	FApp::SetBenchmarking(true);
	TestTrue(TEXT("a benchmark session is a fixed-step session"), WLNet::IsFixedClock());
	TestTrue(TEXT("a benchmark session runs on the game clock"),
		FMath::Abs(WLNet::NetClock() - FApp::GetCurrentTime()) < 0.0001);
	// -UseFixedTimeStep / -Deterministic step the same way without the benchmark flag
	FApp::SetBenchmarking(false);
	FApp::SetUseFixedTimeStep(true);
	TestTrue(TEXT("a fixed time step is a fixed-step session"), WLNet::IsFixedClock());
	TestTrue(TEXT("a fixed time step runs on the game clock"),
		FMath::Abs(WLNet::NetClock() - FApp::GetCurrentTime()) < 0.0001);
	FApp::SetUseFixedTimeStep(bWasFixedStep);
	FApp::SetBenchmarking(bWasBenchmarking);
	FApp::SetCurrentTime(GameTime);
	return true;
}

#endif
