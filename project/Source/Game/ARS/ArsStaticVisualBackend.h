// ARS-02 reusable static visual backend (production-shaped source, DEFAULT OFF).
// Explicitly constructed/driven by a test owner only; no production startup/gameplay hook,
// no autonomous selection, no collision/physics/navigation/persistence authority.
// Static geometry only; visuals are render-only components with NoCollision.
#pragma once

#include "CoreMinimal.h"

class UWorld;
class AActor;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UInstancedStaticMeshComponent;

namespace ArsStaticVisual
{
    inline const int32 HardMaxIndividualActors = 1200;
    inline const int32 HardMaxInstances = 50000;

    enum class EMode : uint8
    {
        Individual = 0,
        ISM = 1,
        HISM = 2,
        Unavailable = 3
    };

    enum class EStatus : uint8
    {
        Pending = 0,
        Active = 1,
        Deferred = 2,
        Unavailable = 3,
        RejectedMutable = 4,
        ProtectedOverCap = 5,
        QueueRejected = 6,
        Error = 7
    };

    struct FEntitySpec
    {
        FString EntityId;
        int32 Generation = 1;
        int32 VisualRevision = 1;
        FString MeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
        FString MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
        FTransform Transform = FTransform::Identity;
        TArray<EMode> AllowedModes;
        bool bProtected = false;
        bool bStaticGeometry = true;
        bool bCastShadow = true;
        bool bVisible = true;
        FString OwnerGroup = TEXT("default");
        TWeakObjectPtr<UStaticMesh> MeshOverride; // optional test-only transient mesh override; path still used where set
    };

    struct FSnapshot
    {
        FString SchemaVersion = TEXT("ars.static.snapshot.v1");
        FString WorldId;
        int32 Epoch = 1;
        int64 Sequence = 0;
        TArray<FEntitySpec> Entities;
        TArray<FString> Tombstones;
    };

    struct FCaps
    {
        int32 MaxIndividualActors = 1200;
        int32 MaxInstances = 50000;
        int32 MaxLogicalEntities = 50000;
        int32 MaxGroups = 128;
        int32 MaxPendingQueue = 50000; // bound = hard entity cap so 10k/50k P1 snapshots can be admitted (amendment 1)
        int32 MaxWorkPerFlush = 256;
    };

    struct FEntry
    {
        FString StableKey;
        FString EntityId;
        FString WorldId;
        int32 Epoch = 1;
        int32 Generation = 1;
        int32 VisualRevision = 1;
        FString GroupKey;
        EMode Mode = EMode::Unavailable;
        EStatus Status = EStatus::Pending;
        FTransform Transform = FTransform::Identity;
        FString MeshPath;
        FString MaterialPath;
        TArray<EMode> AllowedModes;
        bool bProtected = false;
        bool bStaticGeometry = true;
        bool bCastShadow = true;
        bool bVisible = true;
        FString OwnerGroup;
        int32 ForcedLodModel = 0; // manual test-only LOD override (0=auto, 1=LOD0, ...)
        TWeakObjectPtr<UStaticMesh> MeshOverride;
        TWeakObjectPtr<AActor> IndividualActor;
        TWeakObjectPtr<UStaticMeshComponent> IndividualComponent;
        int32 InstanceIndex = INDEX_NONE; // component-local index; NOT logical identity
        int64 LastTokenId = 0;
    };

    struct FGroup
    {
        FString GroupKey;
        EMode Mode = EMode::ISM;
        FString MeshPath;
        FString MaterialPath;
        bool bCastShadow = true;
        bool bVisible = true;
        FString OwnerGroup;
        TWeakObjectPtr<AActor> HostActor;
        TWeakObjectPtr<UInstancedStaticMeshComponent> Component;
        TMap<int32, FString> IndexToStableKey;
        TMap<FString, int32> StableKeyToIndex;
    };

    struct FPendingOp
    {
        int64 TokenId = 0;
        FString StableKey;
        FString EntityId;
        int32 Generation = 1;
        int32 VisualRevision = 1;
        EMode Mode = EMode::Individual;
    };

    class FArsStaticVisualBackend
    {
    public:
        FArsStaticVisualBackend();
        ~FArsStaticVisualBackend();

        // Default OFF: construction does not activate or allocate anything.
        bool IsDefaultOff() const { return !bActivated; }
        bool IsActivated() const { return bActivated; }
        UWorld* GetWorld() const { return WorldWeak.Get(); }

        bool Initialize(UWorld* InWorld, const FCaps& InCaps, FString& OutError);
        void Shutdown();

