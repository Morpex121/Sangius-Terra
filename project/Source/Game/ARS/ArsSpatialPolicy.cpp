// ARS-04 bounded spatial / residency policy implementation.
#include "ARS/ArsSpatialPolicy.h"

namespace ArsSpatial
{
    static int32 TierIndex(ETier Tier)
    {
        switch (Tier)
        {
        case ETier::Near: return 1;
        case ETier::Mid: return 2;
        case ETier::Far: return 3;
        default: return 0;
        }
    }

    FIntVector FArsSpatialPolicy::CellOf(const FVector& Location) const
    {
        return FIntVector(
            FMath::FloorToInt(Location.X / Caps.CellSizeCm),
            FMath::FloorToInt(Location.Y / Caps.CellSizeCm),
            FMath::FloorToInt(Location.Z / Caps.CellSizeCm));
    }

    ETier FArsSpatialPolicy::RawTierForDistance(const FCaps& InCaps, float Distance)
    {
        if (Distance <= InCaps.NearCm) { return ETier::Near; }
        if (Distance <= InCaps.MidCm) { return ETier::Mid; }
        if (Distance <= InCaps.FarCm) { return ETier::Far; }
        return ETier::None;
    }

    ETier FArsSpatialPolicy::DesiredTierWithHysteresis(const FEntity& Entity, float Distance) const
    {
        const ETier Raw = RawTierForDistance(Caps, Distance);
        if (Entity.CurrentTier != ETier::None)
        {
            float Boundary = Caps.FarCm;
            if (Entity.CurrentTier == ETier::Near) { Boundary = Caps.NearCm; }
            else if (Entity.CurrentTier == ETier::Mid) { Boundary = Caps.MidCm; }
            if (Distance <= Boundary * Caps.HysteresisRatio)
            {
                if (Raw == ETier::None || TierIndex(Raw) > TierIndex(Entity.CurrentTier))
                {
                    return Entity.CurrentTier;
                }
                return Raw;
            }
        }
        return Raw;
    }

    bool FArsSpatialPolicy::Initialize(const FCaps& InCaps, FString& OutError)
    {
        OutError.Reset();
        if (bInitialized)
        {
            OutError = TEXT("ALREADY_INITIALIZED");
            return false;
        }
        if (InCaps.CellSizeCm <= 0.0f || InCaps.NearCm <= 0.0f || InCaps.MidCm < InCaps.NearCm
            || InCaps.FarCm < InCaps.MidCm || InCaps.HysteresisRatio < 1.0f
            || InCaps.DwellSeconds < 0.0f || InCaps.TeleportThresholdCm < 0.0f)
        {
            OutError = TEXT("INVALID_DISTANCE_OR_DWELL_CAPS");
            return false;
        }
        if (InCaps.MaxEntities <= 0 || InCaps.MaxEntities > HardMaxEntities
            || InCaps.MaxCells <= 0 || InCaps.MaxCells > HardMaxCells
            || InCaps.MaxCandidatesPerTick <= 0 || InCaps.MaxCandidatesPerTick > HardMaxCandidatesPerTick
            || InCaps.MaxTransitionsPerTick <= 0 || InCaps.MaxTransitionsPerTick > HardMaxTransitionsPerTick
            || InCaps.MaxEvictionsPerTick <= 0 || InCaps.MaxProtectedEntities <= 0
            || InCaps.MaxProtectedEntities > HardMaxProtected
            || InCaps.NearBudget < 0 || InCaps.MidBudget < 0 || InCaps.FarBudget < 0)
        {
            OutError = TEXT("INVALID_BUDGET_OR_HARD_CAP");
            return false;
        }
        Caps = InCaps;
        Entities.Reset();
        Cells.Reset();
        ProtectedKeys.Reset();
        ResidentKeys.Reset();
        TierResidentCounts[0] = TierResidentCounts[1] = TierResidentCounts[2] = TierResidentCounts[3] = 0;
        LastCamera = FVector::ZeroVector;
        bHasLastCamera = false;
        CameraEpoch = 1;
        Stats = FStats();
        bInitialized = true;
        return true;
    }

    void FArsSpatialPolicy::Shutdown()
    {
        Entities.Reset();
        Cells.Reset();
        ProtectedKeys.Reset();
        ResidentKeys.Reset();
        TierResidentCounts[0] = TierResidentCounts[1] = TierResidentCounts[2] = TierResidentCounts[3] = 0;
        LastCamera = FVector::ZeroVector;
        bHasLastCamera = false;
        CameraEpoch = 1;
        Stats = FStats();
        bInitialized = false;
    }

