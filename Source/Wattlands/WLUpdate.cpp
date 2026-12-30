#include "WLUpdate.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// The dotted numbers of a version; false for anything that is not one to four groups of 1 to 4 digits
	bool VersionParts(const FString& Text, TArray<int32>& Parts)
	{
		Parts.Reset();
		if (Text.IsEmpty() || Text.Len() > 23)
		{
			return false;
		}
		TArray<FString> Groups;
		Text.ParseIntoArray(Groups, TEXT("."), false);
		if (Groups.Num() < 1 || Groups.Num() > 4)
		{
			return false;
		}
		for (const FString& Group : Groups)
		{
			if (Group.IsEmpty() || Group.Len() > 4)
			{
				return false;
			}
			for (const TCHAR C : Group)
			{
				if (C < '0' || C > '9')
				{
					return false;
				}
			}
			Parts.Add(FCString::Atoi(*Group));
		}
		return true;
	}
}

bool WLUpdate::IsVersion(const FString& Text)
{
	TArray<int32> Parts;
	return VersionParts(Text, Parts);
}

bool WLUpdate::IsNewer(const FString& Latest, const FString& Current)
{
	TArray<int32> A;
	TArray<int32> B;
	if (!VersionParts(Latest, A) || !VersionParts(Current, B))
	{
		return false;
	}
	const int32 Num = FMath::Max(A.Num(), B.Num());
	for (int32 i = 0; i < Num; ++i)
	{
		const int32 Left = i < A.Num() ? A[i] : 0;
		const int32 Right = i < B.Num() ? B[i] : 0;
		if (Left != Right)
		{
			return Left > Right;
		}
	}
	return false;
}

bool WLUpdate::IsInstallId(const FString& Text)
{
	if (Text.Len() != 36)
	{
		return false;
	}
	for (int32 i = 0; i < 36; ++i)
	{
		const TCHAR C = Text[i];
		if (i == 8 || i == 13 || i == 18 || i == 23)
		{
			if (C != '-')
			{
				return false;
			}
		}
		else if (!((C >= '0' && C <= '9') || (C >= 'a' && C <= 'f')))
		{
			return false;
		}
	}
	return true;
}

bool WLUpdate::Parse(const FString& Json, FInfo& Out, const FString& Os)
{
	Out = FInfo();
	if (Json.Len() > 16384)
	{
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return false;
	}
	// Only real JSON strings count (TryGetStringField would turn the number 1.4 into "1.4")
	const TSharedPtr<FJsonValue> VersionValue = Root->TryGetField(TEXT("version"));
	const TSharedPtr<FJsonValue> UrlValue = Root->TryGetField(Os == TEXT("win") ? TEXT("win") : TEXT("mac"));
	if (!VersionValue.IsValid() || VersionValue->Type != EJson::String || !IsVersion(VersionValue->AsString()))
	{
		return false;
	}
	Out.Version = VersionValue->AsString();
	if (!UrlValue.IsValid() || UrlValue->Type != EJson::String || !UrlValue->AsString().StartsWith(TEXT("https://"), ESearchCase::CaseSensitive))
	{
		Out = FInfo();
		return false;
	}
	Out.Url = UrlValue->AsString();
	return true;
}

WLUpdate::FResult& WLUpdate::Result()
{
	static FResult Last;
	return Last;
}

FString WLUpdate::VersionUrl(const FString& Base)
{
	return Base + TEXT("/api/version.json");
}

FString WLUpdate::StartUrl(const FString& Base, const FString& InstallId, const FString& Version, const FString& Os)
{
	if (!IsInstallId(InstallId))
	{
		return VersionUrl(Base);
	}
	return FString::Printf(TEXT("%s/api/start.php?id=%s&ver=%s&os=%s"), *Base,
		*FGenericPlatformHttp::UrlEncode(InstallId), *FGenericPlatformHttp::UrlEncode(Version), *FGenericPlatformHttp::UrlEncode(Os));
}

FString WLUpdate::PlatformName()
{
#if PLATFORM_MAC
	return TEXT("mac");
#elif PLATFORM_WINDOWS
	return TEXT("win");
#elif PLATFORM_LINUX
	return TEXT("linux");
#else
	return TEXT("other");
#endif
}

FString WLUpdate::DefaultBase()
{
	return TEXT("https://wattlands.fun");
}
