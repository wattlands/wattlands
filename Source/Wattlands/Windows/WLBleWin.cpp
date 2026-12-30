#include "WLBle.h"
#include "WLBleParse.h"

#if PLATFORM_WINDOWS

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"

// 12.8: raw WinRT (MIDL ABI + WRL), not C++/WinRT - the module builds with exceptions off
// (bEnableExceptions = false) and C++/WinRT needs them.
THIRD_PARTY_INCLUDES_START
#include "Microsoft/AllowMicrosoftPlatformTypes.h"
#include "Microsoft/AllowMicrosoftPlatformAtomics.h"
#include <sdkddkver.h>
#include <roapi.h>
#include <inspectable.h>
#include <robuffer.h>
#include <winstring.h>
#include <wrl.h>
#include <windows.foundation.h>
#include <windows.foundation.collections.h>
#include <windows.storage.streams.h>
#include <windows.devices.bluetooth.h>
#include <windows.devices.bluetooth.advertisement.h>
#include <windows.devices.bluetooth.genericattributeprofile.h>
#include "Microsoft/HideMicrosoftPlatformAtomics.h"
#include "Microsoft/HideMicrosoftPlatformTypes.h"
THIRD_PARTY_INCLUDES_END

#include <atomic>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;

namespace
{
	namespace Foundation = ABI::Windows::Foundation;
	namespace Collections = ABI::Windows::Foundation::Collections;
	namespace Streams = ABI::Windows::Storage::Streams;
	namespace Bluetooth = ABI::Windows::Devices::Bluetooth;
	namespace Adv = ABI::Windows::Devices::Bluetooth::Advertisement;
	namespace Gatt = ABI::Windows::Devices::Bluetooth::GenericAttributeProfile;
}

// One background thread owns every WinRT call; the game thread reads the atomics and the locked
// device list, exactly as Mac/WLBleMac.mm does with its CoreBluetooth queue.
static std::atomic<int32> GState(static_cast<int32>(WLBle::EState::Unknown));
static std::atomic<bool> GConnected(false);
static FCriticalSection GDevicesLock;
static TArray<WLBle::FDevice> GDeviceList;
static FCriticalSection GNameLock;
static FString GConnectedName;

static std::atomic<bool> GWatchFtms(false);
static std::atomic<bool> GWatchPower(false);
static std::atomic<float> GWatts(0.f);
static std::atomic<float> GCadence(0.f);       // power source
static std::atomic<float> GSensorCadence(0.f); // cadence sensor (0x1816)
static std::atomic<float> GHeartRate(0.f);
static std::atomic<double> GLastWatts(-1.0e9);
static std::atomic<double> GLastCadence(-1.0e9);
static std::atomic<double> GLastSensorCadence(-1.0e9);
static std::atomic<double> GLastPulse(-1.0e9);
static std::atomic<bool> GControl(false); // control point (0x2AD9) found on the power source
// Spindown/calibration (2.6): 0 = not started, 1 = running, 2 = done, 3 = error, 4 = stop pedaling
static std::atomic<int32> GSpinDown(0);
// 2.8/131.1: buttons of the Click remote; edges go into WLBle::PushButton, the game thread picks them up
static std::atomic<bool> GWatchButtons(false);

namespace
{
	// Windows has no device UUID like CoreBluetooth; the 48-bit Bluetooth address is the key. Twelve
	// upper-case hex digits, so the device list, the profile and the picker all use the same string.
	FString AddressToId(uint64 Address)
	{
		return FString::Printf(TEXT("%012llX"), static_cast<unsigned long long>(Address));
	}

	uint64 IdToAddress(const FString& Id)
	{
		return FCString::Strtoui64(*Id, nullptr, 16);
	}

	FString UuidFull(const GUID& Uuid)
	{
		return FString::Printf(TEXT("%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x"),
			static_cast<uint32>(Uuid.Data1), static_cast<uint32>(Uuid.Data2), static_cast<uint32>(Uuid.Data3),
			Uuid.Data4[0], Uuid.Data4[1], Uuid.Data4[2], Uuid.Data4[3],
			Uuid.Data4[4], Uuid.Data4[5], Uuid.Data4[6], Uuid.Data4[7]);
	}

	// Short form of a standard UUID: 00002AD2-0000-1000-8000-00805F9B34FB -> 2AD2
	FString UuidShort(const GUID& Uuid)
	{
		const bool bStandard = Uuid.Data1 <= 0xFFFF && Uuid.Data2 == 0x0000 && Uuid.Data3 == 0x1000
			&& Uuid.Data4[0] == 0x80 && Uuid.Data4[1] == 0x00 && Uuid.Data4[2] == 0x00 && Uuid.Data4[3] == 0x80
			&& Uuid.Data4[4] == 0x5F && Uuid.Data4[5] == 0x9B && Uuid.Data4[6] == 0x34 && Uuid.Data4[7] == 0xFB;
		return bStandard ? FString::Printf(TEXT("%04X"), static_cast<uint32>(Uuid.Data1)) : UuidFull(Uuid);
	}

	// The Click advertises a service of its own; the short form of that UUID would only be "0000"
	bool IsClickUuid(const GUID& Uuid)
	{
		return UuidFull(Uuid) == TEXT("00000001-19ca-4651-86e5-fa29dcdd09d1");
	}

	// 131.1: Click v2 pods advertise the vendor service 0xFC82 (the 19ca service only lives inside it)
	bool IsClickV2Uuid(const GUID& Uuid)
	{
		return UuidShort(Uuid) == TEXT("FC82");
	}

	// 131.1: Click manufacturer data byte after the company id 0x094A (0x09 is a Click v1)
	constexpr uint8 ClickSideV1 = 0x09;
	constexpr uint8 ClickSideRight = 0x0A;
	constexpr uint8 ClickSideLeft = 0x0B;

	const TCHAR* ClickSideLabel(uint8 Side)
	{
		return Side == ClickSideLeft ? TEXT(" left") : Side == ClickSideRight ? TEXT(" right") : TEXT("");
	}

	// 131.1: full UUID keys of the Click characteristics (the buttons links key them by full UUID)
	const TCHAR* const ClickNotifyKey = TEXT("00000002-19ca-4651-86e5-fa29dcdd09d1");
	const TCHAR* const ClickControlKey = TEXT("00000003-19ca-4651-86e5-fa29dcdd09d1");
	const TCHAR* const ClickSyncTxKey = TEXT("00000004-19ca-4651-86e5-fa29dcdd09d1");
	const TCHAR* const ClickOadKey = TEXT("00000100-19ca-4651-86e5-fa29dcdd09d1");

	bool IsOff(const FString& Wanted)
	{
		return Wanted.Equals(WLBle::OffDevice, ESearchCase::IgnoreCase);
	}

	// Choice from the device picker (device id) against a discovered device; empty = automatic
	bool IsWanted(const FString& Wanted, uint64 Address)
	{
		return !Wanted.IsEmpty() && !IsOff(Wanted) && Wanted.Equals(AddressToId(Address), ESearchCase::IgnoreCase);
	}

	FString HStringToString(HSTRING Value)
	{
		if (Value == nullptr)
		{
			return FString();
		}
		uint32 Length = 0;
		const TCHAR* Raw = WindowsGetStringRawBuffer(Value, &Length);
		return FString(static_cast<int32>(Length), Raw);
	}

	FString TakeHString(HSTRING Value)
	{
		if (Value == nullptr)
		{
			return FString();
		}
		const FString Result = HStringToString(Value);
		WindowsDeleteString(Value);
		return Result;
	}

	// 48.2: keep the device list's connection mark in step
	void MarkDeviceConnected(const FString& Id, bool bConnected)
	{
		FScopeLock Lock(&GDevicesLock);
		WLBle::SetDeviceConnected(GDeviceList, Id, bConnected);
	}
}

// ---------------------------------------------------------------------------------------------
// WinRT plumbing
// ---------------------------------------------------------------------------------------------

namespace
{
	// 116.5: true for a failed call, with its code in the log: this file only ever runs on other people's machines
	bool LogFailed(HRESULT Code, const TCHAR* What)
	{
		if (SUCCEEDED(Code))
		{
			return false;
		}
		UE_LOG(LogTemp, Warning, TEXT("WL BLE %s failed 0x%08X"), What, static_cast<uint32>(Code));
		return true;
	}

	// 12.8: set from the game thread when WLBle::Stop() hands the trainer back (for example to the UDP
	// bridge). A connection setup that is blocking the worker leaves its wait within 10 ms instead of
	// keeping the device occupied for the rest of its timeouts.
	std::atomic<bool> GAbortWaits{false};

	// ponytail: the worker thread waits for WinRT operations by polling instead of put_Completed plus
	// an event. It blocks for at most the timeout and costs a few lines instead of a second callback
	// layer; switch to put_Completed if a wait ever has to overlap another.
	bool WaitReady(const ComPtr<Foundation::IAsyncInfo>& Info, double TimeoutSeconds)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		for (;;)
		{
			if (GAbortWaits)
			{
				UE_LOG(LogTemp, Display, TEXT("WL BLE setup abandoned, the worker was stopped"));
				return false;
			}
			Foundation::AsyncStatus Status = Foundation::AsyncStatus::Started;
			if (FAILED(Info->get_Status(&Status)))
			{
				return false;
			}
			if (Status != Foundation::AsyncStatus::Started)
			{
				return true;
			}
			if (FPlatformTime::Seconds() > Deadline)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL BLE operation timed out after %.0f s"), TimeoutSeconds);
				return false;
			}
			FPlatformProcess::Sleep(0.01f);
		}
	}

	template <typename TOperation>
	bool WaitCompleted(const ComPtr<TOperation>& Operation, double TimeoutSeconds)
	{
		ComPtr<Foundation::IAsyncInfo> Info;
		if (!Operation || FAILED(Operation.As(&Info)) || !WaitReady(Info, TimeoutSeconds))
		{
			return false;
		}
		Foundation::AsyncStatus Status = Foundation::AsyncStatus::Started;
		if (SUCCEEDED(Info->get_Status(&Status)) && Status == Foundation::AsyncStatus::Completed)
		{
			return true;
		}
		HRESULT Code = S_OK;
		if (SUCCEEDED(Info->get_ErrorCode(&Code)))
		{
			LogFailed(Code, TEXT("operation"));
		}
		return false;
	}

	// Result of an operation that yields an interface; the runtime class in the template argument is
	// the ABI form, so ComPtr<TInterface> is what GetResults fills.
	template <typename TInterface, typename TOperation>
	bool AwaitInterface(const ComPtr<TOperation>& Operation, ComPtr<TInterface>& Out, double TimeoutSeconds = 30.0)
	{
		return WaitCompleted(Operation, TimeoutSeconds) && SUCCEEDED(Operation->GetResults(Out.GetAddressOf())) && Out;
	}

	// Result of an operation that yields an enum (GattCommunicationStatus and friends)
	template <typename TEnum, typename TOperation>
	bool AwaitEnum(const ComPtr<TOperation>& Operation, TEnum& Out, double TimeoutSeconds = 30.0)
	{
		return WaitCompleted(Operation, TimeoutSeconds) && SUCCEEDED(Operation->GetResults(&Out));
	}

	ComPtr<Streams::IBufferFactory> BufferFactory()
	{
		static ComPtr<Streams::IBufferFactory> Factory;
		if (!Factory)
		{
			RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Storage_Streams_Buffer).Get(),
				IID_PPV_ARGS(Factory.GetAddressOf()));
		}
		return Factory;
	}

	bool BytesToBuffer(const TArray<uint8>& Data, ComPtr<Streams::IBuffer>& Out)
	{
		const ComPtr<Streams::IBufferFactory> Factory = BufferFactory();
		if (!Factory || Data.Num() == 0 || FAILED(Factory->Create(Data.Num(), Out.GetAddressOf())) || !Out)
		{
			return false;
		}
		ComPtr<Windows::Storage::Streams::IBufferByteAccess> Access;
		uint8* Raw = nullptr;
		if (FAILED(Out.As(&Access)) || FAILED(Access->Buffer(&Raw)) || Raw == nullptr)
		{
			return false;
		}
		FMemory::Memcpy(Raw, Data.GetData(), Data.Num());
		return SUCCEEDED(Out->put_Length(Data.Num()));
	}

	bool BufferToBytes(const ComPtr<Streams::IBuffer>& Buffer, TArray<uint8>& Out)
	{
		uint32 Length = 0;
		if (!Buffer || FAILED(Buffer->get_Length(&Length)))
		{
			return false;
		}
		if (Length == 0)
		{
			Out.Reset();
			return true;
		}
		ComPtr<Windows::Storage::Streams::IBufferByteAccess> Access;
		uint8* Raw = nullptr;
		if (FAILED(Buffer.As(&Access)) || FAILED(Access->Buffer(&Raw)) || Raw == nullptr)
		{
			return false;
		}
		Out.Reset();
		Out.Append(Raw, Length);
		return true;
	}
}

