#include "WLHudWidget.h"
#include "WLHud.h"
#include "WLBike.h"
#include "WLBle.h"
#include "WLAnt.h"
#include "WLDetail.h"
#include "WLDevCycle.h"
#include "WLNet.h"
#include "WLRoad.h"
#include "WLPowerSource.h"
#include "WLProfile.h"
#include "WLRace.h"
#include "WLSettings.h"
#include "WLWeather.h"
#include "WLWorlds.h"
#include "WLWorldStore.h"
#include "WLContentStore.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/SplineComponent.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Kismet/GameplayStatics.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

using WLSettings::T; // UI texts in the configured language (keys = German)

namespace
{
	const FLinearColor Grey(FColor(200, 200, 200)); // sRGB as before in the canvas HUD
	// Menu (22.1): light page with white cards and one accent per step; FColor converts the sRGB values to
	// the linear colors Slate draws with
	const FLinearColor Paper = FLinearColor(FColor(0xf2, 0xf6, 0xff));     // the page tint
	const FLinearColor PaperTop = FLinearColor(FColor(0xfb, 0xfd, 0xff));  // top of the page gradient
	const FLinearColor Card = FLinearColor(FColor::White);
	const FLinearColor Surface2 = FLinearColor(FColor(0xf7, 0xf9, 0xff));  // inputs and tiles
	const FLinearColor Surface3 = FLinearColor(FColor(0xea, 0xf0, 0xfc));  // neutral badges
	const FLinearColor Ink = FLinearColor(FColor(0x14, 0x21, 0x3a));       // headlines and rows
	const FLinearColor Muted = FLinearColor(FColor(0x55, 0x67, 0x83));     // lead and notes, 5.5:1 on paper
	const FLinearColor Muted2 = FLinearColor(FColor(0x7c, 0x8d, 0xa8));    // meta and disabled steps
	const FLinearColor Off = FLinearColor(FColor(0x9a, 0xa5, 0xb8));       // disabled rows
	const FLinearColor Hairline = FLinearColor(FColor(0xe0, 0xe7, 0xf5));  // card outlines
	// Accents of the draft: violet for the brand and steps, cyan/mint/lime per area, pink for the strip
	const FLinearColor Lime = FLinearColor(FColor(0x79, 0xd4, 0x14));
	const FLinearColor Violet = FLinearColor(FColor(0x7b, 0x5c, 0xff));
	const FLinearColor VioletInk = FLinearColor(FColor(0x5b, 0x3c, 0xd6)); // eyebrow: 11 px needs 4.5:1
	const FLinearColor Cyan = FLinearColor(FColor(0x0f, 0xb4, 0xd4));
	const FLinearColor Mint = FLinearColor(FColor(0x0f, 0xbf, 0x8b));
	const FLinearColor Coral = FLinearColor(FColor(0xff, 0x64, 0x46)); // mode cards (24.3), from the draft
	const FLinearColor Sun = FLinearColor(FColor(0xff, 0xab, 0x00));
	const FLinearColor MintInk = FLinearColor(FColor(0x08, 0x7a, 0x59));  // number on the pale mint badge
	const FLinearColor Pink = FLinearColor(FColor(0xff, 0x4f, 0x9a));
	const FLinearColor CoralInk = FLinearColor(FColor(0xc2, 0x33, 0x1a)); // 11 px badge text needs 4.5:1

	// One type scale for every menu page: brand, headline, lead, row, tab and small print
	constexpr int32 FontBrand = 18;
	constexpr int32 FontTitle = 34;
	constexpr int32 FontLead = 15;
	constexpr int32 FontRow = 17;
	constexpr int32 FontTab = 14;
	constexpr int32 FontSmall = 13;

	// The four wizard steps of the draft; 0 on pages that are not part of it (settings, summary, rides)
	enum EWizardStep : int32 { StepNone = 0, StepDevices = 1, StepMode = 2, StepWorld = 3, StepRoute = 4 };
	const TCHAR* const WizardStepName[] = { TEXT("Geräte"), TEXT("Modus"), TEXT("Welt"), TEXT("Streckenwahl") };

	// One accent per area, taken from the draft palette instead of the old dark menu colors
	FLinearColor AccentFor(AWLHud::EMenu Page)
	{
		switch (Page)
		{
		case AWLHud::EMenu::Worlds: return Cyan;
		case AWLHud::EMenu::History: return Mint;
		case AWLHud::EMenu::Summary: return Lime;
		default: return Violet;
		}
	}

	// Accent of a mode card (24.3), same five colors as the draft
	FLinearColor ModeAccent(int32 Mode)
	{
		static const FLinearColor Colors[] = { Lime, Cyan, Coral, Violet, Sun };
		return Colors[FMath::Clamp(Mode, 0, UE_ARRAY_COUNT(Colors) - 1)];
	}

	// Accent of a workout category (24.9): the draft's palette plus three tones, so the ten differ; the last
	// one is the crimson of "Heart Rate" (115.1). 48.2: a further tag wraps around instead of wearing the last colour again
	FLinearColor CategoryAccent(int32 Category)
	{
		static const FLinearColor Colors[] = { Lime, Cyan, Sun, Pink, Coral, Violet, Mint,
			FLinearColor(FColor(0xff, 0x8a, 0x00)), FLinearColor(FColor(0x0f, 0x7a, 0xd4)), FLinearColor(FColor(0xd6, 0x2a, 0x4f)) };
		return Colors[Category % UE_ARRAY_COUNT(Colors)];
	}

	// Grade color: green flat, red steep (39.1: the four steps of the active style)
	FLinearColor GradeColor(const FWLHudStyle& S, float Grade)
	{
		return Grade < 2.f ? S.Grade[0] : Grade < 5.f ? S.Grade[1] : Grade < 8.f ? S.Grade[2] : S.Grade[3];
	}

	// 39.1: power zone in the style's palette; index 0 = freeride
	FLinearColor ZoneColor(const FWLHudStyle& S, int32 Zone)
	{
		return S.Zone[FMath::Clamp(Zone, 0, 6)];
	}

	// 39.1: on target, close, off - the style's semantic colors
	FLinearColor DeviationColor(const FWLHudStyle& S, int32 Deviation)
	{
		return Deviation == 0 ? S.Good : Deviation == 1 ? S.Warn : S.Bad;
	}

	// 39.1: a world colour (power-ups) only reads on some surfaces - white on paper vanishes. Where it
	// misses 4.5:1 against the surface, the surface's own ink takes over.
	FLinearColor OnSurface(const FLinearColor& Color, const FLinearColor& Bg, const FLinearColor& Fallback)
	{
		return WlHudContrast(Color, Bg) >= 4.5f ? Color : Fallback;
	}

	// Power zone colors, index = WLWorkout::Zone (0 = freeride)
	const FLinearColor ZoneColors[] = {
		FLinearColor(0.4f, 0.4f, 0.4f), FLinearColor(0.6f, 0.6f, 0.6f), FLinearColor(0.2f, 0.5f, 0.95f),
		FLinearColor(0.25f, 0.75f, 0.3f), FLinearColor(0.95f, 0.8f, 0.1f), FLinearColor(1.f, 0.5f, 0.1f), FLinearColor(0.9f, 0.15f, 0.1f),
	};
	// Deviation (WLWorkout::Deviation) comes from the style: Good, Warn, Bad

	FString Clock(float Seconds)
	{
		const int32 S = FMath::CeilToInt32(FMath::Max(Seconds, 0.f));
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}

	// Segment times can exceed an hour (lap in the Alps)
	FString Time(float Seconds)
	{
		const int32 S = FMath::FloorToInt32(FMath::Max(Seconds, 0.f));
		return S >= 3600 ? FString::Printf(TEXT("%d:%02d:%02d"), S / 3600, S / 60 % 60, S % 60)
			: FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}

	// Deviation from the best time; negative = faster
	FString DeltaTime(float Seconds)
	{
		const int32 S = FMath::RoundToInt(Seconds);
		if (S == 0)
		{
			return TEXT("±0:00");
		}
		const int32 Abs = FMath::Abs(S);
		return FString::Printf(TEXT("%s%d:%02d"), S < 0 ? TEXT("-") : TEXT("+"), Abs / 60, Abs % 60);
	}

	void SetText(UTextBlock* Block, const FString& Value)
	{
		Block->SetText(FText::FromString(Value));
	}

	void Show(UWidget* Widget, bool bVisible)
	{
		Widget->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	// Rounded surface in the style of the draft (18 px cards, 999 px pills, hairline outline). Keeps the
	// border's own brush resource, only the shape changes: a brush without a resource draws nothing.
	// Without FixedRadius a rounded brush always uses height/2 (the engine default), which turns every
	// card into a stadium; only the 999 pills want that.
	UBorder* Round(UWidgetTree* Tree, UWidget* Content, float Radius, const FLinearColor& Fill,
		float OutlineWidth = 1.f, const FLinearColor& Outline = Hairline)
	{
		UBorder* Border = Tree->ConstructWidget<UBorder>();
		FSlateBrush Brush = Border->Background;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.OutlineSettings.CornerRadii = FVector4(Radius, Radius, Radius, Radius);
		Brush.OutlineSettings.RoundingType = Radius >= 999.f
			? ESlateBrushRoundingType::HalfHeightRadius
			: ESlateBrushRoundingType::FixedRadius;
		Brush.OutlineSettings.Width = OutlineWidth;
		Brush.OutlineSettings.Color = FSlateColor(Outline);
		Brush.TintColor = FSlateColor(Fill);
		Border->SetBrush(Brush);
		Border->SetPadding(FMargin(0.f));
		Border->SetContent(Content);
		return Border;
	}

	// Outline of a rounded surface: header rows drop the card line, the selection draws it in its accent
	void Outline(UBorder* Border, const FLinearColor& Color, float Width = 1.f)
	{
		// Runs every frame; only touch the brush when the outline actually changes
		const FSlateBrush& Brush = Border->Background;
		if (Brush.OutlineSettings.Width == Width && Brush.OutlineSettings.Color.GetSpecifiedColor().Equals(Color))
		{
			return;
		}
		FSlateBrush Next = Brush;
		Next.OutlineSettings.Color = FSlateColor(Color);
		Next.OutlineSettings.Width = Width;
		Border->SetBrush(Next);
	}

	class SWLPaint : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SWLPaint) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&) {}
		TFunction<void(const FWLPainter&)> Paint;

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1.f, 1.f); } // size comes from the SizeBox
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			if (Paint)
			{
				Paint(FWLPainter{ FVector2D(Geometry.GetLocalSize()), Geometry, Elements, Layer });
			}
			return Layer + FWLPainter::MaxLift + 2; // 98.10: a polygon's outline sits one above its Lift
		}
	};
}

void FWLPainter::Rect(float X, float Y, float W, float H, const FLinearColor& Color, int32 Lift) const
{
	FSlateDrawElement::MakeBox(Elements, Layer + Lift, Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))),
		FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
}

void FWLPainter::Line(const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness) const
{
	// Slate takes the line thickness in screen pixels: let it grow with the DPI scaling
	FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), TArray<FVector2f>{ FVector2f(A), FVector2f(B) },
		ESlateDrawEffect::None, Color, true, Thickness * Geometry.Scale);
}

void FWLPainter::Polyline(const TArray<FVector2D>& Points, const FLinearColor& Color, float Thickness) const
{
	if (Points.Num() < 2)
	{
		return;
	}
	TArray<FVector2f> Vertices;
	Vertices.Reserve(Points.Num());
	for (const FVector2D& Point : Points)
	{
		Vertices.Add(FVector2f(Point));
	}
	FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Vertices,
		ESlateDrawEffect::None, Color, true, Thickness * Geometry.Scale);
}

void FWLPainter::Polygon(const TArray<FVector2D>& Points, const FLinearColor& Color, const FLinearColor& Outline, int32 Lift) const
{
	if (Points.Num() < 3)
	{
		return;
	}
	const FSlateResourceHandle White = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush("WhiteBrush"));
	const FSlateRenderTransform& ToWindow = Geometry.GetAccumulatedRenderTransform();
	const FColor Packed = Color.ToFColor(true); // as Slate packs its own vertex colours
	TArray<FSlateVertex> Vertices;
	TArray<SlateIndex> Indices;
	// The outline starts and ends mid-edge: two line ends meeting at a sharp corner leave a notch in it
	TArray<FVector2f> Ring{ FVector2f((Points[0] + Points[1]) * 0.5) };
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, FVector2f(Points[i]), FVector2f::ZeroVector, Packed));
		Ring.Add(FVector2f(Points[(i + 1) % Points.Num()]));
		if (i >= 2)
		{
			Indices.Append({ 0, SlateIndex(i - 1), SlateIndex(i) });
		}
	}
	FSlateDrawElement::MakeCustomVerts(Elements, Layer + Lift, White, Vertices, Indices, nullptr, 0, 0);
	Ring.Add(FVector2f(Ring[0])); // a copy: TArray::Add asserts on a reference into itself
	FSlateDrawElement::MakeLines(Elements, Layer + Lift + 1, Geometry.ToPaintGeometry(), Ring, ESlateDrawEffect::None, Outline, true, 1.5f * Geometry.Scale);
}

// 104.31: the map texture under the route lines. The brush lives in the widget, not in this frame
void FWLPainter::Image(const FSlateBrush& Brush, float X, float Y, float W, float H, const FLinearColor& Tint) const
{
	if (!Brush.GetResourceObject() || W <= 0.f || H <= 0.f)
	{
		return;
	}
	FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))),
		&Brush, ESlateDrawEffect::None, Tint);
}

TSharedRef<SWidget> UWLPaint::RebuildWidget()
{
	TSharedRef<SWLPaint> Widget = SNew(SWLPaint);
	Widget->Paint = [Self = TWeakObjectPtr<UWLPaint>(this)](const FWLPainter& P) { if (Self.IsValid() && Self->OnPaint) Self->OnPaint(P); };
	return Widget;
}

UTextBlock* UWLHudWidget::Text(int32 Size, const FLinearColor& Color, bool bBold)
{
	UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>();
	Block->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size));
	Block->SetColorAndOpacity(FSlateColor(Color));
	return Block;
}

UWidget* UWLHudWidget::Panel(UWidget* Content, float Alpha, float Pad)
{
	// 39.1: panels take their fill, radius and outline from the style. The alpha picks the role: the
	// stronger surfaces (workout) read PanelStrong, the normal ones Panel, and the chip bar's Bar may be
	// fully transparent, which leaves it bare.
	check(St);
	const FWLHudStyle& S = *St;
	const FLinearColor Fill = Alpha >= 0.7f ? S.PanelStrong : Alpha < 0.5f ? S.Bar : S.Panel;
	if (Fill.A <= 0.f)
	{
		UBorder* Bare = WidgetTree->ConstructWidget<UBorder>();
		Bare->SetBrushColor(FLinearColor::Transparent);
		Bare->SetPadding(FMargin(Pad));
		Bare->SetContent(Content);
		return Bare;
	}
	UBorder* Border = Round(WidgetTree, Content, S.Radius, Fill, S.OutlineWidth, S.Outline);
	Border->SetPadding(FMargin(Pad));
	if (S.ShadowOffset > 0.f)
	{
		// Hard shadow: two bands at the right and the bottom edge, as far out as the wrapper's padding.
		// 54.12: not a filled surface behind the panel — a translucent panel would show that ink instead of
		// the world, which made Comic opaque and dulled Arcade
		const float Band = S.ShadowOffset;
		const FLinearColor Cast = S.Shadow;
		// The bands take the right and the bottom edge only; the corner already belongs to the right band.
		UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>();
		UOverlaySlot* BandSlot = Stack->AddChildToOverlay(CardPaint([Band, Cast](const FWLPainter& P)
		{
			P.Rect(P.Size.X - Band, 0.f, Band, P.Size.Y, Cast);
			P.Rect(0.f, P.Size.Y - Band, P.Size.X - Band, Band, Cast);
		}));
		BandSlot->SetHorizontalAlignment(HAlign_Fill);
		BandSlot->SetVerticalAlignment(VAlign_Fill);
		UBorder* Inset = WidgetTree->ConstructWidget<UBorder>();
		Inset->SetBrushColor(FLinearColor::Transparent);
		Inset->SetPadding(FMargin(0.f, 0.f, Band, Band));
		Inset->SetContent(Border);
		UOverlaySlot* InsetSlot = Stack->AddChildToOverlay(Inset);
		InsetSlot->SetHorizontalAlignment(HAlign_Fill);
		InsetSlot->SetVerticalAlignment(VAlign_Fill);
		return Stack;
	}
	return Border;
}

UWLPaint* UWLHudWidget::Paint(void (UWLHudWidget::*Fn)(const FWLPainter&) const)
{
	UWLPaint* Widget = WidgetTree->ConstructWidget<UWLPaint>();
	Widget->OnPaint = [this, Fn](const FWLPainter& P) { (this->*Fn)(P); };
	return Widget;
}

UWLPaint* UWLHudWidget::CardPaint(TFunction<void(const FWLPainter&)> Fn)
{
	UWLPaint* Widget = WidgetTree->ConstructWidget<UWLPaint>();
	Widget->OnPaint = MoveTemp(Fn);
	return Widget;
}

// 90.1: the photos of all worlds, loaded together on first use (eleven 1024 x 576 textures, see
// Scripts/import_worldshots.py); a missing one stays null and its box shows the world's accent
UTexture2D* UWLHudWidget::WorldShot(int32 World)
{
	if (WorldShots.IsEmpty())
	{
		for (const FWLWorld& Entry : WLWorldList())
		{
			UTexture2D* Photo = LoadObject<UTexture2D>(nullptr, *WLWorlds::ShotPath(Entry), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Photo)
			{
				// Every world has a photo (Scripts/worldshots.sh); a missing one is a build or cook gap
				UE_LOG(LogTemp, Warning, TEXT("WL no world photo %s (Scripts/worldshots.sh, import_worldshots.py)"), *WLWorlds::ShotPath(Entry));
			}
			WorldShots.Add(Photo);
		}
	}
	return WorldShots.IsValidIndex(World) ? WorldShots[World].Get() : nullptr;
}

void UWLHudWidget::SetPhoto(UBorder* Border, UTexture2D* Photo, float Aspect, const FLinearColor& Tint, const FLinearColor& Accent)
{
	// Runs every frame: only touch the brush when picture or tint change
	const FLinearColor Fill = Photo ? Tint : Accent;
	if (Border->Background.GetResourceObject() == Photo && Border->Background.TintColor.GetSpecifiedColor().Equals(Fill))
	{
		return;
	}
	FSlateBrush Brush = Border->Background;
	Brush.SetResourceObject(Photo);
	Brush.TintColor = FSlateColor(Fill);
	// A box wider than 16:9 keeps the middle band of the photo instead of squeezing it
	const float Keep = FMath::Clamp((16.f / 9.f) / Aspect, 0.f, 1.f);
	Brush.SetUVRegion(FBox2f(FVector2f(0.f, 0.5f - Keep / 2.f), FVector2f(1.f, 0.5f + Keep / 2.f)));
	Border->SetBrush(Brush);
}

namespace
{
	USizeBox* Sized(UWidgetTree* Tree, UWidget* Content, float W, float H)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>();
		if (W > 0.f) Box->SetWidthOverride(W);
		if (H > 0.f) Box->SetHeightOverride(H);
		Box->SetContent(Content);
		return Box;
	}

	UCanvasPanelSlot* Place(UCanvasPanel* Root, UWidget* Widget, const FVector2D& Anchor, const FVector2D& Position)
	{
		UCanvasPanelSlot* Slot = Root->AddChildToCanvas(Widget);
		Slot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		Slot->SetAlignment(Anchor); // widget corner = anchor corner
		Slot->SetPosition(Position);
		Slot->SetAutoSize(true);
		return Slot;
	}

	// 39.1: a plain filled box in the menu and loading palette; the ride panels go through Panel()
	UBorder* Box(UWidgetTree* Tree, UWidget* Content, const FLinearColor& Color, float Padding = 0.f)
	{
		UBorder* Border = Tree->ConstructWidget<UBorder>();
		Border->SetBrushColor(Color);
		Border->SetPadding(FMargin(Padding));
		Border->SetContent(Content);
		return Border;
	}

	// 39.1: fill of a chip or button that changes every frame; the tint, not the border's brush color,
	// because Round() already put the shape there. Runs each frame, so only touch the brush on a change
	void Fill(UBorder* Border, const FLinearColor& Color)
	{
		const FSlateBrush& Brush = Border->Background;
		if (Brush.TintColor.GetSpecifiedColor().Equals(Color))
		{
			return;
		}
		FSlateBrush Next = Brush;
		Next.TintColor = FSlateColor(Color);
		Border->SetBrush(Next);
	}

	// 39.1: label of a disabled chip or button: the same text color, dimmed (a separate grey would vanish
	// on the light chips of the comic and arcade styles)
	FLinearColor Dim(const FLinearColor& Color, bool bOn)
	{
		return FLinearColor(Color.R, Color.G, Color.B, bOn ? 1.f : 0.45f);
	}

	// 44.1: quiet surface of a secondary button - the style's own text colour as a faint wash. Twelve parts
	// of the panel, one part of the ink, so the label keeps its contrast on the light comic panel and on the
	// dark ones alike; a chip would compete with the numbers above
	FLinearColor QuietFill(const FLinearColor& Color, bool bOn)
	{
		return FLinearColor(Color.R, Color.G, Color.B, bOn ? 0.12f : 0.05f);
	}

	UVerticalBoxSlot* Add(UVerticalBox* Box, UWidget* Widget, float Top = 0.f)
	{
		UVerticalBoxSlot* Slot = Box->AddChildToVerticalBox(Widget);
		Slot->SetPadding(FMargin(0.f, Top, 0.f, 0.f));
		return Slot;
	}

	UHorizontalBoxSlot* Add(UHorizontalBox* Box, UWidget* Widget, bool bFill = false, float Left = 0.f)
	{
		UHorizontalBoxSlot* Slot = Box->AddChildToHorizontalBox(Widget);
		Slot->SetPadding(FMargin(Left, 0.f, 0.f, 0.f));
		Slot->SetVerticalAlignment(VAlign_Center);
		if (bFill)
		{
			Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
		return Slot;
	}
}

TSharedRef<SWidget> UWLHudWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		Build();
	}
	return Super::RebuildWidget();
}

void UWLHudWidget::Build()
{
	St = &WlHudStyleFor(UWLProfile::Get().HudStyle);
	// Layout in 1080p units; the DPI curve (shorter side, 1080 = 1.0) scales it to any resolution
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>();
	Root->SetVisibility(ESlateVisibility::HitTestInvisible); // never takes mouse or focus, keys go to the game
	WidgetTree->RootWidget = Root;
	BuildRideLayer(Root);
	BuildMenuPage(Root);

	// Key overview (H) above the menu, below the loading screen
	HelpText = Text(15, Grey);
	HelpText->SetAutoWrapText(true);
	HelpPanel = Sized(WidgetTree, Box(WidgetTree, HelpText, FLinearColor(0.f, 0.f, 0.f, 0.9f), 30.f), 900.f, 0.f); // fixed width: otherwise wrapping breaks every line
	Place(Root, HelpPanel, FVector2D(0.5f, 0.5f), FVector2D::ZeroVector);

	// 94.11: the weather of the -wlcycle= run, top centre so the Wandel clip of the demo reads what changes
	CycleWeatherText = Text(17, FLinearColor::White, true);
	CycleWeatherPanel = Round(WidgetTree, Box(WidgetTree, CycleWeatherText, FLinearColor::Transparent, 18.f), 999.f,
		FLinearColor(0.f, 0.f, 0.f, 0.55f), 0.f);
	Place(Root, CycleWeatherPanel, FVector2D(0.5f, 0.f), FVector2D(0.f, 34.f));

	// Loading screen on top of everything: covers the old (frozen) image during a world change
	UVerticalBox* Load = WidgetTree->ConstructWidget<UVerticalBox>();
	// Same handwriting as the menu: brand, title, a short accent rule, then where the ride goes
	Add(Load, LoadingBrand = Text(13, AccentFor(AWLHud::EMenu::Worlds), true))->SetHorizontalAlignment(HAlign_Center);
	Add(Load, LoadingTitle = Text(40, FLinearColor::White, true), 6.f)->SetHorizontalAlignment(HAlign_Center);
	UBorder* LoadRule = Box(WidgetTree, nullptr, AccentFor(AWLHud::EMenu::Worlds));
	Add(Load, Sized(WidgetTree, LoadRule, 96.f, 2.f), 14.f)->SetHorizontalAlignment(HAlign_Center);
	Add(Load, LoadingInfo = Text(18, Grey), 10.f)->SetHorizontalAlignment(HAlign_Center);
	Add(Load, LoadingHint = Text(13, Grey), 26.f)->SetHorizontalAlignment(HAlign_Center);
	UOverlay* LoadOverlay = WidgetTree->ConstructWidget<UOverlay>();
	UOverlaySlot* LoadSlot = LoadOverlay->AddChildToOverlay(Load);
	LoadSlot->SetHorizontalAlignment(HAlign_Center);
	LoadSlot->SetVerticalAlignment(VAlign_Center);
	LoadingPanel = Box(WidgetTree, LoadOverlay, FLinearColor(0.f, 0.f, 0.f, 1.f));
	UCanvasPanelSlot* LoadCanvas = Root->AddChildToCanvas(LoadingPanel);
	LoadCanvas->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	LoadCanvas->SetOffsets(FMargin(0.f));
}

