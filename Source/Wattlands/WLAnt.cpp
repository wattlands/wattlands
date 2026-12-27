#include "WLAnt.h"
#include "WLAntParse.h"
#include "WLProfile.h"
#include "WLSettings.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

const TCHAR* WLAnt::StateName(EState State)
{
	// UI text like WLBle::StateName, translated in WLSettings.cpp
	switch (State)
	{
	case EState::Off: return TEXT("aus");
	case EState::Searching: return TEXT("Suche läuft …");
	case EState::NoStick: return TEXT("kein USB-Stick");
	case EState::Busy: return TEXT("Stick belegt");
	case EState::NoKey: return TEXT("Netzwerkschlüssel fehlt");
	case EState::Failed: return TEXT("Stick antwortet nicht");
	case EState::Ready: return TEXT("bereit");
	}
	return TEXT("unbekannt");
}

bool WLAnt::LoadNetworkKey(TArray<uint8>& Out)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectSavedDir() / TEXT("ant_network_key"))))
	{
		return false;
	}
	// One line of 16 hex digits; spaces between the bytes are fine, anything else is broken
	FString Digits;
	for (const TCHAR C : Text.TrimStartAndEnd())
	{
		if (C == TEXT(' ') || C == TEXT('\t') || C == TEXT('\n') || C == TEXT('\r'))
		{
			continue;
		}
		if (!FChar::IsHexDigit(C))
		{
			return false;
		}
		Digits.AppendChar(C);
	}
	if (Digits.Len() != 16)
	{
		return false;
	}
	TArray<uint8> Key;
	for (int32 At = 0; At < 16; At += 2)
	{
		Key.Add(static_cast<uint8>(FParse::HexNumber(*Digits.Mid(At, 2))));
	}
	Out = MoveTemp(Key);
	return true;
}

FString WLAnt::DeviceName(uint8 Type, uint32 Number, int32 Language)
{
	FString Kind;
	switch (Type & 0x7F)
	{
	case WLAntParse::TypeFec: Kind = WLSettings::T(TEXT("Trainer"), Language); break;
	case WLAntParse::TypePower: Kind = TEXT("Powermeter"); break;
	case WLAntParse::TypeHeartRate: Kind = WLSettings::T(TEXT("Pulsgurt"), Language); break;
	case WLAntParse::TypeSpeedCadence:
	case WLAntParse::TypeCadence: Kind = WLSettings::T(TEXT("Trittfrequenz"), Language); break;
	default: Kind = WLSettings::T(TEXT("Gerät"), Language); break;
	}
	return FString::Printf(TEXT("ANT+ %s %u"), *Kind, Number);
}

TArray<WLBle::FDevice> WLAnt::AllDevices()
{
	TArray<WLBle::FDevice> Out = WLBle::Devices();
	TArray<WLBle::FDevice> Seen = Devices();
	// 83.5: -wlfakedevices brings two ANT+ samples for screenshots without a stick (as WLBle does)
	if (Seen.IsEmpty() && FParse::Param(FCommandLine::Get(), TEXT("wlfakedevices")))
	{
		const double Now = FPlatformTime::Seconds();
		WLBle::FDevice Trainer;
		Trainer.Id = TEXT("ant:17:4711"); // FE-C
		Trainer.Name = DeviceName(WLAntParse::TypeFec, 4711);
		Trainer.Rssi = -54;
		Trainer.Services = WLBle::ServiceFtms | WLBle::ServiceCyclingPower;
		Trainer.LastSeen = Now;
		WLBle::FDevice Strap;
		Strap.Id = TEXT("ant:120:8123"); // heart rate strap
		Strap.Name = DeviceName(WLAntParse::TypeHeartRate, 8123);
		Strap.Rssi = -68;
		Strap.Services = WLBle::ServiceHeartRate;
		Strap.LastSeen = Now;
		Seen = { Trainer, Strap };
	}
	for (WLBle::FDevice Device : Seen)
	{
		// The type label follows the UI language; the stick stores a plain name without one
		uint8 Type = 0;
		uint32 Number = 0;
		if (WLAntParse::ParseDeviceId(Device.Id, Type, Number))
		{
			Device.Name = DeviceName(Type, Number, UWLProfile::Get().Language);
		}
		Out.Add(Device); // the ids are unique; AddOrUpdateDevice would restamp LastSeen and defeat the aging
	}
	return Out;
}

#if !PLATFORM_MAC

// Windows and Linux: no native ANT yet, Scripts/ant_bridge.py stays the way there (decision of 12.11.2026)
void WLAnt::Start() {}
void WLAnt::Stop() {}
WLAnt::EState WLAnt::GetState() { return EState::NoStick; }
void WLAnt::Assign(WLBle::EChannel, const FString&) {}
TArray<WLBle::FDevice> WLAnt::Devices() { return {}; }
void WLAnt::SetPairing(bool) {}
void WLAnt::ForgetDevices() {}
bool WLAnt::HasData() { return false; }
float WLAnt::Watts() { return 0.f; }
float WLAnt::Cadence() { return 0.f; }
float WLAnt::HeartRate() { return 0.f; }
bool WLAnt::IsConnected(WLBle::EChannel) { return false; }
FString WLAnt::ConnectedName(WLBle::EChannel) { return FString(); }
bool WLAnt::ControlAvailable() { return false; }
void WLAnt::SetTrackResistance(double, double) {}
void WLAnt::SetTargetPower(double) {}
void WLAnt::SetUserConfiguration(double, double) {}
bool WLAnt::CalibrationAvailable() { return false; }
void WLAnt::StartCalibration() {}
int32 WLAnt::CalibrationState() { return 0; }

#endif
