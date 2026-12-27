#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "WLHudElements.h"
#include "WLHudStyle.h"
#include "WLHudWidget.generated.h"

class AWLHud;
class AWLBike;
class UBorder;
class UCanvasPanelSlot;
class UTextBlock;
class UTexture2D;

// Drawing surface of a UWLPaint in layout units (1080p grid, UMG scales with resolution via the DPI curve)
struct FWLPainter
{
	FVector2D Size;
	const FGeometry& Geometry;
	FSlateWindowElementList& Elements;
	int32 Layer;

	// 98.10: Lift raises an element above the others of this paint. Within one layer Slate puts all boxes below all
	// lines and custom vertices, whatever the call order: a mark that must cover the route needs Lift >= 1.
	void Rect(float X, float Y, float W, float H, const FLinearColor& Color, int32 Lift = 0) const;
	void Line(const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness) const;
	// One draw call for a whole trace: separate short lines leave gaps in the antialiasing
	void Polyline(const TArray<FVector2D>& Points, const FLinearColor& Color, float Thickness) const;
	// 98.10: filled polygon, fanned from its first point (so it may be concave as long as every point sees the first),
	// with an antialiased outline one layer above the fill. Lift at most MaxLift.
	void Polygon(const TArray<FVector2D>& Points, const FLinearColor& Color, const FLinearColor& Outline, int32 Lift) const;
	// 104.31: a texture as one box (the painted mini map). Slate keeps the brush until render, so the caller owns it
	void Image(const FSlateBrush& Brush, float X, float Y, float W, float H, const FLinearColor& Tint = FLinearColor::White) const;
	static constexpr int32 MaxLift = 3;
};

// Widget that draws via a function: elevation profile, map, workout bars
UCLASS()
class UWLPaint : public UWidget
{
	GENERATED_BODY()

public:
	TFunction<void(const FWLPainter&)> OnPaint;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

// The HUD as UMG, built entirely in C++ (no widget blueprint). Reads the bike and HUD state every frame.
UCLASS()
class UWLHudWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	TObjectPtr<AWLHud> Hud;

	// 54.10: where each switched-on element of a mask sits on a 1920 x 1080 screen in the given style, as
	// Build places it: the preview on the HUD page draws these boxes. Panels that grow with their text are
	// taken at a typical height. Pure, so the test can check that it follows the switches
	static TArray<TPair<EWLHudElement, FBox2D>> PreviewLayout(uint16 Mask, const FWLHudStyle& S);
	// 106.1: the account box holds the keyboard; the HUD then leaves the selection to clicks and keys
	bool IsTypingAccount() const;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	// 39.1: the active look, read once in Build; every ride panel takes colour, shape and type from it
	const FWLHudStyle* St = nullptr;
	void Build();
	void BuildRideLayer(class UCanvasPanel* Root); // tech debt #4: the parts of Build
	void BuildMenuPage(class UCanvasPanel* Root);
	// 50.3: the mask of the current ride mode decides which element is drawn; the ticks get their bit
	void TickWorkout(const AWLBike* Bike, bool bVisible, bool bEnabled, bool bMessageOn);
	void TickMessage(bool bEnabled);
	void TickMenuPanel(const AWLBike* Bike, bool bMessageOn); // tech debt #4: the open menu, out of NativeTick
	// Route of the loaded world for the loading screen: name, length, elevation gain, lead-in
	FString RouteInfo(const AWLBike& Bike) const;
	// Key overview (H): keyboard, gamepad, mouse and menu controls
	FString KeyHelp() const;
	void PaintProfile(const FWLPainter& P) const;
	void PaintRouteProfile(const FWLPainter& P) const;
	void PaintMap(const FWLPainter& P) const;
	void PaintWorkoutBars(const FWLPainter& P) const;
	void PaintPulse(const FWLPainter& P) const; // heart rate trace with faint zone bands (24.3)
	void PaintGear(const FWLPainter& P) const; // settings gear as line art (18.3)
	void PaintModeIcon(const FWLPainter& P, int32 Mode) const; // mode card icon in the 24-grid of the draft (24.3)
	void PaintCardCheck(const FWLPainter& P) const;            // white tick in the selected mode card
	void PaintMenuPage(const FWLPainter& P) const; // light page and the four-colour strip (22.1)
	void PaintBrandDot(const FWLPainter& P) const;
	void PaintHudPreview(const FWLPainter& P) const; // 54.10: the ride HUD as the HUD page sets it
	void PaintEyebrowDash(const FWLPainter& P) const;
	const AWLBike* GetBike() const;

