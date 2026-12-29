#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "StTerrainLabGameMode.generated.h"

class APawn;
class AStTerrainLakeVolume;
class AStTerrainWorld;

// GEN-2i: gameplay entry for the GEN-2 world. StartPlay spawns the single
// AStTerrainWorld (BuildWorld builds chunks, scatter and applies the lake to
// the water subsystem), then puts the production pawn on the spawn platform.
// GEN-2m: StartPlay also spawns the one lake volume actor (SpawnLakeVolume),
// and Tick (already on) rescues the pawn when it falls below the zone height
// by more than 20 m (teleport to the spawn platform, Warning, RescueCount).
// The map itself (floor/patform/light) is authored separately (S22).
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
UCLASS()
class GAME_API AStTerrainLabGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AStTerrainLabGameMode();

	virtual void StartPlay() override;

	// GEN-2k: every 0.25 s the LOD focus follows the possessed pawn.
	virtual void Tick(float DeltaSeconds) override;

	// The one world actor spawned by StartPlay (nullptr before StartPlay).
	UFUNCTION(BlueprintPure, Category="TerrainLab")
	AStTerrainWorld* GetTerrainWorld() const { return TerrainWorld; }

	// GEN-2m: the one lake actor spawned by StartPlay (nullptr before StartPlay
	// or when water.csv does not load).
	UFUNCTION(BlueprintPure, Category="TerrainLab")
	AStTerrainLakeVolume* GetLakeVolume() const { return LakeVolume; }

	// GEN-2m: how many times a pawn below the terrain was teleported back.
	UFUNCTION(BlueprintPure, Category="TerrainLab")
	int32 GetRescueCount() const { return RescueCount; }

private:
	void ActivateSpawnGrove(const FVector& PlayerLocation);
	bool bGroveActivated = false;
	// Keep only the three lab demonstration systems resident for this world.
	TSharedPtr<struct FStreamableHandle> LabVfxWarmup;
	// GEN-2m void insurance: ground height under a pawn (zone data, same CSVs as
	// the world). One check per 0.25 s tick period: a pawn more than 20 m below
	// that ground is teleported to the spawn platform with a Warning.
	void StTerrainLabCheckRescue(APawn& Pawn);

	UPROPERTY(Transient)
	TObjectPtr<AStTerrainWorld> TerrainWorld;

	UPROPERTY(Transient)
	TObjectPtr<AStTerrainLakeVolume> LakeVolume;

	// RescueGroundZ uses RescueHeightCtx, whose Zones pointer points at this
	// storage: the array must never be reallocated after StartPlay.
	StTerrain::FZoneHeightCtx RescueHeightCtx;
	TArray<StTerrain::FZoneDef> RescueZoneStorage;
	bool bRescueHeightLoaded = false;
	int32 RescueCount = 0;

	float FocusAccumulatorSeconds = 0.0f;
};
