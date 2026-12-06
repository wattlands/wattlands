#include "WLStrava.h"
#include "Mac/WLKeychain.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"

// Strava upload: forms, keychain, status answers, login (58.x). Pure functions, no network.
// Moved out of WLPhysicsTest.cpp so a Strava change does not rebuild the physics tests.
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStravaTest, "Wattlands.Strava.Body",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStravaTest::RunTest(const FString& Parameters)
{
	WLStrava::FCredentials Credentials;
	Credentials.ClientId = TEXT("12345");
	Credentials.ClientSecret = TEXT("geheim mit leer");
	Credentials.RefreshToken = TEXT("tok+en");
	const FString Refresh = WLStrava::RefreshBody(Credentials);
	TestTrue(TEXT("grant type"), Refresh.Contains(TEXT("grant_type=refresh_token")));
	TestTrue(TEXT("client ID"), Refresh.Contains(TEXT("client_id=12345")));
	TestTrue(TEXT("space in the secret encoded"), Refresh.Contains(TEXT("geheim%20mit%20leer")));
	TestTrue(TEXT("plus in the token encoded"), Refresh.Contains(TEXT("tok%2Ben")));

	// multipart: fields before the file, file unchanged, terminated with the boundary
	const TArray<uint8> Fit = { 0x0E, 0x10, 0x41, 0xFF }; // no 0x00: the test reads the body as a string
	const TArray<uint8> Multi = WLStrava::UploadBody(TEXT("Grenze"), TEXT("Jungle 20251008-173000"), Fit);
	TArray<uint8> Terminated = Multi;
	Terminated.Add(0);
	const FString Text = UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Terminated.GetData()));
	TestTrue(TEXT("data type fit"), Text.Contains(TEXT("name=\"data_type\"\r\n\r\nfit\r\n")));
	TestTrue(TEXT("name"), Text.Contains(TEXT("name=\"name\"\r\n\r\nJungle 20251008-173000\r\n")));
	TestTrue(TEXT("file field"), Text.Contains(TEXT("filename=\"ride.fit\"")));
	TestTrue(TEXT("termination"), Text.EndsWith(TEXT("\r\n--Grenze--\r\n")));
	// the FIT bytes are in the body unchanged
	int32 At = INDEX_NONE;
	for (int32 i = 0; i + Fit.Num() <= Multi.Num(); ++i)
	{
		if (FMemory::Memcmp(Multi.GetData() + i, Fit.GetData(), Fit.Num()) == 0)
		{
			At = i;
			break;
		}
	}
	TestTrue(TEXT("FIT bytes in the body"), At != INDEX_NONE);

#if PLATFORM_MAC
	// keychain: the same store that Strava uses (own service so nothing real is touched). One service per
	// process: parallel check runs (worktrees, a second session) otherwise delete each other's entry between
	// Save and Load, and an entry left by an older, differently signed build may not be deletable
	const FString TestServiceName = FString::Printf(TEXT("Wattlands-Test-%u"), FPlatformProcess::GetCurrentProcessId());
	const TCHAR* TestService = *TestServiceName;
	TestTrue(TEXT("keychain stores"), WLKeychain::Save(TestService, TEXT("account"), TEXT("wert-123")));
	FString Value;
	TestTrue(TEXT("keychain reads"), WLKeychain::Load(TestService, TEXT("account"), Value));
	TestEqual(TEXT("value comes back"), Value, FString(TEXT("wert-123")));
	WLKeychain::Delete(TestService, TEXT("account"));
	TestFalse(TEXT("empty after deletion"), WLKeychain::Load(TestService, TEXT("account"), Value));
#endif
	return true;
}

