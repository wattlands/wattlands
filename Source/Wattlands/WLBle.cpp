#include "WLBle.h"
#include "WLBleParse.h"
#include "WLSettings.h"

namespace
{
	// 131.1: button edges from the BLE thread to the game thread (one producer, one consumer per platform)
	FCriticalSection GButtonLock;
	TArray<WLBle::EButton> GButtonQueue;
}

void WLBle::PushButton(EButton Button)
{
	if (Button == EButton::None)
	{
		return;
	}
	FScopeLock Lock(&GButtonLock);
	GButtonQueue.Add(Button);
}

WLBle::EButton WLBle::TakeButton()
{
	FScopeLock Lock(&GButtonLock);
	if (GButtonQueue.IsEmpty())
	{
		return EButton::None;
	}
	const EButton Button = GButtonQueue[0];
	GButtonQueue.RemoveAt(0);
	return Button;
}

WLBle::EButton WLBle::ClickButtonForBit(uint32 ClickBit)
{
	using namespace WLBleParse;
	switch (ClickBit)
	{
	case ClickLeft: return EButton::Left;
	case ClickRight: return EButton::Right;
	case ClickUp: return EButton::Up;
	case ClickDown: return EButton::Down;
	case ClickPlus: return EButton::Plus;
	case ClickMinus: return EButton::Minus;
	case ClickA: return EButton::A;
	case ClickB: return EButton::B;
	case ClickY: return EButton::Y;
	case ClickZ: return EButton::Z;
	default: return EButton::None;
	}
}

#if !PLATFORM_MAC && !PLATFORM_WINDOWS

// Other platforms: Linux comes later; until then the module only reports that Bluetooth is missing.
// The UDP path via trainer_bridge.py remains the fallback. Windows and Mac implement the interface
// in Windows/WLBleWin.cpp (WinRT) and Mac/WLBleMac.mm (CoreBluetooth).
bool WLBle::Start() { return false; }
void WLBle::Stop() {}
void WLBle::Scan(bool) {}
TArray<WLBle::FDevice> WLBle::Devices() { return {}; }
bool WLBle::SetFakeConnected(bool) { return false; }
bool WLBle::IsDemoAutoconnect() { return false; }
void WLBle::Connect(const FString&) {}
bool WLBle::IsConnected() { return false; }
FString WLBle::ConnectedName() { return FString(); }
WLBle::EState WLBle::GetState() { return EState::Unsupported; }
void WLBle::WatchFitnessMachine(bool) {}
void WLBle::WatchPower(bool) {}
bool WLBle::HasData() { return false; }
float WLBle::Watts() { return 0.f; }
float WLBle::Cadence() { return 0.f; }
float WLBle::HeartRate() { return 0.f; }
void WLBle::WriteControlPoint(const TArray<uint8>&) {}
void WLBle::SpinDown(bool) {}
int32 WLBle::SpinDownState() { return 0; }
void WLBle::WatchButtons(bool) {}
void WLBle::Assign(EChannel, const FString&) {}
void WLBle::ForgetDevices() {}
void WLBle::SetPairing(bool) {}
bool WLBle::ControlAvailable() { return false; }

#endif

const TCHAR* WLBle::StateName(EState State)
{
	switch (State)
	{
	case EState::Unsupported: return TEXT("Bluetooth nicht verfügbar");
	case EState::Unauthorized: return TEXT("Bluetooth nicht erlaubt");
	case EState::Off: return TEXT("Bluetooth aus");
	case EState::Ready: return TEXT("bereit");
	default: return TEXT("unbekannt");
	}
}

int32 WLBle::AddOrUpdateDevice(TArray<FDevice>& Devices, const FDevice& Device)
{
	if (Device.Id.IsEmpty())
	{
		return INDEX_NONE;
	}
	for (int32 Index = 0; Index < Devices.Num(); ++Index)
	{
		FDevice& Known = Devices[Index];
		if (Known.Id.Equals(Device.Id, ESearchCase::IgnoreCase))
		{
			Known.Rssi = Device.Rssi;
			Known.LastSeen = FPlatformTime::Seconds(); // 48.2: every advertisement keeps the device in the list
			// an advertisement may omit its services; the bits seen so far stay (24.8)
			Known.Services |= Device.Services;
			if (!Device.Name.IsEmpty())
			{
				Known.Name = Device.Name;
			}
			// the advertisement sometimes leaves the manufacturer data out of a later packet
			if (Device.CompanyId != 0)
			{
				Known.CompanyId = Device.CompanyId;
			}
			return Index;
		}
	}
	Devices.Add(Device);
	Devices.Last().LastSeen = FPlatformTime::Seconds();
	return Devices.Num() - 1;
}

