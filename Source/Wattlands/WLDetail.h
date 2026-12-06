#pragma once

#include "CoreMinimal.h"

class UWorld;

// Detail level 0 (Low) to 4 (Maximum). Controls Unreal scalability (shadows, Lumen, view distance, ...)
// and additionally how dense grass and undergrowth stand. Saved in GameUserSettings.ini.
namespace WLDetail
{
	constexpr int32 NumLevels = 5;
	const TCHAR* Name(int32 Level);
	const TCHAR* Description(int32 Level);

	int32 Get();
	// Sets, saves and rebuilds the route decor in World (World may be null)
	void Set(UWorld* World, int32 Level);
	// Rebuilds road and decor of every road in World, e.g. after the liveliness changed (World may be null)
	void Rebuild(UWorld* World);
	// Hardware benchmark (CPU/GPU) and matching level
	void AutoDetect(UWorld* World);
	// Before BeginPlay: auto-detect on first start; -wldetail=N forces a level
	void Init();

	// Ground cover (decor layer with bGroundCover): density factor and view distance in m
	float GroundCoverDensity(int32 Level);
	float GroundCoverCullM(int32 Level);
	// Target frame rate of the level (1280x720 on the reference MacBook, battery and power-saving mode)
	int32 BudgetFps(int32 Level);
}