// Tech debt #4, out of Build: the ride HUD on its own layer, so the menu can hide it as a whole
void UWLHudWidget::BuildRideLayer(UCanvasPanel* Root)
{
	const FWLHudStyle& S = *St;
	// 39.1 Panorama: the lap ribbon owns the bottom edge, so every other bottom tile sits above it
	const float Ribbon = S.bFullStrip ? S.RouteHeight : 0.f;
	// Ride HUD on its own layer so the main menu can hide it as a whole
	UCanvasPanel* Ride = WidgetTree->ConstructWidget<UCanvasPanel>();
	RideLayer = Ride;
	UCanvasPanelSlot* RideSlot = Root->AddChildToCanvas(Ride);
	RideSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	RideSlot->SetOffsets(FMargin(0.f));

	// Power top left
	UVerticalBox* Power = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(Power, Watts = Text(S.WattsSize, S.Text, true));
	Add(Power, PowerLine = Text(S.ValueSize, S.Muted), 4.f);
	Add(Power, PulseLine = Text(S.SmallSize, S.Muted), 2.f);
	Add(Power, LevelLine = Text(S.SmallSize, S.Muted), 4.f);
	Add(Power, PointsLine = Text(S.SmallSize, S.Muted), 2.f);
	Add(Power, BadgeLine = Text(S.SmallSize, S.Muted), 2.f);
	// 36.5: while a power-up waits in the bag its row is a button; a running one stays plain text.
	// Same height as the chips (44 px at 720p), the text centres in a row box as everywhere else.
	// The pill fills the panel row (264 units inside), so the whole row is the click target
	UHorizontalBox* PowerUpRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	Add(PowerUpRow, PowerUpText = Text(S.SmallSize, S.Muted));
	PowerUpButton = Round(WidgetTree, Sized(WidgetTree, PowerUpRow, 0.f, ChipHeight), S.ChipRadius,
		S.Chip, S.OutlineWidth, S.Outline);
	PowerUpButton->SetPadding(FMargin(12.f, 0.f));
	Add(Power, PowerUpButton, 2.f);
	Add(Power, PowerUpLine = Text(S.SmallSize, S.Muted), 2.f);
	Add(Power, DifficultyLine = Text(S.SmallSize, S.Muted), 2.f);
	Add(Power, GearLine = Text(S.SmallSize, S.Muted), 2.f);
	Place(Ride, PowerPanel = Sized(WidgetTree, Panel(Power, 0.55f, 18.f), S.PowerWidth, 0.f), FVector2D(0.f, 0.f), FVector2D(30.f, 30.f));
	PowerPanel->SetRenderTransformAngle(S.TiltDegrees);

	// Segment timer below the power: name, running time, best time or deviation
	UVerticalBox* Segment = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(Segment, SegmentName = Text(S.SmallSize, S.Muted));
	Add(Segment, SegmentClock = Text(S.ClockSize, S.Text, true), 2.f);
	Add(Segment, SegmentInfo = Text(S.SmallSize, S.Muted), 2.f);
	SegmentPanel = Sized(WidgetTree, Panel(Segment, 0.55f, 16.f), S.PowerWidth, 0.f);
	// Right under the power panel; its top is set every frame, because badge, power-up button and gear row grow it
	Place(Ride, SegmentPanel, FVector2D(0.f, 0.f), FVector2D(30.f, 300.f)); // the follow below corrects it each frame

	// Bike computer bottom right
	UVerticalBox* Computer = WidgetTree->ConstructWidget<UVerticalBox>();
	for (int32 i = 0; i < 5; ++i)
	{
		Add(Computer, ComputerLines.Add_GetRef(Text(S.ComputerSize, S.Text)), i ? 14.f : 0.f);
	}
	ComputerPanel = Sized(WidgetTree, Panel(Computer, 0.55f, 20.f), 300.f, 0.f);
	Place(Ride, ComputerPanel, FVector2D(1.f, 1.f), FVector2D(-30.f, -30.f - Ribbon));

	// 104.20: frame counter right in the corner, below the bike computer's own margin, small and grey. A faint
	// shadow keeps it readable on snow and other bright ground, where no panel carries it
	FpsText = Text(S.SmallSize - 2, S.Muted);
	FpsText->SetShadowOffset(FVector2D(1.f, 1.f));
	FpsText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.6f));
	Place(Ride, FpsText, FVector2D(1.f, 1.f), FVector2D(-12.f, -6.f - Ribbon));

	// Gradient profile of the next 1000 m bottom center, the key line below it
	UOverlay* ProfileBox = WidgetTree->ConstructWidget<UOverlay>();
	UOverlaySlot* ProfileSlot = ProfileBox->AddChildToOverlay(Paint(&UWLHudWidget::PaintProfile));
	ProfileSlot->SetHorizontalAlignment(HAlign_Fill);
	ProfileSlot->SetVerticalAlignment(VAlign_Fill);
	ProfileLabel = Text(S.SmallSize, S.Muted);
	ProfileBox->AddChildToOverlay(ProfileLabel)->SetPadding(FMargin(8.f, 4.f));
	Profile = Sized(WidgetTree, ProfileBox, S.StripWidth, S.ProfileHeight);
	Place(Ride, Profile, FVector2D(0.5f, 1.f), FVector2D(0.f, -WlHudStripBottom));

	// Elevation profile of the whole lap with position on top
	UOverlay* RouteBox = WidgetTree->ConstructWidget<UOverlay>();
	UOverlaySlot* RouteSlot = RouteBox->AddChildToOverlay(Paint(&UWLHudWidget::PaintRouteProfile));
	RouteSlot->SetHorizontalAlignment(HAlign_Fill);
	RouteSlot->SetVerticalAlignment(VAlign_Fill);
	RouteLabel = Text(S.SmallSize, S.Muted);
	RouteBox->AddChildToOverlay(RouteLabel)->SetPadding(FMargin(8.f, 4.f));
	RouteProfile = Sized(WidgetTree, RouteBox, S.bFullStrip ? 0.f : S.StripWidth, S.RouteHeight);
	if (S.bFullStrip)
	{
		// 39.1 Panorama: the lap ribbon runs edge to edge along the bottom, the 1 km profile sits above it
		UCanvasPanelSlot* RibbonSlot = Ride->AddChildToCanvas(RouteProfile);
		RibbonSlot->SetAnchors(FAnchors(0.f, 1.f, 1.f, 1.f));
		RibbonSlot->SetAlignment(FVector2D(0.f, 1.f));
		RibbonSlot->SetOffsets(FMargin(0.f, 0.f, 0.f, S.RouteHeight));
		if (UCanvasPanelSlot* ProfileCanvas = Cast<UCanvasPanelSlot>(Profile->Slot))
		{
			ProfileCanvas->SetPosition(FVector2D(0.f, -float(S.RouteHeight + 6)));
		}
	}
	else
	{
		Place(Ride, RouteProfile, FVector2D(0.5f, 1.f), FVector2D(0.f, -WlHudStripBottom - S.ProfileHeight - 4.f));
	}
	// 39.1: the panorama strip is a pure graph, the other styles label it
	Show(ProfileLabel, S.bLabels);
	Show(RouteLabel, S.bLabels);

	// Junction: the arrow toward its side takes it
	JunctionPanel = Panel(JunctionText = Text(S.ValueSize, S.Text), 0.55f, 12.f);
	Place(Ride, JunctionPanel, FVector2D(0.5f, 1.f), FVector2D(0.f, -235.f));

	// Race: countdown and remaining distance large above the center
	RacePanel = Panel(RaceLine = Text(S.WattsSize, S.Text, true), 0.55f, 24.f);
	Place(Ride, RacePanel, FVector2D(0.5f, 0.3f), FVector2D::ZeroVector);

	// 59.2: the call before a new workout section sits a little below the race line
	WorkoutCallPanel = Panel(WorkoutCall = Text(S.WattsSize, S.Text, true), 0.55f, 24.f);
	Place(Ride, WorkoutCallPanel, FVector2D(0.5f, 0.4f), FVector2D::ZeroVector);

	// 36.3: ride bar bottom left instead of the key line - one chip per ride action, in AWLHud::EChip order.
	// The bar keeps the ride running (GameOnly); the HUD reads the click areas filled in TickBar
	{
		auto MakeText = [this, &S](int32 Size, bool bBold) { return Text(Size, S.ChipText, bBold); };
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		ChipBorders.SetNum(AWLHud::ChipCount);
		ChipLabels.SetNum(AWLHud::ChipCount);
		auto AddChip = [&](AWLHud::EChip Chip, UWidget* Content, float MinWidth = ChipHeight)
		{
			const int32 Index = static_cast<int32>(Chip);
			// A fixed radius, not a stadium: the chips are narrow, a half-height radius would eat into the label.
			// The row around it centers the label vertically, the way the menu rows do (a border does not)
			UHorizontalBox* Center = WidgetTree->ConstructWidget<UHorizontalBox>();
			Add(Center, Content);
			UBorder* Border = Round(WidgetTree, Center, S.ChipRadius, S.Chip, S.OutlineWidth, S.Outline);
			Border->SetPadding(FMargin(8.f, 0.f)); // narrow, so the bar ends short of the profile strip
			USizeBox* ChipBox = Sized(WidgetTree, Border, 0.f, ChipHeight);
			ChipBox->SetMinDesiredWidth(MinWidth); // 44 px at 720p even for the shortest label
			Add(Row, ChipBox, false, 3.f);
			ChipBorders[Index] = Border;
			return Border;
		};
		// Camera with the view under the name, a click opens the eight views
		UVerticalBox* Camera = WidgetTree->ConstructWidget<UVerticalBox>();
		Add(Camera, ChipLabels[static_cast<int32>(AWLHud::EChip::Camera)] = MakeText(S.SmallSize - 1, true));
		Add(Camera, CameraValue = Text(FMath::Max(S.SmallSize - 3, 10), S.ChipText, false), 2.f);
		AddChip(AWLHud::EChip::Camera, Camera);
		// Gear: minus, the number, plus - one pill, two halves of ChipHeight so each half is a full target
		UHorizontalBox* Gear = WidgetTree->ConstructWidget<UHorizontalBox>();
		Add(Gear, ChipLabels[static_cast<int32>(AWLHud::EChip::GearDown)] = MakeText(S.SmallSize + 1, true), false, 0.f);
		// 76 wide: padding and signs take the rest of the 132, so the number sits on the line between the halves
		Add(Gear, Sized(WidgetTree, GearValue = MakeText(S.SmallSize - 1, false), 76.f, 0.f), false, 10.f);
		GearValue->SetJustification(ETextJustify::Center);
		Add(Gear, ChipLabels[static_cast<int32>(AWLHud::EChip::GearUp)] = MakeText(S.SmallSize + 1, true), false, 10.f);
		UBorder* GearBorder = AddChip(AWLHud::EChip::GearDown, Gear, 2.f * ChipHeight);
		ChipBorders[static_cast<int32>(AWLHud::EChip::GearUp)] = GearBorder;
		// The remaining chips carry their label alone; ERG shows its state in the label
		for (const AWLHud::EChip Chip : { AWLHud::EChip::Erg, AWLHud::EChip::Photo, AWLHud::EChip::Gestures,
			AWLHud::EChip::Grip, AWLHud::EChip::Keys, AWLHud::EChip::Pause })
		{
			const int32 Index = static_cast<int32>(Chip);
			AddChip(Chip, ChipLabels[Index] = MakeText(S.SmallSize - 1, true));
		}
		// 40.1: the hover text is its own pill above the bar, not a row inside it. As a row every hover
		// grew the bar by the tip's height - and crossing the 3 px between two chips shrank it again,
		// which flickered. Now the bar keeps one row and the same height in all four styles.
		// The bar is transparent in three of the four styles, so the tip brings its own chip
		UHorizontalBox* TipCenter = WidgetTree->ConstructWidget<UHorizontalBox>();
		Add(TipCenter, ChipTipText = Text(S.SmallSize - 2, S.ChipText, false));
		ChipTip = Round(WidgetTree, TipCenter, S.ChipRadius, S.Chip, S.OutlineWidth, S.Outline);
		ChipTip->SetPadding(FMargin(12.f, 4.f));
		ChipBar = Panel(Row, 0.45f, 6.f);
		Place(Ride, ChipBar, FVector2D(0.f, 1.f), FVector2D(30.f, -12.f - Ribbon));
		Place(Ride, ChipTip, FVector2D(0.f, 1.f), FVector2D(30.f, -12.f - Ribbon)); // TickBar lifts it onto the bar
		ChipTip->SetVisibility(ESlateVisibility::Collapsed);
	}

	// Chat (11.4) above the key line: the newest lines, the own draft under them
	UVerticalBox* ChatBox = WidgetTree->ConstructWidget<UVerticalBox>();
	for (int32 i = 0; i < 6; ++i)
	{
		Add(ChatBox, ChatLines.Add_GetRef(Text(S.SmallSize, S.Text)), i ? 2.f : 0.f);
	}
	ChatPanel = Sized(WidgetTree, Panel(ChatBox, 0.55f, 12.f), 520.f, 0.f);
	Place(Ride, ChatPanel, FVector2D(0.f, 1.f), FVector2D(30.f, -122.f - Ribbon)); // above the ride bar (36.3)

	MiniMap = Sized(WidgetTree, Paint(&UWLHudWidget::PaintMap), S.MapSize, S.MapSize);
	Place(Ride, MiniMap, FVector2D(1.f, 0.f), FVector2D(-30.f, 30.f));
	// Name of the world above the map
	UTextBlock* Title = Text(S.SmallSize, S.Text, true);
	Title->SetJustification(ETextJustify::Center);
	Title->SetText(FText::FromString(FString(T(*WLWorldName(UGameplayStatics::GetCurrentLevelName(this))))));
	WorldTitle = Sized(WidgetTree, Panel(Title, 0.55f, 8.f), S.MapSize, 0.f);
	Place(Ride, WorldTitle, FVector2D(1.f, 0.f), FVector2D(-30.f, 0.f));

	// Rider list (8.6) right below the map: name, gap (+ ahead) and W/kg. It grows with its longest
	// line; 280 is the width "Pacer 4.0 W/kg -2309 m 3.9 W/kg" needs at the largest small type
	constexpr float ListMinWidth = 280.f;
	UVerticalBox* Riders = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(Riders, RiderTitle = Text(S.SmallSize, S.Text, true), 0.f)->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	for (int32 i = 0; i < 5; ++i)
	{
		Add(Riders, RiderLines.Add_GetRef(Text(S.SmallSize - 1, S.Muted)), 2.f);
	}
	USizeBox* RiderBox = Sized(WidgetTree, Panel(Riders, 0.55f, 12.f), 0.f, 0.f);
	RiderBox->SetMinDesiredWidth(ListMinWidth);
	RiderPanel = RiderBox;
	Place(Ride, RiderPanel, FVector2D(1.f, 0.f), FVector2D(-30.f, 30.f + S.MapSize + 10.f));

	// Workout top center
	UVerticalBox* Workout = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(Workout, WorkoutMessage = Text(S.ValueSize, S.Text));
	WorkoutMessage->SetAutoWrapText(true); // load errors can be long
	UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>();
	WorkoutBody = Body;
	Add(Workout, Body);
	UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>();
	Add(Head, WorkoutName = Text(S.SmallSize, S.Muted), true);
	WorkoutName->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	Add(Head, WorkoutSection = Text(S.SmallSize, S.Muted), false, 20.f);
	WorkoutSection->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis); // a long tag from a hand-written file
	Add(Head, WorkoutPercentText = Text(S.SmallSize, S.Muted), false, 16.f); // the live basis, set by the keys
	Add(Body, Head);
	// The next target sits right of the section label instead of in its own row: a flatter panel covers
	// less of the rider (behind view)
	UHorizontalBox* LabelRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	Add(LabelRow, WorkoutLabel = Text(S.ValueSize, S.Text), true);
	WorkoutLabel->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis); // "Pulsziel · …" is long in English
	Add(LabelRow, WorkoutNext = Text(S.SmallSize, S.Text), false, 16.f);
	Add(Body, LabelRow, 4.f);
	UHorizontalBox* Targets = WidgetTree->ConstructWidget<UHorizontalBox>();
	// 88.1/93.1: a minimum, not a fixed width: a pulse band with its unit ("109–127 bpm") is wider than 280
	// in the bigger styles and ran over the actual value; now it pushes the side column right instead
	USizeBox* TargetBox = Sized(WidgetTree, WorkoutTarget = Text(S.ClockSize, S.Text, true), 0.f, 0.f);
	TargetBox->SetMinDesiredWidth(280.f);
	Add(Targets, TargetBox);
	UVerticalBox* Side = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(Side, WorkoutActual = Text(S.ValueSize, S.Text));
	Add(Side, WorkoutCadence = Text(S.SmallSize, S.Muted), 4.f);
	Add(Targets, Side, true, 16.f);
	// 54.4: under the section's time the time left in the whole workout, so the big clock answers "how long
	// is this interval" and the line below it "how long am I on the bike"
	UVerticalBox* ClockBox = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(ClockBox, WorkoutClock = Text(S.ClockSize, S.Text, true));
	Add(ClockBox, WorkoutTotal = Text(S.SmallSize, S.Muted), 2.f);
	WorkoutClock->SetJustification(ETextJustify::Right);
	WorkoutTotal->SetJustification(ETextJustify::Right);
	Add(Targets, ClockBox);
	Add(Body, Targets, 2.f);
	// 36.4: the workout keys as buttons, hold repeats the percent. Three small symbol buttons in their own
	// column left of the panel: the panel stays off the rider's head in the behind view, and the symbols
	// say as much as labels. 44.1: they stay quiet - a faint wash with the style's
	// own outline instead of a solid chip, the full chip only under the pointer. The HUD reads their
	// click areas from the borders' geometry
	constexpr float KeySize = 40.f; // 27 px at 720p: small, still a full click target
	constexpr float PanelWidth = 640.f;
	UVerticalBox* Keys = WidgetTree->ConstructWidget<UVerticalBox>();
	WorkoutButtons.SetNum(AWLHud::WorkoutButtonCount);
	WorkoutButtonLabels.SetNum(AWLHud::WorkoutButtonCount);
	auto AddKey = [&](AWLHud::EWorkoutButton Button, const FString& Label)
	{
		UHorizontalBox* Center = WidgetTree->ConstructWidget<UHorizontalBox>();
		const int32 Index = static_cast<int32>(Button);
		Add(Center, WorkoutButtonLabels[Index] = Text(S.ValueSize, S.Text), true);
		SetText(WorkoutButtonLabels[Index], Label);
		WorkoutButtonLabels[Index]->SetJustification(ETextJustify::Center);
		UBorder* Border = Round(WidgetTree, Center, S.ChipRadius, QuietFill(S.Text, true), S.OutlineWidth, S.Outline);
		Border->SetPadding(FMargin(0.f));
		Add(Keys, Sized(WidgetTree, Border, KeySize, KeySize), 4.f);
		WorkoutButtons[Index] = Border;
	};
	AddKey(AWLHud::EWorkoutButton::Up, TEXT("+"));
	AddKey(AWLHud::EWorkoutButton::Down, TEXT("−"));
	AddKey(AWLHud::EWorkoutButton::Skip, TEXT("»")); // next section
	const float KeyPanelWidth = KeySize + 16.f + S.ShadowOffset; // the shadow sits inside the box
	WorkoutKeyPanel = Sized(WidgetTree, Panel(Keys, 0.75f, 8.f), KeyPanelWidth, 0.f);
	Add(Body, Sized(WidgetTree, Paint(&UWLHudWidget::PaintWorkoutBars), 0.f, 50.f), 8.f); // 50: flat, off the rider
	WorkoutPanel = Panel(Workout, 0.75f, 20.f); // darker: colored and small texts in front of bright facades
	Place(Ride, Sized(WidgetTree, WorkoutPanel, PanelWidth, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 30.f));
	// The keys are anchored by their own centre just left of the panel, so the panel stays on the screen
	// axis whether the column shows or not
	constexpr float KeyGap = 8.f;
	Place(Ride, WorkoutKeyPanel, FVector2D(0.5f, 0.f),
		FVector2D(-(PanelWidth / 2.f + KeyGap + KeyPanelWidth / 2.f), 30.f));

	// Heart rate (24.3): value and the trace of the last five minutes, bottom left above the key line
	UVerticalBox* Pulse = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(Pulse, PulseValue = Text(S.ValueSize, S.Text, true));
	Add(Pulse, Sized(WidgetTree, Paint(&UWLHudWidget::PaintPulse), 260.f, 64.f), 6.f);
	PulsePanel = Panel(Pulse, 0.55f, 14.f);
	Place(Ride, PulsePanel, FVector2D(0.f, 1.f), FVector2D(30.f, -126.f - Ribbon)); // above the ride bar (36.3)

	// 36.3: dropup of the ride bar (camera views or gestures), last on the ride layer so it covers chat and pulse
	UVerticalBox* Pop = WidgetTree->ConstructWidget<UVerticalBox>();
	// 54.1: as many rows as the longer list needs; the camera has one more (the automatic camera)
	const int32 PopCount = FMath::Max(AWLHud::CameraViewCount + 1, AWLHud::GestureCount);
	for (int32 i = 0; i < PopCount; ++i)
	{
		UHorizontalBox* Center = WidgetTree->ConstructWidget<UHorizontalBox>();
		Add(Center, PopLabels.Add_GetRef(Text(S.SmallSize, S.ChipText)));
		UBorder* Row = Round(WidgetTree, Center, S.ChipRadius, S.Chip, S.OutlineWidth, S.Outline);
		Row->SetPadding(FMargin(16.f, 8.f));
		PopRows.Add(Row);
		UWidget* Box = Sized(WidgetTree, Row, 0.f, ChipHeight); // 44 px at 720p, like the chips
		PopBoxes.Add(Box);
		Add(Pop, Box, i ? 4.f : 0.f);
	}
	ChipPopup = Panel(Pop, 0.55f, 8.f);
	Place(Ride, ChipPopup, FVector2D(0.f, 1.f), FVector2D(30.f, -132.f - Ribbon));
}

