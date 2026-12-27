#include "WLProblem.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLProblemTest, "Wattlands.Problem.Report",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLProblemTest::RunTest(const FString& Parameters)
{
	// 106.5: the '#' report goes to disk as JSON and -wlproblem reads it back field for field
	FWLProblem In;
	In.Map = TEXT("Coast");
	In.Date = TEXT("2026-12-19T16:05:11Z");
	In.AppVersion = TEXT("1.2");
	In.EngineVersion = TEXT("5.8.0");
	In.Location = FVector(12345.f, -6789.f, 345.f);
	In.Rotation = FRotator(1.5f, 87.25f, -0.5f);
	In.Route = TEXT("Promenaden-Sprint");
	In.Km = 12.375f;
	In.Edge = 7;
	In.CameraLocation = FVector(100.f, 200.f, 300.f);
	In.CameraRotation = FRotator(-8.f, 150.f, 0.f);
	In.Fov = 50.f;
	In.CameraView = 3;
	In.Detail = 4;
	In.TimeOfDay = 2;
	In.Weather = 1;
	In.Season = 3;
	In.Liveliness = 2;
	In.Bike = TEXT("bike_aero");
	In.Kit = TEXT("kit_schwarz");
	In.ResolutionX = 1920;
	In.ResolutionY = 1080;
	In.RenderScale = 85;
	In.FpsLimit = 60;

	FString Json;
	WLProblem::Serialize(In, Json);
	TestTrue(TEXT("report is JSON"), Json.StartsWith(TEXT("{")) && Json.Contains(TEXT("Coast")) && Json.Contains(TEXT("bike_aero")));
	TestTrue(TEXT("sections are named"),
		Json.Contains(TEXT("\"camera\"")) && Json.Contains(TEXT("\"look\"")) && Json.Contains(TEXT("\"gear\"")) && Json.Contains(TEXT("\"window\"")));
	TestTrue(TEXT("look keys"), Json.Contains(TEXT("\"time_of_day\"")) && Json.Contains(TEXT("\"liveliness\"")) && Json.Contains(TEXT("\"render_scale\"")));
	TestFalse(TEXT("no byte-order mark"), Json.StartsWith(TEXT("\xFEFF")));

	FWLProblem Out;
	TestTrue(TEXT("report parses"), WLProblem::Parse(Json, Out));
	TestEqual(TEXT("map"), Out.Map, In.Map);
	TestEqual(TEXT("date"), Out.Date, In.Date);
	TestEqual(TEXT("app version"), Out.AppVersion, In.AppVersion);
	TestEqual(TEXT("engine version"), Out.EngineVersion, In.EngineVersion);
	TestTrue(TEXT("location"), Out.Location.Equals(In.Location, 0.01f));
	TestTrue(TEXT("rotation"), Out.Rotation.Equals(In.Rotation, 0.01f));
	TestEqual(TEXT("route"), Out.Route, In.Route);
	TestNearlyEqual(TEXT("km"), Out.Km, In.Km, 0.001f);
	TestEqual(TEXT("edge"), Out.Edge, In.Edge);
	TestTrue(TEXT("camera location"), Out.CameraLocation.Equals(In.CameraLocation, 0.01f));
	TestTrue(TEXT("camera rotation"), Out.CameraRotation.Equals(In.CameraRotation, 0.01f));
	TestNearlyEqual(TEXT("fov"), Out.Fov, In.Fov, 0.001f);
	TestEqual(TEXT("view"), Out.CameraView, In.CameraView);
	TestEqual(TEXT("detail"), Out.Detail, In.Detail);
	TestEqual(TEXT("time of day"), Out.TimeOfDay, In.TimeOfDay);
	TestEqual(TEXT("weather"), Out.Weather, In.Weather);
	TestEqual(TEXT("season"), Out.Season, In.Season);
	TestEqual(TEXT("liveliness"), Out.Liveliness, In.Liveliness);
	TestEqual(TEXT("bike"), Out.Bike, In.Bike);
	TestEqual(TEXT("kit"), Out.Kit, In.Kit);
	TestEqual(TEXT("resolution x"), Out.ResolutionX, In.ResolutionX);
	TestEqual(TEXT("resolution y"), Out.ResolutionY, In.ResolutionY);
	TestEqual(TEXT("render scale"), Out.RenderScale, In.RenderScale);
	TestEqual(TEXT("frame limit"), Out.FpsLimit, In.FpsLimit);

	// anything else is no report: the caller warns and ignores the file instead of loading a bogus world
	FWLProblem Bad;
	TestFalse(TEXT("garbage is rejected"), WLProblem::Parse(TEXT("not json"), Bad));
	TestFalse(TEXT("a report without a world is rejected"), WLProblem::Parse(TEXT("{\"location\":[1,2,3],\"rotation\":[0,0,0]}"), Bad));
	TestFalse(TEXT("a report without a place is rejected"), WLProblem::Parse(TEXT("{\"map\":\"Coast\"}"), Bad));

	// every section is required: a report missing one would freeze the camera at the origin or reset the look
	auto Without = [](const FWLProblem& P, const TCHAR* Section) -> FString
	{
		TSharedPtr<FJsonObject> Root = WLProblem::ToJson(P);
		Root->RemoveField(Section);
		FString Text;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
		return Text;
	};
	for (const TCHAR* Section : { TEXT("camera"), TEXT("look"), TEXT("gear"), TEXT("window") })
	{
		TestFalse(FString::Printf(TEXT("without %s is rejected"), Section), WLProblem::Parse(Without(In, Section), Bad));
	}
	FWLProblem Narrow = In;
	Narrow.Fov = 120.f;
	FString NarrowJson;
	WLProblem::Serialize(Narrow, NarrowJson);
	NarrowJson.ReplaceInline(TEXT("\"fov\": 120"), TEXT("\"fov\": 500"));
	NarrowJson.ReplaceInline(TEXT("\"fov\":120"), TEXT("\"fov\":500"));
	TestFalse(TEXT("a field of view that makes no lens is rejected"), WLProblem::Parse(NarrowJson, Bad));
	return true;
}

#endif
