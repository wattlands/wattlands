#include "WLNet.h"
#include "Mac/WLKeychain.h"
#include "WLProfile.h"
#include "WLSettings.h"
#include "WLWorlds.h"
#include "Misc/App.h"
#include "Common/UdpSocketBuilder.h"
#include "Common/UdpSocketReceiver.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "EngineUtils.h"
#include "WLRoad.h"

namespace
{
	constexpr int32 HeaderBytes = 4;
	constexpr uint16 MaxBody = 8192; // largest today: a Rider message of 10 infos, 1025 B
	constexpr uint8 MaxName = 24;
	constexpr uint8 MaxItem = 32;
	constexpr uint8 MaxToken = 32; // 11.6: token_urlsafe(24) is exactly 32 characters

	struct FWriter
	{
		TArray<uint8>& Data;
		explicit FWriter(TArray<uint8>& In) : Data(In) {}
		void U8(uint8 Value) { Data.Add(Value); }
		void U16(uint16 Value) { Data.Add(uint8(Value & 0xff)); Data.Add(uint8(Value >> 8)); }
		void U32(uint32 Value) { for (int32 i = 0; i < 4; ++i) { Data.Add(uint8((Value >> (8 * i)) & 0xff)); } }
		void U64(uint64 Value) { U32(uint32(Value)); U32(uint32(Value >> 32)); }
		void I16(int16 Value) { U16(uint16(Value)); }
		void F32(float Value) { uint32 Bits = 0; FMemory::Memcpy(&Bits, &Value, 4); U32(Bits); }
		void Str(const FString& Value, uint8 Max)
		{
			FTCHARToUTF8 Utf8(*Value);
			const int32 Count = FMath::Min(Utf8.Length(), int32(Max));
			U8(uint8(Count));
			Data.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Count);
		}
	};

	struct FReader
	{
		const TArray<uint8>& Data;
		int32 Pos = 0;
		bool bOk = true;
		explicit FReader(const TArray<uint8>& In) : Data(In) {}
		bool Left(int32 Count) { if (Pos + Count > Data.Num()) { bOk = false; return false; } return true; }
		uint8 U8() { if (!Left(1)) { return 0; } return Data[Pos++]; }
		uint16 U16() { if (!Left(2)) { return 0; } const uint16 Value = uint16(Data[Pos]) | (uint16(Data[Pos + 1]) << 8); Pos += 2; return Value; }
		uint32 U32() { if (!Left(4)) { return 0; } uint32 Value = 0; for (int32 i = 0; i < 4; ++i) { Value |= uint32(Data[Pos + i]) << (8 * i); } Pos += 4; return Value; }
		uint64 U64() { const uint64 Low = U32(); return Low | (uint64(U32()) << 32); }
		int16 I16() { return int16(U16()); }
		float F32() { const uint32 Bits = U32(); float Value = 0.f; FMemory::Memcpy(&Value, &Bits, 4); return Value; }
		FString Str(uint8 Max)
		{
			const uint8 Count = U8();
			if (Count > Max || !Left(Count)) { bOk = false; return FString(); }
			// An empty string may sit exactly at the end of the buffer, where &Data[Pos] is out of range
			const ANSICHAR* Text = Count > 0 ? reinterpret_cast<const ANSICHAR*>(&Data[Pos]) : "";
			FUTF8ToTCHAR Converted(Text, Count);
			Pos += Count;
			return FString(Converted.Length(), Converted.Get());
		}
	};

	void Begin(TArray<uint8>& Out, WLNet::EMsg Type)
	{
		Out.Reset();
		FWriter Write(Out);
		Write.U8(WLNet::Version);
		Write.U8(uint8(Type));
		Write.U16(0); // body length, filled in by End
	}

	void End(TArray<uint8>& Out)
	{
		const uint16 Body = uint16(FMath::Max(Out.Num() - HeaderBytes, 0));
		Out[2] = uint8(Body & 0xff);
		Out[3] = uint8(Body >> 8);
	}

	// Header check shared by the unpack functions; leaves the reader at the first body byte
	bool Open(const TArray<uint8>& In, WLNet::EMsg Expected, FReader& Read)
	{
		WLNet::EMsg Type = WLNet::EMsg::Hello;
		int32 Body = 0;
		if (!WLNet::Header(In, Type, Body) || Type != Expected || Body != In.Num() - HeaderBytes)
		{
			return false;
		}
		Read.Pos = HeaderBytes;
		return true;
	}

	void WriteRider(FWriter& Write, const WLNet::FRiderState& Rider)
	{
		Write.U16(Rider.Id);
		Write.U16(Rider.State.Edge);
		Write.F32(Rider.State.DistCm);
		Write.I16(Rider.State.LateralCm);
		Write.U16(Rider.State.SpeedCmS);
		Write.U16(Rider.State.Watts);
		Write.U8(Rider.State.Gesture);
		Write.U8(Rider.State.Route);
		Write.U8(Rider.AgeMs);
		Write.I16(Rider.State.HeadingCdeg); // 86.4
	}

	// Name and look of one rider: in the Welcome and, for every rider in sight at once, in the Rider message
	// 38.13: eight fixed bytes, one index per part (WLGear::FLook)
	void WriteLook(FWriter& Write, const WLGear::FLook& Look)
	{
		Write.U8(Look.Figure);
		Write.U8(Look.Skin);
		Write.U8(Look.Hairstyle);
		Write.U8(Look.HairColor);
		Write.U8(Look.GlassesOn);
		Write.U8(Look.Helmet);
		Write.U8(Look.Glasses);
		Write.U8(Look.Shoes);
	}

	void WriteInfo(FWriter& Write, const WLNet::FRiderInfo& Info)
	{
		Write.U16(Info.Id);
		Write.U8(Info.WeightKg);
		Write.Str(Info.Name, MaxName);
		Write.Str(Info.Frame, MaxItem);
		Write.Str(Info.Jersey, MaxItem);
		WriteLook(Write, Info.Look);
	}

	// 11.4: the chat endpoints take one small JSON object each, built here so escaping is not done by hand
	FString Json(const TSharedRef<FJsonObject>& Object)
	{
		FString Text;
		const TSharedRef<TJsonWriter<>> Write = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Object, Write);
		return Text;
	}

	WLNet::FRiderState ReadRider(FReader& Read)
	{
		WLNet::FRiderState Rider;
		Rider.Id = Read.U16();
		Rider.State.Edge = Read.U16();
		Rider.State.DistCm = Read.F32();
		Rider.State.LateralCm = Read.I16();
		Rider.State.SpeedCmS = Read.U16();
		Rider.State.Watts = Read.U16();
		Rider.State.Gesture = Read.U8();
		Rider.State.Route = Read.U8();
		Rider.AgeMs = Read.U8();
		Rider.State.HeadingCdeg = Read.I16(); // 86.4
		return Rider;
	}

	// 38.13: a foreign look is not rejected, only brought back into its tables: the rider then wears the
	// defaults of the parts this build does not know
	WLGear::FLook ReadLook(FReader& Read)
	{
		WLGear::FLook Look;
		Look.Figure = Read.U8();
		Look.Skin = Read.U8();
		Look.Hairstyle = Read.U8();
		Look.HairColor = Read.U8();
		Look.GlassesOn = Read.U8();
		Look.Helmet = Read.U8();
		Look.Glasses = Read.U8();
		Look.Shoes = Read.U8();
		return WLGear::ClampLook(Look);
	}

	WLNet::FRiderInfo ReadInfo(FReader& Read)
	{
		WLNet::FRiderInfo Info;
		Info.Id = Read.U16();
		Info.WeightKg = Read.U8();
		Info.Name = Read.Str(MaxName);
		Info.Frame = Read.Str(MaxItem);
		Info.Jersey = Read.Str(MaxItem);
		Info.Look = ReadLook(Read);
		return Info;
	}
}

bool WLNet::PackHello(const FString& SeatKey, const FString& World, const FString& Name, const FString& Frame, const FString& Jersey, uint8 WeightKg, const WLGear::FLook& Look, TArray<uint8>& Out)
{
	Begin(Out, EMsg::Hello);
	FWriter Write(Out);
	Write.Str(SeatKey, MaxToken);
	Write.Str(World, MaxName);
	Write.Str(Name, MaxName);
	Write.Str(Frame, MaxItem);
	Write.Str(Jersey, MaxItem);
	Write.U8(WeightKg);
	WriteLook(Write, Look);
	End(Out);
	return true;
}

bool WLNet::UnpackHello(const TArray<uint8>& In, FString& OutSeatKey, FString& OutWorld, FString& OutName, FString& OutFrame, FString& OutJersey, uint8& OutWeightKg, WLGear::FLook& OutLook)
{
	FReader Read(In);
	if (!Open(In, EMsg::Hello, Read)) { return false; }
	OutSeatKey = Read.Str(MaxToken);
	OutWorld = Read.Str(MaxName);
	OutName = Read.Str(MaxName);
	OutFrame = Read.Str(MaxItem);
	OutJersey = Read.Str(MaxItem);
	OutWeightKg = Read.U8();
	OutLook = ReadLook(Read);
	return Read.bOk && Read.Pos == In.Num();
}

