#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "HttpPath.h"
#include "HttpServerModule.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "Mac/WLKeychain.h"
#include "Misc/Guid.h"
#include "WLSettings.h"

// Strava upload (9.4). The FIT export (9.2) goes to upload API v3:
// first exchange the refresh token for an access token, then send the file as multipart.
// Client ID/secret and refresh token live in the keychain.
// 58.1: Strava processes an upload in the background, so the game asks /uploads/{id} until the activity
// is there or Strava names the error (duplicate, broken file). Upload and activity id are kept next to the
// FIT file (<ride>.strava), so a second Enter reports the existing upload instead of sending it again.
// 58.3: the login runs in the game (Einstellungen → Profil → Strava): the
// browser approves, Strava sends the code back to localhost:8721, the game swaps it for the refresh token.
namespace WLStrava
{
	// ---------------------------------------------------------------- one upload per ride (58.1)

	struct FState
	{
		int64 UploadId = 0;   // > 0: sent, the status may still be pending
		int64 ActivityId = 0; // > 0: the ride is on Strava
		bool bWeb = false;    // 58.4: not sent through the API
	};

	inline FString StatePath(const FString& FitPath)
	{
		return FPaths::ChangeExtension(FitPath, TEXT("strava"));
	}

	inline FState LoadState(const FString& FitPath)
	{
		FState State;
		TArray<FString> Lines;
		if (FFileHelper::LoadFileToStringArray(Lines, *StatePath(FitPath)))
		{
			for (const FString& Line : Lines)
			{
				FString Key, Value;
				if (Line.Split(TEXT("="), &Key, &Value))
				{
					if (Key == TEXT("upload"))
					{
						State.UploadId = FCString::Atoi64(*Value);
					}
					else if (Key == TEXT("activity"))
					{
						State.ActivityId = FCString::Atoi64(*Value);
					}
					else if (Key == TEXT("web"))
					{
						State.bWeb = Value == TEXT("1");
					}
				}
			}
		}
		return State;
	}

	inline bool SaveState(const FString& FitPath, const FState& State)
	{
		if (State.UploadId <= 0 && State.ActivityId <= 0)
		{
			return IFileManager::Get().Delete(*StatePath(FitPath), false, false, true) || !FPaths::FileExists(StatePath(FitPath));
		}
		return FFileHelper::SaveStringToFile(FString::Printf(TEXT("upload=%lld\nactivity=%lld\n%s"), State.UploadId, State.ActivityId,
			State.bWeb ? TEXT("web=1\n") : TEXT("")), *StatePath(FitPath));
	}

	enum class EStatus : uint8 { Processing, Ready, Duplicate, Failed };

	// Strava's error texts may carry a link (<a href='/activities/123'>); the HUD shows plain text
	inline FString StripTags(const FString& Text)
	{
		FString Out;
		bool bTag = false;
		for (const TCHAR C : Text)
		{
			bTag = C == TEXT('<') ? true : bTag;
			if (!bTag)
			{
				Out.AppendChar(C);
			}
			bTag = C == TEXT('>') ? false : bTag;
		}
		return Out.TrimStartAndEnd();
	}