	UTextBlock* Text(int32 Size, const FLinearColor& Color = FLinearColor::White, bool bBold = false);
	UWidget* Panel(UWidget* Content, float Alpha, float Padding);
	UWLPaint* Paint(void (UWLHudWidget::*Fn)(const FWLPainter&) const);
	UWLPaint* CardPaint(TFunction<void(const FWLPainter&)> Fn); // paint with its own drawing function (mode icons)

	// Power top left, bike computer bottom right
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Watts;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PowerLine;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PulseLine; // heart rate in its zone color
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LevelLine;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PointsLine;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> BadgeLine;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PowerUpLine;
	// 36.5: the power-up row as a button while one waits in the bag
	UPROPERTY(Transient) TObjectPtr<UBorder> PowerUpButton;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PowerUpText;
	UPROPERTY(Transient) TObjectPtr<UWidget> PowerPanel; // the power-up button grows it, the segment panel follows
	UPROPERTY(Transient) TObjectPtr<UTextBlock> DifficultyLine;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> GearLine;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ComputerLines;
	UPROPERTY(Transient) TObjectPtr<UWidget> ComputerPanel; // 50.3: the panel around the five lines follows "Computer"
	// 104.20: frame counter in the bottom right corner, refreshed every half second from the frames counted
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FpsText;
	float FpsTime = 0.f;
	int32 FpsFrames = 0;
	UPROPERTY(Transient) TObjectPtr<UWidget> Profile;
	UPROPERTY(Transient) TObjectPtr<UWidget> RouteProfile;
	UPROPERTY(Transient) TObjectPtr<UWidget> JunctionPanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> JunctionText;
	// 59.2: big call before a new workout section ("5" ... "1", then "Go" or "Rest")
	UPROPERTY(Transient) TObjectPtr<UWidget> WorkoutCallPanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutCall;
	// Race (8.4): countdown, start signal and remaining distance large above the center
	UPROPERTY(Transient) TObjectPtr<UWidget> RacePanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> RaceLine;
	// Rider list (8.6): the nearest bots with gap and W/kg, right below the map
	UPROPERTY(Transient) TObjectPtr<UWidget> RiderPanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> RiderTitle;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> RiderLines;
	// Chat (11.4): the last lines of the relay bottom left, the typed line below them
	UPROPERTY(Transient) TObjectPtr<UWidget> ChatPanel;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ChatLines;
	// Account (11.6): one text box on the account page, focused while the e-mail or password row is selected
	UPROPERTY(Transient) TObjectPtr<UWidget> AccountCard;
	UPROPERTY(Transient) TObjectPtr<class UEditableTextBox> AccountBox;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AccountFieldLabel;
	int32 AccountFocusedRow = 0; // 1 = e-mail, 2 = password, 0 = no field selected
	UFUNCTION()
	void OnAccountCommitted(const FText& Text, ETextCommit::Type Commit);
	UPROPERTY(Transient) TObjectPtr<UWidget> MiniMap;
	UPROPERTY(Transient) TObjectPtr<UWidget> WorldTitle; // name of the world above the map
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProfileLabel; // "nächste 1 km"
	UPROPERTY(Transient) TObjectPtr<UTextBlock> RouteLabel;   // "Runde"
	// Ride bar (36.3): one chip per ride action bottom left, a dropup above it; the HUD reads the
	// click areas this widget fills every frame
	void TickBar(const FGeometry& MyGeometry, bool bVisible); // bVisible = the ride layer is drawn
	static constexpr float ChipHeight = 66.f; // 44 px at 720p, the smallest comfortable target
	float StripPush = 0.f; // how far a narrow window pushed the strip right, out of the bar's way
	float TipOffset = 0.f; // where the hover tip last sat, so it is only moved when the bar moves
	int32 TipLastChip = INDEX_NONE; // 48.2: the chip the tip last described, kept across the gap between two chips
	UPROPERTY(Transient) TObjectPtr<UWidget> ChipBar;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> ChipBorders; // in the order of AWLHud::EChip, the gear border twice
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ChipLabels;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CameraValue; // the view under the camera label
	UPROPERTY(Transient) TObjectPtr<UTextBlock> GearValue;    // the number between − and + of the gear chip
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ChipTipText;  // hover text above the chips
	UPROPERTY(Transient) TObjectPtr<UBorder> ChipTip;         // its own pill above the bar, hidden while nothing is hovered
	UPROPERTY(Transient) TObjectPtr<UWidget> ChipPopup;       // camera views or gestures above the bar
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> PopRows;
	UPROPERTY(Transient) TArray<TObjectPtr<UWidget>> PopBoxes; // the row with its fixed height: hiding the border alone leaves an empty row
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> PopLabels;

