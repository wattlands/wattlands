#include "WLPowerSource.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTrainerMessageTest, "Wattlands.Trainer.ParseMessage",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTrainerMessageTest::RunTest(const FString& Parameters)
{
	float Watts = -1.f, Cadence = -1.f, HeartRate = -1.f;
	TestTrue(TEXT("valid message"), UWLTrainerPower::ParseMessage(TEXT("250 85"), Watts, Cadence, HeartRate));
	TestEqual(TEXT("Watts"), Watts, 250.f);
	TestEqual(TEXT("Cadence"), Cadence, 85.f);
	TestEqual(TEXT("without heart rate 0"), HeartRate, 0.f);
	TestTrue(TEXT("with heart rate"), UWLTrainerPower::ParseMessage(TEXT("250 85 142"), Watts, Cadence, HeartRate));
	TestEqual(TEXT("Heart rate"), HeartRate, 142.f);

	TestTrue(TEXT("negative watts become 0"), UWLTrainerPower::ParseMessage(TEXT("-10 0"), Watts, Cadence, HeartRate));
	TestEqual(TEXT("watts clamped"), Watts, 0.f);

	TestTrue(TEXT("huge number"), UWLTrainerPower::ParseMessage(TEXT("9999999999999999999999999999999999999999 99999"), Watts, Cadence, HeartRate));
	TestEqual(TEXT("watts clamped"), Watts, 3000.f);
	TestEqual(TEXT("cadence clamped"), Cadence, 250.f);

	TestFalse(TEXT("grade command is not power"), UWLTrainerPower::ParseMessage(TEXT("grade 5"), Watts, Cadence, HeartRate));
	TestFalse(TEXT("empty"), UWLTrainerPower::ParseMessage(TEXT(""), Watts, Cadence, HeartRate));
	TestFalse(TEXT("too many fields"), UWLTrainerPower::ParseMessage(TEXT("1 2 3 4"), Watts, Cadence, HeartRate));
	TestFalse(TEXT("heart rate not a number"), UWLTrainerPower::ParseMessage(TEXT("1 2 x"), Watts, Cadence, HeartRate));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTrainerDifficultyTest, "Wattlands.Trainer.Difficulty",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTrainerDifficultyTest::RunTest(const FString& Parameters)
{
	// Grade × difficulty, descents halved again (see WLPowerSource.cpp)
	TestEqual(TEXT("10 % at 50 %"), UWLTrainerPower::ScaleGrade(10.f, 50.f), 5.f);
	TestEqual(TEXT("10 % at 100 %"), UWLTrainerPower::ScaleGrade(10.f, 100.f), 10.f);
	TestEqual(TEXT("10 % at 25 %"), UWLTrainerPower::ScaleGrade(10.f, 25.f), 2.5f);
	TestEqual(TEXT("10 % at 0 %: flat"), UWLTrainerPower::ScaleGrade(10.f, 0.f), 0.f);
	TestEqual(TEXT("-10 % at 50 %: downhill halved again"), UWLTrainerPower::ScaleGrade(-10.f, 50.f), -2.5f);
	TestEqual(TEXT("-10 % at 100 %"), UWLTrainerPower::ScaleGrade(-10.f, 100.f), -5.f);
	TestEqual(TEXT("flat stays flat"), UWLTrainerPower::ScaleGrade(0.f, 50.f), 0.f);
	TestEqual(TEXT("clamped above 100 %"), UWLTrainerPower::ScaleGrade(10.f, 150.f), 10.f);
	TestEqual(TEXT("clamped below 0 %"), UWLTrainerPower::ScaleGrade(10.f, -20.f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTrainerGearTest, "Wattlands.Trainer.Gear",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTrainerGearTest::RunTest(const FString& Parameters)
{
	// 5 % resistance per gear, gear 1 = 0.70x, gear 12 = 1.25x
	TestEqual(TEXT("Gear 1"), UWLTrainerPower::GearFactor(1), 0.70f, 1e-4f);
	TestEqual(TEXT("Gear 6"), UWLTrainerPower::GearFactor(6), 0.95f, 1e-4f);
	TestEqual(TEXT("Gear 12"), UWLTrainerPower::GearFactor(12), 1.25f, 1e-4f);
	TestEqual(TEXT("clamped below 1"), UWLTrainerPower::GearFactor(0), 0.70f, 1e-4f);
	TestEqual(TEXT("clamped above 12"), UWLTrainerPower::GearFactor(99), 1.25f, 1e-4f);
	// Adjacent gears must exceed the 0.001 tolerance in SetGrade, otherwise nothing is sent again
	TestTrue(TEXT("gear change changes the factor"), UWLTrainerPower::GearFactor(6) - UWLTrainerPower::GearFactor(5) > 0.001f);

	UWLTrainerPower* Trainer = NewObject<UWLTrainerPower>();
	TestEqual(TEXT("start gear"), Trainer->GetGear(), 6);
	Trainer->ShiftGear(20);
	TestEqual(TEXT("clamped at the top"), Trainer->GetGear(), UWLTrainerPower::MaxGear);
	Trainer->ShiftGear(-20);
	TestEqual(TEXT("clamped at the bottom"), Trainer->GetGear(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLTrainerErgTest, "Wattlands.Trainer.Erg",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLTrainerErgTest::RunTest(const FString& Parameters)
{
	// ERG target goes to the bridge as FTMS 0x05; 0 switches back to grade
	UWLTrainerPower* Trainer = NewObject<UWLTrainerPower>();
	Trainer->SetErgTarget(250.f);
	TestEqual(TEXT("target power"), Trainer->GetErgTarget(), 250.f);
	Trainer->SetErgTarget(-5.f);
	TestEqual(TEXT("negative = simulation"), Trainer->GetErgTarget(), 0.f);
	Trainer->SetErgTarget(99999.f);
	TestEqual(TEXT("clamped at the top"), Trainer->GetErgTarget(), 2000.f);
	// Never round positive targets down to 0: "erg 0" means SIM at the bridge, not ERG
	Trainer->SetErgTarget(0.2f);
	TestEqual(TEXT("smallest target 1 W"), Trainer->GetErgTarget(), 1.f);
	return true;
}

#endif