// ---------------------------------------------------------------------------------------------
// Worker
// ---------------------------------------------------------------------------------------------

// 131.1: Buttons and Buttons2 are the two Click connections (v1: Buttons; v2 pair: left Buttons, right Buttons2)
enum class ELink : uint8 { Power, Sensor, Buttons, Buttons2 };
static constexpr int32 NumLinks = 4;

namespace
{
	bool IsButtonLink(ELink Link)
	{
		return Link == ELink::Buttons || Link == ELink::Buttons2;
	}

	// 131.1: edge state slot of a Click link (0 or 1)
	int32 ClickSlot(ELink Link)
	{
		return Link == ELink::Buttons ? 0 : 1;
	}

	struct FLink
	{
		uint64 Address = 0; // 0 = no device for this role
		FString Name;
		bool bConnected = false;
		ComPtr<Bluetooth::IBluetoothLEDevice> Device;
		TMap<FString, ComPtr<Gatt::IGattCharacteristic>> Characteristics; // short UUID (buttons: full)
		WLBleParse::FLinkCranks Cranks; // 98.4: crank counter state of that link's cadence packets
		// 131.1: Click remote state (v1 single pod or one pod of the v2 pair)
		bool bClickV2 = false;
		uint8 ClickSide = 0;
		bool bClickUnlocked = false;  // handshake written
		bool bClickNotify = false;    // async channel subscribed
		bool bClickAcked = false;     // FF 04 00 sent
		bool bClickResetSent = false; // reset sent for a stop notice or an idle pod
		int32 ClickAttempts = 0;      // give up after a few failed attempts instead of scanning every second
		int32 ClickRetries = 0;       // failed handshake writes
		double ClickActivity = 0.0;   // FPlatformTime of the last frame from this pod
	};

	struct FTimer
	{
		double Due = 0.0;
		TFunction<void()> Fn;
	};
}

class FWLBleWorker : public FRunnable
{
public:
	virtual uint32 Run() override;
	virtual void Exit() override {}

	// Called from any thread
	void PostEvent(TFunction<void()> Event);
	void Stop();

	FRunnableThread* Thread = nullptr; // set by WLBle::Start()

	// Called on the worker thread only
	void Scan(bool bScanning);
	void Assign(WLBle::EChannel Channel, const FString& Id);
	void SetPairing(bool bWanted);
	void ResetFtms();
	void WatchPower(bool bWatch);
	void WatchButtons(bool bWatch);
	void WriteControlPoint(const TArray<uint8>& Data);

private:
	// Event loop
	void InitWatcher();
	void DrainEvents();
	void RunTimers();
	void After(double Seconds, TFunction<void()> Fn);

	// WinRT event handlers (thread pool; only read the payload and post)
	HRESULT OnAdvertisementFound(Adv::IBluetoothLEAdvertisementWatcher* Sender, Adv::IBluetoothLEAdvertisementReceivedEventArgs* Args);
	HRESULT OnWatcherStopped(Adv::IBluetoothLEAdvertisementWatcher* Sender, Adv::IBluetoothLEAdvertisementWatcherStoppedEventArgs* Args);
	HRESULT OnConnectionChanged(Bluetooth::IBluetoothLEDevice* Sender, IInspectable* Args);
	HRESULT OnValueChanged(Gatt::IGattCharacteristic* Sender, Gatt::IGattValueChangedEventArgs* Args);

	// Worker-thread work
	void SetState(WLBle::EState State);
	void StartScan();
	void StopScan();
	void UpdateScan();
	// 12.8: the Mac gets "radio is back" from centralManagerDidUpdateState; WinRT has no such event, so
	// a failed start is retried until the radio answers again
	void RetryRadioSoon();
	void RetryRadio();
	void ReconnectChosen();
	void OnAdvertisement(ComPtr<Adv::IBluetoothLEAdvertisementReceivedEventArgs> Args);
	void OnNotification(uint64 Sender, const TArray<uint8>& Bytes);
	void OnStatus(uint64 DeviceAddress, bool bLinked);

	// Links
	ComPtr<Bluetooth::IBluetoothLEDevice> OpenDevice(uint64 Address);
	bool GetServices(const ComPtr<Bluetooth::IBluetoothLEDevice>& Device, ComPtr<Gatt::IGattDeviceServicesResult>& Out);
	void SetupLink(ELink Link);
	void DiscoverCharacteristics(ELink Link, const ComPtr<Gatt::IGattDeviceService>& Service);
	void ReadBattery(ELink Link, const ComPtr<Gatt::IGattCharacteristic>& Characteristic); // 101.1
	void Subscribe(ELink Link, const FString& Key, const ComPtr<Gatt::IGattCharacteristic>& Characteristic);
	void OnSubscribed(ELink Link, const FString& Key, const ComPtr<Gatt::IGattCharacteristic>& Characteristic);
	bool Write(const ComPtr<Gatt::IGattCharacteristic>& Characteristic, const TArray<uint8>& Data);
	bool WriteCharacteristic(ELink Link, const FString& Key, const TArray<uint8>& Data);
	// 131.1: Click remote (v1 single pod, v2 pair of pods)
	void ClickHandshake(ELink Link);
	void ClickWrite(ELink Link, const TArray<uint8>& Data);
	void ClickAck(ELink Link);
	void ClickStopped(ELink Link);
	void ClickKeepalive(ELink Link);
	void DropClick(ELink Link, bool bFailed);
	int32 FreeClickSlot(uint8 Side) const;
	void OnLinkFailed(ELink Link);
	void OnLinkLost(ELink Link);
	void DetachLink(ELink Link);

	void ConnectPower(uint64 Address);
	void DetachPower(bool bLogDisconnect);
	void ConnectSensor(uint64 Address, uint32 Services, bool bReplace);
	void DetachSensor();
	void SetWanted(WLBle::EChannel Channel, const FString& Value);
	void ApplyWanted(WLBle::EChannel Channel);
	void DropPowerCandidate();
	FString NameFor(uint64 Address) const;
	bool FindCharacteristic(uint64 Sender, ELink& OutLink, FString& OutKey) const;
	void OnPowerConnected();

	std::atomic<bool> bStop{false};

	FCriticalSection EventLock;
	TArray<TFunction<void()>> Events;
	TArray<FTimer> Timers;

	ComPtr<Adv::IBluetoothLEAdvertisementWatcher> Watcher;
	bool bWatcherStarted = false;
	bool bRadioRetryScheduled = false;

	FLink Links[NumLinks];
	double PowerConnectedAt = 0.0;
	int32 ConnectAttempts = 0;
	uint64 PowerMeterAddress = 0;
	bool bFtmsSeen = false;
	bool bPowerGrace = false;
	bool bScanWanted = false;
	bool bScanEnabled = false; // cleared by Stop(): nothing may scan after the trainer was handed back
	bool bReconnect = false;
	bool bControlRequested = false;
	bool bControlAcked = false;
	uint32 SensorServices = 0;
	FString WantedPower;
	FString WantedPulse;
	FString WantedCadence;
	bool bPairing = false;
	bool bClickV2Seen = false; // a v2 pod advertised: both pods of the pair are wanted
	WLBleParse::FClickButtons ClickButtons; // 131.1: edge state shared by the two pods (mirrored presses)
	TMap<uint64, FString> SeenNames;
};

// ---------------------------------------------------------------------------------------------
// Event loop
// ---------------------------------------------------------------------------------------------

void FWLBleWorker::PostEvent(TFunction<void()> Event)
{
	FScopeLock Lock(&EventLock);
	Events.Add(MoveTemp(Event));
}

void FWLBleWorker::After(double Seconds, TFunction<void()> Fn)
{
	FTimer Timer;
	Timer.Due = FPlatformTime::Seconds() + Seconds;
	Timer.Fn = MoveTemp(Fn);
	Timers.Add(MoveTemp(Timer));
}

void FWLBleWorker::RunTimers()
{
	const double Now = FPlatformTime::Seconds();
	// backwards with RemoveAtSwap: an event handler may add a timer, and the array then reallocates
	for (int32 Index = Timers.Num() - 1; Index >= 0; --Index)
	{
		if (Timers[Index].Due > Now)
		{
			continue;
		}
		TFunction<void()> Fn = MoveTemp(Timers[Index].Fn);
		Timers.RemoveAtSwap(Index);
		Fn();
	}
}

void FWLBleWorker::DrainEvents()
{
	GAbortWaits = false; // the stop request that set it is in this batch
	TArray<TFunction<void()>> Batch;
	{
		FScopeLock Lock(&EventLock);
		Batch = MoveTemp(Events);
		Events.Reset();
	}
	for (TFunction<void()>& Event : Batch)
	{
		Event();
	}
}

uint32 FWLBleWorker::Run()
{
	if (LogFailed(RoInitialize(RO_INIT_MULTITHREADED), TEXT("RoInitialize")))
	{
		SetState(WLBle::EState::Unsupported);
		return 0;
	}
	InitWatcher();
	while (!bStop)
	{
		DrainEvents();
		RunTimers();
		// ponytail: 5 ms polling instead of an event for the queue; a BLE notification arriving a few
		// milliseconds late is invisible at 1-4 Hz, and the loop costs nothing while it idles.
		FPlatformProcess::Sleep(0.005f);
	}
	RoUninitialize();
	return 0;
}

void FWLBleWorker::InitWatcher()
{
	// 116.5: the default constructor: no advertisement filter, every device is listed (the picker needs that).
	// The factory's Create() wants a filter object; with nullptr the first Windows run (29.12.2026) got no watcher
	ComPtr<IInspectable> Instance;
	HRESULT Result = RoActivateInstance(
		HStringReference(RuntimeClass_Windows_Devices_Bluetooth_Advertisement_BluetoothLEAdvertisementWatcher).Get(),
		Instance.GetAddressOf());
	if (SUCCEEDED(Result))
	{
		Result = Instance.As(&Watcher);
	}
	if (LogFailed(Result, TEXT("advertisement watcher")) || !Watcher)
	{
		SetState(WLBle::EState::Unsupported);
		return;
	}
	LogFailed(Watcher->put_ScanningMode(Adv::BluetoothLEScanningMode_Active), TEXT("active scanning"));
	EventRegistrationToken Token{};
	Result = Watcher->add_Received(
		Callback<Foundation::ITypedEventHandler<Adv::BluetoothLEAdvertisementWatcher*, Adv::BluetoothLEAdvertisementReceivedEventArgs*>>(
			this, &FWLBleWorker::OnAdvertisementFound).Get(), &Token);
	if (LogFailed(Result, TEXT("advertisement handler")))
	{
		// without it no device would ever show up: not "ready"
		Watcher.Reset();
		SetState(WLBle::EState::Unsupported);
		return;
	}
	Result = Watcher->add_Stopped(
		Callback<Foundation::ITypedEventHandler<Adv::BluetoothLEAdvertisementWatcher*, Adv::BluetoothLEAdvertisementWatcherStoppedEventArgs*>>(
			this, &FWLBleWorker::OnWatcherStopped).Get(), &Token);
	LogFailed(Result, TEXT("scan stopped handler"));
	SetState(WLBle::EState::Ready);
	if (bScanWanted)
	{
		StartScan();
	}
}

