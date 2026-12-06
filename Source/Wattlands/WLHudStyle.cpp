#include "WLHudStyle.h"

namespace
{
	// sRGB hex as written in the draft documents
	FLinearColor Rgb(uint32 Hex)
	{
		return FLinearColor(FColor((Hex >> 16) & 0xff, (Hex >> 8) & 0xff, Hex & 0xff));
	}

	FLinearColor Rgba(uint32 Hex, float Alpha)
	{
		FLinearColor Color = Rgb(Hex);
		Color.A = Alpha;
		return Color;
	}

	// 39.1: Comic — paper stickers, thick ink, hard shadow, a little lean
	FWLHudStyle MakeComic()
	{
		FWLHudStyle S{};
		S.Name = TEXT("Comic");
		S.Panel = Rgba(0xfff3dc, 0.88f);
		S.PanelStrong = Rgba(0xfff3dc, 0.9f);
		S.Bar = FLinearColor::Transparent;
		S.Outline = Rgb(0x16130f);
		S.OutlineWidth = 3.f;
		S.Radius = 9.f;
		S.ChipRadius = 8.f;
		S.ShadowOffset = 5.f;
		S.Shadow = Rgb(0x16130f);
		S.TiltDegrees = -1.5f;
		S.Chip = Rgb(0xffc93c);
		S.ChipHover = Rgb(0xffe07a);
		S.ChipOff = Rgb(0xe6d9c2);
		S.ChipText = Rgb(0x16130f);
		S.Text = Rgb(0x16130f);
		S.Muted = Rgb(0x5b5346);
		S.Accent = Rgb(0xe8452c);
		S.AccentText = Rgb(0xb3261e);
		S.Good = Rgb(0x15803d);
		S.Warn = Rgb(0x96600a);
		S.Bad = Rgb(0xb91c1c);
		S.Zone[0] = Rgb(0x8a8a8a);
		S.Zone[1] = Rgb(0x6b7280);
		S.Zone[2] = Rgb(0x1d4ed8);
		S.Zone[3] = Rgb(0x15803d);
		S.Zone[4] = Rgb(0x96600a);
		S.Zone[5] = Rgb(0xa34a00);
		S.Zone[6] = Rgb(0xb91c1c);
		S.Grade[0] = Rgb(0x15803d);
		S.Grade[1] = Rgb(0x96600a);
		S.Grade[2] = Rgb(0xc2410c);
		S.Grade[3] = Rgb(0xb91c1c);
		S.WattsSize = 46;
		S.ClockSize = 32;
		S.ValueSize = 16;
		S.SmallSize = 14;
		S.ComputerSize = 22;
		S.PowerWidth = 360.f;
		S.MapSize = 210.f;
		S.StripWidth = 600.f;
		S.ProfileHeight = 120.f;
		S.RouteHeight = 64.f;
		S.bLabels = true;
		S.bLight = true;
		return S;
	}

	// 39.1: Classic — dark tiles, one orange accent; the safe default, close to the HUD before the styles
	FWLHudStyle MakeClassic()
	{
		FWLHudStyle S{};
		S.Name = TEXT("Klassik");
		S.Panel = Rgba(0x121316, 0.68f);
		S.PanelStrong = Rgba(0x121316, 0.78f);
		S.Bar = Rgba(0x000000, 0.38f);
		S.Outline = Rgba(0xffffff, 0.16f);
		S.OutlineWidth = 1.f;
		S.Radius = 10.f;
		S.ChipRadius = 14.f;
		S.ShadowOffset = 0.f;
		S.Shadow = FLinearColor::Transparent;
		S.TiltDegrees = 0.f;
		S.Chip = Rgb(0x16171b);
		S.ChipHover = Rgb(0x2a2c33);
		S.ChipOff = Rgb(0x101114);
		S.ChipText = Rgb(0xffffff);
		S.Text = Rgb(0xffffff);
		S.Muted = Rgb(0xb9c0ca);
		S.Accent = Rgb(0xff6a00);
		S.AccentText = Rgb(0xff8a3d);
		S.Good = Rgb(0x89e095);
		S.Warn = Rgb(0xf9e95c);
		S.Bad = Rgb(0xf66f5c);
		S.Zone[0] = Rgb(0xaaaaaa);
		S.Zone[1] = Rgb(0xcccccc);
		S.Zone[2] = Rgb(0x7bbbf9);
		S.Zone[3] = Rgb(0x89e095);
		S.Zone[4] = Rgb(0xf9e95c);
		S.Zone[5] = Rgb(0xffbb5c);
		S.Zone[6] = Rgb(0xf66f5c);
		S.Grade[0] = Rgb(0x89e095);
		S.Grade[1] = Rgb(0xf9e95c);
		S.Grade[2] = Rgb(0xffbb5c);
		S.Grade[3] = Rgb(0xf66f5c);
		S.WattsSize = 40;
		S.ClockSize = 30;
		S.ValueSize = 15;
		S.SmallSize = 13;
		S.ComputerSize = 20;
		S.PowerWidth = 300.f;
		S.MapSize = 260.f;
		S.StripWidth = 600.f;
		S.ProfileHeight = 110.f;
		S.RouteHeight = 60.f;
		S.bLabels = true;
		S.bLight = false;
		return S;
	}

