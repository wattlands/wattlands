#pragma once

#include "CoreMinimal.h"

// 83.1: ANT+ over a USB stick without the Python bridge (plan: docs/superpowers/plans/2026-11-12-ant-native.md).
// Like WLBle a namespace without UObject; the Mac implementation lives in Mac/WLAntMac.mm (IOUSBHost),
// other platforms get stubs and keep Scripts/ant_bridge.py. So far the stick is found, reset and asked
// for its capabilities; channels and data follow in 83.3.
namespace WLAnt
{
	enum class EState : uint8
	{
		Off,       // not started
		Searching, // the probe runs on its own thread
		NoStick,   // no ANT USB stick plugged in (or not on this platform)
		Busy,      // another program holds the stick, e.g. Scripts/ant_bridge.py
		Failed,    // found, but it did not answer as an ANT stick should
		Ready,
	};

	const TCHAR* StateName(EState State);

	// Looks for the stick on a thread of its own, the game thread does not wait; again only after Stop
	void Start();
	// Lets go of the stick; waits for a probe still running (at most a few seconds)
	void Stop();
	EState GetState();
}
