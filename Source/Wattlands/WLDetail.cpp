#include "WLDetail.h"
#include "WLBike.h"
#include "WLRoad.h"
#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "RHIGlobals.h"
#include "Scalability.h"

namespace WLDetail
{
	// 106.18: a level picked in the pause menu that is not applied yet, and the world whose road decor is
	// behind the applied scalability (the menu steps through levels at once, FlushDeferred applies them once)
	static int32 PendingLevel = INDEX_NONE;
	static TWeakObjectPtr<UWorld> DeferredWorld;

	const TCHAR* Name(int32 Level)
	{
		static const TCHAR* Names[NumLevels] = { TEXT("Niedrig"), TEXT("Mittel"), TEXT("Hoch"), TEXT("Episch"), TEXT("Maximum") };
		return Names[FMath::Clamp(Level, 0, NumLevels - 1)];
	}

	const TCHAR* Description(int32 Level)
	{
		static const TCHAR* Texts[NumLevels] = {
			TEXT("Schwache Grafik: wenig Bewuchs, einfache Schatten, kein Lumen"),
			TEXT("Laptop: halber Bewuchs, mittlere Schatten"),
			TEXT("Lumen-Licht, dichter Bewuchs"),
			TEXT("Volle Dichte, weite Sicht, Lumen hoch"),
			TEXT("Kino-Qualität: dichtester Bewuchs, höchste Lumen- und Schattenstufe"),
		};
		return Texts[FMath::Clamp(Level, 0, NumLevels - 1)];
	}

	float GroundCoverDensity(int32 Level)
	{
		static const float Density[NumLevels] = { 0.25f, 0.45f, 0.7f, 1.f, 1.6f };
		return Density[FMath::Clamp(Level, 0, NumLevels - 1)];
	}

	float GroundCoverCullM(int32 Level)
	{
		static const float Cull[NumLevels] = { 60.f, 100.f, 180.f, 300.f, 500.f };
		return Cull[FMath::Clamp(Level, 0, NumLevels - 1)];
	}

	// Target frame rate per level (MacBook, 1280x720, battery and power-saving mode; measured in 12.2)
	int32 BudgetFps(int32 Level)
	{
		static const int32 Fps[NumLevels] = { 60, 45, 30, 24, 15 };
		return Fps[FMath::Clamp(Level, 0, NumLevels - 1)];
	}

	// The level the game settings really have, without a pending menu choice
	static int32 GetApplied()
	{
		const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
		// The render scale (EItem::RenderScale) is a setting of its own and makes the levels "individually
		// adjusted", so take the lowest group rather than GetOverallScalabilityLevel()
		return Settings ? FMath::Clamp(Settings->ScalabilityQuality.GetMinQualityLevel(), 0, NumLevels - 1) : 3;
	}

	int32 Get()
	{
		return GetApplied();
	}

	int32 GetShown()
	{
		return PendingLevel >= 0 ? PendingLevel : GetApplied();
	}

	// Writes a uniform level into the game settings, keeping the render scale (a setting of its own); the level
	// preset sets every group including the render scale
	static void ConfigureLevel(int32 Level, float RenderScale)
	{
		UGameUserSettings* Settings = GEngine->GetGameUserSettings();
		Settings->SetOverallScalabilityLevel(FMath::Clamp(Level, 0, NumLevels - 1));
		Settings->SetResolutionScaleValueEx(RenderScale);
	}

	// Applies the level in the settings (saves to the ini when bSave)
	static void ApplyLevel(int32 Level, bool bSave)
	{
		UGameUserSettings* Settings = GEngine->GetGameUserSettings();
		const float RenderScale = Settings->ScalabilityQuality.ResolutionQuality;
		ConfigureLevel(Level, RenderScale);
		if (bSave)
		{
			Settings->ApplySettings(false); // also saves
		}
		else
		{
			Settings->ApplyNonResolutionSettings(); // applies without writing the ini
		}
	}

	void Rebuild(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		for (TActorIterator<AWLRoad> It(World); It; ++It)
		{
			It->Build();
		}
		// 47.1: the bikes take M_Bike only from level 3 on, so a change in the pause menu has to rebuild
		// their materials as well
		for (TActorIterator<AWLBike> It(World); It; ++It)
		{
			It->ReloadBikeMeshes();
		}
		// a full build takes the applied level, so a deferred decor rebuild is covered by it
		DeferredWorld.Reset();
	}

	// 106.18: the detail level only changes the road wear ribbons (from level High) and the ground cover
	// density and view distance; rebuilding the whole road for that took 35 s on Coast per step
	void RebuildDetail(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		for (TActorIterator<AWLRoad> It(World); It; ++It)
		{
			It->RebuildDetail();
		}
		for (TActorIterator<AWLBike> It(World); It; ++It)
		{
			It->ReloadBikeMeshes();
		}
	}