void FWLBleWorker::SetState(WLBle::EState State)
{
	GState = static_cast<int32>(State);
	UE_LOG(LogTemp, Display, TEXT("WL BLE state %s"), WLBle::StateName(State));
}

// Scan off, disconnect; the worker stays around for another start. The Mac build waits 0.25 s before it
// drops the power link so that a pending ERG write from EndPlay is not aborted; here every write has
// already returned (the worker waits for it), so the teardown can run right away.
void FWLBleWorker::Stop()
{
	bScanWanted = false;
	bScanEnabled = false;
	bReconnect = false;
	ConnectAttempts = 0;
	StopScan();
	for (const ELink ButtonLink : { ELink::Buttons, ELink::Buttons2 })
	{
		FLink& Target = Links[static_cast<int32>(ButtonLink)];
		Target.bClickUnlocked = false;
		Target.bClickNotify = false;
		Target.bClickAcked = false;
		Target.bClickResetSent = false;
		Target.ClickAttempts = 0;
		Target.ClickRetries = 0;
		ClickButtons.Reset(ClickSlot(ButtonLink));
		DetachLink(ButtonLink);
	}
	bClickV2Seen = false;
	DetachLink(ELink::Sensor);
	DetachLink(ELink::Power);
	{
		FScopeLock Lock(&GDevicesLock);
		WLBle::SetDeviceConnected(GDeviceList, FString(), false);
	}
	bPairing = false;
	DropPowerCandidate();
	bPowerGrace = false;
	bFtmsSeen = false;
	GConnected = false;
	GControl = false;
	GSpinDown = 0;
	{
		FScopeLock Lock(&GNameLock);
		GConnectedName.Reset();
	}
	bControlRequested = false;
	bControlAcked = false;
	GWatts = 0.f;
	GCadence = 0.f;
	GSensorCadence = 0.f;
	GHeartRate = 0.f;
	GLastWatts = -1.0e9;
	GLastCadence = -1.0e9;
	GLastSensorCadence = -1.0e9;
	GLastPulse = -1.0e9;
}

// ---------------------------------------------------------------------------------------------
// Scan
// ---------------------------------------------------------------------------------------------

void FWLBleWorker::StartScan()
{
	if (!Watcher || bWatcherStarted)
	{
		return;
	}
	if (const HRESULT Result = Watcher->Start(); FAILED(Result))
	{
		// Bluetooth off, no adapter, policy: ask again in two seconds. UpdateScan only reaches here while
		// something is still wanted, so a radio switched on mid-ride is picked up without a restart.
		// Start() gives no BluetoothError, so the honest state is "off"; the retry flips it to ready.
		// The links go with it: without the disconnect event a stale "connected" would survive the outage
		if (GState == static_cast<int32>(WLBle::EState::Ready))
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE scan did not start, 0x%08X"), static_cast<uint32>(Result));
			// state first: a nested StartScan from the teardown then sees "off" and cannot recurse
			SetState(WLBle::EState::Off);
			DetachPower(false);
			DetachSensor();
			for (const ELink Link : { ELink::Buttons, ELink::Buttons2 })
			{
				FLink& Target = Links[static_cast<int32>(Link)];
				Target.bClickUnlocked = false;
				Target.bClickNotify = false;
				Target.bClickAcked = false;
				Target.bClickResetSent = false;
				ClickButtons.Reset(ClickSlot(Link));
				DetachLink(Link);
			}
		}
		RetryRadioSoon();
		return;
	}
	bWatcherStarted = true;
	if (GState != static_cast<int32>(WLBle::EState::Ready))
	{
		// the radio answered: ready again, and the roles chosen before reconnect by themselves
		SetState(WLBle::EState::Ready);
		ReconnectChosen();
	}
}

void FWLBleWorker::RetryRadioSoon()
{
	if (bRadioRetryScheduled || !bScanEnabled)
	{
		return;
	}
	bRadioRetryScheduled = true;
	After(2.0, [this]() { RetryRadio(); });
}

void FWLBleWorker::RetryRadio()
{
	bRadioRetryScheduled = false;
	if (!bScanEnabled || !Watcher || bWatcherStarted)
	{
		return;
	}
	// only what UpdateScan asked for: a scan the device choice paused must stay paused
	if (!bScanWanted && !bPairing)
	{
		return;
	}
	StartScan(); // schedules the next attempt when the radio is still off
}

void FWLBleWorker::ReconnectChosen()
{
	if (!GWatchFtms)
	{
		return;
	}
	const ELink Order[] = { ELink::Power, ELink::Sensor, ELink::Buttons, ELink::Buttons2 };
	for (ELink Link : Order)
	{
		FLink& Target = Links[static_cast<int32>(Link)];
		if (Target.Address != 0 && !Target.bConnected)
		{
			SetupLink(Link);
		}
	}
}

void FWLBleWorker::StopScan()
{
	if (Watcher && bWatcherStarted)
	{
		Watcher->Stop();
		bWatcherStarted = false;
	}
}

void FWLBleWorker::Scan(bool bScanning)
{
	bScanWanted = bScanning;
	bScanEnabled = bScanning;
	if (bScanning)
	{
		StartScan();
	}
	else
	{
		StopScan();
	}
}

// Scanning runs as long as a role is missing and not switched off; the device picker stops it
// once both connections are up. Without a heart rate strap it stays on so that a strap switched on
// later is still found ("Puls: Aus" ends this).
void FWLBleWorker::UpdateScan()
{
	if (!GWatchFtms)
	{
		bScanEnabled = false; // Bluetooth was handed over (UDP bridge): no retry and no scan from here on
		return;
	}
	bScanEnabled = true;
	const bool bNeedPower = !Links[static_cast<int32>(ELink::Power)].bConnected && !IsOff(WantedPower)
		&& (GWatchPower || !WantedPower.IsEmpty());
	const bool bNeedSensor = !Links[static_cast<int32>(ELink::Sensor)].bConnected
		&& !(IsOff(WantedPulse) && IsOff(WantedCadence));
	// 131.1: a v2 pair needs both pods, a v1 Click only one
	const int32 ClickWanted = bClickV2Seen ? 2 : 1;
	bool bNeedButtons = false;
	for (int32 Slot = 0; GWatchButtons && Slot < ClickWanted; ++Slot)
	{
		const ELink Link = Slot == 0 ? ELink::Buttons : ELink::Buttons2;
		const FLink& Target = Links[static_cast<int32>(Link)];
		bNeedButtons = bNeedButtons || (!Target.bConnected && Target.Address == 0 && Target.ClickAttempts < 5);
	}
	const bool bNeeded = bPairing || bNeedPower || bNeedSensor || bNeedButtons;
	bScanWanted = bNeeded;
	if (!Watcher)
	{
		return; // the watcher reports when it is ready
	}
	if (bNeeded)
	{
		StartScan();
	}
	else
	{
		StopScan();
	}
}

// ---------------------------------------------------------------------------------------------
// WinRT callbacks
// ---------------------------------------------------------------------------------------------

HRESULT FWLBleWorker::OnAdvertisementFound(Adv::IBluetoothLEAdvertisementWatcher*, Adv::IBluetoothLEAdvertisementReceivedEventArgs* Args)
{
	if (Args)
	{
		ComPtr<Adv::IBluetoothLEAdvertisementReceivedEventArgs> Copy(Args);
		PostEvent([this, Copy]() mutable { OnAdvertisement(Copy); });
	}
	return S_OK;
}

HRESULT FWLBleWorker::OnWatcherStopped(Adv::IBluetoothLEAdvertisementWatcher*, Adv::IBluetoothLEAdvertisementWatcherStoppedEventArgs* Args)
{
	Bluetooth::BluetoothError WatcherError = Bluetooth::BluetoothError_Success;
	if (Args)
	{
		Args->get_Error(&WatcherError);
	}
	const int32 Code = static_cast<int32>(WatcherError);
	if (Code == Bluetooth::BluetoothError_Success)
	{
		// our own Watcher->Stop(); the flag was cleared there already, and this event can arrive after a
		// later Start() - clearing it here would make the scan pause a no-op for the rest of the session
		return S_OK;
	}
	PostEvent([this, Code]()
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE scan stopped by Windows, BluetoothError %d"), Code);
		bWatcherStarted = false;
		// The radio went away (off, no adapter, policy): report that instead of "ready" with no devices
		WLBle::EState State = WLBle::EState::Unknown;
		switch (Code)
		{
		case Bluetooth::BluetoothError_RadioNotAvailable:
		case Bluetooth::BluetoothError_DisabledByUser:
			State = WLBle::EState::Off;
			break;
		case Bluetooth::BluetoothError_NotSupported:
		case Bluetooth::BluetoothError_TransportNotSupported:
			State = WLBle::EState::Unsupported;
			break;
		case Bluetooth::BluetoothError_DisabledByPolicy:
		case Bluetooth::BluetoothError_ConsentRequired:
			State = WLBle::EState::Unauthorized;
			break;
		default:
			break;
		}
		if (State != WLBle::EState::Unknown)
		{
			GConnected = false;
			SetState(State);
		}
		// 12.8: same as the Mac's "ready" branch - wait for the radio to come back and then reconnect
		RetryRadioSoon();
	});
	return S_OK;
}

HRESULT FWLBleWorker::OnConnectionChanged(Bluetooth::IBluetoothLEDevice* Sender, IInspectable*)
{
	if (!Sender)
	{
		return S_OK;
	}
	Bluetooth::BluetoothConnectionStatus Status = Bluetooth::BluetoothConnectionStatus_Disconnected;
	if (FAILED(Sender->get_ConnectionStatus(&Status)))
	{
		return S_OK;
	}
	// The device object is this link's identity; the worker thread matches the pointer, so the thread
	// pool only ever reads what belongs to it and never the link table.
	const uint64 Identity = reinterpret_cast<UPTRINT>(Sender);
	const bool bLinked = Status == Bluetooth::BluetoothConnectionStatus_Connected;
	PostEvent([this, Identity, bLinked]() { OnStatus(Identity, bLinked); });
	return S_OK;
}

