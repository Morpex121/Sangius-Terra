using UnrealBuildTool;

public class SPFUELabEditorTarget : TargetRules
{
	public SPFUELabEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("SPFUELab");
	}
}
