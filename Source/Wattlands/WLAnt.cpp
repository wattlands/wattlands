#include "WLAnt.h"

const TCHAR* WLAnt::StateName(EState State)
{
	switch (State)
	{
	case EState::Off: return TEXT("off");
	case EState::Searching: return TEXT("searching");
	case EState::NoStick: return TEXT("no stick");
	case EState::Busy: return TEXT("stick busy");
	case EState::Failed: return TEXT("stick failed");
	case EState::Ready: return TEXT("ready");
	}
	return TEXT("?");
}

#if !PLATFORM_MAC

// Windows and Linux: no native ANT yet, Scripts/ant_bridge.py stays the way there (decision of 12.11.2026)
void WLAnt::Start() {}
void WLAnt::Stop() {}
WLAnt::EState WLAnt::GetState() { return EState::NoStick; }

#endif
