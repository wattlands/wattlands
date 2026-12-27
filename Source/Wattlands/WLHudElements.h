#pragma once

#include "CoreMinimal.h"

// 50.1: the ride HUD is made of switchable elements, and every ride mode shows its own set. A mask is
// one bit per element in a uint16 (14 elements do not fit in a byte); the profile stores one mask per
// mode. Pure logic, no render code.
enum class EWLHudElement : uint8
{
	Power,        // power panel with W, W/kg, cadence and the level line
	Segment,      // segment timer
	Computer,     // speed, distance, elevation, grade and time
	Profile1Km,   // elevation profile of the next kilometre
	RouteProfile, // elevation profile of the whole lap
	MapTitle,     // map with the world name
	Riders,       // list of the nearby riders
	Pulse,        // heart rate panel and the pulse line
	Workout,      // workout panel with the targets
	Chat,         // lines of the other riders
	Chips,        // ride bar with the click chips
	Junction,     // junction arrows
	Race,         // race line and the results list
	Message,      // messages (workout change, level-up, ...)
	Count
};

// The five ride modes of the HUD page. The mode comes from what is running, not from a profile value
enum class EWLHudMode : uint8 { Free, Workout, FtpTest, Race, Group, Count };

namespace WLHudElements
{
	constexpr int32 NumElements = int32(EWLHudElement::Count);
	constexpr int32 NumModes = int32(EWLHudMode::Count);

	constexpr uint16 Bit(EWLHudElement Element) { return uint16(1u << uint8(Element)); }
	// Everything on: one bit per element
	constexpr uint16 All = uint16((1u << NumElements) - 1u);

	// The standard set per mode: free ride everything, a workout without race line and rider list, the
	// FTP test like a workout, a race without the workout panel, a group ride with neither of the two
	constexpr uint16 DefaultMask(EWLHudMode Mode)
	{
		return Mode == EWLHudMode::Free ? All
			: Mode == EWLHudMode::Race ? uint16(All & ~Bit(EWLHudElement::Workout))
			: Mode == EWLHudMode::Group ? uint16(All & ~Bit(EWLHudElement::Workout) & ~Bit(EWLHudElement::Race))
			: uint16(All & ~Bit(EWLHudElement::Race) & ~Bit(EWLHudElement::Riders));
	}

	constexpr bool Shows(uint16 Mask, EWLHudElement Element) { return (Mask & Bit(Element)) != 0; }
	constexpr uint16 Toggle(uint16 Mask, EWLHudElement Element) { return uint16(Mask ^ Bit(Element)); }
	// Drop unknown bits (a hand-edited ini, a mask from a later version)
	constexpr uint16 Clean(uint16 Mask) { return uint16(Mask & All); }
	// Nothing switched on: the ride layer hides as a whole, its click areas with it (50.3)
	constexpr bool AnyShown(uint16 Mask) { return Clean(Mask) != 0; }

	// Row labels of the HUD page, German like the rest of the UI; translate where they are drawn
	// (WLSettings::T), as with WLLife::Name
	inline const TCHAR* Name(EWLHudElement Element)
	{
		switch (Element)
		{
		case EWLHudElement::Power: return TEXT("Leistung");
		case EWLHudElement::Segment: return TEXT("Segment");
		case EWLHudElement::Computer: return TEXT("Computer");
		case EWLHudElement::Profile1Km: return TEXT("1-km-Profil");
		case EWLHudElement::RouteProfile: return TEXT("Rundenprofil");
		case EWLHudElement::MapTitle: return TEXT("Karte und Weltname");
		case EWLHudElement::Riders: return TEXT("Fahrerliste");
		case EWLHudElement::Pulse: return TEXT("Puls");
		case EWLHudElement::Workout: return TEXT("Workout");
		case EWLHudElement::Chat: return TEXT("Chat");
		case EWLHudElement::Chips: return TEXT("Fahrleiste");
		case EWLHudElement::Junction: return TEXT("Abzweigung");
		case EWLHudElement::Race: return TEXT("Rennen");
		case EWLHudElement::Message: return TEXT("Meldung");
		default: return TEXT("");
		}
	}
	inline const TCHAR* ModeName(EWLHudMode Mode)
	{
		switch (Mode)
		{
		case EWLHudMode::Free: return TEXT("Freie Fahrt");
		case EWLHudMode::Workout: return TEXT("Workout");
		case EWLHudMode::FtpTest: return TEXT("FTP-Test");
		case EWLHudMode::Race: return TEXT("Rennen");
		case EWLHudMode::Group: return TEXT("Gruppenfahrt");
		default: return TEXT("");
		}
	}

	// Mode of the ride. The FTP test runs as measured and is a mode of its own; a race wins over a
	// running workout (the race line would otherwise sit under the workout panel), the group ride comes
	// last because its bots can ride next to any free ride. Pure, so the test can check it
	constexpr EWLHudMode ModeFor(bool bWorkout, bool bFtpTest, bool bRacing, bool bGroup)
	{
		return bFtpTest ? EWLHudMode::FtpTest
			: bRacing ? EWLHudMode::Race
			: bWorkout ? EWLHudMode::Workout
			: bGroup ? EWLHudMode::Group
			: EWLHudMode::Free;
	}

	// -wlhud=0/1/2 stays the abbreviation of the old "Alles / Schlank / Aus": 0 = every element in
	// every mode, 1 = the standard set of each mode. 2 ("off") is only the main switch and leaves the
	// chosen elements alone, as unknown values do; the HUD stays hidden through HudMode
	inline void ApplyAbbreviation(int32 Abbreviation, uint16 Masks[NumModes])
	{
		if (Abbreviation != 0 && Abbreviation != 1)
		{
			return;
		}
		for (int32 Mode = 0; Mode < NumModes; ++Mode)
		{
			Masks[Mode] = Abbreviation == 0 ? All : DefaultMask(EWLHudMode(Mode));
		}
	}
}