    void FArsSpatialPolicy::RemoveFromCell(const FString& EntityId, const FVector& Location)
    {
        const FIntVector Cell = CellOf(Location);
        if (TArray<FString>* Keys = Cells.Find(Cell))
        {
            Keys->RemoveSingleSwap(EntityId);
            if (Keys->Num() == 0)
            {
                Cells.Remove(Cell);
            }
        }
    }

    void FArsSpatialPolicy::AddToCell(const FString& EntityId, const FVector& Location)
    {
        Cells.FindOrAdd(CellOf(Location)).Add(EntityId);
    }

    bool FArsSpatialPolicy::UpsertEntity(const FEntity& Entity, FString& OutError)
    {
        OutError.Reset();
        if (!bInitialized)
        {
            OutError = TEXT("NOT_INITIALIZED");
            return false;
        }
        if (Entity.EntityId.IsEmpty() || !FMath::IsFinite(Entity.Location.X) || !FMath::IsFinite(Entity.Location.Y)
            || !FMath::IsFinite(Entity.Location.Z) || !FMath::IsFinite(Entity.RadiusCm) || Entity.RadiusCm < 0.0f)
        {
            OutError = TEXT("MALFORMED_ENTITY");
            return false;
        }
        FEntity* Existing = Entities.Find(Entity.EntityId);
        if (!Existing)
        {
            if (Entities.Num() >= Caps.MaxEntities)
            {
                OutError = TEXT("ENTITY_CAP_EXCEEDED");
                return false;
            }
            if (Entity.bProtected && ProtectedKeys.Num() >= Caps.MaxProtectedEntities)
            {
                OutError = TEXT("PROTECTED_CAP_EXCEEDED");
                return false;
            }
        }
        else if (!Existing->bProtected && Entity.bProtected && ProtectedKeys.Num() >= Caps.MaxProtectedEntities)
        {
            OutError = TEXT("PROTECTED_CAP_EXCEEDED");
            return false;
        }
        {
            const FIntVector NewCell = CellOf(Entity.Location);
            const FIntVector OldCell = Existing ? CellOf(Existing->Location) : NewCell;
            if (!Cells.Contains(NewCell) || (Existing && OldCell != NewCell))
            {
                bool bFreedOld = false;
                if (Existing && OldCell != NewCell)
                {
                    const TArray<FString>* OldKeys = Cells.Find(OldCell);
                    bFreedOld = OldKeys && OldKeys->Num() == 1 && (*OldKeys)[0] == Entity.EntityId;
                }
                if (!Cells.Contains(NewCell) && !bFreedOld && Cells.Num() >= Caps.MaxCells)
                {
                    OutError = TEXT("CELL_CAP_EXCEEDED");
                    return false;
                }
            }
        }
        if (Existing)
        {
            RemoveFromCell(Entity.EntityId, Existing->Location);
        }
        if (Entity.bProtected)
        {
            ProtectedKeys.Add(Entity.EntityId);
        }
        else
        {
            ProtectedKeys.Remove(Entity.EntityId);
        }
        if (Existing)
        {
            const ETier CurrentTier = Existing->CurrentTier;
            const ETier PendingTier = Existing->PendingTier;
            const float PendingTime = Existing->PendingTime;
            const int32 PendingEpoch = Existing->PendingEpoch;
            *Existing = Entity;
            Existing->CurrentTier = CurrentTier;
            Existing->PendingTier = PendingTier;
            Existing->PendingTime = PendingTime;
            Existing->PendingEpoch = PendingEpoch;
        }
        else
        {
            FEntity Fresh = Entity;
            Fresh.CurrentTier = ETier::None;
            Fresh.PendingTier = ETier::None;
            Fresh.PendingTime = 0.0f;
            Fresh.PendingEpoch = 0;
            Entities.Add(Fresh.EntityId, Fresh);
        }
        AddToCell(Entity.EntityId, Entity.Location);
        return true;
    }

    bool FArsSpatialPolicy::RemoveEntity(const FString& EntityId, FString& OutError)
    {
        OutError.Reset();
        if (!bInitialized)
        {
            OutError = TEXT("NOT_INITIALIZED");
            return false;
        }
        FEntity* Existing = Entities.Find(EntityId);
        if (!Existing)
        {
            OutError = TEXT("NOT_FOUND");
            return false;
        }
        if (Existing->CurrentTier != ETier::None)
        {
            --TierResidentCounts[TierIndex(Existing->CurrentTier)];
            ResidentKeys.Remove(EntityId);
        }
        RemoveFromCell(EntityId, Existing->Location);
        ProtectedKeys.Remove(EntityId);
        Entities.Remove(EntityId);
        return true;
    }

    const FEntity* FArsSpatialPolicy::FindEntity(const FString& EntityId) const
    {
        return Entities.Find(EntityId);
    }

