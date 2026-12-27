#pragma once

#include "CoreMinimal.h"

// Workout made of segments, power as FTP fraction (0.75 = 75 % FTP). Pure logic, no render code.
// Warmup/Cooldown/Ramp behave the same (linear from Power to PowerEnd), the type only remains for the .zwo export.
enum class EWLSegment : uint8 { Steady, Warmup, Ramp, Cooldown, Intervals, FreeRide };

struct FWLSegment
{
	EWLSegment Type = EWLSegment::Steady;
	float Duration = 0.f;     // s; Intervals: duration of the on part
	float Power = 0.f;        // Steady; ramps: start value; Intervals: on
	float PowerEnd = 0.f;     // ramps: end value; Intervals: off
	float OffDuration = 0.f;  // only Intervals
	int32 Repeat = 1;         // only Intervals
	float Cadence = 0.f;      // rpm, 0 = no target; Intervals: on
	float CadenceOff = 0.f;   // only Intervals: cadence in the off part
	// 88.1: heart rate band in bpm from a .fit heart-rate step, 0 = power target. Power is then only the
	// estimate ERG starts from (WLWorkout::HeartErg moves it until the pulse is in the band)
	float HeartLow = 0.f;
	float HeartHigh = 0.f;

	// Total length in s (Intervals: all repetitions)
	float Length() const { return Type == EWLSegment::Intervals ? Repeat * (Duration + OffDuration) : Duration; }
	bool operator==(const FWLSegment&) const = default;
};

// Targets at a point in time
struct FWLWorkoutTarget
{
	float Watts = 0.f;                // 0 = no target (freeride, end)
	float Cadence = 0.f;              // 0 = no target
	float HeartLow = 0.f;             // 88.1: bpm band, 0 = power target
	float HeartHigh = 0.f;
	int32 Segment = INDEX_NONE;       // current segment
	int32 NextSegment = INDEX_NONE;   // INDEX_NONE = last segment
	int32 Repeat = 0;                 // Intervals: current repetition (from 0)
	bool bOn = true;                  // Intervals: on or off part
	float Remaining = 0.f;            // s until the next target change (end of segment or on/off switch)
	bool bFinished = false;
};

struct FWLWorkout
{
	FString Name;
	FString Description;
	FString Category;  // 19.2: first <tag name="..."/>; empty for files without tags
	TArray<FWLSegment> Segments;

	float Duration() const;
	// Start of segment Index in seconds, Duration() past the end: 35.2 jumps here to skip a segment
	float SegmentStart(int32 Index) const;
	FWLWorkoutTarget TargetAt(float Seconds, float Ftp) const;

	// Workout XML (.zwo). Unknown elements are skipped,
	// missing or invalid values abort (false, reason in OutError, Out stays unchanged).
	// 115.1: heart bands as % of the maximum heart rate (HeartLowPct/HeartHighPct) are resolved with MaxBpm;
	// without it only the bpm attributes (HeartLow/HeartHigh) are accepted. Load passes the profile's MaxHeartRate.
	static bool FromZwo(const FString& Xml, FWLWorkout& Out, FString& OutError, float MaxBpm = 0.f);
	// 88.1: Garmin/TrainingPeaks workout file (.fit, workout_step messages). Steps with time, repeat blocks,
	// targets power (% FTP or W, converted with Ftp), heart rate (% of MaxBpm or bpm), cadence and open.
	// Open-duration steps (TrainingPeaks appends an open cooldown) are dropped; other durations abort.
	static bool FromFit(const TArray<uint8>& Data, float Ftp, float MaxBpm, FWLWorkout& Out, FString& OutError);
	// Full path: relative paths start at Workouts/ in the project folder, absolute ones stay unchanged
	static FString ResolvePath(const FString& Path);
	// Load a .zwo or .fit file (.fit with FTP and maximum heart rate of the profile) (path as in ResolvePath); OutError names only the reason, not the path
	static bool Load(const FString& Path, FWLWorkout& Out, FString& OutError);
	// All .zwo and .fit in Workouts/ and Saved/Workouts/, sorted (relative names) – the library in the menu
	static TArray<FString> Files();
	// The generated workouts from Workouts/catalog.txt; empty if the file is missing
	static TArray<FString> CatalogFiles();
	FString ToZwo() const;
	bool operator==(const FWLWorkout&) const = default;
};