bool WLNet::PackWelcome(const FWelcome& In, TArray<uint8>& Out)
{
	if (In.Riders.Num() > 40 || In.Infos.Num() > 40) { return false; }
	Begin(Out, EMsg::Welcome);
	FWriter Write(Out);
	Write.U32(In.Session);
	Write.U16(In.PlayerId);
	Write.U16(In.Edge);
	Write.F32(In.DistCm);
	Write.U32(In.ServerMs);
	Write.U8(uint8(In.Riders.Num()));
	for (const FRiderState& Rider : In.Riders) { WriteRider(Write, Rider); }
	Write.U8(uint8(In.Infos.Num()));
	for (const FRiderInfo& Info : In.Infos) { WriteInfo(Write, Info); }
	Write.U64(In.Cookie);
	End(Out);
	return true;
}

bool WLNet::UnpackWelcome(const TArray<uint8>& In, FWelcome& Out)
{
	FReader Read(In);
	if (!Open(In, EMsg::Welcome, Read)) { return false; }
	Out = FWelcome();
	Out.Session = Read.U32();
	Out.PlayerId = Read.U16();
	Out.Edge = Read.U16();
	Out.DistCm = Read.F32();
	Out.ServerMs = Read.U32();
	const uint8 Riders = Read.U8();
	for (uint8 i = 0; i < Riders && Read.bOk; ++i) { Out.Riders.Add(ReadRider(Read)); }
	const uint8 Infos = Read.U8();
	for (uint8 i = 0; i < Infos && Read.bOk; ++i) { Out.Infos.Add(ReadInfo(Read)); }
	Out.Cookie = Read.U64();
	return Read.bOk && Read.Pos == In.Num();
}

bool WLNet::PackState(const FState& In, uint64 Cookie, TArray<uint8>& Out)
{
	Begin(Out, EMsg::State);
	FWriter Write(Out);
	Write.U8(In.Seq);
	Write.U16(In.Edge);
	Write.F32(In.DistCm);
	Write.I16(In.LateralCm);
	Write.U16(In.SpeedCmS);
	Write.U16(In.Watts);
	Write.U8(In.Gesture);
	Write.U8(In.Route);
	Write.I16(In.HeadingCdeg); // 86.4
	Write.U64(Cookie);
	End(Out);
	return true;
}

bool WLNet::UnpackState(const TArray<uint8>& In, FState& Out, uint64& OutCookie)
{
	FReader Read(In);
	if (!Open(In, EMsg::State, Read)) { return false; }
	Out = FState();
	Out.Seq = Read.U8();
	Out.Edge = Read.U16();
	Out.DistCm = Read.F32();
	Out.LateralCm = Read.I16();
	Out.SpeedCmS = Read.U16();
	Out.Watts = Read.U16();
	Out.Gesture = Read.U8();
	Out.Route = Read.U8();
	Out.HeadingCdeg = Read.I16(); // 86.4
	OutCookie = Read.U64();
	return Read.bOk && Read.Pos == In.Num();
}

bool WLNet::PackSnapshot(const FSnapshot& In, TArray<uint8>& Out)
{
	if (In.Riders.Num() > 40) { return false; }
	Begin(Out, EMsg::Snapshot);
	FWriter Write(Out);
	Write.U32(In.ServerMs);
	Write.U8(uint8(In.Riders.Num()));
	for (const FRiderState& Rider : In.Riders) { WriteRider(Write, Rider); }
	End(Out);
	return true;
}

bool WLNet::UnpackSnapshot(const TArray<uint8>& In, FSnapshot& Out)
{
	FReader Read(In);
	if (!Open(In, EMsg::Snapshot, Read)) { return false; }
	Out = FSnapshot();
	Out.ServerMs = Read.U32();
	const uint8 Count = Read.U8();
	for (uint8 i = 0; i < Count && Read.bOk; ++i) { Out.Riders.Add(ReadRider(Read)); }
	return Read.bOk && Read.Pos == In.Num();
}

bool WLNet::PackRiders(const TArray<FRiderInfo>& In, TArray<uint8>& Out)
{
	if (In.Num() > 40) { return false; }
	Begin(Out, EMsg::Rider);
	FWriter Write(Out);
	Write.U8(uint8(In.Num()));
	for (const FRiderInfo& Info : In) { WriteInfo(Write, Info); }
	End(Out);
	return true;
}

bool WLNet::UnpackRiders(const TArray<uint8>& In, TArray<FRiderInfo>& Out)
{
	FReader Read(In);
	if (!Open(In, EMsg::Rider, Read)) { return false; }
	Out.Reset();
	const uint8 Count = Read.U8();
	for (uint8 i = 0; i < Count && Read.bOk; ++i) { Out.Add(ReadInfo(Read)); }
	return Read.bOk && Read.Pos == In.Num();
}

bool WLNet::PackPing(uint32 ClientMs, uint64 Cookie, TArray<uint8>& Out)
{
	Begin(Out, EMsg::Ping);
	FWriter Write(Out);
	Write.U32(ClientMs);
	Write.U64(Cookie);
	End(Out);
	return true;
}

bool WLNet::PackPong(uint32 ClientMs, uint32 ServerMs, TArray<uint8>& Out)
{
	Begin(Out, EMsg::Pong);
	FWriter Write(Out);
	Write.U32(ClientMs);
	Write.U32(ServerMs);
	End(Out);
	return true;
}

bool WLNet::UnpackPing(const TArray<uint8>& In, uint32& OutClientMs, uint64& OutCookie)
{
	FReader Read(In);
	if (!Open(In, EMsg::Ping, Read)) { return false; }
	OutClientMs = Read.U32();
	OutCookie = Read.U64();
	return Read.bOk && Read.Pos == In.Num();
}

bool WLNet::UnpackPong(const TArray<uint8>& In, uint32& OutClientMs, uint32& OutServerMs)
{
	FReader Read(In);
	if (!Open(In, EMsg::Pong, Read)) { return false; }
	OutClientMs = Read.U32();
	OutServerMs = Read.U32();
	return Read.bOk && Read.Pos == In.Num();
}

bool WLNet::IsFixedClock()
{
	return FApp::UseFixedTimeStep() || FApp::IsBenchmarking();
}

double WLNet::NetClock()
{
	return IsFixedClock() ? FApp::GetCurrentTime() : FPlatformTime::Seconds();
}

bool WLNet::Header(const TArray<uint8>& In, EMsg& OutType, int32& OutBodyBytes)
{
	if (In.Num() < HeaderBytes || In[0] != Version)
	{
		return false;
	}
	const int32 Body = int32(In[2]) | (int32(In[3]) << 8);
	if (Body < 0 || Body > MaxBody || Body != In.Num() - HeaderBytes)
	{
		return false;
	}
	if (In[1] < uint8(EMsg::Hello) || In[1] > uint8(EMsg::Pong))
	{
		return false;
	}
	OutType = EMsg(In[1]);
	OutBodyBytes = Body;
	return true;
}

bool WLNet::UnpackChat(const FString& Json, TArray<FChatLine>& Out)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Read = TJsonReaderFactory<>::Create(Json);
	const TArray<TSharedPtr<FJsonValue>>* Lines = nullptr;
	if (!FJsonSerializer::Deserialize(Read, Root) || !Root.IsValid() || !Root->TryGetArrayField(TEXT("lines"), Lines))
	{
		return false; // an error answer from the relay looks exactly like this
	}
	Out.Reset();
	for (const TSharedPtr<FJsonValue>& Value : *Lines)
	{
		const TSharedPtr<FJsonObject> Line = Value.IsValid() ? Value->AsObject() : nullptr;
		FChatLine Entry;
		uint32 From = 0;
		if (!Line.IsValid() || !Line->TryGetNumberField(TEXT("seq"), Entry.Seq) || !Line->TryGetNumberField(TEXT("id"), From)
			|| !Line->TryGetStringField(TEXT("name"), Entry.Name) || !Line->TryGetStringField(TEXT("text"), Entry.Text))
		{
			return false; // a line with a field missing is not half shown
		}
		Entry.From = uint16(From);
		Out.Add(Entry);
	}
	return true;
}