HRESULT FWLBleWorker::OnValueChanged(Gatt::IGattCharacteristic* Sender, Gatt::IGattValueChangedEventArgs* Args)
{
	if (!Sender || !Args)
	{
		return S_OK;
	}
	ComPtr<Streams::IBuffer> Buffer;
	if (FAILED(Args->get_CharacteristicValue(&Buffer)))
	{
		return S_OK;
	}
	TArray<uint8> Bytes;
	if (!BufferToBytes(Buffer, Bytes))
	{
		return S_OK;
	}
	const uint64 Identity = reinterpret_cast<UPTRINT>(Sender);
	PostEvent([this, Identity, Bytes = MoveTemp(Bytes)]() mutable { OnNotification(Identity, Bytes); });
	return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Advertisement handling
// ---------------------------------------------------------------------------------------------

FString FWLBleWorker::NameFor(uint64 Address) const
{
	if (const FString* Name = SeenNames.Find(Address))
	{
		return *Name;
	}
	return FString();
}

void FWLBleWorker::OnAdvertisement(ComPtr<Adv::IBluetoothLEAdvertisementReceivedEventArgs> Args)
{
	uint64 Address = 0;
	if (FAILED(Args->get_BluetoothAddress(&Address)) || Address == 0)
	{
		return;
	}
	INT16 Rssi = 0;
	Args->get_RawSignalStrengthInDBm(&Rssi);

	WLBle::FDevice Device;
	Device.Id = AddressToId(Address);
	Device.Rssi = Rssi;

	bool bFitnessMachine = false;
	bool bCyclingPower = false;
	bool bHeartStrap = false;
	bool bSpeedCadence = false;
	bool bClick = false;
	bool bClickV2 = false;
	uint8 ClickSide = 0;

	ComPtr<Adv::IBluetoothLEAdvertisement> Advertisement;
	if (SUCCEEDED(Args->get_Advertisement(&Advertisement)) && Advertisement)
	{
		HSTRING LocalName = nullptr;
		if (SUCCEEDED(Advertisement->get_LocalName(&LocalName)))
		{
			Device.Name = TakeHString(LocalName);
		}
		if (!Device.Name.IsEmpty())
		{
			SeenNames.Add(Address, Device.Name);
		}
		else
		{
			Device.Name = NameFor(Address);
		}

		ComPtr<Collections::IVector<GUID>> Uuids;
		uint32 UuidCount = 0;
		if (SUCCEEDED(Advertisement->get_ServiceUuids(&Uuids)) && Uuids && SUCCEEDED(Uuids->get_Size(&UuidCount)))
		{
			for (uint32 Index = 0; Index < UuidCount; ++Index)
			{
				GUID Uuid{};
				if (FAILED(Uuids->GetAt(Index, &Uuid)))
				{
					continue;
				}
				const FString Short = UuidShort(Uuid);
				if (Short == TEXT("1826")) { bFitnessMachine = true; Device.Services |= WLBle::ServiceFtms; }
				if (Short == TEXT("1818")) { bCyclingPower = true; Device.Services |= WLBle::ServiceCyclingPower; }
				if (Short == TEXT("180D")) { bHeartStrap = true; Device.Services |= WLBle::ServiceHeartRate; }
				if (Short == TEXT("1816")) { bSpeedCadence = true; Device.Services |= WLBle::ServiceSpeedCadence; }
				if (IsClickUuid(Uuid)) { bClick = true; }
				if (IsClickV2Uuid(Uuid)) { bClick = true; bClickV2 = true; }
			}
		}

		// 24.8: the manufacturer data starts with the 16-bit company identifier (little endian)
		ComPtr<Collections::IVector<Adv::BluetoothLEManufacturerData*>> Manufacturers;
		uint32 ManufacturerCount = 0;
		if (SUCCEEDED(Advertisement->get_ManufacturerData(&Manufacturers)) && Manufacturers
			&& SUCCEEDED(Manufacturers->get_Size(&ManufacturerCount)) && ManufacturerCount > 0)
		{
			ComPtr<Adv::IBluetoothLEManufacturerData> First;
			if (SUCCEEDED(Manufacturers->GetAt(0, &First)) && First)
			{
				// get_CompanyId is the readable half; the raw bytes carry the same number
				UINT16 CompanyId = 0;
				if (SUCCEEDED(First->get_CompanyId(&CompanyId)))
				{
					Device.CompanyId = static_cast<int32>(CompanyId);
				}
				// 131.1: the first payload byte names the Click side: 0x0A right, 0x0B left, 0x09 v1
				ComPtr<Streams::IBuffer> Data;
				TArray<uint8> DataBytes;
				if (SUCCEEDED(First->get_Data(Data.GetAddressOf())) && BufferToBytes(Data, DataBytes) && DataBytes.Num() > 0)
				{
					ClickSide = DataBytes[0];
				}
				if (Device.CompanyId == 0x094A && ClickSide == ClickSideV1)
				{
					bClick = true;
				}
				if (Device.CompanyId == 0x094A && (ClickSide == ClickSideLeft || ClickSide == ClickSideRight))
				{
					bClick = true;
					bClickV2 = true;
				}
			}
		}
	}
	else
	{
		Device.Name = NameFor(Address);
	}

	{
		FScopeLock Lock(&GDevicesLock);
		const int32 Before = GDeviceList.Num();
		if (WLBle::AddOrUpdateDevice(GDeviceList, Device) == Before)
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE found %s (%s) %d dBm"), *Device.Name, *Device.Id, Device.Rssi);
		}
	}

	// 2.2/2.3: choice from the device picker first; without a choice the trainer with the fitness machine
	// service (0x1826), after 5 s a pure cycling power device (0x1818).
	const bool bWantedPower = IsWanted(WantedPower, Address);
	const bool bWantedSensor = IsWanted(WantedPulse, Address) || IsWanted(WantedCadence, Address);
	const bool bIsSensor = Links[static_cast<int32>(ELink::Sensor)].Address == Address;
	const bool bIsPower = Links[static_cast<int32>(ELink::Power)].Address == Address;
	// a device that already runs as sensor does not count as trainer
	if (bFitnessMachine && !bFtmsSeen && !bIsSensor)
	{
		bFtmsSeen = true;
		DropPowerCandidate(); // the trainer is here, a power meter stays out of the picture
	}
	if (!GWatchFtms)
	{
		return;
	}
	// 2.8/131.1: recognize the Click by its service or its name (the advertisement sometimes omits the service)
	const bool bClickByName = Device.Name.Contains(TEXT("Zwift Click"), ESearchCase::IgnoreCase);
	const bool bOnClickLink = Links[static_cast<int32>(ELink::Buttons)].Address == Address
		|| Links[static_cast<int32>(ELink::Buttons2)].Address == Address;
	if (GWatchButtons && (bClick || bClickByName) && !bIsPower && !bIsSensor && !bOnClickLink)
	{
		if (bClickV2)
		{
			bClickV2Seen = true;
		}
		const int32 Slot = FreeClickSlot(ClickSide);
		if (Slot >= 0)
		{
			const ELink Link = Slot == 0 ? ELink::Buttons : ELink::Buttons2;
			FLink& Target = Links[static_cast<int32>(Link)];
			UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s found, connecting %s"), ClickSideLabel(ClickSide), *Device.Name);
			Target.Address = Address;
			Target.Name = Device.Name;
			Target.bClickV2 = bClickV2;
			Target.ClickSide = ClickSide;
			SetupLink(Link);
			UpdateScan();
		}
	}
	if (bWantedPower)
	{
		const int32 PowerIndex = static_cast<int32>(ELink::Power);
		if (!(Links[PowerIndex].bConnected && Links[PowerIndex].Address == Address))
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE power source of choice, connecting %s"), *Device.Name);
		}
		ConnectPower(Address);
	}
	else if (!Links[static_cast<int32>(ELink::Power)].bConnected && WantedPower.IsEmpty() && GWatchPower && !bWantedSensor)
	{
		// The power source first: a trainer sometimes also advertises a heart rate service and must not
		// end up as sensor in the second connection. The sensor afterwards, independently of that.
		if (bFitnessMachine && !bIsSensor)
		{
			if (++ConnectAttempts == 1)
			{
				UE_LOG(LogTemp, Display, TEXT("WL BLE trainer found, connecting %s"), *Device.Name);
			}
			ConnectPower(Address);
		}
		else if (bCyclingPower && !bFtmsSeen && !bIsSensor)
		{
			PowerMeterAddress = Address;
			if (!bPowerGrace)
			{
				bPowerGrace = true;
				// Advertisements arrive every few seconds; a trainer appearing later takes precedence
				After(5.0, [this]()
				{
					bPowerGrace = false;
					if (GWatchFtms && !Links[static_cast<int32>(ELink::Power)].bConnected && !bFtmsSeen
						&& PowerMeterAddress != 0)
					{
						UE_LOG(LogTemp, Display, TEXT("WL BLE power meter found, connecting %s"), *NameFor(PowerMeterAddress));
						ConnectPower(PowerMeterAddress);
						DropPowerCandidate(); // the connection now holds it itself
					}
				});
			}
		}
	}
	// 2.4: heart rate strap or cadence sensor into the second connection. A choice beats the
	// automatic connection; automatic connects only as long as no sensor channel is chosen.
	const bool bSensorAssigned = (!WantedPulse.IsEmpty() && !IsOff(WantedPulse)) || (!WantedCadence.IsEmpty() && !IsOff(WantedCadence));
	const bool bAutoSensor = !bSensorAssigned && !Links[static_cast<int32>(ELink::Sensor)].bConnected
		&& ((WantedPulse.IsEmpty() && bHeartStrap) || (WantedCadence.IsEmpty() && bSpeedCadence));
	if ((bWantedSensor || bAutoSensor) && !bIsPower && !bIsSensor && Address != PowerMeterAddress)
	{
		// A device that is already connected keeps advertising, and this branch is reached for every packet. Only
		// a connection this call really starts deserves a line, so the early returns of connectSensor are left
		// out here; without that test a chosen strap wrote ~2000 lines in one session.
		const bool bSensorKeepsSlot = Links[static_cast<int32>(ELink::Sensor)].Address != 0
			&& (IsWanted(WantedPulse, Links[static_cast<int32>(ELink::Sensor)].Address)
				|| IsWanted(WantedCadence, Links[static_cast<int32>(ELink::Sensor)].Address));
		if (!bSensorKeepsSlot)
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE %s found, connecting %s"),
				*(FString(bHeartStrap ? TEXT("heart rate strap") : TEXT("cadence sensor"))), *Device.Name);
		}
		ConnectSensor(Address, (bHeartStrap ? static_cast<uint32>(WLBle::ServiceHeartRate) : 0u)
			| (bSpeedCadence ? static_cast<uint32>(WLBle::ServiceSpeedCadence) : 0u), false);
	}
}

// ---------------------------------------------------------------------------------------------
// Links
// ---------------------------------------------------------------------------------------------

ComPtr<Bluetooth::IBluetoothLEDevice> FWLBleWorker::OpenDevice(uint64 Address)
{
	ComPtr<Bluetooth::IBluetoothLEDeviceStatics> Statics;
	if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Devices_Bluetooth_BluetoothLEDevice).Get(),
			IID_PPV_ARGS(Statics.GetAddressOf()))) || !Statics)
	{
		return nullptr;
	}
	ComPtr<Foundation::IAsyncOperation<Bluetooth::BluetoothLEDevice*>> Operation;
	if (LogFailed(Statics->FromBluetoothAddressAsync(Address, Operation.GetAddressOf()), TEXT("open device")) || !Operation)
	{
		return nullptr;
	}
	ComPtr<Bluetooth::IBluetoothLEDevice> Device;
	if (!AwaitInterface(Operation, Device, 10.0))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE Windows opened no device"));
		return nullptr;
	}
	// the disconnect report for this link
	EventRegistrationToken Token{};
	Device->add_ConnectionStatusChanged(
		Callback<Foundation::ITypedEventHandler<Bluetooth::BluetoothLEDevice*, IInspectable*>>(
			this, &FWLBleWorker::OnConnectionChanged).Get(), &Token);
	return Device;
}

bool FWLBleWorker::GetServices(const ComPtr<Bluetooth::IBluetoothLEDevice>& Device, ComPtr<Gatt::IGattDeviceServicesResult>& Out)
{
	ComPtr<Bluetooth::IBluetoothLEDevice3> Device3;
	if (!Device || FAILED(Device.As(&Device3)) || !Device3)
	{
		return false;
	}
	ComPtr<Foundation::IAsyncOperation<Gatt::GattDeviceServicesResult*>> Operation;
	if (LogFailed(Device3->GetGattServicesAsync(Operation.GetAddressOf()), TEXT("services")) || !Operation)
	{
		return false;
	}
	if (!AwaitInterface(Operation, Out, 15.0))
	{
		return false;
	}
	Gatt::GattCommunicationStatus Status = Gatt::GattCommunicationStatus_Unreachable;
	if (SUCCEEDED(Out->get_Status(&Status)) && Status == Gatt::GattCommunicationStatus_Success)
	{
		return true;
	}
	// 1 unreachable, 2 protocol error, 3 access denied
	UE_LOG(LogTemp, Warning, TEXT("WL BLE services, GattCommunicationStatus %d"), static_cast<int32>(Status));
	return false;
}

