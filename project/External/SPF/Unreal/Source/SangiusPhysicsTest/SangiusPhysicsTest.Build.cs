using UnrealBuildTool;

public class SangiusPhysicsTest : ModuleRules
{
	public SangiusPhysicsTest(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SangiusPhysicsRuntime" });
	}
}