// 11.5: the race the relay runs. Its result list is the only one: both clients read the same answer.
bool WLNet::UnpackRace(const FString& Json, FRaceInfo& Out)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Read = TJsonReaderFactory<>::Create(Json);
	const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
	FString State;
	double StartIn = 0.0;
	double Length = 0.0;
	int32 Entries = 0;
	int32 Place = 0;
	bool bJoined = false;
	if (!FJsonSerializer::Deserialize(Read, Root) || !Root.IsValid()
		|| !Root->TryGetStringField(TEXT("state"), State) || !Root->TryGetNumberField(TEXT("start_in"), StartIn)
		|| !Root->TryGetNumberField(TEXT("length_m"), Length) || !Root->TryGetNumberField(TEXT("entries"), Entries)
		|| !Root->TryGetBoolField(TEXT("joined"), bJoined) || !Root->TryGetNumberField(TEXT("place"), Place)
		|| !Root->TryGetArrayField(TEXT("results"), Results))
	{
		return false; // an error answer of the relay looks like this
	}
	FRaceInfo Info;
	Info.bValid = true;
	Info.bLineup = State == TEXT("lineup");
	Info.StartInS = float(StartIn);
	Info.LengthM = float(Length);
	Info.Entries = Entries;
	Info.bJoined = bJoined;
	Info.Place = Place;
	for (const TSharedPtr<FJsonValue>& Value : *Results)
	{
		const TSharedPtr<FJsonObject> Line = Value.IsValid() ? Value->AsObject() : nullptr;
		FRaceResult Result;
		if (!Line.IsValid() || !Line->TryGetStringField(TEXT("name"), Result.Name)
			|| !Line->TryGetNumberField(TEXT("seconds"), Result.Seconds))
		{
			return false;
		}
		Info.Results.Add(Result);
	}
	Out = MoveTemp(Info);
	return true;
}

bool WLNet::UnpackSeatKey(const FString& Json, FString& OutKey, int32& OutVersion)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Read = TJsonReaderFactory<>::Create(Json);
	FString Key;
	if (!FJsonSerializer::Deserialize(Read, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("key"), Key)
		|| Key.IsEmpty() || Key.Len() > MaxToken)
	{
		return false;
	}
	OutKey = Key;
	// 86.4: the relay's protocol version; a relay from before 86.4 sends none (0)
	OutVersion = 0;
	Root->TryGetNumberField(TEXT("version"), OutVersion);
	return true;
}

bool WLNet::PasswordAllowed(const FString& HttpBase)
{
	// https talks over TLS, a password in its body is fine. Plain http is only acceptable when the relay sits
	// on this machine: 127.0.0.1, localhost or the IPv6 loopback. Anything else could be read on the way.
	// An empty base is the same local default PostJson falls back to.
	FString Url = HttpBase.IsEmpty() ? FString(WLNet::DefaultHttpBase) : HttpBase;
	if (Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
	{
		return true;
	}
	Url.RemoveFromStart(TEXT("http://"), ESearchCase::IgnoreCase);
	// The authority ends at the path; only then does the host end, at the port or the bracket of an IPv6 address.
	int32 End = Url.Len();
	int32 Slash = INDEX_NONE;
	Url.FindChar(TEXT('/'), Slash);
	if (Slash != INDEX_NONE)
	{
		End = Slash;
	}
	const FString Authority = Url.Left(End);
	// userinfo and a backslash hide the real host behind a name that only looks local
	if (Authority.Contains(TEXT("@")) || Authority.Contains(TEXT("\\")))
	{
		return false;
	}
	FString Host = Authority;
	if (Host.StartsWith(TEXT("[")))
	{
		int32 Close = INDEX_NONE;
		Host.FindChar(TEXT(']'), Close);
		// after the bracket only a port may follow: "[::1]evil" is no loopback
		if (Close == INDEX_NONE || (Close + 1 < Host.Len() && Host[Close + 1] != TEXT(':')))
		{
			return false;
		}
		Host = Host.Left(Close + 1);
	}
	else
	{
		int32 Colon = INDEX_NONE;
		Host.FindChar(TEXT(':'), Colon);
		if (Colon != INDEX_NONE)
		{
			Host = Host.Left(Colon);
		}
	}
	Host.ToLowerInline();
	return Host == TEXT("127.0.0.1") || Host == TEXT("localhost") || Host == TEXT("[::1]");
}

bool WLNet::FLapMap::ToLap(const FState& In, float& OutCm) const
{
	if (!StartOfEdge.IsValidIndex(In.Edge) || StartOfEdge[In.Edge] < 0.f)
	{
		return false;
	}
	OutCm = StartOfEdge[In.Edge] + In.DistCm;
	return true;
}

WLNet::FState WLNet::FLapMap::FromLap(float Cm, const FState& In) const
{
	FState Out = In;
	if (IsEmpty() || Total <= 0.f)
	{
		return Out;
	}
	// The lap wraps: a rider past the line is at its start again
	Cm = FMath::Fmod(FMath::Fmod(Cm, Total) + Total, Total);
	// Last edge whose start is at or before Cm
	int32 Low = 0;
	int32 High = LapStart.Num() - 1;
	while (Low < High)
	{
		const int32 Mid = (Low + High + 1) / 2;
		if (LapStart[Mid] <= Cm)
		{
			Low = Mid;
		}
		else
		{
			High = Mid - 1;
		}
	}
	const int32 k = Low;
	Out.Edge = LapEdge[k];
	// One cm short of the end, as nowhere else on the road: the next cm belongs to the next edge
	Out.DistCm = FMath::Clamp(Cm - LapStart[k], 0.f, FMath::Max(LengthOfEdge[LapEdge[k]] - 1.f, 0.f));
	return Out;
}

WLNet::FLapMap WLNet::BuildLapMap(const TArray<int32>& LapEdges, const TArray<float>& EdgeLengthCm)
{
	FLapMap Map;
	Map.LengthOfEdge = EdgeLengthCm;
	Map.StartOfEdge.Init(-1.f, EdgeLengthCm.Num());
	float Cm = 0.f;
	for (const int32 Edge : LapEdges)
	{
		// No length, or a lap that visits the same edge twice: the edge has no single position on the lap and
		// every coordinate past that point would be shifted, so there is no map and riders keep the old step
		if (!EdgeLengthCm.IsValidIndex(Edge) || EdgeLengthCm[Edge] <= 0.f || Map.StartOfEdge[Edge] >= 0.f)
		{
			return FLapMap();
		}
		Map.StartOfEdge[Edge] = Cm;
		Map.LapEdge.Add(uint16(Edge));
		Map.LapStart.Add(Cm);
		Cm += EdgeLengthCm[Edge];
	}
	Map.Total = Cm;
	return Map;
}

WLNet::FLapMap WLNet::BuildRouteMap(const TArray<int32>& LeadIn, const TArray<int32>& Lap, const TArray<float>& EdgeLengthCm)
{
	// Only the feeder edges the lap does not already carry come first: a point-to-point course rides the whole
	// feeder and never laps the ring, while a side-path lap or a crossing loop brings the feeder's end round
	// again at its own end. A lap that carries only part of the feeder cannot be closed in one line — its own
	// wrap runs through the side path — so that route keeps a seam per lap where the feeder hands over.
	TSet<int32> InLap;
	for (const int32 Edge : Lap)
	{
		InLap.Add(Edge);
	}
	TArray<int32> Line;
	for (const int32 Edge : LeadIn)
	{
		if (!InLap.Contains(Edge))
		{
			Line.Add(Edge);
		}
	}
	Line.Append(Lap);
	return BuildLapMap(Line, EdgeLengthCm);
}

bool WLNet::FInterpBuffer::HeldStep(const FLapMap* Lap, float& From, float& Delta) const
{
	if (Previous.Edge == Newest.Edge)
	{
		From = Previous.DistCm;
		Delta = Newest.DistCm - Previous.DistCm;
		return true;
	}
	// 48.3: two routes are two lines, even where they share edges (every side-path route rides a piece of the
	// ring). Nothing lies between a place on one and a place on the other
	if (Previous.Route != Newest.Route)
	{
		return false;
	}
	float To = 0.f;
	if (!Lap || !Lap->ToLap(Previous, From) || !Lap->ToLap(Newest, To))
	{
		return false;
	}
	Delta = To - From;
	if (Delta < -Lap->Total * 0.5f)
	{
		Delta += Lap->Total; // across the lap line
	}
	else if (Delta > Lap->Total * 0.5f)
	{
		Delta -= Lap->Total; // backwards across it
	}
	return true;
}

bool WLNet::FInterpBuffer::Rides(float Delta) const
{
	return FMath::Abs(Delta) <= FMath::Max(2000.f, 4.f * float(Newest.SpeedCmS) * float(NewestAt - PreviousAt));
}

WLNet::FState WLNet::FInterpBuffer::Sample(double Now, const FLapMap* Lap) const
{
	if (!bHas)
	{
		return FState();
	}
	const double Target = Now - Delay;
	if (Target <= PreviousAt)
	{
		return Previous;
	}
	if (Target < NewestAt)
	{
		// Two snapshots on the same edge: slide along. A changed edge jumps in (edge, distance) alone — on the
		// lap the rider slides across it as well, which is what makes a city rider roll instead of stepping.
		const float Alpha = float((Target - PreviousAt) / FMath::Max(NewestAt - PreviousAt, 1e-4));
		FState Out = Newest;
		float From = 0.f;
		float Delta = 0.f;
		if (!HeldStep(Lap, From, Delta) || !Rides(Delta))
		{
			return Out;
		}
		if (Previous.Edge == Newest.Edge)
		{
			Out.DistCm = Previous.DistCm + Delta * Alpha;
		}
		else
		{
			Out = Lap->FromLap(From + Delta * Alpha, Newest);
		}
		Out.LateralCm = int16(FMath::RoundToInt(FMath::Lerp(float(Previous.LateralCm), float(Newest.LateralCm), Alpha)));
		Out.SpeedCmS = uint16(FMath::RoundToInt(FMath::Lerp(float(Previous.SpeedCmS), float(Newest.SpeedCmS), Alpha)));
		// 86.4: the heading turns the short way round, a U-turn through ±180 does not spin back through 0
		const float Turn = FMath::FindDeltaAngleDegrees(Previous.HeadingCdeg / 100.f, Newest.HeadingCdeg / 100.f);
		Out.HeadingCdeg = int16(FMath::RoundToInt(FMath::UnwindDegrees(Previous.HeadingCdeg / 100.f + Turn * Alpha) * 100.f));
		return Out;
	}
	// Buffer ran dry: carry the newest state on with the pace its own places showed. The reported speed cannot
	// say it: that is the rider's own, in its simulation time, and where the two clocks run at different rates
	// (a client that draws 12 instead of 30 frames a second) it overshoots — the rider shot 30 cm ahead and the
	// next packet snapped it back, three times a second. Only a buffer that never measured a pace falls back to
	// the reported speed.
	FState Out = Newest;
	const double Ahead = FMath::Min(Target - NewestAt, MaxExtrapolation);
	// 86.4: a rider facing back down the road is carried backwards, its reported speed is a magnitude
	const float Pace = bHasPace ? PaceCmS : float(Newest.SpeedCmS) * FMath::Cos(FMath::DegreesToRadians(Newest.HeadingCdeg / 100.f));
	float LapCm = 0.f;
	if (Lap && Lap->ToLap(Newest, LapCm))
	{
		// Over the edge end as well: on the road the rider keeps rolling, on an edge it would stand at its end
		Out = Lap->FromLap(LapCm + float(Ahead) * Pace, Newest);
	}
	else
	{
		Out.DistCm += float(Ahead) * Pace;
	}
	// 48.4: a dry buffer has no trustworthy report — the wheel turns with the speed the place is carried on at,
	// so a rider that braked does not keep its wheel spinning at the speed of the last state
	Out.SpeedCmS = uint16(FMath::RoundToInt(FMath::Clamp(FMath::Abs(Pace), 0.f, 65535.f)));
	return Out;
}

void WLNet::FInterpBuffer::Push(const FState& In, double At, const FLapMap* Lap)
{
	if (!bHas)
	{
		Previous = In;
		PreviousAt = At;
		Newest = In;
		NewestAt = At;
		bHas = true;
		return;
	}
	if (At < NewestAt)
	{
		return; // late packet, the newer state already covers this time
	}
	// The same measurement again — the relay resending its last place, a doubled datagram: its time stays, only
	// speed, power, lane and gesture are taken over. A new measurement of the same place (a rider standing
	// still) is a normal sample of zero length: it moves the window on, so the first step after the standstill
	// slides over one tick, and a rider that stops is not shown stepping back over the old segment either.
	if (At == NewestAt)
	{
		if (In.Edge == Newest.Edge && In.DistCm == Newest.DistCm)
		{
			Newest.LateralCm = In.LateralCm;
			Newest.SpeedCmS = In.SpeedCmS;
			Newest.Watts = In.Watts;
			Newest.Gesture = In.Gesture;
			Newest.Seq = In.Seq;
			Newest.Route = In.Route; // a rider that switched route while standing
			Newest.HeadingCdeg = In.HeadingCdeg; // 86.4: or turned round on the spot
		}
		return; // two places for one time would be a segment of zero length anyway
	}
	Previous = Newest;
	PreviousAt = NewestAt;
	Newest = In;
	NewestAt = At;
	// Measured here, once per new place, and smoothed: one pair of places swings by a third even at a steady
	// pace, because they step with the sender's frames (12.6 a second: 33 or 66 cm in a tick). Carrying the
	// rider on with that swing is the judder itself. Without a line between the two edges there is nothing to
	// measure — the last pace stands.
	float From = 0.f;
	float Delta = 0.f;
	if (HeldStep(Lap, From, Delta))
	{
		if (Rides(Delta))
		{
			// 86.4: only a rider facing back down the road has a pace backwards; for one riding forwards a step
			// back is noise and the rider holds its place
			const bool bBack = FMath::Abs(Newest.HeadingCdeg) > 9000;
			const float Raw = FMath::Clamp(Delta / float(NewestAt - PreviousAt), bBack ? -2000.f : 0.f, 2000.f);
			PaceCmS = bHasPace ? PaceCmS + (Raw - PaceCmS) * 0.15f : Raw;
			// the smoothed pace follows a turn at once: never carry a rider against the way it faces
			PaceCmS = bBack ? FMath::Min(PaceCmS, 0.f) : FMath::Max(PaceCmS, 0.f);
		}
		else
		{
			PaceCmS = 0.f; // a jump the road cannot explain: hold the rider where it was put
		}
		bHasPace = true;
	}
}

void UWLNet::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// The account page logs in before any ride connects, so the HTTP address exists from the start.
	// 11.8: -wlhttp=https://host replaces it for a relay behind a TLS proxy (the password must not travel in clear)
	FParse::Value(FCommandLine::Get(), TEXT("wlhttp="), HttpOverride);
	HttpBase = HttpOverride.IsEmpty() ? FString(WLNet::DefaultHttpBase) : HttpOverride;
	// 48.1: the scheme may come with the server (-wlserver=https://host) or as -wltls; the UDP side has no TLS
	// either way, the relay's HTTP side does
	bTls = FParse::Param(FCommandLine::Get(), TEXT("wltls"));
	FString Spec;
	if (FParse::Value(FCommandLine::Get(), TEXT("wlserver="), Spec) && !Spec.IsEmpty())
	{
		FString Host = Spec;
		if (Host.RemoveFromStart(TEXT("https://"), ESearchCase::IgnoreCase))
		{
			bTls = true;
		}
		else
		{
			Host.RemoveFromStart(TEXT("http://"), ESearchCase::IgnoreCase);
		}
		FString PortText;
		if (Host.Split(TEXT(":"), &Host, &PortText))
		{
			Connect(Host, FCString::Atoi(*PortText));
		}
		else
		{
			Connect(Host, WLNet::RelayPort);
		}
	}
	else
	{
		// 31.3: online was chosen in an earlier session; measurement and screenshot runs (-wlshot=) stay offline
		FParse::Value(FCommandLine::Get(), TEXT("wltoken="), DevToken);
		const bool bMeasuring = FCString::Strifind(FCommandLine::Get(), TEXT("-wlshot=")) != nullptr
			|| FCString::Strifind(FCommandLine::Get(), TEXT("-wlshots")) != nullptr; // and -wlshotsm=
		if (UWLProfile::Get().bOnline && !AccountToken().IsEmpty() && !bMeasuring)
		{
			Reconnect();
		}
	}
}