void FWLBleWorker::SetupLink(ELink Link)
{
	const int32 Index = static_cast<int32>(Link);
	FLink& Target = Links[Index];
	const uint64 Address = Target.Address;
	if (Address == 0)
	{
		return;
	}
	// ponytail: the connection setup blocks the worker thread for up to a few seconds; advertisements
	// queue up meanwhile and are dropped by the device list's dedup. Give it its own task thread only if
	// a scan ever has to keep running during a setup.
	ComPtr<Bluetooth::IBluetoothLEDevice> Device = OpenDevice(Address);
	if (!Device)
	{
		if (Links[Index].Address == Address)
		{
			OnLinkFailed(Link);
		}
		return;
	}
	if (Links[Index].Address != Address)
	{
		return; // a newer choice overtook the setup
	}
	Target.Device = Device;
	HSTRING DeviceName = nullptr;
	if (SUCCEEDED(Device->get_Name(&DeviceName)))
	{
		const FString Name = TakeHString(DeviceName);
		if (!Name.IsEmpty())
		{
			Target.Name = Name;
			SeenNames.Add(Address, Name);
		}
	}

	ComPtr<Gatt::IGattDeviceServicesResult> Result;
	if (!GetServices(Device, Result))
	{
		if (Links[Index].Address == Address)
		{
			OnLinkFailed(Link);
		}
		return;
	}

	// exact services for "off" and the device picker; the advertisement may be incomplete
	uint32 Services = 0;
	ComPtr<Collections::IVectorView<Gatt::GattDeviceService*>> ServiceList;
	uint32 ServiceCount = 0;
	if (SUCCEEDED(Result->get_Services(ServiceList.GetAddressOf())) && ServiceList
		&& SUCCEEDED(ServiceList->get_Size(&ServiceCount)))
	{
		for (uint32 ServiceIndex = 0; ServiceIndex < ServiceCount; ++ServiceIndex)
		{
			ComPtr<Gatt::IGattDeviceService> Service;
			GUID Uuid{};
			if (FAILED(ServiceList->GetAt(ServiceIndex, &Service)) || !Service || FAILED(Service->get_Uuid(&Uuid)))
			{
				continue;
			}
			const FString Short = UuidShort(Uuid);
			if (Short == TEXT("180D")) { Services |= WLBle::ServiceHeartRate; }
			if (Short == TEXT("1816")) { Services |= WLBle::ServiceSpeedCadence; }
		}
	}

	if (Link == ELink::Sensor)
	{
		Target.bConnected = true;
		Target.Characteristics.Reset();
		Target.Cranks = WLBleParse::FLinkCranks();
		MarkDeviceConnected(AddressToId(Address), true);
		UE_LOG(LogTemp, Display, TEXT("WL BLE sensor connected %s"), *Target.Name);
		SensorServices = Services;
		// "Off" only takes effect now: during setup ApplyWanted did not know the services yet
		ApplyWanted(WLBle::EChannel::HeartRate);
		if (Links[Index].Address != Address)
		{
			return; // was just disconnected as no longer wanted
		}
		UpdateScan();
	}
	else if (IsButtonLink(Link))
	{
		Target.bConnected = true;
		Target.Characteristics.Reset();
		Target.bClickUnlocked = false; // re-register after Bluetooth off/on
		Target.bClickNotify = false;
		Target.bClickAcked = false;
		Target.bClickResetSent = false;
		Target.ClickRetries = 0;
		Target.ClickActivity = FPlatformTime::Seconds();
		if (Target.bClickV2)
		{
			bClickV2Seen = true;
		}
		ClickButtons.Reset(ClickSlot(Link));
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s connected %s"), ClickSideLabel(Target.ClickSide), *Target.Name);
		UpdateScan();
	}
	else
	{
		Target.bConnected = true;
		OnPowerConnected();
	}

	for (uint32 ServiceIndex = 0; ServiceIndex < ServiceCount; ++ServiceIndex)
	{
		ComPtr<Gatt::IGattDeviceService> Service;
		if (SUCCEEDED(ServiceList->GetAt(ServiceIndex, &Service)) && Service)
		{
			DiscoverCharacteristics(Link, Service);
		}
	}
}

void FWLBleWorker::OnPowerConnected()
{
	const int32 Index = static_cast<int32>(ELink::Power);
	Links[Index].bConnected = true;
	PowerConnectedAt = FPlatformTime::Seconds();
	ConnectAttempts = 0;
	UpdateScan();
	// Measurements of the old connection do not apply to the new one
	Links[Index].Characteristics.Reset();
	Links[Index].Cranks = WLBleParse::FLinkCranks();
	bControlRequested = false;
	bControlAcked = false;
	GWatts = 0.f;
	GLastWatts = -1.0e9;
	GConnected = true;
	MarkDeviceConnected(AddressToId(Links[Index].Address), true);
	{
		FScopeLock Lock(&GNameLock);
		GConnectedName = Links[Index].Name;
	}
	UE_LOG(LogTemp, Display, TEXT("WL BLE connected %s"), *Links[Index].Name);
}

void FWLBleWorker::DiscoverCharacteristics(ELink Link, const ComPtr<Gatt::IGattDeviceService>& Service)
{
	const int32 Index = static_cast<int32>(Link);
	ComPtr<Gatt::IGattDeviceService3> Service3;
	if (!Service || FAILED(Service.As(&Service3)) || !Service3)
	{
		return;
	}
	ComPtr<Foundation::IAsyncOperation<Gatt::GattCharacteristicsResult*>> Operation;
	if (LogFailed(Service3->GetCharacteristicsAsync(Operation.GetAddressOf()), TEXT("characteristics")) || !Operation)
	{
		return;
	}
	ComPtr<Gatt::IGattCharacteristicsResult> Result;
	if (!AwaitInterface(Operation, Result))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE characteristics failed %s"), *Links[Index].Name);
		return;
	}
	Gatt::GattCommunicationStatus Status = Gatt::GattCommunicationStatus_Unreachable;
	ComPtr<Collections::IVectorView<Gatt::GattCharacteristic*>> List;
	uint32 Count = 0;
	if (FAILED(Result->get_Status(&Status)) || Status != Gatt::GattCommunicationStatus_Success
		|| FAILED(Result->get_Characteristics(List.GetAddressOf())) || !List || FAILED(List->get_Size(&Count)))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE characteristics %s, GattCommunicationStatus %d"), *Links[Index].Name, static_cast<int32>(Status));
		return;
	}
	if (Links[Index].Address == 0)
	{
		return; // the link was dropped meanwhile
	}
	// 131.1: two passes - first every characteristic into the map (a v2 pod is known by its sync-tx or OAD
	// channel, which must be seen before the async channel is subscribed), then subscribe and read
	struct FNotify
	{
		FString Key;
		ComPtr<Gatt::IGattCharacteristic> Characteristic;
	};
	TArray<FNotify> Notifies;
	TArray<ComPtr<Gatt::IGattCharacteristic>> Batteries;
	for (uint32 CharacteristicIndex = 0; CharacteristicIndex < Count; ++CharacteristicIndex)
	{
		ComPtr<Gatt::IGattCharacteristic> Characteristic;
		GUID Uuid{};
		if (FAILED(List->GetAt(CharacteristicIndex, &Characteristic)) || !Characteristic || FAILED(Characteristic->get_Uuid(&Uuid)))
		{
			continue;
		}
		const FString Short = UuidShort(Uuid);
		const FString Key = IsButtonLink(Link) ? UuidFull(Uuid) : Short;
		Links[Index].Characteristics.Add(Key, Characteristic);
		// 2.5: a control point on the power source means ERG and incline work
		if (Link != ELink::Sensor && Short == TEXT("2AD9"))
		{
			GControl = true;
		}
		Gatt::GattCharacteristicProperties Properties = Gatt::GattCharacteristicProperties_None;
		Characteristic->get_CharacteristicProperties(&Properties);
		const uint32 Bits = static_cast<uint32>(Properties);
		// Measurements and control point only arrive as notifications
		if ((Bits & (Gatt::GattCharacteristicProperties_Notify | Gatt::GattCharacteristicProperties_Indicate)) != 0)
		{
			Notifies.Add({ Key, Characteristic });
		}
		// 101.1: the Battery Service (0x180F) is read; devices that also notify arrive through the handler
		if (Short == TEXT("2A19") && (Bits & Gatt::GattCharacteristicProperties_Read) != 0)
		{
			Batteries.Emplace(Characteristic); // not Add(): it takes &Item, which ComPtr overloads
		}
	}
	// 131.1: the OAD channel only exists on Click v2 pods (sync-tx 0004 is on Click v1 as well)
	if (IsButtonLink(Link) && Links[Index].Characteristics.Contains(ClickOadKey))
	{
		Links[Index].bClickV2 = true;
		bClickV2Seen = true;
	}
	for (const FNotify& Notify : Notifies)
	{
		Subscribe(Link, Notify.Key, Notify.Characteristic);
	}
	for (const ComPtr<Gatt::IGattCharacteristic>& Battery : Batteries)
	{
		ReadBattery(Link, Battery);
	}
}

void FWLBleWorker::ReadBattery(ELink Link, const ComPtr<Gatt::IGattCharacteristic>& Characteristic)
{
	const int32 Index = static_cast<int32>(Link);
	ComPtr<Foundation::IAsyncOperation<Gatt::GattReadResult*>> Operation;
	if (FAILED(Characteristic->ReadValueWithCacheModeAsync(Bluetooth::BluetoothCacheMode_Uncached, Operation.GetAddressOf())) || !Operation)
	{
		return;
	}
	ComPtr<Gatt::IGattReadResult> Result;
	ComPtr<Streams::IBuffer> Buffer;
	TArray<uint8> Bytes;
	if (!AwaitInterface(Operation, Result, 10.0) || FAILED(Result->get_Value(&Buffer))
		|| !BufferToBytes(Buffer, Bytes) || Bytes.Num() == 0)
	{
		return;
	}
	FScopeLock Lock(&GDevicesLock);
	WLBle::SetDeviceBattery(GDeviceList, AddressToId(Links[Index].Address), Bytes[0] <= 100 ? Bytes[0] : INDEX_NONE);
}

void FWLBleWorker::Subscribe(ELink Link, const FString& Key, const ComPtr<Gatt::IGattCharacteristic>& Characteristic)
{
	EventRegistrationToken Token{};
	// the handler is AddRef'd by the event source; the temporary may go (as in the engine's own
	// WinVirtualKeyboardModule)
	const HRESULT Handler = Characteristic->add_ValueChanged(
		Callback<Foundation::ITypedEventHandler<Gatt::GattCharacteristic*, Gatt::GattValueChangedEventArgs*>>(
			this, &FWLBleWorker::OnValueChanged).Get(), &Token);
	LogFailed(Handler, TEXT("value handler"));

	Gatt::GattCharacteristicProperties Properties = Gatt::GattCharacteristicProperties_None;
	Characteristic->get_CharacteristicProperties(&Properties);
	const uint32 Bits = static_cast<uint32>(Properties);
	const bool bNotify = (Bits & Gatt::GattCharacteristicProperties_Notify) != 0;
	const Gatt::GattClientCharacteristicConfigurationDescriptorValue Descriptor = bNotify
		? Gatt::GattClientCharacteristicConfigurationDescriptorValue_Notify
		: Gatt::GattClientCharacteristicConfigurationDescriptorValue_Indicate;
	ComPtr<Foundation::IAsyncOperation<Gatt::GattCommunicationStatus>> Operation;
	if (LogFailed(Characteristic->WriteClientCharacteristicConfigurationDescriptorAsync(Descriptor, Operation.GetAddressOf()), TEXT("subscribe")) || !Operation)
	{
		return;
	}
	Gatt::GattCommunicationStatus Status = Gatt::GattCommunicationStatus_Unreachable;
	if (!AwaitEnum(Operation, Status, 10.0) || Status != Gatt::GattCommunicationStatus_Success)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL BLE notification %s, GattCommunicationStatus %d"), *Key, static_cast<int32>(Status));
		return;
	}
	// only now does the characteristic deliver; control and the Click start here, as on the Mac
	OnSubscribed(Link, Key, Characteristic);
}

