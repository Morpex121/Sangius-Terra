// ARS-02 reusable static visual backend implementation (DEFAULT OFF, test-owner driven).
#include "ARS/ArsStaticVisualBackend.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"

namespace ArsStaticVisual
{
    static FString ModeName(EMode Mode)
    {
        switch (Mode)
        {
        case EMode::Individual: return TEXT("Individual");
        case EMode::ISM: return TEXT("ISM");
        case EMode::HISM: return TEXT("HISM");
        default: return TEXT("Unavailable");
        }
    }

    FArsStaticVisualBackend::FArsStaticVisualBackend()
    {
    }

    FArsStaticVisualBackend::~FArsStaticVisualBackend()
    {
        if (IsInGameThread())
        {
            Shutdown();
        }
    }

    void FArsStaticVisualBackend::Bump(const FString& Name, int32 Delta)
    {
        Counters.FindOrAdd(Name) += Delta;
    }

    void FArsStaticVisualBackend::AddProtectedUnsatisfied(const FString& EntityId)
    {
        ProtectedUnsatisfied.AddUnique(EntityId);
    }

    int32 FArsStaticVisualBackend::GetCounter(const FString& Name) const
    {
        const int32* Found = Counters.Find(Name);
        return Found ? *Found : 0;
    }

    bool FArsStaticVisualBackend::Initialize(UWorld* InWorld, const FCaps& InCaps, FString& OutError)
    {
        OutError.Reset();
        if (!IsInGameThread())
        {
            OutError = TEXT("NOT_GAME_THREAD");
            return false;
        }
        if (bActivated)
        {
            OutError = TEXT("ALREADY_INITIALIZED");
            return false;
        }
        if (!InWorld)
        {
            OutError = TEXT("NULL_WORLD");
            return false;
        }
        if (InCaps.MaxIndividualActors <= 0 || InCaps.MaxIndividualActors > HardMaxIndividualActors)
        {
            OutError = TEXT("INVALID_CAP_MAX_INDIVIDUAL_ACTORS");
            return false;
        }
        if (InCaps.MaxInstances <= 0 || InCaps.MaxInstances > HardMaxInstances)
        {
            OutError = TEXT("INVALID_CAP_MAX_INSTANCES");
            return false;
        }
        if (InCaps.MaxLogicalEntities <= 0 || InCaps.MaxLogicalEntities > HardMaxInstances)
        {
            OutError = TEXT("INVALID_CAP_MAX_LOGICAL_ENTITIES");
            return false;
        }
        if (InCaps.MaxGroups <= 0 || InCaps.MaxPendingQueue <= 0 || InCaps.MaxWorkPerFlush <= 0)
        {
            OutError = TEXT("INVALID_CAP_GROUPS_PENDING_WORK");
            return false;
        }
        WorldWeak = InWorld;
        Caps = InCaps;
        bActivated = true;
        bAutomaticActuator = false;
        ActuatorGrant = TEXT("NONE_IN_THIS_GATE");
        WorldId = FString::Printf(TEXT("world:%s"), *InWorld->GetName());
        Epoch = 1;
        LastSequence = 0;
        NextTokenId = 0;
        EvictHeap.Reset();
        EvictKeySet.Reset();
        Counters.Reset();
        DefaultRequestedMode = EMode::Individual;
        Bump(TEXT("initializations"));
        return true;
    }

    void FArsStaticVisualBackend::DestroyGroup(FGroup& Group)
    {
        if (AActor* Host = Group.HostActor.Get())
        {
            Host->Destroy();
        }
        Group.HostActor = nullptr;
        Group.Component = nullptr;
        Group.IndexToStableKey.Reset();
        Group.StableKeyToIndex.Reset();
    }

    void FArsStaticVisualBackend::CleanupEmptyGroup(const FString& GroupKey)
    {
        if (GroupKey.IsEmpty())
        {
            return;
        }
        if (FGroup* Group = Groups.Find(GroupKey))
        {
            if (Group->StableKeyToIndex.Num() == 0)
            {
                DestroyGroup(*Group);
                Groups.Remove(GroupKey);
                Bump(TEXT("groups_destroyed"));
            }
        }
    }

    void FArsStaticVisualBackend::DestroyEntryVisual(FEntry& Entry)
    {
        if (Entry.Mode == EMode::Individual)
        {
            if (AActor* Actor = Entry.IndividualActor.Get())
            {
                Bump(TEXT("individual_removed"));
                Actor->Destroy();
            }
            Entry.IndividualActor = nullptr;
            Entry.IndividualComponent = nullptr;
        }
        else if (Entry.Mode == EMode::ISM || Entry.Mode == EMode::HISM)
        {
            if (FGroup* Group = Groups.Find(Entry.GroupKey))
            {
                if (Entry.InstanceIndex != INDEX_NONE)
                {
                    const int32 Index = Entry.InstanceIndex;
                    const int32 LastIndex = Group->IndexToStableKey.Num() - 1;
                    if (UInstancedStaticMeshComponent* Comp = Group->Component.Get())
                    {
                        if (Comp->IsValidInstance(Index))
                        {
                            Comp->RemoveInstance(Index);
                            Bump(TEXT("instances_removed"));
                        }
                    }
                    Group->StableKeyToIndex.Remove(Entry.StableKey);
                    Group->IndexToStableKey.Remove(Index);
                    // Remove-at-swap contract: last instance moves into removed index (SetRemoveSwap enforced).
                    if (Index != LastIndex && LastIndex >= 0)
                    {
                        if (FString MovedKey; Group->IndexToStableKey.RemoveAndCopyValue(LastIndex, MovedKey))
                        {
                            Group->IndexToStableKey.Add(Index, MovedKey);
                            Group->StableKeyToIndex.Add(MovedKey, Index);
                            if (FEntry* MovedEntry = Entries.Find(MovedKey))
                            {
                                MovedEntry->InstanceIndex = Index;
                            }
                        }
                    }
                }
            }
            Entry.InstanceIndex = INDEX_NONE;
            CleanupEmptyGroup(Entry.GroupKey);
        }
        Entry.IndividualActor = nullptr;
        Entry.IndividualComponent = nullptr;
    }