bool UWLNet::WaitsForWorld() const
{
	return WLWorldForMap(World) == nullptr;
}

void UWLNet::Deinitialize()
{
	Disconnect();
	Super::Deinitialize();
}

bool UWLNet::Connect(const FString& Host, int32 Port)
{
	Disconnect();
	Error.Reset(); // a failure from the last attempt must not outlive the next one
	ServerHost = Host;
	ServerPort = Port;
	// Who we are: -wlrider= for a headless run of two clients on one machine; otherwise the account's name,
	// never the OS login name (92.6: it reached strangers, the relay log and every HUD in sight)
	const UWLProfile& Profile = UWLProfile::Get();
	FString DevName;
	if (!FParse::Value(FCommandLine::Get(), TEXT("wlrider="), DevName) || DevName.IsEmpty())
	{
		int32 At = INDEX_NONE;
		DevName = Profile.AccountEmail.FindChar(TEXT('@'), At) ? Profile.AccountEmail.Left(At) : FString();
		if (DevName.IsEmpty())
		{
			DevName = WLSettings::T(TEXT("Gast"));
		}
	}
	const FString RiderName = DevName;
	SetIdentity(RiderName, Profile.EquippedBike, Profile.EquippedKit,
		uint8(FMath::Clamp(FMath::RoundToInt(Profile.WeightKg), 30, 150)));
	// 38.13: the look travels with every Hello; the relay hands it to the riders in sight
	Look = Profile.RiderLook();
	// -wltoken= takes a token from the command line (headless tests); only the Hello sees it, not the profile
	FParse::Value(FCommandLine::Get(), TEXT("wltoken="), DevToken);
	ISocketSubsystem* Subsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FIPv4Address Address;
	if (!Subsystem || !FIPv4Address::Parse(Host, Address))
	{
		Error = TEXT("Kein gültiger Server");
		UE_LOG(LogTemp, Warning, TEXT("WL net: not a valid server address: %s"), *Host);
		return false;
	}
	Endpoint = MakeShared<FIPv4Endpoint, ESPMode::ThreadSafe>(Address, uint16(Port));
	// The relay's chat sits on the port next to the UDP one
	HttpBase = HttpOverride.IsEmpty()
		? FString::Printf(TEXT("%s://%s:%d"), bTls ? TEXT("https") : TEXT("http"), *Host, Port + 1)
		: HttpOverride;
	Chat.Reset();
	LastChatSeq = 0;
	NextChatPoll = 0.0;
	ChatInfo.Reset();
	Socket = FUdpSocketBuilder(TEXT("WattlandsNet"))
		.AsNonBlocking()
		.BoundToEndpoint(FIPv4Endpoint(FIPv4Address::Any, 0))
		.WithSendBufferSize(64 * 1024)
		.WithReceiveBufferSize(64 * 1024)
		.Build();
	if (!Socket)
	{
		Error = TEXT("Socket ließ sich nicht öffnen");
		UE_LOG(LogTemp, Warning, TEXT("WL net: could not open a socket"));
		return false;
	}
	const FIPv4Endpoint Server = *Endpoint;
	Receiver = new FUdpSocketReceiver(Socket, FTimespan::FromMilliseconds(20), TEXT("WLNetRecv"));
	Receiver->OnDataReceived().BindLambda([this, Server](const FArrayReaderPtr& Data, const FIPv4Endpoint& From)
	{
		if (!Data.IsValid() || From != Server)
		{
			return; // anyone else in the network may send here: only the relay is listened to
		}
		TArray<uint8> Copy;
		Copy.Append(Data->GetData(), Data->Num());
		FScopeLock Lock(&InboxLock);
		Inbox.Add(MoveTemp(Copy));
	});
	Receiver->Start();
	NextSend = 0.0;
	NextPing = 0.0;
	Remote.Reset();
	// the scheme, not the whole address: -wlhttp= could carry userinfo, and that does not belong in a log
	const bool bAccountTls = HttpBase.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase);
	UE_LOG(LogTemp, Display, TEXT("WL net: connected to %s:%d, account over %s"), *Host, Port,
		bAccountTls ? TEXT("https") : TEXT("http"));
	return true;
}