// Tech debt #4, out of Build: the menu page with every page's cards; NativeTick fills it in TickMenuPanel
void UWLHudWidget::BuildMenuPage(UCanvasPanel* Root)
{
	// Menu (22.1): light background, top bar with brand, the four steps
	// of the start flow and the profile chip, then eyebrow, headline, lead and the cards of the page
	UCanvasPanel* Page = WidgetTree->ConstructWidget<UCanvasPanel>();
	Page->SetVisibility(ESlateVisibility::HitTestInvisible);
	{
		UWLPaint* Wash = Paint(&UWLHudWidget::PaintMenuPage); // painted page, not a brush: wash, glow, colour strip
		UCanvasPanelSlot* WashSlot = Page->AddChildToCanvas(Wash);
		WashSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		WashSlot->SetOffsets(FMargin(0.f));
	}
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	{
		// 56 units at the sides, 26 top and bottom: the page of the draft keeps a wide white margin
		UCanvasPanelSlot* ColumnSlot = Page->AddChildToCanvas(Column);
		ColumnSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		ColumnSlot->SetOffsets(FMargin(56.f, 26.f, 56.f, 26.f));
	}
	MenuPanel = Page;
	UCanvasPanelSlot* PageSlot = Root->AddChildToCanvas(Page);
	PageSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	PageSlot->SetOffsets(FMargin(0.f));
	// Top bar: brand dot and wordmark left, the four steps of the draft centered, profile chip and gear right
	UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>();
	UHorizontalBox* Brand = WidgetTree->ConstructWidget<UHorizontalBox>();
	Add(Brand, Sized(WidgetTree, Paint(&UWLHudWidget::PaintBrandDot), 14.f, 14.f), false, 2.f);
	UVerticalBox* BrandText = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(BrandText, MenuBrand = Text(FontBrand, Ink, true));
	Add(BrandText, MenuPath = Text(FontSmall, Muted2), 1.f);
	Add(Brand, BrandText, false, 8.f);
	Add(Top, Brand);

	UHorizontalBox* Steps = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (int32 i = 0; i < int32(UE_ARRAY_COUNT(WizardStepName)); ++i)
	{
		if (i)
		{
			UBorder* Gap = WidgetTree->ConstructWidget<UBorder>();
			Gap->SetBrushColor(Hairline);
			Add(Steps, Sized(WidgetTree, Gap, 14.f, 2.f), false, 10.f);
		}
		UHorizontalBox* StepContent = WidgetTree->ConstructWidget<UHorizontalBox>();
		UTextBlock* Number = Text(11, FLinearColor::White, true);
		Number->SetJustification(ETextJustify::Center);
		SetText(Number, FString::FromInt(i + 1));
		StepNumbers.Add(Number);
		// White brush so the state color set per frame is the fill: SBorder multiplies tint and brush color
		StepBadges.Add(Round(WidgetTree, Sized(WidgetTree, Number, 20.f, 20.f), 10.f, Card, 0.f));
		Add(StepContent, StepBadges.Last());
		StepLabels.Add(Text(FontTab, Muted2, true));
		SetText(StepLabels.Last(), WLSettings::T(WizardStepName[i]));
		Add(StepContent, StepLabels.Last(), false, 8.f);
		UBorder* Pill = Round(WidgetTree, StepContent, 999.f, Card);
		Pill->SetPadding(FMargin(8.f, 5.f));
		StepPills.Add(Pill);
		Add(Steps, Pill, false, i ? 10.f : 0.f);
	}
	Add(Top, Steps, false, 34.f);
	Add(Top, WidgetTree->ConstructWidget<USpacer>(), true);
	MenuChip = Text(FontSmall, Muted);
	UBorder* Chip = Round(WidgetTree, MenuChip, 999.f, Card);
	Chip->SetPadding(FMargin(14.f, 8.f));
	Add(Top, Chip, false, 20.f);
	// Gear: opens the settings from every page; a line drawing, not a glyph (the UI font has none)
	GearButton = Round(WidgetTree, Sized(WidgetTree, Paint(&UWLHudWidget::PaintGear), 18.f, 18.f), 19.f, Card);
	GearButton->SetPadding(FMargin(10.f, 10.f)); // 38 units, round
	Add(Top, GearButton, false, 12.f);
	Add(Column, Top);

	UBorder* TopRule = WidgetTree->ConstructWidget<UBorder>();
	TopRule->SetBrushColor(Hairline);
	Add(Column, Sized(WidgetTree, TopRule, 0.f, 1.f), 14.f);

	// Page head: a 22 x 3 dash in front of the eyebrow, then the headline and one line of lead
	UHorizontalBox* Eyebrow = WidgetTree->ConstructWidget<UHorizontalBox>();
	Add(Eyebrow, Sized(WidgetTree, Paint(&UWLHudWidget::PaintEyebrowDash), 22.f, 3.f));
	Add(Eyebrow, MenuEyebrow = Text(11, VioletInk, true), false, 10.f);
	Add(Column, Eyebrow, 18.f);
	Add(Column, MenuTitle = Text(FontTitle, Ink, true), 6.f);
	MenuLead = Text(FontLead, Muted);
	MenuLead->SetAutoWrapText(true);
	Add(Column, MenuLead, 6.f);

	// Content row: the page body left, a rounded map card right (the rider stands there in garage and start)
	UHorizontalBox* MainRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	Add(Column, MainRow, 20.f)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	UVerticalBox* Main = WidgetTree->ConstructWidget<UVerticalBox>();
	// Settings tabs (18.3, 24.6) sit above the body as pills, so the head stays at the same height on every
	// page; only the gaps between the pills carry padding, no indent in front of the first one
	UHorizontalBox* Tabs = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (int32 i = 0; i < AWLHud::SettingsTabCount; ++i)
	{
		UBorder* Pill = Round(WidgetTree, TabLabels.Add_GetRef(Text(FontTab, Muted, true)), 999.f, Card, 1.5f,
			FLinearColor::Transparent);
		Pill->SetPadding(FMargin(14.f, 8.f));
		TabPills.Add(Pill);
		Add(Tabs, Pill, false, i ? 8.f : 0.f);
	}
	MenuTabs = Tabs;
	Add(Main, Tabs);
	// Summary (18.6): distance, time and power as three tiles above the detail rows
	UHorizontalBox* Cards = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (int32 i = 0; i < 3; ++i)
	{
		UVerticalBox* Tile = WidgetTree->ConstructWidget<UVerticalBox>();
		Add(Tile, SummaryCardLabels.Add_GetRef(Text(FontSmall, Muted)));
		Add(Tile, SummaryCardValues.Add_GetRef(Text(FontRow, Ink, true)), 4.f);
		SummaryCardValues.Last()->SetAutoWrapText(true); // long distances wrap below the card width instead of clipping
		UBorder* TileCard = Round(WidgetTree, Tile, 14.f, Card);
		TileCard->SetPadding(FMargin(14.f, 12.f));
		Add(Cards, TileCard, true, i ? 10.f : 0.f)->SetVerticalAlignment(VAlign_Fill);
	}
	SummaryCards = Cards;
	Add(Main, Cards, 14.f);
	// Mode cards (24.3): the five modes as cards in a 3-column grid like the draft – icon tile, name,
	// description and a tick in the corner; the tick stays white and only shows on the accent disc
	UVerticalBox* ModeGrid = WidgetTree->ConstructWidget<UVerticalBox>();
	for (int32 Line = 0; Line < 2; ++Line)
	{
		UHorizontalBox* CardLine = WidgetTree->ConstructWidget<UHorizontalBox>();
		for (int32 Col = 0; Col < (Line ? 2 : 3); ++Col)
		{
			const int32 Index = Line * 3 + Col;
			const FLinearColor Accent = ModeAccent(Index);
			UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>();
			UHorizontalBox* CardHead = WidgetTree->ConstructWidget<UHorizontalBox>();
			UBorder* Icon = Round(WidgetTree, Sized(WidgetTree,
				CardPaint([this, Index](const FWLPainter& P) { PaintModeIcon(P, Index); }), 21.f, 21.f),
				12.f, FMath::Lerp(Card, Accent, 0.16f), 1.f, FMath::Lerp(Card, Accent, 0.35f));
			Icon->SetPadding(FMargin(10.5f));
			Add(CardHead, Icon);
			Add(CardHead, WidgetTree->ConstructWidget<USpacer>(), true);
			UBorder* Check = Round(WidgetTree, Sized(WidgetTree,
				CardPaint([this](const FWLPainter& P) { PaintCardCheck(P); }), 12.f, 12.f), 11.f, Card);
			Check->SetPadding(FMargin(5.f));
			ModeCardChecks.Add(Check);
			Add(CardHead, Check);
			Add(Content, CardHead);
			ModeCardNames.Add(Text(15, Ink, true));
			Add(Content, ModeCardNames.Last(), 14.f);
			ModeCardDescs.Add(Text(12, Muted));
			ModeCardDescs.Last()->SetAutoWrapText(true);
			Add(Content, ModeCardDescs.Last(), 4.f);
			UBorder* CardBorder = Round(WidgetTree, Content, 18.f, Card); // the draft's card radius
			CardBorder->SetPadding(FMargin(20.f));
			ModeCardBorders.Add(CardBorder);
			Add(CardLine, Sized(WidgetTree, CardBorder, 242.f, 0.f), false, Col ? 16.f : 0.f)
				->SetVerticalAlignment(VAlign_Fill); // both cards of a line share the taller height
		}
		Add(ModeGrid, CardLine, Line ? 16.f : 0.f);
	}
	ModeCards = ModeGrid;
	Add(Main, ModeCards, 16.f);
	// 90.1: the worlds page is a stage and a strip. The stage shows the selected world's photo with its name,
	// level and progress on a dark plate; the strip below holds a window of thumbnails around the selection,
	// so the page takes any number of worlds. Photos are the cards' own brush images (white tint)
	UVerticalBox* WorldPage = WidgetTree->ConstructWidget<UVerticalBox>();
	UOverlay* Stage = WidgetTree->ConstructWidget<UOverlay>();
	WorldStagePhoto = Round(WidgetTree, nullptr, 18.f, FLinearColor::White);
	UOverlaySlot* PhotoSlot = Stage->AddChildToOverlay(WorldStagePhoto);
	PhotoSlot->SetHorizontalAlignment(HAlign_Fill);
	PhotoSlot->SetVerticalAlignment(VAlign_Fill);
	UVerticalBox* Plate = WidgetTree->ConstructWidget<UVerticalBox>();
	UHorizontalBox* PlateHead = WidgetTree->ConstructWidget<UHorizontalBox>();
	WorldStageLevel = Text(11, Ink, true);
	UBorder* LevelPill = Round(WidgetTree, WorldStageLevel, 999.f, Card);
	LevelPill->SetPadding(FMargin(10.f, 4.f));
	Add(PlateHead, LevelPill);
	Add(PlateHead, WorldStageCount = Text(11, FLinearColor(1.f, 1.f, 1.f, 0.8f)), false, 10.f)
		->SetVerticalAlignment(VAlign_Center);
	Add(Plate, PlateHead);
	Add(Plate, WorldStageName = Text(30, FLinearColor::White, true), 6.f);
	Add(Plate, WorldStageStats = Text(13, FLinearColor(1.f, 1.f, 1.f, 0.9f)), 2.f);
	UHorizontalBox* ActionLine = WidgetTree->ConstructWidget<UHorizontalBox>();
	WorldStageAction = Text(12, FLinearColor::White, true);
	WorldStageActionPill = Round(WidgetTree, WorldStageAction, 999.f, Violet, 0.f);
	WorldStageActionPill->SetPadding(FMargin(14.f, 6.f));
	Add(ActionLine, WorldStageActionPill);
	Add(Plate, ActionLine, 12.f);
	UBorder* PlateCard = Round(WidgetTree, Plate, 14.f, FLinearColor(0.01f, 0.015f, 0.04f, 0.62f), 0.f);
	PlateCard->SetPadding(FMargin(18.f, 14.f));
	UOverlaySlot* PlateSlot = Stage->AddChildToOverlay(PlateCard);
	PlateSlot->SetHorizontalAlignment(HAlign_Left);
	PlateSlot->SetVerticalAlignment(VAlign_Bottom);
	PlateSlot->SetPadding(FMargin(18.f));
	Add(WorldPage, WorldStage = Sized(WidgetTree, Stage, 760.f, WorldStageHeight));
	UHorizontalBox* Strip = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (int32 i = 0; i < WorldThumbCount; ++i)
	{
		UVerticalBox* Thumb = WidgetTree->ConstructWidget<UVerticalBox>();
		WorldThumbPhotos.Add(Round(WidgetTree, nullptr, 10.f, FLinearColor::White, 1.f, Hairline));
		Add(Thumb, Sized(WidgetTree, WorldThumbPhotos.Last(), 140.f, 79.f)); // 16:9 like the photos
		WorldThumbNames.Add(Text(12, Ink, true));
		Add(Thumb, WorldThumbNames.Last(), 6.f)->SetHorizontalAlignment(HAlign_Center);
		WorldThumbs.Add(Sized(WidgetTree, Thumb, 140.f, 0.f));
		Add(Strip, WorldThumbs.Last(), false, i ? 15.f : 0.f); // five thumbs and four gaps fill the 760 column
	}
	UOverlay* StripRow = WidgetTree->ConstructWidget<UOverlay>();
	Add(WorldPage, StripRow, 14.f)->SetPadding(FMargin(0.f, 14.f, 0.f, 8.f)); // 8 below: air above "Zurück"
	UOverlaySlot* StripSlot = StripRow->AddChildToOverlay(Strip);
	StripSlot->SetHorizontalAlignment(HAlign_Fill);
	StripSlot->SetVerticalAlignment(VAlign_Fill);
	// 90.1: eleven worlds, five thumbnails — a chevron pill at each end while more worlds lie beyond the
	// window, so the page does not read as a list of five
	const auto Chevron = [&](const TCHAR* Glyph, EHorizontalAlignment Align)
	{
		UTextBlock* GlyphText = Text(18, FLinearColor::White, true);
		GlyphText->SetText(FText::FromString(Glyph));
		UBorder* Pill = Round(WidgetTree, GlyphText, 999.f, FLinearColor(0.01f, 0.015f, 0.04f, 0.55f), 0.f);
		Pill->SetPadding(FMargin(9.f, 1.f));
		UOverlaySlot* Slot = StripRow->AddChildToOverlay(Pill);
		Slot->SetHorizontalAlignment(Align);
		Slot->SetVerticalAlignment(VAlign_Center);
		Slot->SetPadding(FMargin(6.f, 0.f));
		return static_cast<UWidget*>(Pill);
	};
	WorldStripLeft = Chevron(TEXT("‹"), HAlign_Left);
	WorldStripRight = Chevron(TEXT("›"), HAlign_Right);
	Show(WorldStripLeft, false);
	Show(WorldStripRight, false);
	WorldCards = WorldPage;
	Add(Main, WorldCards, 16.f);
	// Route cards (24.5): type badge, name, length/elevation and a note, three per line
	UVerticalBox* RouteGrid = WidgetTree->ConstructWidget<UVerticalBox>();
	for (int32 Line = 0; Line < RouteCardCount / 3; ++Line)
	{
		UHorizontalBox* RouteLine = WidgetTree->ConstructWidget<UHorizontalBox>();
		for (int32 Col = 0; Col < 3; ++Col)
		{
			UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>();
			// Badge stays as wide as its text: left in a line with a filler behind it
			UHorizontalBox* BadgeRow = WidgetTree->ConstructWidget<UHorizontalBox>();
			RouteCardBadgeTexts.Add(Text(10, Ink, true));
			RouteCardBadges.Add(Round(WidgetTree, RouteCardBadgeTexts.Last(), 999.f, Card, 1.f, Hairline));
			RouteCardBadges.Last()->SetPadding(FMargin(8.f, 2.f));
			Add(BadgeRow, RouteCardBadges.Last());
			Add(BadgeRow, WidgetTree->ConstructWidget<USpacer>(), true);
			Add(Content, Sized(WidgetTree, BadgeRow, 0.f, 20.f));
			RouteCardNames.Add(Text(15, Ink, true));
			RouteCardNames.Last()->SetAutoWrapText(true);
			Add(Content, RouteCardNames.Last(), 10.f);
			RouteCardStats.Add(Text(12, Muted));
			RouteCardStats.Last()->SetAutoWrapText(true);
			Add(Content, RouteCardStats.Last(), 4.f);
			UBorder* RouteBorder = Round(WidgetTree, Content, 18.f, Card);
			RouteBorder->SetPadding(FMargin(16.f, 14.f));
			RouteCardBorders.Add(RouteBorder);
			Add(RouteLine, Sized(WidgetTree, RouteBorder, 242.f, 0.f), false, Col ? 16.f : 0.f)
				->SetVerticalAlignment(VAlign_Fill);
		}
		Add(RouteGrid, RouteLine, Line ? 16.f : 0.f);
	}
	RouteCards = RouteGrid;
	Add(Main, RouteCards, 16.f);
	// Selection bar: the world and route the next Enter starts, tinted like the draft's load bar
	RouteBarText = Text(13, Ink);
	RouteBar = Round(WidgetTree, RouteBarText, 14.f, Card, 1.f, Hairline);
	RouteBar->SetPadding(FMargin(16.f, 12.f));
	Add(Main, RouteBar, 12.f);
	// Device cards (24.7): power, cadence, heart rate and control ("Leistung", "Trittfrequenz", "Puls",
	// "Steuerung") as cards in a 2x2 grid; the rows of these channels stay hidden and the calibration pill
	// sits in the control card
	UVerticalBox* PairGrid = WidgetTree->ConstructWidget<UVerticalBox>();
	for (int32 Line = 0; Line < PairingCardCount / 2; ++Line)
	{
		UHorizontalBox* PairLine = WidgetTree->ConstructWidget<UHorizontalBox>();
		for (int32 Col = 0; Col < 2; ++Col)
		{
			UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>();
			UHorizontalBox* PairHead = WidgetTree->ConstructWidget<UHorizontalBox>();
			PairingCardNames.Add(Text(15, Ink, true));
			Add(PairHead, PairingCardNames.Last());
			Add(PairHead, WidgetTree->ConstructWidget<USpacer>(), true);
			PairingCardBadgeTexts.Add(Text(10, MintInk, true));
			PairingCardBadges.Add(Round(WidgetTree, PairingCardBadgeTexts.Last(), 999.f, Card, 1.f, Hairline));
			PairingCardBadges.Last()->SetPadding(FMargin(9.f, 3.f));
			Add(PairHead, PairingCardBadges.Last());
			Add(Content, PairHead);
			PairingCardValues.Add(Text(FontSmall, Muted));
			PairingCardValues.Last()->SetAutoWrapText(true);
			Add(Content, PairingCardValues.Last(), 6.f);
			if (Line * 2 + Col == PairingCardCount - 1)
			{
				// Calibration (2.6, 24.7): pill in the control card, its rect is the click area of the calibration row
				UHorizontalBox* CalRow = WidgetTree->ConstructWidget<UHorizontalBox>();
				CalibrationText = Text(12, Ink, true);
				CalibrationPill = Round(WidgetTree, CalibrationText, 999.f, Surface2, 1.f, Hairline);
				CalibrationPill->SetPadding(FMargin(14.f, 7.f));
				Add(CalRow, CalibrationPill);
				Add(CalRow, WidgetTree->ConstructWidget<USpacer>(), true);
				Add(Content, CalRow, 10.f);
			}
			UBorder* PairBorder = Round(WidgetTree, Content, 18.f, Card);
			PairBorder->SetPadding(FMargin(16.f, 14.f));
			PairingCardBorders.Add(PairBorder);
			Add(PairLine, Sized(WidgetTree, PairBorder, 372.f, 0.f), false, Col ? 16.f : 0.f)
				->SetVerticalAlignment(VAlign_Fill);
		}
		Add(PairGrid, PairLine, Line ? 16.f : 0.f);
	}
	PairingCards = PairGrid;
	Add(Main, PairingCards, 16.f);
	// Workout tiles (24.9): a strip of four category tiles – preview image, name, description – above the
	// picker; the strip shows a window around the selected tile and filters the rows below
	UHorizontalBox* TileLine = WidgetTree->ConstructWidget<UHorizontalBox>();
	// 106.2: a chevron button at each end says that more categories lie beyond the window; a click steps
	// the category (the HUD reads StripArrowRects). Hidden, not collapsed, so the tiles do not jump
	const auto TileChevron = [&](const TCHAR* Glyph)
	{
		UTextBlock* GlyphText = Text(22, Ink, true);
		GlyphText->SetText(FText::FromString(Glyph));
		UBorder* Button = Round(WidgetTree, GlyphText, 999.f, Card);
		Button->SetPadding(FMargin(10.f, 4.f));
		Button->SetHorizontalAlignment(HAlign_Center);
		Button->SetVerticalAlignment(VAlign_Center);
		return Button;
	};
	WorkoutStripLeft = TileChevron(TEXT("‹"));
	Add(TileLine, WorkoutStripLeft)->SetVerticalAlignment(VAlign_Center);
	for (int32 Tile = 0; Tile < WorkoutTileCount; ++Tile)
	{
		UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>();
		UBorder* Image = Round(WidgetTree, Sized(WidgetTree,
			CardPaint([this, Tile](const FWLPainter& P) { PaintWorkoutTile(P, Tile); }), 0.f, 66.f), 10.f, Surface2);
		WorkoutTileImages.Add(Image);
		Add(Content, Image);
		WorkoutTileNames.Add(Text(15, Ink, true));
		Add(Content, WorkoutTileNames.Last(), 10.f);
		WorkoutTileDescs.Add(Text(12, Muted));
		WorkoutTileDescs.Last()->SetAutoWrapText(true);
		Add(Content, WorkoutTileDescs.Last(), 3.f);
		UBorder* TileCard = Round(WidgetTree, Content, 16.f, Card);
		TileCard->SetPadding(FMargin(12.f));
		WorkoutTileCards.Add(TileCard);
		WorkoutTileProfiles.AddDefaulted();
		WorkoutTileBars.AddDefaulted();
		// 106.2: the tiles share the width the chevron buttons leave
		Add(TileLine, TileCard, true, Tile ? 12.f : 10.f)
			->SetVerticalAlignment(VAlign_Fill); // all four tiles share the tallest height
	}
	WorkoutStripRight = TileChevron(TEXT("›"));
	Add(TileLine, WorkoutStripRight, false, 10.f)->SetVerticalAlignment(VAlign_Center);
	WorkoutTiles = TileLine;
	Add(Main, WorkoutTiles, 16.f);
	Show(WorkoutTiles, false);

	// Account (11.6): a real text box above the rows. The key table cannot type "@" – which key carries it
	// depends on the keyboard layout. The selected field row hands the box the keyboard, Enter gives it back.
	AccountBox = WidgetTree->ConstructWidget<UEditableTextBox>();
	AccountBox->OnTextCommitted.AddDynamic(this, &UWLHudWidget::OnAccountCommitted);
	AccountBox->SetSelectAllTextWhenFocused(true);
	AccountBox->SetClearKeyboardFocusOnCommit(false); // the widget decides where the focus goes back to
	{
		FEditableTextBoxStyle Style = AccountBox->GetWidgetStyle();
		Style.TextStyle.SetFont(FCoreStyle::GetDefaultFontStyle("Regular", FontRow));
		Style.TextStyle.SetColorAndOpacity(FSlateColor(Ink));
		Style.ForegroundColor = FSlateColor(Ink);
		Style.FocusedForegroundColor = FSlateColor(Ink);
		AccountBox->SetWidgetStyle(Style);
	}
	UVerticalBox* AccountText = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(AccountText, AccountFieldLabel = Text(FontSmall, Muted), 4.f);
	Add(AccountText, AccountBox);
	UBorder* AccountField = Round(WidgetTree, AccountText, 14.f, Surface2);
	AccountField->SetPadding(FMargin(14.f, 10.f));
	AccountCard = Sized(WidgetTree, AccountField, 760.f, 0.f);
	Add(Main, AccountCard, 14.f);
	AccountCard->SetVisibility(ESlateVisibility::Collapsed);

	for (int32 i = 0; i < AWLHud::MaxMenuRows; ++i)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		// The mark stays empty on every other page; on the world list it carries the world's accent
		RowMarks.Add(Box(WidgetTree, nullptr, FLinearColor::Transparent));
		Add(Row, Sized(WidgetTree, RowMarks.Last(), 3.f, 18.f));
		// The label sits in a stack so the device list can put the info on a second line under the name (59.1)
		UVerticalBox* Stack = WidgetTree->ConstructWidget<UVerticalBox>();
		Add(Stack, RowLabels.Add_GetRef(Text(FontRow, Ink)));
		// 115.1: long names (the heart-rate sessions) end with an ellipsis instead of running under the profile bars;
		// the ellipsis needs a clip rect, which the label only gets with ClipToBounds
		RowLabels.Last()->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		RowLabels.Last()->SetClipping(EWidgetClipping::ClipToBounds);
		Add(Stack, RowInfos.Add_GetRef(Text(FontSmall, Muted)), 2.f);
		RowInfos.Last()->SetVisibility(ESlateVisibility::Collapsed);
		Add(Row, Stack, true, 10.f);
		// Workout rows carry the session's profile in front of the duration (24.9); hidden everywhere else
		RowPreviews.Add(CardPaint([this, i](const FWLPainter& P) { PaintRowPreview(P, i); }));
		RowProfiles.AddDefaulted();
		RowDownloads.Add(-1.f);
		Add(Row, Sized(WidgetTree, RowPreviews.Last(), 64.f, 20.f), false, 12.f);
		Add(Row, RowValues.Add_GetRef(Text(FontRow, Muted)), false, 20.f);
		UBorder* Cell = Round(WidgetTree, Row, 14.f, Card);
		Cell->SetPadding(FMargin(12.f, 8.f));
		RowCells.Add(Cell);
		Add(Main, Cell, i ? 4.f : 12.f);
	}
	// Footer (18.7): a fine rule separates the key help from the rows
	UBorder* FootRule = WidgetTree->ConstructWidget<UBorder>();
	FootRule->SetBrushColor(Hairline);
	Add(Main, Sized(WidgetTree, FootRule, 0.f, 1.f), 16.f);
	Add(Main, MenuHelp = Text(FontSmall, Muted), 8.f);
	MenuHelp->SetAutoWrapText(true); // the detail level description is long
	Add(MainRow, Sized(WidgetTree, Main, 760.f, 0.f))->SetVerticalAlignment(VAlign_Top);

	// Right column (55.1): the world's photo on the routes page, the map below it. The photo is the card's
	// own brush image, rounded like the other surfaces; white tint, so it shows in its own colours
	UVerticalBox* RightColumn = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(MainRow, RightColumn, false, 28.f)->SetVerticalAlignment(VAlign_Top);
	MenuWorldShotCard = Round(WidgetTree, nullptr, 18.f, FLinearColor::White);
	MenuWorldShot = Sized(WidgetTree, MenuWorldShotCard, 460.f, 259.f); // 16:9 like the photos
	// 16 above, level with the cards, and 16 below as the gap to the map; a collapsed slot drops both
	Add(RightColumn, MenuWorldShot)->SetPadding(FMargin(0.f, 16.f, 0.f, 16.f));
	// 54.10: the HUD page's preview takes the photo's place, same size, so the column keeps its height
	UBorder* PreviewCard = Round(WidgetTree, Paint(&UWLHudWidget::PaintHudPreview), 18.f, Card);
	PreviewCard->SetPadding(FMargin(8.f));
	MenuHudPreview = Sized(WidgetTree, PreviewCard, 460.f, 259.f); // the painter fits a 16:9 screen inside
	Add(RightColumn, MenuHudPreview)->SetPadding(FMargin(0.f, 16.f, 0.f, 16.f));
	// 56.2: the mode page explains the marked mode here, in the map's place (the map never shows there)
	UVerticalBox* ModeInfoBox = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(ModeInfoBox, ModeInfoTitle = Text(22, Ink, true));
	Add(ModeInfoBox, ModeInfoText = Text(15, Muted), 10.f);
	ModeInfoText->SetAutoWrapText(true);
	UBorder* ModeInfoCard = Round(WidgetTree, ModeInfoBox, 18.f, Card);
	ModeInfoCard->SetPadding(FMargin(24.f));
	ModeInfo = Sized(WidgetTree, ModeInfoCard, 460.f, 0.f);
	Add(RightColumn, ModeInfo)->SetPadding(FMargin(0.f, 16.f, 0.f, 16.f));
	// Map on a white card, the map itself is dark; shown on the route and summary pages and in the pause
	// menu, hidden elsewhere (82.2)
	UBorder* MapCard = Round(WidgetTree, Paint(&UWLHudWidget::PaintMap), 18.f, Card);
	MapCard->SetPadding(FMargin(12.f));
	MenuMap = Sized(WidgetTree, MapCard, 460.f, 460.f);
	Add(RightColumn, MenuMap); // photo, gap and map end at about 990 of the 1080 units below the headline
}

// Account (11.6): every commit – Enter or leaving the field – keeps what was typed, so nothing is lost;
// Enter then hands the keyboard back to the menu.
bool UWLHudWidget::IsTypingAccount() const
{
	return AccountBox && AccountBox->HasKeyboardFocus();
}

