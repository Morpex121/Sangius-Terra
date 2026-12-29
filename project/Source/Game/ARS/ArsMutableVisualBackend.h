// ARS-03 reusable mutable visual representation backend (DEFAULT OFF, visual-only, not a solver/AM).
#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

class UWorld;
class AActor;
class UProceduralMeshComponent;
class UMaterialInterface;

namespace ArsMutable
{
    inline const int32 HardMaxEntities = 512;
    inline const int32 HardMaxJobs = 128;
    inline const int32 HardMaxVertices = 4096;
    inline const int32 HardMaxTriangles = 4096;
    inline const int32 HardMaxBytes = 16 * 1024 * 1024;
    inline const int32 HardMaxRetries = 4;

    enum class EStatus : uint8
    {
        Pending = 0,
        Active = 1,
        Dirty = 2,
        Unloaded = 3,
        Deferred = 4,
        QueueRejected = 5,
        Unavailable = 6,
        ProtectedOverCap = 7,
    };

    struct FSnapshotEntity
    {
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        FString GeometryKey = TEXT("box");
        int32 GeometrySeed = 1;
        FVector SizeCm = FVector(100.0, 100.0, 100.0);
        FString MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
        FTransform Transform = FTransform::Identity;
        FVector BoundsExtentCm = FVector(50.0, 50.0, 50.0);
        bool bProtected = false;
        bool bUnloaded = false;
    };

    struct FSnapshot
    {
        FString SchemaVersion = TEXT("ars.mutable.snapshot.v1");
        FString WorldId;
        int32 Epoch = 1;
        int64 Sequence = 0;
        TArray<FSnapshotEntity> Entities;
        TArray<FString> Tombstones;
    };

    struct FCaps
    {
        int32 MaxEntities = 512;
        int32 MaxJobs = 128;
        int32 MaxInFlightBytes = 16 * 1024 * 1024;
        int32 MaxMeshBytes = 4 * 1024 * 1024;
        int32 MaxTriangles = 4096;
        int32 MaxVertices = 4096;
        int32 MaxRetries = 2;
    };

    struct FGeometryData
    {
        TArray<FProcMeshSection> Sections;
        bool CaptureSections(UProceduralMeshComponent& Source,const FCaps& Limits);
        bool ValidateSections(const FCaps& Limits) const;
        TArray<FVector> Vertices;
        TArray<int32> Triangles;
        TArray<FVector> Normals;
        FBox LocalBounds = FBox(ForceInit);
        FString GeometryKey;
        int32 GeometrySeed = 0;
        int32 Revision = 0;
        int32 Generation = 0;
        int32 NumBytes = 0;
    };

    struct FEntry
    {
        FString StableKey;
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        FString GeometryKey;
        int32 GeometrySeed = 1;
        FVector SizeCm = FVector(100.0);
        FString MaterialPath;
        FTransform Transform = FTransform::Identity;
        FVector BoundsExtentCm = FVector(50.0);
        bool bProtected = false;
        bool bUnloaded = false;
        EStatus Status = EStatus::Pending;
        int64 PendingToken = 0;
        int32 RetriesUsed = 0;
        FString LastError;
        TWeakObjectPtr<AActor> Actor;
        TWeakObjectPtr<UProceduralMeshComponent> Component;
        FGeometryData ActiveGeometry;
    };

    struct FBuildJob
    {
        int64 TokenId = 0;
        FString StableKey;
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        FString GeometryKey;
        int32 GeometrySeed = 1;
        FVector SizeCm = FVector(100.0);
        int32 EstimatedBytes = 0;
        int32 Attempt = 0;
    };

    class FArsMutableVisualBackend
    {
    public:
        FArsMutableVisualBackend();
        ~FArsMutableVisualBackend();

        bool IsDefaultOff() const { return !bActivated; }
        bool IsActivated() const { return bActivated; }
        UWorld* GetWorld() const { return WorldWeak.Get(); }
        bool IsDefaultActivationEnabled() const { return false; }
        bool bAutomaticActuator = false;
        FString ActuatorGrant = TEXT("NONE_IN_THIS_GATE");

        bool Initialize(UWorld* InWorld, const FCaps& InCaps, FString& OutError);
        void Shutdown();
        bool ApplySnapshot(const FSnapshot& Snapshot, FString& OutReason);
        int32 ProcessBuildJobs(int32 WorkBudget = 16);
        bool CompleteBuild(int64 TokenId, const FGeometryData& Geometry, FString& OutResult);
        bool FailBuild(int64 TokenId, FString& OutResult);

        const FEntry* FindEntry(const FString& EntityId) const;
        const FEntry* FindEntryByStableKey(const FString& StableKey) const;
        const FGeometryData* GetActiveGeometry(const FString& EntityId) const;
        TArray<FString> SortedStableKeys() const;
        FString GetAcceptedAuthoritativeDigest() const;
        int32 GetActiveVisualCount() const;
        int32 GetPendingJobCount() const { return Jobs.Num(); }
        int32 GetInFlightBytes() const { return InFlightBytes; }
        int32 GetCounter(const FString& Name) const;
        const TArray<FString>& GetProtectedUnsatisfied() const { return ProtectedUnsatisfied; }
        bool IsTombstoned(const FString& EntityId) const { return KnownTombstones.Contains(EntityId); }
        int32 GetTombstoneCount() const { return KnownTombstones.Num(); }

        FString MakeStableKey(const FString& InWorldId, int32 InEpoch, const FString& EntityId) const;
        static bool GenerateBoxGeometry(const FString& GeometryKey, int32 Seed, const FVector& SizeCm,
                                        int32 MaxVertices, int32 MaxTriangles, int32 MaxBytes,
                                        FGeometryData& OutGeometry, FString& OutReason);
        static int32 EstimateBoxBytes();

    private:
        FString MakeKey(const FString& EntityId) const { return MakeStableKey(WorldId, Epoch, EntityId); }
        void Bump(const FString& Name, int32 Delta = 1);
        void AddProtectedUnsatisfied(const FString& EntityId);
        void DestroyEntryVisual(FEntry& Entry);
        bool ValidateSnapshot(const FSnapshot& Snapshot, FString& OutReason) const;
        void RemoveJob(int64 TokenId);
        void CancelJobForKey(const FString& StableKey);
        int64 EnqueueJob(const FEntry& Entry);
        bool ValidateGeometryForEntry(const FGeometryData& Geometry, const FEntry& Entry, FString& OutReason) const;
        bool CommitGeometry(FEntry& Entry, const FGeometryData& Geometry, FString& OutError);
        bool ApplyInPlaceUpdate(FEntry& Entry, const FSnapshotEntity& Entity, FString& OutReason);

        TWeakObjectPtr<UWorld> WorldWeak;
        FCaps Caps;
        FString WorldId;
        int32 Epoch = 1;
        int64 LastSequence = 0;
        int64 NextTokenId = 0;
        bool bActivated = false;
        int32 InFlightBytes = 0;
        TMap<FString, FEntry> Entries;
        TMap<int64, FBuildJob> Jobs;
        TMap<FString, int64> JobKeyToToken;
        TArray<int64> JobOrder;
        int32 JobOrderHead = 0;
        TSet<FString> KnownTombstones;
        TArray<FSnapshotEntity> AcceptedEntities;
        TArray<FString> AcceptedTombstones;
        TArray<FString> ProtectedUnsatisfied;
        TMap<FString, int32> Counters;
    };
}