    void FArsStaticVisualBackend::Shutdown()
    {
        if (!IsInGameThread())
        {
            return;
        }
        PendingOps.Reset();
        PendingKeyToToken.Reset();
        PendingOrder.Reset();
        PendingOrderHead = 0;
        for (TPair<FString, FEntry>& Pair : Entries)
        {
            DestroyEntryVisual(Pair.Value);
        }
        for (TPair<FString, FGroup>& Pair : Groups)
        {
            DestroyGroup(Pair.Value);
        }
        Entries.Reset();
        Groups.Reset();
        PendingOps.Reset();
        PendingKeyToToken.Reset();
        PendingOrder.Reset();
        PendingOrderHead = 0;
        EvictHeap.Reset();
        EvictKeySet.Reset();
        ManualOverrides.Reset();
        KnownTombstones.Reset();
        ProtectedUnsatisfied.Reset();
        AcceptedEntities.Reset();
        AcceptedTombstones.Reset();
        WorldWeak.Reset();
        bActivated = false;
        Bump(TEXT("shutdowns"));
    }

    FString FArsStaticVisualBackend::MakeStableKey(const FString& InWorldId, int32 InEpoch, const FString& EntityId) const
    {
        return FString::Printf(TEXT("%s|e%d|%s"), *InWorldId, InEpoch, *EntityId);
    }

    FString FArsStaticVisualBackend::BuildGroupKey(const FEntitySpec& Entity, EMode Mode) const
    {
        const FString OverrideName = Entity.MeshOverride.IsValid() ? Entity.MeshOverride->GetName() : FString(TEXT("none"));
        return FString::Printf(TEXT("%s|mesh=%s|override=%s|mat=%s|shadow=%d|vis=%d|owner=%s|static=%d"),
            *ModeName(Mode), *Entity.MeshPath, *OverrideName, *Entity.MaterialPath, Entity.bCastShadow ? 1 : 0,
            Entity.bVisible ? 1 : 0, *Entity.OwnerGroup, Entity.bStaticGeometry ? 1 : 0);
    }

    FEntitySpec FArsStaticVisualBackend::SpecFromEntry(const FEntry& Entry) const
    {
        FEntitySpec Spec;
        Spec.EntityId = Entry.EntityId;
        Spec.Generation = Entry.Generation;
        Spec.VisualRevision = Entry.VisualRevision;
        Spec.MeshPath = Entry.MeshPath;
        Spec.MaterialPath = Entry.MaterialPath;
        Spec.Transform = Entry.Transform;
        Spec.AllowedModes = Entry.AllowedModes;
        Spec.bProtected = Entry.bProtected;
        Spec.bStaticGeometry = Entry.bStaticGeometry;
        Spec.bCastShadow = Entry.bCastShadow;
        Spec.bVisible = Entry.bVisible;
        Spec.OwnerGroup = Entry.OwnerGroup;
        Spec.MeshOverride = Entry.MeshOverride;
        return Spec;
    }

    TArray<FString> FArsStaticVisualBackend::SortedStableKeys() const
    {
        TArray<FString> Keys;
        Entries.GetKeys(Keys);
        Keys.Sort();
        return Keys;
    }

    TArray<FString> FArsStaticVisualBackend::SortedGroupKeys() const
    {
        TArray<FString> Keys;
        Groups.GetKeys(Keys);
        Keys.Sort();
        return Keys;
    }

    const FEntry* FArsStaticVisualBackend::FindEntry(const FString& EntityId) const
    {
        return Entries.Find(MakeKey(EntityId));
    }

    const FEntry* FArsStaticVisualBackend::FindEntryByStableKey(const FString& StableKey) const
    {
        return Entries.Find(StableKey);
    }

    FString FArsStaticVisualBackend::GetStableKeyForInstance(const FString& GroupKey, int32 InstanceIndex) const
    {
        const FGroup* Group = Groups.Find(GroupKey);
        if (!Group)
        {
            return FString();
        }
        const FString* Found = Group->IndexToStableKey.Find(InstanceIndex);
        return Found ? *Found : FString();
    }

    const FEntry* FArsStaticVisualBackend::ResolveByInstance(const FString& GroupKey, int32 InstanceIndex) const
    {
        const FGroup* Group = Groups.Find(GroupKey);
        if (!Group)
        {
            return nullptr;
        }
        const FString* Key = Group->IndexToStableKey.Find(InstanceIndex);
        if (!Key)
        {
            return nullptr;
        }
        const FEntry* Entry = Entries.Find(*Key);
        if (!Entry || Entry->Status != EStatus::Active || Entry->GroupKey != GroupKey || Entry->InstanceIndex != InstanceIndex)
        {
            return nullptr;
        }
        return Entry;
    }

    TMap<int32, FString> FArsStaticVisualBackend::GetGroupInstanceMap(const FString& GroupKey) const
    {
        if (const FGroup* Group = Groups.Find(GroupKey))
        {
            return Group->IndexToStableKey;
        }
        return TMap<int32, FString>();
    }

    int32 FArsStaticVisualBackend::GetTotalInstanceMappingCount() const
    {
        int32 Count = 0;
        for (const TPair<FString, FGroup>& Pair : Groups)
        {
            Count += Pair.Value.IndexToStableKey.Num();
        }
        return Count;
    }

    UInstancedStaticMeshComponent* FArsStaticVisualBackend::GetGroupComponent(const FString& GroupKey) const
    {
        const FGroup* Group = Groups.Find(GroupKey);
        return Group ? Group->Component.Get() : nullptr;
    }

    int32 FArsStaticVisualBackend::GetGroupCount() const
    {
        int32 Count = 0;
        for (const TPair<FString, FGroup>& Pair : Groups)
        {
            if (Pair.Value.StableKeyToIndex.Num() > 0)
            {
                ++Count;
            }
        }
        return Count;
    }

    FString FArsStaticVisualBackend::GetAcceptedAuthoritativeDigest() const
    {
        TArray<FEntitySpec> Sorted = AcceptedEntities;
        Sorted.Sort([](const FEntitySpec& A, const FEntitySpec& B) { return A.EntityId < B.EntityId; });
        TArray<FString> SortedTomb = AcceptedTombstones;
        SortedTomb.Sort();
        FString Digest;
        for (const FEntitySpec& Entity : Sorted)
        {
            const FString OverrideName = Entity.MeshOverride.IsValid() ? Entity.MeshOverride->GetName() : FString(TEXT("none"));
            Digest += FString::Printf(TEXT("%s|g%d|v%d|p%d|s%d|sh%d|vis%d|%s|%s|%s|override=%s|loc=%.3f,%.3f,%.3f|rot=%.3f,%.3f,%.3f|scale=%.3f,%.3f,%.3f|modes="),
                *Entity.EntityId, Entity.Generation, Entity.VisualRevision, Entity.bProtected ? 1 : 0,
                Entity.bStaticGeometry ? 1 : 0, Entity.bCastShadow ? 1 : 0, Entity.bVisible ? 1 : 0,
                *Entity.MeshPath, *Entity.MaterialPath, *Entity.OwnerGroup, *OverrideName,
                Entity.Transform.GetLocation().X, Entity.Transform.GetLocation().Y, Entity.Transform.GetLocation().Z,
                Entity.Transform.Rotator().Pitch, Entity.Transform.Rotator().Yaw, Entity.Transform.Rotator().Roll,
                Entity.Transform.GetScale3D().X, Entity.Transform.GetScale3D().Y, Entity.Transform.GetScale3D().Z);
            for (EMode Mode : Entity.AllowedModes)
            {
                Digest += FString::Printf(TEXT("%d,"), static_cast<int32>(Mode));
            }
            Digest += TEXT(";");
        }
        for (const FString& Tomb : SortedTomb)
        {
            Digest += FString::Printf(TEXT("T:%s;"), *Tomb);
        }
        return Digest;
    }