void UWLNet::Disconnect()
{
	if (Receiver)
	{
		Receiver->Stop();
		delete Receiver;
		Receiver = nullptr;
	}
	if (Socket)
	{
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
		Socket = nullptr;
	}
	{
		FScopeLock Lock(&InboxLock);
		Inbox.Reset();
	}
	Endpoint.Reset();
	Remote.Reset();
	Session = 0;
	PlayerId = 0;
	SeatKey.Reset(); // 98.6: a key belongs to one relay and one seat
	SeatInfo.Reset();
	bHasLocal = false;
	// HttpBase stays: the account page still reaches the server that was set up, even while online is off
	Chat.Reset();
	ChatInfo.Reset();
	LeaveRace();
}

void UWLNet::Send(const TArray<uint8>& Data)
{
	if (!Socket || !Endpoint.IsValid())
	{
		return;
	}
	int32 Sent = 0;
	Socket->SendTo(Data.GetData(), Data.Num(), Sent, *Endpoint->ToInternetAddr());
}

void UWLNet::Tick(float DeltaSeconds)
{
	TArray<TArray<uint8>> Received;
	{
		FScopeLock Lock(&InboxLock);
		Received = MoveTemp(Inbox);
		Inbox.Reset();
	}
	for (const TArray<uint8>& Data : Received)
	{
		Handle(Data);
	}

	const double Now = FPlatformTime::Seconds();
	// 11.4: chat only once the relay has answered, and only with chat on — "Chat aus" also stops the polling
	if (Session != 0 && UWLProfile::Get().bChat && Now >= NextChatPoll && !bChatPolling)
	{
		PollChat(Now);
	}
	// 11.5: the race page keeps the relay's start and results in view
	if (bRaceWanted && Session != 0 && Now >= NextRacePoll)
	{
		PollRace(Now);
	}
	// The world is part of who we are: a level switch (F1–F9) starts a new session, nobody is redirected
	// silently. Connect may run before the world exists (the subsystem starts with the game instance).
	UWorld* GameWorld = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (GameWorld)
	{
		FString MapName = GameWorld->GetMapName();
		MapName.RemoveFromStart(GameWorld->StreamingLevelsPrefix);
		if (MapName != World)
		{
			World = MapName;
			SeatKey.Reset(); // 69.6: the relay checked the road of the old world for this key
			Session = 0;
			PlayerId = 0;
			Remote.Reset();
			Chat.Reset(); // chat stays in its world
			LastChatSeq = 0;
			LeaveRace(); // and so does the race; without a session no leave goes out, the relay drops the entry
			NextPing = 0.0; // the hello for the new world goes out in this tick, not two seconds later
		}
	}
	if (Session != 0 && Now - LastHeardAt > 3.0)
	{
		// The relay dropped us (it drops silent riders after 5 s) or was restarted: start over
		Session = 0;
		PlayerId = 0;
		Remote.Reset();
		Chat.Reset();
		LastChatSeq = 0;
		// The race stays: the relay keeps the seat for 5 s, and the Welcome below tells whether it is the same
	}
	if (Session == 0 && Now >= NextPing)
	{
		if (WaitsForWorld())
		{
			return; // 31.3: the relay would refuse the start map as an unknown world
		}
		NextPing = Now + 1.0;
		// 98.6: the Hello rides UDP in the clear, so it carries a seat key from POST /seat (TLS), never the
		// account token. The key is fetched here, not on connect - a login during the session opens the next
		// hello - and again when the Welcome stays out longer than the relay keeps an unused key.
		if (SeatKey.IsEmpty() || Now - SeatKeyAt > WLNet::SeatKeyRefreshS)
		{
			SeatKey.Reset();
			RequestSeatKey(Now);
			return;
		}
		// No welcome yet: repeat the hello until the server answers (a UDP datagram may get lost)
		TArray<uint8> Hello;
		WLNet::PackHello(SeatKey, World, Name, Frame, Jersey, WeightKg, Look, Hello);
		Send(Hello);
		return;
	}
	if (bHasLocal && Now >= NextSend)
	{
		WLNet::FState Mine = LocalState;
		Mine.Seq = uint8(Seq++);
		TArray<uint8> Data;
		WLNet::PackState(Mine, Cookie, Data);
		Send(Data);
		// A fixed 10 Hz grid like the relay's: a frame-quantised "now + 0.1" sends at 8.8 Hz on 35 fps and
		// leaves the relay a tick with nothing new, which it then fills with the last place it has
		NextSend += 0.1;
		if (NextSend <= Now)
		{
			NextSend = Now + 0.1; // after a stall start over instead of catching up in a burst
		}
	}
	if (Now >= NextPing)
	{
		TArray<uint8> Data;
		PingSentAt = Now;
		WLNet::PackPing(uint32(Now * 1000.0), Cookie, Data);
		Send(Data);
		NextPing = Now + 2.0;
	}
}

