#pragma once

// Feature 11 (material-visual-4402): C++ editor authoring of the ST visual chain.
// Owner decision 2026-11-24: Python Material.Expressions is protected (blocked),
// so masters + MI_ST_<Id> are authored HERE (WITH_EDITOR) via
// UMaterialEditingLibrary; generate_material_assets.py --author-masters/--visuals
// is orchestration only and calls these UFUNCTIONs. The runtime resolver
// (Data/MaterialVisualResolver.*) is untouched: MI_ST is a refinement over the
// already-green Twinmotion/pack hash-pick fallback chain.
//
// Headless run (orchestrator coordinates, no build/editor running):
//   UnrealEditor-Cmd.exe Game.uproject -run=pythonscript
//     -script=".../Data/generate_material_assets.py --author-masters --visuals"
//     -stdout -FullStdOutLogOutput -unattended -nosplash
// or in-editor console: ST.MaterialVisuals.AuthorMasters / ST.MaterialVisuals.Generate.
//
// Unity-build discipline (AGENTS §3): helpers carry the MatVisAuth prefix in a
// named namespace; no file-scope `using namespace`; enums qualified.

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MaterialVisualAuthor.generated.h"

// UHT emits the class metadata for all targets. Only the methods need editor APIs.

/**
 * Editor-only authoring utility for the Feature 11 visual assets:
 *  - AuthorMasters(): M_ST_Master (opaque) + M_ST_Glass (translucent) under
 *    /Game/SangiusTerra/Materials/Visuals. TEXTURE-FREE parameter graph (decisive
 *    SM6 compile fix): Tint -> BaseColor, Metallic/Roughness scalars,
 *    EmissiveColor*EmissiveStrength -> EmissiveColor (+ Opacity on glass). No
 *    TextureSample nodes, so the sampler-type mismatch class cannot occur. Tint
 *    is the mandatory char/incandescence overlay hook. Idempotent: an existing
 *    texture-free master with the full parameter contract is left untouched; an
 *    old master still carrying texture nodes is rebuilt and resaved.
 *  - GenerateVisuals(): MI_ST_<Id> for every UMaterialData under
 *    /Game/SangiusTerra/Data/Materials (5286). Parent by category (glass set ->
 *    M_ST_Glass, else M_ST_Master). Per-profile derive mirrors the Python
 *    matvis_derive contract: Metallic from PhysicalType/category/elec,
 *    Roughness 0.35+Porosity*0.6 (+hash jitter), Tint category palette + FNV-1a
 *    HSV jitter, MagicOre/MagicAlloy school glow x MagicalConductivity.
 *    BaseColor/Normal come from the hash-picked Twinmotion/pack pool surface
 *    (SAME pick as the resolver: GetCategoryPool + FNV-1a), pack texture sets
 *    supplement, neutral master defaults otherwise. Idempotent: an existing
 *    MI_ST_<Id> with the correct parent is skipped.
 *  - GenerateVisualsForIds(): sample subset (used by the automation test; the
 *    full 5286 run is the headless utility path).
 * Returns: AuthorMasters true on success; GenerateVisuals* the number of
 * created+updated instances (0 when everything was skipped), -1 on failure.
 * A JSON report lands in docs/data/materials-visual-report.json.
 */
UCLASS()
class GAME_API UMaterialVisualAuthor : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
#if WITH_EDITOR
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "SangiusTerra|Materials")
    static bool AuthorMasters();

    UFUNCTION(BlueprintCallable, CallInEditor, Category = "SangiusTerra|Materials")
    static int32 GenerateVisuals();

    UFUNCTION(BlueprintCallable, CallInEditor, Category = "SangiusTerra|Materials")
    static int32 GenerateVisualsForIds(const TArray<FName>& MaterialIds);
#endif // WITH_EDITOR
};

// End of the reflected library.
