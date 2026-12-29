using UnrealBuildTool;
using System.IO;

public class SPFUELab : ModuleRules
{
	public SPFUELab(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "ProceduralMeshComponent" });
		// Staged canonical SPF C++17 matter-separation core (exact-byte copy; manifest checked by script).
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private", "SangiusCoreStaging", "include"));
		PrivateDefinitions.Add("SPF_UE_LAB_STAGED_CORE=1");
		// Canonical core uses exceptions internally; test-only module enables them explicitly.
		bEnableExceptions = true;
	}
}