void UWLNet::Handle(const TArray<uint8>& Data)
{
	WLNet::EMsg Type = WLNet::EMsg::Hello;
	int32 Body = 0;
	if (!WLNet::Header(Data, Type, Body))
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	LastHeardAt = Now; // wall clock: the silence check above compares it with the tick's own wall clock
	// 54.5: in a fixed-step session the relay's stamps run on the wall clock and the riders on the game
	// clock, and two clocks at different rates do not map onto each other by an offset. There a place is
	// filed under the moment it arrived on NetClock: the places themselves follow the game's time (the
	// demo's riders pace the player), so buffer, pace and wheel all stay on that one clock. With a place
	// arriving every frame the buffer then shows the one before last and moves in the frame's own steps; the
	// second snapshot of a frame shares its stamp and is dropped by Push (one relay tick later, ~17 cm)
	const bool bArrivalStamps = WLNet::IsFixedClock();
	const double ArrivedAt = WLNet::NetClock();
	switch (Type)
	{
	case WLNet::EMsg::Welcome:
	{
		WLNet::FWelcome Welcome;
		if (!WLNet::UnpackWelcome(Data, Welcome) || WaitsForWorld())
		{
			return; // 31.3: a late answer to a world's Hello after going back to the start menu
		}
		if (bRaceWanted && (Welcome.Session != RaceSession || Welcome.PlayerId != RacePid))
		{
			Session = 0; // a new seat ends the race of the old one, and no leave goes out under an old id
			LeaveRace();
		}
		Session = Welcome.Session;
		PlayerId = Welcome.PlayerId;
		Cookie = Welcome.Cookie;
		SeatKey.Reset(); // 98.6: the Welcome spent it; the next seat fetches its own
		if (bLeaveOwed)
		{
			bLeaveOwed = false;
			if (!bRaceWanted && Session == RaceSession && PlayerId == RacePid)
			{
				SendRaceLeave(); // left during the silent seconds, and the relay kept the seat: tell it now
			}
		}
		ClockOffsetMs = double(Welcome.ServerMs) - Now * 1000.0;
		Remote.Reset();
		for (const WLNet::FRiderState& Rider : Welcome.Riders)
		{
			Remote.FindOrAdd(Rider.Id).Buffer.Push(Rider.State,
				bArrivalStamps ? ArrivedAt : Stamp(Welcome.ServerMs) - Rider.AgeMs * 0.001, MapFor(Rider.State.Route));
		}
		for (const WLNet::FRiderInfo& Info : Welcome.Infos)
		{
			FRemote& Entry = Remote.FindOrAdd(Info.Id);
			Entry.Info = Info;
			Entry.bHasInfo = true;
		}
		UE_LOG(LogTemp, Display, TEXT("WL net: welcome, session %u, player %u, %d riders in sight"),
			Session, PlayerId, Remote.Num());
		break;
	}
	case WLNet::EMsg::Snapshot:
	{
		WLNet::FSnapshot Snapshot;
		if (!WLNet::UnpackSnapshot(Data, Snapshot))
		{
			return;
		}
		TSet<uint16> Seen;
		const double Stamped = bArrivalStamps ? ArrivedAt : Stamp(Snapshot.ServerMs);
		for (const WLNet::FRiderState& Rider : Snapshot.Riders)
		{
			Seen.Add(Rider.Id);
			// 34.2: the place is stamped with the time it was measured, not with the tick that carried it
			Remote.FindOrAdd(Rider.Id).Buffer.Push(Rider.State, bArrivalStamps ? Stamped : Stamped - Rider.AgeMs * 0.001,
				MapFor(Rider.State.Route));
		}
		// Who is not in the snapshot left the sight range: drop it, no separate good-bye message
		for (auto It = Remote.CreateIterator(); It; ++It)
		{
			if (!Seen.Contains(It.Key()))
			{
				It.RemoveCurrent();
			}
		}
		break;
	}
	case WLNet::EMsg::Rider:
	{
		TArray<WLNet::FRiderInfo> Infos;
		if (!WLNet::UnpackRiders(Data, Infos))
		{
			return;
		}
		for (const WLNet::FRiderInfo& Info : Infos)
		{
			FRemote& Entry = Remote.FindOrAdd(Info.Id);
			Entry.Info = Info;
			Entry.bHasInfo = true;
		}
		break;
	}
	case WLNet::EMsg::Pong:
	{
		uint32 ClientMs = 0;
		uint32 ServerMs = 0;
		if (WLNet::UnpackPong(Data, ClientMs, ServerMs) && ClientMs == uint32(PingSentAt * 1000.0))
		{
			// The echoed stamp is 32 bit and wraps, the local clock does not: the offset is built from it
			const double RttMs = (Now - PingSentAt) * 1000.0;
			PingMs = float(RttMs);
			ClockOffsetMs = double(ServerMs) - (Now * 1000.0 - RttMs * 0.5);
		}
		break;
	}
	default:
		break;
	}
}

void UWLNet::RequestSeatKey(double Now)
{
	const FString Token = AccountToken();
	if (bSeatKeyPending || Token.IsEmpty())
	{
		return; // logged out: no key, and no Hello either - the relay would refuse it without a word (31.2)
	}
	// 92.5: the token goes to a relay outside this machine only over TLS; without it there is no seat key
	if (!WLNet::PasswordAllowed(HttpBase))
	{
		if (SeatInfo.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("WL net: no seat key from %s without TLS (use -wlserver=https://…, -wltls or -wlhttp=https://…)"), *HttpBase);
		}
		SeatInfo = WLSettings::T(TEXT("Konto: Zugangsdaten nur über HTTPS oder localhost"));
		return;
	}
	bSeatKeyPending = true;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(HttpBase + TEXT("/seat"));
	Request->SetVerb(TEXT("POST"));
	Request->SetTimeout(WLNet::HttpTimeoutS);
	Authorize(*Request, Token);
	// 69.6: a download world has its own version, so this game's road may differ from the relay's; the relay compares
	const UWorld* GameWorld = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const AWLRoad* Road = nullptr;
	if (GameWorld)
	{
		TActorIterator<AWLRoad> It(GameWorld);
		Road = It ? *It : nullptr;
	}
	if (Road && Road->GetNetwork().Edges.Num() > 0)
	{
		const int32 Edges = Road->GetNetwork().Edges.Num();
		double Cm = 0.0;
		for (int32 i = 0; i < Edges; ++i)
		{
			Cm += Road->GetEdgeLengthCm(i);
		}
		Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		Request->SetContentAsString(FString::Printf(TEXT("{\"world\":\"%s\",\"edges\":%d,\"meters\":%.1f}"), *World, Edges, Cm / 100.0));
	}
	const FString SentWorld = World;
	const TWeakObjectPtr<UWLNet> Self(this);
	const FString SentFor = HttpBase;
	Request->OnProcessRequestComplete().BindLambda([Self, Token, SentFor, SentWorld](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!Self.IsValid())
		{
			return;
		}
		Self->bSeatKeyPending = false;
		const int32 Code = bConnected && Response ? Response->GetResponseCode() : 0;
		FString Key;
		int32 RelayVersion = 0;
		if (Self->HttpBase != SentFor || Self->World != SentWorld || Self->Session != 0)
		{
			return; // another relay or world meanwhile, or already seated: this key opens nothing
		}
		if (Code == 409)
		{
			UE_LOG(LogTemp, Display, TEXT("WL net: the relay has another version of the road of %s"), *SentWorld);
			Self->SeatInfo = WLSettings::T(TEXT("Andere Strecke als auf dem Server: Welt oder Spiel aktualisieren"));
			Self->NextPing = FPlatformTime::Seconds() + WLNet::SeatKeyRefreshS;
			return;
		}
		if (Code == 200 && WLNet::UnpackSeatKey(Response->GetContentAsString(), Key, RelayVersion)
			&& RelayVersion != WLNet::Version)
		{
			// 86.4: a relay of another protocol hands out keys but drops the Hello silently: say so instead of
			// waiting for a Welcome that never comes
			const FString Info = RelayVersion < WLNet::Version ? FString(WLSettings::T(TEXT("Server ist älter als das Spiel")))
				: FString(WLSettings::T(TEXT("Spiel ist älter als der Server")));
			if (Self->SeatInfo != Info)
			{
				UE_LOG(LogTemp, Display, TEXT("WL net: relay speaks protocol %d, this game %d"), RelayVersion, WLNet::Version);
				Self->SeatInfo = Info;
			}
			// 86.5: an update of the relay takes minutes, not a second: ask again with the key's refresh time
			Self->NextPing = FPlatformTime::Seconds() + WLNet::SeatKeyRefreshS;
			return;
		}
		if (Code == 200 && !Key.IsEmpty())
		{
			Self->SeatKey = Key;
			Self->SeatKeyAt = FPlatformTime::Seconds();
			Self->SeatToken = Token; // 11.8: the seat's chat and race requests carry the token behind the key
			Self->SeatInfo.Reset();
			Self->NextPing = 0.0; // the Hello goes out in the next tick, not a second later
			return;
		}
		// 404: a relay from before 98.6 (it would still read the token from the Hello, which this game no
		// longer sends); 401: the token ran out, the account page's /me says so and drops it
		Self->SeatInfo = Code == 404 ? FString(WLSettings::T(TEXT("Server ist älter als das Spiel")))
			: FString();
		UE_LOG(LogTemp, Display, TEXT("WL net: no seat key, HTTP %d"), Code);
	});
	Request->ProcessRequest();
}

// 11.4: the new chat lines of this world. Every two seconds, the relay keeps the last 50 lines and the
// client remembers the newest sequence number, so a missed poll is no loss.
void UWLNet::PollChat(double Now)
{
	bChatPolling = true;
	NextChatPoll = Now + 2.0;
	const FString SentFor = World;
	const uint16 SentPid = PlayerId;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(FString::Printf(TEXT("%s/chat?after=%u&pid=%u"), *HttpBase, LastChatSeq, uint32(PlayerId)));
	Request->SetVerb(TEXT("GET"));
	Authorize(*Request, SeatToken);
	Request->SetTimeout(WLNet::HttpTimeoutS);
	const TWeakObjectPtr<UWLNet> Self(this);
	Request->OnProcessRequestComplete().BindLambda([Self, SentFor, SentPid](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!Self.IsValid())
		{
			return;
		}
		Self->bChatPolling = false;
		if (Self->World != SentFor || Self->PlayerId != SentPid)
		{
			return; // asked for another world or another session: these lines are not ours any more
		}
		TArray<WLNet::FChatLine> Lines;
		if (!bConnected || !Response || Response->GetResponseCode() != 200 || !WLNet::UnpackChat(Response->GetContentAsString(), Lines))
		{
			return; // relay gone or an error answer: the next poll tries again
		}
		for (const WLNet::FChatLine& Line : Lines)
		{
			Self->Chat.Add(Line);
			Self->LastChatSeq = FMath::Max(Self->LastChatSeq, Line.Seq);
			UE_LOG(LogTemp, Display, TEXT("WL net: chat %u from %s: %s"), Line.Seq, *Line.Name, *Line.Text);
		}
		if (Lines.IsEmpty())
		{
			return; // nothing new: a note like "höchstens fünf Zeilen" stays until the next line
		}
		if (Self->Chat.Num() > 20)
		{
			Self->Chat.RemoveAt(0, Self->Chat.Num() - 20); // the panel shows six, the rest is only memory
		}
		Self->ChatInfo.Reset(); // lines arrived: whatever the last send said is old news
	});
	Request->ProcessRequest();
}

