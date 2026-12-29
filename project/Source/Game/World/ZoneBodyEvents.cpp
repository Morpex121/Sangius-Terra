#include "World/ZoneStateSubsystem.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/ZoneBodyRestore.h"
#include "WMS/WmsCopperRuntime.h"
#include "Engine/World.h"

bool UZoneStateSubsystem::HasStoneTargets(FName ZoneId) const
{
    return bPersistStoneTargets && !ZoneId.IsNone() && ZoneId == ResolveZoneId()
        && !UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(GetWorld(), ZoneId);
}

bool UZoneStateSubsystem::AcceptsMineralRoot(FName ZoneId, FName Id, FName Material) const
{
    if (Id == TEXT("TT5_Copper")) return Material == TEXT("Copper");
    return HasStoneTargets(ZoneId) &&
        ((Id == TEXT("TT3_Granite") && Material == TEXT("Granite")) ||
         (Id == TEXT("TT4_Basalt") && Material == TEXT("Basalt")) ||
         (!Material.IsNone() && PlannedMinerals.FindRef(Id)==Material));
}

FName UZoneStateSubsystem::ResolveZoneId() const
{
    if (!ZoneIdOverride.IsNone()) return ZoneIdOverride;
    return GetWorld()->GetMapName().EndsWith(TEXT("L_TerraLab")) ? FName(TEXT("TerraLab")) : NAME_None;
}

const FZoneBodyRecord* UZoneStateSubsystem::FindBodyRecord(FName ZoneId,FName BodyId) const
{
    const auto* Bodies=ZoneBodies.Find(ZoneId);
    const auto* Row=Bodies?Bodies->Find(BodyId):nullptr;
    if(Row && Row->Role!=EZoneBodyRole::Dust && Row->Role!=EZoneBodyRole::Tombstone &&
        !EnsureGeometry(ZoneId)) return nullptr;
    return Row;
}

TArray<FZoneBodyRecord> UZoneStateSubsystem::GetBodyLineage(FName ZoneId) const
{
    TArray<FZoneBodyRecord> Out;
    if(const auto* Records=ZoneBodies.Find(ZoneId))
    {
        Out.Reserve(Records->Num());
        for(const auto& P:*Records)
        {
            if(P.Value.Role==EZoneBodyRole::Dust || P.Value.Role==EZoneBodyRole::Tombstone) continue;
            auto& R=Out.AddDefaulted_GetRef();
            R.BodyId=P.Key;
            R.MaterialId=P.Value.MaterialId;
            R.ParentId=P.Value.ParentId;
            R.CutOrdinal=P.Value.CutOrdinal;
            R.Role=P.Value.Role;
        }
    }
    return Out;
}

TArray<FZoneBodyRecord> UZoneStateSubsystem::GetBodyRecords(FName ZoneId) const
{
    TArray<FZoneBodyRecord> Out;
    TryGetBodyRecords(ZoneId,Out);
    return Out;
}

bool UZoneStateSubsystem::TryGetBodyRecords(FName ZoneId,TArray<FZoneBodyRecord>& Out) const
{
    Out.Reset();
    if(ZoneId.IsNone() || !EnsureGeometry(ZoneId)) return false;
    const auto* Bodies=ZoneBodies.Find(ZoneId);
    if(!Bodies) return true;
    TArray<FName> Keys;
    Bodies->GetKeys(Keys);
    Keys.Sort(FNameLexicalLess());
    Out.Reserve(Keys.Num());
    for(const FName Key:Keys)
    {
        const auto& Row=Bodies->FindChecked(Key);
        if(Key.IsNone() || Row.BodyId!=Key)
        {
            Out.Reset();
            return false;
        }
        Out.Add(Row);
    }
    return true;
}

bool UZoneStateSubsystem::IsBodyDestroyed(FName ZoneId, FName BodyId) const
{
    if (const auto* Bodies = ZoneBodies.Find(ZoneId))
        if (const auto* R = Bodies->Find(BodyId))
            if (R->Role == EZoneBodyRole::Tombstone) return true;
    const TArray<FZoneChangeRecord>* Changes = ZoneChanges.Find(ZoneId);
    if (!Changes) { return false; }
    for (const FZoneChangeRecord& R : *Changes)
    {
        if (R.TargetId == BodyId && R.ChangeType == EZoneChangeType::Destroyed) { return true; }
    }
    return false;
}