// 58.1: Strava's upload status as text samples: processing, ready, duplicate (with and without link), rejected
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStravaStatusTest, "Wattlands.Strava.Status",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStravaStatusTest::RunTest(const FString& Parameters)
{
	using WLStrava::EStatus;
	// 58.4: error texts; the inactive app (no subscription of its owner) is named instead of "Forbidden"
	TestTrue(TEXT("inactive app is named"), WLStrava::ErrorTextFrom(
		TEXT("{\"message\":\"Forbidden\",\"errors\":[{\"resource\":\"Application\",\"field\":\"Status\",\"code\":\"Inactive\"}]}"),
		403, TEXT("Upload")).Contains(TEXT("inaktiv")));
	TestEqual(TEXT("message wins"), WLStrava::ErrorTextFrom(TEXT("{\"message\":\"Bad\"}"), 400, TEXT("Upload")), FString(TEXT("Upload: Bad")));
	TestEqual(TEXT("field and resource"), WLStrava::ErrorTextFrom(
		TEXT("{\"errors\":[{\"resource\":\"Athlete\",\"field\":\"access_token\",\"code\":\"invalid\"}]}"), 401, TEXT("Upload")),
		FString(TEXT("Upload: access_token Athlete")));
	TestEqual(TEXT("no body"), WLStrava::ErrorTextFrom(TEXT(""), 502, TEXT("Upload")), FString(TEXT("Upload (HTTP 502)")));
	TestTrue(TEXT("inactive app detected"), WLStrava::IsInactiveApp(TEXT("{\"errors\":[{\"resource\":\"Application\",\"code\":\"Inactive\"}]}")));
	TestFalse(TEXT("other 403 is no inactive app"), WLStrava::IsInactiveApp(TEXT("{\"message\":\"Forbidden\"}")));

	// 58.4: upload through the page. Only Strava's login cookies of a pasted line are kept
	TestEqual(TEXT("cookie line cleaned"), WLStrava::CleanWebCookie(TEXT("cookie: _ga=1; strava_remember_id=7; sp=x; strava_remember_token=abc.def; _strava4_session=s1\n")),
		FString(TEXT("strava_remember_id=7; strava_remember_token=abc.def; _strava4_session=s1")));
	TestEqual(TEXT("only analytics"), WLStrava::CleanWebCookie(TEXT("_ga=1; sp=x")), FString());
	// The session the page hands out replaces the old one, other cookies stay
	TestEqual(TEXT("fresh session"), WLStrava::MergeSetCookies(TEXT("strava_remember_id=7; _strava4_session=old"),
		{ TEXT("Content-Type: text/html"), TEXT("Set-Cookie: _strava4_session=new; path=/; HttpOnly") }),
		FString(TEXT("strava_remember_id=7; _strava4_session=new")));
	TestEqual(TEXT("several cookies in one header, any case"), WLStrava::MergeSetCookies(TEXT("_strava4_session=old"),
		{ TEXT("set-cookie: a=1; path=/, _strava4_session=x; path=/; secure") }), FString(TEXT("_strava4_session=x")));
	TestEqual(TEXT("csrf of the upload page"), WLStrava::ParseCsrf(TEXT("<meta name=\"csrf-token\" content=\"tok123\"><form action='/upload/files'>")),
		FString(TEXT("tok123")));
	TestEqual(TEXT("login page has no upload form"), WLStrava::ParseCsrf(TEXT("<meta name=\"csrf-token\" content=\"tok123\"><form action='/session'>")), FString());
	{
		int64 Upload = 0, Done = 0;
		FString Error;
		TestTrue(TEXT("web: processing"), WLStrava::ParseWebStatus(TEXT("[{\"id\":42,\"workflow\":\"uploaded\",\"error\":null}]"), Upload, Done, Error) == EStatus::Processing);
		TestEqual(TEXT("web: upload id"), Upload, int64(42));
		TestTrue(TEXT("web: ready"), WLStrava::ParseWebStatus(TEXT("[{\"id\":42,\"workflow\":\"success\",\"activity\":{\"id\":900}}]"), Upload, Done, Error) == EStatus::Ready);
		TestEqual(TEXT("web: activity"), Done, int64(900));
		TestTrue(TEXT("web: duplicate"), WLStrava::ParseWebStatus(TEXT("[{\"id\":42,\"workflow\":\"error\",\"error\":\"x.fit duplicate of <a href='/activities/77'>Ride</a>\"}]"), Upload, Done, Error) == EStatus::Duplicate);
		TestEqual(TEXT("web: duplicate names the activity"), Done, int64(77));
		TestTrue(TEXT("web: empty file"), WLStrava::ParseWebStatus(TEXT("[{\"id\":42,\"workflow\":\"empty\"}]"), Upload, Done, Error) == EStatus::Failed);
		TestTrue(TEXT("web: no JSON"), WLStrava::ParseWebStatus(TEXT("<html>"), Upload, Done, Error) == EStatus::Failed);
		TestTrue(TEXT("web: success before the activity exists"), WLStrava::ParseWebStatus(TEXT("[{\"id\":42,\"workflow\":\"success\",\"error\":null}]"), Upload, Done, Error) == EStatus::Processing);
	}
	int64 Activity = -1;
	FString Error;
	TestTrue(TEXT("still processing"), WLStrava::ParseStatus(TEXT(R"({"id":11,"error":null,"status":"Your activity is still being processed.","activity_id":null})"), Activity, Error) == EStatus::Processing);
	TestEqual(TEXT("processing has no activity"), Activity, int64(0));
	TestTrue(TEXT("deleted activity is final"), WLStrava::ParseStatus(TEXT(R"({"id":11,"error":null,"status":"The created activity has been deleted.","activity_id":null})"), Activity, Error) == EStatus::Failed);
	TestTrue(TEXT("ready"), WLStrava::ParseStatus(TEXT(R"({"id":11,"error":null,"status":"Your activity is ready.","activity_id":9876543210})"), Activity, Error) == EStatus::Ready);
	TestEqual(TEXT("ready names the activity (beyond 32 bit)"), Activity, int64(9876543210));
	TestTrue(TEXT("duplicate with a link"), WLStrava::ParseStatus(
		TEXT(R"({"id":11,"error":"ride.fit duplicate of <a href='/activities/123456' target='_blank'>Jungle</a>","activity_id":null})"), Activity, Error) == EStatus::Duplicate);
	TestEqual(TEXT("duplicate names the existing activity"), Activity, int64(123456));
	TestFalse(TEXT("the HUD text has no markup"), Error.Contains(TEXT("<")));
	TestTrue(TEXT("duplicate as plain text"), WLStrava::ParseStatus(
		TEXT(R"({"error":"ride.fit duplicate of activity 777","activity_id":null})"), Activity, Error) == EStatus::Duplicate);
	TestEqual(TEXT("plain duplicate names the activity"), Activity, int64(777));
	TestTrue(TEXT("broken file"), WLStrava::ParseStatus(TEXT(R"({"error":"Improperly formatted data.","activity_id":null})"), Activity, Error) == EStatus::Failed);
	TestEqual(TEXT("Strava's own words"), Error, FString(TEXT("Improperly formatted data.")));
	TestTrue(TEXT("no JSON is a failure"), WLStrava::ParseStatus(TEXT("<html>"), Activity, Error) == EStatus::Failed);

	// The checks wait longer and longer and stop after about a minute
	TestEqual(TEXT("first check after 1 s"), WLStrava::PollDelay(0), 1.f);
	TestEqual(TEXT("then 2 s"), WLStrava::PollDelay(1), 2.f);
	TestEqual(TEXT("then every 8 s"), WLStrava::PollDelay(5), 8.f);
	float Total = 0.f;
	for (int32 i = 0; i < WLStrava::MaxPolls; ++i)
	{
		Total += WLStrava::PollDelay(i);
	}
	TestTrue(FString::Printf(TEXT("about a minute in all (%.0f s)"), Total), Total > 45.f && Total < 90.f);

	// One upload per ride: the state file next to the FIT survives a restart and goes away when cleared
	const FString Fit = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"),
		FString::Printf(TEXT("strava-state-%u.fit"), FPlatformProcess::GetCurrentProcessId()));
	TestTrue(TEXT("state saved"), WLStrava::SaveState(Fit, { 42, 9876543210 }));
	const WLStrava::FState Back = WLStrava::LoadState(Fit);
	TestEqual(TEXT("upload id back"), Back.UploadId, int64(42));
	TestEqual(TEXT("activity id back"), Back.ActivityId, int64(9876543210));
	TestTrue(TEXT("cleared"), WLStrava::SaveState(Fit, {}));
	TestFalse(TEXT("no file after clearing"), FPaths::FileExists(WLStrava::StatePath(Fit)));
	TestEqual(TEXT("a ride without a file was never sent"), WLStrava::LoadState(Fit).UploadId, int64(0));
	return true;
}


