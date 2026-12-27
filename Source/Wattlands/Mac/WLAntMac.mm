#include "WLAnt.h"
#include "WLAntParse.h"
#include "WLBleParse.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Mac/MacSystemIncludes.h" // Carbon also has an FVector, the macro works around the conflict
#include "Apple/PreAppleSystemHeaders.h"
#import <IOUSBHost/IOUSBHost.h>
#include "Apple/PostAppleSystemHeaders.h"

#include <atomic>

// 83.1/83.3: the ANT USB stick over IOUSBHost — no driver, no libusb. No ARC, as in Mac/WLBleMac.mm: the
// objects are destroyed and released by hand. The reader thread holds the stick for the whole run; Stop
// signals it and waits for it, so no lock is needed around the USB objects.
// ponytail: Stop can block the game thread for the read's timeout (0.2 s) plus a probe still running (up to
// about 7 s with a stick that does not answer); only ever the case with broken hardware.
namespace
{
	constexpr uint16 DynastreamVendor = 0x0FCF;
	constexpr uint16 StickProducts[] = { 0x1008, 0x1009 }; // ANTUSB2, ANTUSB-m (the old 0x1004 has a serial chip)
	constexpr uint8 AntFrequency = 57;
	constexpr double DataTimeoutSeconds = 3.0; // as WLBle::HasData
	constexpr double ControlIntervalSeconds = 1.0; // acknowledged FE-C pages, at most one per second and channel
	constexpr double PlaceholderPowerSeconds = 5.0; // -wlant: FE-C first, then a power meter
	constexpr double PlaceholderRetrySeconds = 15.0; // and then back and forth while nothing answers

	// One ANT channel per role (WLBle::EChannel order: Power, Cadence, HeartRate); the stick's channel
	// number is the role number
	struct FRole
	{
		bool bOpen = false;
		uint8 Type = 0;
		uint32 Number = 0;
		FString SeenId; // 83.5: the device that actually answered (wildcard channels)
		double LastData = 0.0;
		WLAntParse::FSensorState Sensor;
	};

	struct FCommand
	{
		uint8 Channel = 0;
		TArray<uint8> Data;
	};

	static std::atomic<int32> GAntState(static_cast<int32>(WLAnt::EState::Off));
	static std::atomic<float> GWatts(0.f);
	static std::atomic<float> GCadence(0.f);
	static std::atomic<float> GHeartRate(0.f);
	static std::atomic<double> GPowerTime(0.0);
	static std::atomic<double> GCadenceTime(0.0);
	static std::atomic<double> GHeartTime(0.0);
	static FCriticalSection GAntLock; // device list, assignments, trans types (game thread and reader)
	static IOUSBHostDevice* GAntDevice = nil;
	static IOUSBHostInterface* GAntInterface = nil;
	static IOUSBHostPipe* GAntOut = nil;
	static IOUSBHostPipe* GAntIn = nil;
	static FRole GRoles[3];
	static TArray<uint8> GReadBuffer; // reader thread only
	static TArray<WLBle::FDevice> GDevices;
	static FString GAssignments[3];
	static TMap<FString, uint8> GTransTypes;
	static TQueue<FCommand, EQueueMode::Mpsc> GCommands;
	static std::atomic<bool> GPairing(false);
	static std::atomic<bool> bPlaceholder(false);
	static std::atomic<bool> bUserConfigPending(false);
	static double GStartTime = 0.0;
	static TArray<uint8> GUserConfig; // page 55 of the profile, sent once the FE-C channel is open
	static FCommand GLatestCommand[3]; // newest grade/ERG page per channel, kept until a channel is open
	static double GLastSent[3] = { 0.0, 0.0, 0.0 };
	static std::atomic<int32> GCalibration(0);
	static double GCalibrationTime = 0.0;
	static double GNextPlaceholderSwitch = 0.0;
	static bool bPlaceholderFec = true;

	static void SetState(WLAnt::EState State)
	{
		GAntState = static_cast<int32>(State);
	}

	static void Release()
	{
		for (IOUSBHostPipe** Pipe : { &GAntOut, &GAntIn })
		{
			[*Pipe release];
			*Pipe = nil;
		}
		[GAntInterface destroy];
		[GAntInterface release];
		GAntInterface = nil;
		[GAntDevice destroy];
		[GAntDevice release];
		GAntDevice = nil;
	}

