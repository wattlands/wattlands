#include "WLHud.h"
#include "WLBike.h"
#include "WLHudStyle.h"
#include "WLHudWidget.h"
#include "WLProfile.h"
#include "WLSettings.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// 36.1: the ride keys are one table; this checks the guards it carries and that it stays unambiguous
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudRideActionsTest, "Wattlands.Hud.RideActions",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudRideActionsTest::RunTest(const FString& Parameters)
{
	using ERideAction = AWLHud::ERideAction;

	// Riding, no menu, no workout: the plain state everything below starts from
	AWLHud::FRideState Ride;
	Ride.bBike = true;
	TestTrue(TEXT("Camera works while riding"), AWLHud::RideActionEnabled(ERideAction::Camera, Ride));
	TestTrue(TEXT("Gear works while riding"), AWLHud::RideActionEnabled(ERideAction::GearUp, Ride));
	TestTrue(TEXT("Photo works while riding"), AWLHud::RideActionEnabled(ERideAction::Photo, Ride));
	TestTrue(TEXT("Gesture works while riding"), AWLHud::RideActionEnabled(ERideAction::Gesture, Ride));
	TestTrue(TEXT("H works while riding"), AWLHud::RideActionEnabled(ERideAction::Keys, Ride));
	TestFalse(TEXT("No power-up, no power-up key"), AWLHud::RideActionEnabled(ERideAction::PowerUp, Ride));
	Ride.bPowerUp = true;
	TestTrue(TEXT("Power-up in the bag"), AWLHud::RideActionEnabled(ERideAction::PowerUp, Ride));

	// Ride keys stop with a menu, with the chat line, without a bike and while the world stands
	for (const TCHAR* Blocked : { TEXT("menu"), TEXT("chat"), TEXT("no bike"), TEXT("paused") })
	{
		AWLHud::FRideState State = Ride;
		State.bMenu = FCString::Strcmp(Blocked, TEXT("menu")) == 0;
		State.bTyping = FCString::Strcmp(Blocked, TEXT("chat")) == 0;
		State.bBike = FCString::Strcmp(Blocked, TEXT("no bike")) != 0;
		State.bPaused = FCString::Strcmp(Blocked, TEXT("paused")) == 0;
		TestFalse(FString::Printf(TEXT("Camera off with %s"), Blocked), AWLHud::RideActionEnabled(ERideAction::Camera, State));
		TestFalse(FString::Printf(TEXT("Gear off with %s"), Blocked), AWLHud::RideActionEnabled(ERideAction::GearDown, State));
		TestFalse(FString::Printf(TEXT("Photo off with %s"), Blocked), AWLHud::RideActionEnabled(ERideAction::Photo, State));
		TestFalse(FString::Printf(TEXT("Power-up off with %s"), Blocked), AWLHud::RideActionEnabled(ERideAction::PowerUp, State));
	}

	// Gear does not need a trainer: without one the virtual gear still changes the power
	AWLHud::FRideState NoTrainer = Ride;
	TestTrue(TEXT("Gear without a trainer"), AWLHud::RideActionEnabled(ERideAction::GearUp, NoTrainer));

	// The workout keys: a workout, no FTP test, and the arrows only on a trainer
	AWLHud::FRideState Workout = Ride;
	Workout.bWorkout = true;
	Workout.bSegment = true;
	Workout.bNextSegment = true;
	TestTrue(TEXT("E without a trainer"), AWLHud::RideActionEnabled(ERideAction::ErgToggle, Workout));
	TestFalse(TEXT("Up needs a trainer"), AWLHud::RideActionEnabled(ERideAction::WorkoutUp, Workout));
	Workout.bTrainer = true;
	TestTrue(TEXT("Up with a trainer"), AWLHud::RideActionEnabled(ERideAction::WorkoutUp, Workout));
	TestTrue(TEXT("Down with a trainer"), AWLHud::RideActionEnabled(ERideAction::WorkoutDown, Workout));
	TestTrue(TEXT("Skip with a segment"), AWLHud::RideActionEnabled(ERideAction::SkipSegment, Workout));
	AWLHud::FRideState NoSegment = Workout;
	NoSegment.bSegment = false;
	TestFalse(TEXT("Skip without a segment"), AWLHud::RideActionEnabled(ERideAction::SkipSegment, NoSegment));
	AWLHud::FRideState LastSegment = Workout;
	LastSegment.bNextSegment = false;
	TestFalse(TEXT("Skip on the last segment"), AWLHud::RideActionEnabled(ERideAction::SkipSegment, LastSegment));

	// The menu blocks the arrows but never did block E; both keep quiet in the FTP test
	AWLHud::FRideState Menu = Workout;
	Menu.bMenu = true;
	TestFalse(TEXT("Up with a menu"), AWLHud::RideActionEnabled(ERideAction::WorkoutUp, Menu));
	TestTrue(TEXT("E with a menu, as before"), AWLHud::RideActionEnabled(ERideAction::ErgToggle, Menu));
	AWLHud::FRideState FtpTestState = Workout;
	FtpTestState.bFtpTest = true;
	TestFalse(TEXT("E in the FTP test"), AWLHud::RideActionEnabled(ERideAction::ErgToggle, FtpTestState));
	TestFalse(TEXT("Skip in the FTP test"), AWLHud::RideActionEnabled(ERideAction::SkipSegment, FtpTestState));

	// No workout at all: E must not toggle ERG on a free ride
	TestFalse(TEXT("E without a workout"), AWLHud::RideActionEnabled(ERideAction::ErgToggle, Ride));

	// 131.1: the Click's up/down (and + / -) shift gears only while ERG does not hold the watts
	TestTrue(TEXT("Click gears in SIM"), AWLHud::ClickGearEnabled(Ride));
	AWLHud::FRideState Erg = Ride;
	Erg.bErg = true;
	TestFalse(TEXT("Click gears off under ERG"), AWLHud::ClickGearEnabled(Erg));
	AWLHud::FRideState NoBike = Ride;
	NoBike.bBike = false;
	TestFalse(TEXT("Click gears need a bike"), AWLHud::ClickGearEnabled(NoBike));
	AWLHud::FRideState TypingClick = Ride;
	TypingClick.bTyping = true;
	TestFalse(TEXT("Click gears off while typing"), AWLHud::ClickGearEnabled(TypingClick));

	// 131.1: Click buttons as menu keys: arrows navigate, A confirms like Enter, B goes back like Escape
	TestEqual(TEXT("Click up"), (int32)AWLHud::ClickMenuKeyMask(EKeys::Up), (int32)AWLHud::ClickMenuUp);
	TestEqual(TEXT("Click down"), (int32)AWLHud::ClickMenuKeyMask(EKeys::Down), (int32)AWLHud::ClickMenuDown);
	TestEqual(TEXT("Click left"), (int32)AWLHud::ClickMenuKeyMask(EKeys::Left), (int32)AWLHud::ClickMenuLeft);
	TestEqual(TEXT("Click right"), (int32)AWLHud::ClickMenuKeyMask(EKeys::Right), (int32)AWLHud::ClickMenuRight);
	TestEqual(TEXT("Click A is Enter"), (int32)AWLHud::ClickMenuKeyMask(EKeys::Enter), (int32)AWLHud::ClickMenuA);
	TestEqual(TEXT("Click B is Escape"), (int32)AWLHud::ClickMenuKeyMask(EKeys::Escape), (int32)AWLHud::ClickMenuB);
	TestEqual(TEXT("other keys have no Click button"), (int32)AWLHud::ClickMenuKeyMask(EKeys::M), 0);

	// H types a letter in the workout search, and nothing in the chat line
	AWLHud::FRideState Search = Ride;
	Search.bWorkoutSearch = true;
	TestFalse(TEXT("H in the workout search"), AWLHud::RideActionEnabled(ERideAction::Keys, Search));
	// 48.2: E is a letter there too, so it must not toggle ERG while typing a workout name
	Search.bWorkout = true;
	TestFalse(TEXT("E in the workout search"), AWLHud::RideActionEnabled(ERideAction::ErgToggle, Search));
	AWLHud::FRideState Typing = Ride;
	Typing.bTyping = true;
	TestFalse(TEXT("H in the chat line"), AWLHud::RideActionEnabled(ERideAction::Keys, Typing));
	TestTrue(TEXT("H with a menu, as before"), AWLHud::RideActionEnabled(ERideAction::Keys, Menu));

	// The table itself: every entry has a key or a gamepad button, and no button means two things
	const TArray<AWLHud::FRideAction> Actions = AWLHud::RideActionsFor(Workout);
	TestTrue(TEXT("The table has entries"), Actions.Num() > 0);
	TSet<FString> Seen;
	for (const AWLHud::FRideAction& Action : Actions)
	{
		TestTrue(TEXT("Key or gamepad button"), Action.Key.IsValid() || Action.PadKey.IsValid());
		for (const FKey& Key : { Action.Key, Action.PadKey })
		{
			if (Key.IsValid())
			{
				TestFalse(FString::Printf(TEXT("%s is bound twice"), *Key.ToString()), Seen.Contains(Key.ToString()));
				Seen.Add(Key.ToString());
			}
		}
	}
	return true;
}

