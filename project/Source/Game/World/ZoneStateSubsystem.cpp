#include "World/ZoneStateSubsystem.h"
#include "World/TerraSystemLinks.h"

#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectGlobals.h"
#include "WMS/WmsCopperRuntime.h"

void UZoneStateSubsystem::Deinitialize()
{
    // Memory only: disk slots survive world teardown on purpose (persistence
    // across reload). Nothing is auto-forgotten here or anywhere else —
    // Forgetfulness is player-action-only (CANON_CLARIFICATION 2026-11-19).
    FWorldDelegates::OnWorldBeginTearDown.RemoveAll(this);
    // Finish the one accepted snapshot before releasing a world or reopening its slot.
    if(WorldFrame.Saving()) WorldFrame.PollCommit(true);
    if (WorldFrame.Links) WorldFrame.Links->Release();
    ZoneChanges.Empty();
    Super::Deinitialize();
}

void UZoneStateSubsystem::RecordZoneChange(FName ZoneId, const FZoneChangeRecord& Record)
{
    if (ZoneId == NAME_None)
    {
        UE_LOG(LogTemp, Warning, TEXT("ZoneState: RecordZoneChange ignored, ZoneId is None"));
        return;
    }

    if (QuarantinedZones.Contains(ZoneId)) { return; }
    if (const auto* Rows = ZoneBodies.Find(ZoneId))
    {
        if (Rows->Contains(Record.TargetId)) { return; } // owned by a coherent cut
    }
    TArray<FZoneChangeRecord>& Changes = ZoneChanges.FindOrAdd(ZoneId);
    // Latest state wins per named target: a block destroyed and later
    // transformed must restore as transformed, not as two contradictory rows.
    // NAME_None targets (pure voxel-cell records) append; the caller owns
    // their identity via VoxelCell.
    bool bReplaced = false;
    if (Record.TargetId != NAME_None)
    {
        for (FZoneChangeRecord& Existing : Changes)
        {
            if (Existing.TargetId == Record.TargetId)
            {
                Existing = Record;
                bReplaced = true;
                break;
            }
        }
    }
    if (!bReplaced)
    {
        Changes.Add(Record);
    }

    if (!SaveZone(ZoneId))
    {
        UE_LOG(LogTemp, Warning, TEXT("ZoneState: auto-save failed for zone %s; state kept in memory"),
            *ZoneId.ToString());
    }
}

TArray<FZoneChangeRecord> UZoneStateSubsystem::GetZoneChanges(FName ZoneId) const
{
    const TArray<FZoneChangeRecord>* Changes = ZoneChanges.Find(ZoneId);
    return Changes ? *Changes : TArray<FZoneChangeRecord>();
}

// ZoneBodyEvents refreshes live records before explicit saves.
// ZoneDisk handles validated loads and atomic slot replacement.
bool UZoneStateSubsystem::RestoreZone(FName ZoneId)
{
    return RestoreZoneEx(ZoneId) == EZoneLoadStatus::Loaded;
}

void UZoneStateSubsystem::ForgetZone(FName ZoneId)
{
    // The ONLY Forgetfulness path: a player action calls this (hook wiring is
    // FOLLOWUP outside World/*). Time never calls it — no day-based expiry
    // exists (CANON_CLARIFICATION, user 2026-11-19).
    if (ZoneId==ResolveZoneId() && FTerraWorldFrame::Get(GetWorld())) return;
    // WMS-01C-R3 D2: WMS-enrolled copper zone has no authorized domain Forget
    // transaction in this gate; never erase/reroute/fallback to legacy.
    if (UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(GetWorld(), ZoneId))
    {
        UE_LOG(LogTemp, Warning, TEXT("WMS_FORGET_NOT_AUTHORIZED zone=%s (no RAM/disk/legacy change)"), *ZoneId.ToString());
        return;
    }
    ColdGeometry.Remove(ZoneId);
    ZoneBodies.Remove(ZoneId);
    LegacyBodies.Remove(ZoneId);
    DirtyZones.Remove(ZoneId);
    AppliedZones.Remove(ZoneId);
    QuarantinedZones.Remove(ZoneId);
    LoadedHashes.Remove(ZoneId);
    ZoneChanges.Remove(ZoneId);
    UGameplayStatics::DeleteGameInSlot(UZoneSaveGame::ZoneSlotName(ZoneId), 0);
    UE_LOG(LogTemp, Log, TEXT("ZoneState: zone %s forgotten by player action (memory + slot)"),
        *ZoneId.ToString());
}

void UZoneStateSubsystem::ApplyToWorld(FName ZoneId, const TArray<FZoneChangeRecord>& Changes)
{
    // Default hook is telemetry-only; PH3 destruction overrides it to apply
    // destroyed/created/transformed targets to the live world.
    AppliedChangeTotal += Changes.Num();
    UE_LOG(LogTemp, Log, TEXT("ZoneState: applied %d saved changes for zone %s (default hook)"),
        Changes.Num(), *ZoneId.ToString());
}