	static bool SendBytes(uint8 Id, TConstArrayView<uint8> Data)
	{
		const TArray<uint8> Frame = WLAntParse::Frame(Id, Data);
		NSMutableData* Buffer = [NSMutableData dataWithBytes:Frame.GetData() length:Frame.Num()];
		NSError* Error = nil;
		return [GAntOut sendIORequestWithData:Buffer bytesTransferred:nullptr completionTimeout:1.0 error:&Error];
	}

	static bool SendRaw(uint8 Id, std::initializer_list<uint8> Data)
	{
		return SendBytes(Id, TConstArrayView<uint8>(Data.begin(), static_cast<int32>(Data.size())));
	}

	// Reads until a message with the id comes or Seconds pass; the stick may send others before it
	static bool Await(uint8 Id, double Seconds, WLAntParse::FMessage& Out)
	{
		const double End = FPlatformTime::Seconds() + Seconds;
		while (FPlatformTime::Seconds() < End)
		{
			NSMutableData* Buffer = [NSMutableData dataWithLength:64]; // one full-speed bulk packet
			NSUInteger Got = 0;
			NSError* Error = nil;
			if (![GAntIn sendIORequestWithData:Buffer bytesTransferred:&Got completionTimeout:0.5 error:&Error])
			{
				if (static_cast<IOReturn>(Error.code) != kIOReturnTimeout)
				{
					return false; // stalled or pulled out: no answer will come, do not spin until the deadline
				}
				continue;
			}
			if (Got > 0)
			{
				GReadBuffer.Append(static_cast<const uint8*>(Buffer.bytes), static_cast<int32>(Got));
				while (WLAntParse::Next(GReadBuffer, Out))
				{
					if (Out.Id == Id)
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	static bool AwaitResponse(uint8 ForMessage, double Seconds, WLAntParse::FMessage& Out)
	{
		const double End = FPlatformTime::Seconds() + Seconds;
		while (FPlatformTime::Seconds() < End)
		{
			if (!Await(WLAntParse::MsgResponse, End - FPlatformTime::Seconds(), Out))
			{
				return false;
			}
			if (Out.Data.Num() >= 3 && Out.Data[1] == ForMessage)
			{
				return Out.Data[2] == 0;
			}
		}
		return false;
	}

	// The registry entry of the stick (Product 0 = any known one) or of its interface 0 — of the same product,
	// so with two sticks plugged in the interface belongs to the device that was opened. The caller releases it.
	static io_service_t FindService(bool bInterface, uint16 Only = 0)
	{
		for (const uint16 Product : StickProducts)
		{
			if (Only != 0 && Product != Only)
			{
				continue;
			}
			CFMutableDictionaryRef Match = bInterface
				? [IOUSBHostInterface createMatchingDictionaryWithVendorID:@(DynastreamVendor) productID:@(Product) bcdDevice:nil
					interfaceNumber:@0 configurationValue:@1 interfaceClass:nil interfaceSubclass:nil interfaceProtocol:nil
					speed:nil productIDArray:nil]
				: [IOUSBHostDevice createMatchingDictionaryWithVendorID:@(DynastreamVendor) productID:@(Product) bcdDevice:nil
					deviceClass:nil deviceSubclass:nil deviceProtocol:nil speed:nil productIDArray:nil];
			// IOServiceGetMatchingService consumes the dictionary
			if (const io_service_t Service = IOServiceGetMatchingService(kIOMainPortDefault, Match))
			{
				return Service;
			}
		}
		return IO_OBJECT_NULL;
	}

	// Opens the registry entry as an IOUSBHost object of the class; the object takes its own reference, so ours is
	// released here either way. Busy when another program holds it (Scripts/ant_bridge.py over libusb).
	template <typename T>
	static T* Open(io_service_t Service, const TCHAR* What, uint16 Product, WLAnt::EState& Fail)
	{
		NSError* Error = nil;
		T* Object = [[T alloc] initWithIOService:Service options:IOUSBHostObjectInitOptionsNone queue:nil error:&Error
			interestHandler:nil];
		IOObjectRelease(Service);
		if (!Object)
		{
			const bool bBusy = static_cast<IOReturn>(Error.code) == kIOReturnExclusiveAccess;
			UE_LOG(LogTemp, Display, TEXT("WL ANT: %s 0x%04x %s (%s)"), What, Product, bBusy ? TEXT("busy") : TEXT("failed to open"),
				Error ? *FString(Error.localizedDescription) : TEXT("?"));
			Fail = bBusy ? WLAnt::EState::Busy : WLAnt::EState::Failed;
		}
		return Object;
	}

	static uint16 PeriodOf(uint8 Type)
	{
		switch (Type & 0x7F)
		{
		case WLAntParse::TypePower: return 8182;
		case WLAntParse::TypeFec: return 8192;
		case WLAntParse::TypeHeartRate: return 8070;
		case WLAntParse::TypeSpeedCadence: return 8086;
		case WLAntParse::TypeCadence: return 8102;
		default: return 8192;
		}
	}

	static uint8 ServicesOf(uint8 Type)
	{
		switch (Type & 0x7F)
		{
		case WLAntParse::TypeFec: return WLBle::ServiceFtms | WLBle::ServiceCyclingPower;
		case WLAntParse::TypePower: return WLBle::ServiceCyclingPower;
		case WLAntParse::TypeHeartRate: return WLBle::ServiceHeartRate;
		case WLAntParse::TypeSpeedCadence:
		case WLAntParse::TypeCadence: return WLBle::ServiceSpeedCadence;
		default: return 0;
		}
	}

	// What the network key file or the stick reported wrong; logged once
	static void RememberDevice(const WLAntParse::FChannelId& Id, const WLAntParse::FBroadcast& Broadcast)
	{
		const FString Key = WLAntParse::DeviceId(Id.Type, Id.Number);
		FScopeLock Lock(&GAntLock);
		GTransTypes.Add(Key, Id.TransType);
		WLBle::FDevice Device;
		Device.Id = Key;
		Device.Name = WLAnt::DeviceName(Id.Type, Id.Number); // the page renames by UI language
		Device.Rssi = Broadcast.bHasRssi ? Broadcast.Rssi : INDEX_NONE;
		Device.Services = ServicesOf(Id.Type);
		Device.LastSeen = FPlatformTime::Seconds();
		WLBle::AddOrUpdateDevice(GDevices, Device);
	}

	static uint8 TransmissionType(const FString& DeviceId, uint32 Number)
	{
		FScopeLock Lock(&GAntLock);
		if (const uint8* Known = GTransTypes.Find(DeviceId))
		{
			return *Known;
		}
		// 83.2: the 20 bit number's upper nibble sits in the transmission type; without a scan of this run
		// the low nibble has to be guessed, which is the one thing a restart cannot know
		return static_cast<uint8>((Number >> 16) << 4);
	}

	static void CloseChannel(uint8 Channel)
	{
		bool bWasOpen = false;
		{
			FScopeLock Lock(&GAntLock);
			bWasOpen = GRoles[Channel].bOpen;
			GRoles[Channel] = FRole();
		}
		if (bWasOpen)
		{
			SendRaw(WLAntParse::MsgCloseChannel, { Channel });
			UE_LOG(LogTemp, Display, TEXT("WL ANT: channel %d closed"), Channel);
		}
	}

	static void OpenChannel(uint8 Channel, uint8 Type, uint32 Number, const FString& DeviceId)
	{
		CloseChannel(Channel);
		const uint16 Period = PeriodOf(Type);
		const uint8 Trans = TransmissionType(DeviceId, Number);
		SendRaw(WLAntParse::MsgAssignChannel, { Channel, 0x00, 0x00 });
		SendRaw(WLAntParse::MsgSetChannelId, { Channel, static_cast<uint8>(Number & 0xFF),
			static_cast<uint8>((Number >> 8) & 0xFF), Type, Trans });
		SendRaw(WLAntParse::MsgSetChannelPeriod, { Channel, static_cast<uint8>(Period & 0xFF),
			static_cast<uint8>(Period >> 8) });
		SendRaw(WLAntParse::MsgSetChannelFrequency, { Channel, AntFrequency });
		SendRaw(WLAntParse::MsgSetChannelSearchTimeout, { Channel, 10 });
		SendRaw(WLAntParse::MsgOpenChannel, { Channel });
		{
			FScopeLock Lock(&GAntLock);
			GRoles[Channel] = FRole();
			GRoles[Channel].bOpen = true;
			if (Channel == 0)
			{
				GCalibration = 0;
			}
			GRoles[Channel].Type = Type;
			GRoles[Channel].Number = Number;
		}
		UE_LOG(LogTemp, Display, TEXT("WL ANT: channel open 0x%02X:%u as %d"), Type, Number, Channel);
		if (Channel == 0 && Type == WLAntParse::TypeFec)
		{
			bUserConfigPending = true; // some trainers only take ERG after page 55
		}
	}

	// One broadcast: counts into the role of its channel and remembers the sender for the device list
	static void HandleBroadcast(const WLAntParse::FBroadcast& Broadcast)
	{
		FScopeLock Lock(&GAntLock);
		if (Broadcast.bHasId)
		{
			RememberDevice(Broadcast.Id, Broadcast);
			if (Broadcast.Channel < 3 && GRoles[Broadcast.Channel].bOpen)
			{
				GRoles[Broadcast.Channel].SeenId = WLAntParse::DeviceId(Broadcast.Id.Type, Broadcast.Id.Number);
			}
		}
		if (Broadcast.Channel >= 3 || !GRoles[Broadcast.Channel].bOpen)
		{
			return;
		}
		FRole& Role = GRoles[Broadcast.Channel];
		int32 Calibration = 0;
		if (Broadcast.Channel == 0 && WLAntParse::CalibrationStatus(Role.Type, Broadcast.Page, Calibration))
		{
			GCalibration = Calibration; // 83.7: page 2 of the power channel is the calibration answer
		}
		const WLBleParse::FIndoorBike Data = WLAntParse::Decode(Role.Type, Broadcast.Page, Role.Sensor);
		const double Now = FPlatformTime::Seconds();
		if (Data.bHasWatts)
		{
			GWatts = Data.Watts;
			GPowerTime = Now;
			Role.LastData = Now;
		}
		if (Data.bHasCadence)
		{
			GCadence = Data.Cadence;
			GCadenceTime = Now;
			Role.LastData = Now;
		}
		if (Data.bHasHeartRate)
		{
			GHeartRate = Data.HeartRate;
			GHeartTime = Now;
			Role.LastData = Now;
		}
	}

	static void ReadAvailable(bool& bFatal)
	{
		NSMutableData* Buffer = [NSMutableData dataWithLength:64];
		NSUInteger Got = 0;
		NSError* Error = nil;
		if (![GAntIn sendIORequestWithData:Buffer bytesTransferred:&Got completionTimeout:0.2 error:&Error])
		{
			// A timeout is the normal idle case; anything else means the stick is gone
			bFatal = static_cast<IOReturn>(Error.code) != kIOReturnTimeout;
			return;
		}
		if (bFatal || Got == 0)
		{
			return;
		}
		GReadBuffer.Append(static_cast<const uint8*>(Buffer.bytes), static_cast<int32>(Got));
		WLAntParse::FMessage Message;
		while (WLAntParse::Next(GReadBuffer, Message))
		{
			if (Message.Id == WLAntParse::MsgResponse && Message.Data.Num() >= 3 && Message.Data[2] != 0)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL ANT: channel %d, message 0x%02X failed with 0x%02X"),
					Message.Data[0], Message.Data[1], Message.Data[2]);
			}
			WLAntParse::FBroadcast Broadcast;
			if (WLAntParse::Broadcast(Message, Broadcast))
			{
				HandleBroadcast(Broadcast);
			}
		}
	}

	static void ApplyAssignments()
	{
		FString Wanted[3];
		{
			FScopeLock Lock(&GAntLock);
			for (int32 i = 0; i < 3; ++i)
			{
				Wanted[i] = GAssignments[i];
			}
		}
		for (int32 Role = 0; Role < 3; ++Role)
		{
			uint8 Type = 0;
			uint32 Number = 0;
			if (WLAntParse::ParseDeviceId(Wanted[Role], Type, Number))
			{
				if (!GRoles[Role].bOpen || GRoles[Role].Type != Type || GRoles[Role].Number != Number)
				{
					OpenChannel(static_cast<uint8>(Role), Type, Number, Wanted[Role]);
				}
			}
			else if (GRoles[Role].bOpen && !bPlaceholder)
			{
				CloseChannel(static_cast<uint8>(Role));
			}
		}
	}

	static void ApplyPlaceholder()
	{
		// -wlant without a chosen device: search FE-C, after 5 s a power meter, plus heart rate and cadence
		if (!bPlaceholder)
		{
			return;
		}
		FString Chosen[3];
		{
			FScopeLock Lock(&GAntLock);
			for (int32 i = 0; i < 3; ++i)
			{
				Chosen[i] = GAssignments[i];
			}
		}
		const double Now = FPlatformTime::Seconds();
		if (Chosen[0].IsEmpty())
		{
			if (!GRoles[0].bOpen)
			{
				OpenChannel(0, bPlaceholderFec ? WLAntParse::TypeFec : WLAntParse::TypePower, 0, FString());
			}
			// A sleeping trainer sends nothing before it is pedalled: keep trying FE-C and the power meter
			if (GRoles[0].LastData == 0.0 && Now >= GNextPlaceholderSwitch)
			{
				bPlaceholderFec = !bPlaceholderFec;
				GNextPlaceholderSwitch = Now + (bPlaceholderFec ? PlaceholderRetrySeconds : PlaceholderPowerSeconds);
				OpenChannel(0, bPlaceholderFec ? WLAntParse::TypeFec : WLAntParse::TypePower, 0, FString());
			}
		}
		if (Chosen[1].IsEmpty() && !GRoles[1].bOpen)
		{
			OpenChannel(1, WLAntParse::TypeSpeedCadence, 0, FString()); // covers the cadence-only sensor too
		}
		if (Chosen[2].IsEmpty() && !GRoles[2].bOpen)
		{
			OpenChannel(2, WLAntParse::TypeHeartRate, 0, FString());
		}
	}

	static void ApplyCommands()
	{
		FCommand Command;
		while (GCommands.Dequeue(Command))
		{
			if (Command.Channel < 3)
			{
				GLatestCommand[Command.Channel] = MoveTemp(Command);
			}
		}
		const double Now = FPlatformTime::Seconds();
		TArray<uint8> UserConfig;
		{
			FScopeLock Lock(&GAntLock);
			UserConfig = GUserConfig;
		}
		for (uint8 Channel = 0; Channel < 3; ++Channel)
		{
			if (!GRoles[Channel].bOpen || Now - GLastSent[Channel] < ControlIntervalSeconds)
			{
				continue;
			}
			// Some trainers only take ERG after page 55, so it goes first (an FE-C page; a power meter
			// gets none)
			if (Channel == 0 && bUserConfigPending && UserConfig.Num() == 8 && GRoles[0].Type == WLAntParse::TypeFec)
			{
				uint8 Frame[9] = { 0 };
				Frame[0] = Channel;
				FMemory::Memcpy(Frame + 1, UserConfig.GetData(), 8);
				SendBytes(WLAntParse::MsgAcknowledged, TConstArrayView<uint8>(Frame, 9));
				bUserConfigPending = false;
				GLastSent[Channel] = Now;
				continue;
			}
			if (GLatestCommand[Channel].Data.IsEmpty())
			{
				continue;
			}
			// A power meter takes no FE-C control pages; only the calibration request goes to it too
			const bool bCalibration = GLatestCommand[Channel].Data[0] == 0x01;
			if (Channel == 0 && GRoles[0].Type != WLAntParse::TypeFec && !bCalibration)
			{
				GLatestCommand[Channel].Data.Reset();
				continue;
			}
			uint8 Frame[9] = { 0 };
			Frame[0] = Channel;
			const uint8 Page = GLatestCommand[Channel].Data[0];
			FMemory::Memcpy(Frame + 1, GLatestCommand[Channel].Data.GetData(), 8);
			SendBytes(WLAntParse::MsgAcknowledged, TConstArrayView<uint8>(Frame, 9));
			UE_LOG(LogTemp, Display, TEXT("WL ANT: fec %s"), Page == 0x33 ? TEXT("grade") : Page == 0x31 ? TEXT("erg")
				: Page == 0x01 ? TEXT("calibration") : TEXT("page"));
			GLatestCommand[Channel].Data.Reset();
			GLastSent[Channel] = Now;
		}
	}

	static void StartScan()
	{
		// 83.5: AN14 — the ride channels rest, channel 0 becomes the wildcard scan channel, then the
		// stick is asked for the open Rx scan mode
		for (uint8 Channel = 0; Channel < 3; ++Channel)
		{
			CloseChannel(Channel);
		}
		SendRaw(WLAntParse::MsgAssignChannel, { 0x00, 0x00, 0x00 });
		SendRaw(WLAntParse::MsgSetChannelId, { 0x00, 0x00, 0x00, 0x00, 0x00 });
		SendRaw(WLAntParse::MsgSetChannelPeriod, { 0x00, 0x00, 0x00 });
		SendRaw(WLAntParse::MsgSetChannelFrequency, { 0x00, AntFrequency });
		SendRaw(WLAntParse::MsgScanMode, { 0x00, 0x00 });
		UE_LOG(LogTemp, Display, TEXT("WL ANT: scan on"));
	}

	static void StopScan()
	{
		// The scan ends by closing channel 0, not by another 0x5B
		SendRaw(WLAntParse::MsgCloseChannel, { 0x00 });
		{
			FScopeLock Lock(&GAntLock);
			GRoles[0] = FRole();
		}
		UE_LOG(LogTemp, Display, TEXT("WL ANT: scan off"));
	}

	static void ApplyPairing()
	{
		// 83.5: scan while the device page is open, back to the ride channels afterwards
		static bool bScanning = false;
		const bool bWanted = GPairing;
		if (bWanted == bScanning)
		{
			return;
		}
		bScanning = bWanted;
		if (bWanted)
		{
			StartScan();
		}
		else
		{
			StopScan();
		}
	}

	static WLAnt::EState Probe()
	{
		const io_service_t DeviceService = FindService(false);
		if (DeviceService == IO_OBJECT_NULL)
		{
			UE_LOG(LogTemp, Display, TEXT("WL ANT: no stick"));
			return WLAnt::EState::NoStick;
		}
		WLAnt::EState Fail = WLAnt::EState::Failed;
		GAntDevice = Open<IOUSBHostDevice>(DeviceService, TEXT("stick"), 0, Fail);
		if (!GAntDevice)
		{
			return Fail;
		}
		const uint16 Product = GAntDevice.deviceDescriptor ? GAntDevice.deviceDescriptor->idProduct : 0; // little endian, as the Mac
		// Without a class driver nobody may have chosen the configuration yet: choose the only one then. Not when it
		// is set — that would tear down the interface, and with it whatever another program has open on it
		io_service_t InterfaceService = FindService(true, Product);
		NSError* Error = nil;
		if (InterfaceService == IO_OBJECT_NULL)
		{
			if (![GAntDevice configureWithValue:1 matchInterfaces:YES error:&Error])
			{
				UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x not configured (%s)"), Product, *FString(Error.localizedDescription));
				return WLAnt::EState::Failed;
			}
			// the interface appears in the registry a moment later
			for (int32 Try = 0; Try < 20 && InterfaceService == IO_OBJECT_NULL; ++Try)
			{
				FPlatformProcess::Sleep(0.05f);
				InterfaceService = FindService(true, Product);
			}
			if (InterfaceService == IO_OBJECT_NULL)
			{
				UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x shows no interface"), Product);
				return WLAnt::EState::Failed;
			}
		}
		GAntInterface = Open<IOUSBHostInterface>(InterfaceService, TEXT("stick interface"), Product, Fail);
		if (!GAntInterface)
		{
			return Fail;
		}
		GAntOut = [GAntInterface copyPipeWithAddress:0x01 error:&Error];
		GAntIn = [GAntInterface copyPipeWithAddress:0x81 error:&Error];
		if (!GAntOut || !GAntIn)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x without its bulk pipes (%s)"), Product,
				Error ? *FString(Error.localizedDescription) : TEXT("?"));
			return WLAnt::EState::Failed;
		}
		WLAntParse::FMessage Message;
		if (!SendRaw(WLAntParse::MsgReset, { 0x00 }) || !Await(WLAntParse::MsgStartup, 2.0, Message))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x did not answer the reset"), Product);
			return WLAnt::EState::Failed;
		}
		if (!SendRaw(WLAntParse::MsgRequest, { 0x00, WLAntParse::MsgCapabilities }) || !Await(WLAntParse::MsgCapabilities, 1.0, Message)
			|| Message.Data.Num() < 5)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x did not report its capabilities"), Product);
			return WLAnt::EState::Failed;
		}
		UE_LOG(LogTemp, Display, TEXT("WL ANT: stick found 0x%04x, %d channels, scan %s"), Product, Message.Data[0],
			(Message.Data[4] & WLAntParse::CapabilityScan) ? TEXT("yes") : TEXT("no"));
		TArray<uint8> Key;
		if (!WLAnt::LoadNetworkKey(Key))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL ANT: no network key in %s (16 hex digits)"),
				*(FPaths::ProjectSavedDir() / TEXT("ant_network_key")));
			return WLAnt::EState::NoKey;
		}
		uint8 KeyData[9] = { 0x00 };
		for (int32 i = 0; i < 8; ++i)
		{
			KeyData[i + 1] = Key[i];
		}
		if (!SendBytes(WLAntParse::MsgSetNetworkKey, KeyData) || !AwaitResponse(WLAntParse::MsgSetNetworkKey, 1.0, Message))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x did not take the network key"), Product);
			return WLAnt::EState::Failed;
		}
		// Channel id and RSSI with every broadcast, the device list needs both
		const TArray<uint8> Extended = WLAntParse::EnableExtendedMessages();
		if (!SendBytes(WLAntParse::MsgEnableExtended, Extended) || !AwaitResponse(WLAntParse::MsgEnableExtended, 1.0, Message))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x did not enable extended messages"), Product);
		}
		return WLAnt::EState::Ready;
	}

	class FAntThread final : public FRunnable
	{
	public:
		FAntThread()
		{
			Thread = FRunnableThread::Create(this, TEXT("WLAnt"), 0, TPri_Normal);
		}

		~FAntThread()
		{
			Shutdown();
		}

		void Shutdown()
		{
			bStop = true;
			if (Thread)
			{
				Thread->WaitForCompletion();
				delete Thread;
				Thread = nullptr;
			}
		}

		uint32 Run() override
		{
			@autoreleasepool
			{
				const WLAnt::EState Result = Probe();
				SetState(Result);
				if (Result != WLAnt::EState::Ready)
				{
					Release();
					return 0;
				}
				GStartTime = FPlatformTime::Seconds();
				GNextPlaceholderSwitch = GStartTime + PlaceholderPowerSeconds; // FE-C gets its 5 s first
				bool bWasPairing = false;
				while (!bStop)
				{
					// 83.5: the scan owns channel 0 while the device page is open, so the ride channels rest
					// and come back when the page closes
					const bool bPairing = GPairing;
					if (bPairing)
					{
						if (!bWasPairing)
						{
							for (uint8 Channel = 0; Channel < 3; ++Channel)
							{
								CloseChannel(Channel);
							}
						}
					}
					else
					{
						ApplyAssignments();
						ApplyPlaceholder();
					}
					bWasPairing = bPairing;
					ApplyPairing();
					ApplyCommands();
					bool bFatal = false;
					ReadAvailable(bFatal);
					if (bFatal)
					{
						UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick went away"));
						SetState(WLAnt::EState::NoStick);
						break;
					}
				}
				// Leave the trainer in flat simulation, not in the last ERG target
				if (GRoles[0].bOpen && GRoles[0].Type == WLAntParse::TypeFec)
				{
					uint8 Flat[9] = { 0 };
					const TArray<uint8> Page = WLAntParse::TrackResistance(0.0, 1.0);
					FMemory::Memcpy(Flat + 1, Page.GetData(), 8);
					SendBytes(WLAntParse::MsgAcknowledged, TConstArrayView<uint8>(Flat, 9));
				}
				for (uint8 Channel = 0; Channel < 3; ++Channel)
				{
					CloseChannel(Channel);
				}
				Release();
			}
			return 0;
		}

		void Stop() override { bStop = true; }

	private:
		FRunnableThread* Thread = nullptr;
		std::atomic<bool> bStop{ false };
	};

	static FAntThread* GAntThread = nullptr;
}