	// 39.1: Panorama — the picture is the star: black pills, huge numbers, a ribbon across the bottom
	FWLHudStyle MakePanorama()
	{
		FWLHudStyle S{};
		S.Name = TEXT("Panorama");
		S.Panel = Rgba(0x000000, 0.7f);
		S.PanelStrong = Rgba(0x000000, 0.8f);
		S.Bar = FLinearColor::Transparent;
		S.Outline = FLinearColor::Transparent;
		S.OutlineWidth = 0.f;
		S.Radius = 14.f;
		S.ChipRadius = 999.f;
		S.ShadowOffset = 0.f;
		S.Shadow = FLinearColor::Transparent;
		S.TiltDegrees = 0.f;
		S.Chip = Rgb(0x0c0d10);
		S.ChipHover = Rgb(0x1e2026);
		S.ChipOff = Rgb(0x08090b);
		S.ChipText = Rgb(0xffffff);
		S.Text = Rgb(0xffffff);
		S.Muted = Rgb(0xc9cdd4);
		S.Accent = Rgb(0xffe23a);
		S.AccentText = Rgb(0xffe23a);
		S.Good = Rgb(0xc8f53c);
		S.Warn = Rgb(0xffe23a);
		S.Bad = Rgb(0xff6b57);
		S.Zone[0] = Rgb(0x8c8f96);
		S.Zone[1] = Rgb(0xc9cdd4);
		S.Zone[2] = Rgb(0x79b8ff);
		S.Zone[3] = Rgb(0xc8f53c);
		S.Zone[4] = Rgb(0xffe23a);
		S.Zone[5] = Rgb(0xff9e2c);
		S.Zone[6] = Rgb(0xff6b57);
		S.Grade[0] = Rgb(0xc8f53c);
		S.Grade[1] = Rgb(0xffe23a);
		S.Grade[2] = Rgb(0xff9e2c);
		S.Grade[3] = Rgb(0xff6b57);
		S.WattsSize = 56;
		S.ClockSize = 36;
		S.ValueSize = 18;
		S.SmallSize = 12;
		S.ComputerSize = 22;
		S.PowerWidth = 320.f;
		S.MapSize = 220.f;
		S.StripWidth = 600.f;
		S.ProfileHeight = 74.f;
		S.RouteHeight = 48.f;
		S.bFullStrip = true;
		S.bLabels = false;
		S.bLight = false;
		return S;
	}

	// 39.1: Arcade — bright blue cards, white and yellow, printed shadows
	FWLHudStyle MakeArcade()
	{
		FWLHudStyle S{};
		S.Name = TEXT("Arcade");
		S.Panel = Rgba(0x0a6fa8, 0.8f);
		S.PanelStrong = Rgba(0x085c8c, 0.84f);
		S.Bar = FLinearColor::Transparent;
		S.Outline = Rgba(0xffffff, 0.25f);
		S.OutlineWidth = 1.f;
		S.Radius = 6.f;
		S.ChipRadius = 6.f;
		S.ShadowOffset = 3.f;
		S.Shadow = Rgba(0x061a2a, 0.55f);
		S.TiltDegrees = 0.f;
		S.Chip = Rgb(0xffffff);
		S.ChipHover = Rgb(0xffd400);
		S.ChipOff = Rgb(0xd7e6ee);
		S.ChipText = Rgb(0x0b2239);
		S.Text = Rgb(0xffffff);
		S.Muted = Rgb(0xe4f4ff);
		S.Accent = Rgb(0xffd400);
		S.AccentText = Rgb(0xfff3b0);
		S.Good = Rgb(0xc9ffd6);
		S.Warn = Rgb(0xfff3b0);
		S.Bad = Rgb(0xffe5e0);
		S.Zone[0] = Rgb(0xc3cdd4);
		S.Zone[1] = Rgb(0xd9e2e8);
		S.Zone[2] = Rgb(0xcfefff);
		S.Zone[3] = Rgb(0xc9ffd6);
		S.Zone[4] = Rgb(0xfff3b0);
		S.Zone[5] = Rgb(0xffe0c2);
		S.Zone[6] = Rgb(0xffe5e0);
		S.Grade[0] = Rgb(0xc9ffd6);
		S.Grade[1] = Rgb(0xfff3b0);
		S.Grade[2] = Rgb(0xffe0c2);
		S.Grade[3] = Rgb(0xffe5e0);
		S.WattsSize = 42;
		S.ClockSize = 32;
		S.ValueSize = 16;
		S.SmallSize = 12;
		S.ComputerSize = 20;
		S.PowerWidth = 340.f;
		S.MapSize = 240.f;
		S.StripWidth = 600.f;
		S.ProfileHeight = 100.f;
		S.RouteHeight = 56.f;
		S.bLabels = true;
		S.bLight = false;
		return S;
	}

	// WCAG relative luminance: the colors are already linear (FLinearColor from FColor), so only the
	// channel weights are missing; converting to sRGB again would count the curve twice
	float Luminance(const FLinearColor& Color)
	{
		return 0.2126f * FMath::Clamp(Color.R, 0.f, 1.f) + 0.7152f * FMath::Clamp(Color.G, 0.f, 1.f)
			+ 0.0722f * FMath::Clamp(Color.B, 0.f, 1.f);
	}
}

const FWLHudStyle& WlHudStyleFor(int32 Index)
{
	static const FWLHudStyle Styles[] = { MakeComic(), MakeClassic(), MakePanorama(), MakeArcade() };
	return Styles[FMath::Clamp(Index, 0, UE_ARRAY_COUNT(Styles) - 1)];
}

const TCHAR* WlHudStyleName(int32 Index)
{
	return WlHudStyleFor(Index).Name;
}

float WlHudContrast(const FLinearColor& A, const FLinearColor& B)
{
	const float LA = Luminance(A);
	const float LB = Luminance(B);
	return (FMath::Max(LA, LB) + 0.05f) / (FMath::Min(LA, LB) + 0.05f);
}
