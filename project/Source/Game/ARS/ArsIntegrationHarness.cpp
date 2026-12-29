// ARS-08 test-only isolated integration harness implementation.
#include "ARS/ArsIntegrationHarness.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"

namespace ArsIntegration
{
    void GenerateScenario(const FString& WorldId, int32 StaticCount, int32 MutableCount, TArray<FScenarioEntity>& OutEntities)
    {
        OutEntities.Reset();
        for (int32 i = 0; i < StaticCount; ++i)
        {
            FScenarioEntity E;
            E.bMutable = false;
            const int32 Gx = i % 16;
            const int32 Gy = i / 16;
            const FVector Loc(Gx * 400.0f, Gy * 400.0f, 50.0f);
            const bool bProtected = (i % 17) == 0;
            E.StaticSpec.EntityId = FString::Printf(TEXT("static_%04d"), i);
            E.StaticSpec.Generation = 1;
            E.StaticSpec.VisualRevision = 1;
            E.StaticSpec.MeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
            E.StaticSpec.MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
            E.StaticSpec.Transform = FTransform(FRotator::ZeroRotator, Loc, FVector(1.0f));
            E.StaticSpec.AllowedModes.Add(ArsStaticVisual::EMode::ISM);
            E.StaticSpec.bProtected = bProtected;
            E.StaticSpec.OwnerGroup = TEXT("integration_static");
            E.Record.EntityId = E.StaticSpec.EntityId;
            E.Record.Generation = 1;
            E.Record.Revision = 1;
            E.Record.GeometryKey = TEXT("static_cube");
            E.Record.MaterialPath = E.StaticSpec.MaterialPath;
            E.Record.Transform = E.StaticSpec.Transform;
            E.Record.BoundsExtentCm = FVector(50.0f, 50.0f, 50.0f);
            E.Record.bProtected = bProtected;
            OutEntities.Add(E);
        }
        for (int32 i = 0; i < MutableCount; ++i)
        {
            FScenarioEntity E;
            E.bMutable = true;
            const FVector Loc(-2000.0f + (i % 8) * 300.0f, (i / 8) * 300.0f, 60.0f);
            const float Size = 40.0f + (i % 5) * 20.0f;
            const bool bProtected = (i % 11) == 0;
            E.MutableSpec.EntityId = FString::Printf(TEXT("mutable_%04d"), i);
            E.MutableSpec.Generation = 1;
            E.MutableSpec.Revision = 1;
            E.MutableSpec.GeometryKey = FString::Printf(TEXT("mut_box_%d"), i % 3);
            E.MutableSpec.GeometrySeed = 1 + (i % 5);
            E.MutableSpec.SizeCm = FVector(Size, Size * 0.8f, Size * 0.6f);
            E.MutableSpec.BoundsExtentCm = E.MutableSpec.SizeCm * 0.5;
            E.MutableSpec.MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
            E.MutableSpec.Transform = FTransform(FRotator::ZeroRotator, Loc, FVector(1.0f));
            E.MutableSpec.bProtected = bProtected;
            E.Record.EntityId = E.MutableSpec.EntityId;
            E.Record.Generation = 1;
            E.Record.Revision = 1;
            E.Record.GeometryKey = E.MutableSpec.GeometryKey;
            E.Record.MaterialPath = E.MutableSpec.MaterialPath;
            E.Record.Transform = E.MutableSpec.Transform;
            E.Record.BoundsExtentCm = E.MutableSpec.BoundsExtentCm;
            E.Record.bProtected = bProtected;
            OutEntities.Add(E);
        }
    }

    FArsIntegrationHarness::FArsIntegrationHarness()
    {
    }

    FArsIntegrationHarness::~FArsIntegrationHarness()
    {
        if (IsInGameThread())
        {
            Shutdown();
        }
    }