// 38.9: the five gestures of Docs/konzept-fahrer.md 3.10: R, G, B and V for the first four, the pointing
// hand on the chip's dropup alone, and a name for each of them
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudGesturesTest, "Wattlands.Hud.Gestures",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudGesturesTest::RunTest(const FString& Parameters)
{
	AWLHud::FRideState Ride;
	Ride.bBike = true;
	TMap<int32, FKey> Keys;
	for (const AWLHud::FRideAction& Line : AWLHud::RideActionsFor(Ride))
	{
		if (Line.Id == AWLHud::ERideAction::Gesture)
		{
			Keys.Add(Line.Index, Line.Key);
		}
	}
	TestEqual(TEXT("four gestures have a key"), Keys.Num(), 4);
	TestTrue(TEXT("R: thumb up"), Keys.FindRef(0) == EKeys::R);
	TestTrue(TEXT("G: wave"), Keys.FindRef(1) == EKeys::G);
	TestTrue(TEXT("B: elbow"), Keys.FindRef(2) == EKeys::B);
	TestTrue(TEXT("V: victory"), Keys.FindRef(3) == EKeys::V);
	TestFalse(TEXT("the pointing hand is on the chip alone"), Keys.Contains(4));
	// The chip's click runs every dropup row, the keyless pointing hand included
	for (int32 i = 0; i < AWLHud::GestureCount; ++i)
	{
		TestTrue(FString::Printf(TEXT("gesture %d can be chosen from the chip"), i), AWLHud::IsGestureIndex(i));
	}
	TestFalse(TEXT("no gesture before the first row"), AWLHud::IsGestureIndex(-1));
	TestFalse(TEXT("no gesture past the last row"), AWLHud::IsGestureIndex(AWLHud::GestureCount));

	// 38.10: the drink and the shake have their own keys (T, X) and sit in the dropup with the gestures
	TMap<AWLHud::ERideAction, FKey> Extras;
	for (const AWLHud::FRideAction& Line : AWLHud::RideActionsFor(Ride))
	{
		if (Line.Id == AWLHud::ERideAction::Drink || Line.Id == AWLHud::ERideAction::Shake)
		{
			Extras.Add(Line.Id, Line.Key);
		}
	}
	TestTrue(TEXT("T: drink"), Extras.FindRef(AWLHud::ERideAction::Drink) == EKeys::T);
	TestTrue(TEXT("X: shake"), Extras.FindRef(AWLHud::ERideAction::Shake) == EKeys::X);
	AWLHud::FRideState Busy = Ride;
	Busy.bActivity = true;
	// 129.5: behind a running wipe, drink or shake the wish waits
	TestTrue(TEXT("a drink may be wished for while the arms are busy"), AWLHud::RideActionEnabled(AWLHud::ERideAction::Drink, Busy));
	TestTrue(TEXT("a shake may be wished for while the arms are busy"), AWLHud::RideActionEnabled(AWLHud::ERideAction::Shake, Busy));
	// And the other way round: a running gesture locks the drink and the shake, as StartActivity does
	TestFalse(TEXT("no gesture while the arms are busy"), AWLHud::RideActionEnabled(AWLHud::ERideAction::Gesture, Busy));
	AWLHud::FRideState Waving = Ride;
	Waving.bGesture = true;
	TestFalse(TEXT("no drink during a gesture"), AWLHud::RideActionEnabled(AWLHud::ERideAction::Drink, Waving));
	TestFalse(TEXT("no shake during a gesture"), AWLHud::RideActionEnabled(AWLHud::ERideAction::Shake, Waving));

	// Every gesture of the dropup has its own name
	TestEqual(TEXT("seven rows in the dropup"), AWLHud::GestureCount, 7);
	TSet<FString> Names;
	for (int32 i = 0; i < AWLHud::GestureCount; ++i)
	{
		const FString Name = AWLHud::GestureName(i);
		TestFalse(FString::Printf(TEXT("gesture %d has a name"), i), Name.IsEmpty());
		TestFalse(FString::Printf(TEXT("gesture %d is named once (%s)"), i, *Name), Names.Contains(Name));
		Names.Add(Name);
	}
	// Out of range reads the last, so the dropup never draws an empty row
	TestEqual(TEXT("past the end gives the last name"), AWLHud::GestureName(AWLHud::GestureCount), AWLHud::GestureName(AWLHud::GestureCount - 1));
	TestEqual(TEXT("before the first gives the first name"), AWLHud::GestureName(-1), AWLHud::GestureName(0));
	return true;
}

// 36.2: the ride shows the pointer, but not in photo mode or the pause, and not after three idle seconds
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudPointerTest, "Wattlands.Hud.Pointer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudPointerTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Pointer while riding"), AWLHud::PointerVisible(0.5f, false, false, false));
	TestTrue(TEXT("Pointer stays for three seconds"), AWLHud::PointerVisible(2.9f, false, false, false));
	TestFalse(TEXT("Pointer hides when idle"), AWLHud::PointerVisible(3.1f, false, false, false));
	TestFalse(TEXT("Pointer hides exactly at three seconds"), AWLHud::PointerVisible(3.f, false, false, false));
	TestFalse(TEXT("No pointer in photo mode"), AWLHud::PointerVisible(0.5f, true, false, false));
	TestFalse(TEXT("No pointer in a paused world outside a menu"), AWLHud::PointerVisible(0.5f, false, true, false));
	TestTrue(TEXT("Dev flag keeps it visible"), AWLHud::PointerVisible(99.f, false, false, true));
	TestTrue(TEXT("Dev flag wins over the pause"), AWLHud::PointerVisible(99.f, false, true, true));
	TestFalse(TEXT("Dev flag does not show it in photo mode"), AWLHud::PointerVisible(99.f, true, false, true));

	// 40.1: a still mouse does not wake the pointer, but a button press does - otherwise the first
	// click after the idle seconds was dropped and the bar seemed to need a double click
	TestFalse(TEXT("Still mouse, no button: asleep"), AWLHud::PointerWakes(false, false));
	TestTrue(TEXT("Movement wakes it"), AWLHud::PointerWakes(true, false));
	TestTrue(TEXT("A click wakes it"), AWLHud::PointerWakes(false, true));
	TestTrue(TEXT("Moving and clicking wakes it"), AWLHud::PointerWakes(true, true));
	return true;
}

// 36.5: the ride layer and everything clickable on it (chips, workout buttons, power-up row) hide together
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudRideLayerTest, "Wattlands.Hud.RideLayer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudRideLayerTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Ride layer while riding"), AWLHud::RideLayerVisible(true, 0, false, false, false));
	TestTrue(TEXT("Ride layer in slim"), AWLHud::RideLayerVisible(true, 1, false, false, false));
	TestFalse(TEXT("No ride layer with HUD off"), AWLHud::RideLayerVisible(true, 2, false, false, false));
	TestFalse(TEXT("No ride layer with a hidden HUD"), AWLHud::RideLayerVisible(false, 0, false, false, false));
	TestFalse(TEXT("No ride layer in the menu"), AWLHud::RideLayerVisible(true, 0, true, false, false));
	TestFalse(TEXT("No ride layer in photo mode"), AWLHud::RideLayerVisible(true, 0, false, true, false));
	TestFalse(TEXT("No ride layer while loading"), AWLHud::RideLayerVisible(true, 0, false, false, true));
	return true;
}

