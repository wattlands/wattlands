using UnrealBuildTool;

public class Wattlands : ModuleRules
{
	public Wattlands(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Sockets", "Networking", "Landscape", "UMG", "Slate", "SlateCore", "AnimationCore", "HTTP", "HTTPServer", "Json" });
		// 104.14b: FLandscapeEditDataInterface writes the beach weightmaps (LandscapeEdit.h), editor only like
		// BakeLandscape; that header includes InstancedFoliageActor.h, so Foliage comes with it
		if (Target.bBuildEditor)
		{
			PublicDependencyModuleNames.Add("Foliage");
		}
		PrivateDependencyModuleNames.AddRange(new string[] { "XmlParser", "RenderCore", "RHI", "AudioMixer", "MeshDescription", "StaticMeshDescription" }); // 107.3 grass tuft, .zwo workouts, thread/GPU times, tone generator (10.3)
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL"); // 69.4: SHA-256 of downloaded world files
		PrivateIncludePaths.Add(ModuleDirectory); // Tests/ and later subfolders find the module's headers
		// The workout library sits next to Content/, which staging does not see; staged loose under
		// ProjectDir()/Workouts, the same place as in the editor (37.1). UBT expands the wildcard only
		// with a fresh makefile, so Scripts/package_mac.sh builds with -NoUBTMakefiles.
		RuntimeDependencies.Add("$(ProjectDir)/Workouts/*.zwo", StagedFileType.NonUFS);
		// 127.3: the Coast reads its road network at runtime (AWLRoad::LoadNetworkFile); without it the app rode a
		// fallback lap. Scripts/world_package.py check-base fails when it is not staged
		RuntimeDependencies.Add("$(ProjectDir)/Scripts/coast_network.json", StagedFileType.NonUFS);
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicFrameworks.Add("CoreBluetooth"); // used only by Mac/WLBleMac.mm (UBT does not know PrivateFrameworks here)
			PublicFrameworks.Add("Security");     // keychain for the Strava credentials (Mac/WLKeychain.mm)
			PublicFrameworks.Add("IOUSBHost");    // 83.1: the ANT+ USB stick (Mac/WLAntMac.mm)
			PublicFrameworks.Add("IOKit");
		}
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// WinRT for Windows/WLBleWin.cpp (12.8); UBT links no WinRT import library on its own
			PublicSystemLibraries.Add("WindowsApp.lib");
		}
	}
}