// Evaluation for the workout HUD, without render code
namespace WLWorkout
{
	// Power zone from the FTP fraction: 1 (below 60 %) to 6 (from 119 %), 0 = no target (freeride)
	int32 Zone(float FtpFraction);
	// Heart rate zone from the maximum rate (profile): 1 (below 60 %) to 5 (from 90 %), 0 = no heart rate
	int32 HeartZone(float Bpm, float MaxBpm);
	// Menu search (18.4): every word of the query must occur in the text, ignoring case
	bool Matches(const FString& Query, const FString& Text);
	// Library grouping (19.2): the ten catalog categories in display order, then unknown categories in the
	// order of their first file; files without a tag share the group named "" (the menu shows "Weitere")
	const TArray<FString>& CategoryOrder();
	// Indices grouped by category in the order above; entries keep their order inside a group
	TArray<TPair<FString, TArray<int32>>> GroupCategories(const TArray<FString>& Categories);
	// Text the library search matches against: name, category, duration/intensity (with the target type,
	// file format and source of 93.1), description and blocks
	FString SearchText(const FString& Name, const FString& Category, const FString& Value, const FString& Description, const FString& Blocks);
	// 88.1: one step of the heart-rate ERG: the watt offset on top of the estimate, moved by at most 0.5 W/s
	// toward the band middle while the pulse is outside [Low, High], clamped to ±Limit. Bpm 0 (no sensor) and the
	// first HeartSettle seconds of a step (InStep, the pulse still follows the last change) hold it
	constexpr float HeartSettle = 150.f;
	float HeartErg(float Adjust, float Bpm, float Low, float High, float InStep, float Dt, float Limit);
	// 88.1: estimated FTP fraction for a heart rate as fraction of the maximum (60 % → 0.55, 90 % → 1.0)
	float HeartToFtp(float HeartFraction);
	// 106.25: ERG target ramp with a standstill guard. The watts handed to the trainer follow the target at
	// most ErgRampUp W/s up and ErgRampDown W/s down; a stop (ErgStillDelay s of cadence and power below the
	// thresholds, continuous) drops them to ErgSpinUp at once so the rider can start again, and a rider resumed from
	// a stop counts as riding again only after ErgPedalDelay s of pedalling.
	constexpr float ErgStillDelay = 3.f;
	constexpr float ErgPedalDelay = 1.f;
	constexpr float ErgSpinUp = 40.f;
	constexpr float ErgRampUp = 10.f;
	constexpr float ErgRampDown = 20.f;
	struct FErgRamp
	{
		float Applied = 0.f;        // W held by the trainer right now
		float StillTime = 0.f;      // s without pedalling (continuous)
		float PedalTime = 0.f;      // s of pedalling while stopped (continuous)
		float SinceResume = 0.f;    // s since the last confirmed resume (0 while stopped and before the first stop)
		bool bStopped = false;      // standstill confirmed
		bool bEverStopped = false;  // the session has stopped at least once
		// 106.25: time that counts as "inside the step" for HeartErg — the 150 s settle starts again after a stop
		float SettleTime(float StepElapsed) const { return bEverStopped ? FMath::Min(StepElapsed, SinceResume) : StepElapsed; }
	};
	// bPaused: the menu froze the world. The bike keeps its last cadence and watts then, so they do not count:
	// a pause is a standstill
	float ErgRamp(FErgRamp& State, float Desired, float Cadence, float Watts, float Dt, bool bPaused = false);
	// Actual vs. target power: 0 = on target (within 5 %), 1 = close (within 15 %), 2 = clearly off. Without a target 0.
	int32 Deviation(float Watts, float Target);
	// Beep between two frames: 0 = none, 1 = countdown (remaining time drops to 3, 2, 1 s), 2 = target change or end
	int32 Beep(const FWLWorkoutTarget& Before, const FWLWorkoutTarget& Now);
	// 59.2: the number of the big countdown before a target change - 5, 4, 3, 2, 1 in the last five seconds, 0 otherwise
	int32 CountdownSeconds(const FWLWorkoutTarget& Now);
	// 59.2: which call a target change gets - 1 = "Go" (harder), -1 = "Rest" (easier), 0 = none.
	// NewWatts is the target at the change, AheadWatts one second later: a ramp that starts at the old
	// value (erholung.zwo: steady 0.5 into a ramp 0.5..0.65) counts by where it goes
	int32 ChangeDirection(float OldWatts, float NewWatts, float AheadWatts);
	// Short summary for workout selection: duration as "45:00", mean FTP fraction (weighted by duration, ramps with
	// the mean value, 0 = without target) and the blocks as "4× 3:00 Z5 · 10:00 Z2"
	FString Clock(float Seconds);
	float Intensity(const FWLWorkout& Workout);
	// 93.1: what a workout aims at. Heart steps hold the ERG at an estimate instead of their power targets;
	// None = only free-ride steps, so there is no target to name
	enum class ETarget { None, Power, Heart, Mixed };
	ETarget TargetType(const FWLWorkout& Workout);
	// 115.1: with MaxBpm a heart-rate segment names its heart zone ("♥Z3"), otherwise its power zone; a
	// repeating pattern of segments counts as one group ("3× (10:00 ♥Z3 · 4:00 ♥Z2)")
	FString Blocks(const FWLWorkout& Workout, float MaxBpm = 0.f);
	// 24.9: one line for a category tile, e.g. "Just below threshold, high return"; empty for unknown categories
	// (their name is data from the file's tags, the description is UI copy)
	FString CategoryDescription(const FString& Category, int32 Language = 0);
	// 24.9: the workout as a preview for the picker — Samples points evenly spread over the duration with the
	// target as FTP fraction (0 = freeride), x from 0 to 1. Drawn as bars above the name.
	TArray<FVector2D> Profile(const FWLWorkout& Workout, int32 Samples = 48);
}