    int32 FArsSpatialPolicy::GetResidentCount(ETier Tier) const
    {
        return TierResidentCounts[TierIndex(Tier)];
    }

    void FArsSpatialPolicy::ResetResidency(TArray<FResidencyEvent>& OutEvents)
    {
        OutEvents.Reset();
        TArray<FString> Keys;
        Keys.Reserve(ResidentKeys.Num());
        for (const FString& Key : ResidentKeys) { Keys.Add(Key); }
        Keys.Sort();
        for (const FString& Key : Keys)
        {
            if (FEntity* Entity = Entities.Find(Key))
            {
                FResidencyEvent Event;
                Event.Type = EEventType::EvictVisual;
                Event.EntityId = Entity->EntityId;
                Event.Generation = Entity->Generation;
                Event.Revision = Entity->Revision;
                Event.OldTier = Entity->CurrentTier;
                Event.NewTier = ETier::None;
                Event.Location = Entity->Location;
                OutEvents.Add(Event);
                Entity->CurrentTier = ETier::None;
                Entity->PendingTier = ETier::None;
                Entity->PendingTime = 0.0f;
            }
        }
        ResidentKeys.Reset();
        TierResidentCounts[0] = TierResidentCounts[1] = TierResidentCounts[2] = TierResidentCounts[3] = 0;
    }