// 36.3: every chip of the ride bar does the ride action of its key; the pause chip keeps the guards of M
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudChipsTest, "Wattlands.Hud.Chips",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudChipsTest::RunTest(const FString& Parameters)
{
	using ERideAction = AWLHud::ERideAction;
	AWLHud::FRideState Ride;
	Ride.bBike = true;

	// Every chip carries exactly the action of its key, and that action sits in the ride table with a key
	const TArray<AWLHud::FRideAction> Table = AWLHud::RideActionsFor(Ride);
	const TArray<TPair<AWLHud::EChip, ERideAction>> Expected = {
		{ AWLHud::EChip::Camera, ERideAction::Camera },     { AWLHud::EChip::GearDown, ERideAction::GearDown },
		{ AWLHud::EChip::GearUp, ERideAction::GearUp },     { AWLHud::EChip::Erg, ERideAction::ErgToggle },
		{ AWLHud::EChip::Photo, ERideAction::Photo },       { AWLHud::EChip::Gestures, ERideAction::Gesture },
		{ AWLHud::EChip::Grip, ERideAction::Grip },         { AWLHud::EChip::Keys, ERideAction::Keys },
	};
	TestEqual(TEXT("Chip count matches the enum"), AWLHud::ChipCount, static_cast<int32>(AWLHud::EChip::Pause) + 1);
	TSet<ERideAction> Used;
	for (const TPair<AWLHud::EChip, ERideAction>& Row : Expected)
	{
		const FString Name = FString::Printf(TEXT("Chip %d"), static_cast<int32>(Row.Key)); // named, so a wrong row is findable
		TestEqual(FString::Printf(TEXT("%s does the action of its key"), *Name), static_cast<int32>(AWLHud::ChipAction(Row.Key)), static_cast<int32>(Row.Value));
		TestFalse(FString::Printf(TEXT("%s has its own action"), *Name), Used.Contains(Row.Value));
		Used.Add(Row.Value);
		const AWLHud::FRideAction* Entry = Table.FindByPredicate([&Row](const AWLHud::FRideAction& Line) { return Line.Id == Row.Value; });
		TestNotNull(FString::Printf(TEXT("%s is in the ride table"), *Name), Entry);
		if (Entry)
		{
			TestTrue(FString::Printf(TEXT("%s has a key"), *Name), Entry->Key.IsValid());
		}
	}

	// The pause chip greys out exactly where M does: a typed "m" is a letter, nothing else blocks it
	TestTrue(TEXT("Pause works while riding"), AWLHud::ChipEnabled(AWLHud::EChip::Pause, Ride));
	AWLHud::FRideState Typing = Ride;
	Typing.bTyping = true;
	TestFalse(TEXT("Pause off in the chat line"), AWLHud::ChipEnabled(AWLHud::EChip::Pause, Typing));
	AWLHud::FRideState Menu = Ride;
	Menu.bMenu = true;
	TestTrue(TEXT("Pause with a menu, as M"), AWLHud::ChipEnabled(AWLHud::EChip::Pause, Menu));
	AWLHud::FRideState Search = Ride;
	Search.bWorkoutSearch = true;
	TestFalse(TEXT("Tasten off in the workout search"), AWLHud::ChipEnabled(AWLHud::EChip::Keys, Search));

	// 48.2: the tip follows the pointer, survives the gap between two chips and ends off the bar
	TestEqual(TEXT("tip on the hovered chip"), AWLHud::RideBarTipChip(3, 1, true, -1), 3);
	TestEqual(TEXT("tip in the gap keeps the last"), AWLHud::RideBarTipChip(-1, 3, true, -1), 3);
	TestEqual(TEXT("tip off the bar"), AWLHud::RideBarTipChip(-1, 3, false, -1), INDEX_NONE);
	TestEqual(TEXT("no tip yet"), AWLHud::RideBarTipChip(-1, INDEX_NONE, true, -1), INDEX_NONE);
	TestEqual(TEXT("forced tip"), AWLHud::RideBarTipChip(3, 5, true, 1), 1);

	// Every other chip follows its ride key
	for (const TCHAR* Blocked : { TEXT("menu"), TEXT("chat"), TEXT("no bike"), TEXT("paused") })
	{
		AWLHud::FRideState State = Ride;
		State.bMenu = FCString::Strcmp(Blocked, TEXT("menu")) == 0;
		State.bTyping = FCString::Strcmp(Blocked, TEXT("chat")) == 0;
		State.bBike = FCString::Strcmp(Blocked, TEXT("no bike")) != 0;
		State.bPaused = FCString::Strcmp(Blocked, TEXT("paused")) == 0;
		TestFalse(FString::Printf(TEXT("Camera off with %s"), Blocked), AWLHud::ChipEnabled(AWLHud::EChip::Camera, State));
	}

	// ERG follows E: it needs a workout and stops in the FTP test, trainer or not
	AWLHud::FRideState Workout = Ride;
	Workout.bWorkout = true;
	TestTrue(TEXT("ERG in a workout"), AWLHud::ChipEnabled(AWLHud::EChip::Erg, Workout));
	TestFalse(TEXT("ERG without a workout"), AWLHud::ChipEnabled(AWLHud::EChip::Erg, Ride));
	AWLHud::FRideState FtpTestState = Workout;
	FtpTestState.bFtpTest = true;
	TestFalse(TEXT("ERG in the FTP test"), AWLHud::ChipEnabled(AWLHud::EChip::Erg, FtpTestState));

	// The gear halves need no trainer, the way the virtual gear works without one
	TestTrue(TEXT("Gear up without a trainer"), AWLHud::ChipEnabled(AWLHud::EChip::GearUp, Ride));
	return true;
}

// 36.4: the workout buttons do what Up, Down and N do, and are greyed exactly where those keys are
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudWorkoutButtonsTest, "Wattlands.Hud.WorkoutButtons",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudWorkoutButtonsTest::RunTest(const FString& Parameters)
{
	using EWorkoutButton = AWLHud::EWorkoutButton;
	using ERideAction = AWLHud::ERideAction;
	TestEqual(TEXT("Minus is WorkoutDown"), static_cast<int32>(AWLHud::WorkoutAction(EWorkoutButton::Down)), static_cast<int32>(ERideAction::WorkoutDown));
	TestEqual(TEXT("Plus is WorkoutUp"), static_cast<int32>(AWLHud::WorkoutAction(EWorkoutButton::Up)), static_cast<int32>(ERideAction::WorkoutUp));
	TestEqual(TEXT("Skip is SkipSegment"), static_cast<int32>(AWLHud::WorkoutAction(EWorkoutButton::Skip)), static_cast<int32>(ERideAction::SkipSegment));

	// A workout on a trainer, in the middle of the plan: everything works
	AWLHud::FRideState Workout;
	Workout.bBike = true;
	Workout.bTrainer = true;
	Workout.bWorkout = true;
	Workout.bSegment = true;
	Workout.bNextSegment = true;
	for (int32 i = 0; i < AWLHud::WorkoutButtonCount; ++i)
	{
		TestTrue(FString::Printf(TEXT("Button %d works in a workout"), i), AWLHud::WorkoutButtonEnabled(static_cast<EWorkoutButton>(i), Workout));
	}

	// The FTP test greys all three, the last segment only the skip
	AWLHud::FRideState FtpTestState = Workout;
	FtpTestState.bFtpTest = true;
	for (int32 i = 0; i < AWLHud::WorkoutButtonCount; ++i)
	{
		TestFalse(FString::Printf(TEXT("Button %d off in the FTP test"), i), AWLHud::WorkoutButtonEnabled(static_cast<EWorkoutButton>(i), FtpTestState));
	}
	AWLHud::FRideState Last = Workout;
	Last.bNextSegment = false;
	TestFalse(TEXT("Skip off on the last segment"), AWLHud::WorkoutButtonEnabled(EWorkoutButton::Skip, Last));
	TestTrue(TEXT("Plus on the last segment"), AWLHud::WorkoutButtonEnabled(EWorkoutButton::Up, Last));

	// Without a trainer the arrows are the pedals, so the percent buttons follow them
	AWLHud::FRideState NoTrainer = Workout;
	NoTrainer.bTrainer = false;
	TestFalse(TEXT("Minus without a trainer"), AWLHud::WorkoutButtonEnabled(EWorkoutButton::Down, NoTrainer));
	TestTrue(TEXT("Skip without a trainer"), AWLHud::WorkoutButtonEnabled(EWorkoutButton::Skip, NoTrainer));

	// A menu, the chat line or no bike block the panel like they block the keys
	for (const TCHAR* Blocked : { TEXT("menu"), TEXT("chat"), TEXT("no bike") })
	{
		AWLHud::FRideState State = Workout;
		State.bMenu = FCString::Strcmp(Blocked, TEXT("menu")) == 0;
		State.bTyping = FCString::Strcmp(Blocked, TEXT("chat")) == 0;
		State.bBike = FCString::Strcmp(Blocked, TEXT("no bike")) != 0;
		TestFalse(FString::Printf(TEXT("Skip off with %s"), Blocked), AWLHud::WorkoutButtonEnabled(EWorkoutButton::Skip, State));
	}
	AWLHud::FRideState NoBike = Workout;
	NoBike.bBike = false;
	TestFalse(TEXT("Plus without a bike"), AWLHud::WorkoutButtonEnabled(EWorkoutButton::Up, NoBike));
	TestFalse(TEXT("Minus without a bike"), AWLHud::WorkoutButtonEnabled(EWorkoutButton::Down, NoBike));
	return true;
}