void WLAnt::Start()
{
	int32 Expected = static_cast<int32>(EState::Off);
	if (!GAntState.compare_exchange_strong(Expected, static_cast<int32>(EState::Searching)))
	{
		// A running stick stays; after "no stick", "failed" or a missing key the device page may try again
		const EState Current = GetState();
		if (Current == EState::Searching || Current == EState::Ready)
		{
			return;
		}
		Expected = static_cast<int32>(Current);
		if (!GAntState.compare_exchange_strong(Expected, static_cast<int32>(EState::Searching)))
		{
			return;
		}
	}
	if (GAntThread)
	{
		GAntThread->Shutdown(); // a thread that ended by itself (stick pulled) still has to go
		delete GAntThread;
		GAntThread = nullptr;
	}
	bPlaceholder = FParse::Param(FCommandLine::Get(), TEXT("wlant"));
	GReadBuffer.Reset();
	GCalibration = 0;
	GCalibrationTime = 0.0;
	GNextPlaceholderSwitch = 0.0;
	bPlaceholderFec = true;
	{
		FScopeLock Lock(&GAntLock);
		for (FRole& Role : GRoles)
		{
			Role = FRole();
		}
	}
	// stale readings and control pages of the last run must not leak into this one
	GWatts = 0.f;
	GCadence = 0.f;
	GHeartRate = 0.f;
	GPowerTime = 0.0;
	GCadenceTime = 0.0;
	GHeartTime = 0.0;
	{
		FCommand Stale;
		while (GCommands.Dequeue(Stale))
		{
		}
	}
	GAntThread = new FAntThread();
}

