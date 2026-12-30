#include "WLWorlds.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	FWLWorld BuiltinWorld(const TCHAR* Map, const TCHAR* Name, int32 UnlockLevel, const FLinearColor& Accent, bool bOptionalPack = false)
	{
		FWLWorld World;
		World.Map = Map;
		World.Name = Name;
		World.UnlockLevel = UnlockLevel;
		World.Accent = Accent;
		World.MapPath = FString::Printf(TEXT("/Game/Maps/%s"), Map);
		World.bOptionalPack = bOptionalPack;
		return World;
	}

	TArray<FWLWorld>& Current()
	{
		// 69.4: downloaded worlds join when UWLWorldStore has mounted them (Reload)
		static TArray<FWLWorld> Worlds = WLWorlds::Builtin();
		return Worlds;
	}

	// The id is a mount point (/<Id>/), a folder and the world key on the relay: ASCII letters, digits and _
	// only (a non-ASCII letter comes back decomposed from a macOS folder name and never matches again), and
	// never a root the engine, the game or a plugin already uses — a world mounted at /Game/ would shadow it
	bool ValidId(const FString& Id, FString& Error)
	{
		if (Id.IsEmpty() || Id.Len() > 64)
		{
			Error = TEXT("id empty or longer than 64 characters");
			return false;
		}
		for (const TCHAR C : Id)
		{
			if (C >= 128 || (!FChar::IsAlnum(C) && C != TEXT('_')))
			{
				Error = FString::Printf(TEXT("id \"%s\" is not ASCII letters, digits and _"), *Id);
				return false;
			}
		}
		static const TCHAR* Reserved[] = { TEXT("Game"), TEXT("Engine"), TEXT("Script"), TEXT("Temp"), TEXT("Memory"),
			TEXT("Config"), TEXT("Extra"), TEXT("Wattlands") };
		for (const TCHAR* Name : Reserved)
		{
			if (Id.Equals(Name, ESearchCase::IgnoreCase))
			{
				Error = FString::Printf(TEXT("id \"%s\" is a reserved mount point"), *Id);
				return false;
			}
		}
		// 69.4: UWLWorldStore mounts a world at /<Id>/ on its own content folder; only another root is a clash
		FString Probe;
		const bool bWorldMount = FPackageName::TryConvertLongPackageNameToFilename(FString::Printf(TEXT("/%s/x"), *Id), Probe)
			&& FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Probe), FPaths::ConvertRelativePathToFull(WLWorlds::ContentDir(Id)));
		if (FPackageName::MountPointExists(FString::Printf(TEXT("/%s/"), *Id)) && !bWorldMount)
		{
			Error = FString::Printf(TEXT("id \"%s\" is a mount point that already exists"), *Id);
			return false;
		}
		return true;
	}

	// The engine reads "5" from 5 and 1 from true; a manifest takes only the types it was written with
	bool TypedFields(const FJsonObject& Root)
	{
		for (const TCHAR* Name : { TEXT("id"), TEXT("name"), TEXT("baseRelease"), TEXT("map") })
		{
			if (!Root.HasTypedField<EJson::String>(Name))
			{
				return false;
			}
		}
		return Root.HasTypedField<EJson::Number>(TEXT("version")) && Root.HasTypedField<EJson::Number>(TEXT("unlockLevel"))
			&& Root.HasTypedField<EJson::Array>(TEXT("accent"));
	}
}

const TArray<FWLWorld>& WLWorlds::Builtin()
{
	static const TArray<FWLWorld> Worlds = {
		// 130.6: the base installation is Jungle and City (plus the shared packs); the other eight worlds are
		// optional packs, downloaded in the world page on demand
		BuiltinWorld(TEXT("Jungle"), TEXT("Dschungel"), 1, FLinearColor(0.02f, 0.28f, 0.12f)),
		BuiltinWorld(TEXT("City"), TEXT("Großstadt"), 3, FLinearColor(0.12f, 0.20f, 0.34f)),
		BuiltinWorld(TEXT("Alps"), TEXT("Alpen"), 6, FLinearColor(0.06f, 0.22f, 0.45f), true),
		BuiltinWorld(TEXT("Coast"), TEXT("Küste"), 9, FLinearColor(0.02f, 0.30f, 0.33f), true),
		BuiltinWorld(TEXT("Desert"), TEXT("Wüste"), 12, FLinearColor(0.42f, 0.14f, 0.05f), true),
		BuiltinWorld(TEXT("Ice"), TEXT("Eis"), 15, FLinearColor(0.10f, 0.28f, 0.42f), true),
		BuiltinWorld(TEXT("Neon"), TEXT("Neon"), 18, FLinearColor(0.48f, 0.06f, 0.45f), true),
		BuiltinWorld(TEXT("Station"), TEXT("Raumstation"), 21, FLinearColor(0.06f, 0.28f, 0.55f), true),
		BuiltinWorld(TEXT("Villages"), TEXT("Dörfer"), 24, FLinearColor(0.20f, 0.28f, 0.06f), true),
		// The Sella Ronda left the base with 69.6: Plugins/Worlds/Sella/world.json
		BuiltinWorld(TEXT("Stelvio"), TEXT("Stelvio"), 27, FLinearColor(0.16f, 0.20f, 0.26f), true) };
	return Worlds;
}

