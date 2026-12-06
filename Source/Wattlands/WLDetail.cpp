#include "WLDetail.h"
#include "WLBike.h"
#include "WLRoad.h"
#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/CommandLine.h"
#include "Scalability.h"

namespace WLDetail
{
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

	int32 Get()
	{
		const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
		// The render scale (EItem::RenderScale) is a setting of its own and makes the levels "individually
		// adjusted", so take the lowest group rather than GetOverallScalabilityLevel()
		return Settings ? FMath::Clamp(Settings->ScalabilityQuality.GetMinQualityLevel(), 0, NumLevels - 1) : 3;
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
	}

	void Set(UWorld* World, int32 Level)
	{
		UGameUserSettings* Settings = GEngine->GetGameUserSettings();
		// The level preset sets every group including the render scale; the scale is a setting of its own
		// (EItem::RenderScale), so keep the chosen one across the change
		const float RenderScale = Settings->ScalabilityQuality.ResolutionQuality;
		Settings->SetOverallScalabilityLevel(FMath::Clamp(Level, 0, NumLevels - 1));
		Settings->SetResolutionScaleValueEx(RenderScale);
		Settings->ApplySettings(false); // also saves
		Rebuild(World);
	}

	void AutoDetect(UWorld* World)
	{
		UGameUserSettings* Settings = GEngine->GetGameUserSettings();
		// Unlike Set(), the hardware test rates the render scale too: it measures everything, the menu row
		// (EItem::RenderScale) then shows what came out and can be changed from there
		Settings->RunHardwareBenchmark();
		Settings->ApplyHardwareBenchmarkResults();
		// The benchmark rates CPU and GPU separately, so the groups end up on different levels.
		// A uniform level after the weakest part, otherwise the menu shows "individually adjusted".
		const int32 Level = Scalability::GetQualityLevels().GetMinQualityLevel();
		UE_LOG(LogTemp, Display, TEXT("WL detail auto: CPU %.0f GPU %.0f -> %s"),
			Settings->GetLastCPUBenchmarkResult(), Settings->GetLastGPUBenchmarkResult(), Name(Level));
		Set(World, Level);
	}

	void Init()
	{
		int32 Forced = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("wldetail="), Forced))
		{
			Set(nullptr, Forced);
		}
		else if (GEngine->GetGameUserSettings()->GetLastCPUBenchmarkResult() < 0.f)
		{
			AutoDetect(nullptr); // never measured = first start
		}
	}
}