void UWLHudWidget::OnAccountCommitted(const FText& Text, ETextCommit::Type Commit)
{
	if (!Hud)
	{
		return;
	}
	if (AccountFocusedRow == 1)
	{
		Hud->AccountEmailDraft = Text.ToString();
	}
	else if (AccountFocusedRow == 2)
	{
		Hud->AccountPasswordDraft = Text.ToString();
	}
	else if (AccountFocusedRow == 3)
	{
		Hud->StravaClientIdDraft = Text.ToString();
	}
	else if (AccountFocusedRow == 4)
	{
		Hud->StravaSecretDraft = Text.ToString();
	}
	if (Commit == ETextCommit::OnEnter)
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

FString UWLHudWidget::KeyHelp() const
{
	FString Text;
	for (const TCHAR* Line : WLSettings::HelpLines())
	{
		if (!Text.IsEmpty())
		{
			Text += TEXT("\n");
		}
		Text += T(Line);
	}
	return Text;
}

FString UWLHudWidget::RouteInfo(const AWLBike& Bike) const
{
	const AWLRoad* Road = Bike.GetRoad();
	if (!Road || !Road->GetRoutes().IsValidIndex(Road->GetActiveRoute()))
	{
		return FString();
	}
	const FWLRoute& R = Road->GetRoutes()[Road->GetActiveRoute()];
	FString Info = FString::Printf(TEXT("%s · %s · %s"), *R.Name, *WLSettings::Distance(R.LengthM / 1000.f), *WLSettings::Elevation(R.ElevationM));
	if (!R.bFree && Road->GetLeadInLengthM() > 0.f)
	{
		Info += FString::Printf(TEXT(" · %s %s"), T(TEXT("Zubringer")), *WLSettings::Distance(Road->GetLeadInLengthM() / 1000.f));
	}
	return Info;
}

const AWLBike* UWLHudWidget::GetBike() const
{
	return Cast<AWLBike>(GetOwningPlayerPawn());
}

void UWLHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	EnsureMapTexture();
	const AWLBike* Bike = GetBike();
	Show(WidgetTree->RootWidget, Bike && Hud && Hud->bShowHUD); // "showhud" still hides it
	if (!Bike || !Hud)
	{
		return;
	}
	// Loading screen: visible while the world builds, the new level loads or the content gate runs (130.3)
	const bool bGate = Hud->bContentGate;
	const bool bLoading = bGate || Hud->LoadingUntil > GetWorld()->GetUnpausedTimeSeconds(); // menus pause world time
	Show(LoadingPanel, bLoading);
	if (bGate)
	{
		SetText(LoadingBrand, FString(TEXT("Wattlands")));
		const bool bFailed = Hud->bContentFailed;
		SetText(LoadingTitle, FString(bFailed ? T(TEXT("Inhalte konnten nicht geladen werden")) : T(TEXT("Inhalte werden geladen"))));
		const bool bSizes = Hud->ContentTotalBytes > 0;
		if (bSizes)
		{
			// KB below one MB, so a small test pack does not read "0 / 0 MB"
			const bool bKb = Hud->ContentTotalBytes < (1 << 20);
			const int64 Done = Hud->ContentDoneBytes() >> (bKb ? 10 : 20);
			const int64 Total = Hud->ContentTotalBytes >> (bKb ? 10 : 20);
			SetText(LoadingInfo, bKb
				? WLSettings::Format(TEXT("{0} / {1} KB"), { FString::FromInt(int32(Done)), FString::FromInt(int32(Total)) })
				: WLSettings::Format(TEXT("{0} / {1} MB"), { FString::FromInt(int32(Done)), FString::FromInt(int32(Total)) }));
		}
		else
		{
			SetText(LoadingInfo, FString());
		}
		Show(LoadingInfo, bSizes);
		SetText(LoadingHint, FString(bFailed ? T(TEXT("Enter: erneut versuchen   Esc: beenden")) : T(TEXT("Lädt …"))));
		Show(LoadingHint, true);
	}
	else if (bLoading)
	{
		SetText(LoadingBrand, FString(TEXT("Wattlands")));
		SetText(LoadingTitle, Hud->LoadingWorld);
		// Before loading the road still belongs to the old world; then only the hint remains
		SetText(LoadingInfo, Hud->bLoadingLevel ? RouteInfo(*Bike) : FString());
		Show(LoadingInfo, Hud->bLoadingLevel);
		SetText(LoadingHint, FString(T(TEXT("Lädt …"))));
		Show(LoadingHint, !Hud->bLoadingLevel);
	}
	// ponytail: all texts rebuilt every frame (a few µs layout each); invalidation box if the HUD shows up in the profile
	const UWLProfile& Rider = UWLProfile::Get();
	// 50.3: the mask of the ride mode decides what is drawn, one bit per element; HudMode is only the
	// main switch now (2 = off). Nothing on hides the whole ride layer, its click areas with it
	const int32 HudMode = FMath::Clamp(Rider.HudMode, 0, 2);
	const uint16 Mask = Rider.DevHudMask >= 0
		? uint16(Rider.DevHudMask)
		: WLHudElements::Clean(Rider.HudShown[int32(Hud->CurrentHudMode())]);
	auto On = [Mask](EWLHudElement Element) { return WLHudElements::Shows(Mask, Element); };
	// Everything on the ride layer hides together
	const bool bRideVisible = AWLHud::RideLayerVisible(Hud->bShowHUD, HudMode, Hud->IsMenuOpen(), Bike->InPhotoMode(), bLoading)
		&& WLHudElements::AnyShown(Mask);
	Show(PowerPanel, On(EWLHudElement::Power));
	Show(MiniMap, On(EWLHudElement::MapTitle));
	Show(WorldTitle, On(EWLHudElement::MapTitle));
	Show(ChipBar, On(EWLHudElement::Chips));
	// The profile always covers 1 km; in miles that reads 0.6 mi
	SetText(ProfileLabel, WLSettings::Format(TEXT("nächste {0}"), { WLSettings::Distance(1.f, WLSettings::Imperial() ? 1 : 0) }));
	SetText(RouteLabel, T(TEXT("Runde")));
	// 36.3: chips, dropup and the click areas the HUD reads
	TickBar(MyGeometry, bRideVisible && On(EWLHudElement::Chips));
	// Power and W/kg as a 3 s average, otherwise the number jumps with every pedal stroke
	const float Watts3s = Bike->GetWatts3s();
	const float HeartRate = Bike->GetHeartRate();
	SetText(Watts, FString::Printf(TEXT("%.0f W"), Watts3s));
	Show(PulseLine, On(EWLHudElement::Pulse));
	Show(ComputerPanel, On(EWLHudElement::Computer));
	// Power and heart rate in their zone color (heart zones from the profile's maximum rate)
	const int32 PowerZone = WLWorkout::Zone(Watts3s / FMath::Max(Rider.FtpW, 1.f));
	Watts->SetColorAndOpacity(FSlateColor(ZoneColor(*St, PowerZone)));
	const int32 HrZone = WLWorkout::HeartZone(HeartRate, UWLProfile::Get().MaxHeartRate);
	SetText(PulseLine, WLSettings::Format(TEXT("Puls {0}{1}"), { HeartRate > 0.f ? WLSettings::Num(HeartRate) : FString(TEXT("–")),
		HrZone > 0 ? FString::Printf(TEXT(" · Z%d"), HrZone) : FString() }));
	PulseLine->SetColorAndOpacity(FSlateColor(HrZone > 0 ? ZoneColor(*St, HrZone + 1) : St->Muted));
	// Heart rate panel (24.3): only with a sensor; the trace sits under the value
	Show(PulsePanel, On(EWLHudElement::Pulse) && HeartRate > 0.f);
	if (HeartRate > 0.f)
	{
		SetText(PulseValue, WLSettings::Format(TEXT("Puls {0}{1}"), { WLSettings::Num(HeartRate),
			HrZone > 0 ? FString::Printf(TEXT(" · Z%d"), HrZone) : FString() }));
		PulseValue->SetColorAndOpacity(FSlateColor(HrZone > 0 ? ZoneColor(*St, HrZone + 1) : St->Muted));
	}
	SetText(PowerLine, WLSettings::Format(TEXT("{0} W/kg   {1} U/min   {2}"), { WLSettings::Num(Watts3s / Rider.WeightKg, 1),
		WLSettings::Num(Bike->GetCadence()), Bike->IsTrainerActive() ? FString(T(TEXT("Trainer"))) : FString(T(TEXT("Tastatur"))) }));
	const int32 Level = Rider.Level();
	SetText(LevelLine, Level >= 100 ? FString(T(TEXT("Level 100 · Maximum")))
		: FString::Printf(TEXT("Level %d · %d/%d XP"), Level, Rider.XpInLevel(), Rider.XpForNextLevel()));
	SetText(PointsLine, WLSettings::Format(TEXT("{0} Watt-Punkte"), { WLSettings::Num(Rider.WattPoints) }));
	// Only show badges once there is one; otherwise the header stays clear
	const int32 BadgeCount = Rider.BadgeCount();
	Show(BadgeLine, BadgeCount > 0);
	SetText(BadgeLine, WLSettings::Format(TEXT("{0} Abzeichen"), { WLSettings::Num(BadgeCount) }));
	// Power-up: running with remaining time, otherwise the stock as a button (36.5)
	const EWLPowerUp PowerUpActive = Bike->GetPowerUpActive();
	const EWLPowerUp PowerUpHeld = Bike->GetPowerUpHeld();
	Show(PowerUpLine, PowerUpActive != EWLPowerUp::None);
	Show(PowerUpButton, PowerUpHeld != EWLPowerUp::None && bRideVisible);
	if (PowerUpActive != EWLPowerUp::None)
	{
		SetText(PowerUpLine, FString::Printf(TEXT("%s · %.0f s"), T(WLPowerUp::Name(PowerUpActive)), Bike->GetPowerUpRemaining()));
		PowerUpLine->SetColorAndOpacity(FSlateColor(OnSurface(WLPowerUp::Color(PowerUpActive), St->Panel, St->Text)));
	}
	Hud->PowerUpRect = FBox2D();
	if (PowerUpHeld != EWLPowerUp::None && bRideVisible && On(EWLHudElement::Power))
	{
		// Name only, like the running row above it: "Power-up: Windschatten-Boost" wraps to three lines
		// in the 240 units of the pill and runs away from the panel
		SetText(PowerUpText, T(WLPowerUp::Name(PowerUpHeld)));
		const bool bOn = AWLHud::RideActionEnabled(AWLHud::ERideAction::PowerUp, Hud->RideState());
		const FGeometry& Geo = PowerUpButton->GetCachedGeometry();
		const FBox2D Area(Geo.GetAbsolutePosition(), Geo.GetAbsolutePosition() + Geo.GetAbsoluteSize());
		const APlayerController* PC = Hud->GetOwningPlayerController();
		const bool bHover = bOn && PC && PC->ShouldShowMouseCursor() && Area.IsInside(FSlateApplication::Get().GetCursorPos());
		const FLinearColor Surface = bHover ? St->ChipHover : (bOn ? St->Chip : St->ChipOff);
		// The chip is the surface, not the panel: the light chips swallow white and yellow just as well
		PowerUpText->SetColorAndOpacity(FSlateColor(bOn ? OnSurface(WLPowerUp::Color(PowerUpHeld), Surface, St->ChipText) : Dim(St->ChipText, false)));
		Fill(PowerUpButton, Surface);
		Hud->PowerUpRect = Area; // the HUD reads the click here
	}
	SetText(DifficultyLine, WLSettings::Format(TEXT("Trainer-Schwierigkeit {0} %"), { WLSettings::Num(Rider.TrainerDifficultyPct) }));
	SetText(GearLine, WLSettings::Format(TEXT("Gang {0}/{1}"), { WLSettings::Num(Bike->GetGear()), WLSettings::Num(UWLTrainerPower::MaxGear) }));
	Show(GearLine, Bike->IsTrainerActive());
	// The segment timer follows the power panel: the badge, the power-up button and the gear row grow it
	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(SegmentPanel->Slot))
	{
		const float Height = On(EWLHudElement::Power) ? PowerPanel->GetCachedGeometry().GetLocalSize().Y : 0.f;
		const float Top = 30.f + (Height > 1.f ? Height : (On(EWLHudElement::Power) ? 250.f : 0.f)) + 20.f; // 250: until the first layout
		if (!FMath::IsNearlyEqual(CanvasSlot->GetPosition().Y, Top))
		{
			CanvasSlot->SetPosition(FVector2D(CanvasSlot->GetPosition().X, Top));
		}
	}

	const int32 Seconds = FMath::FloorToInt(GetWorld()->GetTimeSeconds());
	SetText(ComputerLines[0], FString::Printf(TEXT("%s%s"), *WLSettings::Speed(Bike->GetSpeedKmh()), Bike->IsSupertuck() ? TEXT("  Tuck") : TEXT("")));
	// 76.1: the film names the place in metres — "at 12345 m" finds a spot again, a km figure does not. It is
	// the lap's kilometre (what -wlstartkm jumps to), and on a lead-in the course's, counted from its start;
	// the distance ridden since the spawn would read 0 m after such a jump
	const float LapCm = Bike->GetLapPositionCm();
	const float MarkCm = FMath::Max(0.f, LapCm >= 0.f ? LapCm : Bike->GetCoursePositionCm());
	SetText(ComputerLines[1], Hud->bMovie
		? FString::Printf(TEXT("%d m"), FMath::RoundToInt(MarkCm / 100.f))
		: WLSettings::Distance(Bike->GetDistanceKm(), 2));
	SetText(ComputerLines[2], WLSettings::Elevation(Bike->GetClimbedM()));
	SetText(ComputerLines[3], FString::Printf(TEXT("%.1f %%"), Bike->GetGradePercent()));
	SetText(ComputerLines[4], FString::Printf(TEXT("%02d:%02d:%02d"), Seconds / 3600, Seconds / 60 % 60, Seconds % 60));
	// 104.20: the frame rate the game really draws, counted over half a second so the number does not flicker.
	// Not into a video (-wlshots/-wlshotsm/-wlframes), and a level-load stall is not a frame rate
	Show(FpsText, On(EWLHudElement::Computer) && !Hud->bMovie && !Hud->FramesTicker.IsValid());
	if (InDeltaTime > 0.25f)
	{
		FpsTime = 0.f;
		FpsFrames = 0;
	}
	else
	{
		FpsTime += InDeltaTime;
		++FpsFrames;
	}
	if (FpsTime >= 0.5f)
	{
		SetText(FpsText, FString::Printf(TEXT("%.0f FPS"), FpsFrames / FpsTime));
		FpsTime = 0.f;
		FpsFrames = 0;
	}

	FWLSegmentStatus Segment;
	const bool bSegment = Bike->GetSegmentStatus(Segment);
	Show(SegmentPanel, bSegment && On(EWLHudElement::Segment));
	if (bSegment)
	{
		SetText(SegmentName, Segment.Name);
		// On paper the pale world colors vanish; darkening keeps the segment's identity. Scaling would
		// also scale the alpha and blend the color back into the paper, so it stays opaque
		FLinearColor Dimmed = Segment.Color * 0.55f;
		Dimmed.A = 1.f;
		SegmentName->SetColorAndOpacity(FSlateColor(St->bLight ? Dimmed : Segment.Color));
		SetText(SegmentClock, Time(Segment.Elapsed));
		if (Segment.Best <= 0.f)
		{
			SetText(SegmentInfo, T(TEXT("Bestzeit: –")));
			SegmentInfo->SetColorAndOpacity(FSlateColor(St->Muted));
		}
		else
		{
			// Running against the pace of the best time, finished against its end time
			const float Delta = Segment.Elapsed - Segment.Best * Segment.Progress;
			SetText(SegmentInfo, FString::Printf(TEXT("Best %s   %s"), *Time(Segment.Best), *DeltaTime(Delta)));
			SegmentInfo->SetColorAndOpacity(FSlateColor(Delta <= 0.f ? St->Good : St->Bad));
		}
	}
	Show(Profile, On(EWLHudElement::Profile1Km) && Bike->GetRoad() && Bike->GetCurrentSpline());
	Show(RouteProfile, On(EWLHudElement::RouteProfile) && Bike->GetRoad() && Bike->GetRoad()->GetRouteLengthM() > 0.f);

	float JunctionM, Side;
	const bool bJunction = Bike->GetJunction(JunctionM, Side);
	Show(JunctionPanel, bJunction && On(EWLHudElement::Junction));
	if (bJunction && Bike->UsesSelfSteer())
	{
		// 86.3: a self-steered bike takes the turn-off when it rides on that side of the road (AWLBike::Tick)
		SetText(JunctionText, FString(T(Side > 0.f ? TEXT("Abzweigung: an den rechten Rand") : TEXT("Abzweigung: links halten"))));
	}
	else if (bJunction)
	{
		const TCHAR* Stay = Bike->GetRoad() && Bike->GetRoad()->IsFreeRide() ? T(TEXT("Geradeaus")) : T(TEXT("Route"));
		SetText(JunctionText, Side > 0.f ? WLSettings::Format(TEXT("{0}: ←    Abzweigung: →"), { Stay })
			: WLSettings::Format(TEXT("{0}: →    Abzweigung: ←"), { Stay }));
	}

	// Race (8.4): countdown, start signal and remaining distance; the results list follows after the finish
	const FWLRace& Race = FWLRace::Get();
	const float RaceTime = GetWorld()->GetTimeSeconds() - Race.GoAt;
	const bool bRaceLine = Race.State == FWLRace::EState::Countdown
		|| (Race.State == FWLRace::EState::Racing && Race.PlayerPlace() == 0);
	Show(RacePanel, bRaceLine && On(EWLHudElement::Race));
	if (Race.State == FWLRace::EState::Countdown)
	{
		// 11.5: online the rider stands until the relay names its gun
		const float ToGo = Race.GoAt - GetWorld()->GetTimeSeconds();
		SetText(RaceLine, Race.bRelay && ToGo > 60.f ? FString(T(TEXT("Warte auf den Server …"))) : FString::FromInt(FMath::CeilToInt(ToGo)));
		RaceLine->SetColorAndOpacity(FSlateColor(St->AccentText));
	}
	else if (bRaceLine)
	{
		const bool bGo = RaceTime < 1.f;
		SetText(RaceLine, bGo ? FString(T(TEXT("Los!")))
			: WLSettings::Format(TEXT("Noch {0}"), { WLSettings::Distance(Bike->GetRaceRemainingM() / 1000.f, 2) }));
		RaceLine->SetColorAndOpacity(FSlateColor(bGo ? St->Good : St->Text));
	}

	// Rider list (8.6): the five nearest bots with gap (+ ahead) and W/kg
	Show(RiderPanel, On(EWLHudElement::Riders));
	if (On(EWLHudElement::Riders))
	{
		// 50.3: the list hangs under the map; without the map it moves up instead of leaving a hole
		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(RiderPanel->Slot))
		{
			const float Top = 30.f + (On(EWLHudElement::MapTitle) ? St->MapSize + 10.f : 0.f);
			if (!FMath::IsNearlyEqual(CanvasSlot->GetPosition().Y, Top))
			{
				CanvasSlot->SetPosition(FVector2D(CanvasSlot->GetPosition().X, Top));
			}
		}
		struct FNearby
		{
			const AWLBike* Bike = nullptr;
			float GapM = 0.f;
		};
		TArray<FNearby> Nearby;
		for (const TWeakObjectPtr<AWLBike>& Other : AWLBike::AllBikes())
		{
			if (!Other.IsValid() || Other.Get() == Bike || Other->GetWorld() != GetWorld())
			{
				continue;
			}
			Nearby.Add({ Other.Get(),
				float(FVector::DotProduct(Other->GetActorLocation() - Bike->GetActorLocation(), Bike->RideForward()) / 100.f) }); // 86.4
		}
		Nearby.Sort([](const FNearby& A, const FNearby& B) { return FMath::Abs(A.GapM) < FMath::Abs(B.GapM); });
		SetText(RiderTitle, T(TEXT("Fahrer in der Nähe")));
		for (int32 i = 0; i < RiderLines.Num(); ++i)
		{
			const bool bRow = i < Nearby.Num();
			Show(RiderLines[i], bRow);
			if (bRow)
			{
				// Their own weight: a rider from the relay reports it in the Hello, bots share the player's
				const AWLBike* Other = Nearby[i].Bike;
				const float OtherKg = Other->IsRemote() ? Other->GetRemoteWeightKg() : Rider.WeightKg;
				SetText(RiderLines[i], FString::Printf(TEXT("%s   %+d m   %s W/kg"), *Other->GetRiderName(),
					FMath::RoundToInt(Nearby[i].GapM), *WLSettings::Num(Other->GetWatts3s() / FMath::Max(OtherKg, 1.f), 1)));
			}
		}
	}

	// Chat (11.4): the newest lines of the relay, the own draft or the last answer under them
	TArray<WLNet::FChatLine> Chat;
	FString ChatInfo;
	if (const UWLNet* Net = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWLNet>() : nullptr)
	{
		Net->GetChatLines(Chat);
		ChatInfo = Net->GetChatInfo();
	}
	TArray<FString> ChatRows;
	for (int32 i = FMath::Max(0, Chat.Num() - 5); i < Chat.Num(); ++i) // six rows, one for the draft
	{
		ChatRows.Add(FString::Printf(TEXT("%s: %s"), *Chat[i].Name, *Chat[i].Text));
	}
	if (Bike->IsTypingChat())
	{
		ChatRows.Add(FString::Printf(TEXT("> %s"), *Bike->GetChatDraft()));
	}
	else if (!ChatInfo.IsEmpty())
	{
		ChatRows.Add(FString(T(*ChatInfo)));
	}
	const bool bChatShown = On(EWLHudElement::Chat) && Rider.bChat && ChatRows.Num() > 0;
	Show(ChatPanel, bChatShown);
	if (bChatShown)
	{
		for (int32 i = 0; i < ChatLines.Num(); ++i)
		{
			const int32 Row = i + ChatRows.Num() - ChatLines.Num(); // the newest line sits at the bottom
			Show(ChatLines[i], ChatRows.IsValidIndex(Row));
			if (ChatRows.IsValidIndex(Row))
			{
				SetText(ChatLines[i], ChatRows[Row]);
				ChatLines[i]->SetColorAndOpacity(FSlateColor(i == ChatLines.Num() - 1 && !Bike->IsTypingChat()
					&& !ChatInfo.IsEmpty() ? St->AccentText : St->Text));
			}
		}
	}

	Show(RideLayer, bRideVisible);
	Show(MenuPanel, Hud->IsMenuOpen());
	Show(HelpPanel, Hud->bShowKeys && !Bike->InPhotoMode());
	if (Hud->bShowKeys)
	{
		SetText(HelpText, KeyHelp());
	}
	// 94.11: the weather names itself once -wlcycle= reaches its four kinds (steps 7 to 10), so the Wandel clip
	// of the demo shows what just changed; the earlier steps only move sun and seasons
	const int32 CycleStep = WLDevCycle::CurrentStep();
	const bool bCycleWeather = CycleStep >= WLDevCycle::NumSteps - WLWeather::NumModes;
	Show(CycleWeatherPanel, bCycleWeather);
	if (bCycleWeather)
	{
		SetText(CycleWeatherText, WLSettings::Format(TEXT("Wetter: {0}"), { WLSettings::T(WLWeather::Name(WLDevCycle::Weather(CycleStep), GetWorld()->GetMapName())) }));
	}
	if (Hud->IsMenuOpen())
	{
		TickMenuPanel(Bike, On(EWLHudElement::Message));
		return;
	}
	// Hidden buttons must not collect clicks, so the workout panel gets the same flag as the layer
	TickWorkout(Bike, bRideVisible, On(EWLHudElement::Workout), On(EWLHudElement::Message));
}

