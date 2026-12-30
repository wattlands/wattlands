#include "WLUpdate.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* InfoJson = TEXT("{\"version\": \"1.4\", \"mac\": \"https://wattlands.fun/downloads/wattlands-1.4-mac.dmg\", ")
		TEXT("\"notes_de\": \"Neu: Galerie\", \"notes_en\": \"New: gallery\"}");
	const TCHAR* Uuid = TEXT("3f2a9c1e-4b5d-4e6f-8a7b-9c0d1e2f3a4b");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLUpdateNewerTest, "Wattlands.Update.Newer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLUpdateNewerTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("1.4 over 1.3"), WLUpdate::IsNewer(TEXT("1.4"), TEXT("1.3")));
	TestTrue(TEXT("1.10 over 1.9 (numbers, not text)"), WLUpdate::IsNewer(TEXT("1.10"), TEXT("1.9")));
	TestTrue(TEXT("2 over 1.3.9"), WLUpdate::IsNewer(TEXT("2"), TEXT("1.3.9")));
	TestTrue(TEXT("1.3.1 over 1.3"), WLUpdate::IsNewer(TEXT("1.3.1"), TEXT("1.3")));
	TestTrue(TEXT("1.4 over 1.3.0"), WLUpdate::IsNewer(TEXT("1.4"), TEXT("1.3.0")));
	TestFalse(TEXT("same version"), WLUpdate::IsNewer(TEXT("1.3"), TEXT("1.3")));
	TestFalse(TEXT("1.3 and 1.3.0 are the same"), WLUpdate::IsNewer(TEXT("1.3"), TEXT("1.3.0")));
	TestFalse(TEXT("older"), WLUpdate::IsNewer(TEXT("1.3"), TEXT("1.4")));
	TestFalse(TEXT("empty latest"), WLUpdate::IsNewer(TEXT(""), TEXT("1.3")));
	TestFalse(TEXT("letters"), WLUpdate::IsNewer(TEXT("1.x"), TEXT("1.3")));
	TestFalse(TEXT("too many parts"), WLUpdate::IsNewer(TEXT("1.3.4.5.6"), TEXT("1.3")));
	TestFalse(TEXT("trailing dot"), WLUpdate::IsNewer(TEXT("1.4."), TEXT("1.3")));
	TestFalse(TEXT("double dot"), WLUpdate::IsNewer(TEXT("1..4"), TEXT("1.3")));
	TestFalse(TEXT("negative"), WLUpdate::IsNewer(TEXT("-1"), TEXT("1.3")));
	TestTrue(TEXT("IsVersion 1.3"), WLUpdate::IsVersion(TEXT("1.3")));
	TestTrue(TEXT("IsVersion 1.3.12.4"), WLUpdate::IsVersion(TEXT("1.3.12.4")));
	TestFalse(TEXT("IsVersion 12345 too long"), WLUpdate::IsVersion(TEXT("12345")));
	TestFalse(TEXT("IsVersion v1.3"), WLUpdate::IsVersion(TEXT("v1.3")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLUpdateParseTest, "Wattlands.Update.Parse",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLUpdateParseTest::RunTest(const FString& Parameters)
{
	const FString Mac = TEXT("mac");
	WLUpdate::FInfo Info;
	TestTrue(TEXT("the answer of start.php"), WLUpdate::Parse(InfoJson, Info, Mac));
	TestEqual(TEXT("version"), Info.Version, FString(TEXT("1.4")));
	TestEqual(TEXT("url"), Info.Url, FString(TEXT("https://wattlands.fun/downloads/wattlands-1.4-mac.dmg")));

	// The extra fields of start.php (ok, notes, error) do not disturb
	TestTrue(TEXT("with ok and without notes"), WLUpdate::Parse(
		TEXT("{\"ok\": true, \"version\": \"1.3\", \"mac\": \"https://wattlands.fun/downloads/wattlands-1.3-mac.dmg\"}"), Info, Mac));
	TestFalse(TEXT("plain http is refused"), WLUpdate::Parse(
		TEXT("{\"version\": \"1.4\", \"mac\": \"http://wattlands.fun/downloads/wattlands-1.4-mac.dmg\"}"), Info, Mac));
	TestFalse(TEXT("other scheme is refused"), WLUpdate::Parse(
		TEXT("{\"version\": \"1.4\", \"mac\": \"javascript:alert(1)\"}"), Info, Mac));
	TestFalse(TEXT("no url"), WLUpdate::Parse(TEXT("{\"version\": \"1.4\"}"), Info, Mac));
	TestFalse(TEXT("no version"), WLUpdate::Parse(TEXT("{\"mac\": \"https://wattlands.fun/x.dmg\"}"), Info, Mac));
	TestFalse(TEXT("version is no number"), WLUpdate::Parse(
		TEXT("{\"version\": \"soon\", \"mac\": \"https://wattlands.fun/x.dmg\"}"), Info, Mac));
	TestFalse(TEXT("number instead of text"), WLUpdate::Parse(TEXT("{\"version\": 1.4, \"mac\": \"https://wattlands.fun/x.dmg\"}"), Info, Mac));
	TestFalse(TEXT("not json"), WLUpdate::Parse(TEXT("<html>not found</html>"), Info, Mac));
	TestFalse(TEXT("empty"), WLUpdate::Parse(FString(), Info, Mac));
	TestTrue(TEXT("failed parse clears the answer"), Info.Version.IsEmpty() && Info.Url.IsEmpty());

	// Windows takes its own field and never the DMG
	TestFalse(TEXT("no Windows package yet"), WLUpdate::Parse(InfoJson, Info, TEXT("win")));
	TestTrue(TEXT("Windows package"), WLUpdate::Parse(TEXT("{\"version\": \"1.5\", \"mac\": \"https://wattlands.fun/x.dmg\", ")
		TEXT("\"win\": \"https://wattlands.fun/downloads/wattlands-1.5-win64-setup.exe\"}"), Info, TEXT("win")));
	TestEqual(TEXT("Windows url"), Info.Url, FString(TEXT("https://wattlands.fun/downloads/wattlands-1.5-win64-setup.exe")));

	// The result of the check is process-wide and starts out without an update
	TestFalse(TEXT("no update remembered yet"), WLUpdate::Result().bNewer);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLUpdateUrlTest, "Wattlands.Update.Url",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLUpdateUrlTest::RunTest(const FString& Parameters)
{
	const FString Base = TEXT("https://wattlands.fun");
	TestEqual(TEXT("start url"), WLUpdate::StartUrl(Base, Uuid, TEXT("1.3"), TEXT("mac")),
		FString::Printf(TEXT("https://wattlands.fun/api/start.php?id=%s&ver=1.3&os=mac"), Uuid));
	TestEqual(TEXT("no id: plain version.json"), WLUpdate::StartUrl(Base, FString(), TEXT("1.3"), TEXT("mac")),
		FString(TEXT("https://wattlands.fun/api/version.json")));
	TestEqual(TEXT("broken id: plain version.json"), WLUpdate::StartUrl(Base, TEXT("not-a-uuid"), TEXT("1.3"), TEXT("mac")),
		FString(TEXT("https://wattlands.fun/api/version.json")));
	TestEqual(TEXT("version is encoded"), WLUpdate::StartUrl(Base, Uuid, TEXT("1.3 beta"), TEXT("mac")),
		FString::Printf(TEXT("https://wattlands.fun/api/start.php?id=%s&ver=1.3%%20beta&os=mac"), Uuid));
	TestEqual(TEXT("version url"), WLUpdate::VersionUrl(Base), FString(TEXT("https://wattlands.fun/api/version.json")));
	TestEqual(TEXT("default base"), WLUpdate::DefaultBase(), Base);

	TestTrue(TEXT("lower-case uuid"), WLUpdate::IsInstallId(Uuid));
	TestFalse(TEXT("upper-case is not sent"), WLUpdate::IsInstallId(TEXT("3F2A9C1E-4B5D-4E6F-8A7B-9C0D1E2F3A4B")));
	TestFalse(TEXT("empty"), WLUpdate::IsInstallId(FString()));
	TestFalse(TEXT("too short"), WLUpdate::IsInstallId(TEXT("3f2a9c1e-4b5d-4e6f-8a7b-9c0d1e2f3a4")));
	TestFalse(TEXT("dash in the wrong place"), WLUpdate::IsInstallId(TEXT("3f2a9c1e4-b5d-4e6f-8a7b-9c0d1e2f3a4b")));
	TestFalse(TEXT("not hex"), WLUpdate::IsInstallId(TEXT("3f2a9c1e-4b5d-4e6f-8a7b-9c0d1e2f3a4z")));

	const FString Os = WLUpdate::PlatformName();
	TestTrue(TEXT("platform name"), Os == TEXT("mac") || Os == TEXT("win") || Os == TEXT("linux") || Os == TEXT("other"));
#if PLATFORM_MAC
	TestEqual(TEXT("mac platform"), Os, FString(TEXT("mac")));
#endif
	return true;
}

#endif
