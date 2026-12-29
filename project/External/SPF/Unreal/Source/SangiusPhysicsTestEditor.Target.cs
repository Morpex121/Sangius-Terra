using UnrealBuildTool;

public class SangiusPhysicsTestEditorTarget : TargetRules
{
	public SangiusPhysicsTestEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("SangiusPhysicsTest");
	}
}
