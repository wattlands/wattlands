#pragma once

#include "CoreMinimal.h"

// 39.1: the four looks of the ride HUD. Colour, shape, type and a few layout values live in one table
// per style; the widget reads roles, never raw colours. The menu keeps its own light palette.
enum class EWlHudStyle : uint8
{
	Comic = 0,
	Classic = 1,
	Panorama = 2,
	Arcade = 3,
	Count = 4,
};

// 107.1: the 1 km profile sits this far above the bottom edge and the lap profile right on top of it. Low and
// slim on purpose: at their old height the two strips covered the wheels in every follow view.
inline constexpr float WlHudStripBottom = 12.f;

struct FWLHudStyle
{
	const TCHAR* Name;
	// Surfaces. Panel and PanelStrong carry the alpha the ride HUD draws with; they stay below opaque so the
	// road shows through (54.12). The buttons (Chip) are opaque: their label contrast is a fixed number.
	FLinearColor Panel;
	FLinearColor PanelStrong;
	FLinearColor Bar;    // strip behind the chips; alpha 0 = no strip at all
	FLinearColor Outline;
	float OutlineWidth;
	float Radius;
	float ChipRadius;
	float ShadowOffset;  // hard offset shadow (comic, arcade); 0 = none
	FLinearColor Shadow;
	float TiltDegrees;   // comic panels lean a little
	// Buttons: opaque, so the contrast of their label is a fixed number. Secondary keys (the workout panel)
	// stay without a chip and take the panel's Text as a wash instead - their label contrast is the panel's
	FLinearColor Chip;
	FLinearColor ChipHover;
	FLinearColor ChipOff;
	FLinearColor ChipText;
	// Text and status
	FLinearColor Text;
	FLinearColor Muted;
	FLinearColor Accent;     // large numbers, bars, route and rider markers
	FLinearColor AccentText; // small text in the accent (chat, notes); readable
	FLinearColor Good;
	FLinearColor Warn;
	FLinearColor Bad;
	// index 0 = freeride, 1..6 = power and heart zones (WLWorkout::Zone)
	FLinearColor Zone[7];
	// flat, rolling, steep, very steep
	FLinearColor Grade[4];
	// Type sizes in 1080p layout units
	int32 WattsSize;
	int32 ClockSize;
	int32 ValueSize;
	int32 SmallSize;
	int32 ComputerSize;
	// Layout
	float PowerWidth;
	float MapSize;
	float StripWidth;    // 0 = the strip spans the whole width (panorama ribbon)
	float ProfileHeight;
	float RouteHeight;
	bool bFullStrip;     // route ribbon across the bottom instead of a 600 wide strip above the chips
	bool bLabels;        // "nächste 1 km" and "Runde" above the strips
	bool bLight;         // light surface: world colours need darkening to stay readable
};

// Clamped access; the table lives in WLHudStyle.cpp
const FWLHudStyle& WlHudStyleFor(int32 Index);
const TCHAR* WlHudStyleName(int32 Index);

// WCAG contrast of two colors; FLinearColor already holds linear values, so the weights apply directly
float WlHudContrast(const FLinearColor& A, const FLinearColor& B);