void FWLBleWorker::OnSubscribed(ELink Link, const FString& Key, const ComPtr<Gatt::IGattCharacteristic>& Characteristic)
{
	if (IsButtonLink(Link))
	{
		// 131.1: the handshake waits for the async channel, which carries the button frames
		if (Key == ClickNotifyKey)
		{
			Links[static_cast<int32>(Link)].bClickNotify = true;
			ClickHandshake(Link);
		}
		return;
	}
	// control may only be used once the control point is subscribed
	if (Link == ELink::Power && Key == TEXT("2AD9") && !bControlRequested)
	{
		bControlRequested = true;
		const TArray<uint8> Request = WLBleParse::RequestControl();
		Write(Characteristic, Request);
		UE_LOG(LogTemp, Display, TEXT("WL BLE control requested"));
	}
}

bool FWLBleWorker::Write(const ComPtr<Gatt::IGattCharacteristic>& Characteristic, const TArray<uint8>& Data)
{
	ComPtr<Streams::IBuffer> Buffer;
	if (!Characteristic || !BytesToBuffer(Data, Buffer))
	{
		return false;
	}
	Gatt::GattCharacteristicProperties Properties = Gatt::GattCharacteristicProperties_None;
	Characteristic->get_CharacteristicProperties(&Properties);
	const Gatt::GattWriteOption Option =
		(static_cast<uint32>(Properties) & Gatt::GattCharacteristicProperties_Write) != 0
		? Gatt::GattWriteOption_WriteWithResponse : Gatt::GattWriteOption_WriteWithoutResponse;
	ComPtr<Foundation::IAsyncOperation<Gatt::GattCommunicationStatus>> Operation;
	if (FAILED(Characteristic->WriteValueWithOptionAsync(Buffer.Get(), Option, Operation.GetAddressOf())) || !Operation)
	{
		return false;
	}
	Gatt::GattCommunicationStatus Status = Gatt::GattCommunicationStatus_Unreachable;
	return AwaitEnum(Operation, Status, 10.0) && Status == Gatt::GattCommunicationStatus_Success;
}

bool FWLBleWorker::WriteCharacteristic(ELink Link, const FString& Key, const TArray<uint8>& Data)
{
	const ComPtr<Gatt::IGattCharacteristic>* Found = Links[static_cast<int32>(Link)].Characteristics.Find(Key);
	return Found && Write(*Found, Data);
}

// Click remote: v1 opens its buttons after plain "RideOn"; v2 (a pair of pods) needs the plain session
// opening (RideOn 02 03, then 00 08 00 and 00 08 10, plus FF 04 00) after the async channel is subscribed.
// No bonding and no encryption on either.
void FWLBleWorker::ClickHandshake(ELink Link)
{
	const int32 Index = static_cast<int32>(Link);
	FLink& Target = Links[Index];
	const ComPtr<Gatt::IGattCharacteristic>* Control = Target.Characteristics.Find(ClickControlKey);
	if (Target.bClickUnlocked || Target.Address == 0 || Control == nullptr || !Target.bClickNotify)
	{
		return;
	}
	Target.bClickUnlocked = true;
	Target.ClickAttempts = 0;
	Target.ClickActivity = FPlatformTime::Seconds();
	// without the handshake the Click sends no buttons. Give up after three failed attempts,
	// otherwise the retry keeps writing and logging every second.
	auto Retry = [&]()
	{
		Target.bClickUnlocked = false;
		if (++Target.ClickRetries >= 3)
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE Click handshake failed, giving up"));
			return;
		}
		After(1.0, [this, Link]() { ClickHandshake(Link); });
	};
	if (!Target.bClickV2)
	{
		if (!Write(*Control, WLBleParse::ClickHandshake()))
		{
			Retry();
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s registered"), ClickSideLabel(Target.ClickSide));
		return;
	}
	const uint64 Address = Target.Address;
	if (!Write(*Control, WLBleParse::ClickV2Open()))
	{
		Retry();
		return;
	}
	// the steps run on the worker timers; the address check drops timers of an old connection
	After(0.1, [this, Link, Index, Address]()
	{
		if (Links[Index].Address == Address) { ClickWrite(Link, WLBleParse::ClickV2Step1()); }
	});
	After(0.2, [this, Link, Index, Address]()
	{
		if (Links[Index].Address == Address) { ClickWrite(Link, WLBleParse::ClickV2Step2()); }
	});
	After(0.3, [this, Link, Index, Address]()
	{
		if (Links[Index].Address == Address) { ClickAck(Link); }
	});
	After(3.0, [this, Link, Index, Address]()
	{
		if (Links[Index].Address == Address) { ClickKeepalive(Link); }
	});
	UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s v2 registered"), ClickSideLabel(Target.ClickSide));
}

void FWLBleWorker::ClickWrite(ELink Link, const TArray<uint8>& Data)
{
	const int32 Index = static_cast<int32>(Link);
	const ComPtr<Gatt::IGattCharacteristic>* Control = Links[Index].Characteristics.Find(ClickControlKey);
	if (Links[Index].Address != 0 && Control != nullptr && Data.Num() > 0)
	{
		Write(*Control, Data);
	}
}

void FWLBleWorker::ClickAck(ELink Link)
{
	FLink& Target = Links[static_cast<int32>(Link)];
	if (Target.bClickV2 && !Target.bClickAcked)
	{
		Target.bClickAcked = true;
		ClickWrite(Link, WLBleParse::ClickV2Ack());
	}
}

// the pod announced that it stopped its button stream (locked unless Zwift unlocked it): reboot it
void FWLBleWorker::ClickStopped(ELink Link)
{
	FLink& Target = Links[static_cast<int32>(Link)];
	if (!Target.bClickV2 || Target.bClickResetSent || Target.Address == 0)
	{
		return;
	}
	Target.bClickResetSent = true;
	UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s stopped, reset"), ClickSideLabel(Target.ClickSide));
	ClickWrite(Link, WLBleParse::ClickReset());
}

// 131.1: without Zwift a pod switches itself off ~60 s after its last own transmission. Before that,
// reset it on our schedule so it reboots and reconnects while nobody is pressing; while frames
// arrive, a bare RideOn write every 3 s only proves that the link is still alive.
void FWLBleWorker::ClickKeepalive(ELink Link)
{
	const int32 Index = static_cast<int32>(Link);
	FLink& Target = Links[Index];
	if (Target.Address == 0 || !Target.bConnected || !Target.bClickV2 || !Target.bClickUnlocked
		|| Target.bClickResetSent)
	{
		return;
	}
	if (FPlatformTime::Seconds() - Target.ClickActivity >= 55.0)
	{
		Target.bClickResetSent = true;
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s idle, reset"), ClickSideLabel(Target.ClickSide));
		ClickWrite(Link, WLBleParse::ClickReset());
		return;
	}
	ClickWrite(Link, WLBleParse::ClickHandshake());
	const uint64 Address = Target.Address;
	After(3.0, [this, Link, Index, Address]()
	{
		if (Links[Index].Address == Address) { ClickKeepalive(Link); }
	});
}

void FWLBleWorker::DropClick(ELink Link, bool bFailed)
{
	const int32 Index = static_cast<int32>(Link);
	FLink& Target = Links[Index];
	if (Target.Address == 0 && !Target.Device)
	{
		return;
	}
	DetachLink(Link);
	Target.bClickUnlocked = false;
	Target.bClickNotify = false;
	Target.bClickAcked = false;
	Target.bClickResetSent = false;
	ClickButtons.Reset(ClickSlot(Link));
	if (!bFailed)
	{
		UpdateScan(); // a Click that is still wanted is searched for again
		return;
	}
	if (++Target.ClickAttempts >= 5)
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click unreachable, giving up scan"));
		UpdateScan();
		return;
	}
	// as with a flaky strap: a short pause instead of connection attempts every second
	bScanWanted = false;
	StopScan();
	After(2.0, [this]() { UpdateScan(); });
}

int32 FWLBleWorker::FreeClickSlot(uint8 Side) const
{
	auto Free = [this](int32 Slot)
	{
		const FLink& Target = Links[static_cast<int32>(Slot == 0 ? ELink::Buttons : ELink::Buttons2)];
		return Target.Address == 0 && Target.ClickAttempts < 5;
	};
	if (Side == ClickSideLeft || Side == ClickSideRight)
	{
		const int32 Slot = Side == ClickSideLeft ? 0 : 1;
		return Free(Slot) ? Slot : -1;
	}
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		if (Free(Slot))
		{
			return Slot;
		}
	}
	return -1;
}

void FWLBleWorker::DetachLink(ELink Link)
{
	const int32 Index = static_cast<int32>(Link);
	if (Links[Index].Address == 0 && !Links[Index].Device)
	{
		return;
	}
	const uint64 Address = Links[Index].Address;
	Links[Index].bConnected = false;
	Links[Index].Device.Reset();
	Links[Index].Characteristics.Reset();
	Links[Index].Cranks = WLBleParse::FLinkCranks();
	Links[Index].Address = 0;
	if (Address != 0)
	{
		MarkDeviceConnected(AddressToId(Address), false);
	}
}

void FWLBleWorker::DetachPower(bool bLogDisconnect)
{
	if (Links[static_cast<int32>(ELink::Power)].Address == 0)
	{
		return;
	}
	const FString Name = Links[static_cast<int32>(ELink::Power)].Name;
	DetachLink(ELink::Power);
	bReconnect = false;
	GConnected = false;
	GControl = false;
	GSpinDown = 0;
	{
		FScopeLock Lock(&GNameLock);
		GConnectedName.Reset();
	}
	bControlRequested = false;
	bControlAcked = false;
	GLastWatts = -1.0e9; // immediately 0 W instead of the values of the old device
	if (bLogDisconnect)
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE disconnected %s"), *Name);
	}
}

void FWLBleWorker::DetachSensor()
{
	if (Links[static_cast<int32>(ELink::Sensor)].Address == 0)
	{
		return;
	}
	DetachLink(ELink::Sensor);
	SensorServices = 0;
	GLastSensorCadence = -1.0e9;
	GLastPulse = -1.0e9;
}

void FWLBleWorker::DropPowerCandidate()
{
	PowerMeterAddress = 0;
}

// Set the power source; a differing old connection is released (the device picker switches the device)
void FWLBleWorker::ConnectPower(uint64 Address)
{
	const int32 Index = static_cast<int32>(ELink::Power);
	if (Links[Index].Address == Address || Links[static_cast<int32>(ELink::Sensor)].Address == Address)
	{
		return;
	}
	DetachPower(false);
	Links[Index].Address = Address;
	Links[Index].Name = NameFor(Address);
	Links[Index].bConnected = false;
	bReconnect = true;
	bScanWanted = false;
	StopScan();
	SetupLink(ELink::Power);
}

