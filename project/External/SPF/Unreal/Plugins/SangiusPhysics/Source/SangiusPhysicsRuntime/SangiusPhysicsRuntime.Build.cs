using UnrealBuildTool;
using System.IO;

public class SangiusPhysicsRuntime : ModuleRules
{
	public SangiusPhysicsRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		// Generated exact-byte staging of canonical SPF Core thermal sources.
		// Tools/sync_spf_core_to_ue.py --write creates it; --check fails on drift before build.
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private", "SangiusCoreStaging", "include"));
		PrivateDefinitions.Add("SPF_UE_THERMAL_STAGED_CORE=1");
	}
}