void WLAnt::Stop()
{
	if (GetState() == EState::Off)
	{
		return;
	}
	GPairing = false;
	if (GAntThread)
	{
		GAntThread->Shutdown();
		delete GAntThread;
		GAntThread = nullptr;
	}
	@autoreleasepool
	{
		Release();
	}
	SetState(EState::Off);
}

WLAnt::EState WLAnt::GetState()
{
	return static_cast<EState>(GAntState.load());
}

void WLAnt::Assign(WLBle::EChannel Channel, const FString& Id)
{
	FScopeLock Lock(&GAntLock);
	GAssignments[static_cast<int32>(Channel)] = Id == WLBle::OffDevice ? FString() : Id;
}

TArray<WLBle::FDevice> WLAnt::Devices()
{
	FScopeLock Lock(&GAntLock);
	return GDevices;
}

void WLAnt::SetPairing(bool bPairing)
{
	GPairing = bPairing;
}

void WLAnt::ForgetDevices()
{
	FScopeLock Lock(&GAntLock);
	GDevices.Reset();
	GTransTypes.Reset();
}

bool WLAnt::HasData()
{
	return FPlatformTime::Seconds() - GPowerTime < DataTimeoutSeconds;
}

float WLAnt::Watts()
{
	return GWatts;
}

float WLAnt::Cadence()
{
	return FPlatformTime::Seconds() - GCadenceTime < 3.0 ? GCadence.load() : 0.f;
}