    int32 FArsStaticVisualBackend::GetActiveVisualCount() const
    {
        int32 Count = 0;
        for (const TPair<FString, FEntry>& Pair : Entries)
        {
            if (Pair.Value.Status == EStatus::Active)
            {
                ++Count;
            }
        }
        return Count;
    }

    bool FArsStaticVisualBackend::IsModeAllowed(const FEntitySpec& Entity, EMode Mode) const
    {
        if (Mode == EMode::Unavailable)
        {
            return true;
        }
        return Entity.AllowedModes.Contains(Mode);
    }

    EMode FArsStaticVisualBackend::ResolveRequestedMode(const FEntitySpec& Entity, const FString& Key) const
    {
        if (const EMode* Manual = ManualOverrides.Find(Key))
        {
            if (*Manual == EMode::Unavailable || IsModeAllowed(Entity, *Manual))
            {
                return *Manual;
            }
        }
        if (DefaultRequestedMode == EMode::Unavailable)
        {
            return EMode::Unavailable;
        }
        if (IsModeAllowed(Entity, DefaultRequestedMode))
        {
            return DefaultRequestedMode;
        }
        if (IsModeAllowed(Entity, EMode::Individual)) { return EMode::Individual; }
        if (IsModeAllowed(Entity, EMode::ISM)) { return EMode::ISM; }
        if (IsModeAllowed(Entity, EMode::HISM)) { return EMode::HISM; }
        return EMode::Unavailable;
    }

    void FArsStaticVisualBackend::PushEvictCandidate(const FString& StableKey)
    {
        if (EvictKeySet.Contains(StableKey))
        {
            return;
        }
        EvictKeySet.Add(StableKey);
        EvictHeap.Add(StableKey);
        int32 Index = EvictHeap.Num() - 1;
        while (Index > 0)
        {
            const int32 Parent = (Index - 1) / 2;
            if (EvictHeap[Parent] < EvictHeap[Index])
            {
                EvictHeap.Swap(Parent, Index);
                Index = Parent;
            }
            else
            {
                break;
            }
        }
    }

    FString FArsStaticVisualBackend::PopEvictCandidate()
    {
        FString Top = EvictHeap[0];
        const FString Last = EvictHeap.Last();
        EvictHeap.RemoveAt(EvictHeap.Num() - 1);
        if (EvictHeap.Num() > 0)
        {
            EvictHeap[0] = Last;
            int32 Index = 0;
            const int32 Count = EvictHeap.Num();
            while (true)
            {
                const int32 Left = Index * 2 + 1;
                const int32 Right = Left + 1;
                int32 Largest = Index;
                if (Left < Count && EvictHeap[Largest] < EvictHeap[Left]) { Largest = Left; }
                if (Right < Count && EvictHeap[Largest] < EvictHeap[Right]) { Largest = Right; }
                if (Largest == Index) { break; }
                EvictHeap.Swap(Index, Largest);
                Index = Largest;
            }
        }
        return Top;
    }

    bool FArsStaticVisualBackend::EvictDeterministicOptional(FString& OutEvictedKey)
    {
        // Lazy max-heap: stale/deferred/protected duplicates are skipped; deterministic by StableKey.
        while (EvictHeap.Num() > 0)
        {
            const FString CandidateKey = PopEvictCandidate();
            EvictKeySet.Remove(CandidateKey);
            FEntry* Victim = Entries.Find(CandidateKey);
            if (!Victim || Victim->bProtected || (Victim->Status != EStatus::Active && Victim->Status != EStatus::Pending))
            {
                continue;
            }
            CancelPendingForKey(CandidateKey);
            DestroyEntryVisual(*Victim);
            Victim->Status = EStatus::Deferred;
            Bump(TEXT("optional_evicted"));
            OutEvictedKey = CandidateKey;
            return true;
        }
        return false;
    }

    void FArsStaticVisualBackend::AddPendingOp(const FPendingOp& Op)
    {
        PendingOps.Add(Op.TokenId, Op);
        PendingKeyToToken.Add(Op.StableKey, Op.TokenId);
        PendingOrder.Add(Op.TokenId);
        const int32 LiveSpan = PendingOrder.Num() - PendingOrderHead;
        if (LiveSpan > 4096 && LiveSpan > PendingOps.Num() * 2)
        {
            CompactPendingOrder();
        }
    }

    void FArsStaticVisualBackend::RemovePendingOp(int64 TokenId)
    {
        if (const FPendingOp* Found = PendingOps.Find(TokenId))
        {
            if (int64* KeyToken = PendingKeyToToken.Find(Found->StableKey))
            {
                if (*KeyToken == TokenId)
                {
                    PendingKeyToToken.Remove(Found->StableKey);
                }
            }
            PendingOps.Remove(TokenId);
        }
    }

    void FArsStaticVisualBackend::CompactPendingOrder()
    {
        TArray<int64> Filtered;
        Filtered.Reserve(PendingOps.Num());
        for (int32 i = PendingOrderHead; i < PendingOrder.Num(); ++i)
        {
            const int64 Token = PendingOrder[i];
            if (PendingOps.Contains(Token))
            {
                Filtered.Add(Token);
            }
        }
        PendingOrder = MoveTemp(Filtered);
        PendingOrderHead = 0;
    }

    void FArsStaticVisualBackend::CancelPendingForKey(const FString& StableKey)
    {
        if (const int64* Token = PendingKeyToToken.Find(StableKey))
        {
            const int64 TokenId = *Token;
            RemovePendingOp(TokenId);
        }
    }

