#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WLPowerSource.generated.h"

class FSocket;
class FInternetAddr;

// Base for power sources: keyboard, trainer via the BLE bridge, ANT+ later.
UCLASS(Abstract, ClassGroup = (Wattlands))
class UWLPowerSource : public UActorComponent
{
	GENERATED_BODY()

public:
	// Current power in watts; called every frame
	virtual float GetWatts(float DeltaSeconds) { return 0.f; }

	// Cadence in rpm, 0 = unknown
	virtual float GetCadence() const { return 0.f; }

	// Heart rate in bpm, 0 = no sensor
	virtual float GetHeartRate() const { return 0.f; }

	// Is the source currently delivering real data?
	virtual bool IsActive() const { return true; }

	// Pass the grade of the course to the hardware
	virtual void SetGrade(float GradePercent) {}

	// Virtual gear: 1 to MaxGear, 0 = source cannot shift
	virtual void ShiftGear(int32 Delta) {}
	virtual int32 GetGear() const { return 0; }

	// ERG: trainer holds this power, 0 = free simulation (grade and gear have an effect)
	virtual void SetErgTarget(float TargetWatts) {}
};

// Keyboard simulation: arrow up/down changes the target power.
UCLASS(ClassGroup = (Wattlands), meta = (BlueprintSpawnableComponent))
class UWLKeyboardPower : public UWLPowerSource
{
	GENERATED_BODY()

public:
	virtual float GetWatts(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Power")
	float WattsPerSecond = 150.f;

	UPROPERTY(EditAnywhere, Category = "Power")
	float MaxWatts = 1500.f;

private:
	float Watts = 0.f;
};

// Smart trainer via Scripts/trainer_bridge.py (UDP on localhost).
UCLASS(ClassGroup = (Wattlands), meta = (BlueprintSpawnableComponent))
class UWLTrainerPower : public UWLPowerSource
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual float GetWatts(float DeltaSeconds) override;
	virtual float GetCadence() const override { return Cadence; }
	virtual bool IsActive() const override;
	// Real grade in, scaled to the bridge with the trainer difficulty from the profile
	virtual void SetGrade(float GradePercent) override;

	// "<watt> <cadence> [heart rate]" -> values, heart rate 0 without a third field. false on a broken message.
	static bool ParseMessage(const FString& Message, float& OutWatts, float& OutCadence, float& OutHeartRate);
	// Heart rate the trainer passes through from a strap
	virtual float GetHeartRate() const override { return IsActive() ? HeartRate : 0.f; }

	// Grade on the trainer from the real grade and the trainer difficulty (0 to 100 %), see .cpp
	static float ScaleGrade(float GradePercent, float DifficultyPct);

	// Virtual shifting: the bridge scales the trainer's resistance with it.
	// The course physics still computes with the real grade.
	virtual void ShiftGear(int32 Delta) override { Gear = FMath::Clamp(Gear + Delta, 1, MaxGear); }
	virtual int32 GetGear() const override { return Gear; }
	static float GearFactor(int32 InGear);
	static constexpr int32 MaxGear = 12;

	// ERG (workout): the bridge sends FTMS "Set Target Power" instead of grade until the target becomes 0
	virtual void SetErgTarget(float TargetWatts) override;
	float GetErgTarget() const { return ErgWatts; }
	static constexpr float MaxErgWatts = 2000.f; // display and bridge limit the same way

	UPROPERTY(EditAnywhere, Category = "Trainer")
	int32 ListenPort = 47810;

	UPROPERTY(EditAnywhere, Category = "Trainer")
	int32 BridgePort = 47811;

	// Without data the trainer counts as gone for this long, then the keyboard takes over
	UPROPERTY(EditAnywhere, Category = "Trainer")
	float TimeoutSeconds = 3.f;

private:
	FSocket* Socket = nullptr;
	TSharedPtr<FInternetAddr> BridgeAddr;
	float Watts = 0.f;
	float Cadence = 0.f;
	float HeartRate = 0.f;
	double LastDataTime = -1000.0;
	float SentGrade = 1000.f;
	float SentFactor = 0.f;
	int32 Gear = 6; // middle gear
	double LastGradeTime = 0.0;
	float ErgWatts = 0.f;   // ERG target, 0 = simulation
	float SentErg = -1.f;
	double LastErgTime = 0.0;
};

// Smart trainer directly over Bluetooth LE (FTMS, PLAN 2.2): reads Indoor Bike Data or Cycling
// Power, controls simulation and ERG via the Control Point. Without -wlble and without a device selection,
// the UDP bridge stays in charge.
UCLASS(ClassGroup = (Wattlands), meta = (BlueprintSpawnableComponent))
class UWLBlePower : public UWLPowerSource
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual float GetWatts(float DeltaSeconds) override;
	virtual float GetCadence() const override;
	virtual float GetHeartRate() const override;
	virtual bool IsActive() const override;
	virtual void SetGrade(float GradePercent) override;
	virtual void ShiftGear(int32 Delta) override { Gear = FMath::Clamp(Gear + Delta, 1, MaxGear); }
	virtual int32 GetGear() const override { return Gear; }
	virtual void SetErgTarget(float TargetWatts) override;
	float GetErgTarget() const { return ErgWatts; }
	static constexpr int32 MaxGear = 12;
	static constexpr float MaxErgWatts = 2000.f;

	// Device selection (2.5): pass the selection from the profile to WLBle; without -wlble it starts Bluetooth
	void ApplyAssignments();
	// 83.5: the same keys for the ANT+ stick (only "ant:" ids open a channel there)
	void ApplyAntAssignments();
	// Pairing screen open: start Bluetooth (if needed) and search, even if both links are up
	void StartPairing();
	void StopPairing();
	bool IsStarted() const { return bStarted; }

private:
	int32 Gear = 6;
	float ErgWatts = 0.f;
	float SentGrade = 1000.f;
	float SentFactor = 0.f;
	float SentErg = -1.f;
	double LastGradeTime = 0.0;
	double LastErgTime = 0.0;
	bool bStarted = false;
};
