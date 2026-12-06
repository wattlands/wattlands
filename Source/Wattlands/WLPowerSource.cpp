#include "WLPowerSource.h"
#include "Algo/AllOf.h"
#include "WLBike.h"
#include "WLAnt.h"
#include "WLBle.h"
#include "WLBleParse.h"
#include "WLProfile.h"
#include "Misc/CommandLine.h"
#include "Common/UdpSocketBuilder.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "IPAddress.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

namespace
{
	// Bots hang on their own bike and need neither UDP port nor Bluetooth: eight bikes would otherwise
	// fight over the same port and start the BLE search eight times with -wlble
	bool IsBotOwner(const UActorComponent* Component)
	{
		const AWLBike* Bike = Component ? Cast<AWLBike>(Component->GetOwner()) : nullptr;
		return Bike && Bike->IsBot();
	}
}

float UWLKeyboardPower::GetWatts(float DeltaSeconds)
{
	// ponytail: only the first player, enough for solo MVP
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (PC)
	{
		// Gamepad: d-pad digital, left stick analog (dead zone 0.2)
		const float Stick = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY);
		const float Up = FMath::Max(PC->IsInputKeyDown(EKeys::Up) || PC->IsInputKeyDown(EKeys::Gamepad_DPad_Up) ? 1.f : 0.f,
			Stick > 0.2f ? Stick : 0.f);
		const float Down = FMath::Max(PC->IsInputKeyDown(EKeys::Down) || PC->IsInputKeyDown(EKeys::Gamepad_DPad_Down) ? 1.f : 0.f,
			Stick < -0.2f ? -Stick : 0.f);
		Watts += WattsPerSecond * (Up - Down) * DeltaSeconds;
		Watts = FMath::Clamp(Watts, 0.f, MaxWatts);
	}
	return Watts;
}

void UWLTrainerPower::BeginPlay()
{
	Super::BeginPlay();
	if (IsBotOwner(this))
	{
		return;
	}

	Socket = FUdpSocketBuilder(TEXT("WLTrainer"))
		.AsNonBlocking()
		.BoundToAddress(FIPv4Address(127, 0, 0, 1))
		.BoundToPort(ListenPort)
		.Build();

	BridgeAddr = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->CreateInternetAddr();
	BridgeAddr->SetIp(FIPv4Address(127, 0, 0, 1).Value);
	BridgeAddr->SetPort(BridgePort);
}

void UWLTrainerPower::EndPlay(const EEndPlayReason::Type Reason)
{
	// Do not leave the trainer in the ERG target: back to free simulation, even when the game ends
	if (Socket && BridgeAddr && ErgWatts > 0.f)
	{
		const FTCHARToUTF8 Message(TEXT("grade 0.00 1.00"));
		int32 Sent = 0;
		Socket->SendTo(reinterpret_cast<const uint8*>(Message.Get()), Message.Length(), Sent, *BridgeAddr);
	}
	if (Socket)
	{
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
		Socket = nullptr;
	}
	Super::EndPlay(Reason);
}

bool UWLTrainerPower::ParseMessage(const FString& Message, float& OutWatts, float& OutCadence, float& OutHeartRate)
{
	TArray<FString> Parts;
	Message.ParseIntoArrayWS(Parts);
	if (Parts.Num() < 2 || Parts.Num() > 3 || !Algo::AllOf(Parts, [](const FString& Part) { return Part.IsNumeric(); }))
	{
		return false;
	}
	OutHeartRate = Parts.Num() == 3 ? FMath::Clamp(FCString::Atof(*Parts[2]), 0.f, 250.f) : 0.f;
	// Clamp network values: huge digit strings would otherwise be inf -> NaN in physics and camera
	OutWatts = FMath::Clamp(FCString::Atof(*Parts[0]), 0.f, 3000.f);
	OutCadence = FMath::Clamp(FCString::Atof(*Parts[1]), 0.f, 250.f);
	return true;
}

float UWLTrainerPower::GetWatts(float DeltaSeconds)
{
	uint32 Pending = 0;
	// At most 32 packets per frame so a packet flood does not block the frame
	for (int32 Packets = 0; Socket && Packets < 32 && Socket->HasPendingData(Pending); ++Packets)
	{
		uint8 Buffer[128];
		int32 Read = 0;
		if (!Socket->Recv(Buffer, sizeof(Buffer) - 1, Read) || Read <= 0)
		{
			break;
		}
		Buffer[Read] = 0;
		if (ParseMessage(FString(ANSI_TO_TCHAR(reinterpret_cast<const char*>(Buffer))), Watts, Cadence, HeartRate))
		{
			LastDataTime = FPlatformTime::Seconds();
		}
	}
	return Watts;
}

bool UWLTrainerPower::IsActive() const
{
	return FPlatformTime::Seconds() - LastDataTime < TimeoutSeconds;
}

