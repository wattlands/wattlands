#pragma once

#include "CoreMinimal.h"
#include "Misc/App.h"
#include <atomic>
#include <thread>
#include <vector>

// 106.20: runs Body(Index) for every Index in [0, Count) on one worker per core (at most 16); the calling thread
// takes part. The task graph of the game only has four worker threads, and ParallelFor goes through it.
template <typename BodyType>
void WLParallelFor(int32 Count, BodyType&& Body)
{
	if (Count <= 0)
	{
		return;
	}
	// ponytail: fresh threads per call, a shared pool if this moves into a loop (detail switch)
	int32 NumThreads = FMath::Clamp(FPlatformMisc::NumberOfCores(), 1, 16);
	if (!FApp::ShouldUseThreadingForPerformance())
	{
		NumThreads = 1;
	}
	NumThreads = FMath::Min(NumThreads, Count);
	if (NumThreads <= 1)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Body(Index);
		}
		return;
	}
	std::atomic<int32> Next{ 0 };
	auto Worker = [&]()
	{
		for (;;)
		{
			const int32 Index = Next.fetch_add(1, std::memory_order_relaxed);
			if (Index >= Count)
			{
				break;
			}
			Body(Index);
		}
	};
	std::vector<std::thread> Threads;
	Threads.reserve(NumThreads - 1);
	for (int32 T = 1; T < NumThreads; ++T)
	{
		Threads.emplace_back(Worker);
	}
	Worker();
	for (std::thread& Thread : Threads)
	{
		Thread.join();
	}
}
