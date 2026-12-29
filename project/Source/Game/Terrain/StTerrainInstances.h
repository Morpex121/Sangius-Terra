#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainScatter.h"
#include "StTerrainInstances.generated.h"

class USceneComponent;
class AActor;
class UStaticMesh;

// GEN-2j: scatter data -> UInstancedStaticMeshComponent layers.
// PERF-ISM: a layer is one (pool, ring, chunk) slice, so every component owns a
// chunk-sized cull box and a focus move rebuilds only the chunks that re-ringed.
// Visual only: NoCollision, no shadows on grass/reed, per-instance cull distance.
// Unity discipline: StTerrainIsm prefix.
namespace StTerrain
{
    constexpr float StTerrainIsmChunkSizeCm = 3200.0f;  // 32 m footprint in every ring
    constexpr float StTerrainIsmGrassCullCm = 8000.0f;  // W3b: 80 m is where the idle frame returns
    constexpr float StTerrainIsmCullMarginCm = 2500.0f; // chunk half-diagonal plus margin
    constexpr float StTerrainIsmNearCullCm = 15000.0f;
    constexpr float StTerrainIsmMidCullCm = 30000.0f;
    constexpr float StTerrainIsmFarCullCm = 60000.0f;

    constexpr int32 StTerrainIsmFreePoolMax = 64; // idle components kept for reuse

    // Cull box Z slack: grass lies on the ground, tree canopies stand above it.
    constexpr float StTerrainIsmBoxZBelowCm = 200.0f;
    constexpr float StTerrainIsmGroundZAboveCm = 400.0f;
    constexpr float StTerrainIsmCanopyZAboveCm = 2500.0f;

    struct FIsmLayerData
    {
        FString Pool;                  // tree | grass | reed | rock | boulder
        ELodRing Ring = ELodRing::Outside;
        FIntPoint Coord = FIntPoint(0, 0);
        FVector OriginCm = FVector::ZeroVector; // chunk origin, actor-relative
        FBox LocalBox = FBox(ForceInit);        // chunk cull box in component space
        TArray<FTransform> Transforms;          // component-local instance transforms
    };

    // props.csv kind -> mesh pool; empty string = not instanced (goes to Other).
    FString StTerrainIsmPoolForKind(const FString& Kind);

    // Tree/grass/reed: Near + Mid (Far is the impostor layer); rock/boulder: all.
    bool StTerrainIsmPoolAllowedInRing(const FString& Pool, ELodRing Ring);

    // Content mesh picked per pool (one mesh per pool, data-driven by pool name).
    const TCHAR* StTerrainIsmMeshPath(const FString& Pool);

    // Grass and reed are cheap ground cover: no shadow, close cull distance.
    bool StTerrainIsmPoolCastsShadow(const FString& Pool);

    // Ring cull table (trees/rocks); grass and reed use StTerrainIsmGrassCullCm.
    float StTerrainIsmCullDistanceCm(ELodRing Ring);
    float StTerrainIsmInstanceCullCm(const FString& Pool, ELodRing Ring);
    float StTerrainIsmComponentCullCm(const FString& Pool, ELodRing Ring);

    // One chunk's instances bucketed by pool in the fixed pool order (tree, grass,
    // reed, rock, boulder). Zs is parallel to Instances (ZoneHeightM per instance).
    void StTerrainIsmBuildChunkLayers(FIntPoint Coord, ELodRing Ring,
        const TArray<FScatterInstance>& Instances, const TArray<double>* Zs,
        const TArray<FScatterRule>& Rules, FIntPoint CenterChunk,
        TArray<FIsmLayerData>& OutLayers, double Growth=-1., double Wet=-1., double Wood=-1., double Ore=-1.);

    FString StTerrainIsmLayerKey(const FIsmLayerData& Layer);

    // GEN-2o: mesh for a pool+ring. Tree/grass resolve to the runtime style mesh
    // (GEN-2n core via StTerrainStyleMeshAsset); when that build fails the content
    // mesh is used with a Warning (never an Error). Reed/rock/boulder keep the
    // content meshes. nullptr = neither mesh is available.
    UStaticMesh* StTerrainIsmResolveMesh(const FString& Pool, ELodRing Ring);

    // Style-build fallbacks taken so far (StyleWireFallback reads this).
    int32 StTerrainIsmStyleFallbackCount();
    void StTerrainIsmResetStyleFallbackCount();

    // Creates (but does not fill) a component: static mesh by pool, NoCollision,
    // per-instance cull distance, shadow policy. Returns nullptr when the mesh asset
    // is missing.
    UInstancedStaticMeshComponent* StTerrainIsmCreateComponent(AActor& Owner,
        USceneComponent& Root, const FIsmLayerData& Layer);

    // Re-points a (possibly pooled) component at a chunk/ring and refreshes its cull.
    void StTerrainIsmApplyPlacement(UInstancedStaticMeshComponent& Component,
        const FIsmLayerData& Layer);
}

// Bounds come from the chunk, never from the instance union: a per-chunk component
// must cull as one chunk-sized box, and the union recompute on every AddInstances is
// avoidable work.
UCLASS()
class GAME_API UStTerrainIsmChunkComponent : public UInstancedStaticMeshComponent
{
    GENERATED_BODY()

public:
    FBox LocalBox = FBox(ForceInit);
    FString Pool; // mesh pool this component was created for; fixed for its lifetime

    virtual FBoxSphereBounds CalcBounds(const FTransform& BoundTransform) const override;
};
