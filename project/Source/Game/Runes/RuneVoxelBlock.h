// P5b — MINIMAL VOXEL PROTOTYPE (runtime C++, engine means only).
//
// Design intent (Plane.txt "Voxel destructibility"): a destructible block that
// shatters into voxel debris when a rune chain fractures it. Project constraints
// (parent directive 2026-09-24): no plugins (Voxel Plugin forbidden), no new
// project assets (Chaos Geometry Collections live in Content/Collections and
// would need asset creation — forbidden). Therefore this prototype is built
// entirely from ENGINE content loaded at runtime (read-only load of
// /Engine/BasicShapes/Cube) and runtime C++.
//
// Architecture:
//   * Root "SolidMesh": one 100 cm engine cube (the intact block).
//   * 27 "Cell" components: a 3x3x3 grid of 30 cm cubes (the voxels), hidden and
//     collision-disabled while the block is intact.
//   * Opt-in Step 3B physics: URunePhysicsComponent::AddToActor (Stone, dry) —
//     the documented public runtime factory. Fracture semantics stay exactly the
//     production ones (thermal shock > profile threshold).
//   * No UHealthComponent on purpose: the production ApplyThermalShock then takes
//     the destructible-prop branch — SetActorHiddenInGame(true) + "FRACTURED:"
//     log. The hidden flag IS the synchronous fracture signal.
//   * UpdateVoxelReaction() (production tick body; Tick calls it every frame in a
//     ticking world) detects the hidden/fracture state and scatters: un-hides the
//     actor, hides the solid mesh, turns the 27 cells into simulating physics
//     debris with radial velocity-change impulses.
//
// No existing file is modified; no assets are written; engine content is loaded
// read-only. Verified by Game.Runes.P5b_VoxelPrototype.FractureScatter.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FieldState.h"
#include "RunePhysicsTypes.h"
#include "RuneVoxelBlock.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class URunePhysicsComponent;

/** Minimal voxel-destructible block: solid cube that shatters into 27 physics
 * voxel cells when a rune cast's thermal shock fractures it (Step 3B path). */
UCLASS(Blueprintable)
class GAME_API ARuneVoxelBlock : public AActor
{
	GENERATED_BODY()

public:
	ARuneVoxelBlock();

	/** Grid edge per axis. 3x3x3 = 27 voxel cells. */
	static constexpr int32 GridEdge = 3;
	/** Total voxel cell count. */
	static constexpr int32 CellCount = GridEdge * GridEdge * GridEdge;
	/** World size of the intact solid cube, cm. */
	static constexpr float SolidSizeCm = 100.0f;
	/** World size of one voxel cell, cm (cells are engine cubes at scale 0.3). */
	static constexpr float CellSizeCm = 30.0f;
	/** Cell center pitch on the 3x3x3 grid, cm. */
	static constexpr float CellPitchCm = 33.0f;

	/** Production tick body: scans the fracture signal (actor hidden by the
	 * production ApplyThermalShock path) and performs the voxel scatter exactly
	 * once. Tick() forwards here every frame; automation tests may call it
	 * directly to drive the reaction synchronously (same contract as the
	 * RunePhysicsWorldSubsystem Tick pump in the C2/D4 tests). */
	void UpdateVoxelReaction();

	/** True after the voxel scatter has been applied. */
	UFUNCTION(BlueprintPure, Category = "Runes|Voxel")
	bool IsScattered() const { return bScattered; }

	/** True when the fracture signal was observed (set by UpdateVoxelReaction). */
	UFUNCTION(BlueprintPure, Category = "Runes|Voxel")
	bool WasFractured() const { return bFractured; }

	/** Number of voxel debris cells (27 for the default grid). */
	UFUNCTION(BlueprintPure, Category = "Runes|Voxel")
	int32 GetCellCount() const { return Cells.Num(); }

	/** Linear velocity of a voxel cell, cm/s (zero for invalid indices). */
	UFUNCTION(BlueprintPure, Category = "Runes|Voxel")
	FVector GetCellVelocity(int32 CellIndex) const;

	/** True when the intact solid mesh has been hidden by the scatter. */
	UFUNCTION(BlueprintPure, Category = "Runes|Voxel")
	bool IsSolidHidden() const;