void WLBle::SetDeviceConnected(TArray<FDevice>& Devices, const FString& Id, bool bConnected)
{
	for (FDevice& Device : Devices)
	{
		if (Id.IsEmpty() || Device.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			Device.bConnected = bConnected;
			// 101.1: the battery service is only readable while connected; a level from the old
			// connection would be a guess
			Device.Battery = bConnected ? Device.Battery : INDEX_NONE;
		}
	}
}

void WLBle::SetDeviceBattery(TArray<FDevice>& Devices, const FString& Id, int32 Level)
{
	if (Id.IsEmpty() || Level < 0 || Level > 100)
	{
		return; // an unknown id and a broken packet leave the list as it is
	}
	for (FDevice& Device : Devices)
	{
		if (Device.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			Device.Battery = Level;
		}
	}
}

int32 WLBle::BatteryLevel(const TArray<FDevice>& Devices, const FString& Id)
{
	for (const FDevice& Device : Devices)
	{
		if (Device.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			return Device.Battery;
		}
	}
	return INDEX_NONE;
}

bool WLBle::IsLowBattery(int32 Level)
{
	return Level >= 0 && Level < LowBatteryPercent;
}

FString WLBle::BatteryLabel(int32 Level, int32 Language)
{
	return Level < 0 ? FString()
		: WLSettings::Format(TEXT("Batterie {0} %"), { WLSettings::Num(static_cast<float>(Level)) }, Language);
}

void WLBle::SetDevicePairingStale(TArray<FDevice>& Devices, const FString& Id, bool bStale)
{
	for (FDevice& Device : Devices)
	{
		if (Device.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			Device.bPairingStale = bStale;
		}
	}
}

bool WLBle::PairingStale(const TArray<FDevice>& Devices, const FString& Id)
{
	for (const FDevice& Device : Devices)
	{
		if (Device.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			return Device.bPairingStale;
		}
	}
	return false;
}

TArray<FString> WLBle::Choices(EChannel Channel, const TArray<FDevice>& Devices, const FString& Chosen)
{
	const uint8 Mask = Channel == EChannel::Power ? (ServiceFtms | ServiceCyclingPower)
		: Channel == EChannel::Cadence ? ServiceSpeedCadence : ServiceHeartRate;
	// 48.2: a device chosen before stays reachable (it may be nameless or offer another service), and one
	// in use never ages out - its advertisement stops while it rides. Everything else disappears from the
	// list after StaleSeconds without a new advertisement, so a put-away sensor does not stay forever
	const double Now = FPlatformTime::Seconds();
	auto Keep = [Mask, &Chosen, Now](const FDevice& Device)
	{
		// 48.2: a device chosen before stays reachable, it may be nameless or offer another service
		if (!Chosen.IsEmpty() && Device.Id.Equals(Chosen, ESearchCase::IgnoreCase))
		{
			return true;
		}
		// ... and a device in use never ages out: its advertisement stops while it rides. The mark only
		// keeps it past StaleSeconds, it does not widen the channel - a trainer is no heart-rate strap
		if (Device.LastSeen > 0.0 && Now - Device.LastSeen > StaleSeconds && !Device.bConnected)
		{
			return false;
		}
		// Advertisement without services: a named device stays selectable in every channel, otherwise it would be
		// unreachable via the list. A nameless one without services is no help in any channel (24.8)
		return (Device.Services & Mask) != 0 || (Device.Services == 0 && !Device.Name.IsEmpty());
	};
	TArray<FString> Result{ FString(), OffDevice };
	// 48.2: the devices that offer this channel first, so a named headset no longer sits between the sensors
	for (const FDevice& Device : Devices)
	{
		if ((Device.Services & Mask) != 0 && Keep(Device))
		{
			Result.Add(Device.Id);
		}
	}
	for (const FDevice& Device : Devices)
	{
		if ((Device.Services & Mask) == 0 && Keep(Device))
		{
			Result.Add(Device.Id);
		}
	}
	return Result;
}