// 58.3: the login in the game - the approval URL, the browser's way back and the token answer, without network
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLStravaLoginTest, "Wattlands.Strava.Login",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLStravaLoginTest::RunTest(const FString& Parameters)
{
	const FString Url = WLStrava::AuthorizeUrl(TEXT("12345"), TEXT("abc"));
	TestTrue(TEXT("approval page"), Url.StartsWith(TEXT("https://www.strava.com/oauth/authorize?")));
	TestTrue(TEXT("client id"), Url.Contains(TEXT("client_id=12345")));
	TestTrue(TEXT("same callback as strava_auth.py"), Url.Contains(TEXT("redirect_uri=http%3A%2F%2Flocalhost%3A8721%2Fexchange")));
	TestTrue(TEXT("upload scope only"), Url.Contains(TEXT("scope=activity%3Awrite")));
	TestTrue(TEXT("state"), Url.Contains(TEXT("state=abc")));

	FString Code, Error;
	TestTrue(TEXT("code accepted"), WLStrava::ParseCallback({ { TEXT("state"), TEXT("abc") }, { TEXT("code"), TEXT("c0de") } }, TEXT("abc"), Code, Error));
	TestEqual(TEXT("code"), Code, FString(TEXT("c0de")));
	TestFalse(TEXT("foreign state refused"), WLStrava::ParseCallback({ { TEXT("state"), TEXT("xyz") }, { TEXT("code"), TEXT("c0de") } }, TEXT("abc"), Code, Error));
	TestTrue(TEXT("no code taken from a foreign request"), Code.IsEmpty());
	// A foreign request must not end the login: no error, so the login keeps waiting
	TestFalse(TEXT("foreign error ignored"), WLStrava::ParseCallback({ { TEXT("error"), TEXT("x") } }, TEXT("abc"), Code, Error));
	TestTrue(TEXT("a foreign error is no answer"), Error.IsEmpty());
	TestFalse(TEXT("denied"), WLStrava::ParseCallback({ { TEXT("state"), TEXT("abc") }, { TEXT("error"), TEXT("access_denied") } }, TEXT("abc"), Code, Error));
	TestEqual(TEXT("Strava's error"), Error, FString(TEXT("access_denied")));
	TestFalse(TEXT("without code"), WLStrava::ParseCallback({ { TEXT("state"), TEXT("abc") } }, TEXT("abc"), Code, Error));
	// 58.4: the scopes the athlete granted; without the upload the login fails with a hint
	TestTrue(TEXT("upload granted"), WLStrava::ParseCallback({ { TEXT("state"), TEXT("abc") }, { TEXT("code"), TEXT("c0de") },
		{ TEXT("scope"), TEXT("read,activity:write") } }, TEXT("abc"), Code, Error));
	TestFalse(TEXT("upload unticked"), WLStrava::ParseCallback({ { TEXT("state"), TEXT("abc") }, { TEXT("code"), TEXT("c0de") },
		{ TEXT("scope"), TEXT("read") } }, TEXT("abc"), Code, Error));
	TestTrue(TEXT("unticked upload is named"), Error.Contains(TEXT("Upload")));

	FString Refresh, Athlete;
	TestTrue(TEXT("token answer"), WLStrava::ParseToken(TEXT(R"({"token_type":"Bearer","refresh_token":"r123","access_token":"a1","athlete":{"id":1,"firstname":"Anna","lastname":"B."}})"), Refresh, Athlete));
	TestEqual(TEXT("refresh token"), Refresh, FString(TEXT("r123")));
	TestEqual(TEXT("athlete"), Athlete, FString(TEXT("Anna B.")));
	TestTrue(TEXT("athlete is optional"), WLStrava::ParseToken(TEXT(R"({"refresh_token":"r123"})"), Refresh, Athlete) && Athlete.IsEmpty());
	TestFalse(TEXT("an error answer has no token"), WLStrava::ParseToken(TEXT(R"({"message":"Bad Request","errors":[]})"), Refresh, Athlete));
	TestFalse(TEXT("no JSON"), WLStrava::ParseToken(TEXT("<html>"), Refresh, Athlete));
	return true;
}

#endif