// Tech debt #4, out of NativeTick: the open menu, every page; the ride layer is hidden meanwhile. bMessageOn: the
// message line of the ride mode, which stays visible behind the menu. Hud and Bike are set: NativeTick returns before
// without them
void UWLHudWidget::TickMenuPanel(const AWLBike* Bike, bool bMessageOn)
{
	const UWLProfile& Rider = UWLProfile::Get();
	const bool bPause = Hud->Menu == AWLHud::EMenu::Pause;
	// Header of every page: brand, the four steps of the draft and the profile chip (22.1)
	const FLinearColor Accent = AccentFor(Hud->Menu);
	SetText(MenuBrand, TEXT("WATTLANDS"));
	SetText(MenuPath, Hud->MenuPath());
	SetText(MenuChip, WLSettings::Format(TEXT("Level {0} · {1} Watt-Punkte"), { WLSettings::Num(Rider.Level()), WLSettings::Num(Rider.WattPoints) }));
	// Gear: clickable chip in the header, its area is read back by the HUD for the mouse
	{
		const FGeometry& Gear = GearButton->GetCachedGeometry();
		Hud->GearRect = FBox2D(Gear.GetAbsolutePosition(), Gear.GetAbsolutePosition() + Gear.GetAbsoluteSize());
	}
	const bool bGarage = Hud->InGarage(); // the garage is the second settings tab
	const bool bWorlds = Hud->Menu == AWLHud::EMenu::Worlds;
	// The start map has no world: its menu lays out like the garage, the rider stands to the right.
	// 106.3: the world page is the exception — it shows the map of the marked world where the rider stands
	const bool bShowcase = (bGarage || !Bike->GetRoad()) && !bWorlds;
	bMenuShowcase = bShowcase;
	const bool bSummary = Hud->Menu == AWLHud::EMenu::Summary;
	const bool bSettings = Hud->Menu == AWLHud::EMenu::Settings;
	const bool bPairing = Hud->Menu == AWLHud::EMenu::Pairing;
	const bool bDevices = Hud->Menu == AWLHud::EMenu::Devices; // 24.8: device list of one channel
	const bool bHistory = Hud->Menu == AWLHud::EMenu::History;
	const bool bRoutes = Hud->Menu == AWLHud::EMenu::Routes;
	const bool bMode = Hud->Menu == AWLHud::EMenu::Main; // step 2 of the start flow
	const bool bWorkouts = Hud->Menu == AWLHud::EMenu::Workouts;
	// Workout tiles (24.9): the category strip above the picker; the search replaces it with its hits
	const bool bTiles = bWorkouts && Hud->WorkoutQuery.IsEmpty() && !Hud->WorkoutGroups.IsEmpty();
	const bool bProfile = Hud->Menu == AWLHud::EMenu::Profile;
	const bool bRace = Hud->Menu == AWLHud::EMenu::Race;
	const bool bGroup = Hud->Menu == AWLHud::EMenu::Group;
	const bool bFtpTest = Hud->Menu == AWLHud::EMenu::FtpTest;
	const bool bAccount = Hud->Menu == AWLHud::EMenu::Account; // 11.6
	const bool bStrava = Hud->Menu == AWLHud::EMenu::Strava;   // 58.3
	const bool bHudPage = Hud->Menu == AWLHud::EMenu::Hud; // 50.2: the HUD page below the display tab
	// Tabs only exist on the settings page; the active one is a white pill with the violet frame
	Show(MenuTabs, bSettings);
	Show(SummaryCards, bSummary);
	Show(ModeCards, bMode);
	Show(WorldCards, bWorlds);
	Show(RouteCards, bRoutes);
	Show(RouteBar, bRoutes);
	Show(PairingCards, bPairing);
	if (bSettings)
	{
		Hud->TabRects.SetNum(AWLHud::SettingsTabCount);
		for (int32 i = 0; i < TabLabels.Num(); ++i)
		{
			const bool bActive = i == Hud->SettingsTab;
			SetText(TabLabels[i], T(AWLHud::SettingsTabName(i)));
			TabLabels[i]->SetColorAndOpacity(bActive ? Ink : Muted);
			// Active tab: white pill with the violet frame; the pill itself is the click area
			const FLinearColor Fill = bActive ? Card : FLinearColor::Transparent;
			if (!TabPills[i]->GetBrushColor().Equals(Fill))
			{
				TabPills[i]->SetBrushColor(Fill);
			}
			Outline(TabPills[i], bActive ? AccentFor(AWLHud::EMenu::Settings) : FLinearColor::Transparent, 1.5f);
			const FGeometry& Pill = TabPills[i]->GetCachedGeometry();
			Hud->TabRects[i] = FBox2D(Pill.GetAbsolutePosition(), Pill.GetAbsolutePosition() + Pill.GetAbsoluteSize());
		}
	}
	// Garage and start map: the rider stands on the right, so the column stays empty there
	const TArray<AWLHud::FMenuRow> Rows = Hud->MenuRows();
	// 56.2: the marked mode card explains itself on the right; that page has no map (82.2)
	const bool bModeInfo = bMode && !bShowcase && Hud->MenuIndex >= 0 && Hud->MenuIndex < ModeCardCount
		&& Rows.IsValidIndex(Hud->MenuIndex);
	// 82.2: the map belongs to the page that picks a route, to the end-of-ride summary and to the pause menu.
	// The other pages (devices, mode, settings, rides, workouts, profile, race …) leave the right column
	// empty, like the garage already did. 106.3: the world page shows its marked world's whole map there
	const bool bMapPage = bRoutes || bSummary || bPause || bWorlds;
	Show(MenuMap, !bShowcase && bMapPage);
	// 55.1: on the routes page the photo of that world sits above the map
	const FWLWorld* RoutesWorld = bRoutes && !bShowcase ? WLWorldForMap(UGameplayStatics::GetCurrentLevelName(this)) : nullptr;
	UTexture2D* RoutesShot = RoutesWorld ? WorldShot(int32(RoutesWorld - WLWorldList().GetData())) : nullptr;
	if (RoutesShot)
	{
		SetPhoto(MenuWorldShotCard, RoutesShot, 16.f / 9.f, FLinearColor::White, FLinearColor::White);
	}
	Show(MenuWorldShot, RoutesShot != nullptr);
	// 54.10: the preview also shows on the start map, where the HUD page is usually opened; the rider
	// stands below it
	Show(MenuHudPreview, bHudPage);
	Show(ModeInfo, bModeInfo);
	if (bModeInfo)
	{
		SetText(ModeInfoTitle, Rows[Hud->MenuIndex].Label);
		SetText(ModeInfoText, AWLHud::ModeExplanation(Rows[Hud->MenuIndex].Item));
	}
	Hud->SelectedRoute = Rows.IsValidIndex(Hud->MenuIndex) && Rows[Hud->MenuIndex].Item == AWLHud::EItem::Route
		? Rows[Hud->MenuIndex].Gear : INDEX_NONE;
	// Steps (24.2): the page's own step is active, the ones before it are done; settings, garage, summary
	// and the mode's subpages leave all four neutral
	const int32 Step = (bPairing || bDevices) ? StepDevices
		: (bMode || bRace || bGroup || bFtpTest || bWorkouts) ? StepMode
		: bWorlds ? StepWorld
		: bRoutes ? StepRoute : StepNone;
	for (int32 i = 0; i < StepPills.Num(); ++i)
	{
		const bool bActive = i + 1 == Step;
		const bool bDone = i + 1 < Step;
		StepPills[i]->SetBrushColor(bActive ? Card : Surface2);
		StepBadges[i]->SetBrushColor(bActive ? Violet : bDone ? FLinearColor(Mint.R, Mint.G, Mint.B, 0.18f) : Surface3);
		StepNumbers[i]->SetColorAndOpacity(bActive ? FLinearColor::White : bDone ? MintInk : Muted);
		StepLabels[i]->SetColorAndOpacity(bActive ? Ink : bDone ? Muted : Muted2);
	}
	// Page head: the eyebrow names the step, the headline the task, the lead explains it in one line
	SetText(MenuEyebrow, (bPairing || bDevices) ? T(TEXT("Schritt 1 · Geräte"))
		: (bMode || bRace || bGroup || bFtpTest || bWorkouts) ? T(TEXT("Schritt 2 · Modus"))
		: bWorlds ? T(TEXT("Schritt 3 · Welt"))
		: bRoutes ? T(TEXT("Schritt 4 · Strecke"))
		: bGarage ? T(TEXT("Garage"))
		: (bSettings || bHudPage) ? T(TEXT("Einstellungen"))
		: (bProfile || bAccount || bStrava) ? T(TEXT("Profil"))
		: bHistory ? T(TEXT("Fahrten"))
		: bSummary ? T(TEXT("Fahrt beendet"))
		: bPause ? T(TEXT("Pause")) : T(TEXT("Start")));
	SetText(MenuTitle, bGarage ? T(TEXT("Garage"))
		: bSummary ? FString(T(FWLRace::Get().State == FWLRace::EState::Finished ? TEXT("Rennen beendet") : TEXT("Fahrt beendet")))
		: bSettings ? T(TEXT("Einstellungen"))
		: bHudPage ? T(TEXT("HUD"))
		: bPairing ? T(TEXT("Alles bereit?"))
		: bDevices ? T(Hud->DeviceChannel == WLBle::EChannel::Power ? TEXT("Leistung")
			: Hud->DeviceChannel == WLBle::EChannel::Cadence ? TEXT("Trittfrequenz") : TEXT("Puls"))
		: bMode ? T(TEXT("Wie willst du fahren?"))
		: bWorlds ? T(TEXT("Wähle deine Welt"))
		: bRoutes ? T(TEXT("Strecken"))
		: bWorkouts ? T(TEXT("Workout"))
		: bProfile ? T(TEXT("Profil"))
		: bAccount ? T(TEXT("Konto"))
		: bStrava ? TEXT("Strava")
		: bRace ? T(TEXT("Rennen"))
		: bGroup ? T(TEXT("Gruppenfahrt"))
		: bFtpTest ? T(TEXT("FTP-Test"))
		: bHistory ? T(TEXT("Fahrten"))
		: bPause ? T(TEXT("Pause")) : T(TEXT("Wattlands")));
	SetText(MenuLead, bGarage ? T(TEXT("Rahmen, Laufräder und Trikots: alles, was du zum Fahren brauchst."))
		: bSummary ? T(TEXT("Entfernung, Zeit und Leistung deiner letzten Fahrt."))
		: bSettings ? T(TEXT("Profil, Garage, Trainer, Anzeige und Grafik an einer Stelle."))
		: bHudPage ? T(TEXT("Was der Bildschirm beim Fahren zeigt – je Fahrmodus einzeln."))
		: bPairing ? T(TEXT("Verbinde deine Geräte – oder starte direkt im Testmodus."))
		: bDevices ? T(TEXT("Geräte in Reichweite. Enter wählt eines aus, die Leertaste schaltet den Autoconnect des gewählten Geräts, D trennt die Verbindung."))
		: bMode ? T(TEXT("Freie Fahrt, Workout, FTP-Test, Rennen oder Gruppenfahrt – der Modus bestimmt, was auf der Strecke passiert."))
		: bWorlds ? T(TEXT("Jede Welt bringt eigene Strecken mit – gesperrte Welten öffnen sich mit deinem Level."))
		: bRoutes ? (Hud->PickMode == AWLHud::EWizardMode::Race ? T(TEXT("Wähle eine Strecke – das Rennen startet danach."))
			: Hud->PickMode == AWLHud::EWizardMode::Group ? T(TEXT("Wähle eine Strecke – die Gruppenfahrt startet danach."))
			: T(TEXT("Wähle eine Strecke – mit Enter startet dein Modus auf ihr.")))
		: bWorkouts ? T(TEXT("Strukturierte Einheiten mit Zielwatt – von locker bis Schwelle."))
		: bProfile ? T(TEXT("Gewicht, FTP und Erfolge: die Zahlen hinter deiner Leistung."))
		: bAccount ? T(TEXT("Anmelden oder registrieren – mit einem Konto fährst du online mit."))
		: bStrava ? T(TEXT("Deine eigene API-Anwendung unter strava.com/settings/api (Callback-Domain „localhost“): Client-ID und Secret eintragen, dann im Browser bestätigen."))
		: bRace ? T(TEXT("Fahre gegen andere Fahrer und kämpfe um die Platzierung."))
		: bGroup ? T(TEXT("Fahre mit anderen in der Gruppe, im Windschatten."))
		: bFtpTest ? T(TEXT("Ermittle deine Schwelle in einer geführten Testfahrt."))
		: bHistory ? (WLSettings::PrivateServices() ? T(TEXT("Deine letzten Fahrten: ansehen oder zu Strava hochladen.")) : T(TEXT("Deine letzten Fahrten.")))
		: bPause ? T(TEXT("Die Fahrt steht. Zurück ins Menü oder weiterfahren."))
		: T(TEXT("Geräte, Modus, Welt, Strecke – wähle, was du heute fährst.")));
	if (bSummary)
	{
		for (int32 i = 0; i < SummaryCardLabels.Num() && Hud->SummaryTop.IsValidIndex(i); ++i)
		{
			SetText(SummaryCardLabels[i], Hud->SummaryTop[i].Label);
			SetText(SummaryCardValues[i], Hud->SummaryTop[i].Value);
		}
	}
	// On the graphics row the help explains the level
	const bool bDetail = Rows.IsValidIndex(Hud->MenuIndex) && Rows[Hud->MenuIndex].Item == AWLHud::EItem::Detail;
	// 69.5: a download world can be removed with Entf, on the stage or on a row whose world is installed
	const UWLWorldStore* Store = Hud->GetGameInstance() ? Hud->GetGameInstance()->GetSubsystem<UWLWorldStore>() : nullptr;
	const int32 RemovableRow = Rows.IsValidIndex(Hud->MenuIndex) ? Hud->MenuIndex : INDEX_NONE;
	const bool bRemovable = bWorlds && RemovableRow != INDEX_NONE
		&& ((Rows[RemovableRow].Item == AWLHud::EItem::World && WLWorldList().IsValidIndex(Rows[RemovableRow].Gear)
				&& WLWorldList()[Rows[RemovableRow].Gear].bDownloadable)
			|| (Rows[RemovableRow].Item == AWLHud::EItem::WorldDownload && Store
				&& Store->GetInstalled().ContainsByPredicate([&Rows, RemovableRow](const FWLWorld& W) { return W.Map == Rows[RemovableRow].Key; })
				&& (WLWorldStore::EState(Rows[RemovableRow].Gear) == WLWorldStore::EState::Installed
					|| WLWorldStore::EState(Rows[RemovableRow].Gear) == WLWorldStore::EState::NeedsUpdate
					|| WLWorldStore::EState(Rows[RemovableRow].Gear) == WLWorldStore::EState::Failed)));
	// The mode pages list facts above their start row; only the start row names Enter
	const AWLHud::EItem SelItem = Rows.IsValidIndex(Hud->MenuIndex) ? Rows[Hud->MenuIndex].Item : AWLHud::EItem::Header;
	// Workout picker: help shows description and blocks of the selected session (empty on "Back")
	const FString WorkoutHint = bWorkouts && Rows.IsValidIndex(Hud->MenuIndex) ? Hud->WorkoutHelp(Rows[Hud->MenuIndex]) : FString();
	SetText(MenuHelp, bHistory
		? FString(WLSettings::PrivateServices() ? T(TEXT("Enter: zu Strava hochladen   Mausrad/Bild: blättern   Esc/M: zurück"))
			: T(TEXT("Mausrad/Bild: blättern   Esc/M: zurück")))
		: bWorlds ? (bRemovable // Enter: the stage's pill says it; Entf only matters for a download world
			? FString(T(TEXT("Links/rechts: Welt wählen   Entf: Welt entfernen   Esc/M: zurück")))
			: FString(T(TEXT("Links/rechts: Welt wählen   Esc/M: zurück"))))
		// A race runs one lap of the world and a group ride starts at the line: the mode, not the route, decides
		: bRoutes ? (Hud->PickMode == AWLHud::EWizardMode::Race
			? FString(T(TEXT("Enter: Rennen starten (eine Runde der Welt)   Esc/M: zurück")))
			: Hud->PickMode == AWLHud::EWizardMode::Group
				? FString(T(TEXT("Enter: Gruppenfahrt starten   Esc/M: zurück")))
			// 84.1: a fixed course offers start points, so left/right has a job here (only on a route card)
			: SelItem == AWLHud::EItem::Route
				&& WLStartPoints(UGameplayStatics::GetCurrentLevelName(this)).Num() > 1
					? FString(T(TEXT("Links/rechts: Startpunkt   Enter: auf dieser Strecke starten   Esc/M: zurück")))
					: FString(T(TEXT("Enter: auf dieser Strecke starten   Esc/M: zurück"))))
		: (bAccount || bStrava) ? (SelItem == AWLHud::EItem::AccountEmail || SelItem == AWLHud::EItem::AccountPassword
			|| SelItem == AWLHud::EItem::StravaClientId || SelItem == AWLHud::EItem::StravaSecret
			? FString(T(TEXT("Enter: Feld bearbeiten   Esc/M: zurück")))
			: FString(T(TEXT("Hoch/runter: wählen   Enter: auslösen   Esc/M: zurück"))))
		: bWorkouts ? (Hud->WorkoutQuery.IsEmpty()
			// M is a search letter on this page, so only Esc goes back; typing filters without opening a field.
			// The tiles above the list take left/right (24.9)
			? WorkoutHint.IsEmpty()
				? FString(T(TEXT("Links/rechts: Kategorie   Enter: Welt wählen   Tippen: suchen   Esc: zurück")))
				: WLSettings::Format(TEXT("{0}\nLinks/rechts: Kategorie   Enter: Welt wählen   Tippen: suchen   Esc: zurück"), { WorkoutHint })
			: WorkoutHint.IsEmpty()
				? WLSettings::Format(TEXT("Suche: {0}   Backspace: löschen   Esc: Suche leeren"), { Hud->WorkoutQuery })
				: WLSettings::Format(TEXT("{0}\nSuche: {1}   Backspace: löschen   Esc: Suche leeren   Enter: Welt wählen"),
					{ WorkoutHint, Hud->WorkoutQuery }))
		: (bRace || bGroup || bFtpTest) ? (SelItem == AWLHud::EItem::FtpTest
			? WLSettings::Format(TEXT("{0}\nEnter: Welt wählen   Esc/M: zurück"), { Hud->FtpTestHelp(Rows[Hud->MenuIndex]) })
			: (SelItem == AWLHud::EItem::RaceBots || SelItem == AWLHud::EItem::RaceStrength)
				? FString(T(TEXT("Links/rechts: ändern   Esc/M: zurück")))
				: (SelItem == AWLHud::EItem::Race || SelItem == AWLHud::EItem::GroupRide)
				? FString(T(TEXT("Enter: Welt wählen   Esc/M: zurück")))
				: FString(T(TEXT("Esc/M: zurück"))))
		: bGarage
		? WLSettings::Format(TEXT("Enter: kaufen oder ausrüsten   Watt-Punkte: {0}   Mausrad/Bild: blättern   Esc/M: zurück"), { WLSettings::Num(UWLProfile::Get().WattPoints) })
		: bSummary ? FString(T(TEXT("Enter: zurück zum Hauptmenü")))
		: bHudPage ? FString(T(TEXT("Links/rechts: ändern   Enter: umschalten   Mausrad/Bild: blättern   Esc/M: zurück")))
		: bSettings ? (bDetail
			? WLSettings::Format(TEXT("{0}\nTab: Reiter   Links/rechts: ändern   Esc/M: zurück"),
				{ FString(T(WLDetail::Description(WLDetail::GetShown()))) })
			: FString(T(TEXT("Tab: Reiter   Links/rechts: ändern   Esc/M: zurück"))))
		// The devices page is the root of the start flow: it only offers "back" when opened from somewhere
		: bPairing ? WLSettings::Format(TEXT("Links/rechts: wählen   Enter: Liste oder Kalibrieren{0}"),
			{ Hud->MenuStack.IsEmpty() ? FString() : FString(T(TEXT("   Esc/M: zurück"))) })
		: bDevices ? FString(T(TEXT("Enter: Gerät wählen   Leertaste: Autoconnect an/aus (gewählt)   D: trennen   Esc/M: zurück")))
		: bMode ? WLSettings::Format(TEXT("Hoch/runter: wählen   Enter: öffnen{0}"),
			{ Hud->MenuStack.IsEmpty() ? FString() : FString(T(TEXT("   Esc/M: zurück"))) })
		: WLSettings::Format(TEXT("{0}Hoch/runter: wählen   Links/rechts: ändern   Enter: auslösen (Grafik: automatisch){1}"),
			{ bDetail ? FString::Printf(TEXT("%s\n"), T(WLDetail::Description(WLDetail::GetShown()))) : FString(),
			  bPause ? FString(T(TEXT("   M: weiterfahren")))
			  : (bRoutes || bProfile) ? FString(T(TEXT("   Esc/M: zurück"))) : FString() }));
	Hud->RowRects.Init(FBox2D(), Rows.Num());
	Hud->StepRects.Init(FBox2D(), Rows.Num());
	// More rows than space (garage): show a window around the selection; the garage shows the full window
	// The strip takes five rows' height, so the picker shows fewer rows and scrolls like the garage
	// The device page shows fewer rows as well: its rows carry the info on a second line (59.1)
	const int32 Window = bGarage ? AWLHud::GarageRows
		: bTiles ? AWLHud::WorkoutListRows
		: bDevices ? AWLHud::DeviceRows : AWLHud::MaxMenuRows; // the HUD scrolls by the same window
	// 106.1: the HUD's window, not one centred on the selection: a clicked row stays under the pointer
	Hud->MenuFirst = AWLHud::FollowWindow(Hud->MenuFirst, Hud->MenuIndex, Window, Rows.Num());
	const int32 First = Hud->MenuFirst;
	// 69.5: progress of a downloading world row (Store, see above)
	for (int32 i = 0; i < RowCells.Num(); ++i)
	{
		const int32 Index = First + i;
		// Mode cards (24.3) and the worlds stage (90.1) carry their rows on these pages; the row cells stay hidden
		const bool bCard = bMode && Index < ModeCardCount;
		const bool bWorldCard = bWorlds && Rows.IsValidIndex(Index) && Rows[Index].Item == AWLHud::EItem::World;
		const bool bRouteCard = bRoutes && Rows.IsValidIndex(Index) && Rows[Index].Item == AWLHud::EItem::Route;
		// Device page (24.7): the four channels and the calibration run on the cards
		const bool bPairCard = bPairing && Rows.IsValidIndex(Index)
			&& (Rows[Index].Item == AWLHud::EItem::BlePower || Rows[Index].Item == AWLHud::EItem::BleCadence
				|| Rows[Index].Item == AWLHud::EItem::BlePulse || Rows[Index].Item == AWLHud::EItem::BleControl
				|| Rows[Index].Item == AWLHud::EItem::BleCalibration);
		// The section headers ("Sensoren", "Trainer") belong to the rows the cards replace
		const bool bPairHeader = bPairing && Rows.IsValidIndex(Index) && Rows[Index].Item == AWLHud::EItem::Header;
		const bool bHidden = bCard || bWorldCard || bRouteCard || bPairCard || bPairHeader
			|| (bMode && Hud->bDevModeCardsOnly); // 56.2: the mode clip shows the cards only
		Show(RowCells[i], !bHidden && i < Window && Index < Rows.Num());
		// Only visible cells: a collapsed widget keeps its last geometry, and its rect would still catch clicks
		if (!bHidden && i < Window && Index < Rows.Num())
		{
			// Click area in Slate space, for mouse control in the HUD
			const FGeometry& Cell = RowCells[i]->GetCachedGeometry();
			Hud->RowRects[Index] = FBox2D(Cell.GetAbsolutePosition(), Cell.GetAbsolutePosition() + Cell.GetAbsoluteSize());
			const AWLHud::FMenuRow& Row = Rows[Index];
			// 106.1: the value of a step row at the card's full height; its middle splits left from right
			if (AWLHud::IsStepRow(Row))
			{
				const FGeometry& Value = RowValues[i]->GetCachedGeometry();
				Hud->StepRects[Index] = FBox2D(FVector2D(Value.GetAbsolutePosition().X, Hud->RowRects[Index].Min.Y),
					FVector2D(Value.GetAbsolutePosition().X + Value.GetAbsoluteSize().X, Hud->RowRects[Index].Max.Y));
			}
			const bool bHeader = Row.Item == AWLHud::EItem::Header;
			const bool bSelected = Index == Hud->MenuIndex;
			// Workout rows (24.9) show the session profile in front of the duration;
			// 69.5: a downloading world row shows its progress in the same slot
			const bool bPreview = bWorkouts && Row.Item == AWLHud::EItem::Workout && Hud->Workouts.IsValidIndex(Row.Gear)
				&& !Hud->Workouts[Row.Gear].Profile.IsEmpty();
			const bool bLoading = bWorlds && Row.Item == AWLHud::EItem::WorldDownload && Store
				&& Store->GetState(Row.Key) == WLWorldStore::EState::Downloading;
			Show(RowPreviews[i], bPreview || bLoading);
			RowDownloads[i] = bLoading ? Store->GetProgress() : -1.f;
			if (bPreview)
			{
				RowProfiles[i] = Hud->Workouts[Row.Gear].Profile;
			}
			// Section header row: ink like a normal row, the accent stays on the rule and the selection
			// The version info row is disabled (not selectable) but still reads like a normal row
			const FLinearColor Color = (bHeader || Row.bEnabled || Row.Item == AWLHud::EItem::Version) ? Ink : Off;
			// The device list puts the info on a second line under the name, so long names keep the full width (59.1)
			const bool bInfo = bDevices && !bHeader && !Row.Value.IsEmpty();
			SetText(RowLabels[i], bHeader ? Row.Label.ToUpper() : Row.Label); // section labels in capitals
			SetText(RowValues[i], bHeader ? FString() : Row.Value);
			SetText(RowInfos[i], bInfo ? Row.Value : FString());
			Show(RowInfos[i], bInfo);
			Show(RowValues[i], !bInfo);
			RowLabels[i]->SetColorAndOpacity(Color);
			RowValues[i]->SetColorAndOpacity(Color);
			RowInfos[i]->SetColorAndOpacity(Color);
			// Each world brings its own accent into the list (18.5), everything else uses the area's
			const bool bWorld = Row.Item == AWLHud::EItem::World && WLWorldList().IsValidIndex(Row.Gear);
			const FLinearColor RowAccent = bWorld ? WLWorldList()[Row.Gear].Accent : Accent;
			// On the selected card the stripe darkens with it, otherwise it fades into the tint
			RowMarks[i]->SetBrushColor(bWorld ? (bSelected ? RowAccent * 0.6f : RowAccent) : FLinearColor::Transparent);
			// Selected row: white card with the accent outline like the chosen card of the draft;
			// header rows are bare text, so their card stays invisible. On the device page "Weiter" is
			// the primary button: white on the dark violet (24.7), the focus ring stays ink so it shows
			const bool bPrimary = bPairing && Row.Item == AWLHud::EItem::Ride;
			const FLinearColor Fill = bHeader ? FLinearColor::Transparent : bPrimary ? VioletInk : Card;
			if (!RowCells[i]->GetBrushColor().Equals(Fill))
			{
				RowCells[i]->SetBrushColor(Fill);
			}
			if (bPrimary)
			{
				RowLabels[i]->SetColorAndOpacity(FLinearColor::White);
				RowValues[i]->SetColorAndOpacity(FLinearColor::White);
			}
			Outline(RowCells[i], bHeader ? FLinearColor::Transparent
				: bPrimary ? (bSelected ? Ink : VioletInk) : bSelected ? RowAccent : Hairline, bSelected ? 2.f : 1.f);
		}
	}
	// Account (11.6): the box edits the selected field; choosing a row hands it the keyboard
	// 58.3: the Strava page types its client id and secret into the same box
	AccountCard->SetVisibility(bAccount || bStrava ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bAccount || bStrava)
	{
		const int32 Field = SelItem == AWLHud::EItem::AccountEmail ? 1 : SelItem == AWLHud::EItem::AccountPassword ? 2
			: SelItem == AWLHud::EItem::StravaClientId ? 3 : SelItem == AWLHud::EItem::StravaSecret ? 4 : 0;
		if (Field && Field != AccountFocusedRow)
		{
			AccountFocusedRow = Field;
			static const TCHAR* const Labels[] = { TEXT(""), TEXT("E-Mail"), TEXT("Passwort"), TEXT("Client-ID"), TEXT("Client-Secret") };
			AccountBox->SetIsPassword(Field == 2 || Field == 4);
			AccountBox->SetHintText(FText::FromString(T(Labels[Field])));
			SetText(AccountFieldLabel, T(Labels[Field]));
			// The row already shows what was typed; the box starts from the same draft
			const FString& Draft = Field == 1 ? Hud->AccountEmailDraft : Field == 2 ? Hud->AccountPasswordDraft
				: Field == 3 ? Hud->StravaClientIdDraft : Hud->StravaSecretDraft;
			if (AccountBox->GetText().ToString() != Draft)
			{
				AccountBox->SetText(FText::FromString(Draft));
			}
		}
		if (Hud->AccountFocusRow && Field)
		{
			Hud->AccountFocusRow = 0;
			AccountBox->SetKeyboardFocus();
		}
	}
	else
	{
		if (AccountBox->HasKeyboardFocus())
		{
			// Arrows and Enter reach the menu again; the focus change commits the box into its draft,
			// so the field must still be known here
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
		AccountFocusedRow = 0; // the next visit loads the box from the draft again, which may have changed
	}
	// Mode cards (24.3): the same rows as cards – accent tint and outline on the selected one, its tick on
	// the accent disc, click area in the card instead of the hidden row
	if (bMode)
	{
		for (int32 i = 0; i < ModeCardBorders.Num() && Rows.IsValidIndex(i); ++i)
		{
			const bool bSelected = i == Hud->MenuIndex;
			const FLinearColor CardAccent = ModeAccent(i);
			ModeCardBorders[i]->SetBrushColor(bSelected ? FMath::Lerp(Card, CardAccent, 0.08f) : Card);
			Outline(ModeCardBorders[i], bSelected ? CardAccent : Hairline, bSelected ? 2.f : 1.f);
			// The tick is drawn white, so it only shows on the accent disc of the selected card
			ModeCardChecks[i]->SetBrushColor(bSelected ? CardAccent : Card);
			Outline(ModeCardChecks[i], bSelected ? CardAccent : Hairline, 1.f);
			SetText(ModeCardNames[i], Rows[i].Label);
			SetText(ModeCardDescs[i], Rows[i].Value);
			const FGeometry& CardGeo = ModeCardBorders[i]->GetCachedGeometry();
			Hud->RowRects[i] = FBox2D(CardGeo.GetAbsolutePosition(), CardGeo.GetAbsolutePosition() + CardGeo.GetAbsoluteSize());
		}
	}
	// 90.1: stage and strip. The stage shows the selected world, or the last one selected while "Zurück" is
	// marked; the strip is a window of thumbnails around it. The stage is the click area of its row, so a
	// click there loads like Enter; a click on a thumbnail only selects it (the HUD reads WorldThumbRects)
	if (bWorlds)
	{
		const TArray<FWLWorld>& Worlds = WLWorldList();
		// 69.5: the rows lead with the worlds this page shows; a world removed here is already gone from them
		int32 WorldRows = 0;
		while (Rows.IsValidIndex(WorldRows) && Rows[WorldRows].Item == AWLHud::EItem::World)
		{
			++WorldRows;
		}
		const int32 Pick = Rows.IsValidIndex(Hud->MenuIndex) && Rows[Hud->MenuIndex].Item == AWLHud::EItem::World
			? Rows[Hud->MenuIndex].Gear : Hud->WorldPick;
		int32 SelRow = Rows.IndexOfByPredicate([Pick](const AWLHud::FMenuRow& Row)
		{
			return Row.Item == AWLHud::EItem::World && Row.Gear == Pick;
		});
		if (SelRow == INDEX_NONE)
		{
			SelRow = 0; // the picked world was removed; the page starts at the first one
			if (Rows.IsValidIndex(SelRow))
			{
				Hud->WorldPick = Rows[SelRow].Gear;
			}
		}
		const int32 Sel = Rows.IsValidIndex(SelRow) ? Rows[SelRow].Gear : 0;
		const FWLWorld& World = Worlds[Sel];
		EnsureWorldMapTexture(World.Map); // 106.3: the map card beside the stage
		const int32 Level = UWLProfile::Get().Level();
		const bool bLocked = Level < World.UnlockLevel;
		const bool bLoaded = Bike->GetRoad() && WLWorldForMap(UGameplayStatics::GetCurrentLevelName(this)) == &World;
		const FLinearColor Dim(0.2f, 0.2f, 0.22f); // a locked world shows through, darker (linear, about half in sRGB)
		SetPhoto(WorldStagePhoto, WorldShot(Sel), 760.f / WorldStageHeight, bLocked ? Dim : FLinearColor::White, World.Accent);
		SetText(WorldStageLevel, WLSettings::Format(TEXT("Level {0}"), { WLSettings::Num(World.UnlockLevel) }));
		SetText(WorldStageCount, FString::Printf(TEXT("%d / %d"), SelRow + 1, WorldRows));
		// The world rows carry their index as Gear (MenuRows); the stage's row is the one with this Gear
		const bool bRow = Rows.IsValidIndex(SelRow);
		SetText(WorldStageName, bRow ? Rows[SelRow].Label : FString(T(*World.Name)));
		// A locked world names its level in the pill below, the row's "ab Level" would say it a third time
		SetText(WorldStageStats, bRow && !bLocked ? Rows[SelRow].Value : FString());
		Show(WorldStageStats, bRow && !bLocked);
		// 130.6: an optional world without its pack downloads here; the pill starts, retries or shows the progress
		const UWLContentStore* PackStore = Hud->GetGameInstance() ? Hud->GetGameInstance()->GetSubsystem<UWLContentStore>() : nullptr;
		const bool bNeedsPack = !bLoaded && !bLocked && WLWorlds::NeedsPackDownload(World, PackStore && PackStore->IsMounted(World.Map));
		const bool bPackOffered = bNeedsPack && PackStore && WLContentStore::PickOffer(PackStore->GetOffers(), World.Map);
		const WLContentStore::EState PackState = bPackOffered ? PackStore->GetState(World.Map) : WLContentStore::EState::Unknown;
		// The loaded world opens its routes even below its level (dev start, a level that went down)
		SetText(WorldStageAction, bLoaded ? FString(T(TEXT("Enter: Strecke wählen")))
			: bLocked ? WLSettings::Format(TEXT("Gesperrt bis Level {0}"), { WLSettings::Num(World.UnlockLevel) })
			: !bNeedsPack ? FString(T(TEXT("Enter: Welt laden")))
			: !bPackOffered ? FString(T(TEXT("nicht erreichbar")))
			: PackState == WLContentStore::EState::Downloading ? WLSettings::Format(TEXT("Lädt … {0} %"), { WLSettings::Num(PackStore->GetProgress() * 100.f, 0) })
			: PackState == WLContentStore::EState::Failed ? FString(T(TEXT("Enter: erneut laden")))
			: FString(T(TEXT("Enter: laden"))));
		Fill(WorldStageActionPill, ((bLocked && !bLoaded) || (bNeedsPack && !bPackOffered)) ? Coral : Violet);
		if (bRow)
		{
			const FGeometry& StageGeo = WorldStage->GetCachedGeometry();
			Hud->RowRects[SelRow] = FBox2D(StageGeo.GetAbsolutePosition(), StageGeo.GetAbsolutePosition() + StageGeo.GetAbsoluteSize());
		}
		const int32 ThumbFirst = FMath::Clamp(SelRow - WorldThumbCount / 2, 0, FMath::Max(0, WorldRows - WorldThumbCount));
		Show(WorldStripLeft, ThumbFirst > 0);
		Show(WorldStripRight, ThumbFirst + WorldThumbCount < WorldRows);
		FillStripArrows(WorldStripLeft, WorldStripRight);
		Hud->WorldThumbFirst = ThumbFirst;
		Hud->WorldThumbRects.Init(FBox2D(), WorldThumbCount);
		for (int32 i = 0; i < WorldThumbCount; ++i)
		{
			const int32 Index = ThumbFirst + i; // row index; the row's Gear is the world index
			Show(WorldThumbs[i], Index < WorldRows);
			if (Index >= WorldRows)
			{
				continue;
			}
			const AWLHud::FMenuRow& Row = Rows[Index];
			const bool bThumbLocked = Level < Worlds[Row.Gear].UnlockLevel;
			SetPhoto(WorldThumbPhotos[i], WorldShot(Row.Gear), 16.f / 9.f, bThumbLocked ? Dim : FLinearColor::White, Worlds[Row.Gear].Accent);
			Outline(WorldThumbPhotos[i], Index == SelRow ? Violet : Hairline, Index == SelRow ? 2.5f : 1.f);
			SetText(WorldThumbNames[i], Row.Label);
			WorldThumbNames[i]->SetColorAndOpacity(Index == SelRow ? Ink : bThumbLocked ? Muted2 : Muted);
			const FGeometry& ThumbGeo = WorldThumbs[i]->GetCachedGeometry();
			Hud->WorldThumbRects[i] = FBox2D(ThumbGeo.GetAbsolutePosition(), ThumbGeo.GetAbsolutePosition() + ThumbGeo.GetAbsoluteSize());
		}
	}
	// Route cards (24.5): type badge, name and the row's stats as card text; the world's accent marks the
	// selection. A world can have more routes than fit, so the cards show the window around the selection;
	// the bar below names what the next Enter starts (a race and a group ride always run route 0)
	if (bRoutes)
	{
		const FString Map = UGameplayStatics::GetCurrentLevelName(this);
		const FWLWorld* World = WLWorldForMap(Map);
		const FLinearColor RouteAccent = World ? World->Accent : Accent;
		const AWLRoad* Road = Bike->GetRoad();
		const int32 RouteCount = Road ? Road->GetRoutes().Num() : 0;
		const TArray<FWLRoute>* Routes = RouteCount > 0 ? &Road->GetRoutes() : nullptr;
		RouteFirst = AWLHud::FollowWindow(RouteFirst, Hud->MenuIndex, RouteCardCount, RouteCount);
		for (int32 i = 0; i < RouteCardBorders.Num(); ++i)
		{
			const int32 Index = RouteFirst + i;
			const bool bRow = Rows.IsValidIndex(Index) && Rows[Index].Item == AWLHud::EItem::Route;
			Show(RouteCardBorders[i], bRow);
			if (!bRow)
			{
				continue;
			}
			const bool bSelected = Index == Hud->MenuIndex;
			const FWLRoute* Route = Routes && Routes->IsValidIndex(Rows[Index].Gear) ? &(*Routes)[Rows[Index].Gear] : nullptr;
			RouteCardBorders[i]->SetBrushColor(bSelected ? FMath::Lerp(Card, RouteAccent, 0.08f) : Card);
			Outline(RouteCardBorders[i], bSelected ? RouteAccent : Hairline, bSelected ? 2.f : 1.f);
			RouteCardBadges[i]->SetBrushColor(FMath::Lerp(Card, RouteAccent, 0.12f));
			Outline(RouteCardBadges[i], FMath::Lerp(Card, RouteAccent, 0.35f), 1.f);
			RouteCardBadgeTexts[i]->SetColorAndOpacity(FMath::Lerp(Ink, RouteAccent, 0.35f));
			// Without route data (or when the type repeats the name, like "Erkunden") the badge stays hidden
			const FString Badge = !Route ? FString()
				: Route->bPointToPoint ? FString(T(TEXT("Punkt-zu-Punkt")))
				: Route->bFree ? FString(T(TEXT("Erkunden"))) : FString(T(TEXT("Runde")));
			const bool bBadge = !Badge.IsEmpty() && Badge != Rows[Index].Label;
			Show(RouteCardBadges[i], bBadge);
			SetText(RouteCardBadgeTexts[i], Badge);
			SetText(RouteCardNames[i], Rows[Index].Label);
			SetText(RouteCardStats[i], Rows[Index].Value);
			const FGeometry& RouteGeo = RouteCardBorders[i]->GetCachedGeometry();
			Hud->RowRects[Index] = FBox2D(RouteGeo.GetAbsolutePosition(), RouteGeo.GetAbsolutePosition() + RouteGeo.GetAbsoluteSize());
		}
		Outline(RouteBar, FMath::Lerp(Card, RouteAccent, 0.35f), 1.f);
		RouteBar->SetBrushColor(FMath::Lerp(Card, RouteAccent, 0.08f));
		RouteBarText->SetAutoWrapText(true);
		const bool bRouteSelected = Rows.IsValidIndex(Hud->MenuIndex) && Rows[Hud->MenuIndex].Item == AWLHud::EItem::Route;
		const FString Choice = !bRouteSelected ? FString()
			: Hud->PickMode == AWLHud::EWizardMode::Race ? FString(T(TEXT("Rennen: eine Runde der Welt")))
			: Hud->PickMode == AWLHud::EWizardMode::Group ? FString(T(TEXT("Gruppenfahrt: eine Runde der Welt")))
			: Rows[Hud->MenuIndex].Label + TEXT(" (") + Rows[Hud->MenuIndex].Value + TEXT(")");
		// 84.1: a fixed course also says where it starts; a race and a group ride always run from the gate
		const TArray<FWLStartPoint>& Starts = WLStartPoints(Map);
		const bool bStart = bRouteSelected && Starts.Num() > 1 && Starts.IsValidIndex(Hud->RouteStart)
			&& Hud->PickMode != AWLHud::EWizardMode::Race && Hud->PickMode != AWLHud::EWizardMode::Group;
		const FString Start = bStart
			? WLSettings::Format(TEXT(" · Start: {0}"), { FString(Starts[Hud->RouteStart].Name) }) : FString();
		SetText(RouteBarText, Choice.IsEmpty()
			? FString(T(TEXT("Keine Strecke gewählt.")))
			: WLSettings::Format(TEXT("Gewählt: {0} · {1}"), { T(*WLWorldName(Map)), Choice }) + Start);
	}
	// Device page (24.7): four cards with the picker value of their row and a state badge; the calibration
	// pill in the control card is the click area of the calibration row
	if (bPairing)
	{
		const TArray<WLBle::FDevice> Found = WLAnt::AllDevices();
		const AWLHud::EItem Items[] = { AWLHud::EItem::BlePower, AWLHud::EItem::BleCadence, AWLHud::EItem::BlePulse,
			AWLHud::EItem::BleControl };
		for (int32 i = 0; i < int32(UE_ARRAY_COUNT(Items)); ++i)
		{
			const AWLHud::EItem Item = Items[i];
			const int32 Index = Rows.IndexOfByPredicate([Item](const AWLHud::FMenuRow& Row) { return Row.Item == Item; });
			const bool bRow = Rows.IsValidIndex(Index);
			Show(PairingCardBorders[i], bRow);
			if (!bRow)
			{
				continue;
			}
			const bool bSelected = Index == Hud->MenuIndex;
			PairingCardBorders[i]->SetBrushColor(bSelected ? FMath::Lerp(Card, Accent, 0.08f) : Card);
			Outline(PairingCardBorders[i], bSelected ? Accent : Hairline, bSelected ? 2.f : 1.f);
			SetText(PairingCardNames[i], Rows[Index].Label);
			SetText(PairingCardValues[i], Rows[Index].Value);
			// Badge: automatic, off, found or not found; the control card says whether the trainer can be steered
			FString BadgeText;
			FLinearColor BadgeColor;
			if (Item == AWLHud::EItem::BleControl)
			{
				const bool bControl = WLBle::ControlAvailable() || WLAnt::ControlAvailable();
				const bool bAnyPower = WLBle::IsConnected() || WLAnt::IsConnected(WLBle::EChannel::Power);
				BadgeText = bControl ? FString(T(TEXT("bereit")))
					: bAnyPower ? FString(T(TEXT("powermeter"))) : FString(T(TEXT("kein Trainer")));
				BadgeColor = bControl ? MintInk : bAnyPower ? Muted : CoralInk;
			}
			else
			{
				const FString Id = WLBle::IsDemoAutoconnect() ? FString() // 56.2: the demo shows the autoconnect
					: Item == AWLHud::EItem::BlePower ? Rider.BlePowerId
					: Item == AWLHud::EItem::BleCadence ? Rider.BleCadenceId : Rider.BlePulseId;
				const bool bFound = Found.ContainsByPredicate([&Id](const WLBle::FDevice& Device)
				{
					return Device.Id.Equals(Id, ESearchCase::IgnoreCase);
				});
				const bool bChosenConnected = Found.ContainsByPredicate([&Id](const WLBle::FDevice& Device)
				{
					return Device.bConnected && Device.Id.Equals(Id, ESearchCase::IgnoreCase);
				});
				const bool bAuto = Item == AWLHud::EItem::BlePower ? Rider.bBlePowerAuto
					: Item == AWLHud::EItem::BleCadence ? Rider.bBleCadenceAuto : Rider.bBlePulseAuto;
				// 56.2: "verbunden" in green: a chosen device only when that one is connected, the automatic
				// choice when any device serves the channel
				const WLBle::EChannel Channel = Item == AWLHud::EItem::BlePower ? WLBle::EChannel::Power
					: Item == AWLHud::EItem::BleCadence ? WLBle::EChannel::Cadence : WLBle::EChannel::HeartRate;
				// 83.5: an "ant:" choice is live when that ANT+ channel has data
				const bool bAntLive = UWLProfile::IsAntDevice(Id) && WLAnt::IsConnected(Channel);
				const bool bLive = Id.IsEmpty()
					? !WLBle::ChannelDevice(Channel, Found, WLBle::IsConnected(), WLBle::ConnectedName()).IsEmpty()
						|| WLAnt::IsConnected(Channel)
					: Id != WLBle::OffDevice && (bChosenConnected || bAntLive);
				BadgeText = bLive ? FString(T(TEXT("verbunden")))
					: Id.IsEmpty() ? FString(T(TEXT("automatisch")))
					: Id == WLBle::OffDevice ? FString(T(TEXT("aus")))
					: !bAuto ? FString(T(TEXT("autoconnect aus")))
					: bFound ? FString(T(TEXT("gefunden"))) : FString(T(TEXT("nicht gefunden")));
				BadgeColor = bLive ? MintInk : Id.IsEmpty() || Id == WLBle::OffDevice || !bAuto ? Muted
					: bFound ? MintInk : CoralInk;
				if (bLive && !bSelected)
				{
					Outline(PairingCardBorders[i], MintInk, 1.5f); // the whole card turns green, not only the pill
				}
			}
			SetText(PairingCardBadgeTexts[i], BadgeText);
			PairingCardBadgeTexts[i]->SetColorAndOpacity(BadgeColor);
			Outline(PairingCardBadges[i], BadgeColor, 1.f);
			const FGeometry& CardGeo = PairingCardBorders[i]->GetCachedGeometry();
			Hud->RowRects[Index] = FBox2D(CardGeo.GetAbsolutePosition(), CardGeo.GetAbsolutePosition() + CardGeo.GetAbsoluteSize());
		}
		const int32 CalIndex = Rows.IndexOfByPredicate([](const AWLHud::FMenuRow& Row)
		{
			return Row.Item == AWLHud::EItem::BleCalibration;
		});
		if (Rows.IsValidIndex(CalIndex))
		{
			const bool bCalSelected = CalIndex == Hud->MenuIndex;
			SetText(CalibrationText, WLSettings::Format(TEXT("{0} · {1}"), { Rows[CalIndex].Label, Rows[CalIndex].Value }));
			CalibrationText->SetColorAndOpacity(Rows[CalIndex].bEnabled ? Ink : Off);
			Outline(CalibrationPill, bCalSelected ? Accent : Hairline, bCalSelected ? 2.f : 1.f);
			const FGeometry& CalGeo = CalibrationPill->GetCachedGeometry();
			Hud->RowRects[CalIndex] = FBox2D(CalGeo.GetAbsolutePosition(), CalGeo.GetAbsolutePosition() + CalGeo.GetAbsoluteSize());
		}
	}
	Show(WorkoutTiles, bTiles);
	Hud->WorkoutStripRect = FBox2D(); // 106.2: refilled below while the strip shows
	if (bTiles)
	{
		const int32 Count = Hud->WorkoutGroups.Num();
		const int32 TileFirst = FMath::Clamp(Hud->WorkoutCategory - WorkoutTileCount / 2, 0,
			FMath::Max(0, Count - WorkoutTileCount));
		Hud->WorkoutTileFirst = TileFirst;
		WorkoutStripLeft->SetVisibility(TileFirst > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		WorkoutStripRight->SetVisibility(TileFirst + WorkoutTileCount < Count ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		FillStripArrows(WorkoutStripLeft, WorkoutStripRight);
		const FGeometry& StripGeo = WorkoutTiles->GetCachedGeometry();
		Hud->WorkoutStripRect = FBox2D(StripGeo.GetAbsolutePosition(), StripGeo.GetAbsolutePosition() + StripGeo.GetAbsoluteSize());
		// Reset first: a slot that loses its tile must not keep the click area of the last frame
		Hud->WorkoutTileRects.Init(FBox2D(), WorkoutTileCount);
		for (int32 i = 0; i < WorkoutTileCount; ++i)
		{
			const int32 Index = TileFirst + i;
			const bool bTile = Hud->WorkoutGroups.IsValidIndex(Index);
			Show(WorkoutTileCards[i], bTile);
			if (!bTile)
			{
				continue;
			}
			const AWLHud::FWorkoutGroup& Group = Hud->WorkoutGroups[Index];
			const bool bSelected = Index == Hud->WorkoutCategory;
			const FLinearColor TileAccent = CategoryAccent(Index);
			// Selected tile: a darkened accent field with white bars; the others keep the pale wash with bars in
			// the dark accent, so the bars read on both
			WorkoutTileImages[i]->SetBrushColor(bSelected ? FMath::Lerp(TileAccent, Ink, 0.45f)
				: FMath::Lerp(Surface2, TileAccent, 0.35f));
			WorkoutTileBars[i] = bSelected ? FLinearColor::White : FMath::Lerp(TileAccent, Ink, 0.55f);
			WorkoutTileCards[i]->SetBrushColor(bSelected ? FMath::Lerp(Card, TileAccent, 0.08f) : Card);
			Outline(WorkoutTileCards[i], bSelected ? TileAccent : Hairline, bSelected ? 2.f : 1.f);
			WorkoutTileNames[i]->SetColorAndOpacity(bSelected ? Ink : Muted);
			SetText(WorkoutTileNames[i], Group.Name.IsEmpty() ? FString(T(TEXT("Weitere"))) : Group.Name);
			// One line per category from the catalog; "Weitere" counts its sessions, an unknown tag
			// gets a generic line from CategoryDescription (48.2)
			FString Description = WLWorkout::CategoryDescription(Group.Name, UWLProfile::Get().Language);
			if (Description.IsEmpty())
			{
				Description = WLSettings::Format(TEXT("{0} Einheiten"), { WLSettings::Num(Group.Indices.Num()) });
			}
			SetText(WorkoutTileDescs[i], Description);
			WorkoutTileProfiles[i] = Group.Profile;
			const FGeometry& TileGeo = WorkoutTileCards[i]->GetCachedGeometry();
			Hud->WorkoutTileRects[i] = FBox2D(TileGeo.GetAbsolutePosition(), TileGeo.GetAbsolutePosition() + TileGeo.GetAbsoluteSize());
		}
	}
	TickMessage(bMessageOn); // the Strava upload runs behind the open menu, its response should be visible
	// The ride layer is hidden in the menu, so a hold that runs there ends with it
	Hud->WorkoutRects.Reset();
	Hud->HoldWorkout = INDEX_NONE;
}

// 36.3: the ride bar. Fills the click areas the HUD reads, greys out what the key behind the chip
// would not do, shows the dropup and the hover text. Drawn every frame like the rest of the ride HUD
void UWLHudWidget::TickBar(const FGeometry& MyGeometry, bool bVisible)
{
	const AWLHud::FRideState State = Hud->RideState();
	const APlayerController* PC = Hud->GetOwningPlayerController();
	const bool bPointer = PC && PC->ShouldShowMouseCursor(); // hidden pointer: no hover, no lit chips
	const FVector2D Pointer = FSlateApplication::Get().GetCursorPos();
	const AWLBike* Bike = GetBike();
	if (!bVisible)
	{
		// Bar hidden: no click areas either, or the invisible chips would still work. A dropup that was
		// open must not come back with the bar, and a hold has nothing left to repeat on
		Hud->ChipRects.Reset();
		Hud->PopRects.Reset();
		Hud->OpenPop = -1;
		Hud->HoldChip = INDEX_NONE;
		TipLastChip = INDEX_NONE;
		Show(ChipPopup, false);
		Show(ChipTip, false);
		// 50.3: with the bar switched off nothing is in the strips' way, so they go back to the middle;
		// a stale StripPush would leave them shifted to the right
		for (UWidget* Strip : { Profile.Get(), St->bFullStrip ? nullptr : RouteProfile.Get() })
		{
			if (UCanvasPanelSlot* CanvasSlot = Strip ? Cast<UCanvasPanelSlot>(Strip->Slot) : nullptr)
			{
				CanvasSlot->SetPosition(FVector2D(0.f, CanvasSlot->GetPosition().Y));
			}
		}
		StripPush = 0.f;
		return;
	}
	FString Tip;
	int32 HoveredTip = INDEX_NONE;
	Hud->ChipRects.SetNum(AWLHud::ChipCount);
	for (int32 Index = 0; Index < AWLHud::ChipCount; ++Index)
	{
		const AWLHud::EChip Chip = static_cast<AWLHud::EChip>(Index);
		const bool bDropup = Chip == AWLHud::EChip::Camera || Chip == AWLHud::EChip::Gestures;
		FString Label = Hud->ChipLabel(Chip);
		if (bDropup)
		{
			Label += TEXT(" ›"); // an arrow that opens a list, no glyph the font may miss
		}
		FBox2D Area;
		if (UBorder* Border = ChipBorders[Index])
		{
			const FGeometry& Geo = Border->GetCachedGeometry();
			Area = FBox2D(Geo.GetAbsolutePosition(), Geo.GetAbsolutePosition() + Geo.GetAbsoluteSize());
			// The gear pill is one chip with two halves: minus left, plus right. Both share one border,
			// so the pill lights up as a whole - the half decides only where the click lands
			const FBox2D Pill = Area;
			if (Chip == AWLHud::EChip::GearDown)
			{
				Area.Max.X = (Pill.Min.X + Pill.Max.X) * 0.5f;
			}
			else if (Chip == AWLHud::EChip::GearUp)
			{
				Area.Min.X = (Pill.Min.X + Pill.Max.X) * 0.5f;
			}
			const bool bEnabled = AWLHud::ChipEnabled(Chip, State);
			const bool bHover = bPointer && (Chip == AWLHud::EChip::GearUp ? Pill.IsInside(Pointer) : Area.IsInside(Pointer));
			Fill(Border, bHover && bEnabled ? St->ChipHover : (bEnabled ? St->Chip : St->ChipOff));
			SetText(ChipLabels[Index], Label);
			ChipLabels[Index]->SetColorAndOpacity(FSlateColor(Dim(St->ChipText, bEnabled)));
			if (bHover)
			{
				HoveredTip = Index; // a greyed chip still tells what it would do
			}
		}
		Hud->ChipRects[Index] = Area;
	}
	SetText(CameraValue, Hud->ChipValue(AWLHud::EChip::Camera));
	SetText(GearValue, Hud->GearText());
	// 40.1: the cursor crossing the gap between two chips is still on the bar, so the last tip stays
	// there instead of blinking out (48.2: the pure rule lives in the HUD, the test checks it)
	bool bOnBar = false;
	if (bPointer && ChipBar)
	{
		const FGeometry& Bar = ChipBar->GetCachedGeometry();
		bOnBar = FBox2D(Bar.GetAbsolutePosition(), Bar.GetAbsolutePosition() + Bar.GetAbsoluteSize()).IsInside(Pointer);
	}
	const int32 TipChip = AWLHud::RideBarTipChip(HoveredTip, TipLastChip, bOnBar, Hud->DevTipChip);
	TipLastChip = TipChip;
	Tip = TipChip != INDEX_NONE ? Hud->ChipTip(static_cast<AWLHud::EChip>(TipChip)) : FString();
	SetText(ChipTipText, Tip);
	Show(ChipTip, !Tip.IsEmpty());
	if (!Tip.IsEmpty() && ChipBar)
	{
		// 40.1: the pill sits on the bar's cached top edge, bottom aligned - so its own height does not
		// matter and it never moves the bar. Only a moved bar touches the slot
		const FGeometry& Bar = ChipBar->GetCachedGeometry();
		const float Scale = MyGeometry.GetAbsoluteSize().X / FMath::Max(MyGeometry.GetLocalSize().X, 1.f);
		const float BarTop = (Bar.GetAbsolutePosition().Y - MyGeometry.GetAbsolutePosition().Y) / FMath::Max(Scale, KINDA_SMALL_NUMBER);
		const float Offset = -(MyGeometry.GetLocalSize().Y - BarTop + 4.f);
		if (!FMath::IsNearlyEqual(Offset, TipOffset))
		{
			TipOffset = Offset;
			if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(ChipTip->Slot))
			{
				CanvasSlot->SetPosition(FVector2D(30.f, Offset));
			}
		}
	}

	// Dropup: the camera views plus the automatic camera, or the seven gesture rows (five gestures, drink
	// and shake), above the bar
	const bool bPop = Hud->OpenPop >= 0;
	Show(ChipPopup, bPop);
	Hud->PopRects.Reset();
	if (bPop)
	{
		const bool bCamera = Hud->OpenPop == 0;
		// 54.1: the camera list ends with the automatic camera
		const int32 Count = bCamera ? AWLHud::CameraViewCount + 1 : AWLHud::GestureCount;
		const int32 Current = bCamera && Bike
			? (Bike->IsCameraAuto() ? AWLHud::CameraViewCount : Bike->GetCameraView()) : INDEX_NONE;
		Hud->PopRects.SetNum(Count);
		for (int32 i = 0; i < PopLabels.Num(); ++i)
		{
			const bool bRow = i < Count;
			Show(PopBoxes[i], bRow); // the box, not the border: its fixed height would leave an empty row
			if (!bRow)
			{
				continue;
			}
			FString Row = bCamera ? AWLHud::CameraViewName(i) : AWLHud::GestureName(i);
			if (i == Current)
			{
				Row += TEXT("  ✓"); // the view the camera shows right now
			}
			SetText(PopLabels[i], Row);
			const FGeometry& Geo = PopRows[i]->GetCachedGeometry();
			Hud->PopRects[i] = FBox2D(Geo.GetAbsolutePosition(), Geo.GetAbsolutePosition() + Geo.GetAbsoluteSize());
			const bool bHover = bPointer && Hud->PopRects[i].IsInside(Pointer);
			Fill(PopRows[i], bHover ? St->ChipHover : St->Chip);
		}
	}

	// 36.3: a window narrower than 16:9 slides the centred strip under the bar. It stops at the bar
	// instead - and still short of the bike computer (300 wide, 30 from the edge). The panorama ribbon
	// spans the whole width already, so only the 1 km strip is pushed there.
	if (Profile && RouteProfile && Hud->ChipRects.Num() == AWLHud::ChipCount)
	{
		const float Width = MyGeometry.GetLocalSize().X; // layout units, the DPI curve already applied
		const float Scale = MyGeometry.GetAbsoluteSize().X / FMath::Max(Width, 1.f);
		const float BarEnd = Hud->ChipRects.Last().Max.X / FMath::Max(Scale, KINDA_SMALL_NUMBER);
		const float StripLeft = Width * 0.5f - St->StripWidth * 0.5f;
		const float Push = FMath::Clamp(BarEnd + 10.f - StripLeft, 0.f,
			FMath::Max(Width - 340.f - St->StripWidth - StripLeft, 0.f));
		if (!FMath::IsNearlyEqual(Push, StripPush))
		{
			StripPush = Push;
			for (UWidget* Strip : { Profile.Get(), St->bFullStrip ? nullptr : RouteProfile.Get() })
			{
				if (UCanvasPanelSlot* CanvasSlot = Strip ? Cast<UCanvasPanelSlot>(Strip->Slot) : nullptr)
				{
					CanvasSlot->SetPosition(FVector2D(Push, CanvasSlot->GetPosition().Y));
				}
			}
		}
	}
}

// Message in the top panel; otherwise invisible over the open menu because TickWorkout does not run there
void UWLHudWidget::TickMessage(bool bEnabled)
{
	if (bEnabled && GetWorld()->GetTimeSeconds() < Hud->MessageUntil)
	{
		Show(WorkoutPanel, true);
		Show(WorkoutMessage, true);
		SetText(WorkoutMessage, Hud->WorkoutMessage.Left(400));
	}
	else if (!Hud->Workout.Segments.IsValidIndex(Hud->WorkoutTarget.Segment))
	{
		Show(WorkoutPanel, false);
		Show(WorkoutMessage, false);
	}
}

void UWLHudWidget::TickWorkout(const AWLBike* Bike, bool bVisible, bool bEnabled, bool bMessageOn)
{
	const FWLWorkout& Workout = Hud->Workout;
	const FWLWorkoutTarget& T = Hud->WorkoutTarget;
	const float Now = GetWorld()->GetTimeSeconds();
	// 50.3: switched off, the panel takes no room and its buttons no clicks
	const bool bActive = bEnabled && Workout.Segments.IsValidIndex(T.Segment);
	// Also over a running workout: level-ups and world unlock messages arrive there
	const bool bMessage = bMessageOn && Now < Hud->MessageUntil;
	Show(WorkoutPanel, bActive || bMessage);
	Show(WorkoutKeyPanel, bActive); // keys belong to a running session, not to a message
	Show(WorkoutMessage, bMessage);
	Show(WorkoutBody, bActive);
	if (!bVisible || !bActive)
	{
		// HUD off, hidden HUD, photo mode or the workout element switched off: its buttons take no clicks
		Hud->WorkoutRects.Reset();
		Hud->HoldWorkout = INDEX_NONE;
	}
	if (!bVisible)
	{
		return;
	}
	if (bMessage)
	{
		SetText(WorkoutMessage, Hud->WorkoutMessage.Left(400)); // limit the length: error texts from broken .zwo
	}
	if (!bActive)
	{
		Show(WorkoutCallPanel, false); // 59.2: no workout, no call
		return;
	}
	const float Elapsed = Now - Hud->WorkoutStart;
	const FWLSegment& S = Workout.Segments[T.Segment];
	SetText(WorkoutName, Workout.Name.Left(400));
	// 19.3: category from the .zwo tags in front of the section ("Climbs · Abschnitt 3/6")
	SetText(WorkoutSection, Workout.Category.IsEmpty()
		? WLSettings::Format(TEXT("Abschnitt {0}/{1}"), { WLSettings::Num(T.Segment + 1), WLSettings::Num(Workout.Segments.Num()) })
		: WLSettings::Format(TEXT("{0} · Abschnitt {1}/{2}"),
			{ Workout.Category, WLSettings::Num(T.Segment + 1), WLSettings::Num(Workout.Segments.Num()) }));

	// Current segment: type, target watts in zone color, time left until the next change
	static const TCHAR* Names[] = { TEXT("Gleichmäßig"), TEXT("Aufwärmen"), TEXT("Rampe"), TEXT("Ausfahren"), TEXT("Intervall"), TEXT("Freie Fahrt") };
	FString Label = S.Type != EWLSegment::Intervals ? FString(WLSettings::T(Names[int32(S.Type)]))
		: FString::Printf(TEXT("%s %d/%d"), T.bOn ? WLSettings::T(TEXT("Intervall")) : WLSettings::T(TEXT("Erholung")), T.Repeat + 1, S.Repeat);
	// Same clamp as on the trainer, otherwise the HUD shows watts that never arrive
	// 88.1: a pulse step shows the bpm band as target and the watts the heart-rate ERG holds right now
	const bool bHeart = T.HeartHigh > 0.f;
	// 93.1: name the pulse step as such — its ERG holds an estimate and only follows the band slowly, so
	// without the word the display reads like a constant power target
	if (bHeart)
	{
		Label = FString(WLSettings::T(TEXT("Pulsziel"))) + TEXT(" · ") + Label;
	}
	// 106.25: in ERG a pulse step shows the watts the trainer holds right now (ramped, spin-up after a stop);
	// in SIM there is no held value, the estimate keeps the row visible
	const float TargetW = FMath::Min(
		bHeart && Hud->bErg && Hud->ErgApplied > 0.f ? Hud->ErgApplied
			: bHeart ? FMath::Max(Hud->WorkoutWatts(T.Watts) + Hud->HeartAdjust, 30.f) : Hud->WorkoutWatts(T.Watts),
		UWLTrainerPower::MaxErgWatts);
	// The trainer mode sits in the small head row next to the basis: the label shares its row with the next
	// target now and would cut a suffix off with its ellipsis
	FString Mode;
	if (Bike->IsTrainerActive())
	{
		// Without a target (freeride) the trainer always runs in SIM, even if ERG is selected
		Mode = Hud->bErg && TargetW > 0.f ? (bHeart ? FString::Printf(TEXT("  ERG %.0f W"), TargetW) : FString(TEXT("  ERG"))) : FString(TEXT("  SIM"));
	}
	// 35.2: the live adjustment of the workout basis sits in the buttons below (36.4)
	SetText(WorkoutLabel, Label);
	const float Bpm = Bike->GetHeartRate();
	Show(WorkoutTarget, TargetW > 0.f);
	Show(WorkoutActual, TargetW > 0.f && (!bHeart || Bpm > 0.f));
	SetText(WorkoutTarget, bHeart ? FString::Printf(TEXT("%.0f–%.0f bpm"), T.HeartLow, T.HeartHigh) : FString::Printf(TEXT("%.0f W"), TargetW));
	WorkoutTarget->SetColorAndOpacity(FSlateColor(ZoneColor(*St, bHeart
		? WLWorkout::HeartZone((T.HeartLow + T.HeartHigh) / 2.f, UWLProfile::Get().MaxHeartRate) : WLWorkout::Zone(Hud->WorkoutFraction(T.Watts)))));
	// Actual power (pulse: distance to the band) green/yellow/red depending on the deviation from the target
	SetText(WorkoutActual, bHeart ? WLSettings::Format(TEXT("Ist {0} bpm"), { WLSettings::Num(Bpm) })
		: WLSettings::Format(TEXT("Ist {0} W"), { WLSettings::Num(Bike->GetWatts()) }));
	WorkoutActual->SetColorAndOpacity(FSlateColor(DeviationColor(*St, bHeart
		? WLWorkout::Deviation(Bpm, FMath::Clamp(Bpm, T.HeartLow, T.HeartHigh)) : WLWorkout::Deviation(Bike->GetWatts(), TargetW))));
	Show(WorkoutCadence, T.Cadence > 0.f);
	SetText(WorkoutCadence, WLSettings::Format(TEXT("{0} U/min"), { WLSettings::Num(T.Cadence) }));
	SetText(WorkoutClock, Clock(T.Remaining));
	// 54.4: the whole session still to ride, counted from the workout's own length
	SetText(WorkoutTotal, WLSettings::Format(TEXT("Gesamt {0}"), { Clock(Workout.Duration() - Elapsed) }));

	// Next target: time right after the change (also on/off within an interval)
	const FWLWorkoutTarget Next = Workout.TargetAt(Elapsed + T.Remaining + 0.01f, 1.f);
	SetText(WorkoutNext, Next.bFinished ? FString(WLSettings::T(TEXT("Danach: Ende")))
		: Next.HeartHigh > 0.f ? WLSettings::Format(TEXT("Danach: {0}  {1}"), { Clock(Next.Remaining + 0.01f), FString::Printf(TEXT("%.0f–%.0f bpm"), Next.HeartLow, Next.HeartHigh) })
		: Next.Watts > 0.f ? WLSettings::Format(TEXT("Danach: {0}  {1} W"), { Clock(Next.Remaining + 0.01f), WLSettings::Num(FMath::Min(Hud->WorkoutWatts(Next.Watts), UWLTrainerPower::MaxErgWatts)) })
		: WLSettings::Format(TEXT("Danach: {0}  Freie Fahrt"), { Clock(Next.Remaining + 0.01f) }));
	WorkoutNext->SetColorAndOpacity(FSlateColor(Next.bFinished ? St->Muted : ZoneColor(*St, Next.HeartHigh > 0.f
		? WLWorkout::HeartZone((Next.HeartLow + Next.HeartHigh) / 2.f, UWLProfile::Get().MaxHeartRate) : WLWorkout::Zone(Hud->WorkoutFraction(Next.Watts)))));

	// 59.2: big call before a new target — 5 to 1 in the last five seconds, then "Go" (harder) or "Rest"
	// (easier) for two seconds. The two never show at once: the change wins over the countdown
	const bool bCallChange = Now < Hud->WorkoutCallUntil;
	const int32 CallNumber = (bCallChange || Next.bFinished) ? 0 : WLWorkout::CountdownSeconds(T);
	Show(WorkoutCallPanel, CallNumber > 0 || bCallChange);
	if (bCallChange)
	{
		SetText(WorkoutCall, Hud->bWorkoutCallHarder ? TEXT("Go") : TEXT("Rest"));
		WorkoutCall->SetColorAndOpacity(FSlateColor(Hud->bWorkoutCallHarder ? St->Good : St->Muted));
	}
	else if (CallNumber > 0)
	{
		SetText(WorkoutCall, FString::FromInt(CallNumber));
		WorkoutCall->SetColorAndOpacity(FSlateColor(St->AccentText));
	}

	// 36.4: the buttons grey out where the key would do nothing, and the HUD reads their click areas
	const AWLHud::FRideState State = Hud->RideState();
	const APlayerController* PC = Hud->GetOwningPlayerController();
	const bool bPointer = PC && PC->ShouldShowMouseCursor();
	const FVector2D Pointer = FSlateApplication::Get().GetCursorPos();
	Hud->WorkoutRects.SetNum(AWLHud::WorkoutButtonCount);
	for (int32 i = 0; i < AWLHud::WorkoutButtonCount; ++i)
	{
		const bool bOn = AWLHud::WorkoutButtonEnabled(static_cast<AWLHud::EWorkoutButton>(i), State);
		const FGeometry& Geo = WorkoutButtons[i]->GetCachedGeometry();
		const FBox2D Area(Geo.GetAbsolutePosition(), Geo.GetAbsolutePosition() + Geo.GetAbsoluteSize());
		const bool bHover = bPointer && Area.IsInside(Pointer);
		// 44.1: only a wash at rest, the full chip under the pointer; the label keeps the panel's text colour
		const bool bLit = bHover && bOn;
		Fill(WorkoutButtons[i], bLit ? St->ChipHover : QuietFill(St->Text, bOn));
		WorkoutButtonLabels[i]->SetColorAndOpacity(FSlateColor(Dim(bLit ? St->ChipText : St->Text, bOn)));
		Hud->WorkoutRects[i] = Area;
	}
	// 54.3: the basis percent means nothing without the FTP it is applied to — a profile at 200 W turns the
	// same 55 % step into 110 W, and the panel has to say so
	SetText(WorkoutPercentText, WLSettings::Format(TEXT("{0} % · FTP {1} W"),
		{ WLSettings::Num(Hud->WorkoutPercent), WLSettings::Num(UWLProfile::Get().FtpW) }) + Mode);
}

void UWLHudWidget::PaintProfile(const FWLPainter& P) const
{
	// Gradient profile of the next 1000 m of the course: the route across its edges (lead-in included),
	// not the current spline, which ends at every junction. Off the route (free riding on a side path,
	// a branch, the metres after a point-to-point finish) the current spline is the only guide.
	const AWLBike* Bike = GetBike();
	const AWLRoad* Road = Bike ? Bike->GetRoad() : nullptr;
	check(St);
	P.Rect(0.f, 0.f, P.Size.X, P.Size.Y, St->Panel);
	const float LeadCm = Road ? Road->GetLeadInLengthM() * 100.f : 0.f;
	const float LapCm = Road ? Road->GetRouteLengthM() * 100.f : 0.f;
	const float CourseCm = Bike ? Bike->GetCoursePositionCm() : -1.f;
	constexpr int32 Bars = 50;
	constexpr float AheadCm = 100000.f;
	// 86.4: riding back down the road, what lies ahead is the course behind; the strip reads in riding order
	const float Dir = Bike && Bike->RidesBackwards() ? -1.f : 1.f;
	float Heights[Bars + 1];
	float MinZ = TNumericLimits<float>::Max(), MaxZ = TNumericLimits<float>::Lowest();
	if (LapCm > 0.f && CourseCm >= 0.f)
	{
		const bool bClosed = !Road->IsPointToPointRoute(Road->GetActiveRoute());
		for (int32 i = 0; i <= Bars; ++i)
		{
			const float D = WLProfileSampleCm(CourseCm, Dir * AheadCm * i / Bars, LeadCm, LapCm, bClosed);
			int32 Edge;
			float Along;
			Road->LocateOnCourse(D, Edge, Along);
			const FWLRoadEdgePath* Path = Road->GetEdgePaths().IsValidIndex(Edge) ? &Road->GetEdgePaths()[Edge] : nullptr;
			Heights[i] = Path && Path->Spline
				? Path->Spline->GetLocationAtDistanceAlongSpline(Path->SplineCm(Along), ESplineCoordinateSpace::World).Z
				: (i ? Heights[i - 1] : 0.f);
			MinZ = FMath::Min(MinZ, Heights[i]);
			MaxZ = FMath::Max(MaxZ, Heights[i]);
		}
	}
	else
	{
		const USplineComponent* Spline = Bike ? Bike->GetCurrentSpline() : nullptr;
		if (!Spline)
		{
			return;
		}
		const float Length = Spline->GetSplineLength();
		const bool bLoop = Spline->IsClosedLoop();
		for (int32 i = 0; i <= Bars; ++i)
		{
			float D = Bike->GetRouteDistanceCm() + Dir * AheadCm * i / Bars;
			D = bLoop ? FMath::Fmod(FMath::Fmod(D, Length) + Length, Length) : FMath::Clamp(D, 0.f, Length);
			Heights[i] = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::World).Z;
			MinZ = FMath::Min(MinZ, Heights[i]);
			MaxZ = FMath::Max(MaxZ, Heights[i]);
		}
	}
	const float Range = FMath::Max(MaxZ - MinZ, 1500.f); // at least 15 m, otherwise flat looks steep
	// The label sits top left; the bars start below it, otherwise they run ink over their own label
	const float Top = St->bLabels ? float(St->SmallSize + 8) : 0.f;
	const float BarW = P.Size.X / Bars;
	for (int32 i = 0; i < Bars; ++i)
	{
		const float Grade = (Heights[i + 1] - Heights[i]) / (AheadCm / Bars) * 100.f;
		const float BarH = 10.f + (Heights[i] - MinZ) / Range * (P.Size.Y - Top - 10.f);
		P.Rect(i * BarW, P.Size.Y - BarH, BarW - 1.f, BarH, GradeColor(*St, Grade));
	}
}

// Map of all paths, north (+X) up: active route strong, other paths faint, gravel brown, rider orange
void UWLHudWidget::PaintRouteProfile(const FWLPainter& P) const
{
	// Whole lap of the active route, bars colored by gradient, rider as an orange line
	const AWLBike* Bike = GetBike();
	const AWLRoad* Road = Bike ? Bike->GetRoad() : nullptr;
	check(St);
	P.Rect(0.f, 0.f, P.Size.X, P.Size.Y, St->Panel);
	const float TotalCm = Road ? Road->GetRouteLengthM() * 100.f : 0.f;
	if (TotalCm <= 0.f)
	{
		return;
	}
	// ponytail: 121 spline queries per frame; cache per route if it shows up in the profile
	constexpr int32 Bars = 120;
	float Heights[Bars + 1];
	float MinZ = TNumericLimits<float>::Max(), MaxZ = TNumericLimits<float>::Lowest();
	for (int32 i = 0; i <= Bars; ++i)
	{
		int32 Edge;
		float Along;
		Road->LocateOnDefaultRoute(TotalCm * i / Bars, Edge, Along);
		const FWLRoadEdgePath* Path = Road->GetEdgePaths().IsValidIndex(Edge) ? &Road->GetEdgePaths()[Edge] : nullptr;
		Heights[i] = Path && Path->Spline ? Path->Spline->GetLocationAtDistanceAlongSpline(Path->SplineCm(Along), ESplineCoordinateSpace::World).Z
			: (i ? Heights[i - 1] : 0.f);
		MinZ = FMath::Min(MinZ, Heights[i]);
		MaxZ = FMath::Max(MaxZ, Heights[i]);
	}
	const float Range = FMath::Max(MaxZ - MinZ, 3000.f); // at least 30 m, otherwise flat looks steep
	// Same as the 1 km strip: the label owns the top left, the bars begin below it
	const float Top = St->bLabels ? float(St->SmallSize + 8) : 0.f;
	const float BarW = P.Size.X / Bars;
	for (int32 i = 0; i < Bars; ++i)
	{
		const float Grade = (Heights[i + 1] - Heights[i]) / (TotalCm / Bars) * 100.f;
		const float BarH = 6.f + (Heights[i] - MinZ) / Range * (P.Size.Y - Top - 6.f);
		P.Rect(i * BarW, P.Size.Y - BarH, BarW, BarH, GradeColor(*St, Grade));
	}
	const float LapCm = Bike->GetLapPositionCm();
	if (LapCm >= 0.f)
	{
		P.Rect(LapCm / TotalCm * P.Size.X - 1.5f, 0.f, 3.f, P.Size.Y, St->Accent);
	}
}

// 104.31: the painted map of the current world, loaded once per world (Scripts/dump_world_maps.py writes it,
// Scripts/import_minimaps.py imports it). Without the asset the map keeps its plain panel, so a checkout that
// never built the maps still runs
void UWLHudWidget::LoadMapTexture(const FString& World, TObjectPtr<UTexture2D>& Texture, FSlateBrush& Brush)
{
	Texture = nullptr;
	Brush = FSlateBrush();
	if (World.IsEmpty())
	{
		return;
	}
	const FString Package = FString::Printf(TEXT("/Game/UI/Map_%s"), *World);
	if (!FPackageName::DoesPackageExist(Package))
	{
		return;
	}
	UTexture2D* Loaded = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.Map_%s"), *Package, *World),
		nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Loaded)
	{
		return;
	}
	Texture = Loaded;
	Brush.SetResourceObject(Loaded);
	Brush.ImageSize = FVector2D(Loaded->GetSizeX(), Loaded->GetSizeY());
	Brush.DrawAs = ESlateBrushDrawType::Image;
	Brush.TintColor = FSlateColor(FLinearColor::White);
}

