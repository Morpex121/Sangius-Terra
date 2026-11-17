using UnrealBuildTool;

public class Game : ModuleRules
{
	public Game(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = true;
		PrivateIncludePaths.AddRange(new string[] { "Game" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Chaos", "Niagara", "RenderCore", "D3D12RHI", "PhysicsCore", "GeometryCore", "DynamicMesh", "GeometryFramework", "Json", "JsonUtilities", "GameplayAbilities", "GameplayTags", "GameplayTasks", "AssetRegistry" });
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UMG", "Slate", "SlateCore", "EnhancedInput", "InputCore", "MeshDescription", "StaticMeshDescription", "RHI" });
	}
}