	/** Report-only F4 fracture accounting snapshot; it never changes scatter behavior. */
	const FRuneFractureSnapshot& GetFractureSnapshot() const { return FractureSnapshot; }

	/** Fracture/scatter has no cell mass or aggregate momentum contract. */
	UFUNCTION(BlueprintPure, Category = "Runes|Voxel")
	bool IsMomentumUnknown() const { return bMomentumUnknown; }
	UFUNCTION(BlueprintPure, Category = "Runes|Voxel")
	bool IsAngularMomentumNotImplemented() const { return true; }

	/** Runtime factory: spawns one voxel block in World at Location with the
	 * given material profile (Stone recommended — brittle, threshold 50). */
	static ARuneVoxelBlock* SpawnVoxelBlock(UWorld* World, const FVector& Location,
		EMaterialType Material);

	/** Console command entry (Rune.VoxelDemo.Spawn): spawns demo blocks in front
	 * of the first player pawn of the first game world. Returns how many blocks
	 * were spawned. Intended for the PIE/user test — no map edit required. */
	static int32 SpawnDemoBlocks(UWorld* World, int32 Count);

	/** P5b debris helper for the production fracture sites (both the legacy
	 * URuneMatrix path and the Step 3B URunePhysicsComponent path): spawns a
	 * transient ARuneVoxelBlock at Target's actor location and immediately
	 * scatters its 27 voxel cells as simulating physics debris. Used when a
	 * NON-voxel actor (e.g. a map StaticMeshActor with no RunePhysicsComponent)
	 * is fractured by a rune chain — previously such actors simply vanished
	 * (SetActorHiddenInGame) with no debris at all. The fractured Target is
	 * hidden by the caller as before and its root collision is disabled here
	 * so the debris does not collide with the invisible corpse. Returns the
	 * debris block (nullptr when Target/World is invalid or spawning fails).
	 * The block auto-destroys with its world; nothing is persisted to disk. */
	static ARuneVoxelBlock* SpawnFractureDebris(AActor* Target, UWorld* World);

	/** LOG-44 polygon: give the debris cells the fractured object's own mesh and
	 * material so fragments resemble the object (stone->stone chunks, wood->wood),
	 * instead of generic engine cubes. Null args keep the cube fallback. Call
	 * before ScatterVoxels. */
	void SetDebrisAppearance(UStaticMesh* SourceMesh, UMaterialInterface* SourceMaterial);

	/** Test/diagnostic: mesh used by a debris cell (null if invalid index). */
	UStaticMesh* GetDebrisCellMesh(int32 CellIndex) const;

	/** Test/diagnostic: the debris carrier's physics component. After
	 * SpawnFractureDebris it holds the fractured target's inherited
	 * thermal/charge/material state (null only before BeginPlay ran). */
	URunePhysicsComponent* GetDebrisPhysics() const { return PhysicsComp; }

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	/** Material profile the Step 3B physics component is created with in
	 * BeginPlay (set before FinishSpawning by SpawnVoxelBlock). */
	UPROPERTY(EditAnywhere, Category = "Runes|Voxel")
	EMaterialType BlockMaterial = EMaterialType::Stone;

	/** Creates the intact solid cube root. */
	void BuildSolidMesh();

	/** Creates the hidden 3x3x3 voxel cell grid. */
	void BuildVoxelCells();

	/** Applies the one-time scatter: hides the solid, energizes the cells. */
	void ScatterVoxels();

	/** The intact block visual (also the trace target for casts). */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Voxel")
	TObjectPtr<UStaticMeshComponent> SolidMesh;

	/** Voxel debris cells, hidden until the block fractures. */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Voxel")
	TArray<TObjectPtr<UStaticMeshComponent>> Cells;

	/** Step 3B physics runtime (thermal shock, fracture threshold). */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Voxel")
	TObjectPtr<URunePhysicsComponent> PhysicsComp;

	/** One-shot guards for the reaction. */
	bool bScattered = false;
	bool bFractured = false;
	bool bMomentumUnknown = true;
	FRuneFractureSnapshot FractureSnapshot;
};