// 11.5: the race. Joining is a POST, then the same endpoint is read every 2 s: the relay counts the
// seconds, so a lost poll costs nothing but a second of the countdown shown here.
void UWLNet::JoinRace()
{
	bRaceWanted = true;
	bLeaveOwed = false;
	RaceSession = Session;
	RacePid = PlayerId;
	RaceInfo = WLNet::FRaceInfo();
	PollRace(FPlatformTime::Seconds());
}

void UWLNet::LeaveRace()
{
	if (bRaceWanted)
	{
		if (Session != 0)
		{
			SendRaceLeave();
		}
		else
		{
			bLeaveOwed = true; // the relay may still hold the seat (it drops after 5 s): the Welcome decides
		}
	}
	bRaceWanted = false;
	RaceInfo = WLNet::FRaceInfo();
}

void UWLNet::SendRaceLeave()
{
	PostJson(TEXT("/race/leave"), FString::Printf(TEXT("{\"pid\":%u}"), uint32(PlayerId)), [](int32, const FString&) {});
}

void UWLNet::PollRace(double Now)
{
	if (bRacePending || Session == 0)
	{
		return;
	}
	// Join until the first answer: a lost or refused (409) join is sent again, the relay takes it twice.
	// After that only read: a round that goes on without us is not joined behind the HUD's back
	const bool bJoin = !RaceInfo.bValid;
	bRacePending = true;
	NextRacePoll = Now + 2.0;
	const FString SentFor = World;
	const uint16 SentPid = PlayerId;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(FString::Printf(TEXT("%s/race%s?pid=%u"), *HttpBase, bJoin ? TEXT("/join") : TEXT(""), uint32(PlayerId)));
	Request->SetVerb(bJoin ? TEXT("POST") : TEXT("GET"));
	Authorize(*Request, SeatToken);
	if (bJoin)
	{
		Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		Request->SetContentAsString(TEXT("{}"));
	}
	Request->SetTimeout(WLNet::HttpTimeoutS);
	const TWeakObjectPtr<UWLNet> Self(this);
	Request->OnProcessRequestComplete().BindLambda([Self, SentFor, SentPid, bJoin](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!Self.IsValid())
		{
			return;
		}
		Self->bRacePending = false;
		if (bJoin && !Self->bRaceWanted && bConnected && Response && Response->GetResponseCode() == 200
			&& Self->Session != 0 && Self->PlayerId == SentPid)
		{
			Self->SendRaceLeave(); // the join landed after we left (a mode change in between): take it back
			return;
		}
		if (!bJoin && !Self->RaceInfo.bValid)
		{
			return; // a read sent before the last JoinRace: it answers for the old race, the join goes out next
		}
		WLNet::FRaceInfo Info;
		if (!Self->bRaceWanted || Self->World != SentFor || Self->PlayerId != SentPid
			|| !bConnected || !Response || Response->GetResponseCode() != 200
			|| !WLNet::UnpackRace(Response->GetContentAsString(), Info))
		{
			return; // relay gone or an error answer: the next poll tries again
		}
		Info.ReceivedAt = FPlatformTime::Seconds();
		Self->RaceInfo = Info;
		UE_LOG(LogTemp, Display, TEXT("WL net: race %s, gun in %.0f s, %d starters, %d results"),
			Info.bLineup ? TEXT("lineup") : TEXT("racing"), Info.StartInS, Info.Entries, Info.Results.Num());
	});
	Request->ProcessRequest();
}

void UWLNet::PostJson(const TCHAR* Path, const FString& Json, TFunction<void(int32, const FString&)> Answer)
{
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL((HttpBase.IsEmpty() ? FString(WLNet::DefaultHttpBase) : HttpBase) + Path);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetContentAsString(Json);
	Request->SetTimeout(WLNet::HttpTimeoutS);
	Authorize(*Request, SeatToken); // chat and reports need it, register and login ignore it
	const TWeakObjectPtr<UWLNet> Self(this);
	Request->OnProcessRequestComplete().BindLambda([Self, Answer](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (Self.IsValid())
		{
			Answer(bConnected && Response ? Response->GetResponseCode() : 0,
				bConnected && Response ? Response->GetContentAsString() : FString());
		}
	});
	Request->ProcessRequest();
}

// 11.6: registration and login over the same HTTP port as the chat. The relay hashes with scrypt and
// answers with a token that lives 30 days; it goes into the profile, so the next start is logged in.
void UWLNet::Login(const FString& Email, const FString& Password, bool bRegister)
{
	if (bLoginPending)
	{
		return; // a second Enter would only race the first answer
	}
	// 48.1: a relay outside this machine may only see a password behind TLS. Say why instead of sending it.
	if (!WLNet::PasswordAllowed(HttpBase))
	{
		AccountInfo = WLSettings::T(TEXT("Konto: Zugangsdaten nur über HTTPS oder localhost"));
		UE_LOG(LogTemp, Warning,
			TEXT("WL net: not sending a password to %s without TLS (use -wlserver=https://…, -wltls or -wlhttp=https://…)"),
			*HttpBase);
		return;
	}
	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("email"), Email);
	Body->SetStringField(TEXT("password"), Password);
	bLoginPending = true;
	AccountInfo = WLSettings::T(TEXT("Konto: einen Moment …"));
	const TWeakObjectPtr<UWLNet> Self(this);
	PostJson(bRegister ? TEXT("/register") : TEXT("/login"), Json(Body), [Self, Email, bRegister](int32 Code, const FString& Answer)
	{
		if (!Self.IsValid())
		{
			return;
		}
		Self->bLoginPending = false;
		if (bRegister)
		{
			Self->AccountInfo = Code == 200 ? WLSettings::T(TEXT("Konto: angelegt, bitte anmelden"))
				: Code == 409 ? WLSettings::T(TEXT("Konto: E-Mail ist schon vergeben"))
				: Code == 400 ? WLSettings::T(TEXT("Konto: E-Mail oder Passwort zu kurz (8 Zeichen)"))
				: Code == 429 ? WLSettings::T(TEXT("Konto: Server ausgelastet, bitte gleich noch einmal"))
				: WLSettings::T(TEXT("Konto: Server nicht erreichbar"));
			return;
		}
		// {"token", "name", "active"}: the token is the ticket, active says whether the seat is open
		TSharedPtr<FJsonObject> Data;
		const TSharedRef<TJsonReader<>> Read = TJsonReaderFactory<>::Create(Answer);
		if (Code != 200 || !FJsonSerializer::Deserialize(Read, Data) || !Data.IsValid())
		{
			Self->AccountInfo = Code == 401 ? WLSettings::T(TEXT("Konto: E-Mail oder Passwort falsch"))
				: Code == 429 ? WLSettings::T(TEXT("Konto: Server ausgelastet, bitte gleich noch einmal")) // the relay's account limit
				: WLSettings::T(TEXT("Konto: Server nicht erreichbar"));
			return;
		}
		UWLProfile& Profile = UWLProfile::Get();
		Profile.AccountEmail = Email;
		const FString NewToken = Data->GetStringField(TEXT("token"));
		// 92.5: the ticket lives in the keychain, never in GameUserSettings.ini - but if the keychain refuses
		// (locked, or a platform without one), the token stays in the profile for this session: a successful
		// login must not leave the player seated without a token.
		if (WLKeychain::Save(WLKeychain::AccountService, Email, NewToken))
		{
			Profile.AccountToken.Reset();
		}
		else
		{
			Profile.AccountToken = NewToken;
		}
		Profile.SaveConfig();
		UE_LOG(LogTemp, Display, TEXT("WL net: logged in as %s, active %d"), *Email, Data->GetBoolField(TEXT("active")) ? 1 : 0);
		if (Profile.bOnline && !Self->IsConnected())
		{
			Self->Reconnect(); // 31.3: online was chosen before the login
		}
		Self->CheckAccount(); // until when it is paid, and the checkout link
	});
}