float WLAnt::HeartRate()
{
	return FPlatformTime::Seconds() - GHeartTime < 5.0 ? GHeartRate.load() : 0.f;
}

bool WLAnt::IsConnected(WLBle::EChannel Channel)
{
	FScopeLock Lock(&GAntLock);
	const int32 Role = static_cast<int32>(Channel);
	return GRoles[Role].bOpen && FPlatformTime::Seconds() - GRoles[Role].LastData < DataTimeoutSeconds;
}

FString WLAnt::ConnectedName(WLBle::EChannel Channel)
{
	FString Id;
	{
		FScopeLock Lock(&GAntLock);
		const int32 Role = static_cast<int32>(Channel);
		Id = GRoles[Role].bOpen && GRoles[Role].LastData > 0.0 ? GRoles[Role].SeenId : GAssignments[Role];
		if (Id.IsEmpty())
		{
			return FString();
		}
		for (const WLBle::FDevice& Device : GDevices)
		{
			if (Device.Id == Id)
			{
				return Device.Name;
			}
		}
	}
	return Id;
}

bool WLAnt::ControlAvailable()
{
	FScopeLock Lock(&GAntLock);
	return GRoles[0].bOpen && GRoles[0].Type == WLAntParse::TypeFec;
}

void WLAnt::SetTrackResistance(double GradePercent, double GearFactor)
{
	GCommands.Enqueue({ 0, WLAntParse::TrackResistance(GradePercent, GearFactor) });
}

