// ARS-03 mutable visual representation backend implementation (DEFAULT OFF).
#include "ARS/ArsMutableVisualBackend.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace ArsMutable
{
    static FString MutableFnv64Hex(const FString& Text)
    {
        uint64 Hash = 14695981039346656037ULL;
        for (int32 i = 0; i < Text.Len(); ++i)
        {
            const uint32 Code = static_cast<uint32>(Text[i]);
            Hash ^= static_cast<uint64>(Code & 0xFF);
            Hash *= 1099511628211ULL;
            Hash ^= static_cast<uint64>((Code >> 8) & 0xFF);
            Hash *= 1099511628211ULL;
        }
        return FString::Printf(TEXT("%016llx"), static_cast<unsigned long long>(Hash));
    }

    FArsMutableVisualBackend::FArsMutableVisualBackend()
    {
    }

    FArsMutableVisualBackend::~FArsMutableVisualBackend()
    {
        if (IsInGameThread())
        {
            Shutdown();
        }
    }

    void FArsMutableVisualBackend::Bump(const FString& Name, int32 Delta)
    {
        Counters.FindOrAdd(Name) += Delta;
    }

    int32 FArsMutableVisualBackend::GetCounter(const FString& Name) const
    {
        const int32* Found = Counters.Find(Name);
        return Found ? *Found : 0;
    }

    void FArsMutableVisualBackend::AddProtectedUnsatisfied(const FString& EntityId)
    {
        ProtectedUnsatisfied.AddUnique(EntityId);
    }

    FString FArsMutableVisualBackend::MakeStableKey(const FString& InWorldId, int32 InEpoch, const FString& EntityId) const
    {
        return FString::Printf(TEXT("%s|e%d|%s"), *InWorldId, InEpoch, *EntityId);
    }

    int32 FArsMutableVisualBackend::EstimateBoxBytes()
    {
        return 24 * 12 + 36 * 4 + 24 * 12;
    }

    bool FArsMutableVisualBackend::GenerateBoxGeometry(const FString& GeometryKey, int32 Seed, const FVector& SizeCm,
                                                        int32 MaxVertices, int32 MaxTriangles, int32 MaxBytes,
                                                        FGeometryData& OutGeometry, FString& OutReason)
    {
        OutReason.Reset();
        OutGeometry = FGeometryData();
        if (GeometryKey.IsEmpty() || !FMath::IsFinite(SizeCm.X) || !FMath::IsFinite(SizeCm.Y) || !FMath::IsFinite(SizeCm.Z)
            || SizeCm.X <= 0.0f || SizeCm.Y <= 0.0f || SizeCm.Z <= 0.0f)
        {
            OutReason = TEXT("INVALID_GEOMETRY_SPEC");
            return false;
        }
        const int32 VertexCount = 24;
        const int32 IndexCount = 36;
        const int32 Bytes = VertexCount * 12 + IndexCount * 4 + VertexCount * 12;
        if (VertexCount > MaxVertices || IndexCount / 3 > MaxTriangles || Bytes > MaxBytes)
        {
            OutReason = TEXT("GEOMETRY_CAP_EXCEEDED");
            return false;
        }
        const FVector H = SizeCm * 0.5;
        struct FFaceDef { FVector Normal; FVector U; FVector V; };
        const FFaceDef Faces[6] = {
            { FVector(1, 0, 0), FVector(0, 1, 0), FVector(0, 0, 1) },
            { FVector(-1, 0, 0), FVector(0, 0, 1), FVector(0, 1, 0) },
            { FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0) },
            { FVector(0, -1, 0), FVector(1, 0, 0), FVector(0, 0, 1) },
            { FVector(0, 0, 1), FVector(1, 0, 0), FVector(0, 1, 0) },
            { FVector(0, 0, -1), FVector(0, 1, 0), FVector(1, 0, 0) },
        };
        OutGeometry.Vertices.Reserve(VertexCount);
        OutGeometry.Normals.Reserve(VertexCount);
        OutGeometry.Triangles.Reserve(IndexCount);
        for (int32 FaceIndex = 0; FaceIndex < 6; ++FaceIndex)
        {
            const FFaceDef& Face = Faces[FaceIndex];
            const FVector Center = FVector(Face.Normal.X * H.X, Face.Normal.Y * H.Y, Face.Normal.Z * H.Z);
            const FVector HU = FVector(Face.U.X * H.X, Face.U.Y * H.Y, Face.U.Z * H.Z);
            const FVector HV = FVector(Face.V.X * H.X, Face.V.Y * H.Y, Face.V.Z * H.Z);
            const int32 Base = OutGeometry.Vertices.Num();
            OutGeometry.Vertices.Add(Center - HU - HV);
            OutGeometry.Vertices.Add(Center + HU - HV);
            OutGeometry.Vertices.Add(Center + HU + HV);
            OutGeometry.Vertices.Add(Center - HU + HV);
            for (int32 k = 0; k < 4; ++k) { OutGeometry.Normals.Add(Face.Normal); }
            OutGeometry.Triangles.Add(Base + 0); OutGeometry.Triangles.Add(Base + 1); OutGeometry.Triangles.Add(Base + 2);
            OutGeometry.Triangles.Add(Base + 0); OutGeometry.Triangles.Add(Base + 2); OutGeometry.Triangles.Add(Base + 3);
        }
        OutGeometry.LocalBounds = FBox(-H, H);
        OutGeometry.GeometryKey = GeometryKey;
        OutGeometry.GeometrySeed = Seed;
        OutGeometry.NumBytes = Bytes;
        return true;
    }

    bool FArsMutableVisualBackend::Initialize(UWorld* InWorld, const FCaps& InCaps, FString& OutError)
    {
        OutError.Reset();
        if (!IsInGameThread()) { OutError = TEXT("NOT_GAME_THREAD"); return false; }
        if (bActivated) { OutError = TEXT("ALREADY_INITIALIZED"); return false; }
        if (!InWorld) { OutError = TEXT("NULL_WORLD"); return false; }
        if (InCaps.MaxEntities <= 0 || InCaps.MaxEntities > HardMaxEntities
            || InCaps.MaxJobs <= 0 || InCaps.MaxJobs > HardMaxJobs
            || InCaps.MaxInFlightBytes <= 0 || InCaps.MaxInFlightBytes > HardMaxBytes
            || InCaps.MaxMeshBytes <= 0 || InCaps.MaxMeshBytes > HardMaxBytes
            || InCaps.MaxTriangles <= 0 || InCaps.MaxTriangles > HardMaxTriangles
            || InCaps.MaxVertices <= 0 || InCaps.MaxVertices > HardMaxVertices
            || InCaps.MaxRetries < 0 || InCaps.MaxRetries > HardMaxRetries)
        {
            OutError = TEXT("INVALID_CAPS");
            return false;
        }
        WorldWeak = InWorld;
        Caps = InCaps;
        WorldId = FString::Printf(TEXT("world:%s"), *InWorld->GetName());
        Epoch = 1;
        LastSequence = 0;
        NextTokenId = 0;
        InFlightBytes = 0;
        bActivated = true;
        bAutomaticActuator = false;
        ActuatorGrant = TEXT("NONE_IN_THIS_GATE");
        Entries.Reset();
        Jobs.Reset();
        JobKeyToToken.Reset();
        JobOrder.Reset();
        JobOrderHead = 0;
        KnownTombstones.Reset();
        AcceptedEntities.Reset();
        AcceptedTombstones.Reset();
        ProtectedUnsatisfied.Reset();
        Counters.Reset();
        Bump(TEXT("initializations"));
        return true;
    }

    void FArsMutableVisualBackend::DestroyEntryVisual(FEntry& Entry)
    {
        if (AActor* Actor = Entry.Actor.Get())
        {
            Bump(TEXT("visuals_removed"));
            Actor->Destroy();
        }
        Entry.Actor = nullptr;
        Entry.Component = nullptr;
        Entry.ActiveGeometry = FGeometryData();
    }

    void FArsMutableVisualBackend::Shutdown()
    {
        if (!IsInGameThread()) { return; }
        Jobs.Reset();
        JobKeyToToken.Reset();
        JobOrder.Reset();
        JobOrderHead = 0;
        InFlightBytes = 0;
        for (TPair<FString, FEntry>& Pair : Entries)
        {
            DestroyEntryVisual(Pair.Value);
        }
        Entries.Reset();
        KnownTombstones.Reset();
        AcceptedEntities.Reset();
        AcceptedTombstones.Reset();
        ProtectedUnsatisfied.Reset();
        WorldWeak.Reset();
        bActivated = false;
        Bump(TEXT("shutdowns"));
    }

    void FArsMutableVisualBackend::RemoveJob(int64 TokenId)
    {
        if (const FBuildJob* Found = Jobs.Find(TokenId))
        {
            if (int64* KeyToken = JobKeyToToken.Find(Found->StableKey))
            {
                if (*KeyToken == TokenId) { JobKeyToToken.Remove(Found->StableKey); }
            }
            InFlightBytes = FMath::Max(0, InFlightBytes - Found->EstimatedBytes);
            Jobs.Remove(TokenId);
        }
    }

    void FArsMutableVisualBackend::CancelJobForKey(const FString& StableKey)
    {
        if (const int64* Token = JobKeyToToken.Find(StableKey))
        {
            RemoveJob(*Token);
        }
    }

    int64 FArsMutableVisualBackend::EnqueueJob(const FEntry& Entry)
    {
        ++NextTokenId;
        FBuildJob Job;
        Job.TokenId = NextTokenId;
        Job.StableKey = Entry.StableKey;
        Job.EntityId = Entry.EntityId;
        Job.Generation = Entry.Generation;
        Job.Revision = Entry.Revision;
        Job.GeometryKey = Entry.GeometryKey;
        Job.GeometrySeed = Entry.GeometrySeed;
        Job.SizeCm = Entry.SizeCm;
        Job.EstimatedBytes = EstimateBoxBytes();
        Job.Attempt = Entry.RetriesUsed;
        Jobs.Add(Job.TokenId, Job);
        JobKeyToToken.Add(Job.StableKey, Job.TokenId);
        JobOrder.Add(Job.TokenId);
        InFlightBytes += Job.EstimatedBytes;
        Bump(TEXT("jobs_enqueued"));
        return Job.TokenId;
    }

    const FEntry* FArsMutableVisualBackend::FindEntry(const FString& EntityId) const
    {
        return Entries.Find(MakeKey(EntityId));
    }

    const FEntry* FArsMutableVisualBackend::FindEntryByStableKey(const FString& StableKey) const
    {
        return Entries.Find(StableKey);
    }

    const FGeometryData* FArsMutableVisualBackend::GetActiveGeometry(const FString& EntityId) const
    {
        const FEntry* Entry = FindEntry(EntityId);
        if (!Entry || Entry->Status != EStatus::Active || Entry->ActiveGeometry.GeometryKey.IsEmpty())
        {
            return nullptr;
        }
        return &Entry->ActiveGeometry;
    }

    TArray<FString> FArsMutableVisualBackend::SortedStableKeys() const
    {
        TArray<FString> Keys;
        Entries.GetKeys(Keys);
        Keys.Sort();
        return Keys;
    }

    int32 FArsMutableVisualBackend::GetActiveVisualCount() const
    {
        int32 Count = 0;
        for (const TPair<FString, FEntry>& Pair : Entries)
        {
            if (Pair.Value.Status == EStatus::Active) { ++Count; }
        }
        return Count;
    }

    FString FArsMutableVisualBackend::GetAcceptedAuthoritativeDigest() const
    {
        TArray<FSnapshotEntity> Sorted = AcceptedEntities;
        Sorted.Sort([](const FSnapshotEntity& A, const FSnapshotEntity& B) { return A.EntityId < B.EntityId; });
        TArray<FString> SortedTombs = AcceptedTombstones;
        SortedTombs.Sort();
        FString Canonical;
        for (const FSnapshotEntity& E : Sorted)
        {
            const FRotator R = E.Transform.Rotator();
            const FVector S = E.Transform.GetScale3D();
            const FVector L = E.Transform.GetLocation();
            Canonical += FString::Printf(TEXT("%s|g%d|r%d|%s|seed%d|size=%.3f,%.3f,%.3f|mat=%s|loc=%.3f,%.3f,%.3f|rot=%.3f,%.3f,%.3f|scale=%.3f,%.3f,%.3f|bounds=%.3f,%.3f,%.3f|p%d|u%d;"),
                *E.EntityId, E.Generation, E.Revision, *E.GeometryKey, E.GeometrySeed,
                E.SizeCm.X, E.SizeCm.Y, E.SizeCm.Z, *E.MaterialPath,
                L.X, L.Y, L.Z, R.Pitch, R.Yaw, R.Roll, S.X, S.Y, S.Z,
                E.BoundsExtentCm.X, E.BoundsExtentCm.Y, E.BoundsExtentCm.Z,
                E.bProtected ? 1 : 0, E.bUnloaded ? 1 : 0);
        }
        for (const FString& T : SortedTombs) { Canonical += TEXT("T:") + T + TEXT(";"); }
        return MutableFnv64Hex(Canonical);
    }

    bool FArsMutableVisualBackend::ValidateSnapshot(const FSnapshot& Snapshot, FString& OutReason) const
    {
        OutReason.Reset();
        if (Snapshot.SchemaVersion != TEXT("ars.mutable.snapshot.v1"))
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
        if (Snapshot.Entities.Num() > Caps.MaxEntities)
        {
            OutReason = TEXT("ENTITY_CAP_EXCEEDED");
            return false;
        }
        if (Snapshot.Tombstones.Num() > Caps.MaxEntities)
        {
            OutReason = TEXT("TOMBSTONE_CAP_EXCEEDED");
            return false;
        }
        TSet<FString> Seen;
        TSet<FString> SnapshotTombs;
        for (const FString& T : Snapshot.Tombstones)
        {
            if (T.IsEmpty()) { OutReason = TEXT("MALFORMED_TOMBSTONE"); return false; }
            SnapshotTombs.Add(T);
        }
        for (const FSnapshotEntity& E : Snapshot.Entities)
        {
            if (E.EntityId.IsEmpty()) { OutReason = TEXT("MALFORMED_ENTITY_ID"); return false; }
            if (Seen.Contains(E.EntityId)) { OutReason = TEXT("DUPLICATE_ENTITY_ID"); return false; }
            Seen.Add(E.EntityId);
            if (SnapshotTombs.Contains(E.EntityId) || KnownTombstones.Contains(E.EntityId))
            {
                OutReason = TEXT("TOMBSTONED_NO_REGEN");
                return false;
            }
            if (E.Generation <= 0 || E.Revision <= 0 || E.GeometryKey.IsEmpty() || E.MaterialPath.IsEmpty()
                || !FMath::IsFinite(E.SizeCm.X) || !FMath::IsFinite(E.SizeCm.Y) || !FMath::IsFinite(E.SizeCm.Z)
                || E.SizeCm.X <= 0.0f || E.SizeCm.Y <= 0.0f || E.SizeCm.Z <= 0.0f
                || !FMath::IsFinite(E.BoundsExtentCm.X) || !FMath::IsFinite(E.BoundsExtentCm.Y) || !FMath::IsFinite(E.BoundsExtentCm.Z)
                || E.BoundsExtentCm.X <= 0.0f || E.BoundsExtentCm.Y <= 0.0f || E.BoundsExtentCm.Z <= 0.0f)
            {
                OutReason = TEXT("MALFORMED_ENTITY");
                return false;
            }
        }
        return true;
    }

    bool FArsMutableVisualBackend::ApplyInPlaceUpdate(FEntry& Entry, const FSnapshotEntity& Entity, FString& OutReason)
    {
        OutReason.Reset();
        UProceduralMeshComponent* Comp = Entry.Component.Get();
        AActor* Actor = Entry.Actor.Get();
        if (!Comp || !Actor)
        {
            OutReason = TEXT("VISUAL_MISSING");
            return false;
        }
        UMaterialInterface* Material = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *Entity.MaterialPath));
        if (!Material)
        {
            OutReason = TEXT("MISSING_MATERIAL");
            return false;
        }
        Comp->SetMaterial(0, Material);
        Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Comp->SetVisibility(true);
        Actor->SetActorTransform(Entity.Transform, false, nullptr, ETeleportType::TeleportPhysics);
        Entry.ActiveGeometry.Revision = Entity.Revision;
        Entry.ActiveGeometry.Generation = Entity.Generation;
        Bump(TEXT("visuals_updated"));
        return true;
    }

    bool FArsMutableVisualBackend::ValidateGeometryForEntry(const FGeometryData& Geometry, const FEntry& Entry, FString& OutReason) const
    {
        OutReason.Reset();
        if (Geometry.GeometryKey != Entry.GeometryKey)
        {
            OutReason = TEXT("GEOMETRY_KEY_MISMATCH");
            return false;
        }
        if (Geometry.GeometrySeed != Entry.GeometrySeed)
        {
            OutReason = TEXT("GEOMETRY_SEED_MISMATCH");
            return false;
        }
        if (!Geometry.Sections.IsEmpty())
        {
            if (!Geometry.ValidateSections(Caps))
            {
                OutReason = TEXT("INVALID_VISUAL_SECTIONS");
                return false;
            }
        }
        else
        {
            if (Geometry.Vertices.Num() <= 0 || Geometry.Triangles.Num() <= 0 || Geometry.Triangles.Num() % 3 != 0
            || Geometry.Normals.Num() != Geometry.Vertices.Num())
        {
            OutReason = TEXT("MALFORMED_GEOMETRY");
            return false;
        }
        if (Geometry.Vertices.Num() > Caps.MaxVertices || Geometry.Triangles.Num() / 3 > Caps.MaxTriangles)
        {
            OutReason = TEXT("GEOMETRY_CAP_EXCEEDED");
            return false;
        }
        const int32 Bytes = Geometry.Vertices.Num() * 12 + Geometry.Triangles.Num() * 4 + Geometry.Normals.Num() * 12;
        if (Bytes > Caps.MaxMeshBytes || Bytes > Caps.MaxInFlightBytes)
        {
            OutReason = TEXT("MESH_BYTES_CAP_EXCEEDED");
            return false;
        }
        if (Geometry.NumBytes != Bytes)
        {
            OutReason = TEXT("INVALID_GEOMETRY_BYTES");
            return false;
        }
        }
        if (!Geometry.LocalBounds.IsValid || !FMath::IsFinite(Geometry.LocalBounds.Min.X) || !FMath::IsFinite(Geometry.LocalBounds.Min.Y)
            || !FMath::IsFinite(Geometry.LocalBounds.Min.Z) || !FMath::IsFinite(Geometry.LocalBounds.Max.X)
            || !FMath::IsFinite(Geometry.LocalBounds.Max.Y) || !FMath::IsFinite(Geometry.LocalBounds.Max.Z))
        {
            OutReason = TEXT("INVALID_GEOMETRY_BOUNDS");
            return false;
        }
        const FVector Extent = Geometry.LocalBounds.GetExtent();
        if (Extent.X <= 0.0 || Extent.Y <= 0.0 || Extent.Z <= 0.0
            || Extent.X > Entry.BoundsExtentCm.X * 1.01 + 0.5 || Extent.Y > Entry.BoundsExtentCm.Y * 1.01 + 0.5
            || Extent.Z > Entry.BoundsExtentCm.Z * 1.01 + 0.5)
        {
            OutReason = TEXT("GEOMETRY_BOUNDS_MISMATCH");
            return false;
        }
        for (const FVector& V : Geometry.Vertices)
        {
            if (!FMath::IsFinite(V.X) || !FMath::IsFinite(V.Y) || !FMath::IsFinite(V.Z))
            {
                OutReason = TEXT("NON_FINITE_VERTEX");
                return false;
            }
        }
        for (const FVector& N : Geometry.Normals)
        {
            if (!FMath::IsFinite(N.X) || !FMath::IsFinite(N.Y) || !FMath::IsFinite(N.Z))
            {
                OutReason = TEXT("NON_FINITE_NORMAL");
                return false;
            }
        }
        for (const int32 Index : Geometry.Triangles)
        {
            if (Index < 0 || Index >= Geometry.Vertices.Num())
            {
                OutReason = TEXT("TRIANGLE_INDEX_OUT_OF_RANGE");
                return false;
            }
        }
        return true;
    }

    bool FArsMutableVisualBackend::CommitGeometry(FEntry& Entry, const FGeometryData& Geometry, FString& OutError)
    {
        OutError.Reset();
        UWorld* World = WorldWeak.Get();
        if (!World) { OutError = TEXT("NO_WORLD"); return false; }
        UMaterialInterface* Material = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *Entry.MaterialPath));
        if (!Material) { OutError = TEXT("MISSING_MATERIAL"); return false; }
        AActor* Actor = Entry.Actor.Get();
        UProceduralMeshComponent* Comp = Entry.Component.Get();
        if (!Actor || !Comp)
        {
            Actor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
            if (!Actor) { OutError = TEXT("SPAWN_ACTOR_FAILED"); return false; }
            Comp = NewObject<UProceduralMeshComponent>(Actor);
            Actor->SetRootComponent(Comp);
            Comp->RegisterComponent();
            Entry.Actor = Actor;
            Entry.Component = Comp;
        }
        Comp->SetMaterial(0, Material);
        Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Comp->SetCastShadow(true);
        Comp->SetVisibility(true);
        if (!Geometry.Sections.IsEmpty())
        {
            Comp->ClearAllMeshSections();
            for(int32 Slot=0;Slot<Geometry.Sections.Num();++Slot)
                Comp->SetProcMeshSection(Slot,Geometry.Sections[Slot]);
        }
        else
        {
            if(Comp->GetNumSections()>1) Comp->ClearAllMeshSections();
            TArray<FVector2D> EmptyUV;
        TArray<FLinearColor> EmptyColors;
        TArray<FProcMeshTangent> EmptyTangents;
        Comp->CreateMeshSection_LinearColor(0, Geometry.Vertices, Geometry.Triangles, Geometry.Normals,
            EmptyUV, EmptyUV, EmptyUV, EmptyUV, EmptyColors, EmptyTangents, false, false);
        }
        Actor->SetActorTransform(Entry.Transform, false, nullptr, ETeleportType::TeleportPhysics);
        Entry.ActiveGeometry = Geometry;
        Entry.ActiveGeometry.Revision = Entry.Revision;
        Entry.ActiveGeometry.Generation = Entry.Generation;
        Entry.Status = EStatus::Active;
        Bump(TEXT("visuals_created"));
        return true;
    }

    bool FArsMutableVisualBackend::ApplySnapshot(const FSnapshot& Snapshot, FString& OutReason)
    {
        OutReason.Reset();
        if (!IsInGameThread()) { OutReason = TEXT("NOT_GAME_THREAD"); return false; }
        if (!bActivated || !WorldWeak.IsValid()) { OutReason = TEXT("NOT_INITIALIZED"); return false; }
        if (!ValidateSnapshot(Snapshot, OutReason))
        {
            Bump(TEXT("snapshots_rejected"));
            return false;
        }
        LastSequence = Snapshot.Sequence;
        AcceptedEntities = Snapshot.Entities;
        AcceptedTombstones = Snapshot.Tombstones;
        Bump(TEXT("snapshots_applied"));

        for (const FString& Tomb : Snapshot.Tombstones)
        {
            const FString Key = MakeKey(Tomb);
            CancelJobForKey(Key);
            if (FEntry* Old = Entries.Find(Key))
            {
                DestroyEntryVisual(*Old);
                Entries.Remove(Key);
                Bump(TEXT("tombstones_removed"));
            }
            ProtectedUnsatisfied.Remove(Tomb);
            KnownTombstones.Add(Tomb);
        }

        TSet<FString> SnapshotIds;
        SnapshotIds.Reserve(Snapshot.Entities.Num());
        for (const FSnapshotEntity& E : Snapshot.Entities) { SnapshotIds.Add(E.EntityId); }
        TArray<FString> ExistingKeys = SortedStableKeys();
        for (const FString& Key : ExistingKeys)
        {
            const FEntry* E = Entries.Find(Key);
            if (E && !SnapshotIds.Contains(E->EntityId))
            {
                const FString RemovedId = E->EntityId;
                CancelJobForKey(Key);
                DestroyEntryVisual(Entries[Key]);
                Entries.Remove(Key);
                ProtectedUnsatisfied.Remove(RemovedId);
                Bump(TEXT("entries_removed"));
            }
        }

        TArray<const FSnapshotEntity*> Sorted;
        Sorted.Reserve(Snapshot.Entities.Num());
        for (const FSnapshotEntity& E : Snapshot.Entities) { Sorted.Add(&E); }
        Sorted.Sort([](const FSnapshotEntity& A, const FSnapshotEntity& B)
        {
            if (A.bProtected != B.bProtected) { return A.bProtected; }
            return A.EntityId < B.EntityId;
        });

        for (const FSnapshotEntity* Entity : Sorted)
        {
            const FString Key = MakeKey(Entity->EntityId);
            FEntry* Existing = Entries.Find(Key);
            const bool bIsNew = Existing == nullptr;
            if (bIsNew)
            {
                FEntry Fresh;
                Fresh.StableKey = Key;
                Fresh.EntityId = Entity->EntityId;
                Fresh.GeometryKey = Entity->GeometryKey;
                Fresh.GeometrySeed = Entity->GeometrySeed;
                Fresh.SizeCm = Entity->SizeCm;
                Fresh.Generation = Entity->Generation;
                Fresh.Revision = Entity->Revision;
                Existing = &Entries.Add(Key, Fresh);
                Bump(TEXT("entries_created"));
            }
            FEntry& Entry = *Existing;
            const bool bGeometrySame = !bIsNew && Entry.Generation == Entity->Generation
                && Entry.GeometryKey == Entity->GeometryKey && Entry.GeometrySeed == Entity->GeometrySeed
                && Entry.SizeCm.Equals(Entity->SizeCm, 0.001);
            const bool bWasActive = !bIsNew && Entry.Status == EStatus::Active;
            const bool bWasPending = !bIsNew && Entry.Status == EStatus::Pending;
            const bool bUnchangedPending = bWasPending && bGeometrySame && !Entity->bUnloaded
                && Entry.Revision == Entity->Revision && Entry.MaterialPath == Entity->MaterialPath
                && Entry.Transform.Equals(Entity->Transform, 0.0001);
            Entry.EntityId = Entity->EntityId;
            Entry.Generation = Entity->Generation;
            Entry.Revision = Entity->Revision;
            Entry.GeometryKey = Entity->GeometryKey;
            Entry.GeometrySeed = Entity->GeometrySeed;
            Entry.SizeCm = Entity->SizeCm;
            Entry.MaterialPath = Entity->MaterialPath;
            Entry.Transform = Entity->Transform;
            Entry.BoundsExtentCm = Entity->BoundsExtentCm;
            Entry.bProtected = Entity->bProtected;
            Entry.bUnloaded = Entity->bUnloaded;

            if (bUnchangedPending)
            {
                continue;
            }
            if (Entity->bUnloaded)
            {
                CancelJobForKey(Key);
                DestroyEntryVisual(Entry);
                Entry.Status = EStatus::Unloaded;
                Entry.PendingToken = 0;
                Bump(TEXT("unloaded_visuals"));
                continue;
            }
            if (bWasActive && bGeometrySame)
            {
                if (ApplyInPlaceUpdate(Entry, *Entity, OutReason))
                {
                    Entry.Status = EStatus::Active;
                    Entry.LastError.Reset();
                    continue;
                }
                DestroyEntryVisual(Entry);
                Entry.Status = EStatus::Unavailable;
                Entry.LastError = OutReason;
                if (Entry.bProtected) { AddProtectedUnsatisfied(Entry.EntityId); }
                Bump(TEXT("errors"));
                continue;
            }

            // Geometry invalidation: remove old pending work and old visual before queueing new build.
            CancelJobForKey(Key);
            if (Entry.Actor.IsValid() || Entry.Component.IsValid())
            {
                DestroyEntryVisual(Entry);
                Bump(TEXT("invalidations"));
            }
            Entry.PendingToken = 0;
            Entry.LastError.Reset();
            if (Jobs.Num() >= Caps.MaxJobs || InFlightBytes + EstimateBoxBytes() > Caps.MaxInFlightBytes
                || EstimateBoxBytes() > Caps.MaxInFlightBytes)
            {
                Entry.Status = EStatus::QueueRejected;
                Bump(TEXT("queue_rejected"));
                if (Entry.bProtected) { AddProtectedUnsatisfied(Entry.EntityId); }
                continue;
            }
            const int64 Token = EnqueueJob(Entry);
            Entry.PendingToken = Token;
            Entry.Status = EStatus::Pending;
            Entry.RetriesUsed = 0;
            if (!bIsNew) { Bump(TEXT("invalidations")); }
        }
        return true;
    }

    int32 FArsMutableVisualBackend::ProcessBuildJobs(int32 WorkBudget)
    {
        if (!IsInGameThread() || !bActivated || !WorldWeak.IsValid() || Jobs.Num() == 0)
        {
            return 0;
        }
        const int32 Budget = FMath::Clamp(WorkBudget > 0 ? WorkBudget : 16, 1, Caps.MaxJobs);
        int32 Processed = 0;
        while (Processed < Budget && Jobs.Num() > 0)
        {
            while (JobOrderHead < JobOrder.Num() && !Jobs.Contains(JobOrder[JobOrderHead]))
            {
                ++JobOrderHead;
            }
            if (JobOrderHead >= JobOrder.Num())
            {
                break;
            }
            const int64 Token = JobOrder[JobOrderHead++];
            const FBuildJob* Found = Jobs.Find(Token);
            if (!Found) { continue; }
            const FBuildJob Job = *Found;
            RemoveJob(Token);
            FEntry* Entry = Entries.Find(Job.StableKey);
            if (!Entry || Entry->Status != EStatus::Pending || Entry->PendingToken != Token
                || Entry->Generation != Job.Generation || Entry->Revision != Job.Revision)
            {
                Bump(TEXT("stale_dropped"));
                ++Processed;
                continue;
            }
            FString LastError;
            bool bApplied = false;
            const int32 MaxAttempts = 1 + Caps.MaxRetries;
            for (int32 Attempt = 0; Attempt < MaxAttempts; ++Attempt)
            {
                FGeometryData Geometry;
                FString StepError;
                if (GenerateBoxGeometry(Job.GeometryKey, Job.GeometrySeed, Job.SizeCm, Caps.MaxVertices, Caps.MaxTriangles, Caps.MaxMeshBytes, Geometry, StepError))
                {
                    if (CommitGeometry(*Entry, Geometry, StepError))
                    {
                        bApplied = true;
                        Entry->RetriesUsed = Attempt;
                        break;
                    }
                }
                LastError = StepError;
                if (Attempt + 1 < MaxAttempts)
                {
                    Entry->RetriesUsed = Attempt + 1;
                    Bump(TEXT("retries"));
                }
            }
            if (bApplied)
            {
                Entry->PendingToken = 0;
                Bump(TEXT("pending_processed"));
            }
            else
            {
                DestroyEntryVisual(*Entry);
                Entry->Status = EStatus::Unavailable;
                Entry->LastError = LastError;
                if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
                Bump(TEXT("errors"));
                if (!LastError.IsEmpty()) { Counters.FindOrAdd(LastError) += 1; }
            }
            ++Processed;
        }
        if (JobOrderHead >= 1024 && JobOrderHead * 2 >= JobOrder.Num())
        {
            TArray<int64> Filtered;
            Filtered.Reserve(Jobs.Num());
            for (int32 i = JobOrderHead; i < JobOrder.Num(); ++i)
            {
                if (Jobs.Contains(JobOrder[i])) { Filtered.Add(JobOrder[i]); }
            }
            JobOrder = MoveTemp(Filtered);
            JobOrderHead = 0;
        }
        if (Jobs.Num() == 0)
        {
            JobOrder.Reset();
            JobOrderHead = 0;
        }
        return Processed;
    }

    bool FArsMutableVisualBackend::CompleteBuild(int64 TokenId, const FGeometryData& Geometry, FString& OutResult)
    {
        OutResult.Reset();
        if (!IsInGameThread() || !bActivated) { OutResult = TEXT("NOT_ACTIVE_OR_NOT_GAME_THREAD"); return false; }
        const FBuildJob* Found = Jobs.Find(TokenId);
        if (!Found)
        {
            OutResult = TEXT("DROPPED_CANCELLED_OR_UNKNOWN");
            Bump(TEXT("stale_dropped"));
            return false;
        }
        const FBuildJob Job = *Found;
        RemoveJob(TokenId);
        FEntry* Entry = Entries.Find(Job.StableKey);
        if (!Entry || Entry->Status != EStatus::Pending || Entry->PendingToken != TokenId
            || Entry->Generation != Job.Generation || Entry->Revision != Job.Revision)
        {
            OutResult = TEXT("DROPPED_STALE");
            Bump(TEXT("stale_dropped"));
            return false;
        }
        FString Reason;
        if (!ValidateGeometryForEntry(Geometry, *Entry, Reason))
        {
            DestroyEntryVisual(*Entry);
            Entry->Status = EStatus::Unavailable;
            Entry->LastError = Reason;
            if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
            Bump(TEXT("errors"));
            OutResult = TEXT("REJECTED_GEOMETRY:") + Reason;
            return false;
        }
        FString CommitError;
        if (!CommitGeometry(*Entry, Geometry, CommitError))
        {
            DestroyEntryVisual(*Entry);
            Entry->Status = EStatus::Unavailable;
            Entry->LastError = CommitError;
            if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
            Bump(TEXT("errors"));
            OutResult = TEXT("DROPPED_ERROR:") + CommitError;
            return false;
        }
        Entry->PendingToken = 0;
        Bump(TEXT("pending_processed"));
        OutResult = TEXT("APPLIED");
        return true;
    }

    bool FArsMutableVisualBackend::FailBuild(int64 TokenId, FString& OutResult)
    {
        OutResult.Reset();
        if (!IsInGameThread() || !bActivated) { OutResult = TEXT("NOT_ACTIVE_OR_NOT_GAME_THREAD"); return false; }
        const FBuildJob* Found = Jobs.Find(TokenId);
        if (!Found)
        {
            OutResult = TEXT("DROPPED_CANCELLED_OR_UNKNOWN");
            Bump(TEXT("stale_dropped"));
            return false;
        }
        const FBuildJob Job = *Found;
        RemoveJob(TokenId);
        FEntry* Entry = Entries.Find(Job.StableKey);
        if (!Entry || Entry->Status != EStatus::Pending || Entry->PendingToken != TokenId)
        {
            OutResult = TEXT("DROPPED_STALE");
            Bump(TEXT("stale_dropped"));
            return false;
        }
        DestroyEntryVisual(*Entry);
        Entry->Status = EStatus::Unavailable;
        Entry->LastError = TEXT("BUILD_FAILED");
        if (Entry->bProtected) { AddProtectedUnsatisfied(Entry->EntityId); }
        Bump(TEXT("errors"));
        OutResult = TEXT("FAILED");
        return true;
    }
}