        bool ApplySnapshot(const FSnapshot& Snapshot, FString& OutReason);
        int32 Flush(int32 WorkBudget = 0);
        bool CompletePending(int64 TokenId, bool bSuccess, FString& OutResult);
        bool SetManualMode(const FString& EntityId, EMode Mode, FString& OutReason);
        bool SetManualForcedLOD(const FString& EntityId, int32 ForcedLodModel, FString& OutReason);
        void SetDefaultRequestedMode(EMode Mode) { DefaultRequestedMode = Mode; }
        EMode GetDefaultRequestedMode() const { return DefaultRequestedMode; }

        const FEntry* FindEntry(const FString& EntityId) const;
        const FEntry* FindEntryByStableKey(const FString& StableKey) const;
        FString GetStableKeyForInstance(const FString& GroupKey, int32 InstanceIndex) const;
        const FEntry* ResolveByInstance(const FString& GroupKey, int32 InstanceIndex) const;
        TMap<int32, FString> GetGroupInstanceMap(const FString& GroupKey) const;
        int32 GetTotalInstanceMappingCount() const;
        UInstancedStaticMeshComponent* GetGroupComponent(const FString& GroupKey) const;
        FString BuildGroupKey(const FEntitySpec& Entity, EMode Mode) const;
        FString MakeStableKey(const FString& WorldId, int32 Epoch, const FString& EntityId) const;
        TArray<FString> SortedStableKeys() const;
        TArray<FString> SortedGroupKeys() const;
        FString GetAcceptedAuthoritativeDigest() const;
        int32 GetActiveVisualCount() const;
        int32 GetPendingCount() const { return PendingOps.Num(); }
        int32 GetGroupCount() const;
        int32 GetCounter(const FString& Name) const;
        const TArray<FString>& GetProtectedUnsatisfied() const { return ProtectedUnsatisfied; }
        bool IsTombstoned(const FString& EntityId) const { return KnownTombstones.Contains(EntityId); }
        bool IsDefaultActivationEnabled() const { return false; }
        bool bAutomaticActuator = false;
        FString ActuatorGrant = TEXT("NONE_IN_THIS_GATE");

    private:
        FString MakeKey(const FString& EntityId) const { return MakeStableKey(WorldId, Epoch, EntityId); }
        void Bump(const FString& Name, int32 Delta = 1);
        bool ValidateSnapshot(const FSnapshot& Snapshot, FString& OutReason) const;
        EMode ResolveRequestedMode(const FEntitySpec& Entity, const FString& Key) const;
        bool IsModeAllowed(const FEntitySpec& Entity, EMode Mode) const;
        bool EvictDeterministicOptional(FString& OutEvictedKey);
        void PushEvictCandidate(const FString& StableKey);
        FString PopEvictCandidate();
        void AddProtectedUnsatisfied(const FString& EntityId);
        void DestroyEntryVisual(FEntry& Entry);
        void DestroyGroup(FGroup& Group);
        void CleanupEmptyGroup(const FString& GroupKey);
        bool EnsureGroup(FEntry& Entry, FString& OutError);
        bool ApplyOperation(const FPendingOp& Op, FString& OutError);
        void AddPendingOp(const FPendingOp& Op);
        void RemovePendingOp(int64 TokenId);
        void CompactPendingOrder();
        void CancelPendingForKey(const FString& StableKey);
        FEntitySpec SpecFromEntry(const FEntry& Entry) const;

        TWeakObjectPtr<UWorld> WorldWeak;
        FCaps Caps;
        FString WorldId;
        int32 Epoch = 1;
        int64 LastSequence = 0;
        int64 NextTokenId = 0;
        bool bActivated = false;
        EMode DefaultRequestedMode = EMode::Individual;
        TMap<FString, FEntry> Entries;
        TMap<FString, EMode> ManualOverrides; // stable key -> explicitly selected mode
        TMap<FString, FGroup> Groups;
        TMap<int64, FPendingOp> PendingOps;       // active pending ops by token (O(1) cancel)
        TMap<FString, int64> PendingKeyToToken;  // stable key -> active pending token
        TArray<int64> PendingOrder;              // FIFO token order; stale tokens skipped/compacted
        int32 PendingOrderHead = 0;
        TArray<FString> EvictHeap;               // lazy max-heap of optional eviction candidates
        TSet<FString> EvictKeySet;               // keys currently present in EvictHeap (no duplicates)
        TSet<FString> KnownTombstones;
        TArray<FString> ProtectedUnsatisfied;
        TArray<FEntitySpec> AcceptedEntities;
        TArray<FString> AcceptedTombstones;
        TMap<FString, int32> Counters;
    };
}
