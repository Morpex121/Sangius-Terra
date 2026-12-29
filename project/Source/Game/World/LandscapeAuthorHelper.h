#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LandscapeAuthorHelper.generated.h"

class ALandscape;
class UMaterialInterface;
class UTextureRenderTarget2D;

// Gate MOСТ phase A: editor-only authoring of a real ALandscape (heightmap Import
// is LANDSCAPE_API WITH_EDITOR, not a UFUNCTION, so Python cannot call it directly).
// This helper mirrors LandscapeEditorDetailCustomization_NewLandscape: spawn
// ALandscape, create a mandatory edit layer, Import flat height data, register
// target layers. Invoked from monolith run_python; the result is saved to a
// sublevel by the caller. Runtime game code never creates landscape.
UCLASS()
class GAME_API ULandscapeAuthorHelper : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Creates a flat ALandscape of SizeQuads x SizeQuads at the given scale with
	// one edit layer ("Base") and the supplied landscape material. Returns the
	// actor (editor world). nullptr outside editor or on failure.
	UFUNCTION(BlueprintCallable, Category = "World|Landscape", meta = (WorldContext = "WorldContextObject"))
	static ALandscape* CreatePolygonLandscape(UObject* WorldContextObject, int32 SizeQuads, float Scale, UMaterialInterface* Material);

	// DURABLE material-refresh (LOG: black render after Import / MI overrides).
	// Propagates a changed material to ALL consumers: editor UpdateMaterialInstance
	// (PostEditChange + UpdateStaticPermutation) for constant instances, landscape
	// UpdateAllComponentMaterialInstances, and MarkRenderStateDirty on primitives
	// using it. Call after ANY material change (Import, MI override, reimport).
	UFUNCTION(BlueprintCallable, Category = "World|Materials", meta = (WorldContext = "WorldContextObject"))
	static void RefreshMaterialInstances(UObject* WorldContextObject, UMaterialInterface* ChangedMaterial);

	// Prepares a full-grass weightmap: creates LayerInfo + target layer + white RT.
	// Caller imports via Python landscape_import_weightmap_from_render_target
	// (the UFUNCTION is not C++-exported), then RefreshMaterialInstances.
	UFUNCTION(BlueprintCallable, Category = "World|Landscape", meta = (WorldContext = "WorldContextObject"))
	static UTextureRenderTarget2D* PaintLandscapeGrass(UObject* WorldContextObject, ALandscape* Landscape);

	// LOG-48 fix5 (P0-4): paint the base "Grass" weightmap (uniform 255) on an
	// existing landscape so the auto-material shows green lowlands instead of the
	// unpainted black fallback; procedural cliff slope still yields rock. Editor-only.
	static void PaintPolygonGround(ALandscape* Landscape);

	// LOG-48 fix5 (P0-4): one-time saved-map repair. Weightmap allocations whose
	// LayerInfo is null (authoring AddTargetLayer without an LI object) or absent
	// from the material's terrain layer params fail ValidateCombinationMaterial
	// ("invalid layer info" / allocation count) and render black. Dumps state;
	// with bRepair strips those allocations and, for a simple material without
	// layer blend, removes the target layers so flattening cannot recreate them.
	// Returns true when no invalid allocations remain. Editor-only.
	UFUNCTION(BlueprintCallable, Category = "World|Landscape")
	static bool RepairPolygonGroundLayers(ALandscape* Landscape, bool bRepair);

	// AUTO-BLEND REWRITE: assign the custom height/slope/dirt master (no weightmaps)
	// to an existing landscape and force-invalidate combination so lowlands render
	// our grass, slopes rock, dirt transitions. Editor-only authoring, runtime-safe.
	UFUNCTION(BlueprintCallable, Category = "World|Landscape", meta = (WorldContext = "WorldContextObject"))
	static void ApplyAutoBlendToLandscape(UObject* WorldContextObject, ALandscape* Landscape);
};