// 39.1: every HUD style is complete and readable - a filled palette, sane sizes and WCAG contrast
// against its own panel (4.5:1 for text, 3:1 for the large numbers and accent marks)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudStylesTest, "Wattlands.Hud.Styles",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudStylesTest::RunTest(const FString& Parameters)
{
	const int32 Count = int32(EWlHudStyle::Count);
	TestEqual(TEXT("Four styles"), Count, 4);
	for (int32 i = 0; i < Count; ++i)
	{
		const FWLHudStyle& Style = WlHudStyleFor(i);
		const FString Label = FString::Printf(TEXT("style %d (%s)"), i, Style.Name ? Style.Name : TEXT("?"));

		TestTrue(Label + TEXT(": has a name"), Style.Name && *Style.Name);
		TestTrue(Label + TEXT(": panel radius"), Style.Radius > 0.f);
		TestTrue(Label + TEXT(": chip radius"), Style.ChipRadius > 0.f);
		TestTrue(Label + TEXT(": power width"), Style.PowerWidth > 0.f);
		TestTrue(Label + TEXT(": map size"), Style.MapSize > 0.f);
		TestTrue(Label + TEXT(": strip width"), Style.StripWidth > 0.f);
		TestTrue(Label + TEXT(": profile height"), Style.ProfileHeight > 0.f);
		TestTrue(Label + TEXT(": route height"), Style.RouteHeight > 0.f);
		for (const int32 Size : { Style.WattsSize, Style.ClockSize, Style.ValueSize, Style.SmallSize, Style.ComputerSize })
		{
			TestTrue(Label + TEXT(": font sizes are positive"), Size > 0);
		}
		// The small print is the floor a HUD can still be read at
		TestTrue(Label + TEXT(": small size readable"), Style.SmallSize >= 10);

		// 54.12: the panel fill stays below opaque, so the road shows through; the buttons do not (their
		// label contrast is a fixed number). Only Klassik draws a strip behind the chips.
		TestTrue(Label + TEXT(": panel below opaque"), Style.Panel.A <= 0.9f && Style.Panel.A >= 0.6f);
		TestTrue(Label + TEXT(": strong panel below opaque"), Style.PanelStrong.A <= 0.9f && Style.PanelStrong.A >= 0.6f);
		TestEqual(Label + TEXT(": buttons stay opaque"), Style.Chip.A, 1.f);
		TestEqual(Label + TEXT(": chip strip"), Style.Bar.A, i == 1 ? 0.38f : 0.f);

		// Text roles on the panel of the style
		TestTrue(Label + TEXT(": Text 4.5:1"), WlHudContrast(Style.Text, Style.Panel) >= 4.5f);
		TestTrue(Label + TEXT(": Muted 4.5:1"), WlHudContrast(Style.Muted, Style.Panel) >= 4.5f);
		TestTrue(Label + TEXT(": AccentText 4.5:1"), WlHudContrast(Style.AccentText, Style.Panel) >= 4.5f);
		TestTrue(Label + TEXT(": Good 4.5:1"), WlHudContrast(Style.Good, Style.Panel) >= 4.5f);
		TestTrue(Label + TEXT(": Warn 4.5:1"), WlHudContrast(Style.Warn, Style.Panel) >= 4.5f);
		TestTrue(Label + TEXT(": Bad 4.5:1"), WlHudContrast(Style.Bad, Style.Panel) >= 4.5f);
		// The accent marks are allowed the 3:1 of large text
		TestTrue(Label + TEXT(": Accent 3:1"), WlHudContrast(Style.Accent, Style.Panel) >= 3.f);
		// The big watt number and the workout target take their colour from the zone, the graphs from the
		// grade; both are large areas, so 3:1 is the bar
		for (int32 Zone = 0; Zone < 7; ++Zone)
		{
			TestTrue(FString::Printf(TEXT("%s: Zone[%d] 3:1"), *Label, Zone), WlHudContrast(Style.Zone[Zone], Style.Panel) >= 3.f);
		}
		for (int32 Grade = 0; Grade < 4; ++Grade)
		{
			TestTrue(FString::Printf(TEXT("%s: Grade[%d] 3:1"), *Label, Grade), WlHudContrast(Style.Grade[Grade], Style.Panel) >= 3.f);
		}
		// Chips carry text too: the label must read on the resting and the hovered fill
		TestTrue(Label + TEXT(": ChipText on Chip 4.5:1"), WlHudContrast(Style.ChipText, Style.Chip) >= 4.5f);
		TestTrue(Label + TEXT(": ChipText on ChipHover 4.5:1"), WlHudContrast(Style.ChipText, Style.ChipHover) >= 4.5f);
	}
	// A stored index outside the table falls back instead of reading garbage
	TestTrue(TEXT("Clamp below"), FCString::Strcmp(WlHudStyleName(-3), WlHudStyleName(0)) == 0);
	TestTrue(TEXT("Clamp above"), FCString::Strcmp(WlHudStyleName(99), WlHudStyleName(Count - 1)) == 0);
	// The default (1) is the classic look, the one the HUD had before the styles
	TestTrue(TEXT("Default is Classic"), FCString::Strcmp(WlHudStyleName(1), TEXT("Klassik")) == 0);
	return true;
}

