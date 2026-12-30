#include "CoreMinimal.h"
#include "HAL/LowLevelMemTracker.h"
#include "Misc/CommandLine.h"
#include "Trace/Trace.h"

#if PLATFORM_MAC && IS_MONOLITHIC && ENABLE_LOW_LEVEL_MEM_TRACKER
#include "Mac/MacSystemIncludes.h" // Carbon also has an FVector, the macro works around the conflict

// 27.12.2026: one to three starts in forty of the packaged app crashed (1.3 too). The engine (5.8 and 5.9) switches its memory tracker
// off on the game thread while the main thread may sit inside one of the tracker's scopes in AppKit; leaving that scope finds
// its state gone (FLLMTracker::PopTag). Here it goes off before the game thread exists: that one starts in
// applicationDidFinishLaunching, this runs one notification earlier. The engine's own call then finds it off and returns.
// Side effects in the packaged app: -LLM, -LLMCSV and -trace=memtag do nothing, CSV captures carry no command line.
// ponytail: a framework thread allocating in this very moment could still hit it (never seen); all of it goes when the engine
// fixes the race or the package becomes a Shipping build, which has no tracker
__attribute__((constructor)) static void WLStopMemTrackerBeforeGameThread()
{
	@autoreleasepool
	{
		[[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationWillFinishLaunchingNotification object:nil queue:nil usingBlock:^(NSNotification*)
		{
			// The tracker writes into the CSV profiler, whose constructor wants a command line; the engine sets the real one later
			FCommandLine::Set(TEXT(""));
			// Every trace channel counts as on until the engine sets tracing up, and an active MemTag channel would keep the tracker on
			UE::Trace::ToggleChannel(TEXT("MemTag"), false);
			FLowLevelMemTracker::Get().ProcessCommandLine(TEXT(""));
			FCommandLine::Reset();
			UE_LOG(LogTemp, Display, TEXT("WL start: memory tracker %s"), FLowLevelMemTracker::IsEnabled() ? TEXT("STILL ON") : TEXT("off"));
		}];
	}
}
#endif
