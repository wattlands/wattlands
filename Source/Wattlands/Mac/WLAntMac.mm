#include "WLAnt.h"
#include "WLAntParse.h"
#include "Async/Async.h"
#include "Mac/MacSystemIncludes.h" // Carbon also has an FVector, the macro works around the conflict
#include "Apple/PreAppleSystemHeaders.h"
#import <IOUSBHost/IOUSBHost.h>
#include "Apple/PostAppleSystemHeaders.h"

#include <atomic>

// 83.1: the ANT USB stick over IOUSBHost — no driver, no libusb. No ARC, as in Mac/WLBleMac.mm: the objects
// are destroyed and released by hand. The probe holds GAntLock for its whole run, so Stop waits for it.
// ponytail: Stop can block the game thread for the probe's timeouts (up to about 7 s, only with a stick that
// does not answer); a cancel flag between the reads when 83.3 keeps the stick open for the ride.
static std::atomic<int32> GAntState(static_cast<int32>(WLAnt::EState::Off));
static FCriticalSection GAntLock;
static IOUSBHostDevice* GAntDevice = nil;
static IOUSBHostInterface* GAntInterface = nil;
static IOUSBHostPipe* GAntOut = nil;
static IOUSBHostPipe* GAntIn = nil;

static constexpr uint16 DynastreamVendor = 0x0FCF;
static constexpr uint16 StickProducts[] = { 0x1008, 0x1009 }; // ANTUSB2, ANTUSB-m (the old 0x1004 has a serial chip)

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

static bool Send(uint8 Id, TConstArrayView<uint8> Data)
{
	const TArray<uint8> Frame = WLAntParse::Frame(Id, Data);
	NSMutableData* Buffer = [NSMutableData dataWithBytes:Frame.GetData() length:Frame.Num()];
	NSError* Error = nil;
	return [GAntOut sendIORequestWithData:Buffer bytesTransferred:nullptr completionTimeout:1.0 error:&Error];
}

// Reads until a message with the id comes or Seconds pass; the stick may send others before it
static bool Await(uint8 Id, double Seconds, WLAntParse::FMessage& Out)
{
	TArray<uint8> Bytes;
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
			Bytes.Append(static_cast<const uint8*>(Buffer.bytes), static_cast<int32>(Got));
			while (WLAntParse::Next(Bytes, Out))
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
	const uint8 Zero[] = { 0x00 };
	if (!Send(WLAntParse::MsgReset, Zero) || !Await(WLAntParse::MsgStartup, 2.0, Message))
	{
		UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x did not answer the reset"), Product);
		return WLAnt::EState::Failed;
	}
	const uint8 Request[] = { 0x00, WLAntParse::MsgCapabilities };
	if (!Send(WLAntParse::MsgRequest, Request) || !Await(WLAntParse::MsgCapabilities, 1.0, Message) || Message.Data.Num() < 5)
	{
		UE_LOG(LogTemp, Warning, TEXT("WL ANT: stick 0x%04x did not report its capabilities"), Product);
		return WLAnt::EState::Failed;
	}
	UE_LOG(LogTemp, Display, TEXT("WL ANT: stick found 0x%04x, %d channels, scan %s"), Product, Message.Data[0],
		(Message.Data[4] & WLAntParse::CapabilityScan) ? TEXT("yes") : TEXT("no"));
	return WLAnt::EState::Ready;
}

void WLAnt::Start()
{
	int32 Expected = static_cast<int32>(EState::Off);
	if (!GAntState.compare_exchange_strong(Expected, static_cast<int32>(EState::Searching)))
	{
		return;
	}
	Async(EAsyncExecution::Thread, []
	{
		FScopeLock Guard(&GAntLock);
		if (GetState() != EState::Searching)
		{
			return; // Stop came first
		}
		@autoreleasepool
		{
			const EState Result = Probe();
			if (Result != EState::Ready)
			{
				Release();
			}
			SetState(Result);
		}
	});
}

void WLAnt::Stop()
{
	FScopeLock Guard(&GAntLock);
	if (GetState() == EState::Off)
	{
		return;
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