    bool FArsIntegrationHarness::Initialize(UWorld* InWorld, const FConfig& InConfig, FString& OutError)
    {
        OutError.Reset();
        if (!IsInGameThread()) { OutError = TEXT("NOT_GAME_THREAD"); return false; }
        if (bInitialized) { OutError = TEXT("ALREADY_INITIALIZED"); return false; }
        if (!InWorld) { OutError = TEXT("NULL_WORLD"); return false; }
        Config = InConfig;
        WorldWeak = InWorld;
        WorldId = FString::Printf(TEXT("world:%s"), *InWorld->GetName());
        LastSequence = 0;
        LastVisitedCandidates = 0;
        KnownSpatialIds.Reset();
        Authority.Reset();
        bEnabled = InConfig.bEnableArs;
        if (bEnabled)
        {
            ArsStaticVisual::FCaps StaticCaps;
            StaticCaps.MaxIndividualActors = 64;
            StaticCaps.MaxInstances = FMath::Clamp(InConfig.StaticMaxInstances, 1, ArsStaticVisual::HardMaxInstances);
            StaticCaps.MaxLogicalEntities = FMath::Clamp(InConfig.StaticMaxEntities, 1, ArsStaticVisual::HardMaxInstances);
            StaticCaps.MaxGroups = FMath::Clamp(InConfig.StaticMaxGroups, 1, 4096);
            StaticCaps.MaxPendingQueue = FMath::Clamp(InConfig.StaticMaxPending, 1, ArsStaticVisual::HardMaxInstances);
            StaticCaps.MaxWorkPerFlush = FMath::Clamp(InConfig.StaticMaxWorkPerFlush, 1, 1024);
            if (!StaticBackend.Initialize(InWorld, StaticCaps, OutError))
            {
                OutError = TEXT("STATIC_INIT:") + OutError;
                Shutdown();
                return false;
            }
            ArsMutable::FCaps MutableCaps;
            MutableCaps.MaxEntities = FMath::Clamp(InConfig.MutableMaxEntities, 1, ArsMutable::HardMaxEntities);
            MutableCaps.MaxJobs = FMath::Clamp(InConfig.MutableMaxJobs, 1, ArsMutable::HardMaxJobs);
            MutableCaps.MaxInFlightBytes = FMath::Clamp(InConfig.MutableMaxInFlightBytes, 1, ArsMutable::HardMaxBytes);
            MutableCaps.MaxMeshBytes = FMath::Clamp(InConfig.MutableMaxMeshBytes, 1, ArsMutable::HardMaxBytes);
            MutableCaps.MaxTriangles = FMath::Clamp(InConfig.MutableMaxTriangles, 1, ArsMutable::HardMaxTriangles);
            MutableCaps.MaxVertices = FMath::Clamp(InConfig.MutableMaxVertices, 1, ArsMutable::HardMaxVertices);
            MutableCaps.MaxRetries = 2;
            if (!MutableBackend.Initialize(InWorld, MutableCaps, OutError))
            {
                OutError = TEXT("MUTABLE_INIT:") + OutError;
                Shutdown();
                return false;
            }
            if (!SpatialPolicy.Initialize(InConfig.SpatialCaps, OutError))
            {
                OutError = TEXT("SPATIAL_INIT:") + OutError;
                Shutdown();
                return false;
            }
        }
        bInitialized = true;
        return true;
    }

    void FArsIntegrationHarness::Shutdown()
    {
        if (!IsInGameThread()) { return; }
        if (bEnabled)
        {
            StaticBackend.Shutdown();
            MutableBackend.Shutdown();
            SpatialPolicy.Shutdown();
        }
        bInitialized = false;
        bEnabled = false;
        LastSequence = 0;
        LastVisitedCandidates = 0;
        KnownSpatialIds.Reset();
        Authority.Reset();
        WorldWeak.Reset();
    }