FString WLBle::ServicesLabel(uint8 Services, int32 Language)
{
	TArray<FString> Parts;
	if ((Services & ServiceFtms) != 0)
	{
		Parts.Add(TEXT("Trainer"));
	}
	if ((Services & ServiceCyclingPower) != 0)
	{
		Parts.Add(TEXT("Powermeter"));
	}
	if ((Services & ServiceHeartRate) != 0)
	{
		Parts.Add(WLSettings::T(TEXT("Pulssensor"), Language));
	}
	if ((Services & ServiceSpeedCadence) != 0)
	{
		Parts.Add(WLSettings::T(TEXT("Trittfrequenz"), Language));
	}
	return FString::Join(Parts, TEXT(" + "));
}

FString WLBle::ManufacturerName(int32 CompanyId, int32 Language)
{
	// Bluetooth SIG company identifiers seen on bike hardware; everything else stays named by its number,
	// because a guessed brand name in the list would be worse than none
	switch (CompanyId)
	{
	case 0x0006: return TEXT("Microsoft");
	case 0x000F: return TEXT("Broadcom");
	case 0x004C: return TEXT("Apple");
	case 0x006B: return TEXT("Polar");
	case 0x0075: return TEXT("Samsung");
	case 0x0087: return TEXT("Garmin");
	case 0x009F: return TEXT("Suunto");
	case 0x00B1: return TEXT("Saris");
	case 0x00E0: return TEXT("Google");
	case 0x01BA: return TEXT("Stages");
	case 0x01FC: return TEXT("Wahoo");
	case 0x026D: return TEXT("Technogym");
	case 0x0323: return TEXT("Rotor");
	case 0x0364: return TEXT("Favero");
	case 0x044A: return TEXT("Shimano");
	default:
		break;
	}
	return CompanyId <= 0 ? FString()
		: Language == 1 ? FString::Printf(TEXT("unknown (0x%04X)"), CompanyId)
		: FString::Printf(TEXT("unbekannt (0x%04X)"), CompanyId);
}

FString WLBle::DeviceKind(const FDevice& Device, int32 Language)
{
	const FString Type = ServicesLabel(Device.Services, Language);
	// 83.5: ANT+ devices carry no Bluetooth company id; their id names the radio
	const FString Manufacturer = Device.Id.StartsWith(TEXT("ant:")) ? FString(TEXT("ANT+")) : ManufacturerName(Device.CompanyId, Language);
	return FString::Printf(TEXT("%s · %s"),
		Manufacturer.IsEmpty() ? WLSettings::T(TEXT("Hersteller unbekannt"), Language) : *Manufacturer,
		Type.IsEmpty() ? WLSettings::T(TEXT("Gerät"), Language) : *Type);
}

FString WLBle::DeviceLabel(const TArray<FDevice>& Devices, const FString& Id, const FString& KnownName)
{
	for (const FDevice& Device : Devices)
	{
		if (Device.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			const FString Name = Device.Name.IsEmpty() ? Id.Left(8) : Device.Name;
			return Device.Rssi == INDEX_NONE ? Name : FString::Printf(TEXT("%s (%d dBm)"), *Name, Device.Rssi);
		}
	}
	return KnownName.IsEmpty() ? FString(Id.Left(8)) : KnownName;
}

const WLBle::FDevice* WLBle::ChannelDeviceInfo(EChannel Channel, const TArray<FDevice>& Devices)
{
	const uint8 Mask = Channel == EChannel::Power ? (ServiceFtms | ServiceCyclingPower)
		: Channel == EChannel::Cadence ? ServiceSpeedCadence : ServiceHeartRate;
	// the automatic connection marks its device; a trainer that reports cadence stands in for a missing
	// cadence sensor, but it is not a strap (see ChannelDevice)
	return Devices.FindByPredicate([Mask](const FDevice& Device)
	{
		return Device.bConnected && (Device.Services & Mask) != 0;
	});
}

FString WLBle::ChannelDevice(EChannel Channel, const TArray<FDevice>& Devices, bool bPowerConnected, const FString& PowerName)
{
	if (Channel == EChannel::Power)
	{
		return bPowerConnected ? PowerName : FString();
	}
	const FDevice* Found = ChannelDeviceInfo(Channel, Devices);
	if (Found)
	{
		return Found->Name.IsEmpty() ? Found->Id : Found->Name;
	}
	return Channel == EChannel::Cadence && bPowerConnected ? PowerName : FString();
}