    bool FArsStaticVisualBackend::ValidateSnapshot(const FSnapshot& Snapshot, FString& OutReason) const
    {
        OutReason.Reset();
        if (Snapshot.SchemaVersion != TEXT("ars.static.snapshot.v1"))
        {
            OutReason = TEXT("WRONG_SCHEMA");
            return false;
        }
        if (Snapshot.WorldId != WorldId || Snapshot.Epoch != Epoch)
        {
            OutReason = TEXT("WRONG_WORLD_OR_EPOCH");
            return false;
        }
        if (Snapshot.Sequence <= LastSequence)
        {
            OutReason = TEXT("STALE_SEQUENCE");
            return false;
        }
        if (Snapshot.Entities.Num() > Caps.MaxLogicalEntities)
        {
            OutReason = TEXT("ENTITY_CAP_EXCEEDED");
            return false;
        }
        if (Snapshot.Tombstones.Num() > Caps.MaxLogicalEntities)
        {
            OutReason = TEXT("TOMBSTONE_CAP_EXCEEDED");
            return false;
        }
        TSet<FString> Seen;
        TSet<FString> SnapshotTombstones;
        for (const FString& Tomb : Snapshot.Tombstones)
        {
            if (Tomb.IsEmpty())
            {
                OutReason = TEXT("MALFORMED_TOMBSTONE");
                return false;
            }
            SnapshotTombstones.Add(Tomb);
        }
        for (const FEntitySpec& Entity : Snapshot.Entities)
        {
            if (Entity.EntityId.IsEmpty())
            {
                OutReason = TEXT("MALFORMED_ENTITY_ID");
                return false;
            }
            if (Seen.Contains(Entity.EntityId))
            {
                OutReason = TEXT("DUPLICATE_ENTITY_ID");
                return false;
            }
            Seen.Add(Entity.EntityId);
            if (SnapshotTombstones.Contains(Entity.EntityId) || KnownTombstones.Contains(Entity.EntityId))
            {
                OutReason = TEXT("TOMBSTONED_NO_REGEN");
                return false;
            }
            if (Entity.Generation < 0 || Entity.VisualRevision < 0)
            {
                OutReason = TEXT("INVALID_REVISION");
                return false;
            }
            if (Entity.AllowedModes.Num() == 0)
            {
                OutReason = TEXT("EMPTY_ALLOWED_MODES");
                return false;
            }
        }
        return true;
    }

