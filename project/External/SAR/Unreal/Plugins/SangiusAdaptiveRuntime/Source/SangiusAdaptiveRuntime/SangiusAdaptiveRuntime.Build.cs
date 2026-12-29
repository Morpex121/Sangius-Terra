using System.IO;
using UnrealBuildTool;

public class SangiusAdaptiveRuntime : ModuleRules
{
	public SangiusAdaptiveRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "RenderCore", "RHI" });

		// Build adapter: compile the SAME standalone Core C++17 sources (no copy).
		string CoreRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "../../../../../Core"));
		PrivateIncludePaths.Add(Path.Combine(CoreRoot, "include"));
		PrivateIncludePaths.Add(Path.Combine(CoreRoot, "src"));
		// Core uses std::stod/try-catch in TraceRunner and std containers; enable exceptions in this module only.
		bEnableExceptions = true;
		bUseRTTI = false;

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.Add("dxgi.lib");
		}
	}
}