float UWLTrainerPower::ScaleGrade(float GradePercent, float DifficultyPct)
{
	// Grade times difficulty (default 50 %: 10 % feels like 5 %). Descents are halved once more
	// so the trainer does not spin out downhill: -10 % becomes -2.5 % at 50 %.
	// The in-game physics still computes with the real grade.
	return GradePercent * FMath::Clamp(DifficultyPct, 0.f, 100.f) / 100.f * (GradePercent < 0.f ? 0.5f : 1.f);
}

float UWLTrainerPower::GearFactor(int32 InGear)
{
	// Gear 1 = 0.70x, gear 12 = 1.25x resistance. A real chainring ratio cannot be
	// represented by the FTMS simulation; the bridge scales grade, rolling resistance and CdA for it.
	return 0.70f + 0.05f * (FMath::Clamp(InGear, 1, MaxGear) - 1);
}

void UWLTrainerPower::SetErgTarget(float TargetWatts)
{
	const float Target = TargetWatts > 0.f ? FMath::Clamp(TargetWatts, 1.f, MaxErgWatts) : 0.f;
	// On/off: send the target immediately when switching on, and the grade again when switching off
	if ((Target > 0.f) != (ErgWatts > 0.f))
	{
		SentGrade = 1000.f;
		SentFactor = -1.f;
		SentErg = -1.f;
	}
	ErgWatts = Target;
}

void UWLTrainerPower::SetGrade(float RoadGradePercent)
{
	// In ERG mode the trainer holds the target watts; grade and gear then have no effect
	if (ErgWatts > 0.f)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Socket || !BridgeAddr || !IsActive() || (FMath::Abs(ErgWatts - SentErg) < 0.5f && Now - LastErgTime < 1.0))
		{
			return;
		}
		const FTCHARToUTF8 Message(*FString::Printf(TEXT("erg %.0f"), ErgWatts));
		int32 Sent = 0;
		Socket->SendTo(reinterpret_cast<const uint8*>(Message.Get()), Message.Length(), Sent, *BridgeAddr);
		SentErg = ErgWatts;
		LastErgTime = Now;
		return;
	}
	const float GradePercent = ScaleGrade(RoadGradePercent, UWLProfile::Get().TrainerDifficultyPct);
	const float Factor = GearFactor(Gear);
	// Only on a noticeable change or every second; the bridge additionally throttles
	const double Now = FPlatformTime::Seconds();
	if (!Socket || !BridgeAddr || !IsActive() || (FMath::Abs(GradePercent - SentGrade) < 0.1f
		&& FMath::Abs(Factor - SentFactor) < 0.001f && Now - LastGradeTime < 1.0))
	{
		return;
	}
	const FTCHARToUTF8 Message(*FString::Printf(TEXT("grade %.2f %.2f"), GradePercent, Factor));
	int32 Sent = 0;
	Socket->SendTo(reinterpret_cast<const uint8*>(Message.Get()), Message.Length(), Sent, *BridgeAddr);
	SentGrade = GradePercent;
	SentFactor = Factor;
	LastGradeTime = Now;
}

void UWLBlePower::BeginPlay()
{
	Super::BeginPlay();
	if (IsBotOwner(this))
	{
		return;
	}
	// 83.1: -wlant looks for the ANT+ USB stick (so far only found and logged); -wlnoble keeps every sensor
	// radio off, the stick included
	if (FParse::Param(FCommandLine::Get(), TEXT("wlant")) && !FParse::Param(FCommandLine::Get(), TEXT("wlnoble")))
	{
		WLAnt::Start();
	}
	// The component always hangs on the bike, so its BeginPlay also runs without -wlble: without the flag and
	// without a device selection it may neither trigger the Bluetooth dialog nor take the connection away from the UDP path
	// -wlbuttons starts Bluetooth only for the click remote (2.8)
	const bool bButtons = FParse::Param(FCommandLine::Get(), TEXT("wlbuttons"));
	if (!bButtons && !FParse::Param(FCommandLine::Get(), TEXT("wlble")) && !UWLProfile::Get().UsesBle())
	{
		return;
	}
	// -wlnoble: check.sh's screenshots need no trainer; a process without the Bluetooth permission (started
	// from a background shell) is killed by macOS (TCC) the moment the search starts
	if (FParse::Param(FCommandLine::Get(), TEXT("wlnoble")))
	{
		return;
	}
	if (!WLBle::Start())
	{
		return;
	}
	bStarted = true;
	// Without -wlble and without a power selection the bike rides over the UDP bridge: the BLE layer must
	// then not occupy the trainer in the background (heart rate strap and cadence sensor still run
	// over Bluetooth, but need no power search)
	WLBle::WatchPower(FParse::Param(FCommandLine::Get(), TEXT("wlble")) || UWLProfile::Get().UsesBlePower());
	ApplyAssignments();
	WLBle::WatchFitnessMachine(true);
	WLBle::WatchButtons(true);
	UE_LOG(LogTemp, Display, TEXT("WL BLE trainer search started"));
}