    bool FArsStaticVisualBackend::ApplySnapshot(const FSnapshot& Snapshot, FString& OutReason)
    {
        OutReason.Reset();
        if (!IsInGameThread())
        {
            OutReason = TEXT("NOT_GAME_THREAD");
            return false;
        }
        if (!bActivated || !WorldWeak.IsValid())
        {
            OutReason = TEXT("NOT_INITIALIZED");
            return false;
        }
        if (!ValidateSnapshot(Snapshot, OutReason))
        {
            Bump(TEXT("snapshots_rejected"));
            return false;
        }
        LastSequence = Snapshot.Sequence;
        AcceptedEntities = Snapshot.Entities;
        AcceptedTombstones = Snapshot.Tombstones;
        Bump(TEXT("snapshots_applied"));

        for (const FString& TombEntity : Snapshot.Tombstones)
        {
            const FString Key = MakeKey(TombEntity);
            CancelPendingForKey(Key);
            if (FEntry* Old = Entries.Find(Key))
            {
                DestroyEntryVisual(*Old);
                Entries.Remove(Key);
                Bump(TEXT("tombstones_removed"));
            }
            ManualOverrides.Remove(Key);
            KnownTombstones.Add(TombEntity);
        }

        // O(N) removal check using id set.
        TSet<FString> SnapshotIds;
        SnapshotIds.Reserve(Snapshot.Entities.Num());
        for (const FEntitySpec& Entity : Snapshot.Entities)
        {
            SnapshotIds.Add(Entity.EntityId);
        }
        TArray<FString> ExistingKeys = SortedStableKeys();
        for (const FString& Key : ExistingKeys)
        {
            const FEntry* E = Entries.Find(Key);
            if (E && !SnapshotIds.Contains(E->EntityId))
            {
                CancelPendingForKey(Key);
                DestroyEntryVisual(Entries[Key]);
                Entries.Remove(Key);
                ManualOverrides.Remove(Key);
                Bump(TEXT("entries_removed"));
            }
        }

        // Running reservation counters make admission O(N) (no per-entity full scan).
        int32 ReservedEntities = 0;
        int32 ReservedIndividuals = 0;
        int32 ReservedInstances = 0;
        TMap<FString, int32> ReservedGroups;
        for (const TPair<FString, FEntry>& Pair : Entries)
        {
            const FEntry& E = Pair.Value;
            if (E.Status == EStatus::Active || E.Status == EStatus::Pending)
            {
                ++ReservedEntities;
                if (E.Mode == EMode::Individual) { ++ReservedIndividuals; }
                if (E.Mode == EMode::ISM || E.Mode == EMode::HISM)
                {
                    ++ReservedInstances;
                    ReservedGroups.FindOrAdd(E.GroupKey) += 1;
                }
            }
        }

        ProtectedUnsatisfied.Reset();
        TArray<const FEntitySpec*> Sorted;
        Sorted.Reserve(Snapshot.Entities.Num());
        for (const FEntitySpec& Entity : Snapshot.Entities)
        {
            Sorted.Add(&Entity);
        }
        Sorted.Sort([](const FEntitySpec& A, const FEntitySpec& B)
        {
            if (A.bProtected != B.bProtected) { return A.bProtected; }
            return A.EntityId < B.EntityId;
        });

        auto RemoveReservation = [&ReservedEntities, &ReservedIndividuals, &ReservedInstances, &ReservedGroups](const FEntry& E)
        {
            if (E.Status != EStatus::Active && E.Status != EStatus::Pending) { return; }
            --ReservedEntities;
            if (E.Mode == EMode::Individual) { --ReservedIndividuals; }
            if (E.Mode == EMode::ISM || E.Mode == EMode::HISM)
            {
                --ReservedInstances;
                int32& Count = ReservedGroups.FindOrAdd(E.GroupKey);
                --Count;
                if (Count <= 0) { ReservedGroups.Remove(E.GroupKey); }
            }
        };
        auto AddReservation = [&ReservedEntities, &ReservedIndividuals, &ReservedInstances, &ReservedGroups](EMode Mode, const FString& GroupKey)
        {
            ++ReservedEntities;
            if (Mode == EMode::Individual) { ++ReservedIndividuals; }
            if (Mode == EMode::ISM || Mode == EMode::HISM)
            {
                ++ReservedInstances;
                ReservedGroups.FindOrAdd(GroupKey) += 1;
            }
        };

        for (const FEntitySpec* Entity : Sorted)
        {
            const FString Key = MakeKey(Entity->EntityId);
            FEntry* Existing = Entries.Find(Key);
            const bool bIsNew = Existing == nullptr;
            if (bIsNew)
            {
                FEntry Fresh;
                Fresh.StableKey = Key;
                Fresh.EntityId = Entity->EntityId;
                Fresh.WorldId = WorldId;
                Fresh.Epoch = Epoch;
                Existing = &Entries.Add(Key, Fresh);
                Bump(TEXT("entries_created"));
            }
            FEntry& Entry = *Existing;
            const EMode OldMode = Entry.Mode;
            const EStatus OldStatus = Entry.Status;
            const FString OldGroupKey = Entry.GroupKey;
            const bool bRevisionChanged = Entry.Generation != Entity->Generation || Entry.VisualRevision != Entity->VisualRevision;
            const bool bContentChanged = Entry.MeshPath != Entity->MeshPath || Entry.MaterialPath != Entity->MaterialPath
                || !Entry.Transform.Equals(Entity->Transform, 0.0001) || Entry.bCastShadow != Entity->bCastShadow
                || Entry.bVisible != Entity->bVisible || Entry.OwnerGroup != Entity->OwnerGroup
                || Entry.AllowedModes != Entity->AllowedModes || Entry.bProtected != Entity->bProtected
                || Entry.bStaticGeometry != Entity->bStaticGeometry
                || Entry.MeshOverride.Get() != Entity->MeshOverride.Get();
            const bool bWasReserved = !bIsNew && (OldStatus == EStatus::Active || OldStatus == EStatus::Pending);
            if (bWasReserved)
            {
                RemoveReservation(Entry);
            }

            Entry.EntityId = Entity->EntityId;
            Entry.Generation = Entity->Generation;
            Entry.VisualRevision = Entity->VisualRevision;
            Entry.Transform = Entity->Transform;
            Entry.MeshPath = Entity->MeshPath;
            Entry.MaterialPath = Entity->MaterialPath;
            Entry.AllowedModes = Entity->AllowedModes;
            Entry.bProtected = Entity->bProtected;
            Entry.bStaticGeometry = Entity->bStaticGeometry;
            Entry.bCastShadow = Entity->bCastShadow;
            Entry.bVisible = Entity->bVisible;
            Entry.OwnerGroup = Entity->OwnerGroup;
            Entry.MeshOverride = Entity->MeshOverride;

            if (!bIsNew && !bRevisionChanged && !bContentChanged && (OldStatus == EStatus::Active || OldStatus == EStatus::Pending))
            {
                // Unchanged existing entry: keep active visual/pending op; no queue churn.
                if (bWasReserved) { AddReservation(OldMode, OldGroupKey); }
                continue;
            }

            CancelPendingForKey(Key);
            if (!Entity->bStaticGeometry)
            {
                DestroyEntryVisual(Entry);
                Entry.Mode = EMode::Unavailable;
                Entry.GroupKey = FString();
                Entry.Status = EStatus::RejectedMutable;
                Bump(TEXT("mutable_rejected"));
                continue;
            }

            const EMode Desired = ResolveRequestedMode(*Entity, Key);
            const FString NewGroupKey = (Desired == EMode::ISM || Desired == EMode::HISM)
                ? BuildGroupKey(*Entity, Desired) : FString();
            if (Desired == EMode::Unavailable)
            {
                DestroyEntryVisual(Entry);
                Entry.Mode = EMode::Unavailable;
                Entry.GroupKey = FString();
                Entry.Status = EStatus::Unavailable;
                Bump(TEXT("unavailable_mode"));
                if (Entry.bProtected) { AddProtectedUnsatisfied(Entry.EntityId); }
                continue;
            }
            if (!bIsNew && (OldMode != Desired || OldGroupKey != NewGroupKey))
            {
                DestroyEntryVisual(Entry);
            }
            Entry.Mode = Desired;
            Entry.GroupKey = NewGroupKey;

            const FCaps LocalCaps = Caps;
            auto IsOver = [&ReservedEntities, &ReservedIndividuals, &ReservedInstances, &ReservedGroups, LocalCaps, Desired, &NewGroupKey]() -> bool
            {
                if (ReservedEntities + 1 > LocalCaps.MaxLogicalEntities) { return true; }
                if (Desired == EMode::Individual && ReservedIndividuals + 1 > LocalCaps.MaxIndividualActors) { return true; }
                if (Desired != EMode::Individual)
                {
                    if (ReservedInstances + 1 > LocalCaps.MaxInstances) { return true; }
                    const int32 GroupsAfter = ReservedGroups.Num() + (ReservedGroups.Contains(NewGroupKey) ? 0 : 1);
                    if (GroupsAfter > LocalCaps.MaxGroups) { return true; }
                }
                return false;
            };
            bool bOver = IsOver();
            if (bOver && Entry.bProtected)
            {
                FString Evicted;
                while (bOver && EvictDeterministicOptional(Evicted))
                {
                    if (const FEntry* Victim = Entries.Find(Evicted))
                    {
                        // Victim was changed to Deferred by eviction; decrement its previously held reservation.
                        --ReservedEntities;
                        if (Victim->Mode == EMode::Individual) { --ReservedIndividuals; }
                        if (Victim->Mode == EMode::ISM || Victim->Mode == EMode::HISM)
                        {
                            --ReservedInstances;
                            if (int32* Count = ReservedGroups.Find(Victim->GroupKey))
                            {
                                --(*Count);
                                if (*Count <= 0) { ReservedGroups.Remove(Victim->GroupKey); }
                            }
                        }
                    }
                    bOver = IsOver();
                }
            }
            if (bOver)
            {
                DestroyEntryVisual(Entry);
                Entry.InstanceIndex = INDEX_NONE;
                if (Entry.bProtected)
                {
                    Entry.Status = EStatus::ProtectedOverCap;
                    AddProtectedUnsatisfied(Entry.EntityId);
                    Bump(TEXT("protected_over_cap"));
                }
                else
                {
                    Entry.Status = EStatus::Deferred;
                    Bump(TEXT("deferred_capacity"));
                }
                continue;
            }
            if (PendingOps.Num() >= Caps.MaxPendingQueue)
            {
                DestroyEntryVisual(Entry);
                Entry.InstanceIndex = INDEX_NONE;
                Entry.Status = EStatus::QueueRejected;
                if (Entry.bProtected) { AddProtectedUnsatisfied(Entry.EntityId); }
                Bump(TEXT("queue_rejected"));
                continue;
            }
            ++NextTokenId;
            FPendingOp Op;
            Op.TokenId = NextTokenId;
            Op.StableKey = Key;
            Op.EntityId = Entity->EntityId;
            Op.Generation = Entity->Generation;
            Op.VisualRevision = Entity->VisualRevision;
            Op.Mode = Desired;
            Entry.LastTokenId = Op.TokenId;
            Entry.Status = EStatus::Pending;
            AddPendingOp(Op);
            if (!Entry.bProtected) { PushEvictCandidate(Entry.StableKey); }
            AddReservation(Desired, NewGroupKey);
            Bump(TEXT("pending_enqueued"));
            if (!bIsNew && (bRevisionChanged || bContentChanged))
            {
                Bump(TEXT("invalidations"));
            }
        }
        return true;
    }