    bool FArsSpatialPolicy::Tick(const FVector& CameraLocation, float DeltaSeconds,
                                 TArray<FResidencyEvent>& OutEvents, FString* OutReason)
    {
        OutEvents.Reset();
        if (OutReason)
        {
            OutReason->Reset();
        }
        if (!bInitialized)
        {
            if (OutReason) { *OutReason = TEXT("NOT_INITIALIZED"); }
            return false;
        }
        if (!FMath::IsFinite(CameraLocation.X) || !FMath::IsFinite(CameraLocation.Y) || !FMath::IsFinite(CameraLocation.Z)
            || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds < 0.0f)
        {
            if (OutReason) { *OutReason = TEXT("INVALID_TICK_INPUT"); }
            return false;
        }
        ++Stats.Ticks;
        if (bHasLastCamera && Caps.TeleportThresholdCm > 0.0f
            && FVector::DistSquared(CameraLocation, LastCamera) > FMath::Square(Caps.TeleportThresholdCm))
        {
            ++CameraEpoch;
            ++Stats.Teleports;
        }
        LastCamera = CameraLocation;
        bHasLastCamera = true;
        Stats.bLastTickCapHit = false;

        TSet<FString> Candidates;
        Candidates.Reserve(FMath::Min(Caps.MaxCandidatesPerTick, 1024));
        for (const FString& ProtectedKey : ProtectedKeys)
        {
            if (Candidates.Num() >= Caps.MaxCandidatesPerTick) { Stats.bLastTickCapHit = true; break; }
            Candidates.Add(ProtectedKey);
        }
        for (const FString& ResidentKey : ResidentKeys)
        {
            if (Candidates.Num() >= Caps.MaxCandidatesPerTick) { Stats.bLastTickCapHit = true; break; }
            Candidates.Add(ResidentKey);
        }

        const float QueryRadius = Caps.FarCm * Caps.HysteresisRatio;
        const FIntVector CameraCell = CellOf(CameraLocation);
        const int32 Range = FMath::CeilToInt(QueryRadius / Caps.CellSizeCm);
        int32 Visited = 0;
        bool bCellCap = false;
        for (int32 Dz = -Range; Dz <= Range && !bCellCap; ++Dz)
        {
            for (int32 Dy = -Range; Dy <= Range && !bCellCap; ++Dy)
            {
                for (int32 Dx = -Range; Dx <= Range; ++Dx)
                {
                    if (Visited >= Caps.MaxCells) { bCellCap = true; Stats.bLastTickCapHit = true; break; }
                    ++Visited;
                    const FIntVector Cell(CameraCell.X + Dx, CameraCell.Y + Dy, CameraCell.Z + Dz);
                    const TArray<FString>* Keys = Cells.Find(Cell);
                    if (!Keys) { continue; }
                    for (const FString& Key : *Keys)
                    {
                        if (Candidates.Num() >= Caps.MaxCandidatesPerTick)
                        {
                            Stats.bLastTickCapHit = true;
                            break;
                        }
                        Candidates.Add(Key);
                    }
                }
            }
        }
        if (bCellCap) { ++Stats.CandidateCapHits; }
        Stats.Queries++;
        Stats.VisitedCells += Visited;

        struct FChange
        {
            FString Key;
            ETier OldTier = ETier::None;
            ETier NewTier = ETier::None;
            float Distance = 0.0f;
            bool bProtected = false;
        };
        TArray<FChange> Changes;
        for (const FString& Key : Candidates)
        {
            FEntity* Entity = Entities.Find(Key);
            if (!Entity) { continue; }
            ++Stats.CandidatesVisited;
            const float RawDistance = static_cast<float>(FVector::Dist(CameraLocation, Entity->Location)) - Entity->RadiusCm;
            const float Distance = FMath::Max(0.0f, RawDistance);
            const ETier Desired = DesiredTierWithHysteresis(*Entity, Distance);
            if (Entity->PendingEpoch != CameraEpoch)
            {
                Entity->PendingEpoch = CameraEpoch;
                Entity->PendingTier = Desired;
                Entity->PendingTime = 0.0f;
            }
            if (Desired != Entity->CurrentTier)
            {
                if (Entity->PendingTier != Desired)
                {
                    Entity->PendingTier = Desired;
                    Entity->PendingTime = 0.0f;
                }
                Entity->PendingTime += DeltaSeconds;
                if (Entity->PendingTime >= Caps.DwellSeconds)
                {
                    FChange Change;
                    Change.Key = Key;
                    Change.OldTier = Entity->CurrentTier;
                    Change.NewTier = Desired;
                    Change.Distance = Distance;
                    Change.bProtected = Entity->bProtected;
                    Changes.Add(Change);
                }
            }
            else
            {
                Entity->PendingTier = Desired;
                Entity->PendingTime = 0.0f;
            }
        }

        Changes.Sort([](const FChange& A, const FChange& B)
        {
            if (A.bProtected != B.bProtected) { return A.bProtected; }
            const int32 APriority = (A.NewTier == ETier::None) ? 4 : TierIndex(A.NewTier);
            const int32 BPriority = (B.NewTier == ETier::None) ? 4 : TierIndex(B.NewTier);
            if (APriority != BPriority) { return APriority < BPriority; }
            if (!FMath::IsNearlyEqual(A.Distance, B.Distance, 0.001f)) { return A.Distance < B.Distance; }
            return A.Key < B.Key;
        });

        const int32 Budgets[4] = { 0, Caps.NearBudget, Caps.MidBudget, Caps.FarBudget };
        int32 Transitions = 0;
        int32 Evictions = 0;
        for (const FChange& Change : Changes)
        {
            FEntity* Entity = Entities.Find(Change.Key);
            if (!Entity) { continue; }
            if (Change.NewTier == ETier::None)
            {
                if (Evictions >= Caps.MaxEvictionsPerTick)
                {
                    ++Stats.DeferredEvictionCap;
                    continue;
                }
            }
            if (Transitions >= Caps.MaxTransitionsPerTick)
            {
                ++Stats.DeferredTransitionCap;
                continue;
            }
            if (Change.NewTier != ETier::None)
            {
                const int32 NewTierIdx = TierIndex(Change.NewTier);
                if (TierResidentCounts[NewTierIdx] >= Budgets[NewTierIdx])
                {
                    if (!Change.bProtected)
                    {
                        ++Stats.DeferredOptional;
                        Entity->PendingTime = 0.0f;
                        continue;
                    }
                    ++Stats.ProtectedUnsatisfied;
                }
            }
            const int32 OldIdx = TierIndex(Entity->CurrentTier);
            const int32 NewIdx = TierIndex(Change.NewTier);
            if (Entity->CurrentTier != ETier::None)
            {
                --TierResidentCounts[OldIdx];
                ResidentKeys.Remove(Change.Key);
            }
            if (Change.NewTier != ETier::None)
            {
                ++TierResidentCounts[NewIdx];
                ResidentKeys.Add(Change.Key);
            }
            FResidencyEvent Event;
            Event.EntityId = Entity->EntityId;
            Event.Generation = Entity->Generation;
            Event.Revision = Entity->Revision;
            Event.OldTier = Entity->CurrentTier;
            Event.NewTier = Change.NewTier;
            Event.Location = Entity->Location;
            if (Entity->CurrentTier == ETier::None)
            {
                Event.Type = EEventType::EnterTier;
                ++Stats.Entered;
            }
            else if (Change.NewTier == ETier::None)
            {
                Event.Type = EEventType::EvictVisual;
                ++Stats.Evicted;
                ++Evictions;
            }
            else
            {
                Event.Type = EEventType::ChangeTier;
                ++Stats.Changed;
            }
            OutEvents.Add(Event);
            Entity->CurrentTier = Change.NewTier;
            Entity->PendingTier = Change.NewTier;
            Entity->PendingTime = 0.0f;
            Entity->PendingEpoch = CameraEpoch;
            ++Transitions;
        }
        return true;
    }
}