void UZoneStateSubsystem::MarkSnapshotApplied(FName ZoneId)
{
    if (!FWorldDelegates::OnWorldBeginTearDown.IsBoundToObject(this))
        FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &UZoneStateSubsystem::FlushAtTeardown);
    AppliedZones.Add(ZoneId);
}

void UZoneStateSubsystem::FlushAtTeardown(UWorld* World)
{
    if (World != GetWorld()) return;
    const FName Id = ResolveZoneId();
    if (UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(World, Id)) return;
    if (AppliedZones.Contains(Id) && ZoneBodies.Contains(Id) && !SaveZone(Id))
        UE_LOG(LogTemp, Warning, TEXT("AM02 teardown refresh failed for %s"), *Id.ToString());
}

void UZoneStateSubsystem::WmsInstallLoadedRecords(FName ZoneId, const TArray<FZoneBodyRecord>& Records)
{
    if (ZoneId.IsNone()) return;
    ColdGeometry.Remove(ZoneId);
    ZoneBodies.Remove(ZoneId);
    ZoneChanges.Remove(ZoneId);
    LegacyBodies.Remove(ZoneId);
    DirtyZones.Remove(ZoneId);
    QuarantinedZones.Remove(ZoneId);
    LoadedHashes.Remove(ZoneId);
    AppliedZones.Remove(ZoneId);
    TMap<FName, FZoneBodyRecord> Map;
    TArray<FZoneChangeRecord> Changes;
    for (const FZoneBodyRecord& R : Records)
    {
        Map.Add(R.BodyId, R);
        if (R.Role == EZoneBodyRole::Dust) continue;
        FZoneChangeRecord C;
        C.TargetId = R.BodyId;
        C.ChangeType = (R.Role == EZoneBodyRole::Tombstone) ? EZoneChangeType::Destroyed : EZoneChangeType::Created;
        C.MaterialId = R.MaterialId;
        C.Position = R.WorldXf.GetLocation();
        Changes.Add(C);
    }
    ZoneBodies.Add(ZoneId, MoveTemp(Map));
    ZoneChanges.Add(ZoneId, MoveTemp(Changes));
    AppliedZones.Add(ZoneId);
}

void UZoneStateSubsystem::WmsClearZoneMemory(FName ZoneId)
{
    if (ZoneId.IsNone()) return;
    ColdGeometry.Remove(ZoneId);
    ZoneBodies.Remove(ZoneId);
    ZoneChanges.Remove(ZoneId);
    LegacyBodies.Remove(ZoneId);
    DirtyZones.Remove(ZoneId);
    AppliedZones.Remove(ZoneId);
    LoadedHashes.Remove(ZoneId);
}

