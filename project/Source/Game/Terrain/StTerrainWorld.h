#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainScatter.h"
#include "Terrain/StTerrainWaterBridge.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "StTerrainWorld.generated.h"

class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;

namespace StTerrain
{
	struct FIsmLayerData;
}

// GEN-2d: chunked terrain world actor. One PMC per in-disc chunk, ring LOD from
// ClassifyChunk, collision only on Near. Water stays descriptors -> GEN-1b
// FWaterBody list; the SPH core is never touched (no particles, no proxy mesh).
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
UCLASS()
class GAME_API AStTerrainWorld : public AActor
{
	GENERATED_BODY()

public:
	AStTerrainWorld();

	// Heightfield seed; 1337 is the canon default (GEN-1 baseline).
	UPROPERTY(EditAnywhere, Category="Terrain")
	int32 Seed = 1337;

	// Chunk sitting under the actor origin; chunk components are placed relative to it.
	UPROPERTY(EditAnywhere, Category="Terrain")
	FIntPoint CenterChunk = FIntPoint(0, 0);

	// Bounds the candidate grid; ring membership itself is ClassifyChunk's (528 m
	// disc incl. the classifier's 16 m border slack).
	UPROPERTY(EditAnywhere, Category="Terrain")
	float RadiusM = 512.0f;

	// Cells whose floor is below this height carry water descriptors (GEN-1 contract).
	UPROPERTY(EditAnywhere, Category="Terrain")
	float SeaLevelCm = 0.0f;

	// Shoreline sliver cutoff for the GEN-1b bridge; a counted depth is never clamped.
	UPROPERTY(EditAnywhere, Category="Terrain")
	float WaterDepthFloorCm = 0.0f;

	// GEN-2k: cap on chunk rebuilds per UpdateFocus call; the rest waits in a queue.
	UPROPERTY(EditAnywhere, Category="Terrain")
	int32 MaxChunkRebuildsPerCall = 4;

	// GEN-2k: a focus move shorter than this keeps the current rings (hysteresis).
	UPROPERTY(EditAnywhere, Category="Terrain")
	float FocusHysteresisM = 8.0f;

	// PERF-ISM: wall time a single UpdateFocus may spend on chunk ISM rebuilds; the
	// remainder waits in a queue. Half of the 16 ms focus frame budget.
	UPROPERTY(EditAnywhere, Category="Terrain")
	float IsmStepBudgetMs = 8.0f;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// Idempotent: clears the previous build, then rebuilds every in-disc chunk.
	void BuildWorld();