void WLAnt::SetTargetPower(double Watts)
{
	GCommands.Enqueue({ 0, WLAntParse::TargetPower(Watts) });
}

bool WLAnt::CalibrationAvailable()
{
	FScopeLock Lock(&GAntLock);
	return GRoles[0].bOpen && (GRoles[0].Type == WLAntParse::TypeFec || GRoles[0].Type == WLAntParse::TypePower);
}

void WLAnt::StartCalibration()
{
	if (!CalibrationAvailable())
	{
		return;
	}
	FScopeLock Lock(&GAntLock);
	const bool bFec = GRoles[0].Type == WLAntParse::TypeFec;
	GCalibration = 1;
	GCalibrationTime = FPlatformTime::Seconds();
	// FE-C: page 1 bit 7 = spindown; a power meter: page 1 with 0xAA = zero offset
	GCommands.Enqueue({ 0, bFec ? WLAntParse::CalibrationRequest(true) : WLAntParse::CalibrationStart() });
}

int32 WLAnt::CalibrationState()
{
	if (GCalibration == 1 && FPlatformTime::Seconds() - GCalibrationTime > 60.0)
	{
		GCalibration = 3; // a trainer that never answers must not say "läuft" forever
	}
	return GCalibration;
}

void WLAnt::SetUserConfiguration(double RiderKg, double BikeKg)
{
	{
		FScopeLock Lock(&GAntLock);
		GUserConfig = WLAntParse::UserConfiguration(RiderKg, BikeKg);
	}
	bUserConfigPending = true;
}
