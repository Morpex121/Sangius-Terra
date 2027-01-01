using UnrealBuildTool;

public class Game : ModuleRules
{
	public Game(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = true;
        // FLedger rejects fast math. Packaged clients need the same finite
        // checks and error-free subtraction as the editor simulation.
        FPSemantics = FPSemanticsMode.Precise;
        if (Target.Type == TargetType.Game)
        {
            // R3 packaging passes a verified git revision and a unique invocation ID.
            // A changing file invalidates the cached UBT rules even on an incremental package.
            string StampFile = System.IO.Path.Combine(ModuleDirectory, "..", "..", "Intermediate", "TerraPackageStamp.txt");
            ExternalDependencies.Add(StampFile);
            string R3 = System.IO.File.Exists(StampFile) ? System.IO.File.ReadAllText(StampFile).Trim() : "";
            if (R3.Length > 0)
            {
                if (!System.Text.RegularExpressions.Regex.IsMatch(R3, "^[0-9a-f]{40}-[0-9]{14}$"))
                    throw new BuildException("Invalid TERRA_R3_STAMP");
                PrivateDefinitions.Add("TERRA_R3_STAMP=\"" + R3 + "\"");
            }
            // Terrain and lab use FPaths::ProjectDir() / "docs/data" at runtime.
            RuntimeDependencies.Add("$(ProjectDir)/docs/data/materials.csv", StagedFileType.UFS);
            RuntimeDependencies.Add("$(ProjectDir)/docs/data/world/*.csv", StagedFileType.UFS);
            // WMS validates these exact plan bytes before allowing the world to tick.
            foreach (string Recipe in new[] { "metal_lab", "mixed_lab" })
                RuntimeDependencies.Add("$(ProjectDir)/docs/TERRALAB-CENTRAL-INTEGRATION-1/ADDITIVE/" + Recipe + ".plan.json", StagedFileType.UFS);
        }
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