	// Answer of GET /uploads/{id}: the activity id once ready; a duplicate names the activity it duplicates
	inline EStatus ParseStatus(const FString& Body, int64& OutActivityId, FString& OutError)
	{
		OutActivityId = 0;
		OutError.Reset();
		TSharedPtr<FJsonObject> Json;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Json) || !Json.IsValid())
		{
			OutError = TEXT("no JSON");
			return EStatus::Failed;
		}
		double Activity = 0.0;
		if (Json->TryGetNumberField(TEXT("activity_id"), Activity) && Activity > 0.0)
		{
			OutActivityId = int64(Activity);
			return EStatus::Ready;
		}
		FString Error;
		if (!Json->TryGetStringField(TEXT("error"), Error) || Error.IsEmpty())
		{
			// "The created activity has been deleted." comes without an error: final, not processing
			FString Status;
			if (Json->TryGetStringField(TEXT("status"), Status) && Status.Contains(TEXT("deleted"), ESearchCase::IgnoreCase))
			{
				OutError = Status;
				return EStatus::Failed;
			}
			return EStatus::Processing;
		}
		OutError = StripTags(Error);
		if (Error.Contains(TEXT("duplicate of"), ESearchCase::IgnoreCase))
		{
			// "... duplicate of activity 123" or "... duplicate of <a href='/activities/123'>"
			for (const TCHAR* Marker : { TEXT("activities/"), TEXT("activity ") })
			{
				const int32 At = Error.Find(Marker, ESearchCase::IgnoreCase);
				if (At != INDEX_NONE)
				{
					FString Digits;
					for (int32 i = At + FCString::Strlen(Marker); i < Error.Len() && FChar::IsDigit(Error[i]); ++i)
					{
						Digits.AppendChar(Error[i]);
					}
					if (!Digits.IsEmpty())
					{
						OutActivityId = FCString::Atoi64(*Digits);
						break;
					}
				}
			}
			return EStatus::Duplicate;
		}
		return EStatus::Failed;
	}

	// Seconds before status check Attempt (0-based): 1, 2, 4, then every 8 s; MaxPolls checks cover about a minute
	constexpr int32 MaxPolls = 10;
	inline float PollDelay(int32 Attempt)
	{
		return Attempt <= 0 ? 1.f : Attempt == 1 ? 2.f : Attempt == 2 ? 4.f : 8.f;
	}

	// Keychain accounts
	inline const TCHAR* ClientIdAccount = TEXT("client-id");
	inline const TCHAR* ClientSecretAccount = TEXT("client-secret");
	inline const TCHAR* RefreshTokenAccount = TEXT("refresh-token");

	struct FCredentials
	{
		FString ClientId;
		FString ClientSecret;
		FString RefreshToken;
	};

	inline bool LoadCredentials(FCredentials& Out)
	{
		return WLKeychain::Load(WLKeychain::StravaService, ClientIdAccount, Out.ClientId)
			&& WLKeychain::Load(WLKeychain::StravaService, ClientSecretAccount, Out.ClientSecret)
			&& WLKeychain::Load(WLKeychain::StravaService, RefreshTokenAccount, Out.RefreshToken);
	}

	// Form body of the token exchange (grant_type=refresh_token)
	inline FString RefreshBody(const FCredentials& C)
	{
		return FString::Printf(TEXT("client_id=%s&client_secret=%s&grant_type=refresh_token&refresh_token=%s"),
			*FGenericPlatformHttp::UrlEncode(C.ClientId), *FGenericPlatformHttp::UrlEncode(C.ClientSecret),
			*FGenericPlatformHttp::UrlEncode(C.RefreshToken));
	}

	// multipart/form-data with data_type=fit and the file; Strava reads the fields from the body
	inline TArray<uint8> UploadBody(const FString& Boundary, const FString& Name, const TArray<uint8>& Fit)
	{
		auto AddUtf8 = [](TArray<uint8>& Body, const FString& Text)
		{
			FTCHARToUTF8 Utf8(*Text);
			Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		};
		TArray<uint8> Body;
		AddUtf8(Body, FString::Printf(
			TEXT("--%s\r\nContent-Disposition: form-data; name=\"data_type\"\r\n\r\nfit\r\n")
			TEXT("--%s\r\nContent-Disposition: form-data; name=\"name\"\r\n\r\n%s\r\n")
			TEXT("--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"ride.fit\"\r\n")
			TEXT("Content-Type: application/octet-stream\r\n\r\n"),
			*Boundary, *Boundary, *Name, *Boundary));
		Body.Append(Fit);
		AddUtf8(Body, FString::Printf(TEXT("\r\n--%s--\r\n"), *Boundary));
		return Body;
	}

	inline bool Ok(const FHttpResponsePtr& Response)
	{
		const int32 Code = Response ? Response->GetResponseCode() : 0;
		return Code >= 200 && Code < 300;
	}

	// 58.4: {"errors":[{"resource":"Application","field":"Status","code":"Inactive"}]}: since 30.6.2026 Strava keeps
	// an API app inactive while its owner has no subscription; every upload then gets 403 "Forbidden"
	inline bool IsInactiveApp(const FString& Body)
	{
		return Body.Contains(TEXT("\"Application\"")) && Body.Contains(TEXT("\"Inactive\""));
	}

	// Error text from {"message": "..."} or {"errors": [...]}; otherwise the HTTP status
	inline FString ErrorTextFrom(const FString& Body, int32 Status, const TCHAR* Prefix)
	{
		FString Detail;
		TSharedPtr<FJsonObject> Json;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Json) && Json.IsValid())
		{
			Json->TryGetStringField(TEXT("message"), Detail);
			const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
			const TSharedPtr<FJsonObject> First = Json->TryGetArrayField(TEXT("errors"), Errors) && Errors->Num() > 0
				? (*Errors)[0]->AsObject() : nullptr;
			FString Resource, Field, Code;
			if (First.IsValid())
			{
				First->TryGetStringField(TEXT("resource"), Resource);
				First->TryGetStringField(TEXT("field"), Field);
				First->TryGetStringField(TEXT("code"), Code);
			}
			if (Resource == TEXT("Application") && Code == TEXT("Inactive"))
			{
				return FString(WLSettings::T(TEXT("Strava: deine API-App ist inaktiv (Strava verlangt ein Abo)")));
			}
			if (Detail.IsEmpty() && First.IsValid())
			{
				Detail = Resource.IsEmpty() ? Field : FString::Printf(TEXT("%s %s"), *Field, *Resource);
			}
		}
		return Detail.IsEmpty() ? FString::Printf(TEXT("%s (HTTP %d)"), Prefix, Status) : FString::Printf(TEXT("%s: %s"), Prefix, *Detail);
	}

	inline FString ErrorText(const FHttpResponsePtr& Response, const TCHAR* Prefix)
	{
		return ErrorTextFrom(Response ? Response->GetContentAsString() : FString(), Response ? Response->GetResponseCode() : 0, Prefix);
	}

	inline void Post(const TArray<uint8>& Fit, const FString& FitPath, const FString& Name, const FString& Token, TFunction<void(bool, const FString&)> Done);
	inline void Poll(const FString& FitPath, const FString& Name, int64 UploadId, const FString& Token, int32 Attempt, TFunction<void(bool, const FString&)> Done);

	inline bool& BusyFlag()
	{
		// 92.6: process-wide, not a member of the HUD: the upload chain outlives a map change, and a second
		// upload would exchange the same refresh token twice
		static bool bBusy = false;
		return bBusy;
	}

	inline uint64& LoginGeneration()
	{
		// 92.6: bumped by Logout and by a finished login. A callback from before must not write the rotated
		// token back after a logout, nor carry on uploading with it
		static uint64 Generation = 0;
		return Generation;
	}

	// Exchange the access token, then upload the file (or ask again for an upload still pending); Done
	// receives success and a message for the HUD once Strava has answered for good
	inline void Upload(const FString& FitPath, const FString& Name, TFunction<void(bool, const FString&)> Done)
	{
		const FState State = LoadState(FitPath);
		if (State.ActivityId > 0)
		{
			Done(true, WLSettings::Format(TEXT("Strava: schon hochgeladen (Aktivität {0})"), { FString::Printf(TEXT("%lld"), State.ActivityId) }));
			return;
		}
		if (BusyFlag())
		{
			Done(false, FString(WLSettings::T(TEXT("Strava: Upload läuft schon"))));
			return;
		}
		BusyFlag() = true;
		const uint64 Gen = LoginGeneration();
		// Every way out releases the flag exactly once
		TFunction<void(bool, const FString&)> Finish = [Done](bool bOk, const FString& Text)
		{
			BusyFlag() = false;
			Done(bOk, Text);
		};
		FCredentials Credentials;
		if (!LoadCredentials(Credentials))
		{
			Finish(false, FString(WLSettings::T(TEXT("Strava: nicht angemeldet – Einstellungen → Profil → Strava"))));
			return;
		}
		TArray<uint8> Fit;
		if (!FFileHelper::LoadFileToArray(Fit, *FitPath))
		{
			Finish(false, FString(WLSettings::T(TEXT("Strava: FIT-Datei fehlt"))));
			return;
		}

		const FString OldRefresh = Credentials.RefreshToken;
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Refresh = FHttpModule::Get().CreateRequest();
		Refresh->SetURL(TEXT("https://www.strava.com/oauth/token"));
		Refresh->SetVerb(TEXT("POST"));
		Refresh->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
		Refresh->SetContentAsString(RefreshBody(Credentials));
		Refresh->SetTimeout(20.f);
		Refresh->OnProcessRequestComplete().BindLambda(
			[Fit, FitPath, Name, OldRefresh, State, Finish, Gen](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
			{
				TSharedPtr<FJsonObject> Json;
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response ? Response->GetContentAsString() : FString());
				FString Token;
				if (!bConnected || !Ok(Response) || !FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid()
					|| !Json->TryGetStringField(TEXT("access_token"), Token) || Token.IsEmpty())
				{
					Finish(false, ErrorText(Response, WLSettings::T(TEXT("Strava-Anmeldung fehlgeschlagen"))));
					return;
				}
				if (Gen != LoginGeneration())
				{
					// logged out (or logged in anew) while the answer was on the way: nothing is written back
					Finish(false, FString(WLSettings::T(TEXT("Strava: abgemeldet"))));
					return;
				}
				// Strava may rotate the refresh token; keep the new one, otherwise the next upload fails
				FString Rotated;
				if (Json->TryGetStringField(TEXT("refresh_token"), Rotated) && !Rotated.IsEmpty() && Rotated != OldRefresh)
				{
					if (!WLKeychain::Save(WLKeychain::StravaService, RefreshTokenAccount, Rotated))
					{
						// The old token is gone at Strava: carrying on would upload with a login that cannot
						// be renewed. Say so instead of failing silently at the next upload.
						Finish(false, FString(WLSettings::T(TEXT("Strava: Schlüsselbund nicht beschreibbar"))));
						return;
					}
				}
				if (State.UploadId > 0)
				{
					Poll(FitPath, Name, State.UploadId, Token, 0, Finish); // sent before, the answer is still due
					return;
				}
				Post(Fit, FitPath, Name, Token, Finish);
			});
		Refresh->ProcessRequest();
	}

	inline void Post(const TArray<uint8>& Fit, const FString& FitPath, const FString& Name, const FString& Token, TFunction<void(bool, const FString&)> Done)
	{
		const FString Boundary = FString::Printf(TEXT("----Wattlands%u"), FPlatformTime::Cycles());
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Upload = FHttpModule::Get().CreateRequest();
		Upload->SetURL(TEXT("https://www.strava.com/api/v3/uploads"));
		Upload->SetVerb(TEXT("POST"));
		Upload->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *Token));
		Upload->SetHeader(TEXT("Content-Type"), FString::Printf(TEXT("multipart/form-data; boundary=%s"), *Boundary));
		Upload->SetContent(UploadBody(Boundary, Name, Fit));
		Upload->SetTimeout(60.f);
		Upload->OnProcessRequestComplete().BindLambda(
			[FitPath, Name, Token, Done](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
			{
				TSharedPtr<FJsonObject> Json;
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response ? Response->GetContentAsString() : FString());
				double Id = 0.0;
				if (!bConnected || !Ok(Response) || !FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid()
					|| !Json->TryGetNumberField(TEXT("id"), Id) || Id <= 0.0)
				{
					// 58.4: the short HUD text loses Strava's details (a 403 only said "Forbidden"); the body has no token
					UE_LOG(LogTemp, Warning, TEXT("WL Strava upload: HTTP %d, %s"), Response ? Response->GetResponseCode() : 0,
						Response ? *Response->GetContentAsString().Left(600) : TEXT("no response"));
					Done(false, ErrorText(Response, WLSettings::T(TEXT("Strava-Upload fehlgeschlagen"))));
					return;
				}
				// Remember the upload before asking for it: a crash meanwhile must not lead to a second upload
				SaveState(FitPath, { int64(Id), 0 });
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([FitPath, Name, Id, Token, Done](float)
				{
					Poll(FitPath, Name, int64(Id), Token, 0, Done);
					return false;
				}), PollDelay(0));
			});
		Upload->ProcessRequest();
	}

	inline void Poll(const FString& FitPath, const FString& Name, int64 UploadId, const FString& Token, int32 Attempt, TFunction<void(bool, const FString&)> Done)
	{
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Status = FHttpModule::Get().CreateRequest();
		Status->SetURL(FString::Printf(TEXT("https://www.strava.com/api/v3/uploads/%lld"), UploadId));
		Status->SetVerb(TEXT("GET"));
		Status->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *Token));
		Status->SetTimeout(20.f);
		Status->OnProcessRequestComplete().BindLambda(
			[FitPath, Name, UploadId, Token, Attempt, Done](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
			{
				const int32 Code = bConnected && Response ? Response->GetResponseCode() : 0;
				if (Code == 404)
				{
					// Strava no longer knows the upload: forget it, the next Enter sends the ride again
					SaveState(FitPath, {});
					Done(false, ErrorText(Response, WLSettings::T(TEXT("Strava-Upload fehlgeschlagen"))));
					return;
				}
				int64 Activity = 0;
				FString Error;
				const EStatus Result = Code >= 200 && Code < 300 ? ParseStatus(Response->GetContentAsString(), Activity, Error) : EStatus::Processing;
				switch (Result)
				{
				case EStatus::Ready:
					SaveState(FitPath, { UploadId, Activity });
					Done(true, WLSettings::Format(TEXT("Strava: „{0}“ ist online (Aktivität {1})"), { Name, FString::Printf(TEXT("%lld"), Activity) }));
					return;
				case EStatus::Duplicate:
					// The ride is on Strava already: remember that activity, so Enter does not try again
					SaveState(FitPath, { UploadId, Activity });
					Done(true, Activity > 0
						? WLSettings::Format(TEXT("Strava: „{0}“ war schon bei Strava (Aktivität {1})"), { Name, FString::Printf(TEXT("%lld"), Activity) })
						: WLSettings::Format(TEXT("Strava: „{0}“ war schon bei Strava"), { Name }));
					return;
				case EStatus::Failed:
					SaveState(FitPath, {}); // a rejected file may be sent again after a fix
					Done(false, WLSettings::Format(TEXT("Strava hat die Fahrt abgelehnt: {0}"), { Error }));
					return;
				case EStatus::Processing:
					break;
				}
				// Still processing, or no answer this time (network): ask again, the upload id stays saved
				if (Attempt + 1 >= MaxPolls)
				{
					Done(true, FString(WLSettings::T(TEXT("Strava verarbeitet noch – Enter auf der Fahrt fragt später nach"))));
					return;
				}
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([FitPath, Name, UploadId, Token, Attempt, Done](float)
				{
					Poll(FitPath, Name, UploadId, Token, Attempt + 1, Done);
					return false;
				}), PollDelay(Attempt + 1));
			});
		Status->ProcessRequest();
	}

	// ---------------------------------------------------------------- login in the game (58.3)

	inline const TCHAR* AthleteAccount = TEXT("athlete"); // the name for the status line, not a secret
	inline constexpr uint32 LoginPort = 8721; // the callback the API app is registered with
	inline constexpr float LoginTimeout = 300.f;

	inline FString AuthorizeUrl(const FString& ClientId, const FString& State)
	{
		const FString Redirect = FString::Printf(TEXT("http://localhost:%u/exchange"), LoginPort);
		return FString::Printf(TEXT("https://www.strava.com/oauth/authorize?client_id=%s&response_type=code&redirect_uri=%s&scope=activity%%3Awrite&approval_prompt=auto&state=%s"),
			*FGenericPlatformHttp::UrlEncode(ClientId), *FGenericPlatformHttp::UrlEncode(Redirect), *FGenericPlatformHttp::UrlEncode(State));
	}

	// The browser's way back. Only a request with this login's state counts (false, Error empty: a foreign
	// request, the login keeps waiting); with it, the code or Strava's error
	inline bool ParseCallback(const TMap<FString, FString>& Query, const FString& State, FString& OutCode, FString& OutError)
	{
		OutCode.Reset();
		OutError.Reset();
		const FString* Got = Query.Find(TEXT("state"));
		if (!Got || State.IsEmpty() || *Got != State)
		{
			return false;
		}
		if (const FString* Error = Query.Find(TEXT("error")))
		{
			OutError = *Error;
			return false;
		}
		const FString* Code = Query.Find(TEXT("code"));
		if (!Code || Code->IsEmpty())
		{
			OutError = TEXT("no code");
			return false;
		}
		// 58.4: Strava lets the athlete untick the upload on its page and still hands out a code; that token then
		// gets 403 on every upload. The redirect names what was granted, so the login says it right away
		if (const FString* Scope = Query.Find(TEXT("scope")); Scope && !Scope->Contains(TEXT("activity:write")))
		{
			OutError = WLSettings::T(TEXT("ohne Upload-Recht – bei Strava den Haken „Aktivitäten hochladen“ setzen"));
			return false;
		}
		OutCode = *Code;
		return true;
	}

	// Answer of the code exchange: the refresh token, and the athlete's name for the status line
	inline bool ParseToken(const FString& Body, FString& OutRefresh, FString& OutAthlete)
	{
		OutRefresh.Reset();
		OutAthlete.Reset();
		TSharedPtr<FJsonObject> Json;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Json) || !Json.IsValid()
			|| !Json->TryGetStringField(TEXT("refresh_token"), OutRefresh) || OutRefresh.IsEmpty())
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* Athlete = nullptr;
		if (Json->TryGetObjectField(TEXT("athlete"), Athlete) && Athlete && Athlete->IsValid())
		{
			FString First, Last;
			(*Athlete)->TryGetStringField(TEXT("firstname"), First);
			(*Athlete)->TryGetStringField(TEXT("lastname"), Last);
			OutAthlete = (First + TEXT(" ") + Last).TrimStartAndEnd();
		}
		return true;
	}

	inline bool IsLoggedIn()
	{
		FCredentials Credentials;
		return LoadCredentials(Credentials);
	}

	inline FString AthleteName()
	{
		FString Name;
		WLKeychain::Load(WLKeychain::StravaService, AthleteAccount, Name);
		return Name;
	}

	// The running login. The route on 8721 is bound once and stays until the game quits: stopping the
	// listeners would also stop other HTTP servers of the process (the editor's MCP plugin), and a fresh bind
	// right after a close fails while the port waits in TIME_WAIT
	struct FLogin
	{
		FHttpRouteHandle Route;
		bool bActive = false;     // waiting for the browser
		bool bExchanging = false; // the code came back, the token exchange runs
		uint32 Id = 0;            // which login an answer belongs to
		FString State;
		FString ClientId;
		FString Secret;
		TFunction<void(bool, const FString&)> Done;
		FTSTicker::FDelegateHandle Timeout;
	};

	inline FLogin& CurrentLogin()
	{
		static FLogin Login;
		return Login;
	}

	inline bool IsLoginRunning()
	{
		return CurrentLogin().bActive;
	}

	inline bool IsLoginExchanging()
	{
		return CurrentLogin().bExchanging;
	}

	// Forgets the running login without an answer (logout, a new login); the route stays bound
	inline void EndLogin()
	{
		FLogin& Login = CurrentLogin();
		FTSTicker::GetCoreTicker().RemoveTicker(Login.Timeout);
		Login.Timeout.Reset();
		Login.bActive = false;
		Login.bExchanging = false;
		Login.State.Reset();
		Login.Secret.Reset();
		Login.Done = nullptr;
	}

	// The login's one answer; only for the login Id still running
	inline void FinishLogin(uint32 Id, bool bOk, const FString& Text)
	{
		FLogin& Login = CurrentLogin();
		if (Login.Id != Id || !Login.Done)
		{
			return;
		}
		TFunction<void(bool, const FString&)> Done = MoveTemp(Login.Done);
		EndLogin();
		Done(bOk, Text);
	}

	inline void Logout()
	{
		LoginGeneration()++; // 92.6: a refresh answer on its way must not restore the logout
		EndLogin(); // a login still open would write everything back when it completes
		for (const TCHAR* Account : { ClientIdAccount, ClientSecretAccount, RefreshTokenAccount, AthleteAccount })
		{
			WLKeychain::Delete(WLKeychain::StravaService, Account);
		}
	}

	inline void Exchange(uint32 Id, const FString& ClientId, const FString& Secret, const FString& Code)
	{
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(TEXT("https://www.strava.com/oauth/token"));
		Request->SetVerb(TEXT("POST"));
		Request->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
		Request->SetContentAsString(FString::Printf(TEXT("client_id=%s&client_secret=%s&code=%s&grant_type=authorization_code"),
			*FGenericPlatformHttp::UrlEncode(ClientId), *FGenericPlatformHttp::UrlEncode(Secret), *FGenericPlatformHttp::UrlEncode(Code)));
		Request->SetTimeout(20.f);
		Request->OnProcessRequestComplete().BindLambda([Id, ClientId, Secret](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			if (CurrentLogin().Id != Id)
			{
				return; // logged out or started over meanwhile
			}
			FString Refresh, Athlete;
			if (!bConnected || !Ok(Response) || !ParseToken(Response->GetContentAsString(), Refresh, Athlete))
			{
				FinishLogin(Id, false, ErrorText(Response, WLSettings::T(TEXT("Strava-Anmeldung fehlgeschlagen"))));
				return;
			}
			const bool bSaved = WLKeychain::Save(WLKeychain::StravaService, ClientIdAccount, ClientId)
				&& WLKeychain::Save(WLKeychain::StravaService, ClientSecretAccount, Secret)
				&& WLKeychain::Save(WLKeychain::StravaService, RefreshTokenAccount, Refresh);
			if (!bSaved)
			{
				// Half written would pair the new client id with an old token; better no login at all
				for (const TCHAR* Account : { ClientIdAccount, ClientSecretAccount, RefreshTokenAccount, AthleteAccount })
				{
					WLKeychain::Delete(WLKeychain::StravaService, Account);
				}
				FinishLogin(Id, false, FString(WLSettings::T(TEXT("Strava: Schlüsselbund nicht beschreibbar"))));
				return;
			}
			WLKeychain::Save(WLKeychain::StravaService, AthleteAccount, Athlete);
			LoginGeneration()++; // 92.6: a refresh from before this login must not overwrite the new token
			FinishLogin(Id, true, WLSettings::Format(TEXT("Strava: verbunden als {0}"), { Athlete.IsEmpty() ? FString(TEXT("?")) : Athlete }));
		});
		Request->ProcessRequest();
	}

	// The handler of /exchange, for every login of this process
	inline bool HandleCallback(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		FLogin& Login = CurrentLogin();
		FString Code, Error;
		const bool bOk = Login.bActive && ParseCallback(Request.QueryParams, Login.State, Code, Error);
		const bool bFinal = Login.bActive && (bOk || !Error.IsEmpty()); // a foreign or late request changes nothing
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(WLSettings::T(
			bOk ? TEXT("Wattlands: Anmeldung erhalten, das Fenster kann geschlossen werden.")
			: bFinal ? TEXT("Wattlands: Anmeldung abgebrochen.")
			: TEXT("Wattlands: Diese Anfrage gehört zu keiner offenen Anmeldung."))), TEXT("text/plain; charset=utf-8"));
		Response->Code = bOk ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest;
		OnComplete(MoveTemp(Response));
		if (!bFinal)
		{
			return true;
		}
		if (!bOk)
		{
			FinishLogin(Login.Id, false, WLSettings::Format(TEXT("Strava-Anmeldung abgebrochen: {0}"), { Error }));
			return true;
		}
		// The browser is done; the row says "prüft" until the token answer
		Login.bActive = false;
		Login.bExchanging = true;
		FTSTicker::GetCoreTicker().RemoveTicker(Login.Timeout);
		Login.Timeout.Reset();
		Exchange(Login.Id, Login.ClientId, Login.Secret, Code);
		return true;
	}

	// Opens Strava's approval page in the browser and waits up to five minutes for the way back. Done runs
	// once on the game thread (logged in, refused, no answer), unless a new login or a logout replaces this one
	inline void Login(const FString& ClientId, const FString& Secret, TFunction<void(bool, const FString&)> Done)
	{
		FLogin& Login = CurrentLogin();
		if (Login.bExchanging)
		{
			Done(false, FString(WLSettings::T(TEXT("Strava prüft die Anmeldung noch"))));
			return;
		}
		EndLogin(); // a second Enter starts over
		if (!Login.Route)
		{
			// Listeners on first, so GetHttpRouter really binds and says when the port is taken
			FHttpServerModule::Get().StartAllListeners();
			const TSharedPtr<IHttpRouter> Router = FHttpServerModule::Get().GetHttpRouter(LoginPort, true);
			if (Router)
			{
				Login.Route = Router->BindRoute(FHttpPath(TEXT("/exchange")), EHttpServerRequestVerbs::VERB_GET,
					FHttpRequestHandler::CreateStatic(&HandleCallback));
			}
			if (!Login.Route)
			{
				Done(false, FString(WLSettings::T(TEXT("Strava: Port 8721 ist belegt"))));
				return;
			}
		}
		++Login.Id;
		Login.bActive = true;
		Login.State = FGuid::NewGuid().ToString(EGuidFormats::Digits); // only this login's answer counts
		Login.ClientId = ClientId;
		Login.Secret = Secret;
		Login.Done = MoveTemp(Done);
		const uint32 Id = Login.Id;
		Login.Timeout = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Id](float)
		{
			CurrentLogin().Timeout.Reset(); // this ticker ends by returning false, not by RemoveTicker
			FinishLogin(Id, false, FString(WLSettings::T(TEXT("Strava-Anmeldung: keine Antwort aus dem Browser"))));
			return false;
		}), LoginTimeout);
		const FString Url = AuthorizeUrl(ClientId, Login.State);
		UE_LOG(LogTemp, Display, TEXT("WL Strava login: approve in the browser: %s"), *Url); // no secret in it
		FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
	}
}
