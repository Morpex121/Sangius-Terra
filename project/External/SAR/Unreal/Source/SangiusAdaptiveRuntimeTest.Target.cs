using UnrealBuildTool;

public class SangiusAdaptiveRuntimeTestTarget : TargetRules
{
	public SangiusAdaptiveRuntimeTestTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("SangiusAdaptiveRuntimeTest");
	}
}