FString UWLNet::AccountToken() const
{
	if (!DevToken.IsEmpty())
	{
		return DevToken;
	}
	const UWLProfile& Profile = UWLProfile::Get();
	FString Token;
	if (WLKeychain::Load(WLKeychain::AccountService, Profile.AccountEmail, Token) && !Token.IsEmpty())
	{
		return Token;
	}
	// 92.5: profiles from before the keychain kept the ticket in the ini. Move it once - and only keep
	// using the ini value if the keychain refuses, so a locked keychain does not log the player out.
	if (!Profile.AccountToken.IsEmpty())
	{
		const FString Legacy = Profile.AccountToken;
		if (WLKeychain::Save(WLKeychain::AccountService, Profile.AccountEmail, Legacy))
		{
			UWLProfile& Mutable = UWLProfile::Get();
			Mutable.AccountToken.Reset();
			Mutable.SaveConfig();
			UE_LOG(LogTemp, Display, TEXT("WL net: account token moved into the keychain"));
		}
		return Legacy;
	}
	return FString();
}

void UWLNet::Authorize(IHttpRequest& Request, const FString& Token)
{
	// 92.5: the ticket is a 30-day credential, not a lesser one than the password. A relay outside this
	// machine gets it only over TLS; a plain-http relay there answers 409 and the game shows no session.
	if (!Token.IsEmpty() && WLNet::PasswordAllowed(HttpBase))
	{
		Request.SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}
}

void UWLNet::CheckAccount()
{
	if (AccountToken().IsEmpty())
	{
		AccountInfo.Reset(); // nobody logged in: the page shows its "Enter"
		return;
	}
	AccountInfo = WLSettings::T(TEXT("Konto: einen Moment …"));
	CheckoutUrl.Reset(); // only what this relay says now counts
	bAccountActive = bAccountLocked = false;
	const FString Token = AccountToken();
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(HttpBase + TEXT("/me"));
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(WLNet::HttpTimeoutS);
	Authorize(*Request, Token);
	const TWeakObjectPtr<UWLNet> Self(this);
	Request->OnProcessRequestComplete().BindLambda([Self, Token](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!Self.IsValid())
		{
			return;
		}
		const int32 Code = bConnected && Response ? Response->GetResponseCode() : 0;
		if (Code == 401)
		{
			// The token ran out (30 days) or the account is gone: drop it, the next Hello would only be ignored.
			// Only that token: a login that landed meanwhile brought a new one, and a -wltoken= never was stored
			UWLProfile& Profile = UWLProfile::Get();
			if (Self->AccountToken() == Token)
			{
				// 92.5: drop the keychain entry too, or the next start would read it again
				WLKeychain::Delete(WLKeychain::AccountService, Profile.AccountEmail);
				Profile.AccountToken.Reset();
				Profile.SaveConfig();
			}
			Self->AccountInfo = WLSettings::T(TEXT("Konto: Anmeldung abgelaufen, bitte neu anmelden"));
			UE_LOG(LogTemp, Display, TEXT("WL net: token ran out, dropped"));
			return;
		}
		// {"email", "name", "active", "paid_until", "checkout"}
		TSharedPtr<FJsonObject> Data;
		const TSharedRef<TJsonReader<>> Read = TJsonReaderFactory<>::Create(Code == 200 ? Response->GetContentAsString() : FString());
		if (Code != 200 || !FJsonSerializer::Deserialize(Read, Data) || !Data.IsValid())
		{
			Self->AccountInfo = Code == 429 ? WLSettings::T(TEXT("Konto: Server ausgelastet, bitte gleich noch einmal")) : WLSettings::T(TEXT("Konto: Server nicht erreichbar"));
			return;
		}
		Self->CheckoutUrl = Data->GetStringField(TEXT("checkout"));
		const double PaidUntil = Data->GetNumberField(TEXT("paid_until"));
		const bool bLocked = Data->GetBoolField(TEXT("locked"));
		Self->bAccountLocked = bLocked;
		Self->bAccountActive = Data->GetBoolField(TEXT("active"));
		Self->AccountInfo = bLocked ? FString(WLSettings::T(TEXT("Konto: gesperrt")))
			: !Data->GetBoolField(TEXT("active")) ? FString(WLSettings::T(TEXT("Konto: angemeldet, noch nicht freigeschaltet")))
			: PaidUntil > double(FDateTime::UtcNow().ToUnixTimestamp())
				? WLSettings::Format(TEXT("Konto: freigeschaltet bis {0}"), { FDateTime::FromUnixTimestamp(int64(PaidUntil)).ToString(TEXT("%d.%m.%Y")) })
				: FString(WLSettings::T(TEXT("Konto: freigeschaltet")));
		UE_LOG(LogTemp, Display, TEXT("WL net: %s"), *Self->AccountInfo);
	});
	Request->ProcessRequest();
}

void UWLNet::Subscribe()
{
	const FString Email = UWLProfile::Get().AccountEmail;
	if (Email.IsEmpty() || AccountToken().IsEmpty())
	{
		AccountInfo = WLSettings::T(TEXT("Konto: bitte zuerst anmelden"));
		return;
	}
	if (bAccountLocked || bAccountActive)
	{
		// Paying only helps an open account: an active one would pay twice, a locked one for nothing
		AccountInfo = WLSettings::T(bAccountLocked ? TEXT("Konto: gesperrt") : TEXT("Konto: schon freigeschaltet"));
		return;
	}
	if (CheckoutUrl.IsEmpty())
	{
		AccountInfo = WLSettings::T(TEXT("Konto: kein Abo-Angebot vom Server"));
		return;
	}
	if (!CheckoutUrl.StartsWith(TEXT("https://")))
	{
		// The link comes from the relay: only a web page goes to the OS, no file:// or app scheme
		AccountInfo = WLSettings::T(TEXT("Konto: der Server schickt keinen sicheren Abo-Link"));
		return;
	}
	// The payment provider's page; it pays the account with this e-mail, the relay's webhook opens the seat
	FPlatformProcess::LaunchURL(*(CheckoutUrl + TEXT("?prefilled_email=") + FGenericPlatformHttp::UrlEncode(Email)), nullptr, nullptr);
	AccountInfo = WLSettings::T(TEXT("Konto: Kasse im Browser geöffnet"));
	UE_LOG(LogTemp, Display, TEXT("WL net: checkout opened for %s"), *Email);
}

void UWLNet::SendChat(const FString& Text)
{
	if (!HasSession() || Text.TrimStartAndEnd().IsEmpty())
	{
		return;
	}
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetNumberField(TEXT("pid"), PlayerId);
	Body->SetStringField(TEXT("text"), Text.Left(140));
	PostJson(TEXT("/chat"), Json(Body), [this](int32 Code, const FString&)
	{
		UE_LOG(LogTemp, Display, TEXT("WL net: chat sent, relay says %d"), Code);
		if (Code == 200)
		{
			NextChatPoll = 0.0; // fetch the own line right away instead of up to two seconds later
		}
		else if (Code == 429)
		{
			ChatInfo = TEXT("Chat: höchstens fünf Zeilen je Minute");
		}
		else if (Code != 0)
		{
			ChatInfo = TEXT("Chat: nicht angenommen");
		}
	});
}

void UWLNet::ReportChat()
{
	if (!HasSession())
	{
		return;
	}
	// The newest line of someone else: own lines are no reason to report
	const WLNet::FChatLine* Target = nullptr;
	for (int32 i = Chat.Num() - 1; i >= 0 && !Target; --i)
	{
		if (Chat[i].From != PlayerId)
		{
			Target = &Chat[i];
		}
	}
	if (!Target)
	{
		ChatInfo = TEXT("Chat: keine fremde Zeile zum Melden");
		return;
	}
	const uint32 Reported = Target->Seq;
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetNumberField(TEXT("pid"), PlayerId);
	Body->SetNumberField(TEXT("seq"), Reported);
	PostJson(TEXT("/report"), Json(Body), [this, Reported](int32 Code, const FString&)
	{
		UE_LOG(LogTemp, Display, TEXT("WL net: line %u reported, relay says %d"), Reported, Code);
		ChatInfo = Code == 200 ? TEXT("Chat: gemeldet") : TEXT("Chat: Meldung nicht angekommen");
	});
}

void UWLNet::GetRemoteRiders(TArray<WLNet::FRiderState>& Out) const
{
	Out.Reset();
	// 54.5: the clock the places were filed under, so a rider is where the buffer says and not seconds off
	const double Now = WLNet::NetClock();
	for (const TPair<uint16, FRemote>& Pair : Remote)
	{
		if (!Pair.Value.Buffer.bHas)
		{
			continue; // only the rider info arrived so far: no place to put the bike yet
		}
		WLNet::FRiderState Rider;
		Rider.Id = Pair.Key;
		// 48.3: the line of the route that rider reports, not necessarily the own one
		Rider.State = Pair.Value.Buffer.Sample(Now, MapFor(Pair.Value.Buffer.Newest.Route));
		Out.Add(Rider);
	}
}

bool UWLNet::GetRiderInfo(uint16 Id, WLNet::FRiderInfo& Out) const
{
	if (const FRemote* Entry = Remote.Find(Id); Entry && Entry->bHasInfo)
	{
		Out = Entry->Info;
		return true;
	}
	return false;
}
