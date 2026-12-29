using UnrealBuildTool;

public class SangiusPhysicsEditor : ModuleRules
{
	public SangiusPhysicsEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "SangiusPhysicsRuntime" });
	}
}
