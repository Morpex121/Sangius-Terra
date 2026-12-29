using UnrealBuildTool;

public class SangiusAdaptiveRuntimeTestEditorTarget : TargetRules
{
	public SangiusAdaptiveRuntimeTestEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("SangiusAdaptiveRuntimeTest");
	}
}