	// Segment timer top left below the power
	UPROPERTY(Transient) TObjectPtr<UWidget> SegmentPanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SegmentName;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SegmentClock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SegmentInfo;

	// Workout top center: targets or message
	UPROPERTY(Transient) TObjectPtr<UWidget> WorkoutPanel;
	UPROPERTY(Transient) TObjectPtr<UWidget> WorkoutKeyPanel; // the symbol keys left of the panel
	UPROPERTY(Transient) TObjectPtr<UWidget> WorkoutBody;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutMessage;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutName;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutSection;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutLabel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutTarget;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutActual;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutCadence;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutClock;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutTotal; // 54.4: time left in the whole workout
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutNext;
	// 36.4: the workout keys as buttons - less, value, more and "next segment"
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> WorkoutButtons;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> WorkoutButtonLabels;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorkoutPercentText;

	// Heart rate (24.3): own panel bottom left with the trace of the last minutes, only with a sensor
	UPROPERTY(Transient) TObjectPtr<UWidget> PulsePanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PulseValue;

	// Main and pause menu with a large map; RideLayer is the ride HUD
	UPROPERTY(Transient) TObjectPtr<UWidget> RideLayer;
	UPROPERTY(Transient) TObjectPtr<UWidget> MenuPanel;
	UPROPERTY(Transient) TObjectPtr<UWidget> MenuMap; // on the right on the route and summary pages and in the pause menu (82.2, 90.1)
	// 104.31: the painted world map (Scripts/dump_world_maps.py -> /Game/UI/Map_<Welt>), loaded once per world.
	// The brush is Slate's handle on it and has to outlive the paint call, so it lives here
	UPROPERTY(Transient) TObjectPtr<UTexture2D> MapTexture;
	FSlateBrush MapBrush;
	FString MapTextureWorld;
	void EnsureMapTexture();
	void LoadMapTexture(const FString& World, TObjectPtr<UTexture2D>& Texture, FSlateBrush& Brush);
	// 106.3: the world page shows the whole map of the marked world (not the loaded one): its own texture,
	// loaded when the selection moves. Without it (a downloaded world) the card stays plain
	UPROPERTY(Transient) TObjectPtr<UTexture2D> WorldMapTexture;
	FSlateBrush WorldMapBrush;
	FString WorldMapWorld;
	void EnsureWorldMapTexture(const FString& World);
	// 55.1: photo of the world above the map on the routes page (WorldShot)
	UPROPERTY(Transient) TObjectPtr<UWidget> MenuWorldShot;
	UPROPERTY(Transient) TObjectPtr<UBorder> MenuWorldShotCard;
	// 54.10: on the HUD page the same slot shows a preview of the ride HUD for the mode and mask set there
	UPROPERTY(Transient) TObjectPtr<UWidget> MenuHudPreview;
	// 56.2: on the mode page, what the marked mode does - above the map, in the photo's place
	UPROPERTY(Transient) TObjectPtr<UWidget> ModeInfo;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ModeInfoTitle;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ModeInfoText;
	UPROPERTY(Transient) TObjectPtr<UWidget> HelpPanel; // key overview, H shows it
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HelpText;
	// 94.11: names the weather while -wlcycle= runs through the four kinds (the Wandel clip of the demo)
	UPROPERTY(Transient) TObjectPtr<UWidget> CycleWeatherPanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CycleWeatherText;
	UPROPERTY(Transient) TObjectPtr<UWidget> LoadingPanel; // covers the old image while loading
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LoadingTitle;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LoadingInfo;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LoadingHint;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MenuTitle;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MenuHelp;
	// Header of every menu page (18.1, 22.1): brand, the four steps of the draft, profile chip and gear
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MenuBrand;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MenuPath;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MenuChip;
	// Step pills: number badge, label and the pill itself (active = white card, violet badge)
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> StepPills;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> StepBadges;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> StepLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> StepNumbers;
	// Page head: eyebrow above the headline, headline itself and the lead paragraph
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MenuEyebrow;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MenuLead;
	// Page background: showcase = garage/start map, the right side stays clear for the rider
	bool bMenuShowcase = false;
	// Settings (18.3): the five tabs above the title and the gear that opens the page from anywhere
	UPROPERTY(Transient) TObjectPtr<UWidget> MenuTabs;
	// Mode cards (24.3): the five modes as cards in a 3-column grid, the rows below keep garage, rides and quit
	static constexpr int32 ModeCardCount = 5;
	UPROPERTY(Transient) TObjectPtr<UWidget> ModeCards;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> ModeCardBorders;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> ModeCardChecks;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ModeCardNames;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ModeCardDescs;
	// 90.1: the worlds page - a stage with the selected world's photo and a strip of thumbnails around it
	static constexpr int32 WorldThumbCount = 5;
	static constexpr float WorldStageHeight = 330.f; // 760 wide: the 16:9 photo is cropped to the middle
	UPROPERTY(Transient) TObjectPtr<UWidget> WorldCards; // stage and strip
	UPROPERTY(Transient) TObjectPtr<UWidget> WorldStage;
	UPROPERTY(Transient) TObjectPtr<UBorder> WorldStagePhoto;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorldStageLevel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorldStageCount;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorldStageName;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorldStageStats;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WorldStageAction;
	UPROPERTY(Transient) TObjectPtr<UBorder> WorldStageActionPill;
	UPROPERTY(Transient) TArray<TObjectPtr<UWidget>> WorldThumbs;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> WorldThumbPhotos;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> WorldThumbNames;
	// 90.1: a chevron at each end of the strip while more worlds lie beyond it
	UPROPERTY(Transient) TObjectPtr<UWidget> WorldStripLeft;
	UPROPERTY(Transient) TObjectPtr<UWidget> WorldStripRight;
	// One photo per entry of WLWorldList(), loaded on the first visit of the page (1024 x 576 each)
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> WorldShots;
	UTexture2D* WorldShot(int32 World);
	// The photo as the border's brush image, cropped to the box's aspect around its middle band and tinted;
	// without a photo the box shows the world's accent instead
	static void SetPhoto(UBorder* Border, UTexture2D* Photo, float Aspect, const FLinearColor& Tint, const FLinearColor& Accent);
	// Route cards (24.5): type badge, name, length/elevation and the note (lead-in, active, ridden)
	static constexpr int32 RouteCardCount = 12;
	UPROPERTY(Transient) TObjectPtr<UWidget> RouteCards;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> RouteCardBorders;
	int32 RouteFirst = 0; // 106.1: first visible route card, moves only as far as the selection needs
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> RouteCardBadges;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> RouteCardBadgeTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> RouteCardNames;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> RouteCardStats;
	// Selection bar under the grid: which world and route the ride starts with
	UPROPERTY(Transient) TObjectPtr<UBorder> RouteBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> RouteBarText;
	// Device cards (24.7): one card per channel with a state badge; the calibration pill sits in the control card
	static constexpr int32 PairingCardCount = 4;
	UPROPERTY(Transient) TObjectPtr<UWidget> PairingCards;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> PairingCardBorders;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> PairingCardNames;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> PairingCardValues;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> PairingCardBadges;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> PairingCardBadgeTexts;
	UPROPERTY(Transient) TObjectPtr<UBorder> CalibrationPill;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CalibrationText;
	// Workout tiles (24.9): the category strip above the picker — preview image, name and description; the
	// strip shows a window around the selected tile, the rows below list that category
	static constexpr int32 WorkoutTileCount = 4;
	UPROPERTY(Transient) TObjectPtr<UWidget> WorkoutTiles;
	UPROPERTY(Transient) TObjectPtr<UWidget> WorkoutStripLeft;  // 106.2: chevron pills while more categories lie beyond
	UPROPERTY(Transient) TObjectPtr<UWidget> WorkoutStripRight;
	// 106.2: hands the HUD the click areas of a strip's two chevron pills (worlds or workout categories)
	void FillStripArrows(const UWidget* Left, const UWidget* Right) const;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> WorkoutTileCards;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> WorkoutTileImages;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> WorkoutTileNames;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> WorkoutTileDescs;
	// Preview bars per visible tile and row, filled every frame; the paint functions read them
	TArray<TArray<FVector2D>> WorkoutTileProfiles;
	TArray<FLinearColor> WorkoutTileBars; // bar color per tile: white on the strong field, dark accent on the wash
	TArray<TArray<FVector2D>> RowProfiles;
	TArray<float> RowDownloads; // 69.5: progress 0..1 of a downloading world row, -1 elsewhere
	UPROPERTY(Transient) TArray<TObjectPtr<UWidget>> RowPreviews; // profile preview in front of the value, workout rows only
	void PaintWorkoutTile(const FWLPainter& P, int32 Slot) const;
	void PaintRowPreview(const FWLPainter& P, int32 Cell) const;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> TabLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> TabPills; // pill around each settings tab (24.6)
	UPROPERTY(Transient) TObjectPtr<UBorder> GearButton;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> RowCells;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> RowMarks; // 18.5: the world's accent at the left edge of its card
	UPROPERTY(Transient) TObjectPtr<UWidget> SummaryCards;    // 18.6: the three main numbers as tiles
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> SummaryCardLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> SummaryCardValues;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LoadingBrand;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> RowLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> RowInfos; // 59.1: device rows stack the info under the name
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> RowValues;
};
