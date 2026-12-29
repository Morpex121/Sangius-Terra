using UnrealBuildTool;

public class Game : ModuleRules
{
	public Game(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = true;
		PrivateIncludePaths.AddRange(new string[] { "Game" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Chaos", "Niagara", "RenderCore", "D3D12RHI", "PhysicsCore", "GeometryCore", "DynamicMesh", "GeometryFramework", "Json", "JsonUtilities", "GameplayAbilities", "GameplayTags", "GameplayTasks", "AssetRegistry", "GeometryCollectionEngine", "FractureEngine", "DataflowCore" });
		// Feature 22: real fluid sim. WaterAdvanced (experimental) hosts UShallowWaterSubsystem
		// (shallow-water GPU grid + RegisterImpact); Water provides AWaterBody/AWaterZone;
		// NiagaraFluids provides the Grid2D sim content. DeveloperSettings/Landscape are
		// include-path deps of the WaterAdvanced public headers.
		// Foliage: LandscapeEdit.h (FLandscapeEditDataInterface weightmap paint,
		// LOG-48 fix5) includes InstancedFoliageActor.h from the Foliage module.
		PrivateDependencyModuleNames.AddRange(new string[] { "Water", "WaterAdvanced", "NiagaraFluids", "DeveloperSettings", "Landscape", "Foliage", "ProceduralMeshComponent" });
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UMG", "Slate", "SlateCore", "EnhancedInput", "InputCore", "MeshDescription", "StaticMeshDescription", "RHI" });
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("GeometryCollectionEditor");
			// Feature 11: C++ material authoring (Materials/MaterialVisualAuthor.*)
			// uses UMaterialEditingLibrary (MaterialEditor module, editor-only).
			PrivateDependencyModuleNames.Add("MaterialEditor");
		}
	}
}
