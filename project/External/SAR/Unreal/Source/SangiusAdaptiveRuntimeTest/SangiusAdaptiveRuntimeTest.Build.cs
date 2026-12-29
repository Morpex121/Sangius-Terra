using UnrealBuildTool;

public class SangiusAdaptiveRuntimeTest : ModuleRules
{
	public SangiusAdaptiveRuntimeTest(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SangiusAdaptiveRuntime" });
	}
}