// 50.2: the HUD page - its rows for one mode, the switch of an element and the way back to the display tab
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudMenuPageTest, "Wattlands.Hud.MenuPage",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudMenuPageTest::RunTest(const FString& Parameters)
{
	using EItem = AWLHud::EItem;
	// The page reads everything from the profile it is handed; the test sets it, so it does not depend
	// on what the developer's stored profile happens to hold (language, switches, masks)
	UWLProfile* Profile = NewObject<UWLProfile>();
	Profile->Language = 0;
	Profile->HudMode = 0;
	for (int32 Mode = 0; Mode < WLHudElements::NumModes; ++Mode)
	{
		Profile->HudShown[Mode] = WLHudElements::DefaultMask(EWLHudMode(Mode));
	}
	const int32 Free = int32(EWLHudMode::Free);
	const int32 Workout = int32(EWLHudMode::Workout);

	// Rows: mode, main switch, style, a header, one row per element, the reset and "Zurück"
	TArray<AWLHud::FMenuRow> Rows = AWLHud::HudPageRows(*Profile, Free);
	const int32 FirstElement = 4;
	TestEqual(TEXT("row count"), Rows.Num(), FirstElement + WLHudElements::NumElements + 2);
	TestEqual(TEXT("first row is the ride mode"), int32(Rows[0].Item), int32(EItem::HudRideMode));
	TestEqual(TEXT("mode row names the free ride"), Rows[0].Value, FString(TEXT("‹ Freie Fahrt ›")));
	TestEqual(TEXT("second row is the main switch"), int32(Rows[1].Item), int32(EItem::HudMaster));
	TestEqual(TEXT("switch on by default"), Rows[1].Value, FString(TEXT("‹ An ›")));
	TestEqual(TEXT("third row is the style, moved from the display tab"), int32(Rows[2].Item), int32(EItem::HudStyle));
	TestEqual(TEXT("the element list has a header"), int32(Rows[3].Item), int32(EItem::Header));
	TestEqual(TEXT("reset before back"), int32(Rows[Rows.Num() - 2].Item), int32(EItem::HudReset));
	TestEqual(TEXT("back is the last row"), int32(Rows.Last().Item), int32(EItem::Back));

	// One row per element, in the order of the enum, each showing its own bit
	for (int32 Index = 0; Index < WLHudElements::NumElements; ++Index)
	{
		const AWLHud::FMenuRow& Row = Rows[FirstElement + Index];
		const EWLHudElement Element = EWLHudElement(Index);
		const FString Name(WLHudElements::Name(Element));
		TestEqual(*FString::Printf(TEXT("%s: is an element row"), *Name), int32(Row.Item), int32(EItem::HudElement));
		TestEqual(*FString::Printf(TEXT("%s: carries its index"), *Name), Row.Gear, Index);
		TestEqual(*FString::Printf(TEXT("%s: label"), *Name), Row.Label, Name);
		const FString Expected = WLHudElements::Shows(WLHudElements::DefaultMask(EWLHudMode::Free), Element)
			? FString(TEXT("‹ An ›")) : FString(TEXT("‹ Aus ›"));
		TestEqual(*FString::Printf(TEXT("%s: value"), *Name), Row.Value, Expected);
	}

	// Switching one element changes its own row and no other; switching it back restores the row
	const int32 Power = int32(EWLHudElement::Power);
	Profile->HudShown[Free] = WLHudElements::Toggle(Profile->HudShown[Free], EWLHudElement::Power);
	Rows = AWLHud::HudPageRows(*Profile, Free);
	TestEqual(TEXT("power off"), Rows[FirstElement + Power].Value, FString(TEXT("‹ Aus ›")));
	for (int32 Index = 0; Index < WLHudElements::NumElements; ++Index)
	{
		if (Index != Power)
		{
			TestTrue(*FString::Printf(TEXT("element %d untouched"), Index), Rows[FirstElement + Index].Value == FString(TEXT("‹ An ›")));
		}
	}
	Profile->HudShown[Free] = WLHudElements::Toggle(Profile->HudShown[Free], EWLHudElement::Power);
	Rows = AWLHud::HudPageRows(*Profile, Free);
	TestEqual(TEXT("power back on"), Rows[FirstElement + Power].Value, FString(TEXT("‹ An ›")));

	// The page lists the standard set of the chosen mode: the workout hides race and rider list
	Rows = AWLHud::HudPageRows(*Profile, Workout);
	TestEqual(TEXT("mode row follows the choice"), Rows[0].Value, FString(TEXT("‹ Workout ›")));
	TestEqual(TEXT("workout: no race row on"), Rows[FirstElement + int32(EWLHudElement::Race)].Value, FString(TEXT("‹ Aus ›")));
	TestEqual(TEXT("workout: no rider list"), Rows[FirstElement + int32(EWLHudElement::Riders)].Value, FString(TEXT("‹ Aus ›")));
	TestEqual(TEXT("workout: power stays on"), Rows[FirstElement + Power].Value, FString(TEXT("‹ An ›")));
	TestEqual(TEXT("workout: mode choice does not touch the free ride"), int32(Profile->HudShown[Free]),
		int32(WLHudElements::DefaultMask(EWLHudMode::Free)));

	// The main switch is the old "Aus": off leaves the element rows as they are
	Profile->HudMode = 2;
	Rows = AWLHud::HudPageRows(*Profile, Free);
	TestEqual(TEXT("master off"), Rows[1].Value, FString(TEXT("‹ Aus ›")));
	TestEqual(TEXT("off keeps the elements"), Rows[FirstElement + Power].Value, FString(TEXT("‹ An ›")));
	Profile->HudMode = 1;

	// The five modes step in both directions and wrap
	TestEqual(TEXT("one mode forward"), AWLHud::HudModeStep(0, 1), 1);
	TestEqual(TEXT("one mode back"), AWLHud::HudModeStep(0, -1), WLHudElements::NumModes - 1);
	TestEqual(TEXT("forward over the end"), AWLHud::HudModeStep(WLHudElements::NumModes - 1, 1), 0);
	TestEqual(TEXT("mode stays"), AWLHud::HudModeStep(2, 0), 2);

	// The way back: the HUD page returns to the display tab of the settings, every other page to the main menu
	TestTrue(TEXT("HUD returns to the settings"), AWLHud::BackTarget(AWLHud::EMenu::Hud) == AWLHud::EMenu::Settings);
	TestTrue(TEXT("settings to the main menu"), AWLHud::BackTarget(AWLHud::EMenu::Settings) == AWLHud::EMenu::Main);
	TestTrue(TEXT("mode to the main menu"), AWLHud::BackTarget(AWLHud::EMenu::Main) == AWLHud::EMenu::Main);
	TestTrue(TEXT("race to the main menu"), AWLHud::BackTarget(AWLHud::EMenu::Race) == AWLHud::EMenu::Main);
	return true;
}

// Tech debt #1: the row selection of TickMenu, without input devices
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudNavigateTest, "Wattlands.Hud.Navigate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudNavigateTest::RunTest(const FString& Parameters)
{
	auto Row = [](bool bEnabled) { return AWLHud::FMenuRow{ AWLHud::EItem::Info, TEXT("Row"), TEXT(""), bEnabled }; };
	// 0 header, 1 a, 2 b, 3 locked, 4 c, 5 back
	const TArray<AWLHud::FMenuRow> Rows = { Row(false), Row(true), Row(true), Row(false), Row(true), Row(true) };
	auto Nav = [&](int32 Index, int32 Clicked, int32 Page, int32 PageSize, int32 Step)
	{
		return AWLHud::NavigateMenu(Rows, Index, Clicked, Page, PageSize, Step);
	};
	TestEqual(TEXT("a header on top is no target"), Nav(0, INDEX_NONE, 0, 15, 0), 1);
	TestEqual(TEXT("an index past the end is clamped"), Nav(99, INDEX_NONE, 0, 15, 0), 5);
	TestEqual(TEXT("no input keeps the row"), Nav(2, INDEX_NONE, 0, 15, 0), 2);
	TestEqual(TEXT("down"), Nav(1, INDEX_NONE, 0, 15, 1), 2);
	TestEqual(TEXT("down skips a locked row"), Nav(2, INDEX_NONE, 0, 15, 1), 4);
	TestEqual(TEXT("up skips a locked row"), Nav(4, INDEX_NONE, 0, 15, -1), 2);
	TestEqual(TEXT("the wheel steps by one"), Nav(1, INDEX_NONE, 0, 15, 3), 2);
	TestEqual(TEXT("down wraps over the end and the header"), Nav(5, INDEX_NONE, 0, 15, 1), 1);
	TestEqual(TEXT("up wraps from the first target"), Nav(1, INDEX_NONE, 0, 15, -1), 5);
	TestEqual(TEXT("a click wins over keys"), Nav(1, 4, 1, 2, 1), 4);
	TestEqual(TEXT("page down keeps its direction past a locked row"), Nav(1, INDEX_NONE, 1, 2, 0), 4);
	TestEqual(TEXT("page up"), Nav(4, INDEX_NONE, -1, 2, 0), 2);
	TestEqual(TEXT("page down stops at the end"), Nav(4, INDEX_NONE, 1, 2, 0), 5);
	TestEqual(TEXT("no rows"), AWLHud::NavigateMenu({}, 3, INDEX_NONE, 0, 15, 1), 0);
	return true;
}

