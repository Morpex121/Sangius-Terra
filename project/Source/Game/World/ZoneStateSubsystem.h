#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "World/ZoneSaveGame.h"
#include "World/TerraWorldFrame.h"
#include "ZoneStateSubsystem.generated.h"

// WD3 zone persistence (CANON §11, MASTER-PLAN WD3=PH4, planet blocker).
//
// Subsystem choice: UWorldSubsystem + one disk save-slot per zone, NOT a
// UGameInstanceSubsystem. Reasons:
//  - transient test worlds (CreatureFightFixture::FWorld) have no GameInstance,
//    so a game-instance subsystem would not even exist there; world subsystems
//    are created for every world, exactly like WD0's UGameTimeSubsystem;
//  - surviving a level reload comes from the disk slot (UGameplayStatics
//    SaveGameToSlot/LoadGameFromSlot), not from subsystem memory: world
//    teardown drops memory, RestoreZone re-reads the slot in the new world.
//
// CANON_CLARIFICATION (user, 2026-11-19): Forgetfulness comes ONLY from player
// action. There is deliberately NO OnDayChanged subscription, no timer and no
// N-day expiry here — game time never erases traces. ForgetZone is the single
// public entry point a gameplay player-action hook must call; wiring that hook
// to actual gameplay actions is FOLLOWUP (outside the World/* write zone).
//
// No per-frame Tick (CANON §2): saves happen on discrete change events only.
// Delta compression / zstd offload (CANON §11) is planet-phase FOLLOWUP.
UCLASS()
class GAME_API UZoneStateSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Deinitialize() override;

    // Remember one change and auto-save the zone slot. Discrete-event writes
    // (destruction is not per-frame), per-zone slots stay small; that is why
    // auto-save is safe here and an explicit dirty-tracking flush is not
    // needed at WD3 scale. Latest state wins per non-none TargetId.
    UFUNCTION(BlueprintCallable, Category = "World|ZoneState")
    void RecordZoneChange(FName ZoneId, const FZoneChangeRecord& Record);

    // In-memory changes of a zone (empty when unknown). Disk state is loaded
    // explicitly by RestoreZone, never lazily behind the caller's back.
    UFUNCTION(BlueprintPure, Category = "World|ZoneState")
    TArray<FZoneChangeRecord> GetZoneChanges(FName ZoneId) const;

    // Explicit flush of the in-memory zone state to its slot. Returns false
    // when the zone is unknown or the write fails.
    UFUNCTION(BlueprintCallable, Category = "World|ZoneState")
    bool SaveZone(FName ZoneId);

    // Load-time hook: read the zone slot into memory and apply it to the world
    // via ApplyToWorld. Returns false when no saved state exists.
    UFUNCTION(BlueprintCallable, Category = "World|ZoneState")
    bool RestoreZone(FName ZoneId);

    // Forgetfulness entry point — call ONLY from a player-action hook
    // (CANON_CLARIFICATION 2026-11-19). Drops memory AND deletes the slot.
    UFUNCTION(BlueprintCallable, Category = "World|ZoneState")
    void ForgetZone(FName ZoneId);

    enum class EZoneLoadStatus : uint8 { Missing, Loaded, UnsupportedVersion, Corrupt, Dirty };
    EZoneLoadStatus RestoreZoneEx(FName ZoneId);
    FTerraWorldFrame WorldFrame;
    void WorldFrameCommitted(FName Id);
    // Lightweight material and ancestry data only. Never publish these as bodies.
    TArray<FZoneBodyRecord> GetBodyLineage(FName ZoneId) const;
    FName ZoneIdOverride;
    // Explicit, per-world legacy zone extension. Never widen the WMS envelope.
    bool bPersistStoneTargets = false;
    TMap<FName,FName> PlannedMinerals;
    bool HasStoneTargets(FName ZoneId) const;
    bool AcceptsMineralRoot(FName ZoneId, FName BodyId, FName Material) const;
    FName ResolveZoneId() const;
    bool IsBodyDestroyed(FName ZoneId, FName BodyId) const;
    bool TryGetBodyRecords(FName ZoneId,TArray<FZoneBodyRecord>& Out) const;
    TArray<FZoneBodyRecord> GetBodyRecords(FName ZoneId) const;
    const FZoneBodyRecord* FindBodyRecord(FName ZoneId,FName BodyId) const;
    bool IsSnapshotApplied(FName ZoneId) const { return AppliedZones.Contains(ZoneId); }
    void MarkSnapshotApplied(FName ZoneId);
    bool IsDirty(FName ZoneId) const { return DirtyZones.Contains(ZoneId); }
    // Success means committed in memory. Dirty indicates a pending disk retry.
    bool PublishCut(FName ZoneId, const TArray<FZoneBodyRecord>& Packet);
    bool PublishBodySnapshot(FName ZoneId, const TArray<FZoneBodyRecord>& Bodies);
    // WMS-01C: install in-memory lineage view rebuilt from a verified disk envelope
    // (no legacy slot read/write); clear provider memory on authoritative eviction.
    void WmsInstallLoadedRecords(FName ZoneId, const TArray<FZoneBodyRecord>& Records);
    void WmsClearZoneMemory(FName ZoneId);

    // Application hook invoked by RestoreZone. The default implementation is
    // telemetry-only: no destruction system exposes a public "apply saved
    // state" API yet (Runes/* is read-only for WD3). PH3 destruction overrides
    // this to re-destroy/re-create/re-transform the recorded targets.
    virtual void ApplyToWorld(FName ZoneId, const TArray<FZoneChangeRecord>& Changes);

    // Total records passed through ApplyToWorld since world start; lets tests
    // and callers prove the load hook actually ran.
    UPROPERTY(BlueprintReadOnly, Category = "World|ZoneState")
    int32 AppliedChangeTotal = 0;

private:
    // Value-only payload (FName/FVector/enums), no UObject pointers: plain
    // member is enough, nothing to GC. Disk slots intentionally outlive this
    // map — that is the whole point of the persistence gate.
    TMap<FName, TArray<FZoneChangeRecord>> ZoneChanges;
    mutable TMap<FName, TMap<FName, FZoneBodyRecord>> ZoneBodies;
    mutable TMap<FName,int64> ColdGeometry;
    bool EnsureGeometry(FName ZoneId) const;
    TMap<FName, TMap<FName, FBodyStateContainer>> LegacyBodies;
    TSet<FName> AppliedZones, DirtyZones, QuarantinedZones;
    TMap<FName, uint32> LoadedHashes;
    bool WriteZone(FName ZoneId);
    void FlushAtTeardown(UWorld* World);
};