    bool FArsStaticVisualBackend::EnsureGroup(FEntry& Entry, FString& OutError)
    {
        OutError.Reset();
        if (FGroup* Existing = Groups.Find(Entry.GroupKey))
        {
            if (Existing->Component.IsValid() && Existing->HostActor.IsValid())
            {
                return true;
            }
            DestroyGroup(*Existing);
            Groups.Remove(Entry.GroupKey);
        }
        if (Groups.Num() >= Caps.MaxGroups)
        {
            OutError = TEXT("GROUP_CAP");
            return false;
        }
        UWorld* World = WorldWeak.Get();
        if (!World)
        {
            OutError = TEXT("NO_WORLD");
            return false;
        }
        UStaticMesh* Mesh = Entry.MeshOverride.Get();
        if (!Mesh) { Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *Entry.MeshPath)); }
        UMaterialInterface* Material = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *Entry.MaterialPath));
        if (!Mesh || !Material)
        {
            OutError = Mesh ? TEXT("MISSING_MATERIAL") : TEXT("MISSING_MESH");
            return false;
        }
        AActor* Host = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
        if (!Host)
        {
            OutError = TEXT("SPAWN_GROUP_HOST_FAILED");
            return false;
        }
        UInstancedStaticMeshComponent* Comp = Entry.Mode == EMode::HISM
            ? static_cast<UInstancedStaticMeshComponent*>(NewObject<UHierarchicalInstancedStaticMeshComponent>(Host))
            : NewObject<UInstancedStaticMeshComponent>(Host);
        Host->SetRootComponent(Comp);
        Comp->SetStaticMesh(Mesh);
        Comp->SetMaterial(0, Material);
        Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Comp->SetCastShadow(Entry.bCastShadow);
        Comp->SetVisibility(Entry.bVisible);
        Comp->SetRemoveSwap(); // explicit remove-at-swap contract used by our index->key reverse map
        Comp->RegisterComponent();
        FGroup NewGroup;
        NewGroup.GroupKey = Entry.GroupKey;
        NewGroup.Mode = Entry.Mode;
        NewGroup.MeshPath = Entry.MeshPath;
        NewGroup.MaterialPath = Entry.MaterialPath;
        NewGroup.bCastShadow = Entry.bCastShadow;
        NewGroup.bVisible = Entry.bVisible;
        NewGroup.OwnerGroup = Entry.OwnerGroup;
        NewGroup.HostActor = Host;
        NewGroup.Component = Comp;
        Groups.Add(Entry.GroupKey, NewGroup);
        Bump(TEXT("groups_created"));
        return true;
    }

    bool FArsStaticVisualBackend::ApplyOperation(const FPendingOp& Op, FString& OutError)
    {
        OutError.Reset();
        UWorld* World = WorldWeak.Get();
        if (!World)
        {
            OutError = TEXT("NO_WORLD");
            return false;
        }
        FEntry* Entry = Entries.Find(Op.StableKey);
        if (!Entry || Entry->Status != EStatus::Pending || Entry->Generation != Op.Generation
            || Entry->VisualRevision != Op.VisualRevision || Entry->Mode != Op.Mode)
        {
            OutError = TEXT("STALE_OR_MISSING_ENTRY");
            return false;
        }
        UStaticMesh* Mesh = Entry->MeshOverride.Get();
        if (!Mesh) { Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *Entry->MeshPath)); }
        UMaterialInterface* Material = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *Entry->MaterialPath));
        if (!Mesh || !Material)
        {
            OutError = Mesh ? TEXT("MISSING_MATERIAL") : TEXT("MISSING_MESH");
            Bump(TEXT("missing_asset"));
            return false;
        }
        if (Entry->Mode == EMode::Individual)
        {
            if (Entry->IndividualComponent.IsValid() && Entry->IndividualActor.IsValid())
            {
                UStaticMeshComponent* Comp = Entry->IndividualComponent.Get();
                AActor* Actor = Entry->IndividualActor.Get();
                Comp->SetStaticMesh(Mesh);
                Comp->SetMaterial(0, Material);
                Comp->SetCastShadow(Entry->bCastShadow);
                Comp->SetVisibility(Entry->bVisible);
                Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Comp->SetForcedLodModel(Entry->ForcedLodModel);
                Actor->SetActorTransform(Entry->Transform, false, nullptr, ETeleportType::TeleportPhysics);
                Entry->Status = EStatus::Active;
                Bump(TEXT("visuals_updated"));
                return true;
            }
            if (AActor* Old = Entry->IndividualActor.Get())
            {
                Old->Destroy();
            }
            AActor* Actor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
            if (!Actor)
            {
                OutError = TEXT("SPAWN_ACTOR_FAILED");
                return false;
            }
            UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Actor);
            Actor->SetRootComponent(Comp);
            Comp->SetStaticMesh(Mesh);
            Comp->SetMaterial(0, Material);
            Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Comp->SetCastShadow(Entry->bCastShadow);
            Comp->SetVisibility(Entry->bVisible);
            Comp->SetForcedLodModel(Entry->ForcedLodModel);
            Comp->RegisterComponent();
            Actor->SetActorTransform(Entry->Transform, false, nullptr, ETeleportType::TeleportPhysics);
            Entry->IndividualActor = Actor;
            Entry->IndividualComponent = Comp;
            Entry->Status = EStatus::Active;
            Bump(TEXT("visuals_created"));
            return true;
        }
        if (Entry->Mode == EMode::ISM || Entry->Mode == EMode::HISM)
        {
            if (!EnsureGroup(*Entry, OutError))
            {
                return false;
            }
            FGroup& Group = Groups[Entry->GroupKey];
            UInstancedStaticMeshComponent* Comp = Group.Component.Get();
            if (!Comp)
            {
                OutError = TEXT("GROUP_COMPONENT_NULL");
                return false;
            }
            const int32* MappedIndex = Group.StableKeyToIndex.Find(Entry->StableKey);
            if (MappedIndex && *MappedIndex == Entry->InstanceIndex && Comp->IsValidInstance(Entry->InstanceIndex))
            {
                Comp->UpdateInstanceTransform(Entry->InstanceIndex, Entry->Transform, false, true, true);
                Group.bCastShadow = Entry->bCastShadow;
                Group.bVisible = Entry->bVisible;
                Comp->SetCastShadow(Entry->bCastShadow);
                Comp->SetVisibility(Entry->bVisible);
                Entry->Status = EStatus::Active;
                Bump(TEXT("visuals_updated"));
                return true;
            }
            const int32 NewIndex = Comp->AddInstance(Entry->Transform, false);
            if (NewIndex == INDEX_NONE || NewIndex < 0)
            {
                OutError = TEXT("ADD_INSTANCE_FAILED");
                return false;
            }
            if (Group.IndexToStableKey.Contains(NewIndex) || Group.StableKeyToIndex.Contains(Entry->StableKey))
            {
                Comp->RemoveInstance(NewIndex);
                OutError = TEXT("INSTANCE_INDEX_COLLISION");
                return false;
            }
            Entry->InstanceIndex = NewIndex;
            Group.IndexToStableKey.Add(NewIndex, Entry->StableKey);
            Group.StableKeyToIndex.Add(Entry->StableKey, NewIndex);
            Entry->Status = EStatus::Active;
            Bump(TEXT("visuals_created"));
            return true;
        }
        OutError = TEXT("UNSUPPORTED_MODE");
        return false;
    }

    int32 FArsStaticVisualBackend::Flush(int32 WorkBudget)
    {
        if (!IsInGameThread() || !bActivated || !WorldWeak.IsValid())
        {
            return 0;
        }
        int32 Budget = WorkBudget > 0 ? WorkBudget : Caps.MaxWorkPerFlush;
        Budget = FMath::Min(Budget, Caps.MaxWorkPerFlush);
        int32 Processed = 0;
        while (Processed < Budget && PendingOps.Num() > 0)
        {
            while (PendingOrderHead < PendingOrder.Num() && !PendingOps.Contains(PendingOrder[PendingOrderHead]))
            {
                ++PendingOrderHead;
            }
            if (PendingOrderHead >= PendingOrder.Num())
            {
                break;
            }
            const int64 Token = PendingOrder[PendingOrderHead++];
            const FPendingOp* Found = PendingOps.Find(Token);
            if (!Found)
            {
                continue;
            }
            const FPendingOp Op = *Found;
            RemovePendingOp(Token);
            FString Error;
            if (!ApplyOperation(Op, Error))
            {
                FEntry* Entry = Entries.Find(Op.StableKey);
                if (Entry && Entry->LastTokenId == Op.TokenId)
                {
                    DestroyEntryVisual(*Entry);
                    Entry->Status = EStatus::Unavailable;
                    if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
                    if (Error == TEXT("STALE_OR_MISSING_ENTRY"))
                    {
                        Bump(TEXT("stale_dropped"));
                    }
                    else
                    {
                        Bump(TEXT("errors"));
                        if (!Error.IsEmpty()) { Counters.FindOrAdd(Error) += 1; }
                    }
                }
            }
            else
            {
                Bump(TEXT("pending_processed"));
            }
            ++Processed;
        }
        if (PendingOrderHead >= 1024 && PendingOrderHead * 2 >= PendingOrder.Num())
        {
            CompactPendingOrder();
        }
        if (PendingOps.Num() == 0)
        {
            PendingOrder.Reset();
            PendingOrderHead = 0;
        }
        return Processed;
    }

    bool FArsStaticVisualBackend::CompletePending(int64 TokenId, bool bSuccess, FString& OutResult)
    {
        OutResult.Reset();
        if (!IsInGameThread() || !bActivated)
        {
            OutResult = TEXT("NOT_ACTIVE_OR_NOT_GAME_THREAD");
            return false;
        }
        const FPendingOp* Found = PendingOps.Find(TokenId);
        if (!Found)
        {
            OutResult = TEXT("DROPPED_CANCELLED_OR_UNKNOWN");
            Bump(TEXT("stale_dropped"));
            return false;
        }
        const FPendingOp Op = *Found;
        RemovePendingOp(TokenId);
        FEntry* Entry = Entries.Find(Op.StableKey);
        const bool bEntryMatches = Entry && Entry->LastTokenId == Op.TokenId && Entry->Status == EStatus::Pending
            && Entry->Generation == Op.Generation && Entry->VisualRevision == Op.VisualRevision && Entry->Mode == Op.Mode;
        if (!bSuccess)
        {
            OutResult = TEXT("DROPPED_FAILED");
            Bump(TEXT("stale_dropped"));
            if (bEntryMatches)
            {
                DestroyEntryVisual(*Entry);
                Entry->Status = EStatus::Unavailable;
                if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
                Bump(TEXT("errors"));
            }
            return false;
        }
        if (!bEntryMatches)
        {
            OutResult = TEXT("DROPPED_STALE");
            Bump(TEXT("stale_dropped"));
            return false;
        }
        FString Error;
        if (!ApplyOperation(Op, Error))
        {
            DestroyEntryVisual(*Entry);
            Entry->Status = EStatus::Unavailable;
            if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
            OutResult = TEXT("DROPPED_ERROR:") + Error;
            Bump(TEXT("stale_dropped"));
            Bump(TEXT("errors"));
            return false;
        }
        Bump(TEXT("pending_processed"));
        OutResult = TEXT("APPLIED");
        return true;
    }

    bool FArsStaticVisualBackend::SetManualMode(const FString& EntityId, EMode Mode, FString& OutReason)
    {
        OutReason.Reset();
        if (!IsInGameThread())
        {
            OutReason = TEXT("NOT_GAME_THREAD");
            return false;
        }
        if (!bActivated || !WorldWeak.IsValid())
        {
            OutReason = TEXT("NOT_INITIALIZED");
            return false;
        }
        const FString Key = MakeKey(EntityId);
        FEntry* Entry = Entries.Find(Key);
        if (!Entry)
        {
            OutReason = TEXT("NOT_FOUND");
            return false;
        }
        if (!Entry->bStaticGeometry)
        {
            OutReason = TEXT("REJECTED_MUTABLE");
            return false;
        }
        if (Mode != EMode::Unavailable && !Entry->AllowedModes.Contains(Mode))
        {
            OutReason = TEXT("MODE_NOT_ALLOWED");
            return false;
        }
        ManualOverrides.Add(Key, Mode);
        CancelPendingForKey(Key);
        if (Mode == EMode::Unavailable)
        {
            DestroyEntryVisual(*Entry);
            Entry->Mode = EMode::Unavailable;
            Entry->GroupKey.Reset();
            Entry->Status = EStatus::Unavailable;
            ProtectedUnsatisfied.Remove(Entry->EntityId);
            OutReason = TEXT("MANUAL_UNAVAILABLE");
            Bump(TEXT("manual_selected"));
            return true;
        }
        const FEntitySpec Spec = SpecFromEntry(*Entry);
        const FString NewGroupKey = (Mode == EMode::ISM || Mode == EMode::HISM)
            ? BuildGroupKey(Spec, Mode) : FString();
        if (Entry->Mode != Mode || Entry->GroupKey != NewGroupKey)
        {
            DestroyEntryVisual(*Entry);
        }
        Entry->Mode = Mode;
        Entry->GroupKey = NewGroupKey;

        auto ComputeOver = [this, &Key, Mode, &NewGroupKey]() -> bool
        {
            int32 ReservedEntities = 1;
            int32 ReservedIndividuals = (Mode == EMode::Individual) ? 1 : 0;
            int32 ReservedInstances = (Mode == EMode::ISM || Mode == EMode::HISM) ? 1 : 0;
            TSet<FString> ReservedGroups;
            if (Mode == EMode::ISM || Mode == EMode::HISM) { ReservedGroups.Add(NewGroupKey); }
            for (const TPair<FString, FEntry>& Pair : Entries)
            {
                if (Pair.Key == Key) { continue; }
                const FEntry& E = Pair.Value;
                if (E.Status == EStatus::Active || E.Status == EStatus::Pending)
                {
                    ++ReservedEntities;
                    if (E.Mode == EMode::Individual) { ++ReservedIndividuals; }
                    if (E.Mode == EMode::ISM || E.Mode == EMode::HISM)
                    {
                        ++ReservedInstances;
                        ReservedGroups.Add(E.GroupKey);
                    }
                }
            }
            return ReservedEntities > Caps.MaxLogicalEntities
                || (Mode == EMode::Individual && ReservedIndividuals > Caps.MaxIndividualActors)
                || ((Mode == EMode::ISM || Mode == EMode::HISM) && ReservedInstances > Caps.MaxInstances)
                || ((Mode == EMode::ISM || Mode == EMode::HISM) && ReservedGroups.Num() > Caps.MaxGroups);
        };
        bool bOver = ComputeOver();
        if (bOver && Entry->bProtected)
        {
            while (bOver)
            {
                FString Evicted;
                if (!EvictDeterministicOptional(Evicted)) { break; }
                bOver = ComputeOver();
            }
        }
        if (bOver)
        {
            DestroyEntryVisual(*Entry);
            if (Entry->bProtected)
            {
                Entry->Status = EStatus::ProtectedOverCap;
                AddProtectedUnsatisfied(Entry->EntityId);
                Bump(TEXT("protected_over_cap"));
            }
            else
            {
                Entry->Status = EStatus::Deferred;
                Bump(TEXT("deferred_capacity"));
            }
            OutReason = TEXT("CAP_DEFERRED");
            return false;
        }
        if (PendingOps.Num() >= Caps.MaxPendingQueue)
        {
            DestroyEntryVisual(*Entry);
            Entry->Status = EStatus::QueueRejected;
            if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
            Bump(TEXT("queue_rejected"));
            OutReason = TEXT("QUEUE_FULL");
            return false;
        }
        Entry->Status = EStatus::Pending;
        ++NextTokenId;
        FPendingOp Op;
        Op.TokenId = NextTokenId;
        Op.StableKey = Key;
        Op.EntityId = Entry->EntityId;
        Op.Generation = Entry->Generation;
        Op.VisualRevision = Entry->VisualRevision;
        Op.Mode = Mode;
        Entry->LastTokenId = Op.TokenId;
        AddPendingOp(Op);
        if (!Entry->bProtected) { PushEvictCandidate(Entry->StableKey); }
        ProtectedUnsatisfied.Remove(Entry->EntityId);
        Bump(TEXT("manual_selected"));
        OutReason = TEXT("MANUAL_SELECTED");
        return true;
    }

    bool FArsStaticVisualBackend::SetManualForcedLOD(const FString& EntityId, int32 ForcedLodModel, FString& OutReason)
    {
        OutReason.Reset();
        if (!IsInGameThread())
        {
            OutReason = TEXT("NOT_GAME_THREAD");
            return false;
        }
        if (!bActivated)
        {
            OutReason = TEXT("NOT_INITIALIZED");
            return false;
        }
        FEntry* Entry = Entries.Find(MakeKey(EntityId));
        if (!Entry)
        {
            OutReason = TEXT("NOT_FOUND");
            return false;
        }
        if (!Entry->bStaticGeometry)
        {
            OutReason = TEXT("REJECTED_MUTABLE");
            return false;
        }
        if (Entry->Mode != EMode::Individual)
        {
            OutReason = TEXT("MANUAL_LOD_REQUIRES_INDIVIDUAL_MODE");
            return false;
        }
        if (ForcedLodModel < 0)
        {
            OutReason = TEXT("INVALID_LOD");
            return false;
        }
        if (ForcedLodModel > 0)
        {
            UStaticMesh* Mesh = Entry->MeshOverride.Get();
            if (!Mesh) { Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *Entry->MeshPath)); }
            if (!Mesh)
            {
                OutReason = TEXT("MISSING_MESH");
                return false;
            }
            if (ForcedLodModel - 1 >= Mesh->GetNumLODs())
            {
                OutReason = TEXT("LOD_OUT_OF_RANGE");
                return false;
            }
        }
        Entry->ForcedLodModel = ForcedLodModel;
        if (UStaticMeshComponent* Comp = Entry->IndividualComponent.Get())
        {
            Comp->SetForcedLodModel(ForcedLodModel);
        }
        OutReason = TEXT("MANUAL_LOD_SET");
        return true;
    }
}