void UWLHudWidget::EnsureMapTexture()
{
	const FString World = UGameplayStatics::GetCurrentLevelName(this);
	if (World != MapTextureWorld)
	{
		MapTextureWorld = World;
		LoadMapTexture(World, MapTexture, MapBrush);
	}
}

// 106.3: the same painted map for a world that is not loaded (the world page's preview)
void UWLHudWidget::EnsureWorldMapTexture(const FString& World)
{
	if (World != WorldMapWorld)
	{
		WorldMapWorld = World;
		LoadMapTexture(World, WorldMapTexture, WorldMapBrush);
	}
}

void UWLHudWidget::PaintMap(const FWLPainter& P) const
{
	const AWLBike* Bike = GetBike();
	const AWLRoad* Road = Bike ? Bike->GetRoad() : nullptr;
	check(St);
	// 106.3: the world page shows the whole painted map of the marked world, no route, no start, no finish:
	// the preview does not depend on the loaded world or on where a ride would begin
	if (Hud && Hud->Menu == AWLHud::EMenu::Worlds)
	{
		P.Rect(0.f, 0.f, P.Size.X, P.Size.Y, St->PanelStrong);
		if (WorldMapTexture)
		{
			P.Image(WorldMapBrush, 0.f, 0.f, P.Size.X, P.Size.Y);
		}
		return;
	}
	if (!Road || Road->GetNetwork().Nodes.IsEmpty())
	{
		return;
	}
	const float Size = P.Size.X;
	const FWLRoadNetwork& Net = Road->GetNetwork();
	// 104.31: the painted map is a square around the roads (Scripts/dump_world_maps.py: extent plus 300 m of
	// margin each side, centred), so the route lines use exactly that frame and land on the painted roads
	constexpr float MarginCm = 30000.f;
	FBox Bounds(Net.Nodes);
	const float Span = FMath::Max3(Bounds.GetSize().X, Bounds.GetSize().Y, 1.0) + 2.f * MarginCm;
	const FVector Centre = Bounds.GetCenter();
	auto ToMap = [&](const FVector& At)
	{
		return FVector2D(Size * 0.5f + (At.Y - Centre.Y) / Span * Size, Size * 0.5f - (At.X - Centre.X) / Span * Size);
	};
	P.Rect(0.f, 0.f, Size, Size, St->PanelStrong);
	// the terrain under the lines; without an imported map (a world built before 104.31) the panel stays plain
	P.Image(MapBrush, 0.f, 0.f, Size, Size);
	// On the routes page the map shows the shape of the selected route, otherwise the active one
	const TArray<int32>* Lap = &Road->GetDefaultRoute();
	const TArray<int32>* LeadIn = &Road->GetLeadIn();
	bool bFree = Road->IsFreeRide();
	if (Hud && Hud->Menu == AWLHud::EMenu::Routes && Road->GetRoutes().IsValidIndex(Hud->SelectedRoute))
	{
		const FWLRoute& Selected = Road->GetRoutes()[Hud->SelectedRoute];
		Lap = &Selected.Lap;
		LeadIn = &Selected.LeadIn;
		bFree = Selected.bFree; // "Erkunden" is all paths, a normal route only its own edges
	}
	TBitArray<> InRoute(bFree, Net.Edges.Num());
	for (const TArray<int32>* Edges : { Lap, LeadIn })
	{
		for (const int32 Edge : *Edges)
		{
			if (InRoute.IsValidIndex(Edge))
			{
				InRoute[Edge] = true;
			}
		}
	}
	// 104.31: the lines follow the road splines, not the chords between junction nodes — on the painted map a
	// chord cuts across bays and islands. Faint paths first, the route on top. On the routes page the shown
	// route is the selected one: it takes the accent, so it stands out from panel, terrain and other paths
	const bool bRoutesPage = Hud && Hud->Menu == AWLHud::EMenu::Routes;
	const TArray<FWLRoadEdgePath>& Paths = Road->GetEdgePaths();
	for (const bool bRoutePass : { false, true })
	{
		for (int32 i = 0; i < Net.Edges.Num(); ++i)
		{
			if (InRoute[i] != bRoutePass || !Paths.IsValidIndex(i) || !Paths[i].Spline)
			{
				continue;
			}
			const FWLRoadEdgePath& Path = Paths[i];
			const bool bGravel = Path.Surface != WLPhysics::ESurface::Asphalt;
			// Faint = darker, not more transparent (like the canvas HUD, which ignored alpha on lines)
			// only the shown route takes the accent; the other paths stay quiet, or the page turns all red
			const FLinearColor Base = bGravel ? St->Warn : (bRoutesPage && bRoutePass ? St->Accent : St->Text);
			const FLinearColor Color = Base * FLinearColor(FVector3f(bRoutePass ? 1.f : 0.35f));
			// 122: edges that follow each other on one spline are one line. A pass has 12 400 of 4 m, far below a pixel, and
			// a line for each of them took most of the game thread
			const int32 First = i;
			float Length = Path.LengthCm();
			while (Paths.IsValidIndex(i + 1) && InRoute.IsValidIndex(i + 1) && InRoute[i + 1] == bRoutePass && Paths[i].GoesOnIn(Paths[i + 1]))
			{
				Length += Paths[++i].LengthCm();
			}
			// one point per pixel of the map is enough: a finer step only costs time
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(Length / (Span / FMath::Max(Size, 1.f))), 1, 400 * (i - First + 1));
			TArray<FVector2D> Points;
			Points.Reserve(Steps + 1);
			for (int32 k = 0; k <= Steps; ++k)
			{
				const float Along = Length * k / Steps;
				Points.Add(ToMap(Path.Spline->GetLocationAtDistanceAlongSpline(Path.SplineCm(Along), ESplineCoordinateSpace::Local)));
			}
			P.Polyline(Points, Color, bRoutePass ? 3.f : 1.5f);
		}
	}
	// Segments in color on top of the route; the lap covers the whole course and is left out.
	// 104.6: the marks are placed on the ACTIVE route, so a preview of another route shows none.
	// 104.31: on the routes page the selected route is its own copy, so compare by index, not by address
	const bool bActiveRoute = !bRoutesPage || (Hud && Hud->SelectedRoute == Road->GetActiveRoute());
	const float SegmentLengthCm = Road->IsNetworkMode() && !Road->IsFreeRide()
		? Road->GetActiveRouteLengthCm() : Road->GetLapLengthCm();
	static const TArray<FWLSegmentDef> NoMarks;
	const TArray<FWLSegmentDef>& Marks = bActiveRoute ? Road->GetSegments() : NoMarks; // no copy per frame
	for (const FWLSegmentDef& Segment : Marks)
	{
		if (Segment.Kind == EWLSegmentKind::Lap || Segment.EndFraction <= Segment.StartFraction)
		{
			continue;
		}
		const float StartCm = Segment.StartFraction * SegmentLengthCm;
		const float LengthCm = (Segment.EndFraction - Segment.StartFraction) * SegmentLengthCm;
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(LengthCm / 2000.f), 2, 40);
		FVector2D Last = FVector2D::ZeroVector;
		for (int32 i = 0; i <= Steps; ++i)
		{
			int32 Edge;
			float Along;
			if (Road->IsNetworkMode() && !Road->IsFreeRide())
			{
				Road->LocateOnDefaultRoute(StartCm + LengthCm * i / Steps, Edge, Along);
			}
			else
			{
				Road->LocateOnLap(StartCm + LengthCm * i / Steps, Edge, Along);
			}
			const FWLRoadEdgePath* Path = Road->GetEdgePaths().IsValidIndex(Edge) ? &Road->GetEdgePaths()[Edge] : nullptr;
			if (!Path || !Path->Spline)
			{
				continue;
			}
			const FVector2D Point = ToMap(Path->Spline->GetLocationAtDistanceAlongSpline(Path->SplineCm(Along), ESplineCoordinateSpace::Local));
			if (i > 0)
			{
				P.Line(Last, Point, Segment.Color(), 4.f);
			}
			Last = Point;
		}
	}
	// 98.10: start, finish and rider differ in shape, not only in colour. A dark rim sets each mark off from route and panel.
	const FLinearColor Rim(0.f, 0.f, 0.f, 0.85f);
	auto MapDir = [](const FVector& Local) { return FVector2D(Local.Y, -Local.X).GetSafeNormal(); };
	// Navigation arrow centred on At, tip in Dir, notched back
	auto Arrow = [&](const FVector2D& At, FVector2D Dir, float Length, const FLinearColor& Color, int32 Lift)
	{
		Dir = Dir.IsNearlyZero() ? FVector2D(0.f, -1.f) : Dir;
		const FVector2D Side(-Dir.Y, Dir.X);
		const FVector2D Tip = At + Dir * Length * 0.55f;
		const FVector2D Notch = At - Dir * Length * 0.2f;
		const FVector2D Left = At - Dir * Length * 0.45f + Side * Length * 0.42f;
		const FVector2D Right = At - Dir * Length * 0.45f - Side * Length * 0.42f;
		P.Polygon({ Tip, Left, Notch, Right }, Color, Rim, Lift);
	};
	// Start of the course (lead-in, otherwise the lap): green arrow in the starting direction. Finish: chequered flag.
	// On a lap both are one gate: the flag sits on it and the start arrow just ahead.
	const TArray<int32>& StartEdges = LeadIn->IsEmpty() ? *Lap : *LeadIn;
	if (!StartEdges.IsEmpty() && !Lap->IsEmpty() && Net.Edges.IsValidIndex(StartEdges[0]) && Net.Edges.IsValidIndex(Lap->Last()))
	{
		const float Cell = FMath::Max(3.f, FMath::RoundToFloat(Size * 0.02f)); // whole units: at 1080p whole pixels, elsewhere cells differ by at most a pixel
		const float Mark = Cell * 3.f;
		const float StartLength = Size * 0.07f;
		const FWLRoadEdge& First = Net.Edges[StartEdges[0]];
		const int32 FinishNode = Net.Edges[Lap->Last()].To;
		const FVector2D Start = ToMap(Net.Nodes[First.From]);
		// The direction the course leaves in over the first arrow length on the map: the first edge alone can be a few
		// metres into a hairpin (Sella)
		FVector2D Ahead = Start;
		for (const TArray<int32>* Edges : { &StartEdges, Lap })
		{
			for (int32 i = 0; i < Edges->Num() && FVector2D::Distance(Ahead, Start) < StartLength; ++i)
			{
				Ahead = Net.Edges.IsValidIndex((*Edges)[i]) ? ToMap(Net.Nodes[Net.Edges[(*Edges)[i]].To]) : Ahead;
			}
		}
		const FVector2D StartDir = (Ahead - Start).GetSafeNormal();
		const FVector2D FinishAt = ToMap(Net.Nodes[FinishNode]);
		const FVector2D Finish(FMath::RoundToFloat(FinishAt.X - Mark * 0.5f), FMath::RoundToFloat(FinishAt.Y - Mark * 0.5f)); // top left corner
		P.Rect(Finish.X - 1.f, Finish.Y - 1.f, Mark + 2.f, Mark + 2.f, FLinearColor::White, 1); // above the route; frame: the dark panel would swallow the black edge cells
		for (int32 i = 0; i < 9; ++i)
		{
			P.Rect(Finish.X + Cell * (i % 3), Finish.Y + Cell * (i / 3), Cell, Cell, i % 2 ? FLinearColor::Black : FLinearColor::White, 1);
		}
		const bool bGate = FinishNode == First.From;
		Arrow(bGate ? Start + StartDir * (Mark * 0.5f + StartLength * 0.6f) : Start, StartDir, StartLength, St->Good, 1);
	}
	// The rider on top of all, outline included: an arrow in the riding direction (the road's, without the steering yaw of a lane change;
	// 86.4: back down the road for a bike turned round). On a preview of another route the arrow would sit off
	// that route and only confuse, so it stays away
	if (bActiveRoute)
	{
		const FTransform& RoadFrame = Road->GetActorTransform();
		Arrow(ToMap(RoadFrame.InverseTransformPosition(Bike->GetActorLocation())), MapDir(RoadFrame.InverseTransformVectorNoScale(Bike->RideForward())),
			Size * 0.08f, St->Accent, FWLPainter::MaxLift);
	}
}