// 106.1: long lists keep their window; the wheel scrolls it and drags the selection along; step rows by their arrows
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudScrollTest, "Wattlands.Hud.Scroll",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudScrollTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a visible selection keeps the window"), AWLHud::FollowWindow(4, 6, 5, 20), 4);
	TestEqual(TEXT("below the window: it moves just enough"), AWLHud::FollowWindow(4, 10, 5, 20), 6);
	TestEqual(TEXT("above the window: the selection becomes the first row"), AWLHud::FollowWindow(4, 2, 5, 20), 2);
	TestEqual(TEXT("no window past the end"), AWLHud::FollowWindow(18, 19, 5, 20), 15);
	TestEqual(TEXT("a short list starts at the top"), AWLHud::FollowWindow(3, 2, 15, 6), 0);

	auto Row = [](bool bEnabled) { return AWLHud::FMenuRow{ AWLHud::EItem::Info, TEXT("Row"), TEXT(""), bEnabled }; };
	TArray<AWLHud::FMenuRow> Rows;
	for (int32 i = 0; i < 20; ++i)
	{
		Rows.Add(Row(i != 7 && i != 8)); // 7 and 8 are headers
	}
	int32 Index = 6, First = 4;
	AWLHud::ScrollMenu(Rows, Index, First, 5, 1);
	TestTrue(TEXT("scrolling keeps a selection that stays visible"), First == 5 && Index == 6);
	AWLHud::ScrollMenu(Rows, Index, First, 5, 2);
	TestTrue(TEXT("a selection above the window is dragged past the headers"), First == 7 && Index == 9);
	AWLHud::ScrollMenu(Rows, Index, First, 5, 99);
	TestTrue(TEXT("the window stops at the end"), First == 15 && Index == 15);
	AWLHud::ScrollMenu(Rows, Index, First, 5, -99);
	TestTrue(TEXT("scrolling up drags it to the last visible row"), First == 0 && Index == 4);

	TestTrue(TEXT("a stepped value"), AWLHud::IsStepRow({ AWLHud::EItem::Weight, TEXT("Gewicht"), TEXT("‹ 72 kg ›") }));
	TestFalse(TEXT("a plain value"), AWLHud::IsStepRow({ AWLHud::EItem::History, TEXT("Fahrt"), TEXT("42 km") }));
	TestFalse(TEXT("the garage only opens"), AWLHud::IsStepRow({ AWLHud::EItem::Garage, TEXT("Garage"), TEXT("‹ 10 Watt-Punkte ›") }));
	TestFalse(TEXT("a locked row"), AWLHud::IsStepRow({ AWLHud::EItem::Weight, TEXT("Gewicht"), TEXT("‹ 72 kg ›"), false }));
	return true;
}

// 90.1: left/right on the worlds page steps through the world rows only, around the end
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudStepWorldTest, "Wattlands.Hud.StepWorld",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudStepWorldTest::RunTest(const FString& Parameters)
{
	auto World = [](int32 i) { return AWLHud::FMenuRow{ AWLHud::EItem::World, TEXT("World"), TEXT(""), true, i }; };
	// 0..2 worlds, 3 back
	const TArray<AWLHud::FMenuRow> Rows = { World(0), World(1), World(2), { AWLHud::EItem::Back, TEXT("Back"), TEXT("") } };
	TestEqual(TEXT("no key keeps the row"), AWLHud::StepWorld(Rows, 1, 0, 1), 1);
	TestEqual(TEXT("right"), AWLHud::StepWorld(Rows, 1, 1, 1), 2);
	TestEqual(TEXT("right wraps past the last world, not onto back"), AWLHud::StepWorld(Rows, 2, 1, 2), 0);
	TestEqual(TEXT("left wraps to the last world"), AWLHud::StepWorld(Rows, 0, -1, 0), 2);
	TestEqual(TEXT("right from back steps on from the stage's world"), AWLHud::StepWorld(Rows, 3, 1, 1), 2);
	TestEqual(TEXT("left from back steps back from the stage's world"), AWLHud::StepWorld(Rows, 3, -1, 1), 0);
	TestEqual(TEXT("a pick out of range is clamped"), AWLHud::StepWorld(Rows, 3, 1, 9), 0);
	TestEqual(TEXT("a page without worlds stays"), AWLHud::StepWorld({ Rows[3] }, 0, 1, 0), 0);
	// 69.5: a world removed on the page leaves a gap (Gear 1 is gone); the step searches the stage world by Gear
	const TArray<AWLHud::FMenuRow> Gap = { World(0), World(2), { AWLHud::EItem::Back, TEXT("Back"), TEXT("") } };
	TestEqual(TEXT("right steps from a shown world"), AWLHud::StepWorld(Gap, 0, 1, 0), 1);
	TestEqual(TEXT("right from back starts at the stage world, not at its row number"), AWLHud::StepWorld(Gap, 2, 1, 2), 0);
	TestEqual(TEXT("left from back starts at the stage world"), AWLHud::StepWorld(Gap, 2, -1, 2), 0);
	return true;
}