bool WLWorlds::ParseManifest(const FString& Json, FWLWorld& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Error = TEXT("no JSON object");
		return false;
	}
	return ParseManifest(*Root, Out, Error);
}

bool WLWorlds::ParseManifest(const FJsonObject& Object, FWLWorld& Out, FString& Error)
{
	const FJsonObject* Root = &Object;
	FWLWorld World;
	World.bDownloadable = true;
	double Version = 0.0, Unlock = 0.0;
	const TArray<TSharedPtr<FJsonValue>>* Accent = nullptr;
	if (!TypedFields(*Root) || !Root->TryGetStringField(TEXT("id"), World.Map) || !Root->TryGetStringField(TEXT("name"), World.Name)
		|| !Root->TryGetNumberField(TEXT("version"), Version) || !Root->TryGetStringField(TEXT("baseRelease"), World.BaseRelease)
		|| !Root->TryGetNumberField(TEXT("unlockLevel"), Unlock) || !Root->TryGetArrayField(TEXT("accent"), Accent)
		|| !Root->TryGetStringField(TEXT("map"), World.MapPath))
	{
		Error = TEXT("a field is missing or of the wrong type (id, name, version, baseRelease, unlockLevel, accent, map)");
		return false;
	}
	if (!ValidId(World.Map, Error))
	{
		return false;
	}
	World.Name.TrimStartAndEndInline();
	if (World.Name.IsEmpty() || World.Name.Len() > 40)
	{
		Error = TEXT("name empty or longer than 40 characters");
		return false;
	}
	if (Version < 1.0 || Version != FMath::FloorToDouble(Version) || Version > 1000000.0)
	{
		Error = TEXT("version is not a whole number from 1");
		return false;
	}
	World.Version = int32(Version);
	if (Unlock < 0.0 || Unlock != FMath::FloorToDouble(Unlock) || Unlock > 1000.0)
	{
		Error = TEXT("unlockLevel is not a whole number from 0");
		return false;
	}
	World.UnlockLevel = int32(Unlock);
	if (World.BaseRelease.IsEmpty())
	{
		Error = TEXT("baseRelease empty");
		return false;
	}
	if (Accent->Num() != 3)
	{
		Error = TEXT("accent needs three numbers");
		return false;
	}
	float Rgb[3];
	for (int32 i = 0; i < 3; ++i)
	{
		double V = -1.0;
		// Written as "inside", so a NaN (the engine's reader accepts one) fails too
		if (!(*Accent)[i].IsValid() || (*Accent)[i]->Type != EJson::Number || !(*Accent)[i]->TryGetNumber(V)
			|| !(V >= 0.0 && V <= 1.0))
		{
			Error = TEXT("accent numbers must lie in 0..1");
			return false;
		}
		Rgb[i] = float(V);
	}
	World.Accent = FLinearColor(Rgb[0], Rgb[1], Rgb[2]);
	// The pak is mounted at /<Id>/ and the map must be the level <Id> inside it: the menu and the relay know
	// a world by the short level name
	const FString Expected = FString::Printf(TEXT("/%s/Maps/%s"), *World.Map, *World.Map);
	if (!World.MapPath.Equals(Expected, ESearchCase::CaseSensitive))
	{
		Error = FString::Printf(TEXT("map must be %s"), *Expected);
		return false;
	}
	Out = MoveTemp(World);
	return true;
}