void UWLBlePower::ApplyAssignments()
{
	const UWLProfile& Profile = UWLProfile::Get();
	// Autoconnect off (24.8): the device stays remembered, but nothing connects to it until it is picked again
	WLBle::Assign(WLBle::EChannel::Power, Profile.bBlePowerAuto ? Profile.BlePowerId : FString(WLBle::OffDevice));
	WLBle::Assign(WLBle::EChannel::HeartRate, Profile.bBlePulseAuto ? Profile.BlePulseId : FString(WLBle::OffDevice));
	WLBle::Assign(WLBle::EChannel::Cadence, Profile.bBleCadenceAuto ? Profile.BleCadenceId : FString(WLBle::OffDevice));
}

void UWLBlePower::StartPairing()
{
	// -wlnoble holds for the device page too: the demo video opens it and would otherwise connect the real
	// trainer in range (56.2); -wlfakedevices fills the list without Bluetooth
	if (FParse::Param(FCommandLine::Get(), TEXT("wlnoble")))
	{
		return;
	}
	if (!bStarted)
	{
		// Device selection without -wlble: start Bluetooth now, otherwise there would be nothing to select
		if (!WLBle::Start())
		{
			return;
		}
		bStarted = true;
		WLBle::WatchPower(FParse::Param(FCommandLine::Get(), TEXT("wlble")) || UWLProfile::Get().UsesBlePower());
		ApplyAssignments();
		WLBle::WatchFitnessMachine(true);
	}
	WLBle::SetPairing(true);
	UE_LOG(LogTemp, Display, TEXT("WL BLE device selection opened"));
}

void UWLBlePower::StopPairing()
{
	if (!bStarted)
	{
		return;
	}
	WLBle::SetPairing(false);
	// without -wlble and without a device selection the ride needs no Bluetooth: off, otherwise it would
	// take the trainer away from the running UDP bridge (also applies when the selection was just reset).
	// -wlbuttons keeps Bluetooth open for the click remote (2.8)
	if (!FParse::Param(FCommandLine::Get(), TEXT("wlbuttons"))
		&& !FParse::Param(FCommandLine::Get(), TEXT("wlble")) && !UWLProfile::Get().UsesBle())
	{
		WLBle::WatchFitnessMachine(false);
		WLBle::Stop();
		bStarted = false;
	}
}

void UWLBlePower::EndPlay(const EEndPlayReason::Type Reason)
{
	// Do not leave the trainer in the ERG target: flat free simulation, then disconnect
	if (bStarted)
	{
		WLBle::WriteControlPoint(WLBleParse::Simulation(0.f, 0.004f, 0.51f));
		WLBle::WatchFitnessMachine(false);
		WLBle::Stop();
	}
	if (!IsBotOwner(this))
	{
		WLAnt::Stop(); // 83.1: free the stick for Scripts/ant_bridge.py and the next start
	}
	Super::EndPlay(Reason);
}

float UWLBlePower::GetWatts(float DeltaSeconds)
{
	return WLBle::Watts();
}

float UWLBlePower::GetCadence() const
{
	return WLBle::Cadence();
}

float UWLBlePower::GetHeartRate() const
{
	return WLBle::HeartRate();
}

bool UWLBlePower::IsActive() const
{
	return WLBle::HasData();
}

void UWLBlePower::SetErgTarget(float TargetWatts)
{
	const float Target = TargetWatts > 0.f ? FMath::Clamp(TargetWatts, 1.f, MaxErgWatts) : 0.f;
	// On/off: send the new target immediately when switching, not only on the next change
	if ((Target > 0.f) != (ErgWatts > 0.f))
	{
		SentGrade = 1000.f;
		SentFactor = -1.f;
		SentErg = -1.f;
		LastGradeTime = 0.0;
		LastErgTime = 0.0;
	}
	ErgWatts = Target;
}

void UWLBlePower::SetGrade(float RoadGradePercent)
{
	if (!bStarted)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (ErgWatts > 0.f)
	{
		if (FMath::Abs(ErgWatts - SentErg) < 0.5f && Now - LastErgTime < 1.0)
		{
			return;
		}
		WLBle::WriteControlPoint(WLBleParse::TargetPower(ErgWatts));
		SentErg = ErgWatts;
		LastErgTime = Now;
		return;
	}
	// same scaling as the UDP bridge: difficulty from the profile, gear as a factor on
	// grade, rolling resistance and air resistance
	const float GradePercent = UWLTrainerPower::ScaleGrade(RoadGradePercent, UWLProfile::Get().TrainerDifficultyPct);
	const float Factor = UWLTrainerPower::GearFactor(Gear);
	if (FMath::Abs(GradePercent - SentGrade) < 0.1f && FMath::Abs(Factor - SentFactor) < 0.001f
		&& Now - LastGradeTime < 1.0)
	{
		return;
	}
	WLBle::WriteControlPoint(WLBleParse::Simulation(GradePercent * Factor, 0.004f * Factor, 0.51f * Factor));
	SentGrade = GradePercent;
	SentFactor = Factor;
	LastGradeTime = Now;
}
