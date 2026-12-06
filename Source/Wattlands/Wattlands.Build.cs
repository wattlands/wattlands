using UnrealBuildTool;

public class Wattlands : ModuleRules
{
	public Wattlands(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Sockets", "Networking", "Landscape", "UMG", "Slate", "SlateCore", "AnimationCore", "HTTP", "HTTPServer", "Json" });
		PrivateDependencyModuleNames.AddRange(new string[] { "XmlParser", "RenderCore", "RHI", "AudioMixer" }); // .zwo workouts, thread/GPU times, tone generator (10.3)
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL"); // 69.4: SHA-256 of downloaded world files
		PrivateIncludePaths.Add(ModuleDirectory); // Tests/ and later subfolders find the module's headers
		// The workout library sits next to Content/, which staging does not see; staged loose under
		// ProjectDir()/Workouts, the same place as in the editor (37.1). UBT expands the wildcard only
		// with a fresh makefile, so Scripts/package_mac.sh builds with -NoUBTMakefiles.
		RuntimeDependencies.Add("$(ProjectDir)/Workouts/*.zwo", StagedFileType.NonUFS);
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
