#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// 106.5: a problem report of the ride, written when the player presses '#' in the ride view (not in photo mode or
// a menu) and read back with -wlproblem=<file>: world, rider pose, camera and the look, so the same picture comes back. Everything the image
// depends on is in the file; the fields the restore does not apply (resolution, frame limit) are there to compare.
struct FWLProblem
{
	FString Map; // level name of the world (a world id for a downloaded one)
	FString Date; // ISO 8601
	FString AppVersion;    // ProjectVersion of DefaultGame.ini
	FString EngineVersion;

	FVector Location = FVector::ZeroVector; // rider, world space
	FRotator Rotation = FRotator::ZeroRotator;
	FString Route;   // active route at that moment
	float Km = 0.f;  // distance ridden on it
	int32 Edge = INDEX_NONE;

	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	float Fov = 90.f;    // field of view in degrees
	int32 CameraView = 0; // 0-based ECameraView, for the rider's visibility (head view)

	int32 Detail = 0;      // 0..4, WLDetail
	int32 TimeOfDay = 0;   // UWLProfile::TimeOfDay
	int32 Weather = 0;     // UWLProfile::Weather
	int32 Season = 0;      // UWLProfile::Season
	int32 Liveliness = 1;  // UWLProfile::Liveliness

	FString Bike;    // equipped frame id
	FString Kit;     // equipped jersey id

	int32 ResolutionX = 0; // window, not applied on restore (the file names it for comparison)
	int32 ResolutionY = 0;
	int32 RenderScale = 100;
	int32 FpsLimit = 0;
};

namespace WLProblem
{
	inline TSharedPtr<FJsonObject> ToJson(const FWLProblem& P)
	{
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("map"), P.Map);
		Root->SetStringField(TEXT("date"), P.Date);
		Root->SetStringField(TEXT("app"), P.AppVersion);
		Root->SetStringField(TEXT("engine"), P.EngineVersion);
		Root->SetArrayField(TEXT("location"), { MakeShared<FJsonValueNumber>(P.Location.X),
			MakeShared<FJsonValueNumber>(P.Location.Y), MakeShared<FJsonValueNumber>(P.Location.Z) });
		Root->SetArrayField(TEXT("rotation"), { MakeShared<FJsonValueNumber>(P.Rotation.Pitch),
			MakeShared<FJsonValueNumber>(P.Rotation.Yaw), MakeShared<FJsonValueNumber>(P.Rotation.Roll) });
		Root->SetStringField(TEXT("route"), P.Route);
		Root->SetNumberField(TEXT("km"), P.Km);
		Root->SetNumberField(TEXT("edge"), P.Edge);

		TSharedRef<FJsonObject> Camera = MakeShared<FJsonObject>();
		Camera->SetArrayField(TEXT("location"), { MakeShared<FJsonValueNumber>(P.CameraLocation.X),
			MakeShared<FJsonValueNumber>(P.CameraLocation.Y), MakeShared<FJsonValueNumber>(P.CameraLocation.Z) });
		Camera->SetArrayField(TEXT("rotation"), { MakeShared<FJsonValueNumber>(P.CameraRotation.Pitch),
			MakeShared<FJsonValueNumber>(P.CameraRotation.Yaw), MakeShared<FJsonValueNumber>(P.CameraRotation.Roll) });
		Camera->SetNumberField(TEXT("fov"), P.Fov);
		Camera->SetNumberField(TEXT("view"), P.CameraView);
		Root->SetObjectField(TEXT("camera"), Camera);

		TSharedRef<FJsonObject> Look = MakeShared<FJsonObject>();
		Look->SetNumberField(TEXT("detail"), P.Detail);
		Look->SetNumberField(TEXT("time_of_day"), P.TimeOfDay);
		Look->SetNumberField(TEXT("weather"), P.Weather);
		Look->SetNumberField(TEXT("season"), P.Season);
		Look->SetNumberField(TEXT("liveliness"), P.Liveliness);
		Root->SetObjectField(TEXT("look"), Look);

		TSharedRef<FJsonObject> Gear = MakeShared<FJsonObject>();
		Gear->SetStringField(TEXT("bike"), P.Bike);
		Gear->SetStringField(TEXT("kit"), P.Kit);
		Root->SetObjectField(TEXT("gear"), Gear);

