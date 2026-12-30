#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "Misc/PackageName.h"
#include "WLWorlds.h"
#elif PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

// 69.6: an editor build runs on the loose files, so a download world has no pak to mount there. Its plugin folder
// (Plugins/Worlds/<Id>/, switched off in the project) becomes /<Id>/ for game runs, editor scripts and the editor
// alike. The cook must not see it: package_world.sh switches the plugin on for that, and the base goes without.
class FWattlandsModule : public FDefaultGameModuleImpl
{
#if WITH_EDITOR
	virtual void StartupModule() override
	{
		if (IsRunningCookCommandlet())
		{
			return;
		}
		for (const FString& Id : WLWorlds::PluginIds())
		{
			if (!FPackageName::MountPointExists(FString::Printf(TEXT("/%s/"), *Id)))
			{
				FPackageName::RegisterMountPoint(FString::Printf(TEXT("/%s/"), *Id), WLWorlds::ContentDir(Id));
			}
		}
	}
#elif PLATFORM_WINDOWS
	virtual void StartupModule() override
	{
		// 116.5: AppMutex of Scripts/windows_installer.iss: the installer sees that the game runs. Windows closes it at exit
		::CreateMutexW(nullptr, false, TEXT("WattlandsRunning"));
	}
#endif
};

IMPLEMENT_PRIMARY_GAME_MODULE(FWattlandsModule, Wattlands, "Wattlands");