void FWLBleWorker::ConnectSensor(uint64 Address, uint32 Services, bool bReplace)
{
	const int32 Index = static_cast<int32>(ELink::Sensor);
	if (Links[Index].Address == Address || Links[static_cast<int32>(ELink::Power)].Address == Address)
	{
		return;
	}
	if (Links[Index].Address != 0)
	{
		// a chosen device stays until the user picks something else in pairing; an
		// automatically found connection replaces the choice immediately
		if (!bReplace && (IsWanted(WantedPulse, Links[Index].Address) || IsWanted(WantedCadence, Links[Index].Address)))
		{
			return;
		}
		DetachSensor();
	}
	Links[Index].Address = Address;
	Links[Index].Name = NameFor(Address);
	Links[Index].bConnected = false;
	SensorServices = Services;
	SetupLink(ELink::Sensor);
}

void FWLBleWorker::OnLinkFailed(ELink Link)
{
	const int32 Index = static_cast<int32>(Link);
	UE_LOG(LogTemp, Display, TEXT("WL BLE connection failed %s"), *Links[Index].Name);
	if (IsButtonLink(Link))
	{
		DropClick(Link, true);
		return;
	}
	if (Link == ELink::Sensor)
	{
		DetachSensor();
		bScanWanted = false;
		StopScan();
		After(2.0, [this]() { UpdateScan(); });
		return;
	}
	if (Link == ELink::Power)
	{
		DetachPower(false);
		bFtmsSeen = false; // the trainer did not work out, a power meter may take over
	}
	// a sleeping trainer can miss the first attempt: scan again after a short pause
	if (GWatchFtms)
	{
		After(2.0, [this]()
		{
			if (GWatchFtms && !Links[static_cast<int32>(ELink::Power)].bConnected && !GConnected
				&& (GWatchPower || !WantedPower.IsEmpty()))
			{
				bScanWanted = true;
				StartScan();
			}
		});
	}
}

void FWLBleWorker::OnStatus(uint64 Identity, bool bLinked)
{
	if (bLinked)
	{
		return; // only the drop needs action; the setup waits for its own calls to succeed
	}
	for (int32 Index = 0; Index < NumLinks; ++Index)
	{
		if (reinterpret_cast<UPTRINT>(Links[Index].Device.Get()) == Identity)
		{
			OnLinkLost(static_cast<ELink>(Index));
			return;
		}
	}
}

void FWLBleWorker::OnLinkLost(ELink Link)
{
	const int32 Index = static_cast<int32>(Link);
	if (IsButtonLink(Link))
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE Click%s disconnected %s"), ClickSideLabel(Links[Index].ClickSide), *Links[Index].Name);
		DropClick(Link, false);
		return;
	}
	if (Link == ELink::Sensor)
	{
		UE_LOG(LogTemp, Display, TEXT("WL BLE sensor disconnected %s"), *Links[Index].Name);
		DetachSensor();
		UpdateScan();
		return;
	}
	const FString Name = Links[Index].Name;
	GConnected = false;
	MarkDeviceConnected(AddressToId(Links[Index].Address), false);
	GControl = false;
	GSpinDown = 0;
	{
		FScopeLock Lock(&GNameLock);
		GConnectedName.Reset();
	}
	Links[Index].bConnected = false;
	Links[Index].Device.Reset();
	Links[Index].Characteristics.Reset();
	Links[Index].Cranks = WLBleParse::FLinkCranks();
	bControlRequested = false;
	UE_LOG(LogTemp, Display, TEXT("WL BLE disconnected %s"), *Name);
	// no timeout: the trainer reconnects by itself as soon as it transmits again.
	// If the connection barely held, it was a failed attempt and not sleep mode: no new attempt.
	if (bReconnect && FPlatformTime::Seconds() - PowerConnectedAt > 2.0)
	{
		SetupLink(ELink::Power);
	}
	else
	{
		DetachPower(false);
		bFtmsSeen = false; // session without a trainer: the grace period for the power meter applies again
		UpdateScan();
	}
}

// ---------------------------------------------------------------------------------------------
// Device choice and notifications
// ---------------------------------------------------------------------------------------------

void FWLBleWorker::SetWanted(WLBle::EChannel Channel, const FString& Value)
{
	FString& Slot = Channel == WLBle::EChannel::Power ? WantedPower
		: Channel == WLBle::EChannel::HeartRate ? WantedPulse : WantedCadence;
	if (Slot == Value)
	{
		UpdateScan();
		return;
	}
	Slot = Value;
	ApplyWanted(Channel);
	UpdateScan();
}

// What the choice means immediately: connect the chosen device now, "off" disconnects the affected connection
void FWLBleWorker::ApplyWanted(WLBle::EChannel Channel)
{
	if (Channel == WLBle::EChannel::Power)
	{
		if (IsOff(WantedPower))
		{
			DetachPower(true);
		}
		else if (!WantedPower.IsEmpty())
		{
			ConnectPower(IdToAddress(WantedPower));
		}
		// automatic: the running connection stays until it ends
		return;
	}
	const FString& Wanted = Channel == WLBle::EChannel::HeartRate ? WantedPulse : WantedCadence;
	// "Off" leaves no old measurement standing
	if (IsOff(WantedPulse))
	{
		GLastPulse = -1.0e9;
	}
	if (IsOff(WantedCadence))
	{
		GLastSensorCadence = -1.0e9;
	}
	if (!Wanted.IsEmpty() && !IsOff(Wanted))
	{
		ConnectSensor(IdToAddress(Wanted), 0, true); // services come with the next advertisement
	}
	// "off" disconnects the sensor when it only still provides services that are no longer wanted
	if (Links[static_cast<int32>(ELink::Sensor)].Address == 0 || SensorServices == 0)
	{
		return; // services unknown: keep it connected when in doubt
	}
	const bool bPulseUsed = (SensorServices & WLBle::ServiceHeartRate) != 0 && !IsOff(WantedPulse);
	const bool bCadenceUsed = (SensorServices & WLBle::ServiceSpeedCadence) != 0 && !IsOff(WantedCadence);
	if (!bPulseUsed && !bCadenceUsed)
	{
		DetachSensor();
	}
}

bool FWLBleWorker::FindCharacteristic(uint64 Sender, ELink& OutLink, FString& OutKey) const
{
	for (int32 Index = 0; Index < NumLinks; ++Index)
	{
		for (const auto& Pair : Links[Index].Characteristics)
		{
			if (reinterpret_cast<UPTRINT>(Pair.Value.Get()) == Sender)
			{
				OutLink = static_cast<ELink>(Index);
				OutKey = Pair.Key;
				return true;
			}
		}
	}
	return false;
}