TArray<FWLWorld> WLWorlds::Merge(const TArray<FWLWorld>& BuiltinWorlds, const TArray<FWLWorld>& Installed)
{
	TMap<FString, FWLWorld> Newest;
	for (const FWLWorld& World : Installed)
	{
		if (BuiltinWorlds.ContainsByPredicate([&](const FWLWorld& B) { return B.Map.Equals(World.Map, ESearchCase::IgnoreCase); }))
		{
			UE_LOG(LogTemp, Warning, TEXT("WL worlds: %s is a built-in world, the download is ignored"), *World.Map);
			continue;
		}
		// Ids compare without case: on macOS two of them would share one folder
		FWLWorld* Known = nullptr;
		for (TPair<FString, FWLWorld>& Pair : Newest)
		{
			if (Pair.Key.Equals(World.Map, ESearchCase::IgnoreCase))
			{
				Known = &Pair.Value;
			}
		}
		if (!Known)
		{
			Newest.Add(World.Map, World);
		}
		else if (World.Version > Known->Version)
		{
			*Known = World;
		}
	}
	TArray<FWLWorld> Extra;
	Newest.GenerateValueArray(Extra);
	Extra.Sort([](const FWLWorld& A, const FWLWorld& B)
	{
		return A.UnlockLevel != B.UnlockLevel ? A.UnlockLevel < B.UnlockLevel : A.Map < B.Map;
	});
	TArray<FWLWorld> All = BuiltinWorlds;
	All.Append(Extra);
	return All;
}

TArray<FWLWorld> WLWorlds::ScanInstalled(const FString& Root)
{
	TArray<FWLWorld> Found;
	TArray<FString> Files;
	const FString Base = FPaths::ConvertRelativePathToFull(Root);
	IFileManager::Get().FindFilesRecursive(Files, *Base, TEXT("world.json"), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		// <Root>/<Id>/<version>/world.json and nothing deeper or shallower
		FString Rel = File;
		if (!FPaths::MakePathRelativeTo(Rel, *(Base / TEXT(""))))
		{
			continue;
		}
		TArray<FString> Parts;
		Rel.ParseIntoArray(Parts, TEXT("/"));
		FString Json;
		FWLWorld World;
		FString Error;
		if (Parts.Num() != 3)
		{
			Error = TEXT("not in <Id>/<version>/world.json");
		}
		else if (!FFileHelper::LoadFileToString(Json, *File))
		{
			Error = TEXT("unreadable");
		}
		else if (ParseManifest(Json, World, Error)
			&& (Parts[0] != World.Map || Parts[1] != FString::FromInt(World.Version)))
		{
			Error = FString::Printf(TEXT("folder %s/%s does not match id %s version %d"), *Parts[0], *Parts[1], *World.Map, World.Version);
		}
		if (!Error.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("WL worlds: %s skipped: %s"), *Rel, *Error);
			continue;
		}
		Found.Add(MoveTemp(World));
	}
	return Found;
}

FString WLWorlds::ContentDir(const FString& Id)
{
	return FPaths::ProjectPluginsDir() / TEXT("Worlds") / Id / TEXT("Content/");
}

#if WITH_EDITOR
TArray<FString> WLWorlds::PluginIds()
{
	TArray<FString> Ids;
	const FString Root = FPaths::ProjectPluginsDir() / TEXT("Worlds");
	IFileManager::Get().FindFiles(Ids, *(Root / TEXT("*")), false, true);
	Ids.RemoveAll([&Root](const FString& Id) { return !FPaths::FileExists(Root / Id / (Id + TEXT(".uplugin"))); });
	Ids.Sort();
	return Ids;
}

TArray<FWLWorld> WLWorlds::PluginWorlds()
{
	TArray<FWLWorld> Worlds;
	for (const FString& Id : PluginIds())
	{
		const FString File = FPaths::ProjectPluginsDir() / TEXT("Worlds") / Id / TEXT("world.json");
		FString Json, Error = TEXT("unreadable");
		FWLWorld World;
		if (!FFileHelper::LoadFileToString(Json, *File) || !ParseManifest(Json, World, Error) || World.Map != Id)
		{
			UE_LOG(LogTemp, Warning, TEXT("WL worlds: %s skipped: %s"), *File, *Error);
		}
		else if (FPaths::FileExists(ContentDir(Id) / TEXT("Maps") / (Id + TEXT(".umap"))))
		{
			Worlds.Add(MoveTemp(World));
		}
	}
	return Worlds;
}
#endif

FString WLWorlds::InstallRoot()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Worlds"));
}

void WLWorlds::Reload(const TArray<FWLWorld>& Mounted)
{
	Current() = Merge(Builtin(), Mounted);
	UE_LOG(LogTemp, Display, TEXT("WL worlds: %d (%d built in)"), Current().Num(), Builtin().Num());
}

FString WLWorlds::ShotPath(const FWLWorld& World)
{
	return World.bDownloadable ? FString::Printf(TEXT("/%s/WorldShot.WorldShot"), *World.Map)
		: FString::Printf(TEXT("/Game/WorldShots/%s.%s"), *World.Map, *World.Map);
}

const TArray<FWLWorld>& WLWorldList()
{
	return Current();
}

const FWLWorld* WLWorldForMap(const FString& Map)
{
	for (const FWLWorld& World : WLWorldList())
	{
		if (Map == World.Map)
		{
			return &World;
		}
	}
	return nullptr;
}
