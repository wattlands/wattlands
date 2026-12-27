#include "WLFields.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	using WLFields::EKind;
	struct FFieldPoint { float X, Y; EKind Kind; float EdgeM; };
	// In metres. Scripts/ground_fields.py --selftest reads this table and checks its Python port against it, so C++ and
	// the shader stay in step (made with the script itself, without an argument)
	const FFieldPoint FieldPoints[] = {
		{ -1862.7f, -1908.3f, EKind::Ploughed, 0.21f },
		{ -1725.4f, -1616.6f, EKind::Meadow, 6.48f },
		{ -1588.1f, -1324.9f, EKind::Harvested, 1.77f },
		{ -1450.8f, -1033.2f, EKind::Meadow, 1.23f },
		{ -1313.5f, -741.5f, EKind::Meadow, 6.50f },
		{ -764.2f, 425.3f, EKind::Young, 14.70f },
		{ -626.9f, 717.0f, EKind::Ploughed, 3.68f },
		{ -489.6f, 1008.7f, EKind::Young, 4.03f },
		{ -352.3f, 1300.4f, EKind::Maize, 3.51f },
		{ -215.0f, 1592.1f, EKind::Ploughed, 5.00f },
		{ 59.7f, 2175.5f, EKind::Young, 19.95f },
		{ 471.6f, -1349.4f, EKind::Harvested, 3.12f },
		{ 608.9f, -1057.7f, EKind::Harvested, 2.89f },
		{ 883.5f, -474.3f, EKind::Ploughed, 2.63f },
		{ 1432.8f, 692.5f, EKind::Maize, 14.92f },
		{ -1880.7f, 2151.0f, EKind::Young, 15.28f },
		{ -1056.8f, -498.8f, EKind::Harvested, 21.71f },
		{ -800.2f, -256.1f, EKind::Maize, 18.98f },
		{ -269.0f, 570.0f, EKind::Maize, 4.06f },
		{ -901.5f, 133.6f, EKind::Meadow, 1.70f },
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLFieldsPlotsTest, "Wattlands.Fields.Plots",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLFieldsPlotsTest::RunTest(const FString& Parameters)
{
	// Shares over 10 km2
	int32 Count[5] = {}, All = 0;
	for (int32 X = -1600; X < 1600; X += 5)
	{
		for (int32 Y = -1600; Y < 1600; Y += 5)
		{
			++Count[static_cast<int32>(WLFields::At(FVector2D(X, Y) * 100.0).Kind)];
			++All;
		}
	}
	const float Want[5] = { 46.f, 18.f, 18.f, 10.f, 8.f };
	for (int32 Kind = 0; Kind < 5; ++Kind)
	{
		TestTrue(FString::Printf(TEXT("share of kind %d is %.1f %%"), Kind, 100.f * Count[Kind] / All),
			FMath::Abs(100.f * Count[Kind] / All - Want[Kind]) < 3.f);
	}
	// Going 20 cm changes the kind only across a border, and there grass grows on both sides
	int32 Borders = 0;
	WLFields::FPlot Last = WLFields::At(FVector2D(-100000.0, 3300.0));
	for (int32 i = 1; i < 10000; ++i)
	{
		const WLFields::FPlot Next = WLFields::At(FVector2D(-100000.0 + i * 20.0, 3300.0 + i * 7.0));
		if (Next.Kind != Last.Kind)
		{
			++Borders;
			TestTrue(TEXT("grass on both sides of a border"), !Next.Bare(true) && !Last.Bare(true));
		}
		Last = Next;
	}
	TestTrue(TEXT("borders were crossed"), Borders > 10);
	// The rows: at most a quarter of a metre away, and on the row it stays
	const WLFields::FPlot Plot = WLFields::At(FVector2D(12345.0, 6789.0));
	const FVector2D Row = WLFields::OnRow(Plot, FVector2D(12345.0, 6789.0));
	TestTrue(TEXT("a row is near"), FVector2D::Distance(Row, FVector2D(12345.0, 6789.0)) <= 25.1);
	TestTrue(TEXT("and stays"), FVector2D::Distance(Row, WLFields::OnRow(WLFields::At(Row), Row)) < 0.5);
	// The middle of a plot lies in the plot
	TestTrue(TEXT("middle"), FVector2D::Distance(FVector2D(12345.0, 6789.0), Plot.Middle) * 0.01 < FVector2D(Plot.WidthM, Plot.LengthM).Size() * 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLFieldsTwinTest, "Wattlands.Fields.HlslTwin",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLFieldsTwinTest::RunTest(const FString& Parameters)
{
	for (const FFieldPoint& Point : FieldPoints)
	{
		const WLFields::FPlot Plot = WLFields::At(FVector2D(Point.X, Point.Y) * 100.0);
		TestEqual(FString::Printf(TEXT("kind at %.1f, %.1f"), Point.X, Point.Y), static_cast<int32>(Plot.Kind), static_cast<int32>(Point.Kind));
		TestTrue(FString::Printf(TEXT("edge at %.1f, %.1f"), Point.X, Point.Y), FMath::Abs(Plot.EdgeM - Point.EdgeM) < 0.05f);
	}
	return true;
}

#endif
