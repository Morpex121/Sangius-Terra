#include "World/ZoneStateSubsystem.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/ZoneBodyRestore.h"
#include "Engine/World.h"

FName UZoneStateSubsystem::ResolveZoneId() const
{
    if (!ZoneIdOverride.IsNone()) return ZoneIdOverride;
    return GetWorld()->GetMapName().EndsWith(TEXT("L_TerraLab")) ? FName(TEXT("TerraLab")) : NAME_None;
}

TArray<FZoneBodyRecord> UZoneStateSubsystem::GetBodyRecords(FName ZoneId) const
{
    const TMap<FName, FZoneBodyRecord>* Bodies = ZoneBodies.Find(ZoneId);
    TArray<FZoneBodyRecord> Out;
    if (Bodies) { Bodies->GenerateValueArray(Out); }
    return Out;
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
    if (AppliedZones.Contains(Id) && ZoneBodies.Contains(Id) && !SaveZone(Id))
        UE_LOG(LogTemp, Warning, TEXT("AM02 teardown refresh failed for %s"), *Id.ToString());
}

bool UZoneStateSubsystem::PublishCut(FName ZoneId, const TArray<FZoneBodyRecord>& Packet)
{
    if (ZoneId.IsNone() || !AppliedZones.Contains(ZoneId) || QuarantinedZones.Contains(ZoneId) ||
        Packet.IsEmpty() || Packet[0].Role != EZoneBodyRole::Tombstone) return false;
    const FName Parent = Packet[0].BodyId;
    if (Parent != TEXT("TT5_Copper"))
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
        if (R.ParentId == Parent)
        {
            if (Next.Contains(R.BodyId) || !R.BodyId.ToString().StartsWith(Parent.ToString()+TEXT(".c1."))) return false;
            if (R.Role == EZoneBodyRole::Side) ++Sides;
            else if (R.Role == EZoneBodyRole::Dust) ++Dust;
            else if (R.Role != EZoneBodyRole::Chip) return false;
        }
        else if (R.BodyId != Parent && (!Next.Contains(R.BodyId) || R.Role != Next.FindChecked(R.BodyId).Role))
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
