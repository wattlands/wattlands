using UnrealBuildTool;
using System.Collections.Generic;

public class WattlandsEditorTarget : TargetRules
{
	public WattlandsEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Wattlands");
	}
}
