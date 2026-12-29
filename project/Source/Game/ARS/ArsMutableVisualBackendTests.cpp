// ARS-03 native scoped automation tests: real PMC visual geometry + independent collision oracle.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsMutableVisualBackend.h"
#include "Components/BoxComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace ArsMutableTests
{
    using namespace ArsMutable;

    static UWorld* CreateMutableWorld()
    {
        const UWorld::InitializationValues Init = UWorld::InitializationValues()
            .AllowAudioPlayback(false)
            .CreatePhysicsScene(true)
            .CreateNavigation(false)
            .CreateAISystem(false)
            .ShouldSimulatePhysics(false);
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
        if (World)
        {
            World->InitializeActorsForPlay(FURL());
            World->BeginPlay();
        }
        return World;
    }

    static FSnapshotEntity MakeMutableEntity(const FString& Id, const FVector& Size, const FVector& Location, bool bProtected = false)
    {
        FSnapshotEntity E;
        E.EntityId = Id;
        E.Generation = 1;
        E.Revision = 1;
        E.GeometryKey = TEXT("box_test");
        E.GeometrySeed = 1;
        E.SizeCm = Size;
        E.BoundsExtentCm = Size * 0.5;
        E.Transform = FTransform(FRotator::ZeroRotator, Location, FVector(1.0f));
        E.MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
        E.bProtected = bProtected;
        return E;
    }

    static FSnapshot MakeMutableSnapshot(const FString& WorldId, int64 Seq, const TArray<FSnapshotEntity>& Entities, const TArray<FString>& Tombstones = TArray<FString>())
    {
        FSnapshot S;
        S.WorldId = WorldId;
        S.Epoch = 1;
        S.Sequence = Seq;
        S.Entities = Entities;
        S.Tombstones = Tombstones;
        return S;
    }

    static FString MutableWorldId(UWorld* World)
    {
        return FString::Printf(TEXT("world:%s"), *World->GetName());
    }

    static int32 CountMutableWorldActors(UWorld* World)
    {
        int32 Count = 0;
        for (TActorIterator<AActor> It(World); It; ++It) { ++Count; }
        return Count;
    }

    static bool BoxBoundsMatch(UProceduralMeshComponent* Comp, const FVector& SizeCm)
    {
        if (!Comp) { return false; }
        FProcMeshSection* Section = Comp->GetProcMeshSection(0);
        if (!Section) { return false; }
        const FVector H = SizeCm * 0.5;
        return Section->SectionLocalBox.Min.Equals(-H, 0.01) && Section->SectionLocalBox.Max.Equals(H, 0.01);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsMutableIdentityDigestTest,
    "Game.ARS.Mutable.IdentityAndAuthoritativeDigest",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsMutableIdentityDigestTest::RunTest(const FString& Parameters)
{
    using namespace ArsMutable;
    using namespace ArsMutableTests;
    UWorld* World = CreateMutableWorld();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const int32 BaselineActors = CountMutableWorldActors(World);
    FArsMutableVisualBackend Backend;
    TestTrue(TEXT("default off"), Backend.IsDefaultOff() && !Backend.IsActivated() && !Backend.IsDefaultActivationEnabled());
    TestTrue(TEXT("actuator off"), !Backend.bAutomaticActuator && Backend.ActuatorGrant == TEXT("NONE_IN_THIS_GATE"));
    FString Reason;
    TestFalse(TEXT("apply before init"), Backend.ApplySnapshot(FSnapshot(), Reason));
    TestEqual(TEXT("not initialized reason"), Reason, FString(TEXT("NOT_INITIALIZED")));
    FCaps Caps;
    Caps.MaxEntities = 16; Caps.MaxJobs = 16; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
    Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
    TestTrue(TEXT("init"), Backend.Initialize(World, Caps, Reason));
    FSnapshotEntity E1 = MakeMutableEntity(TEXT("e1"), FVector(100, 80, 60), FVector(10, 20, 30));
    FSnapshotEntity E2 = MakeMutableEntity(TEXT("e2"), FVector(40, 40, 40), FVector(-50, 0, 0));
    TArray<FSnapshotEntity> List;
    List.Add(E1); List.Add(E2);
    const FString WorldId = MutableWorldId(World);
    TestTrue(TEXT("snapshot apply"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, List), Reason));
    TestEqual(TEXT("two pending jobs"), Backend.GetPendingJobCount(), 2);
    TestEqual(TEXT("in-flight bytes"), Backend.GetInFlightBytes(), 2 * FArsMutableVisualBackend::EstimateBoxBytes());
    TestTrue(TEXT("no visual before process"), Backend.GetActiveVisualCount() == 0);
    TestEqual(TEXT("process jobs"), Backend.ProcessBuildJobs(8), 2);
    TestTrue(TEXT("two active visuals"), Backend.GetActiveVisualCount() == 2 && Backend.GetPendingJobCount() == 0 && Backend.GetInFlightBytes() == 0);
    const FEntry* E1Entry = Backend.FindEntry(TEXT("e1"));
    TestTrue(TEXT("e1 active"), E1Entry && E1Entry->Status == EStatus::Active && E1Entry->Generation == 1 && E1Entry->Revision == 1);
    UProceduralMeshComponent* E1Comp = E1Entry ? E1Entry->Component.Get() : nullptr;
    TestNotNull(TEXT("e1 pmc component"), E1Comp);
    if (E1Comp && E1Entry)
    {
        TestEqual(TEXT("e1 section count"), E1Comp->GetNumSections(), 1);
        TestTrue(TEXT("e1 section bounds match authoritative size"), BoxBoundsMatch(E1Comp, FVector(100, 80, 60)));
        TestTrue(TEXT("e1 actual actor transform"), E1Entry->Actor.IsValid() && E1Entry->Actor->GetActorLocation().Equals(FVector(10, 20, 30), 0.01));
        TestTrue(TEXT("e1 visual no collision"), E1Comp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
        const FGeometryData* ActiveGeom = Backend.GetActiveGeometry(TEXT("e1"));
        TestTrue(TEXT("e1 active geometry metadata"), ActiveGeom && ActiveGeom->Vertices.Num() == 24 && ActiveGeom->Triangles.Num() == 36 && ActiveGeom->NumBytes == FArsMutableVisualBackend::EstimateBoxBytes());
    }
    const FString Digest1 = Backend.GetAcceptedAuthoritativeDigest();
    // Equivalent snapshot with reordered entities must produce the same order-independent digest.
    TArray<FSnapshotEntity> Reordered;
    Reordered.Add(E2); Reordered.Add(E1);
    TestTrue(TEXT("reordered snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 2, Reordered), Reason));
    TestEqual(TEXT("digest order independent"), Backend.GetAcceptedAuthoritativeDigest(), Digest1);
    // Transform/revision-only update: in-place, no rebuild, actual actor transform updated, digest changes.
    FSnapshotEntity E1Moved = E1;
    E1Moved.Revision = 2;
    E1Moved.Transform = FTransform(FRotator::ZeroRotator, FVector(111, 22, 33), FVector(1.0f));
    List[0] = E1Moved;
    TestTrue(TEXT("transform update"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 3, List), Reason));
    TestEqual(TEXT("transform update no pending job"), Backend.GetPendingJobCount(), 0);
    const FEntry* E1Updated = Backend.FindEntry(TEXT("e1"));
    TestTrue(TEXT("transform updated in place"), E1Updated && E1Updated->Status == EStatus::Active && E1Updated->Actor.IsValid()
        && E1Updated->Actor->GetActorLocation().Equals(FVector(111, 22, 33), 0.01) && E1Updated->Revision == 2);
    TestFalse(TEXT("digest changes with transform/revision"), Backend.GetAcceptedAuthoritativeDigest() == Digest1);
    Backend.Shutdown();
    TestTrue(TEXT("shutdown clears"), Backend.IsDefaultOff() && Backend.GetActiveVisualCount() == 0 && Backend.GetPendingJobCount() == 0 && Backend.GetInFlightBytes() == 0);
    TestEqual(TEXT("shutdown removes backend actors"), CountMutableWorldActors(World), BaselineActors);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsMutableCollisionOracleTest,
    "Game.ARS.Mutable.GeometryChangeCollisionOracle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsMutableCollisionOracleTest::RunTest(const FString& Parameters)
{
    using namespace ArsMutable;
    using namespace ArsMutableTests;
    UWorld* World = CreateMutableWorld();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    AActor* ColliderActor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
    UBoxComponent* Collider = NewObject<UBoxComponent>(ColliderActor);
    ColliderActor->SetRootComponent(Collider);
    Collider->SetBoxExtent(FVector(50.0f));
    Collider->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Collider->SetCollisionResponseToAllChannels(ECR_Ignore);
    Collider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Collider->RegisterComponent();
    const int32 BaselineActors = CountMutableWorldActors(World);

    auto QueryOracle = [World, Collider, ColliderActor](bool& bHitRoot, int32& OverlapCount, bool& bOverlapRoot, bool& bOverlapVisual, UProceduralMeshComponent* VisualComp)
    {
        FCollisionQueryParams Params(FName(TEXT("ArsMutableOracle")), false);
        FHitResult Hit;
        const bool bHit = World->LineTraceSingleByChannel(Hit, FVector(300, 0, 0), FVector(-300, 0, 0), ECC_Visibility, Params);
        bHitRoot = bHit && Hit.GetActor() == ColliderActor && Hit.GetComponent() == Collider;
        TArray<FOverlapResult> Overlaps;
        World->OverlapMultiByChannel(Overlaps, FVector::ZeroVector, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(10.0f), Params);
        OverlapCount = Overlaps.Num();
        bOverlapRoot = false;
        bOverlapVisual = false;
        for (const FOverlapResult& O : Overlaps)
        {
            if (O.GetComponent() == Collider) { bOverlapRoot = true; }
            if (VisualComp && O.GetComponent() == VisualComp) { bOverlapVisual = true; }
        }
    };

    FArsMutableVisualBackend Backend;
    FCaps Caps;
    Caps.MaxEntities = 8; Caps.MaxJobs = 8; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
    Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
    FString Reason;
    TestTrue(TEXT("init"), Backend.Initialize(World, Caps, Reason));
    const FString WorldId = MutableWorldId(World);
    FSnapshotEntity E = MakeMutableEntity(TEXT("visual"), FVector(100, 100, 100), FVector(0, 0, 0));
    TArray<FSnapshotEntity> List;
    List.Add(E);
    TestTrue(TEXT("snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, List), Reason));
    TestTrue(TEXT("process"), Backend.ProcessBuildJobs(4) == 1);
    const FEntry* Entry = Backend.FindEntry(TEXT("visual"));
    UProceduralMeshComponent* Comp = Entry ? Entry->Component.Get() : nullptr;
    TestTrue(TEXT("visual active"), Entry && Entry->Status == EStatus::Active && Comp != nullptr);
    TestTrue(TEXT("initial geometry bounds"), BoxBoundsMatch(Comp, FVector(100, 100, 100)));
    bool bHitRoot = false, bOverlapRoot = false, bOverlapVisual = false; int32 OverlapCount = 0;
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, Comp);
    TestTrue(TEXT("oracle baseline intact"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    const FString DigestBefore = Backend.GetAcceptedAuthoritativeDigest();

    // Real geometry change: old representation invalidated before new build; collider unchanged.
    FSnapshotEntity EChanged = E;
    EChanged.Revision = 2;
    EChanged.GeometryKey = TEXT("box_test_v2");
    EChanged.GeometrySeed = 2;
    EChanged.SizeCm = FVector(200, 100, 50);
    EChanged.BoundsExtentCm = FVector(100, 50, 25);
    List[0] = EChanged;
    TestTrue(TEXT("geometry change snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 2, List), Reason));
    TestTrue(TEXT("old geometry invalidated"), Backend.GetActiveVisualCount() == 0 && Backend.GetActiveGeometry(TEXT("visual")) == nullptr && Backend.GetPendingJobCount() == 1);
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, nullptr);
    TestTrue(TEXT("oracle unchanged while rebuilding"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    TestTrue(TEXT("collider unchanged"), Collider->GetComponentLocation().Equals(FVector::ZeroVector, 0.001));
    TestFalse(TEXT("digest changed on geometry edit"), Backend.GetAcceptedAuthoritativeDigest() == DigestBefore);
    TestEqual(TEXT("rebuild processed"), Backend.ProcessBuildJobs(4), 1);
    Entry = Backend.FindEntry(TEXT("visual"));
    Comp = Entry ? Entry->Component.Get() : nullptr;
    TestTrue(TEXT("new geometry active"), Entry && Entry->Status == EStatus::Active && Comp != nullptr);
    TestTrue(TEXT("new geometry bounds match authoritative size"), BoxBoundsMatch(Comp, FVector(200, 100, 50)));
    TestTrue(TEXT("new geometry still NoCollision"), Comp && Comp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, Comp);
    TestTrue(TEXT("oracle after geometry change"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    TestTrue(TEXT("collider channel unchanged"), Collider->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block);

    // Negative control: independent temporary blocking collider must be detected by oracle.
    AActor* TempActor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
    UBoxComponent* TempBox = NewObject<UBoxComponent>(TempActor);
    TempActor->SetRootComponent(TempBox);
    TempBox->SetBoxExtent(FVector(10.0f));
    TempBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    TempBox->SetCollisionResponseToAllChannels(ECR_Ignore);
    TempBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    TempBox->RegisterComponent();
    bool bBadHit = false, bBadRoot = false, bBadVisual = false; int32 BadCount = 0;
    QueryOracle(bBadHit, BadCount, bBadRoot, bBadVisual, Comp);
    TestTrue(TEXT("negative control detects extra blocker"), BadCount >= 2);
    TempActor->Destroy();
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, Comp);
    TestTrue(TEXT("oracle restored"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);

    // Material change in place keeps geometry/bounds and updates actual material.
    FSnapshotEntity EMat = EChanged;
    EMat.Revision = 3;
    EMat.MaterialPath = TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial");
    List[0] = EMat;
    TestTrue(TEXT("material change snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 3, List), Reason));
    TestTrue(TEXT("material change in place no rebuild"), Backend.GetPendingJobCount() == 0 && Backend.GetActiveVisualCount() == 1);
    Entry = Backend.FindEntry(TEXT("visual"));
    Comp = Entry ? Entry->Component.Get() : nullptr;
    UMaterialInterface* ExpectedMat = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *EMat.MaterialPath));
    TestTrue(TEXT("material updated on component"), Comp && ExpectedMat && Comp->GetMaterial(0) == ExpectedMat);
    TestTrue(TEXT("geometry bounds kept after material change"), BoxBoundsMatch(Comp, FVector(200, 100, 50)));

    // Unload visual only (entity record remains); reload rebuilds; collider never touched.
    FSnapshotEntity EUnloaded = EMat; EUnloaded.Revision = 4; EUnloaded.bUnloaded = true;
    List[0] = EUnloaded;
    TestTrue(TEXT("unload snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 4, List), Reason));
    const FEntry* UnloadedEntry = Backend.FindEntry(TEXT("visual"));
    TestTrue(TEXT("unload keeps entity record, destroys visual"), UnloadedEntry && UnloadedEntry->Status == EStatus::Unloaded
        && !UnloadedEntry->Actor.IsValid() && Backend.GetActiveVisualCount() == 0);
    FSnapshotEntity EReload = EChanged; EReload.Revision = 5; EReload.MaterialPath = EMat.MaterialPath;
    List[0] = EReload;
    TestTrue(TEXT("reload snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 5, List), Reason));
    TestTrue(TEXT("reload pending"), Backend.GetPendingJobCount() == 1);
    TestEqual(TEXT("reload processed"), Backend.ProcessBuildJobs(4), 1);
    Entry = Backend.FindEntry(TEXT("visual"));
    Comp = Entry ? Entry->Component.Get() : nullptr;
    TestTrue(TEXT("reload actual bounds"), Entry && Entry->Status == EStatus::Active && BoxBoundsMatch(Comp, FVector(200, 100, 50)));
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, Comp);
    TestTrue(TEXT("oracle after reload"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    Backend.Shutdown();
    TestEqual(TEXT("shutdown removes visual actors only"), CountMutableWorldActors(World), BaselineActors);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsMutableStaleLifetimeTest,
    "Game.ARS.Mutable.StaleAsyncTombstoneAndLifetime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsMutableStaleLifetimeTest::RunTest(const FString& Parameters)
{
    using namespace ArsMutable;
    using namespace ArsMutableTests;
    UWorld* World = CreateMutableWorld();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    FArsMutableVisualBackend Backend;
    FCaps Caps;
    Caps.MaxEntities = 16; Caps.MaxJobs = 16; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
    Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
    FString Reason;
    TestTrue(TEXT("init"), Backend.Initialize(World, Caps, Reason));
    const FString WorldId = MutableWorldId(World);
    FSnapshotEntity A1 = MakeMutableEntity(TEXT("a1"), FVector(100, 100, 100), FVector::ZeroVector);
    TArray<FSnapshotEntity> List;
    List.Add(A1);
    TestTrue(TEXT("apply rev1"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, List), Reason));
    const FEntry* Entry = Backend.FindEntry(TEXT("a1"));
    const int64 Token1 = Entry ? Entry->PendingToken : 0;
    TestTrue(TEXT("token1 queued"), Token1 > 0 && Backend.GetPendingJobCount() == 1);

    FSnapshotEntity A1Rev2 = A1;
    A1Rev2.Revision = 2;
    A1Rev2.SizeCm = FVector(200, 100, 80);
    A1Rev2.BoundsExtentCm = FVector(100, 50, 40);
    List[0] = A1Rev2;
    TestTrue(TEXT("apply rev2"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 2, List), Reason));
    Entry = Backend.FindEntry(TEXT("a1"));
    const int64 Token2 = Entry ? Entry->PendingToken : 0;
    TestTrue(TEXT("token2 replaces token1"), Token2 > 0 && Token2 != Token1 && Backend.GetPendingJobCount() == 1);
    TestEqual(TEXT("in-flight bytes no leak on cancel"), Backend.GetInFlightBytes(), FArsMutableVisualBackend::EstimateBoxBytes());
    FGeometryData OldGeom;
    TestTrue(TEXT("old geometry generated"), FArsMutableVisualBackend::GenerateBoxGeometry(A1.GeometryKey, A1.GeometrySeed, A1.SizeCm, 256, 256, 1 << 20, OldGeom, Reason));
    FString Result;
    TestFalse(TEXT("stale completion dropped"), Backend.CompleteBuild(Token1, OldGeom, Result));
    TestTrue(TEXT("stale reason dropped"), Result.StartsWith(TEXT("DROPPED")));
    TestTrue(TEXT("entry still pending new token"), Backend.FindEntry(TEXT("a1")) && Backend.FindEntry(TEXT("a1"))->Status == EStatus::Pending
        && Backend.FindEntry(TEXT("a1"))->PendingToken == Token2);
    FGeometryData NewGeom;
    TestTrue(TEXT("new geometry generated"), FArsMutableVisualBackend::GenerateBoxGeometry(A1Rev2.GeometryKey, A1Rev2.GeometrySeed, A1Rev2.SizeCm, 256, 256, 1 << 20, NewGeom, Reason));
    TestTrue(TEXT("current completion applies"), Backend.CompleteBuild(Token2, NewGeom, Result));
    TestEqual(TEXT("current result"), Result, FString(TEXT("APPLIED")));
    Entry = Backend.FindEntry(TEXT("a1"));
    TestTrue(TEXT("a1 active new bounds"), Entry && Entry->Status == EStatus::Active && BoxBoundsMatch(Entry->Component.Get(), FVector(200, 100, 80)));

    // Repeated edit while async old completions arrive.
    FSnapshotEntity B1 = MakeMutableEntity(TEXT("b1"), FVector(50, 50, 50), FVector(0, 0, 0));
    TArray<FSnapshotEntity> TwoList;
    TwoList.Add(FSnapshotEntity());
    // Apply snapshot with a1 (unchanged, active) + new b1.
    FSnapshotEntity A1Stable = A1Rev2;
    TwoList[0] = A1Stable;
    TwoList.Add(B1);
    TestTrue(TEXT("b1 snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 3, TwoList), Reason));
    Entry = Backend.FindEntry(TEXT("b1"));
    const int64 BToken1 = Entry ? Entry->PendingToken : 0;
    TestTrue(TEXT("b1 token"), BToken1 > 0);
    FSnapshotEntity B1Edit = B1; B1Edit.Revision = 2; B1Edit.SizeCm = FVector(60, 60, 60); B1Edit.BoundsExtentCm = FVector(30, 30, 30);
    TwoList[1] = B1Edit;
    TestTrue(TEXT("b1 edit snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 4, TwoList), Reason));
    Entry = Backend.FindEntry(TEXT("b1"));
    const int64 BToken2 = Entry ? Entry->PendingToken : 0;
    TestTrue(TEXT("b1 token2"), BToken2 > 0 && BToken2 != BToken1);
    FGeometryData BOldGeom;
    TestTrue(TEXT("b old geom"), FArsMutableVisualBackend::GenerateBoxGeometry(B1.GeometryKey, B1.GeometrySeed, B1.SizeCm, 256, 256, 1 << 20, BOldGeom, Reason));
    FGeometryData BNewGeom;
    TestTrue(TEXT("b new geom"), FArsMutableVisualBackend::GenerateBoxGeometry(B1Edit.GeometryKey, B1Edit.GeometrySeed, B1Edit.SizeCm, 256, 256, 1 << 20, BNewGeom, Reason));
    TestFalse(TEXT("old b completion dropped"), Backend.CompleteBuild(BToken1, BOldGeom, Result));
    TestTrue(TEXT("new b completion applied"), Backend.CompleteBuild(BToken2, BNewGeom, Result));
    TestTrue(TEXT("b bounds new"), BoxBoundsMatch(Backend.FindEntry(TEXT("b1"))->Component.Get(), FVector(60, 60, 60)));

    // Tombstone no resurrection; stale completion after tombstone has no effect.
    TArray<FString> Tombs;
    Tombs.Add(TEXT("a1"));
    TArray<FSnapshotEntity> KeepB;
    KeepB.Add(B1Edit);
    TestTrue(TEXT("tombstone snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 5, KeepB, Tombs), Reason));
    TestTrue(TEXT("a1 tombstoned"), Backend.IsTombstoned(TEXT("a1")) && Backend.FindEntry(TEXT("a1")) == nullptr);
    TArray<FSnapshotEntity> Resurrect;
    Resurrect.Add(A1); Resurrect.Add(B1Edit);
    TestFalse(TEXT("resurrection rejected"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 6, Resurrect), Reason));
    TestEqual(TEXT("resurrection reason"), Reason, FString(TEXT("TOMBSTONED_NO_REGEN")));

    // Pending stale completion after tombstone of pending entity.
    FSnapshotEntity C1 = MakeMutableEntity(TEXT("c1"), FVector(30, 30, 30), FVector(0, 0, 0));
    TArray<FSnapshotEntity> WithC;
    WithC.Add(B1Edit); WithC.Add(C1);
    TestTrue(TEXT("c1 snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 7, WithC), Reason));
    Entry = Backend.FindEntry(TEXT("c1"));
    const int64 CToken = Entry ? Entry->PendingToken : 0;
    TestTrue(TEXT("c token"), CToken > 0);
    TArray<FString> TombC;
    TombC.Add(TEXT("c1"));
    TArray<FSnapshotEntity> OnlyB;
    OnlyB.Add(B1Edit);
    TestTrue(TEXT("c tombstone snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 8, OnlyB, TombC), Reason));
    FGeometryData CGeom;
    TestTrue(TEXT("c geom"), FArsMutableVisualBackend::GenerateBoxGeometry(C1.GeometryKey, C1.GeometrySeed, C1.SizeCm, 256, 256, 1 << 20, CGeom, Reason));
    TestFalse(TEXT("late c completion dropped"), Backend.CompleteBuild(CToken, CGeom, Result));
    TestTrue(TEXT("tombstoned c not revived"), Backend.FindEntry(TEXT("c1")) == nullptr && Backend.IsTombstoned(TEXT("c1")) && Backend.GetActiveVisualCount() == 1);

    // Teardown/reinit: pending token dropped after Shutdown; counters reset on Initialize.
    FSnapshotEntity D1 = MakeMutableEntity(TEXT("d1"), FVector(40, 40, 40), FVector(0, 0, 0));
    TArray<FSnapshotEntity> WithD;
    WithD.Add(B1Edit); WithD.Add(D1);
    TestTrue(TEXT("d snapshot"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 9, WithD), Reason));
    Entry = Backend.FindEntry(TEXT("d1"));
    const int64 DToken = Entry ? Entry->PendingToken : 0;
    Backend.Shutdown();
    TestTrue(TEXT("shutdown clears backend state"), Backend.IsDefaultOff() && Backend.GetPendingJobCount() == 0 && Backend.GetInFlightBytes() == 0 && Backend.GetActiveVisualCount() == 0);
    FGeometryData DGeom;
    TestTrue(TEXT("d geom"), FArsMutableVisualBackend::GenerateBoxGeometry(D1.GeometryKey, D1.GeometrySeed, D1.SizeCm, 256, 256, 1 << 20, DGeom, Reason));
    TestFalse(TEXT("completion after shutdown rejected"), Backend.CompleteBuild(DToken, DGeom, Result));
    TestTrue(TEXT("reinit"), Backend.Initialize(World, Caps, Reason));
    TestEqual(TEXT("counters reset on initialize"), Backend.GetCounter(TEXT("snapshots_applied")), 0);
    TestTrue(TEXT("fresh snapshot after reinit"), Backend.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, OnlyB), Reason));
    TestEqual(TEXT("fresh snapshot processed"), Backend.ProcessBuildJobs(4), 1);
    TestEqual(TEXT("fresh active one"), Backend.GetActiveVisualCount(), 1);
    Backend.Shutdown();
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsMutableCapsChurnTest,
    "Game.ARS.Mutable.CapsBudgetAndRepeatedEdits",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsMutableCapsChurnTest::RunTest(const FString& Parameters)
{
    using namespace ArsMutable;
    using namespace ArsMutableTests;
    UWorld* World = CreateMutableWorld();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const int32 BaselineActors = CountMutableWorldActors(World);
    const FString WorldId = MutableWorldId(World);
    FString Reason;

    // Job cap + protected priority.
    {
        FArsMutableVisualBackend B;
        FCaps Caps;
        Caps.MaxEntities = 4; Caps.MaxJobs = 1; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
        Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
        TestTrue(TEXT("cap init"), B.Initialize(World, Caps, Reason));
        TArray<FSnapshotEntity> L;
        L.Add(MakeMutableEntity(TEXT("b_prot"), FVector(20, 20, 20), FVector::ZeroVector, true));
        L.Add(MakeMutableEntity(TEXT("a_opt"), FVector(20, 20, 20), FVector::ZeroVector, false));
        TestTrue(TEXT("protected queue snapshot"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, L), Reason));
        TestTrue(TEXT("job cap queues protected first"), B.GetPendingJobCount() == 1 && B.FindEntry(TEXT("b_prot")) && B.FindEntry(TEXT("b_prot"))->Status == EStatus::Pending);
        TestTrue(TEXT("optional queue rejected explicit"), B.FindEntry(TEXT("a_opt")) && B.FindEntry(TEXT("a_opt"))->Status == EStatus::QueueRejected);
        TestTrue(TEXT("queue rejected counter"), B.GetCounter(TEXT("queue_rejected")) == 1);
        TestEqual(TEXT("process one"), B.ProcessBuildJobs(4), 1);
        TestTrue(TEXT("protected active"), B.GetActiveVisualCount() == 1 && B.FindEntry(TEXT("b_prot"))->Status == EStatus::Active);
        B.Shutdown();
    }
    // Protected queue rejection reports unsatisfied.
    {
        FArsMutableVisualBackend B;
        FCaps Caps;
        Caps.MaxEntities = 4; Caps.MaxJobs = 1; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
        Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
        TestTrue(TEXT("prot queue init"), B.Initialize(World, Caps, Reason));
        TArray<FSnapshotEntity> L;
        L.Add(MakeMutableEntity(TEXT("a_prot"), FVector(20, 20, 20), FVector::ZeroVector, true));
        L.Add(MakeMutableEntity(TEXT("b_prot"), FVector(20, 20, 20), FVector::ZeroVector, true));
        TestTrue(TEXT("two protected apply"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, L), Reason));
        TestTrue(TEXT("second protected queue rejected"), B.FindEntry(TEXT("b_prot")) && B.FindEntry(TEXT("b_prot"))->Status == EStatus::QueueRejected);
        TestTrue(TEXT("protected unsatisfied reported"), B.GetProtectedUnsatisfied().Contains(TEXT("b_prot")));
        B.Shutdown();
    }
    // In-flight bytes cap and retry after capacity frees.
    {
        FArsMutableVisualBackend B;
        FCaps Caps;
        Caps.MaxEntities = 4; Caps.MaxJobs = 4; Caps.MaxInFlightBytes = FArsMutableVisualBackend::EstimateBoxBytes() + 100;
        Caps.MaxMeshBytes = 1 << 20; Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
        TestTrue(TEXT("bytes init"), B.Initialize(World, Caps, Reason));
        TArray<FSnapshotEntity> L;
        L.Add(MakeMutableEntity(TEXT("o1"), FVector(20, 20, 20), FVector::ZeroVector));
        L.Add(MakeMutableEntity(TEXT("o2"), FVector(20, 20, 20), FVector::ZeroVector));
        TestTrue(TEXT("bytes snapshot"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, L), Reason));
        TestTrue(TEXT("bytes cap rejects second"), B.GetPendingJobCount() == 1 && B.FindEntry(TEXT("o2")) && B.FindEntry(TEXT("o2"))->Status == EStatus::QueueRejected);
        TestEqual(TEXT("in-flight bytes exact"), B.GetInFlightBytes(), FArsMutableVisualBackend::EstimateBoxBytes());
        TestEqual(TEXT("process o1"), B.ProcessBuildJobs(4), 1);
        TestTrue(TEXT("bytes freed"), B.GetInFlightBytes() == 0 && B.GetPendingJobCount() == 0 && B.GetActiveVisualCount() == 1);
        TestTrue(TEXT("o2 retried fresh snapshot"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 2, L), Reason));
        TestEqual(TEXT("o2 retried process"), B.ProcessBuildJobs(4), 1);
        TestTrue(TEXT("both active"), B.GetActiveVisualCount() == 2);
        B.Shutdown();
    }
    // Entity cap snapshot rejection and geometry cap failure + protected unsatisfied.
    {
        FArsMutableVisualBackend B;
        FCaps Caps;
        Caps.MaxEntities = 3; Caps.MaxJobs = 4; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
        Caps.MaxTriangles = 8; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
        TestTrue(TEXT("geom cap init"), B.Initialize(World, Caps, Reason));
        TArray<FSnapshotEntity> TooMany;
        for (int32 i = 0; i < 4; ++i) { TooMany.Add(MakeMutableEntity(FString::Printf(TEXT("x%d"), i), FVector(10), FVector::ZeroVector)); }
        TestFalse(TEXT("entity cap snapshot rejected"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, TooMany), Reason));
        TestEqual(TEXT("entity cap reason"), Reason, FString(TEXT("ENTITY_CAP_EXCEEDED")));
        TArray<FSnapshotEntity> One;
        One.Add(MakeMutableEntity(TEXT("g_prot"), FVector(20, 20, 20), FVector::ZeroVector, true));
        TestTrue(TEXT("geom cap snapshot"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 2, One), Reason));
        TestEqual(TEXT("geom cap process"), B.ProcessBuildJobs(4), 1);
        const FEntry* GEntry = B.FindEntry(TEXT("g_prot"));
        TestTrue(TEXT("geometry cap explicit unavailable"), GEntry && GEntry->Status == EStatus::Unavailable && !GEntry->Actor.IsValid()
            && GEntry->LastError == TEXT("GEOMETRY_CAP_EXCEEDED"));
        TestTrue(TEXT("protected geometry failure unsatisfied"), B.GetProtectedUnsatisfied().Contains(TEXT("g_prot")));
        TestTrue(TEXT("geom error counter"), B.GetCounter(TEXT("GEOMETRY_CAP_EXCEEDED")) == 1);
        B.Shutdown();
    }
    // Malformed external async geometry and seed mismatch are rejected fail-closed.
    {
        FArsMutableVisualBackend B;
        FCaps Caps;
        Caps.MaxEntities = 4; Caps.MaxJobs = 4; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
        Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
        TestTrue(TEXT("async validate init"), B.Initialize(World, Caps, Reason));
        FSnapshotEntity E = MakeMutableEntity(TEXT("bad_geom"), FVector(40, 40, 40), FVector::ZeroVector);
        TArray<FSnapshotEntity> L; L.Add(E);
        TestTrue(TEXT("async validate snapshot"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 1, L), Reason));
        const int64 Token = B.FindEntry(TEXT("bad_geom")) ? B.FindEntry(TEXT("bad_geom"))->PendingToken : 0;
        FGeometryData BadGeom;
        TestTrue(TEXT("bad geom base"), FArsMutableVisualBackend::GenerateBoxGeometry(E.GeometryKey, E.GeometrySeed, E.SizeCm, 256, 256, 1 << 20, BadGeom, Reason));
        BadGeom.Triangles[0] = 999999;
        FString Result;
        TestFalse(TEXT("out of range triangle index rejected"), B.CompleteBuild(Token, BadGeom, Result));
        TestTrue(TEXT("triangle rejection reason"), Result.StartsWith(TEXT("REJECTED_GEOMETRY")));
        TestTrue(TEXT("malformed entry unavailable no visual"), B.FindEntry(TEXT("bad_geom")) && B.FindEntry(TEXT("bad_geom"))->Status == EStatus::Unavailable
            && !B.FindEntry(TEXT("bad_geom"))->Actor.IsValid() && B.GetActiveVisualCount() == 0);
        E.Revision = 2;
        L[0] = E;
        TestTrue(TEXT("seed mismatch snapshot"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, 2, L), Reason));
        const int64 Token2 = B.FindEntry(TEXT("bad_geom")) ? B.FindEntry(TEXT("bad_geom"))->PendingToken : 0;
        FGeometryData WrongSeed;
        TestTrue(TEXT("wrong seed base"), FArsMutableVisualBackend::GenerateBoxGeometry(E.GeometryKey, E.GeometrySeed + 1, E.SizeCm, 256, 256, 1 << 20, WrongSeed, Reason));
        TestFalse(TEXT("seed mismatch geometry rejected"), B.CompleteBuild(Token2, WrongSeed, Result));
        TestTrue(TEXT("seed mismatch reason"), Result.StartsWith(TEXT("REJECTED_GEOMETRY")));
        B.Shutdown();
    }
    // Repeated edits: bounded job map, no leaked bytes/actors, final geometry matches latest revision.
    {
        FArsMutableVisualBackend B;
        FCaps Caps;
        Caps.MaxEntities = 8; Caps.MaxJobs = 8; Caps.MaxInFlightBytes = 1 << 20; Caps.MaxMeshBytes = 1 << 20;
        Caps.MaxTriangles = 256; Caps.MaxVertices = 256; Caps.MaxRetries = 2;
        TestTrue(TEXT("churn init"), B.Initialize(World, Caps, Reason));
        FSnapshotEntity R = MakeMutableEntity(TEXT("r1"), FVector(10, 10, 10), FVector(1, 2, 3));
        TArray<FSnapshotEntity> L;
        L.Add(R);
        for (int32 Edit = 0; Edit < 12; ++Edit)
        {
            R.Revision = Edit + 1;
            const float S = 20.0f + Edit * 10.0f;
            R.SizeCm = FVector(S, S, S);
            R.BoundsExtentCm = R.SizeCm * 0.5;
            L[0] = R;
            TestTrue(TEXT("edit apply"), B.ApplySnapshot(MakeMutableSnapshot(WorldId, Edit + 1, L), Reason));
            TestTrue(TEXT("single pending job after edits"), B.GetPendingJobCount() == 1 && B.GetInFlightBytes() == FArsMutableVisualBackend::EstimateBoxBytes());
            TestTrue(TEXT("no active stale geometry during edits"), B.GetActiveVisualCount() == 0 && B.GetActiveGeometry(TEXT("r1")) == nullptr);
        }
        TestEqual(TEXT("final process"), B.ProcessBuildJobs(4), 1);
        const FEntry* REntry = B.FindEntry(TEXT("r1"));
        TestTrue(TEXT("final active geometry latest revision"), REntry && REntry->Status == EStatus::Active && REntry->Revision == 12
            && BoxBoundsMatch(REntry->Component.Get(), R.SizeCm));
        TestTrue(TEXT("only one visual actor"), CountMutableWorldActors(World) == BaselineActors + 1);
        B.Shutdown();
        TestEqual(TEXT("churn shutdown removes actors"), CountMutableWorldActors(World), BaselineActors);
    }
    World->DestroyWorld(false);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