		TSharedRef<FJsonObject> Window = MakeShared<FJsonObject>();
		Window->SetNumberField(TEXT("width"), P.ResolutionX);
		Window->SetNumberField(TEXT("height"), P.ResolutionY);
		Window->SetNumberField(TEXT("render_scale"), P.RenderScale);
		Window->SetNumberField(TEXT("fps_limit"), P.FpsLimit);
		Root->SetObjectField(TEXT("window"), Window);
		return Root;
	}

	inline void Serialize(const FWLProblem& P, FString& Out)
	{
		Out.Reset();
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(ToJson(P).ToSharedRef(), Writer);
		if (!Out.IsEmpty() && Out[0] == TCHAR(0xFEFF))
		{
			Out.RemoveAt(0); // the writer's byte-order mark stays out of the file
		}
	}

	inline bool Finite(double V)
	{
		return FMath::IsFinite(V) && FMath::Abs(V) < 1e7;
	}

	inline bool VectorOf(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(Field, Array) || !Array || Array->Num() != 3)
		{
			return false;
		}
		const FVector Value((*Array)[0]->AsNumber(), (*Array)[1]->AsNumber(), (*Array)[2]->AsNumber());
		if (!Finite(Value.X) || !Finite(Value.Y) || !Finite(Value.Z))
		{
			return false;
		}
		Out = Value;
		return true;
	}

	inline bool RotatorOf(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FRotator& Out)
	{
		FVector Value;
		if (!VectorOf(Object, Field, Value))
		{
			return false;
		}
		Out = FRotator(Value.X, Value.Y, Value.Z); // pitch, yaw, roll in that order
		return true;
	}

	inline bool IntOf(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, int32 Min, int32 Max, int32& Out)
	{
		int32 Value = 0;
		if (!Object.IsValid() || !Object->TryGetNumberField(Field, Value) || Value < Min || Value > Max)
		{
			return false;
		}
		Out = Value;
		return true;
	}

	// False for anything that is not a complete report of this format: a file without the camera or the look
	// would freeze the camera at the origin or set the look to the defaults, so every section is required
	inline bool Parse(const FString& Json, FWLProblem& Out)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return false;
		}
		if (!Root->TryGetStringField(TEXT("map"), Out.Map) || Out.Map.IsEmpty()
			|| !VectorOf(Root, TEXT("location"), Out.Location) || !RotatorOf(Root, TEXT("rotation"), Out.Rotation))
		{
			return false; // a report without a world or a place is no report
		}
		Root->TryGetStringField(TEXT("date"), Out.Date);
		Root->TryGetStringField(TEXT("app"), Out.AppVersion);
		Root->TryGetStringField(TEXT("engine"), Out.EngineVersion);
		Root->TryGetStringField(TEXT("route"), Out.Route);
		double Km = 0.0;
		if (Root->TryGetNumberField(TEXT("km"), Km) && Finite(Km))
		{
			Out.Km = static_cast<float>(Km);
		}
		Root->TryGetNumberField(TEXT("edge"), Out.Edge);

		const TSharedPtr<FJsonObject>* Camera = nullptr;
		if (!Root->TryGetObjectField(TEXT("camera"), Camera) || !Camera
			|| !VectorOf(*Camera, TEXT("location"), Out.CameraLocation) || !RotatorOf(*Camera, TEXT("rotation"), Out.CameraRotation))
		{
			return false;
		}
		double Fov = 0.0;
		if (!(*Camera)->TryGetNumberField(TEXT("fov"), Fov) || !Finite(Fov) || Fov < 1.0 || Fov > 179.0
			|| !IntOf(*Camera, TEXT("view"), 0, 7, Out.CameraView))
		{
			return false;
		}
		Out.Fov = static_cast<float>(FMath::Clamp(Fov, 10.0, 170.0));

		const TSharedPtr<FJsonObject>* Look = nullptr;
		if (!Root->TryGetObjectField(TEXT("look"), Look) || !Look
			|| !IntOf(*Look, TEXT("detail"), 0, 4, Out.Detail)
			|| !IntOf(*Look, TEXT("time_of_day"), 0, 4, Out.TimeOfDay)
			|| !IntOf(*Look, TEXT("weather"), 0, 3, Out.Weather)
			|| !IntOf(*Look, TEXT("season"), 0, 3, Out.Season)
			|| !IntOf(*Look, TEXT("liveliness"), 0, 2, Out.Liveliness))
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* Gear = nullptr;
		if (!Root->TryGetObjectField(TEXT("gear"), Gear) || !Gear
			|| !(*Gear)->TryGetStringField(TEXT("bike"), Out.Bike) || Out.Bike.IsEmpty()
			|| !(*Gear)->TryGetStringField(TEXT("kit"), Out.Kit) || Out.Kit.IsEmpty())
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* Window = nullptr;
		if (!Root->TryGetObjectField(TEXT("window"), Window) || !Window
			|| !IntOf(*Window, TEXT("width"), 0, 100000, Out.ResolutionX)
			|| !IntOf(*Window, TEXT("height"), 0, 100000, Out.ResolutionY)
			|| !IntOf(*Window, TEXT("render_scale"), 0, 400, Out.RenderScale)
			|| !IntOf(*Window, TEXT("fps_limit"), 0, 10000, Out.FpsLimit))
		{
			return false;
		}
		return true;
	}
}