void UWLHudWidget::PaintMenuPage(const FWLPainter& P) const
{
	// The page of the draft: light vertical wash and the four-colour strip on top. In the garage and on the
	// start map the page ends at x 900 and fades out by 980, so the rider at the center stays in view.
	const int32 Bands = 24;
	const float Edge = bMenuShowcase ? 900.f : P.Size.X;
	for (int32 i = 0; i < Bands; ++i)
	{
		const float T = i / float(Bands - 1);
		P.Rect(0.f, P.Size.Y * i / Bands, Edge, P.Size.Y / Bands + 1.f, FMath::Lerp(PaperTop, Paper, T));
	}
	if (bMenuShowcase)
	{
		const int32 Columns = 64;
		const float To = 980.f;
		for (int32 i = 0; i < Columns; ++i)
		{
			const float X = Edge + (To - Edge) * i / Columns;
			const float Alpha = 1.f - i / float(Columns - 1);
			// Each strip is a little wider than its slot: a gap would show the world through
			P.Rect(X, 0.f, (To - Edge) / Columns + 0.01f, P.Size.Y, FLinearColor(Paper.R, Paper.G, Paper.B, Alpha));
		}
	}
	// 4 px strip: pink -> violet 34 % -> cyan 66 % -> lime
	const int32 Segments = 64;
	const float Strip = 4.f;
	for (int32 i = 0; i < Segments; ++i)
	{
		const float T = i / float(Segments - 1);
		const FLinearColor Color = T < 0.34f ? FMath::Lerp(Pink, Violet, T / 0.34f)
			: T < 0.66f ? FMath::Lerp(Violet, Cyan, (T - 0.34f) / 0.32f)
			: FMath::Lerp(Cyan, Lime, (T - 0.66f) / 0.34f);
		P.Rect(P.Size.X * i / Segments, 0.f, P.Size.X / Segments + 1.f, Strip, Color);
	}
}

