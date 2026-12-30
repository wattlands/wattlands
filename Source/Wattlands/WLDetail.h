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

	// The applied level: engine scalability and the world's decor. Everything outside the settings row reads this
	int32 Get();
	// 106.18: the level the settings row shows: the pending menu choice if there is one, else the applied level
	int32 GetShown();
	// Sets, saves and rebuilds the detail decor in World (World may be null); bSave false keeps the profile's
	// setting as it was (106.5: the problem view applies a level for the session only); bRebuildDetail false
	// leaves the decor to a full Rebuild that follows
	void Set(UWorld* World, int32 Level, bool bSave = true, bool bRebuildDetail = true);
	// 106.18: a level chosen in the pause menu: the row shows it at once (GetShown), the scalability and the
	// road's detail decor follow once, in FlushDeferred when the menu closes (applying a lower level costs the
	// engine over three seconds per call, and the old code rebuilt the whole road on every arrow step)
	void Step(UWorld* World, int32 Level);
	void FlushDeferred(UWorld* World);
	// 106.18: applies and saves a pending menu level without rebuilding any world: before quitting or switching
	// maps, where the next world builds with the applied level anyway
	void CommitDeferred();
	// 106.18: drops a pending level or deferred rebuild (end of world, PIE)
	void CancelDeferred();
	// Rebuilds road and decor of every road in World, e.g. after the liveliness changed (World may be null)
	void Rebuild(UWorld* World);
	// 106.18: rebuilds only what depends on the detail level (road wear, ground cover, bike materials)
	void RebuildDetail(UWorld* World);
	// Hardware benchmark (CPU/GPU) and matching level; a graphics card without SM6 gets the lowest level untested
	void AutoDetect(UWorld* World);
	// 116.5: what the start does about the hardware test. An old graphics card can hang in it until Windows resets
	// the driver and the game dies, on every start again, because no result was ever saved. So the test leaves
	// "running" in the ini while it runs; found at the next start, that means it never came back
	enum class EStartTest : uint8 { Keep, Test, Lowest };
	inline EStartTest StartTest(bool bMeasured, const FString& State)
	{
		if (State == TEXT("running"))
		{
			return EStartTest::Lowest;
		}
		return bMeasured || State == TEXT("skipped") ? EStartTest::Keep : EStartTest::Test;
	}
	// Before BeginPlay: auto-detect on first start; -wldetail=N forces a level
	void Init();

	// Ground cover (decor layer with bGroundCover): density factor and view distance in m
	float GroundCoverDensity(int32 Level);
	float GroundCoverCullM(int32 Level);
	// Target frame rate of the level (1280x720 on the reference MacBook, battery and power saving mode)
	int32 BudgetFps(int32 Level);
}