    bool FArsIntegrationHarness::ApplyScenario(const TArray<FScenarioEntity>& Entities, const TArray<FString>& Tombstones,
                                               int64 Sequence, FString& OutReason, const FString& WorldIdOverride)
    {
        OutReason.Reset();
        if (!bInitialized) { OutReason = TEXT("NOT_INITIALIZED"); return false; }
        if (!WorldIdOverride.IsEmpty() && WorldIdOverride != WorldId)
        {
            OutReason = TEXT("WRONG_WORLD_OR_EPOCH");
            return false;
        }
        if (Sequence <= LastSequence) { OutReason = TEXT("STALE_SEQUENCE"); return false; }

        // Full prevalidation BEFORE touching authority/backends/policy (atomic admission).
        TSet<FString> Seen;
        TSet<FString> TombSet;
        int32 StaticCount = 0;
        int32 MutableCount = 0;
        int32 ProtectedCount = 0;
        for (const FString& T : Tombstones)
        {
            if (T.IsEmpty()) { OutReason = TEXT("MALFORMED_TOMBSTONE"); return false; }
            TombSet.Add(T);
        }
        for (const FScenarioEntity& E : Entities)
        {
            const FString& Id = E.Record.EntityId;
            if (Id.IsEmpty() || Seen.Contains(Id)) { OutReason = TEXT("DUPLICATE_OR_EMPTY_ENTITY_ID"); return false; }
            Seen.Add(Id);
            if (TombSet.Contains(Id) || Authority.IsTombstoned(Id)) { OutReason = TEXT("TOMBSTONED_NO_REGEN"); return false; }
            if (E.Record.Generation <= 0 || E.Record.Revision <= 0 || E.Record.GeometryKey.IsEmpty() || E.Record.MaterialPath.IsEmpty()
                || !FMath::IsFinite(E.Record.BoundsExtentCm.X) || !FMath::IsFinite(E.Record.BoundsExtentCm.Y) || !FMath::IsFinite(E.Record.BoundsExtentCm.Z)
                || E.Record.BoundsExtentCm.X <= 0.0f || E.Record.BoundsExtentCm.Y <= 0.0f || E.Record.BoundsExtentCm.Z <= 0.0f)
            {
                OutReason = TEXT("MALFORMED_ENTITY");
                return false;
            }
            if (E.Record.bProtected) { ++ProtectedCount; }
            if (E.bMutable)
            {
                ++MutableCount;
                if (E.MutableSpec.EntityId != Id || E.MutableSpec.Generation <= 0 || E.MutableSpec.Revision <= 0
                    || E.MutableSpec.GeometryKey.IsEmpty() || E.MutableSpec.MaterialPath.IsEmpty()
                    || !FMath::IsFinite(E.MutableSpec.SizeCm.X) || !FMath::IsFinite(E.MutableSpec.SizeCm.Y) || !FMath::IsFinite(E.MutableSpec.SizeCm.Z)
                    || E.MutableSpec.SizeCm.X <= 0.0f || E.MutableSpec.SizeCm.Y <= 0.0f || E.MutableSpec.SizeCm.Z <= 0.0f
                    || !FMath::IsFinite(E.MutableSpec.BoundsExtentCm.X) || !FMath::IsFinite(E.MutableSpec.BoundsExtentCm.Y) || !FMath::IsFinite(E.MutableSpec.BoundsExtentCm.Z)
                    || E.MutableSpec.BoundsExtentCm.X <= 0.0f || E.MutableSpec.BoundsExtentCm.Y <= 0.0f || E.MutableSpec.BoundsExtentCm.Z <= 0.0f)
                {
                    OutReason = TEXT("MALFORMED_MUTABLE_ENTITY");
                    return false;
                }
            }
            else
            {
                ++StaticCount;
                if (E.StaticSpec.EntityId != Id || E.StaticSpec.AllowedModes.Num() == 0
                    || E.StaticSpec.MeshPath.IsEmpty() || E.StaticSpec.MaterialPath.IsEmpty())
                {
                    OutReason = TEXT("MALFORMED_STATIC_ENTITY");
                    return false;
                }
            }
        }
        if (bEnabled)
        {
            if (StaticCount > Config.StaticMaxEntities || MutableCount > Config.MutableMaxEntities)
            {
                OutReason = TEXT("ENTITY_CAP_EXCEEDED");
                return false;
            }
            if (StaticCount + MutableCount > SpatialPolicy.GetCaps().MaxEntities
                || ProtectedCount > SpatialPolicy.GetCaps().MaxProtectedEntities)
            {
                OutReason = ProtectedCount > SpatialPolicy.GetCaps().MaxProtectedEntities ? TEXT("PROTECTED_CAP_EXCEEDED") : TEXT("SPATIAL_ENTITY_CAP_EXCEEDED");
                return false;
            }
            if (Tombstones.Num() > Config.StaticMaxEntities || Tombstones.Num() > Config.MutableMaxEntities)
            {
                OutReason = TEXT("TOMBSTONE_CAP_EXCEEDED");
                return false;
            }
            ArsContracts::FWorldSnapshot PreviousAuthority;
            FString ReadReason;
            if (Authority.ReadSnapshot(PreviousAuthority, ReadReason))
            {
                if (PreviousAuthority.WorldId != WorldId || PreviousAuthority.Epoch != 1)
                {
                    OutReason = TEXT("WRONG_WORLD_OR_EPOCH");
                    return false;
                }
            }
        }

        ArsContracts::FWorldSnapshotDoubleBackup Backup = Authority.BackupState();
        ArsContracts::FWorldSnapshot AuthoritySnap;
        AuthoritySnap.WorldId = WorldId;
        AuthoritySnap.Epoch = 1;
        AuthoritySnap.Sequence = Sequence;
        AuthoritySnap.Tombstones = Tombstones;
        for (const FScenarioEntity& E : Entities)
        {
            ArsContracts::FWorldEntityRecord Rec = E.Record;
            Rec.bUnloaded = E.bMutable ? E.MutableSpec.bUnloaded : false;
            AuthoritySnap.Entities.Add(Rec);
        }
        if (!Authority.Publish(AuthoritySnap, OutReason))
        {
            return false;
        }
        if (!bEnabled)
        {
            LastSequence = Sequence;
            return true;
        }
        ArsStaticVisual::FSnapshot StaticSnap;
        StaticSnap.WorldId = WorldId;
        StaticSnap.Epoch = 1;
        StaticSnap.Sequence = Sequence;
        StaticSnap.Tombstones = Tombstones;
        ArsMutable::FSnapshot MutableSnap;
        MutableSnap.WorldId = WorldId;
        MutableSnap.Epoch = 1;
        MutableSnap.Sequence = Sequence;
        MutableSnap.Tombstones = Tombstones;
        for (const FScenarioEntity& E : Entities)
        {
            if (E.bMutable) { MutableSnap.Entities.Add(E.MutableSpec); }
            else { StaticSnap.Entities.Add(E.StaticSpec); }
        }
        if (!StaticBackend.ApplySnapshot(StaticSnap, OutReason))
        {
            OutReason = TEXT("STATIC_APPLY:") + OutReason;
            Authority.RestoreState(Backup);
            return false;
        }
        if (!MutableBackend.ApplySnapshot(MutableSnap, OutReason))
        {
            OutReason = TEXT("MUTABLE_APPLY:") + OutReason;
            Authority.RestoreState(Backup);
            return false;
        }
        TSet<FString> NextIds;
        for (const FScenarioEntity& E : Entities) { NextIds.Add(E.Record.EntityId); }
        TArray<FString> StaleIds;
        for (const FString& Known : KnownSpatialIds)
        {
            if (!NextIds.Contains(Known)) { StaleIds.Add(Known); }
        }
        for (const FString& Stale : StaleIds)
        {
            FString RemoveReason;
            SpatialPolicy.RemoveEntity(Stale, RemoveReason);
        }
        KnownSpatialIds = NextIds;
        for (const FScenarioEntity& E : Entities)
        {
            ArsSpatial::FEntity SpatialEntity;
            SpatialEntity.EntityId = E.Record.EntityId;
            SpatialEntity.Location = E.Record.Transform.GetLocation();
            SpatialEntity.RadiusCm = E.Record.BoundsExtentCm.GetMax();
            SpatialEntity.Generation = E.Record.Generation;
            SpatialEntity.Revision = E.Record.Revision;
            SpatialEntity.bProtected = E.Record.bProtected;
            FString UpsertReason;
            if (!SpatialPolicy.UpsertEntity(SpatialEntity, UpsertReason))
            {
                OutReason = TEXT("SPATIAL_UPSERT:") + UpsertReason;
                Authority.RestoreState(Backup);
                return false;
            }
        }
        LastSequence = Sequence;
        return true;
    }