// Tech debt #1: every page builds rows with a target, so TickMenu always has a selected row; the profile lists
// the same rows on its page and on the first settings tab
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudPagesTest, "Wattlands.Hud.Pages",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudPagesTest::RunTest(const FString& Parameters)
{
	using EMenu = AWLHud::EMenu;
	using EItem = AWLHud::EItem;
	// A bare world without a level: the HUD has no rider, so the pages show what they show before a ride
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WLHudPagesTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	AWLHud* Hud = World->SpawnActor<AWLHud>();
	if (TestNotNull(TEXT("HUD spawned"), Hud))
	{
		// Summary lists the rows BuildSummary made at the end of a ride, None is no page
		for (const EMenu Page : { EMenu::Main, EMenu::Pause, EMenu::Settings, EMenu::Hud, EMenu::Pairing, EMenu::History,
			EMenu::Worlds, EMenu::Routes, EMenu::Workouts, EMenu::Profile, EMenu::Account, EMenu::Race, EMenu::Group,
			EMenu::FtpTest, EMenu::Devices, EMenu::Strava })
		{
			Hud->Menu = Page;
			Hud->SettingsTab = 0;
			if (Page == EMenu::History)
			{
				Hud->BuildHistory(); // like Summary, the rides page is built when it opens
			}
			const TArray<AWLHud::FMenuRow> Rows = Hud->MenuRows();
			const FString Name = FString::Printf(TEXT("page %d"), int32(Page));
			if (!TestFalse(*FString::Printf(TEXT("%s has rows"), *Name), Rows.IsEmpty()))
			{
				continue;
			}
			const int32 Index = AWLHud::NavigateMenu(Rows, 0, INDEX_NONE, 0, AWLHud::MaxMenuRows, 0);
			TestTrue(*FString::Printf(TEXT("%s selects a target"), *Name), Rows[Index].bEnabled);
		}
		auto Items = [Hud](EMenu Page)
		{
			Hud->Menu = Page;
			Hud->SettingsTab = 0;
			TArray<EItem> Out;
			for (const AWLHud::FMenuRow& Row : Hud->MenuRows())
			{
				Out.Add(Row.Item);
			}
			return Out;
		};
		const TArray<EItem> Profile = Items(EMenu::Profile);
		TestTrue(TEXT("profile page and settings tab list the same rows"), Profile == Items(EMenu::Settings));
		TestTrue(TEXT("the profile has the maximum heart rate"), Profile.Contains(EItem::MaxHeartRate));
		TestTrue(TEXT("the profile ends with back"), !Profile.IsEmpty() && Profile.Last() == EItem::Back);
		// Info row: the running app version, shown but not selectable
		Hud->Menu = EMenu::Settings;
		Hud->SettingsTab = 0;
		const TArray<AWLHud::FMenuRow> SettingsRows = Hud->MenuRows();
		const AWLHud::FMenuRow* VersionRow = SettingsRows.FindByPredicate([](const AWLHud::FMenuRow& Row) { return Row.Item == EItem::Version; });
		if (TestNotNull(TEXT("settings show the version"), VersionRow))
		{
			TestFalse(TEXT("the version row is not selectable"), VersionRow->bEnabled);
			TestFalse(TEXT("the version row has a value"), VersionRow->Value.IsEmpty());
		}
		// 100.5: the garage frames the face on the rider's own rows only (Figure .. GlassesOn lead the tab)
		Hud->Menu = EMenu::Settings;
		Hud->SettingsTab = 1;
		Hud->MenuIndex = 0;
		TestTrue(TEXT("the figure row frames the face"), Hud->GarageOnRider());
		Hud->MenuIndex = 4;
		TestTrue(TEXT("the glasses row frames the face"), Hud->GarageOnRider());
		Hud->MenuIndex = 5;
		TestFalse(TEXT("the first gear row shows the whole bike"), Hud->GarageOnRider());
		Hud->SettingsTab = 0;
		Hud->MenuIndex = 0;
		TestFalse(TEXT("another tab is no garage"), Hud->GarageOnRider());
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// 56.1: the step names of -wlmenusteps: the four pages of the start flow and the five settings tabs
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLMenuStepTest, "Wattlands.Hud.MenuSteps",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLMenuStepTest::RunTest(const FString& Parameters)
{
	int32 Tab = 0;
	TestTrue(TEXT("devices is the overview of step 1"), AWLHud::MenuStepPage(TEXT("devices"), Tab) == AWLHud::EMenu::Pairing);
	TestTrue(TEXT("mode"), AWLHud::MenuStepPage(TEXT("mode"), Tab) == AWLHud::EMenu::Main);
	TestTrue(TEXT("worlds"), AWLHud::MenuStepPage(TEXT("worlds"), Tab) == AWLHud::EMenu::Worlds);
	TestTrue(TEXT("routes"), AWLHud::MenuStepPage(TEXT("routes"), Tab) == AWLHud::EMenu::Routes);
	// 56.2: "page:row" marks a row of the page (the mode clip walks through the five modes)
	int32 Row = 0;
	TestTrue(TEXT("mode:3 is the mode page"), AWLHud::MenuStepPage(TEXT("mode:3"), Tab, &Row) == AWLHud::EMenu::Main);
	TestEqual(TEXT("mode:3 marks row 3"), Row, 3);
	TestTrue(TEXT("a plain step"), AWLHud::MenuStepPage(TEXT("mode"), Tab, &Row) == AWLHud::EMenu::Main);
	TestEqual(TEXT("a plain step marks no row"), Row, int32(INDEX_NONE));
	TestTrue(TEXT("a row needs a number"), AWLHud::MenuStepPage(TEXT("mode:x"), Tab, &Row) == AWLHud::EMenu::None);
	TestTrue(TEXT("no negative row"), AWLHud::MenuStepPage(TEXT("mode:-1"), Tab, &Row) == AWLHud::EMenu::None);
	TestTrue(TEXT("a row without a caller for it"), AWLHud::MenuStepPage(TEXT("mode:2"), Tab) == AWLHud::EMenu::None);
	// Every mode card explains itself on the right, other rows have nothing to explain
	for (const AWLHud::EItem Item : { AWLHud::EItem::Ride, AWLHud::EItem::Workout, AWLHud::EItem::FtpTest, AWLHud::EItem::Race, AWLHud::EItem::GroupRide })
	{
		TestFalse(*FString::Printf(TEXT("mode %d is explained"), int32(Item)), AWLHud::ModeExplanation(Item).IsEmpty());
	}
	TestTrue(TEXT("the garage is no mode"), AWLHud::ModeExplanation(AWLHud::EItem::Garage).IsEmpty());
	// The tab number comes out of the name; one past the last tab is no page, so a typo cannot open a tab
	// that does not exist
	for (int32 Index = 0; Index < AWLHud::SettingsTabCount; ++Index)
	{
		const FString Name = FString::Printf(TEXT("settings%d"), Index);
		TestTrue(*Name, AWLHud::MenuStepPage(Name, Tab) == AWLHud::EMenu::Settings);
		TestEqual(*FString::Printf(TEXT("%s names its tab"), *Name), Tab, Index);
	}
	TestTrue(TEXT("one past the last tab"), AWLHud::MenuStepPage(TEXT("settings5"), Tab) == AWLHud::EMenu::None);
	TestTrue(TEXT("a typo"), AWLHud::MenuStepPage(TEXT("device"), Tab) == AWLHud::EMenu::None);
	TestTrue(TEXT("nothing"), AWLHud::MenuStepPage(TEXT(""), Tab) == AWLHud::EMenu::None);
	// Case and spaces around it do not matter
	TestTrue(TEXT("upper case"), AWLHud::MenuStepPage(TEXT(" Settings3 "), Tab) == AWLHud::EMenu::Settings);
	TestEqual(TEXT("upper case names its tab"), Tab, 3);
	TestTrue(TEXT("settings without a number"), AWLHud::MenuStepPage(TEXT("settings"), Tab) == AWLHud::EMenu::None);
	TestTrue(TEXT("settings10"), AWLHud::MenuStepPage(TEXT("settings10"), Tab) == AWLHud::EMenu::None);

	// The path each step builds is the stack of a player who clicked there, so "Back" goes the same way
	using EMenu = AWLHud::EMenu;
	auto PathIs = [this](const TCHAR* What, EMenu Page, const TArray<EMenu>& Expected)
	{
		TestTrue(What, AWLHud::MenuStepPath(Page) == Expected);
	};
	PathIs(TEXT("path to the devices"), EMenu::Pairing, { EMenu::Pairing });
	PathIs(TEXT("path to the mode"), EMenu::Main, { EMenu::Pairing, EMenu::Main });
	PathIs(TEXT("path to the worlds"), EMenu::Worlds, { EMenu::Pairing, EMenu::Main, EMenu::Worlds });
	PathIs(TEXT("path to the routes"), EMenu::Routes, { EMenu::Pairing, EMenu::Main, EMenu::Worlds, EMenu::Routes });
	PathIs(TEXT("path to the settings"), EMenu::Settings, { EMenu::Pairing, EMenu::Main, EMenu::Settings });
	return true;
}

// 54.1: the automatic camera: the dropup's last row, and the cycle it walks through
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCameraAutoTest, "Wattlands.Hud.CameraAuto",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCameraAutoTest::RunTest(const FString& Parameters)
{
	const int32 Views = AWLHud::CameraViewCount;

	// Every view has its own name, and the row behind them is the automatic camera. Compared through T():
	// the names come in the profile's language
	TSet<FString> Names;
	for (int32 View = 0; View < Views; ++View)
	{
		const FString Name = AWLHud::CameraViewName(View);
		TestFalse(FString::Printf(TEXT("view %d has a name"), View), Name.IsEmpty());
		Names.Add(Name);
	}
	TestEqual(TEXT("names differ"), Names.Num(), Views);
	TestEqual(TEXT("the last row is the automatic camera"), AWLHud::CameraViewName(Views), FString(WLSettings::T(TEXT("automatisch"))));

	// Key 9 reaches that row (85.1: it was key 8 before the dynamic camera): the ride table carries it with
	// the index of the automatic camera, so the key and the dropup lead to the same thing
	AWLHud::FRideState Ride;
	Ride.bBike = true;
	const TArray<AWLHud::FRideAction> Table = AWLHud::RideActionsFor(Ride);
	const AWLHud::FRideAction* AutoKey = Table.FindByPredicate(
		[](const AWLHud::FRideAction& Line) { return Line.Key == EKeys::Nine; });
	TestNotNull(TEXT("key 9 is in the ride table"), AutoKey);
	if (AutoKey)
	{
		TestTrue(TEXT("key 9 is a camera key"), AutoKey->Id == AWLHud::ERideAction::Camera);
		TestEqual(TEXT("key 9 is the automatic camera"), AutoKey->Index, Views);
	}
	// 54.14: the keypad's 9 reaches the same row
	const AWLHud::FRideAction* PadAuto = Table.FindByPredicate(
		[](const AWLHud::FRideAction& Line) { return Line.Key == EKeys::NumPadNine; });
	TestNotNull(TEXT("keypad 9 is in the ride table"), PadAuto);
	if (PadAuto)
	{
		TestEqual(TEXT("keypad 9 is the automatic camera"), PadAuto->Index, Views);
	}
	// 85.1: key 8 is the dynamic camera, the last of the views
	const AWLHud::FRideAction* DynamicKey = Table.FindByPredicate(
		[](const AWLHud::FRideAction& Line) { return Line.Key == EKeys::Eight; });
	TestNotNull(TEXT("key 8 is in the ride table"), DynamicKey);
	if (DynamicKey)
	{
		TestTrue(TEXT("key 8 is a camera key"), DynamicKey->Id == AWLHud::ERideAction::Camera);
		TestEqual(TEXT("key 8 is the dynamic camera"), DynamicKey->Index, int32(AWLBike::ECameraView::Dynamic));
	}

	// The minute: 59.9 s keep the view, the 60th second moves on, and the clock starts over from the rest
	float Clock = 0.f;
	TestEqual(TEXT("59.9 s keep the view"), AWLBike::StepCameraAuto(2, Clock, 59.9f), 2);
	TestEqual(TEXT("at 60 s the next view"), AWLBike::StepCameraAuto(2, Clock, 0.1f), 3);
	TestTrue(TEXT("the clock starts over"), Clock < 0.01f);
	Clock = 0.f;
	TestEqual(TEXT("a long frame changes one view, not two"), AWLBike::StepCameraAuto(2, Clock, 61.f), 3);
	TestTrue(TEXT("the second past the minute is kept"), FMath::IsNearlyEqual(Clock, 1.f, 0.01f));

	// The cycle at 30 fps: eight minutes visit every view once and come back to the first. Half a second
	// more, because 1/30 s summed in float lands a hair below the full minute
	Clock = 0.f;
	int32 View = 0;
	TSet<int32> Seen;
	int32 Changes = 0;
	for (int32 Frame = 0; Frame < Views * 60 * 30 + 15; ++Frame)
	{
		const int32 Next = AWLBike::StepCameraAuto(View, Clock, 1.f / 30.f);
		if (Next != View)
		{
			++Changes;
			TestTrue(TEXT("stays a view"), Next >= 0 && Next < Views);
		}
		View = Next;
		Seen.Add(View);
	}
	TestEqual(TEXT("one change a minute"), Changes, Views);
	TestEqual(TEXT("every view was shown"), Seen.Num(), Views);
	TestEqual(TEXT("back at the start"), View, 0);
	return true;
}

// 54.10: the preview of the HUD page draws one box per switched-on element, where Build places it
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLHudPreviewTest, "Wattlands.Hud.Preview",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLHudPreviewTest::RunTest(const FString& Parameters)
{
	const FBox2D Screen(FVector2D(0.f, 0.f), FVector2D(1920.f, 1080.f));
	for (int32 Style = 0; Style < int32(EWlHudStyle::Count); ++Style)
	{
		const FWLHudStyle& S = WlHudStyleFor(Style);
		const TArray<TPair<EWLHudElement, FBox2D>> All = UWLHudWidget::PreviewLayout(WLHudElements::All, S);
		// One element can have more than one box (the workout's key column), so count the elements
		auto Elements = [](const TArray<TPair<EWLHudElement, FBox2D>>& Boxes)
		{
			TSet<EWLHudElement> Seen;
			for (const auto& B : Boxes)
			{
				Seen.Add(B.Key);
			}
			return Seen.Num();
		};
		TestEqual(FString::Printf(TEXT("style %d: every element has its box"), Style), Elements(All), WLHudElements::NumElements);
		auto Find = [](const TArray<TPair<EWLHudElement, FBox2D>>& Boxes, EWLHudElement Element)
		{
			const TPair<EWLHudElement, FBox2D>* Hit = Boxes.FindByPredicate([Element](const auto& B) { return B.Key == Element; });
			return Hit ? Hit->Value : FBox2D(ForceInit);
		};
		for (const TPair<EWLHudElement, FBox2D>& B : All)
		{
			TestTrue(FString::Printf(TEXT("style %d: %s lies on the screen"), Style, WLHudElements::Name(B.Key)),
				Screen.IsInsideOrOn(B.Value.Min) && Screen.IsInsideOrOn(B.Value.Max) && B.Value.GetArea() > 0.f); // the map and the ribbon touch the edge
		}
		// Every switch takes exactly its own box away
		for (int32 i = 0; i < WLHudElements::NumElements; ++i)
		{
			const EWLHudElement Element = EWLHudElement(i);
			const TArray<TPair<EWLHudElement, FBox2D>> Less = UWLHudWidget::PreviewLayout(WLHudElements::Toggle(WLHudElements::All, Element), S);
			TestEqual(FString::Printf(TEXT("style %d: without %s one element fewer"), Style, WLHudElements::Name(Element)), Elements(Less), WLHudElements::NumElements - 1);
			TestFalse(FString::Printf(TEXT("style %d: %s is gone"), Style, WLHudElements::Name(Element)), Find(Less, Element).bIsValid);
		}
		// The corners: power top left, map top right, computer bottom right, ride bar bottom left
		TestTrue(TEXT("power top left"), Find(All, EWLHudElement::Power).Min.X < 100.f && Find(All, EWLHudElement::Power).Min.Y < 100.f);
		TestTrue(TEXT("map top right"), Find(All, EWLHudElement::MapTitle).Max.X > 1800.f && Find(All, EWLHudElement::MapTitle).Min.Y < 100.f);
		TestTrue(TEXT("computer bottom right"), Find(All, EWLHudElement::Computer).Max.X > 1800.f && Find(All, EWLHudElement::Computer).Max.Y > 900.f);
		TestTrue(TEXT("ride bar bottom left"), Find(All, EWLHudElement::Chips).Min.X < 100.f && Find(All, EWLHudElement::Chips).Max.Y > 950.f);
		// Panels that follow another move up when it is off, as in the ride
		const float SegmentTop = Find(All, EWLHudElement::Segment).Min.Y;
		const float SegmentAlone = Find(UWLHudWidget::PreviewLayout(WLHudElements::Toggle(WLHudElements::All, EWLHudElement::Power), S), EWLHudElement::Segment).Min.Y;
		TestTrue(FString::Printf(TEXT("style %d: the segment timer moves up without the power panel (%.0f -> %.0f)"), Style, SegmentTop, SegmentAlone), SegmentAlone < SegmentTop - 100.f);
		const float RidersTop = Find(All, EWLHudElement::Riders).Min.Y;
		const float RidersAlone = Find(UWLHudWidget::PreviewLayout(WLHudElements::Toggle(WLHudElements::All, EWLHudElement::MapTitle), S), EWLHudElement::Riders).Min.Y;
		TestTrue(FString::Printf(TEXT("style %d: the rider list moves up without the map"), Style), RidersAlone < RidersTop - 100.f);
		TestEqual(TEXT("an empty mask draws nothing"), UWLHudWidget::PreviewLayout(0, S).Num(), 0);
	}
	// The page's switches read "On" / "Off": the translation keys match with their case, so the device
	// badge's "aus" no longer overwrites "Aus" (it did, and the page showed "‹ off ›" next to "‹ On ›")
	TestEqual(TEXT("Aus is Off"), FString(WLSettings::T(TEXT("Aus"), 1)), FString(TEXT("Off")));
	TestEqual(TEXT("aus is off"), FString(WLSettings::T(TEXT("aus"), 1)), FString(TEXT("off")));
	TestEqual(TEXT("Automatisch is Automatic"), FString(WLSettings::T(TEXT("Automatisch"), 1)), FString(TEXT("Automatic")));
	TestEqual(TEXT("Noch {0} keeps its own case"), FString(WLSettings::T(TEXT("Noch {0}"), 1)), FString(TEXT("{0} to go")));
	// Each mode's standard set shows in the preview as it is
	for (int32 Mode = 0; Mode < WLHudElements::NumModes; ++Mode)
	{
		const uint16 Mask = WLHudElements::DefaultMask(EWLHudMode(Mode));
		TSet<EWLHudElement> Seen;
		for (const auto& B : UWLHudWidget::PreviewLayout(Mask, WlHudStyleFor(0)))
		{
			Seen.Add(B.Key);
		}
		TestEqual(FString::Printf(TEXT("mode %d: the elements of its set"), Mode), Seen.Num(), int32(FMath::CountBits(Mask)));
	}
	return true;
}

#endif