	void Set(UWorld* World, int32 Level, bool bSave, bool bRebuildDetail)
	{
		const int32 Before = GetApplied();
		PendingLevel = INDEX_NONE;
		DeferredWorld.Reset();
		ApplyLevel(Level, bSave);
		// 106.17: the road scatter is the slow part of a rebuild; setting the level it already has changes
		// nothing to rebuild (e.g. restoring a problem report at the same detail level)
		if (bRebuildDetail && GetApplied() != Before)
		{
			RebuildDetail(World);
		}
	}

	void Step(UWorld* World, int32 Level)
	{
		PendingLevel = FMath::Clamp(Level, 0, NumLevels - 1);
		if (World)
		{
			DeferredWorld = World;
		}
	}

	void FlushDeferred(UWorld* World)
	{
		const int32 Level = PendingLevel;
		UWorld* Pending = DeferredWorld.Get();
		UWorld* Target = World ? World : Pending;
		PendingLevel = INDEX_NONE;
		DeferredWorld.Reset();
		if (Level >= 0 && Level != GetApplied())
		{
			ApplyLevel(Level, true);
			RebuildDetail(Target);
		}
		else if (Pending)
		{
			// scalability was applied earlier (the hardware test); only the road decor is behind
			RebuildDetail(Target);
		}
	}

	void CommitDeferred()
	{
		const int32 Level = PendingLevel;
		PendingLevel = INDEX_NONE;
		DeferredWorld.Reset();
		if (Level >= 0 && Level != GetApplied())
		{
			ApplyLevel(Level, true);
		}
	}

	void CancelDeferred()
	{
		PendingLevel = INDEX_NONE;
		DeferredWorld.Reset();
	}

	// 116.5: "running" while the hardware test runs, "skipped" after a start without it, "done" after a result.
	// Written to disk at once: the point is to survive the crash
	static void SaveTestState(const TCHAR* State)
	{
		GConfig->SetString(TEXT("Wattlands.Detail"), TEXT("HardwareTest"), State, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	static FString LoadTestState()
	{
		FString State;
		GConfig->GetString(TEXT("Wattlands.Detail"), TEXT("HardwareTest"), State, GGameUserSettingsIni);
		return State;
	}

	// The lowest level at half render scale, without the test
	// ponytail: "skipped" stays, also after a new graphics card or one start with -d3d11; "Graphics" in the
	// settings (Enter) runs the test then. Store the adapter name with it if that ever confuses someone
	static void ApplyLowest()
	{
		UE_LOG(LogTemp, Display, TEXT("WL detail auto: hardware test skipped -> %s"), Name(0));
		ConfigureLevel(0, 50.f);
		GEngine->GetGameUserSettings()->ApplySettings(false);
		SaveTestState(TEXT("skipped"));
	}

	void AutoDetect(UWorld* World)
	{
		UGameUserSettings* Settings = GEngine->GetGameUserSettings();
		// 106.17: the benchmark overwrites the scalability settings itself, so remember the level the road
		// was built with before the test and rebuild its detail decor afterwards when it differs
		const int32 Before = GetApplied();
		PendingLevel = INDEX_NONE;
		DeferredWorld.Reset();
		// Unlike a menu step, the hardware test rates the render scale too: it measures everything, the menu row
		// (EItem::RenderScale) then shows what came out and can be changed from there
		if (GMaxRHIFeatureLevel < ERHIFeatureLevel::SM6)
		{
			if (LoadTestState() != TEXT("skipped")) // else Enter in the menu would undo a level picked by hand
			{
				ApplyLowest();
			}
		}
		else
		{
			SaveTestState(TEXT("running"));
			Settings->RunHardwareBenchmark();
			Settings->ApplyHardwareBenchmarkResults();
			// The benchmark rates CPU and GPU separately, so the groups end up on different levels.
			// A uniform level after the weakest part, otherwise the menu shows "individually adjusted".
			const int32 Level = Scalability::GetQualityLevels().GetMinQualityLevel();
			UE_LOG(LogTemp, Display, TEXT("WL detail auto: CPU %.0f GPU %.0f -> %s"),
				Settings->GetLastCPUBenchmarkResult(), Settings->GetLastGPUBenchmarkResult(), Name(Level));
			// Saved at once, like a menu choice; the road decor follows when the menu closes (106.18)
			ConfigureLevel(Level, Settings->ScalabilityQuality.ResolutionQuality);
			Settings->ApplySettings(false);
			SaveTestState(TEXT("done"));
		}
		if (World && GetApplied() != Before)
		{
			DeferredWorld = World;
		}
	}

	void Init()
	{
		PendingLevel = INDEX_NONE;
		DeferredWorld.Reset();
		int32 Forced = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("wldetail="), Forced))
		{
			Set(nullptr, Forced);
			if (LoadTestState() == TEXT("running"))
			{
				SaveTestState(TEXT("skipped")); // the next plain start keeps this level
			}
		}
		else
		{
			switch (StartTest(GEngine->GetGameUserSettings()->GetLastCPUBenchmarkResult() >= 0.f, LoadTestState()))
			{
			case EStartTest::Test: AutoDetect(nullptr); break; // never measured = first start
			case EStartTest::Lowest: ApplyLowest(); break;     // the last test killed the game
			default: break;
			}
		}
	}
}