void FWLBleWorker::OnNotification(uint64 Sender, const TArray<uint8>& Bytes)
{
	ELink Link = ELink::Power;
	FString Key;
	if (!FindCharacteristic(Sender, Link, Key) || Bytes.Num() == 0)
	{
		// values of a device being disconnected right now do not belong to the new connection. Seen all the time
		// instead, Windows hands out another pointer than the one stored and every measurement is lost here
		static int32 Lost = 0; // worker thread only
		if (++Lost <= 3)
		{
			UE_LOG(LogTemp, Display, TEXT("WL BLE value of an unknown characteristic (%d bytes)"), Bytes.Num());
		}
		return;
	}
	const uint8* Data = Bytes.GetData();
	const int32 Size = Bytes.Num();
	const double Now = FPlatformTime::Seconds();

	if (IsButtonLink(Link)) // Click remote: buttons only, no measurements
	{
		FLink& Target = Links[static_cast<int32>(Link)];
		if (Key == ClickSyncTxKey)
		{
			// sync-tx: the pod echoes RideOn when the plain session is open; FF 05 may report a stop too
			if (Size >= 6 && FMemory::Memcmp(Data, "RideOn", 6) == 0)
			{
				ClickAck(Link);
			}
			else if (WLBleParse::ClickV2Stopped(Data, Size))
			{
				ClickStopped(Link);
			}
			return;
		}
		if (Key != ClickNotifyKey)
		{
			return; // OAD notifications of a v2 pod are none of our business
		}
		if (WLBleParse::ClickV2Challenge(Data, Size))
		{
			Target.bClickAcked = false; // a new challenge needs a fresh ack
			ClickAck(Link);
			return;
		}
		if (WLBleParse::ClickV2Stopped(Data, Size))
		{
			ClickStopped(Link);
			return;
		}
		uint32 Pressed = 0;
		bool bFrame = false;
		if (Target.bClickV2)
		{
			bFrame = WLBleParse::ClickV2Button(Data, Size, Pressed);
		}
		else
		{
			bool bPlus = false;
			bool bMinus = false;
			bFrame = WLBleParse::ClickButton(Data, Size, bPlus, bMinus);
			Pressed = (bPlus ? WLBleParse::ClickRight : 0u) | (bMinus ? WLBleParse::ClickLeft : 0u);
		}
		if (bFrame)
		{
			// 131.1: only a button frame is the pod's own transmission, and only that keeps it awake
			UE_LOG(LogTemp, Verbose, TEXT("WL BLE Click%s frame 0x%08x"), ClickSideLabel(Target.ClickSide), Pressed);
			Target.ClickActivity = Now;
			Target.ClickAttempts = 0; // the Click works, a flaky device counts from scratch again
			// 2.8: a v1 Click's + and - act like arrow right/left as before. 131.1: the v2 pair mirrors
			// every press, so ClickButtons fires a button only once across both pods
			for (uint32 Bits = ClickButtons.Update(ClickSlot(Link), Pressed); Bits != 0; Bits &= Bits - 1)
			{
				const WLBle::EButton Button = WLBle::ClickButtonForBit(Bits & ~(Bits - 1));
				if (Button != WLBle::EButton::None)
				{
					WLBle::PushButton(Button);
				}
			}
		}
		return;
	}

	// 101.1: Battery Level (0x2A19), one byte in percent, on whichever connection it was found
	if (Key == TEXT("2A19"))
	{
		FScopeLock Lock(&GDevicesLock);
		WLBle::SetDeviceBattery(GDeviceList, AddressToId(Links[static_cast<int32>(Link)].Address),
			Size >= 1 && Data[0] <= 100 ? Data[0] : INDEX_NONE);
		return;
	}

	// 98.4: route by connection, not only by characteristic: the sensor connection (strap, cadence
	// sensor) only delivers pulse and sensor cadence, so a power meter picked as cadence sensor cannot
	// write power or control state; each connection keeps its own crank state
	const bool bSensorLink = Link == ELink::Sensor;
	if (bSensorLink && Key != TEXT("2A37") && Key != TEXT("2A5B"))
	{
		return;
	}
	WLBleParse::FLinkCranks& Cranks = Links[static_cast<int32>(Link)].Cranks;

	if (Key == TEXT("2AD2")) // Indoor Bike Data
	{
		const WLBleParse::FIndoorBike Bike = WLBleParse::IndoorBikeData(Data, Size);
		if (Bike.bHasWatts)
		{
			GWatts = Bike.Watts;
			GLastWatts = Now;
		}
		if (Bike.bHasCadence)
		{
			GCadence = Bike.Cadence;
			GLastCadence = Now;
		}
		if (Bike.bHasHeartRate && !IsOff(WantedPulse))
		{
			GHeartRate = Bike.HeartRate;
			GLastPulse = Now;
		}
	}
	else if (Key == TEXT("2A63")) // Cycling Power
	{
		const WLBleParse::FIndoorBike Power = WLBleParse::CyclingPower(Data, Size, Cranks.Power);
		if (Power.bHasWatts)
		{
			GWatts = Power.Watts;
			GLastWatts = Now;
		}
		if (Power.bHasCadence)
		{
			GCadence = Power.Cadence;
			GLastCadence = Now;
		}
	}
	else if (Key == TEXT("2A37")) // heart rate
	{
		// a truncated packet yields 0 and would stand as a "fresh" pulse 0 for five seconds
		const float Pulse = WLBleParse::HeartRate(Data, Size);
		if (Pulse > 0.f && !IsOff(WantedPulse))
		{
			GHeartRate = Pulse;
			GLastPulse = Now;
		}
	}
	else if (Key == TEXT("2A5B")) // Speed/Cadence (cadence sensor)
	{
		// ponytail: a trainer's own 0x2A5B also fills the sensor cadence; with a separate cadence sensor
		// on top both write the same slot. Upgrade: own slot for the power connection, sensor wins.
		const WLBleParse::FIndoorBike Csc = WLBleParse::SpeedCadence(Data, Size, Cranks.SpeedCadence);
		if (Csc.bHasCadence && !IsOff(WantedCadence))
		{
			GSensorCadence = Csc.Cadence;
			GLastSensorCadence = Now;
		}
	}
	else if (Key == TEXT("2AD9")) // control point response
	{
		uint8 Op = 0;
		bool bOk = false;
		if (WLBleParse::IsControlResponse(Data, Size, Op, bOk))
		{
			if (bOk)
			{
				// in simulation mode a response arrives every second; only log the first
				if (!bControlAcked)
				{
					bControlAcked = true;
					UE_LOG(LogTemp, Display, TEXT("WL BLE control 0x%02X ok"), Op);
				}
				// spindown only reports once it is done (FTMS 4.16.2.20)
				if (Op == 0x13)
				{
					GSpinDown = 2;
				}
			}
			else
			{
				if (Op == 0x13)
				{
					GSpinDown = 3; // unsupported or refused
				}
				UE_LOG(LogTemp, Warning, TEXT("WL BLE control 0x%02X rejected"), Op);
			}
		}
	}
	else if (Key == TEXT("2ADA")) // Fitness Machine Status (spindown, 2.6)
	{
		uint8 Spin = 0;
		if (WLBleParse::SpinDownStatus(Data, Size, Spin) && Spin >= 1 && Spin <= 4)
		{
			GSpinDown = Spin;
			UE_LOG(LogTemp, Display, TEXT("WL BLE spindown status %d"), Spin);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Public interface
// ---------------------------------------------------------------------------------------------

void FWLBleWorker::Assign(WLBle::EChannel Channel, const FString& Id)
{
	// empty = automatic, "off" = off, otherwise the id of a device
	SetWanted(Channel, Id);
}

void FWLBleWorker::SetPairing(bool bWanted)
{
	bPairing = bWanted;
	if (bPairing)
	{
		for (const ELink Link : { ELink::Buttons, ELink::Buttons2 })
		{
			Links[static_cast<int32>(Link)].ClickAttempts = 0; // device picker is a fresh attempt
		}
	}
	UpdateScan();
}

void FWLBleWorker::ResetFtms()
{
	bFtmsSeen = false;
	DropPowerCandidate();
	UpdateScan();
}

void FWLBleWorker::WatchPower(bool bWatch)
{
	GWatchPower = bWatch;
	// way back to the UDP bridge: the power connection has to go, otherwise Bluetooth keeps
	// the trainer occupied while the bike rides over the bridge. An explicit choice stays.
	if (!bWatch && WantedPower.IsEmpty() && Links[static_cast<int32>(ELink::Power)].Address != 0)
	{
		DetachPower(true);
	}
	UpdateScan();
}

void FWLBleWorker::WatchButtons(bool bWatch)
{
	GWatchButtons = bWatch;
	for (const ELink Link : { ELink::Buttons, ELink::Buttons2 })
	{
		FLink& Target = Links[static_cast<int32>(Link)];
		if (bWatch)
		{
			Target.ClickAttempts = 0;
			continue;
		}
		DetachLink(Link);
		Target.bClickUnlocked = false;
		Target.bClickNotify = false;
		Target.bClickAcked = false;
		Target.bClickResetSent = false;
		ClickButtons.Reset(ClickSlot(Link));
	}
	if (!bWatch)
	{
		bClickV2Seen = false;
	}
	UpdateScan();
}

void FWLBleWorker::WriteControlPoint(const TArray<uint8>& Data)
{
	if (Data.Num() == 0 || !Links[static_cast<int32>(ELink::Power)].bConnected)
	{
		return;
	}
	WriteCharacteristic(ELink::Power, TEXT("2AD9"), Data);
}

// ponytail: thread, watcher and device objects live until the process ends (a few bytes); restarting
// the PIE session does not need them anew, Stop() only drops the connections.
static FWLBleWorker* GWorker = nullptr;
static FCriticalSection GWorkerLock;

bool WLBle::Start()
{
	FScopeLock Lock(&GWorkerLock);
	if (GWorker)
	{
		return true;
	}
	GWorker = new FWLBleWorker();
	GWorker->Thread = FRunnableThread::Create(GWorker, TEXT("WLBle"), 0, TPri_BelowNormal);
	if (!GWorker->Thread)
	{
		delete GWorker;
		GWorker = nullptr;
		return false;
	}
	return true;
}

void WLBle::Stop()
{
	while (TakeButton() != EButton::None)
	{
	}
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker)
	{
		return;
	}
	FWLBleWorker* Worker = GWorker;
	// 12.8: a connection setup blocks the worker; without this the posted Stop would sit in the queue
	// until its timeouts ran out and the trainer would stay occupied (the bridge then gets no data)
	GAbortWaits = true;
	Worker->PostEvent([Worker]() { Worker->Stop(); });
}

void WLBle::Scan(bool bScanning)
{
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker)
	{
		return;
	}
	FWLBleWorker* Worker = GWorker;
	Worker->PostEvent([Worker, bScanning]() { Worker->Scan(bScanning); });
}

namespace
{
	// -wlfakedevices: sample devices for screenshots without hardware; they connect only on SetFakeConnected (56.2)
	bool IsFake()
	{
		static const bool bFake = FParse::Param(FCommandLine::Get(), TEXT("wlfakedevices"));
		return bFake;
	}
	std::atomic<bool> GFakeConnected{ false };
	const TCHAR* FakeTrainerId = TEXT("11111111-2222-3333-4444-555555555551");
	const TCHAR* FakeStrapId = TEXT("11111111-2222-3333-4444-555555555554");
}

bool WLBle::SetFakeConnected(bool bConnected)
{
	GFakeConnected = bConnected && IsFake();
	return IsFake();
}

bool WLBle::IsDemoAutoconnect()
{
	static const bool bDemo = IsFake() && FCString::Strifind(FCommandLine::Get(), TEXT("-wlfakeconnectat=")) != nullptr;
	return bDemo;
}

TArray<WLBle::FDevice> WLBle::Devices()
{
	if (IsFake())
	{
		TArray<WLBle::FDevice> Fake;
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555551"), TEXT("KICKR CORE"), -48,
			WLBle::ServiceFtms, 0x01FC });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555552"), TEXT("NEO 2T Smart"), -62,
			WLBle::ServiceFtms | WLBle::ServiceCyclingPower, 0x0087 });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555553"), TEXT("Assioma DUO"), -70,
			WLBle::ServiceCyclingPower, 0x0364 });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555554"), TEXT("HRM-Dual"), -58,
			WLBle::ServiceHeartRate, 0x0087 });
		WLBle::AddOrUpdateDevice(Fake, { TEXT("11111111-2222-3333-4444-555555555555"), TEXT("Speed Sensor 2"), -75,
			WLBle::ServiceSpeedCadence, 0x0087 });
		for (WLBle::FDevice& Device : Fake)
		{
			Device.bConnected = GFakeConnected && (Device.Id == FakeTrainerId || Device.Id == FakeStrapId);
		}
		return Fake;
	}
	FScopeLock Lock(&GDevicesLock);
	return GDeviceList;
}

void WLBle::Connect(const FString& Id)
{
	// a fixed choice of power source, the way the device picker sets it
	Assign(EChannel::Power, Id);
}

void WLBle::Assign(EChannel Channel, const FString& Id)
{
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker)
	{
		return;
	}
	FWLBleWorker* Worker = GWorker;
	Worker->PostEvent([Worker, Channel, Id]() { Worker->Assign(Channel, Id); });
}

void WLBle::ForgetDevices()
{
	FScopeLock Lock(&GDevicesLock);
	GDeviceList.Reset();
}

void WLBle::SetPairing(bool bPairing)
{
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker)
	{
		return;
	}
	FWLBleWorker* Worker = GWorker;
	Worker->PostEvent([Worker, bPairing]() { Worker->SetPairing(bPairing); });
}

bool WLBle::ControlAvailable()
{
	return GControl || GFakeConnected;
}

bool WLBle::IsConnected()
{
	return GConnected || GFakeConnected;
}

FString WLBle::ConnectedName()
{
	if (GFakeConnected)
	{
		return TEXT("KICKR CORE");
	}
	FScopeLock Lock(&GNameLock);
	return GConnectedName;
}

WLBle::EState WLBle::GetState()
{
	return static_cast<EState>(GState.load());
}

void WLBle::WatchFitnessMachine(bool bWatch)
{
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker)
	{
		return;
	}
	GWatchFtms = bWatch;
	if (!bWatch)
	{
		return;
	}
	FWLBleWorker* Worker = GWorker;
	Worker->PostEvent([Worker]() { Worker->ResetFtms(); });
}

void WLBle::WatchPower(bool bWatch)
{
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker)
	{
		return;
	}
	GWatchPower = bWatch;
	FWLBleWorker* Worker = GWorker;
	Worker->PostEvent([Worker, bWatch]() { Worker->WatchPower(bWatch); });
}

void WLBle::SpinDown(bool bStart)
{
	// start 0x13 with 0x01 or ignore with 0x02; progress comes via 0x2ADA and the response.
	// No GWorkerLock: WriteControlPoint guards itself, and the worker pointer is never released
	GSpinDown = bStart ? 1 : 0;
	WriteControlPoint(WLBleParse::SpinDown(bStart ? 0x01 : 0x02));
}

int32 WLBle::SpinDownState()
{
	return GSpinDown;
}

void WLBle::WatchButtons(bool bWatch)
{
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker)
	{
		return;
	}
	GWatchButtons = bWatch;
	if (!bWatch)
	{
		while (TakeButton() != EButton::None)
		{
		}
	}
	FWLBleWorker* Worker = GWorker;
	Worker->PostEvent([Worker, bWatch]() { Worker->WatchButtons(bWatch); });
}

bool WLBle::HasData()
{
	return FPlatformTime::Seconds() - GLastWatts.load() < 3.0;
}

float WLBle::Watts()
{
	// the trainer may briefly send negative raw values (pedal pause); display, physics and
	// best values, as in the UDP path, only know 0 and up
	return HasData() ? FMath::Max(0.f, GWatts.load()) : 0.f;
}

float WLBle::Cadence()
{
	// If the trainer reports cadence itself, that counts; the cadence sensor only fills the gap.
	// Otherwise the display would jump between two slightly different values.
	const double Now = FPlatformTime::Seconds();
	if (Now - GLastCadence.load() < 3.0)
	{
		return GCadence.load();
	}
	return Now - GLastSensorCadence.load() < 3.0 ? GSensorCadence.load() : 0.f;
}

float WLBle::HeartRate()
{
	return FPlatformTime::Seconds() - GLastPulse.load() < 5.0 ? GHeartRate.load() : 0.f;
}

void WLBle::WriteControlPoint(const TArray<uint8>& Data)
{
	FScopeLock Lock(&GWorkerLock);
	if (!GWorker || Data.Num() == 0)
	{
		return;
	}
	FWLBleWorker* Worker = GWorker;
	Worker->PostEvent([Worker, Data]() { Worker->WriteControlPoint(Data); });
}

#endif // PLATFORM_WINDOWS