void UWLHudWidget::PaintBrandDot(const FWLPainter& P) const
{
	// Brand dot of the draft: a pink-violet ball in a soft violet halo, 14 units
	const FVector2D C = P.Size * 0.5f;
	const float R = FMath::Min(P.Size.X, P.Size.Y) * 0.5f;
	auto Disc = [&P, &C](float Radius, const FLinearColor& Color)
	{
		// Rows of a circle: at 14 units 20 strips already read as round
		const int32 Strips = 20;
		for (int32 i = 0; i < Strips; ++i)
		{
			const float T = -1.f + 2.f * (i + 0.5f) / Strips;
			const float W = Radius * FMath::Sqrt(FMath::Max(0.f, 1.f - T * T));
			P.Rect(C.X - W, C.Y + T * Radius - Radius / Strips, 2.f * W, 2.f * Radius / Strips + 0.5f, Color);
		}
	};
	Disc(R, FLinearColor(Violet.R, Violet.G, Violet.B, 0.16f));
	Disc(R * 0.62f, FMath::Lerp(Pink, Violet, 0.5f));
}

TArray<TPair<EWLHudElement, FBox2D>> UWLHudWidget::PreviewLayout(uint16 Mask, const FWLHudStyle& S)
{
	// The numbers are Build's: the same anchors, margins and sizes on the 1080p grid. Heights of panels
	// that follow their text (power, workout, computer, lists) are what they show on a normal ride
	constexpr float W = 1920.f, H = 1080.f, Edge = 30.f;
	const float Ribbon = S.bFullStrip ? S.RouteHeight : 0.f;
	auto On = [Mask](EWLHudElement Element) { return WLHudElements::Shows(Mask, Element); };
	TArray<TPair<EWLHudElement, FBox2D>> Out;
	auto Put = [&](EWLHudElement Element, float X, float Y, float BoxW, float BoxH)
	{
		if (On(Element))
		{
			Out.Emplace(Element, FBox2D(FVector2D(X, Y), FVector2D(X + BoxW, Y + BoxH)));
		}
	};
	constexpr float PowerHeight = 250.f; // TickSegment's own guess before the first layout
	Put(EWLHudElement::Power, Edge, Edge, S.PowerWidth, PowerHeight);
	// The segment timer follows the power panel's bottom, or takes its place when it is off
	Put(EWLHudElement::Segment, Edge, Edge + (On(EWLHudElement::Power) ? PowerHeight : 0.f) + 20.f, S.PowerWidth, 110.f);
	// A message stands in the workout panel's top line, so it goes in first: the panel drawn over it keeps
	// its accent line. The selected element is painted last either way (PaintHudPreview sorts).
	Put(EWLHudElement::Message, W / 2.f - 320.f, Edge, 640.f, 56.f);
	Put(EWLHudElement::Workout, W / 2.f - 320.f, Edge, 640.f, 260.f);
	// Its three keys stand in their own column left of the panel (Build: KeySize 40 + 16, 8 apart, and the
	// shadow sits inside the box)
	if (On(EWLHudElement::Workout))
	{
		const float KeyW = 40.f + 16.f + S.ShadowOffset;
		Out.Emplace(EWLHudElement::Workout, FBox2D(FVector2D(W / 2.f - 320.f - 8.f - KeyW, Edge), FVector2D(W / 2.f - 320.f - 8.f, Edge + 136.f)));
	}
	// The world's name sits right above the map, both under one switch
	Put(EWLHudElement::MapTitle, W - Edge - S.MapSize, 0.f, S.MapSize, Edge + S.MapSize);
	// The rider list moves up into the map's place when the map is off (TickRiders)
	Put(EWLHudElement::Riders, W - Edge - 280.f, Edge + (On(EWLHudElement::MapTitle) ? S.MapSize + 10.f : 0.f), 280.f, 150.f);
	Put(EWLHudElement::Race, W / 2.f - 300.f, 0.3f * H - 0.3f * 90.f, 600.f, 90.f);
	Put(EWLHudElement::Junction, W / 2.f - 220.f, H - 235.f - 60.f, 440.f, 60.f); // two arrows with their labels
	if (S.bFullStrip)
	{
		Put(EWLHudElement::RouteProfile, 0.f, H - S.RouteHeight, W, S.RouteHeight);
		Put(EWLHudElement::Profile1Km, W / 2.f - S.StripWidth / 2.f, H - S.RouteHeight - 6.f - S.ProfileHeight, S.StripWidth, S.ProfileHeight);
	}
	else
	{
		Put(EWLHudElement::RouteProfile, W / 2.f - S.StripWidth / 2.f, H - WlHudStripBottom - S.ProfileHeight - 4.f - S.RouteHeight, S.StripWidth, S.RouteHeight);
		Put(EWLHudElement::Profile1Km, W / 2.f - S.StripWidth / 2.f, H - WlHudStripBottom - S.ProfileHeight, S.StripWidth, S.ProfileHeight);
	}
	Put(EWLHudElement::Computer, W - Edge - 300.f, H - Edge - Ribbon - 250.f, 300.f, 250.f);
	Put(EWLHudElement::Chips, Edge, H - 12.f - Ribbon - (ChipHeight + 12.f), 620.f, ChipHeight + 12.f); // ends short of the strip
	Put(EWLHudElement::Chat, Edge, H - 122.f - Ribbon - 130.f, 520.f, 130.f);
	Put(EWLHudElement::Pulse, Edge, H - 126.f - Ribbon - 100.f, 290.f, 100.f);
	return Out;
}

void UWLHudWidget::PaintHudPreview(const FWLPainter& P) const
{
	// 54.10: a 16:9 screen in the card: a scene of sky and road, on it the ride HUD of the mode and mask the
	// page sets, in the chosen style. Each panel carries a few strokes in its text colour so it reads as a
	// panel and not as an empty box; the element under the cursor is framed in the accent
	if (!Hud)
	{
		return;
	}
	const UWLProfile& Rider = UWLProfile::Get();
	const FWLHudStyle& S = WlHudStyleFor(Rider.HudStyle);
	const float Scale = FMath::Min(P.Size.X / 1920.f, P.Size.Y / 1080.f);
	const FVector2D Origin = (P.Size - FVector2D(1920.f, 1080.f) * Scale) * 0.5f;
	auto Box = [&](const FBox2D& B, const FLinearColor& Color)
	{
		const FVector2D A = Origin + B.Min * Scale;
		P.Rect(A.X, A.Y, (B.Max.X - B.Min.X) * Scale, (B.Max.Y - B.Min.Y) * Scale, Color);
	};
	// Scene: sky over a horizon at 45 %, the road narrowing towards it
	Box(FBox2D(FVector2D(0.f, 0.f), FVector2D(1920.f, 486.f)), FLinearColor(0.42f, 0.56f, 0.72f));
	Box(FBox2D(FVector2D(0.f, 486.f), FVector2D(1920.f, 1080.f)), FLinearColor(0.20f, 0.30f, 0.16f));
	// The road as thin strips, fine enough at card size to read as one trapezoid
	constexpr int32 Strips = 60;
	for (int32 Row = 0; Row < Strips; ++Row)
	{
		const float T = (Row + 0.5f) / Strips;
		const float Y0 = 486.f + Row * (594.f / Strips);
		const float Half = FMath::Lerp(20.f, 760.f, T);
		Box(FBox2D(FVector2D(960.f - Half, Y0), FVector2D(960.f + Half, Y0 + 594.f / Strips + 1.f)), FLinearColor(0.16f, 0.16f, 0.17f));
	}
	// The rider from behind, so the panels read against what they cover in the ride
	Box(FBox2D(FVector2D(925.f, 640.f), FVector2D(995.f, 860.f)), FLinearColor(0.06f, 0.06f, 0.07f));
	if (Rider.HudMode >= 2)
	{
		return; // the main switch is off: the ride has no HUD at all
	}
	const int32 Mode = FMath::Clamp(Hud->HudModeChoice, 0, WLHudElements::NumModes - 1);
	// The page's own rows, not every page's (MenuRows): the cursor's row says which element to frame
	const TArray<AWLHud::FMenuRow> Rows = AWLHud::HudPageRows(Rider, Mode);
	const int32 Selected = Rows.IsValidIndex(Hud->MenuIndex) && Rows[Hud->MenuIndex].Item == AWLHud::EItem::HudElement
		? Rows[Hud->MenuIndex].Gear : INDEX_NONE;
	// 54.12: the preview shows the surface the ride shows, transparency included (it used to hold 0.8)
	const FLinearColor Panel = S.PanelStrong;
	// The framed element last, so a panel that overlaps it in the ride (pulse over chat) does not hide it
	TArray<TPair<EWLHudElement, FBox2D>> Items = PreviewLayout(Rider.HudShown[Mode], S);
	Items.StableSort([Selected](const auto& A, const auto& B) { return int32(A.Key) != Selected && int32(B.Key) == Selected; });
	for (const TPair<EWLHudElement, FBox2D>& Item : Items)
	{
		const FBox2D& B = Item.Value;
		if (int32(Item.Key) == Selected)
		{
			Box(B.ExpandBy(10.f), S.Accent);
		}
		Box(B, Panel);
		// Strokes for the text: one bold line in the accent, thinner ones in the muted colour below it
		const float Pad = 18.f;
		const float Inner = B.Max.X - B.Min.X - 2.f * Pad;
		const float Lines = FMath::Clamp(FMath::FloorToFloat((B.Max.Y - B.Min.Y - Pad) / 40.f), 0.f, 4.f);
		for (int32 i = 0; i < int32(Lines); ++i)
		{
			const float Y = B.Min.Y + Pad + i * 40.f;
			const float Width = Inner * (i ? 0.75f - 0.12f * (i % 2) : 0.55f);
			Box(FBox2D(FVector2D(B.Min.X + Pad, Y), FVector2D(B.Min.X + Pad + Width, Y + (i ? 12.f : 22.f))), i ? S.Muted : S.Accent);
		}
	}
}

void UWLHudWidget::PaintEyebrowDash(const FWLPainter& P) const
{
	// 22 x 3 dash in front of the eyebrow: pink into violet
	const int32 Parts = 22;
	for (int32 i = 0; i < Parts; ++i)
	{
		P.Rect(P.Size.X * i / Parts, 0.f, P.Size.X / Parts + 0.5f, P.Size.Y, FMath::Lerp(Pink, Violet, i / float(Parts - 1)));
	}
}

void UWLHudWidget::PaintGear(const FWLPainter& P) const
{
	// Ring of twelve segments with eight teeth: a gear at 18 units, colour of the header texts
	const FVector2D C = P.Size * 0.5f;
	const float R = FMath::Min(P.Size.X, P.Size.Y) * 0.22f;
	for (int32 i = 0; i < 12; ++i)
	{
		const float A = 2.f * PI * i / 12.f;
		const float B = 2.f * PI * (i + 1) / 12.f;
		P.Line(C + R * FVector2D(FMath::Cos(A), FMath::Sin(A)), C + R * FVector2D(FMath::Cos(B), FMath::Sin(B)), Muted, 1.4f);
	}
	for (int32 i = 0; i < 8; ++i)
	{
		const float A = 2.f * PI * i / 8.f;
		P.Line(C + R * FVector2D(FMath::Cos(A), FMath::Sin(A)), C + 1.5f * R * FVector2D(FMath::Cos(A), FMath::Sin(A)), Muted, 1.8f);
	}
}

void UWLHudWidget::PaintModeIcon(const FWLPainter& P, int32 Mode) const
{
	// Icons of the draft's mode cards on its 24-unit grid, drawn as lines like the gear
	const float U = FMath::Min(P.Size.X, P.Size.Y) / 24.f;
	const FLinearColor Color = ModeAccent(Mode);
	auto Pt = [U](float X, float Y) { return FVector2D(X * U, Y * U); };
	auto Path = [&P, Color](const TArray<FVector2D>& Points)
	{
		for (int32 i = 1; i < Points.Num(); ++i)
		{
			P.Line(Points[i - 1], Points[i], Color, 1.5f);
		}
	};
	auto Ring = [&P, Color](const FVector2D& C, float R)
	{
		for (int32 i = 0; i < 10; ++i)
		{
			const float A = 2.f * PI * i / 10.f;
			const float B = 2.f * PI * (i + 1) / 10.f;
			P.Line(C + R * FVector2D(FMath::Cos(A), FMath::Sin(A)), C + R * FVector2D(FMath::Cos(B), FMath::Sin(B)), Color, 1.5f);
		}
	};
	switch (Mode)
	{
	case 0: // free ride: a route with two ends
		Ring(Pt(6.f, 6.f), 2.5f * U);
		Ring(Pt(18.f, 18.f), 2.5f * U);
		Path({ Pt(8.5f, 6.f), Pt(14.f, 6.f), Pt(18.f, 10.f), Pt(14.f, 14.f), Pt(10.f, 14.f), Pt(6.f, 18.f), Pt(11.f, 18.f) });
		break;
	case 1: // workout: five bars of a session
		Path({ Pt(4.f, 19.f), Pt(4.f, 9.f) });
		Path({ Pt(8.f, 19.f), Pt(8.f, 5.f) });
		Path({ Pt(12.f, 19.f), Pt(12.f, 12.f) });
		Path({ Pt(16.f, 19.f), Pt(16.f, 7.f) });
		Path({ Pt(20.f, 19.f), Pt(20.f, 14.f) });
		break;
	case 2: // FTP test: a bolt
		Path({ Pt(13.f, 2.f), Pt(5.f, 14.f), Pt(11.f, 14.f), Pt(10.f, 22.f), Pt(19.f, 9.f), Pt(13.f, 9.f), Pt(13.f, 2.f) });
		break;
	case 3: // race: a flag
		Path({ Pt(6.f, 21.f), Pt(6.f, 4.f), Pt(18.f, 4.f), Pt(15.5f, 8.f), Pt(18.f, 12.f), Pt(6.f, 12.f) });
		break;
	default: // group ride: a rider and the line of the group behind
		Ring(Pt(9.f, 7.f), 2.5f * U);
		Path({ Pt(4.f, 20.f), Pt(5.f, 16.5f), Pt(9.f, 15.f), Pt(13.f, 16.5f), Pt(14.f, 20.f) });
		Path({ Pt(16.f, 5.f), Pt(21.f, 5.f) });
		Path({ Pt(17.f, 9.f), Pt(21.f, 9.f) });
		Path({ Pt(18.f, 13.f), Pt(21.f, 13.f) });
		break;
	}
}

void UWLHudWidget::PaintCardCheck(const FWLPainter& P) const
{
	// White tick of the draft's card badge; on an unselected card it stays invisible on the white disc
	const float U = FMath::Min(P.Size.X, P.Size.Y) / 24.f;
	P.Line(FVector2D(5.f * U, 12.f * U), FVector2D(10.f * U, 17.f * U), FLinearColor::White, 2.f);
	P.Line(FVector2D(10.f * U, 17.f * U), FVector2D(19.f * U, 7.f * U), FLinearColor::White, 2.f);
}

void UWLHudWidget::PaintWorkoutBars(const FWLPainter& P) const
{
	// Bars of the whole session: height and color by FTP fraction, freeride grey at half FTP height.
	// ponytail: one column per layout unit, shorter intervals (10 s in over 3 h) disappear; then draw segments individually
	const FWLWorkout& Workout = Hud->Workout;
	const float Total = Workout.Duration();
	if (Total <= 0.f)
	{
		return;
	}
	const int32 Columns = FMath::Max(FMath::CeilToInt32(P.Size.X), 1);
	TArray<float, TInlineAllocator<1024>> Power;
	Power.SetNumUninitialized(Columns);
	float MaxPower = 1.2f;
	for (int32 i = 0; i < Columns; ++i)
	{
		Power[i] = Workout.TargetAt((i + 0.5f) / Columns * Total, 1.f).Watts;
		MaxPower = FMath::Max(MaxPower, Power[i]);
	}
	const float ColW = P.Size.X / Columns;
	for (int32 i = 0; i < Columns; ++i)
	{
		const float Height = P.Size.Y * (Power[i] > 0.f ? Power[i] : 0.5f) / MaxPower;
		P.Rect(i * ColW, P.Size.Y - Height, ColW, Height, ZoneColor(*St, WLWorkout::Zone(Power[i])));
	}
	const float Progress = P.Size.X * FMath::Clamp((GetWorld()->GetTimeSeconds() - Hud->WorkoutStart) / Total, 0.f, 1.f);
	P.Rect(0.f, 0.f, Progress, P.Size.Y, FLinearColor(0.f, 0.f, 0.f, 0.45f)); // dim the ridden part
	// Real power (24.3) as a red line on the same scale, over the bars and the dimming. The bars are FTP
	// fractions, the trace real watts, so the line divides by the FTP of the ride — with the 35.2 adjustment
	// on top, otherwise the line would slide against the bars as soon as the workout basis is moved
	const TArray<float>& Trace = Hud->PowerTrace;
	const int32 First = FMath::Max(Hud->PowerTraceFirst, 0);
	const int32 Samples = FMath::Min(Trace.Num(), FMath::CeilToInt32(Total) - First);
	if (Samples > 1)
	{
		const float Ftp = FMath::Max(Hud->WorkoutWatts(1.f), 1.f);
		auto Y = [&P, MaxPower, Ftp](float Watts) { return P.Size.Y * (1.f - FMath::Clamp(Watts / Ftp / MaxPower, 0.f, 1.f)); };
		const float XScale = P.Size.X / Total; // one second in layout units
		// ponytail: one point per layout unit; the last sample always goes in so the line ends at the newest watt
		TArray<FVector2D> Points;
		Points.Reserve(FMath::Min(Samples, FMath::CeilToInt32(P.Size.X) + 1));
		Points.Add(FVector2D(First * XScale, Y(Trace[0])));
		for (int32 i = 1; i < Samples; ++i)
		{
			if ((First + i) * XScale - Points.Last().X < 1.f && i + 1 < Samples)
			{
				continue;
			}
			Points.Add(FVector2D((First + i) * XScale, Y(Trace[i])));
		}
		P.Polyline(Points, St->Bad, 2.f);
	}
	P.Rect(Progress - 1.5f, -5.f, 3.f, P.Size.Y + 10.f, St->Text);
}

void UWLHudWidget::FillStripArrows(const UWidget* Left, const UWidget* Right) const
{
	Hud->StripArrowRects.Init(FBox2D(), 2);
	const UWidget* Pills[] = { Left, Right };
	for (int32 i = 0; i < 2; ++i)
	{
		// A hidden pill keeps its geometry, so it must not keep a click area
		if (Pills[i]->IsVisible())
		{
			const FGeometry& Geo = Pills[i]->GetCachedGeometry();
			Hud->StripArrowRects[i] = FBox2D(Geo.GetAbsolutePosition(), Geo.GetAbsolutePosition() + Geo.GetAbsoluteSize());
		}
	}
}

void UWLHudWidget::PaintWorkoutTile(const FWLPainter& P, int32 Tile) const
{
	// 24.9: the category's first session as bars over its accent field; the bar color comes from the tick
	// (white on the strong field, dark accent on the wash)
	if (!WorkoutTileProfiles.IsValidIndex(Tile) || !WorkoutTileBars.IsValidIndex(Tile)
		|| WorkoutTileProfiles[Tile].Num() < 2)
	{
		return;
	}
	const TArray<FVector2D>& Samples = WorkoutTileProfiles[Tile];
	// Same floor as the ride HUD, so sprint sessions do not flat-top; the peak itself scales the bars
	float MaxPower = 1.2f;
	for (const FVector2D& Point : Samples)
	{
		MaxPower = FMath::Max(MaxPower, Point.Y);
	}
	const float ColW = P.Size.X / Samples.Num();
	for (int32 i = 0; i < Samples.Num(); ++i)
	{
		// Freeride has no target: a flat stub like the row preview
		const float Height = P.Size.Y * (Samples[i].Y > 0.f ? Samples[i].Y : 0.5f) / MaxPower;
		P.Rect(i * ColW, P.Size.Y - Height, ColW - 0.5f, Height, WorkoutTileBars[Tile]);
	}
}

void UWLHudWidget::PaintRowPreview(const FWLPainter& P, int32 Cell) const
{
	// 69.5: a world download shows its progress as a bar in the same slot
	if (RowDownloads.IsValidIndex(Cell) && RowDownloads[Cell] >= 0.f)
	{
		P.Rect(0.f, 0.f, P.Size.X, P.Size.Y, Surface3);
		P.Rect(0.f, 0.f, P.Size.X * FMath::Clamp(RowDownloads[Cell], 0.f, 1.f), P.Size.Y, Violet);
		return;
	}
	// 24.9: the session as small bars in the zone colors, scaled to its own peak so a recovery ride still reads
	if (!RowProfiles.IsValidIndex(Cell) || RowProfiles[Cell].Num() < 2)
	{
		return;
	}
	const TArray<FVector2D>& Samples = RowProfiles[Cell];
	float MaxPower = 1.f;
	for (const FVector2D& Point : Samples)
	{
		MaxPower = FMath::Max(MaxPower, Point.Y);
	}
	const float ColW = P.Size.X / Samples.Num();
	for (int32 i = 0; i < Samples.Num(); ++i)
	{
		const float Height = P.Size.Y * (Samples[i].Y > 0.f ? Samples[i].Y : 0.5f) / MaxPower;
		P.Rect(i * ColW, P.Size.Y - Height, ColW - 0.5f, Height, ZoneColors[WLWorkout::Zone(Samples[i].Y)]);
	}
}

void UWLHudWidget::PaintPulse(const FWLPainter& P) const
{
	// Zone bands (24.3): 50–60–70–80–90–100 % of the profile's maximum rate, faint so the trace stays on top
	static const float Edges[] = { 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.f };
	auto Y = [&P](float Percent)
	{
		return P.Size.Y * (1.f - FMath::Clamp((Percent - Edges[0]) / (1.f - Edges[0]), 0.f, 1.f));
	};
	for (int32 Zone = 1; Zone <= 5; ++Zone)
	{
		const FLinearColor Color = ZoneColor(*St, Zone + 1);
		const float Top = Y(Edges[Zone]);
		P.Rect(0.f, Top, P.Size.X, Y(Edges[Zone - 1]) - Top, FLinearColor(Color.R, Color.G, Color.B, 0.16f));
	}
	const TArray<float>& Trace = Hud->PulseTrace;
	if (Trace.Num() < 2)
	{
		return;
	}
	// The newest sample sits at the right edge, so a young trace grows from the right
	const float XScale = P.Size.X / (AWLHud::PulseSeconds - 1);
	auto ToPoint = [&](int32 Index)
	{
		return FVector2D(P.Size.X - (Trace.Num() - 1 - Index) * XScale,
			Y(Trace[Index] / UWLProfile::Get().MaxHeartRate));
	};
	TArray<FVector2D> Points;
	Points.Reserve(Trace.Num());
	for (int32 i = 0; i < Trace.Num(); ++i)
	{
		const FVector2D Point = ToPoint(i);
		if (!Points.IsEmpty() && Point.X - Points.Last().X < 1.f && i + 1 < Trace.Num())
		{
			continue;
		}
		Points.Add(Point);
	}
	P.Polyline(Points, St->Text, 2.f);
}