bool UZoneStateSubsystem::PublishCut(FName ZoneId, const TArray<FZoneBodyRecord>& Packet)
{
    if (ZoneId.IsNone() || !AppliedZones.Contains(ZoneId) || QuarantinedZones.Contains(ZoneId) ||
        Packet.IsEmpty() || Packet[0].Role != EZoneBodyRole::Tombstone) return false;
    const FName Parent = Packet[0].BodyId;
    if (!AcceptsMineralRoot(ZoneId,Parent,Packet[0].MaterialId))
    {
        const auto* Current = ZoneBodies.Find(ZoneId);
        if (!Current || !Current->Contains(Parent)) return false;
    }
    auto Next = ZoneBodies.FindRef(ZoneId);
    auto Changes = GetZoneChanges(ZoneId);
    TSet<FName> Seen;
    int32 Sides = 0, Dust = 0;
    for (const auto& R : Packet)
    {
        if (!ZoneBodyRestore::Validate(R) || Seen.Contains(R.BodyId) || IsBodyDestroyed(ZoneId,R.BodyId))
            return false;
        Seen.Add(R.BodyId);
        if (const auto* Old = Next.Find(R.BodyId))
            if (Old->MaterialId != R.MaterialId) return false;
        if (R.ParentId == Parent)
        {
            if (R.MaterialId != Packet[0].MaterialId || Next.Contains(R.BodyId) || !R.BodyId.ToString().StartsWith(Parent.ToString()+TEXT(".c1."))) return false;
            if (R.Role == EZoneBodyRole::Side) ++Sides;
            else if (R.Role == EZoneBodyRole::Dust) ++Dust;
            else if (R.Role != EZoneBodyRole::Chip) return false;
        }
        else if (R.BodyId != Parent && !Next.Contains(R.BodyId))
        {
            // A first cut can be the first checkpoint for the other two sources.
            if (!HasStoneTargets(ZoneId) || R.Role != EZoneBodyRole::Source || !R.ParentId.IsNone() ||
                !AcceptsMineralRoot(ZoneId,R.BodyId,R.MaterialId)) return false;
        }
        else if (R.BodyId != Parent && R.Role != Next.FindChecked(R.BodyId).Role)
            return false;
        Next.Add(R.BodyId,R);
        if (R.Role == EZoneBodyRole::Dust) continue;
        FZoneChangeRecord Change;
        Change.TargetId = R.BodyId;
        Change.ChangeType = R.BodyId == Parent ? EZoneChangeType::Destroyed : EZoneChangeType::Created;
        Change.MaterialId = R.MaterialId;
        Change.Position = R.WorldXf.GetLocation();
        Changes.RemoveAll([&](const FZoneChangeRecord& Old){ return Old.TargetId==R.BodyId; });
        Changes.Add(Change);
    }
    if (Sides!=2 || Dust!=1) return false;
    for (const auto& Pair : Next)
        if (Pair.Value.Role != EZoneBodyRole::Dust && Pair.Value.Role != EZoneBodyRole::Tombstone &&
            !Seen.Contains(Pair.Key)) return false;
    ZoneChanges.Add(ZoneId,MoveTemp(Changes));
    ColdGeometry.Remove(ZoneId);
    ZoneBodies.Add(ZoneId,MoveTemp(Next));
    DirtyZones.Add(ZoneId);
    if (!WriteZone(ZoneId))
        UE_LOG(LogTemp, Warning, TEXT("AM02 complete event retained in memory, disk write failed %s"), *ZoneId.ToString());
    return true;
}

bool UZoneStateSubsystem::PublishBodySnapshot(FName ZoneId, const TArray<FZoneBodyRecord>& Bodies)
{
    if (ZoneId.IsNone() || QuarantinedZones.Contains(ZoneId) || Bodies.IsEmpty()) return false;
    auto Next = ZoneBodies.FindRef(ZoneId);
    TSet<FName> Seen;
    for (const auto& R : Bodies)
    {
        if (!ZoneBodyRestore::Validate(R) || Seen.Contains(R.BodyId) || IsBodyDestroyed(ZoneId,R.BodyId) ||
            R.Role == EZoneBodyRole::Dust || R.Role == EZoneBodyRole::Tombstone) return false;
        const auto* Old = Next.Find(R.BodyId);
        if (Old ? (Old->Role != R.Role || Old->ParentId != R.ParentId) : R.Role != EZoneBodyRole::Source)
            return false;
        Seen.Add(R.BodyId);
        Next.Add(R.BodyId,R);
    }
    for (const auto& Pair : Next)
        if (Pair.Value.Role != EZoneBodyRole::Dust && Pair.Value.Role != EZoneBodyRole::Tombstone &&
            !Seen.Contains(Pair.Key)) return false;
    ColdGeometry.Remove(ZoneId);
    ZoneBodies.Add(ZoneId,MoveTemp(Next));
    DirtyZones.Add(ZoneId);
    return WriteZone(ZoneId);
}

bool UZoneStateSubsystem::SaveZone(FName ZoneId)
{
    if (ZoneId.IsNone() || QuarantinedZones.Contains(ZoneId)) return false;
    if (AppliedZones.Contains(ZoneId) && ZoneId == ResolveZoneId())
    {
        TArray<FZoneBodyRecord> Live;
        if (!ZoneBodyPersistence::Collect(GetWorld(),Live)) return false;
        if (!Live.IsEmpty()) return PublishBodySnapshot(ZoneId,Live);
    }
    return WriteZone(ZoneId);
}