    FStepResult FArsIntegrationHarness::Step(float DeltaSeconds, const FVector& Camera, int32 WorkBudget)
    {
        FStepResult Result;
        if (!bInitialized) { return Result; }
        Result.AuthorityDigest = Authority.GetDigest();
        if (!bEnabled)
        {
            return Result;
        }
        StaticBackend.Flush(WorkBudget);
        MutableBackend.ProcessBuildJobs(WorkBudget);
        TArray<ArsSpatial::FResidencyEvent> Events;
        SpatialPolicy.Tick(Camera, DeltaSeconds, Events);
        Result.StaticActive = StaticBackend.GetActiveVisualCount();
        Result.StaticPending = StaticBackend.GetPendingCount();
        Result.MutableActive = MutableBackend.GetActiveVisualCount();
        Result.MutablePending = MutableBackend.GetPendingJobCount();
        Result.SpatialResidents = SpatialPolicy.GetResidentCount(ArsSpatial::ETier::Near)
            + SpatialPolicy.GetResidentCount(ArsSpatial::ETier::Mid) + SpatialPolicy.GetResidentCount(ArsSpatial::ETier::Far);
        Result.SpatialEvents = Events.Num();
        const int64 VisitedTotal = SpatialPolicy.GetStats().CandidatesVisited;
        const int64 VisitedDelta = FMath::Max<int64>(0, VisitedTotal - LastVisitedCandidates);
        LastVisitedCandidates = VisitedTotal;
        Result.SpatialCandidates = static_cast<int32>(FMath::Min<int64>(VisitedDelta, 2147483647LL));
        Result.StaticDigest = StaticBackend.GetAcceptedAuthoritativeDigest();
        Result.MutableDigest = MutableBackend.GetAcceptedAuthoritativeDigest();
        return Result;
    }
}

#endif // WITH_DEV_AUTOMATION_TESTS