	// GEN-2k: moves the LOD focus. Chunks whose ring changed (grid 16/8/4 and
	// collision on/off) are rebuilt together with their four neighbours so the
	// stitched borders stay welded; at most MaxChunkRebuildsPerCall per call, the
	// remainder drains on later calls. Returns the number of chunks rebuilt.
	int32 UpdateFocus(FVector LocationCm);
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 NumPendingRebuilds() const { return PendingFocusRebuilds.Num(); }
	UFUNCTION(BlueprintPure, Category="Terrain")
	FVector2D GetFocusM() const { return LastFocusM; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 GetTotalFocusRebuilds() const { return TotalFocusRebuilds; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	double GetMaxFocusRebuildMs() const { return MaxFocusRebuildMs; }

	// GEN-2i: loads the water.csv lake and applies it as the water subsystem's
	// single REST body. Missing csv or subsystem = Warning, returns false.
	bool ApplyLakeIfAvailable();

	// GEN-2i: gameplay spawn point: (0, 0) at ZoneHeightM * 100 + 200 cm.
	UFUNCTION(BlueprintPure, Category="Terrain")
	FVector GetSpawnLocationCm() const;

	// Chunk registry numbers (chunks, not components: one component per chunk).
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 NumChunks() const;
	int32 NumByRing(StTerrain::ELodRing Ring) const;

	// Components whose collision is actually enabled (measured, not bookkept).
	// Includes visual Near collision and preserved/physical support colliders.
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 NumCollisionChunks() const;

	// TERRAIN-SUPPORT-1: representation-independent physical support residency.
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 NumSupportChunks() const;
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 NumTotalCollisionChunks() const;
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 GetSupportCollisionVerts() const;
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 NumPhysicallyRequiredSupportChunks() const;
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 GetTotalSupportCreates() const { return TotalSupportCreates; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 GetTotalSupportReleases() const { return TotalSupportReleases; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 GetSupportBudgetConflicts() const { return SupportBudgetConflicts; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	double GetMaxSupportBuildMs() const { return MaxSupportBuildMs; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	double GetMaxSupportUpdateMs() const { return MaxSupportUpdateMs; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 GetMaxObservedCollisionChunks() const { return MaxObservedCollisionChunks; }
	UFUNCTION(BlueprintPure, Category="Terrain")
	double GetOldestPendingAgeSeconds() const;
	UFUNCTION(BlueprintPure, Category="Terrain")
	double GetMaxPendingAgeSeconds() const { return MaxPendingAgeSeconds; }
	UProceduralMeshComponent* GetSupportComponent(FIntPoint Coord) const;
	TArray<FIntPoint> GetSupportChunkCoords() const;

	// Ring-mesh hash stored at build time; 0 when the chunk was not built.
	uint64 GetChunkHash(FIntPoint Coord) const;

	// Sum of mesh vertex counts over every built chunk.
	UFUNCTION(BlueprintPure, Category="Terrain")
	int32 GetTotalVerts() const;

	// Near chunks that produced at least one water descriptor.
	int32 NumWaterChunks() const;
	const TArray<StTerrain::FWaterBody>& GetWaterBodies() const;

	const TMap<FIntPoint, StTerrain::ELodRing>& GetChunkRings() const;
    FVector2D TerrainMeters(const FVector& WorldCm) const;
    FIntPoint RegionAt(const FVector& WorldCm) const;
    bool LandCenter(FIntPoint Coord,FVector& WorldCm,double& HeightM) const;
    bool SampleRegionHeightM(double XM,double YM,double& OutM) const;
	UProceduralMeshComponent* GetChunkComponent(FIntPoint Coord) const;

	// GEN-2g: zone data loaded from docs/data/world; false = GEN-1 noise fallback
	// (Warning at build, never an Error).
	bool HasZoneData() const;

	// Scatter is data only (no ISM, no meshes). Kind is the props.csv kind
	// (tree/grass/reed/rock/boulder); Z of an instance is ZoneHeightM at its point.
	const TArray<StTerrain::FScatterRule>& GetScatterRules() const;
	const TMap<FIntPoint, TArray<StTerrain::FScatterInstance>>& GetScatterByChunk() const;
	int32 NumInstances(const FString& Kind) const;
	bool GetInstanceZM(FIntPoint Coord, int32 Index, double& OutZM) const;
	uint64 GetInstanceHash() const;
	int32 NumScatterInstances() const;

	// Water diagnostics: descriptors built for the whole disc before the
	// dominant-water-zone filter and after it (GEN-1 path has no filter: equal).
	void GetWaterDescriptorCounts(int32& OutRaw, int32& OutFiltered) const;

	// GEN-2j: one PMC section per dominant zone of a triangle centroid. The chunk
	// mesh itself (verts/tris/normals, GetChunkHash) does not change.
	int32 GetChunkSectionCount(FIntPoint Coord) const;
	int32 GetChunkSectionZone(FIntPoint Coord, int32 SectionIndex) const;

	// Zone material_name -> resolved MI (data-driven; count never pinned).
	int32 NumZoneMaterials() const;
	bool HasZoneMaterial(const FString& MaterialName) const;
	UMaterialInterface* GetZoneMaterial(const FString& MaterialName) const;

	// PERF-ISM: one ISM component per (pool, ring, chunk); "layer" == component.
	// Counts are measured on the components, never bookkept.
	int32 NumIsmLayers() const;
	bool GetIsmLayerInfo(int32 Index, FString& OutPool,
		StTerrain::ELodRing& OutRing, int32& OutCount) const;
	UInstancedStaticMeshComponent* GetIsmComponent(int32 Index) const;
	FIntPoint GetIsmChunkCoord(int32 Index) const;
	int32 NumIsmFreeComponents() const;
    TSharedPtr<struct FTerraFirebreak> Firebreak;
	bool SaveForest() const;
    bool IsForestReady() const { return HasActorBegunPlay() && !bForestLoadFailed; }
	bool ActivateTreeOnRay(const FVector& Start, const FVector& End, FHitResult& OutHit);

	// ISM work of the last UpdateFocus call (reset at its start).
	const TArray<FIntPoint>& GetLastIsmRebuiltChunkCoords() const { return LastIsmRebuiltCoords; }
	int32 GetLastIsmAddCalls() const { return LastIsmAddCalls; }
	int32 GetLastIsmAddedInstances() const { return LastIsmAddedInstances; }

private:
	struct FIsmLayerRef
	{
		FString Key;
		FString Pool;
		StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
		FIntPoint Coord = FIntPoint(0, 0);
	};

	void ClearWorld();
	void LoadZoneData();

	void EnqueueFocusRebuilds();
	int32 DrainFocusQueue();
	void RebuildChunkAt(FIntPoint Coord);
	const StTerrain::FZoneHeightCtx* ActiveHeightCtx() const;

	// TERRAIN-SUPPORT-1: bounded support residency derived from real terrain
	// geometry for simulated bodies outside the Near visual collision set.
	void UpdatePhysicalSupport();
	UProceduralMeshComponent* CreateVisualChunkComponent(FIntPoint Coord);
	bool EnsureSupportComponent(FIntPoint Coord);
	void ReleaseSupportComponent(FIntPoint Coord);
	bool VisualChunkCollisionReady(FIntPoint Coord) const;

	// GEN-2j: zone-split sections + material slots for one chunk; scatter refresh
	// for a re-ringed chunk; ISM layer rebuild from the current scatter/ring state.
	void ApplyChunkMesh(UProceduralMeshComponent& Component, const StTerrain::FChunkMesh& Mesh,
		FIntPoint Coord, bool bCollision);
	void RefreshScatterChunk(FIntPoint Coord, StTerrain::ELodRing Ring);

	// PERF-ISM: chunk-local ISM rebuilds, an idle component pool and a bounded
	// queue for work that did not fit into this UpdateFocus call.
	void RebuildIsmLayers();
	void RebuildIsmForChunk(FIntPoint Coord);
	void ReleaseIsmComponent(const FString& Key);
	UInstancedStaticMeshComponent* AcquireIsmComponent(const StTerrain::FIsmLayerData& Layer);
	void DrainPendingIsm();
	void RefreshIsmRefs();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> ChunkComponents;

	TArray<StTerrain::FWaterBody> WaterBodies;

	TMap<FIntPoint, StTerrain::ELodRing> ChunkRings;
	TMap<FIntPoint, uint64> ChunkHashes;
	TMap<FIntPoint, TObjectPtr<UProceduralMeshComponent>> ChunkByCoord;
	int32 TotalVerts = 0;
	int32 WaterChunks = 0;

	// GEN-2k focus state: queue of chunks awaiting a ring rebuild, per-chunk vertex
	// counts for the running total, last focus with hysteresis, rebuild timing stats.
	TArray<FIntPoint> PendingFocusRebuilds;
	TSet<FIntPoint> PendingFocusSet;
	TMap<FIntPoint, double> PendingSinceSeconds;
	TMap<FIntPoint, int32> ChunkVertCounts;
	FVector2D LastFocusM = FVector2D::ZeroVector;
	bool bHasFocus = false;
	int32 TotalFocusRebuilds = 0;
	double MaxFocusRebuildMs = 0.0;
	double MaxPendingAgeSeconds = 0.0;

	// TERRAIN-SUPPORT-1 physical support residency state.
	UPROPERTY(Transient)
	TMap<FIntPoint, TObjectPtr<UProceduralMeshComponent>> SupportByCoord;
	TSet<FIntPoint> RequiredSupportChunks;
	int32 TotalSupportCreates = 0;
	int32 TotalSupportReleases = 0;
	int32 SupportBudgetConflicts = 0;
	int32 SupportSerial = 0;
	int32 VisualSerial = 0;
	double MaxSupportBuildMs = 0.0;
	double MaxSupportUpdateMs = 0.0;
	int32 MaxObservedCollisionChunks = 0;

	// GEN-2g zone data. HeightCtx.Zones points at ZoneStorage (must not be reallocated
	// while HeightCtx is in use).
	bool bZoneDataLoaded = false;
	TArray<StTerrain::FZoneDef> ZoneStorage;
	StTerrain::FZoneHeightCtx HeightCtx;
	TArray<StTerrain::FScatterRule> ScatterRules;
	TMap<FIntPoint, TArray<StTerrain::FScatterInstance>> ScatterByChunk;
	TMap<FIntPoint, TArray<double>> ScatterZMByChunk;
	int32 ScatterTotal = 0;
	int32 WaterDescriptorsRaw = 0;
	int32 WaterDescriptorsFiltered = 0;

	// GEN-2j / PERF-ISM: resolved zone materials (assets, never a pinned count),
	// per-chunk section zone indices, and one ISM component per (pool, ring, chunk).
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInterface>> ZoneMaterials;
	TMap<FIntPoint, TArray<int32>> ChunkSectionZones;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UInstancedStaticMeshComponent>> IsmByKey;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> IsmFreePool;
	TMap<FString, FIsmLayerRef> IsmRefByKey;
	TMap<FIntPoint, TArray<FString>> IsmKeysByChunk;
	// Session-local exclusions survive ring changes and pool reuse.
	TSet<FString> ActivatedTreeIds;
	bool bForestLoadFailed = false;
	bool LoadForest();
	TArray<FIsmLayerRef> IsmLayerRefs;
	bool bIsmRefsDirty = false;

	TArray<FIntPoint> PendingIsmChunks;
	TSet<FIntPoint> PendingIsmSet;
	TArray<FIntPoint> LastIsmRebuiltCoords;
	int32 LastIsmAddCalls = 0;
	int32 LastIsmAddedInstances = 0;
	double IsmStepMs = 0.0;
};
