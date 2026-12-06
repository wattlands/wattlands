#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// Today's bike workout from TrainingPeaks (57.1), fetched once at game start and saved as .zwo to
// Saved/Workouts, where FWLWorkout::Files() picks it up. Same conversion as Scripts/tp_today_zwo.py.
// ponytail: uses the UNOFFICIAL web API (tpapi.trainingpeaks.com) with the browser cookie
// "Production_tpAuth" that the user pastes into Saved/trainingpeaks_cookie.txt; it lasts about a month.
// An official integration would need a partner contract with TrainingPeaks.
namespace WLTrainingPeaks
{
	inline const TCHAR* Api = TEXT("https://tpapi.trainingpeaks.com");
	inline const TCHAR* CookieName = TEXT("Production_tpAuth");
	constexpr int32 BikeTypeId = 2; // workoutTypeValueId of a bike workout

	inline FString CookiePath()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("trainingpeaks_cookie.txt"));
	}

	inline FString WorkoutDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Workouts"));
	}

	// Position after "Production_tpAuth=" as its own cookie (start or after "; "/", "), INDEX_NONE without it;
	// case-sensitive, so "Production_tpAuthX=" does not count
	inline int32 FindCookieValue(const FString& Text)
	{
		const FString Prefix = FString(CookieName) + TEXT("=");
		for (int32 At = Text.Find(Prefix, ESearchCase::CaseSensitive); At != INDEX_NONE;
			At = Text.Find(Prefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
		{
			if (At == 0 || Text[At - 1] == TEXT(' ') || Text[At - 1] == TEXT(';') || Text[At - 1] == TEXT(','))
			{
				return At + Prefix.Len();
			}
		}
		return INDEX_NONE;
	}

	// The value as pasted: only the value, or "Production_tpAuth=value", or a whole Cookie/Set-Cookie line
	inline FString CleanCookie(FString Text)
	{
		Text.TrimStartAndEndInline();
		const int32 Value = FindCookieValue(Text);
		if (Value != INDEX_NONE)
		{
			Text.RightChopInline(Value);
		}
		int32 End = INDEX_NONE;
		for (const TCHAR Stop : { TEXT(';'), TEXT(','), TEXT('\n') })
		{
			int32 At = INDEX_NONE;
			if (Text.FindChar(Stop, At) && (End == INDEX_NONE || At < End))
			{
				End = At;
			}
		}
		if (End != INDEX_NONE)
		{
			Text.LeftInline(End); // "value; Path=/; …" or the next cookie
		}
		return Text.TrimStartAndEnd();
	}

	// false without a file or with an empty one: then the feature stays off
	inline bool LoadCookie(FString& Out)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *CookiePath()))
		{
			return false;
		}
		Out = CleanCookie(Text);
		return !Out.IsEmpty();
	}

	// ------------------------------------------------------------------ structure -> .zwo

	inline FString Fmt(double X)
	{
		FString Text = FString::Printf(TEXT("%.3f"), X);
		while (Text.EndsWith(TEXT("0")))
		{
			Text.LeftChopInline(1);
		}
		if (Text.EndsWith(TEXT(".")))
		{
			Text.LeftChopInline(1);
		}
		return Text;
	}

	inline FString Escape(FString Text)
	{
		Text.ReplaceInline(TEXT("&"), TEXT("&amp;"));
		Text.ReplaceInline(TEXT("<"), TEXT("&lt;"));
		Text.ReplaceInline(TEXT(">"), TEXT("&gt;"));
		Text.ReplaceInline(TEXT("\""), TEXT("&quot;"));
		return Text;
	}

	// Step length in seconds; distance-based steps cannot become a .zwo
	inline bool Seconds(const FJsonObject& Step, int32& Out, FString& Error)
	{
		const TSharedPtr<FJsonObject>* Length = nullptr;
		FString Unit;
		double Value = 0.0;
		if (!Step.TryGetObjectField(TEXT("length"), Length) || !(*Length)->TryGetStringField(TEXT("unit"), Unit))
		{
			Error = TEXT("step without length");
			return false;
		}
		(*Length)->TryGetNumberField(TEXT("value"), Value);
		const int32 Factor = Unit == TEXT("second") ? 1 : Unit == TEXT("minute") ? 60 : Unit == TEXT("hour") ? 3600 : 0;
		if (Factor == 0)
		{
			Error = FString::Printf(TEXT("length in '%s' is not supported, only time"), *Unit);
			return false;
		}
		Out = FMath::RoundToInt32(Value * Factor);
		return true;
	}

	// (low, high) as FTP fraction from the first target; false without a target
	inline bool Power(const FJsonObject& Step, double& Low, double& High)
	{
		const TArray<TSharedPtr<FJsonValue>>* Targets = nullptr;
		if (!Step.TryGetArrayField(TEXT("targets"), Targets) || Targets->IsEmpty() || !(*Targets)[0]->AsObject().IsValid())
		{
			return false;
		}
		const TSharedPtr<FJsonObject> Target = (*Targets)[0]->AsObject();
		const bool bLow = Target->TryGetNumberField(TEXT("minValue"), Low);
		const bool bHigh = Target->TryGetNumberField(TEXT("maxValue"), High);
		if (!bLow && !bHigh)
		{
			return false;
		}
		if (!bLow)
		{
			Low = High;
		}
		if (!bHigh)
		{
			High = Low;
		}
		Low /= 100.0;
		High /= 100.0;
		return true;
	}

	inline bool StepXml(const FJsonObject& Step, TArray<FString>& Out, FString& Error)
	{
		int32 Duration = 0;
		if (!Seconds(Step, Duration, Error))
		{
			return false;
		}
		if (Duration < 1)
		{
			return true; // a zero-length step would only make the .zwo unreadable (Duration >= 1)
		}
		double Low = 0.0;
		double High = 0.0;
		if (!Power(Step, Low, High))
		{
			Out.Add(FString::Printf(TEXT("        <FreeRide Duration=\"%d\"/>"), Duration));
			return true;
		}
		FString Class;
		Step.TryGetStringField(TEXT("intensityClass"), Class);
		if (Class == TEXT("warmUp") && Low != High)
		{
			Out.Add(FString::Printf(TEXT("        <Warmup Duration=\"%d\" PowerLow=\"%s\" PowerHigh=\"%s\"/>"), Duration, *Fmt(Low), *Fmt(High)));
		}
		else if (Class == TEXT("coolDown") && Low != High)
		{
			// the game reads PowerLow as start and PowerHigh as end, so a cooldown runs from high to low
			Out.Add(FString::Printf(TEXT("        <Cooldown Duration=\"%d\" PowerLow=\"%s\" PowerHigh=\"%s\"/>"), Duration, *Fmt(High), *Fmt(Low)));
		}
		else
		{
			Out.Add(FString::Printf(TEXT("        <SteadyState Duration=\"%d\" Power=\"%s\"/>"), Duration, *Fmt((Low + High) / 2.0)));
		}
		return true;
	}

	inline bool BlockXml(const FJsonObject& Block, TArray<FString>& Out, FString& Error)
	{
		TArray<TSharedPtr<FJsonObject>> Steps;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Block.TryGetArrayField(TEXT("steps"), Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				if (Value.IsValid() && Value->AsObject().IsValid())
				{
					Steps.Add(Value->AsObject());
				}
			}
		}
		FString Type;
		Block.TryGetStringField(TEXT("type"), Type);
		int32 Repeat = 1;
		if (Type == TEXT("repetition"))
		{
			const TSharedPtr<FJsonObject>* Length = nullptr;
			double Value = 1.0;
			if (Block.TryGetObjectField(TEXT("length"), Length))
			{
				(*Length)->TryGetNumberField(TEXT("value"), Value);
			}
			Repeat = FMath::Clamp(FMath::RoundToInt32(Value), 1, 1000);
			// The classic on/off interval becomes one IntervalsT
			double OnLow, OnHigh, OffLow, OffHigh;
			int32 On = 0, Off = 0;
			if (Steps.Num() == 2 && Power(*Steps[0], OnLow, OnHigh) && Power(*Steps[1], OffLow, OffHigh))
			{
				if (!Seconds(*Steps[0], On, Error) || !Seconds(*Steps[1], Off, Error))
				{
					return false;
				}
				if (On >= 1 && Off >= 1)
				{
					Out.Add(FString::Printf(TEXT("        <IntervalsT Repeat=\"%d\" OnDuration=\"%d\" OffDuration=\"%d\" OnPower=\"%s\" OffPower=\"%s\"/>"),
						Repeat, On, Off, *Fmt((OnLow + OnHigh) / 2.0), *Fmt((OffLow + OffHigh) / 2.0)));
					return true;
				}
			}
		}
		// Everything else is unrolled
		for (int32 r = 0; r < Repeat; ++r)
		{
			for (const TSharedPtr<FJsonObject>& Step : Steps)
			{
				if (!StepXml(*Step, Out, Error))
				{
					return false;
				}
			}
		}
		return true;
	}

	// Workout = one entry of the workout list (title, description), Structure = its parsed "structure"
	inline bool ToZwo(const FJsonObject& Workout, const FJsonObject& Structure, FString& OutXml, FString& OutError)
	{
		FString Metric;
		if (Structure.TryGetStringField(TEXT("primaryIntensityMetric"), Metric) && Metric != TEXT("percentOfFtp"))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL TrainingPeaks: intensity metric is '%s', read as %% FTP anyway"), *Metric);
		}
		TArray<FString> Body;
		const TArray<TSharedPtr<FJsonValue>>* Blocks = nullptr;
		if (Structure.TryGetArrayField(TEXT("structure"), Blocks))
		{
			for (const TSharedPtr<FJsonValue>& Block : *Blocks)
			{
				if (Block.IsValid() && Block->AsObject().IsValid() && !BlockXml(*Block->AsObject(), Body, OutError))
				{
					return false;
				}
			}
		}
		if (Body.IsEmpty())
		{
			OutError = TEXT("no steps");
			return false;
		}
		FString Title;
		FString Description;
		if (!Workout.TryGetStringField(TEXT("title"), Title) || Title.IsEmpty())
		{
			Title = TEXT("TrainingPeaks Workout");
		}
		Workout.TryGetStringField(TEXT("description"), Description);
		OutXml = FString::Join(TArray<FString>{
			TEXT("<workout_file>"),
			TEXT("    <author>TrainingPeaks</author>"),
			FString::Printf(TEXT("    <name>%s</name>"), *Escape(Title)),
			FString::Printf(TEXT("    <description>%s</description>"), *Escape(Description)),
			TEXT("    <sportType>bike</sportType>"),
			TEXT("    <tags><tag name=\"TrainingPeaks\"/></tags>"), // own tile in the workout picker
			TEXT("    <workout>"),
			FString::Join(Body, TEXT("\n")),
			TEXT("    </workout>"),
			TEXT("</workout_file>"),
			TEXT("") }, TEXT("\n"));
		return true;
	}

	inline FString SafeFileName(const FString& Name)
	{
		FString Out;
		for (const TCHAR C : Name.TrimStartAndEnd())
		{
			Out.AppendChar(FChar::IsAlnum(C) || C == TEXT('-') || C == TEXT('.') || C == TEXT('_') ? C : TEXT('_'));
		}
		return Out.IsEmpty() ? FString(TEXT("workout")) : Out;
	}

	// ------------------------------------------------------------------ download

	enum class EStatus : uint8 { Ok, Expired, NoWorkout, Error };

	struct FResult
	{
		EStatus Status = EStatus::Error;
		TArray<FString> Files; // written .zwo (absolute)
		FString Text;          // detail for the log
	};

	inline TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Get(const FString& Url)
	{
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(Url);
		Request->SetVerb(TEXT("GET"));
		Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
		Request->SetTimeout(30.f);
		return Request;
	}

	// Token step: measured on 6.11.2026, no cookie gives 401, an invalid one 500 {"message":"An error has
	// occurred."}. So 4xx, 500 and a JSON answer without a token mean "log in again"; no connection, 502-504
	// (gateway, maintenance) and a non-JSON page (captive portal) are a network error without the popup
	inline bool CookieRejected(int32 Code, bool bJson)
	{
		return (Code >= 200 && Code < 300 && bJson) || (Code >= 400 && Code <= 500);
	}

	inline FString Status(const FHttpResponsePtr& Response, bool bConnected)
	{
		return bConnected && Response ? FString::Printf(TEXT("HTTP %d"), Response->GetResponseCode()) : FString(TEXT("no connection"));
	}

	// Saves the bike workouts of Day; Done runs on the game thread
	inline void SaveWorkouts(const FString& Json, const FString& Day, TFunction<void(const FResult&)> Done)
	{
		FResult Result;
		TArray<TSharedPtr<FJsonValue>> List;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), List))
		{
			Result.Text = TEXT("workout list is not JSON");
			Done(Result);
			return;
		}
		// The folder belongs to this feature: only today's plan stays, older days and renamed sessions go
		TArray<FString> Old;
		IFileManager::Get().FindFiles(Old, *(WorkoutDir() / TEXT("*.zwo")), true, false);
		for (const FString& Name : Old)
		{
			IFileManager::Get().Delete(*(WorkoutDir() / Name));
		}
		TArray<FString> Skipped;
		for (const TSharedPtr<FJsonValue>& Value : List)
		{
			const TSharedPtr<FJsonObject> Workout = Value.IsValid() ? Value->AsObject() : nullptr;
			double Type = 0.0;
			if (!Workout.IsValid() || !Workout->TryGetNumberField(TEXT("workoutTypeValueId"), Type) || int32(Type) != BikeTypeId)
			{
				continue;
			}
			FString Title = TEXT("workout");
			Workout->TryGetStringField(TEXT("title"), Title);
			// "structure" comes as a JSON string or as an object
			TSharedPtr<FJsonObject> Structure;
			FString StructureText;
			const TSharedPtr<FJsonObject>* StructureObject = nullptr;
			if (Workout->TryGetObjectField(TEXT("structure"), StructureObject))
			{
				Structure = *StructureObject;
			}
			else if (Workout->TryGetStringField(TEXT("structure"), StructureText))
			{
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(StructureText), Structure);
			}
			FString Xml;
			FString Error = TEXT("no structure");
			if (!Structure.IsValid() || !ToZwo(*Workout, *Structure, Xml, Error))
			{
				Skipped.Add(FString::Printf(TEXT("'%s' skipped: %s"), *Title, *Error));
				continue;
			}
			FString Path = WorkoutDir() / FString::Printf(TEXT("%s_%s.zwo"), *Day, *SafeFileName(Title));
			for (int32 n = 2; Result.Files.Contains(Path); ++n)
			{
				Path = WorkoutDir() / FString::Printf(TEXT("%s_%s_%d.zwo"), *Day, *SafeFileName(Title), n); // same title twice that day
			}
			if (FFileHelper::SaveStringToFile(Xml, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				Result.Files.Add(Path);
			}
			else
			{
				Skipped.Add(FString::Printf(TEXT("'%s' not writable: %s"), *Title, *Path));
			}
		}
		Result.Status = Result.Files.IsEmpty() ? (Skipped.IsEmpty() ? EStatus::NoWorkout : EStatus::Error) : EStatus::Ok;
		Result.Text = Skipped.IsEmpty() ? FString::Printf(TEXT("%d workout(s) for %s"), Result.Files.Num(), *Day) : FString::Join(Skipped, TEXT("; "));
		Done(Result);
	}

	// Cookie -> bearer token -> athlete id -> today's workouts -> .zwo files
	inline void FetchToday(const FString& Cookie, TFunction<void(const FResult&)> Done)
	{
		const FString Day = FDateTime::Now().ToString(TEXT("%Y-%m-%d"));
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Token = Get(FString(Api) / TEXT("users/v3/token"));
		Token->SetHeader(TEXT("Cookie"), FString::Printf(TEXT("%s=%s"), CookieName, *Cookie));
		Token->OnProcessRequestComplete().BindLambda([Cookie, Day, Done](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			FResult Fail;
			const int32 Code = bConnected && Response ? Response->GetResponseCode() : 0;
			TSharedPtr<FJsonObject> Json;
			FString AccessToken;
			const TSharedPtr<FJsonObject>* TokenObject = nullptr;
			const bool bJson = Code != 0 && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Json) && Json.IsValid();
			if (Code >= 200 && Code < 300 && bJson && Json->TryGetObjectField(TEXT("token"), TokenObject))
			{
				(*TokenObject)->TryGetStringField(TEXT("access_token"), AccessToken);
			}
			if (AccessToken.IsEmpty())
			{
				Fail.Status = CookieRejected(Code, bJson) ? EStatus::Expired : EStatus::Error;
				Fail.Text = FString::Printf(TEXT("token: %s"), *Status(Response, bConnected));
				Done(Fail);
				return;
			}
			// If TrainingPeaks hands out a fresh session cookie, keep it: that extends the month
			// ponytail: not measured whether /token ever sends one; only an exact Production_tpAuth cookie is taken
			const FString SetCookie = Response->GetHeader(TEXT("Set-Cookie"));
			const FString Fresh = FindCookieValue(SetCookie) == INDEX_NONE ? FString() : CleanCookie(SetCookie);
			if (!Fresh.IsEmpty() && Fresh != Cookie)
			{
				FFileHelper::SaveStringToFile(Fresh, *CookiePath());
				UE_LOG(LogTemp, Display, TEXT("WL TrainingPeaks: cookie renewed"));
			}
			const FString Bearer = FString::Printf(TEXT("Bearer %s"), *AccessToken);
			const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> User = Get(FString(Api) / TEXT("users/v3/user"));
			User->SetHeader(TEXT("Authorization"), Bearer);
			User->OnProcessRequestComplete().BindLambda([Bearer, Day, Done](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
			{
				TSharedPtr<FJsonObject> Json;
				const TSharedPtr<FJsonObject>* UserObject = nullptr;
				double UserId = 0.0;
				if (!bConnected || !Response || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Json)
					|| !Json.IsValid() || !Json->TryGetObjectField(TEXT("user"), UserObject) || !(*UserObject)->TryGetNumberField(TEXT("userId"), UserId))
				{
					FResult Fail;
					Fail.Text = FString::Printf(TEXT("user: %s"), *Status(Response, bConnected));
					Done(Fail);
					return;
				}
				// For athlete accounts the userId is also the athleteId
				const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> List = Get(FString::Printf(TEXT("%s/fitness/v6/athletes/%.0f/workouts/%s/%s"), Api, UserId, *Day, *Day));
				List->SetHeader(TEXT("Authorization"), Bearer);
				List->OnProcessRequestComplete().BindLambda([Day, Done](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
				{
					const int32 Code = bConnected && Response ? Response->GetResponseCode() : 0;
					if (Code < 200 || Code >= 300)
					{
						FResult Fail;
						Fail.Text = FString::Printf(TEXT("workouts: %s"), *Status(Response, bConnected));
						Done(Fail);
						return;
					}
					SaveWorkouts(Response->GetContentAsString(), Day, Done);
				});
				List->ProcessRequest();
			});
			User->ProcessRequest();
		});
		Token->ProcessRequest();
	}
}
