using UnrealBuildTool;

public class SangiusPhysicsTestTarget : TargetRules
{
	public SangiusPhysicsTestTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("SangiusPhysicsTest");
	}
}
