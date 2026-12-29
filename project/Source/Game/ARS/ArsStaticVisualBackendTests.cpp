// ARS-02 native scoped automation tests for reusable static visual backend.
// Test-only (WITH_DEV_AUTOMATION_TESTS); no production hooks/activation.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsStaticVisualBackend.h"
#include "ARS/ArsNativeBenchmark.h"
#include <initializer_list>

#include "Components/BoxComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace ArsStaticBackendTests
{
    using namespace ArsStaticVisual;

    static UWorld* CreateTestWorld()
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

    static FEntitySpec MakeSpec(const FString& Id, const FVector& Location, EMode Mode, bool bProtected = false)
    {
        FEntitySpec S;
        S.EntityId = Id;
        S.Generation = 1;
        S.VisualRevision = 1;
        S.Transform = FTransform(FRotator::ZeroRotator, Location, FVector(1.0f));
        S.AllowedModes.Add(Mode);
        S.bProtected = bProtected;
        return S;
    }

    static FSnapshot MakeSnapshot(const FString& WorldId, int32 Epoch, int64 Seq, const TArray<FEntitySpec>& Entities)
    {
        FSnapshot S;
        S.WorldId = WorldId;
        S.Epoch = Epoch;
        S.Sequence = Seq;
        S.Entities = Entities;
        return S;
    }

    static bool GroupMapContainsValue(const TMap<int32, FString>& Map, const FString& Value)
    {
        for (const TPair<int32, FString>& Pair : Map)
        {
            if (Pair.Value == Value) { return true; }
        }
        return false;
    }

    static int32 FlushAll(FArsStaticVisualBackend& Backend, int32 MaxIterations = 4096)
    {
        int32 Total = 0;
        int32 Iterations = 0;
        while (Backend.GetPendingCount() > 0 && Iterations < MaxIterations)
        {
            const int32 Processed = Backend.Flush(0);
            Total += Processed;
            ++Iterations;
            if (Processed == 0)
            {
                break;
            }
        }
        return Total;
    }

    static int32 CountWorldActors(UWorld* World)
    {
        int32 Count = 0;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            ++Count;
        }
        return Count;
    }

    static bool ArsLodFillDescription(FMeshDescription& Out, const TArray<FVector>& Verts, const TArray<int32>& Tris)
    {
        FStaticMeshAttributes Attributes(Out);
        Attributes.Register();
        const auto Positions = Attributes.GetVertexPositions();
        const auto Normals = Attributes.GetVertexInstanceNormals();
        const auto Tangents = Attributes.GetVertexInstanceTangents();
        const auto BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
        const auto UVs = Attributes.GetVertexInstanceUVs();
        UVs.SetNumChannels(1);
        for (int32 i = 0; i < Verts.Num(); ++i)
        {
            const FVertexID Vertex = Out.CreateVertex();
            Positions[Vertex] = FVector3f(static_cast<float>(Verts[i].X), static_cast<float>(Verts[i].Y), static_cast<float>(Verts[i].Z));
        }
        const FPolygonGroupID Group = Out.CreatePolygonGroup();
        Attributes.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("ArsLodSlot"));
        TArray<FVertexInstanceID> Corners;
        Corners.SetNum(3);
        for (int32 Tri = 0; Tri + 2 < Tris.Num(); Tri += 3)
        {
            for (int32 c = 0; c < 3; ++c)
            {
                const int32 VertexIndex = Tris[Tri + c];
                if (!Verts.IsValidIndex(VertexIndex)) { return false; }
                const FVertexInstanceID Instance = Out.CreateVertexInstance(FVertexID(VertexIndex));
                Normals[Instance] = FVector3f(0.0f, 0.0f, 1.0f);
                Tangents[Instance] = FVector3f(1.0f, 0.0f, 0.0f);
                BinormalSigns[Instance] = 1.0f;
                UVs.Set(Instance, 0, FVector2f(0.0f, 0.0f));
                Corners[c] = Instance;
            }
            Out.CreatePolygon(Group, Corners);
        }
        Out.TriangulateMesh();
        return Out.Triangles().Num() > 0;
    }

    static UStaticMesh* ArsLodBuildTransientTwoLodMesh(FString& OutReason)
    {
        OutReason.Reset();
        TArray<FVector> BoxV;
        for (int32 i = 0; i < 8; ++i)
        {
            BoxV.Add(FVector((i & 1) ? 50.0 : -50.0, (i & 2) ? 50.0 : -50.0, (i & 4) ? 50.0 : -50.0));
        }
        const TArray<int32> BoxT = { 0,2,1, 0,3,2, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 2,3,7, 2,7,6, 0,4,7, 0,7,3, 1,2,6, 1,6,5 };
        const TArray<FVector> TetV = { FVector(30,30,30), FVector(-30,-30,30), FVector(-30,30,-30), FVector(30,-30,-30) };
        const TArray<int32> TetT = { 0,2,1, 0,1,3, 0,3,2, 1,2,3 };
        FMeshDescription Desc0;
        FMeshDescription Desc1;
        if (!ArsLodFillDescription(Desc0, BoxV, BoxT) || !ArsLodFillDescription(Desc1, TetV, TetT))
        {
            OutReason = TEXT("TRANSIENT_LOD_DESCRIPTION_FAILED");
            return nullptr;
        }
        UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UStaticMesh::StaticClass(), FName(TEXT("ArsLodTestMesh"))), RF_Transient);
        if (!Mesh) { OutReason = TEXT("TRANSIENT_LOD_MESH_ALLOC_FAILED"); return nullptr; }
        Mesh->bSupportRayTracing = false;
        UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone"));
        Mesh->GetStaticMaterials().Add(FStaticMaterial(Mat));
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bMarkPackageDirty = false;
        Params.bUseHashAsGuid = false;
        Params.bBuildSimpleCollision = false;
        Params.bCommitMeshDescription = true;
        Params.bFastBuild = true;
        Params.bAllowCpuAccess = true;
        const TArray<const FMeshDescription*> Descs{ &Desc0, &Desc1 };
        if (!Mesh->BuildFromMeshDescriptions(Descs, Params))
        {
            OutReason = TEXT("TRANSIENT_LOD_BUILD_FAILED");
            return nullptr;
        }
        Mesh->AddToRoot();
        return Mesh;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsStaticBackendIdentityTest,
    "Game.ARS.StaticBackend.IdentityMapping",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsStaticBackendIdentityTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticVisual;
    using namespace ArsStaticBackendTests;
    UWorld* World = CreateTestWorld();
    if (!TestNotNull(TEXT("test world"), World)) { return false; }

    FArsStaticVisualBackend Backend;
    TestTrue(TEXT("default off before initialize"), Backend.IsDefaultOff() && !Backend.IsActivated());
    TestFalse(TEXT("no default activation"), Backend.IsDefaultActivationEnabled());
    TestFalse(TEXT("no automatic actuator"), Backend.bAutomaticActuator);
    TestEqual(TEXT("actuator grant none"), Backend.ActuatorGrant, FString(TEXT("NONE_IN_THIS_GATE")));
    FString Reason;
    TestFalse(TEXT("apply before init rejected"), Backend.ApplySnapshot(FSnapshot(), Reason));
    TestEqual(TEXT("not initialized reason"), Reason, FString(TEXT("NOT_INITIALIZED")));

    FCaps Caps;
    Caps.MaxIndividualActors = 16;
    Caps.MaxInstances = 16;
    Caps.MaxLogicalEntities = 32;
    Caps.MaxGroups = 8;
    Caps.MaxPendingQueue = 16;
    Caps.MaxWorkPerFlush = 4;
    TestTrue(TEXT("initialize"), Backend.Initialize(World, Caps, Reason));
    TestTrue(TEXT("backend holds initialized world"), Backend.GetWorld() == World);
    // Use backend-produced world id by reading an entity key after first apply.
    TArray<FEntitySpec> Entities;
    Entities.Add(MakeSpec(TEXT("e2"), FVector(200, 0, 0), EMode::Individual));
    Entities.Add(MakeSpec(TEXT("e1"), FVector(100, 0, 0), EMode::Individual));
    FSnapshot Snap;
    Snap.WorldId = FString::Printf(TEXT("world:%s"), *World->GetName());
    Snap.Epoch = 1;
    Snap.Sequence = 1;
    Snap.Entities = Entities;
    TestTrue(TEXT("snapshot applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FString DigestInitial = Backend.GetAcceptedAuthoritativeDigest();
    TestEqual(TEXT("two active"), Backend.GetActiveVisualCount(), 2);
    const FEntry* E1 = Backend.FindEntry(TEXT("e1"));
    const FEntry* E2 = Backend.FindEntry(TEXT("e2"));
    TestNotNull(TEXT("e1 entry"), E1);
    TestNotNull(TEXT("e2 entry"), E2);
    if (E1 && E2)
    {
        TestEqual(TEXT("stable key e1"), E1->StableKey, Backend.MakeStableKey(Snap.WorldId, Snap.Epoch, TEXT("e1")));
        TestEqual(TEXT("stable key e2"), E2->StableKey, Backend.MakeStableKey(Snap.WorldId, Snap.Epoch, TEXT("e2")));
        TestTrue(TEXT("e1 active"), E1->Status == EStatus::Active);
        UStaticMeshComponent* Comp1 = E1->IndividualComponent.Get();
        TestNotNull(TEXT("e1 component"), Comp1);
        if (Comp1 && E1->IndividualActor.IsValid())
        {
            TestTrue(TEXT("e1 actual transform matches"), E1->IndividualActor->GetActorLocation().Equals(FVector(100, 0, 0), 0.01));
            TestTrue(TEXT("visual no collision"), Comp1->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
        }
    }
    const FString KeyE2 = E2 ? E2->StableKey : FString();
    TWeakObjectPtr<UStaticMeshComponent> OldComp2Weak;
    if (E2)
    {
        OldComp2Weak = E2->IndividualComponent;
    }
    // Revision update transform: logical key stable, actual component transform updated.
    Snap.Sequence = 2;
    Snap.Entities[0].VisualRevision = 2;
    Snap.Entities[0].Transform = FTransform(FRotator::ZeroRotator, FVector(250, 30, 0), FVector(1.0f));
    TestTrue(TEXT("revision snapshot applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    TestTrue(TEXT("digest changes with transform/revision"), Backend.GetAcceptedAuthoritativeDigest() != DigestInitial);
    const FEntry* E2Updated = Backend.FindEntry(TEXT("e2"));
    TestEqual(TEXT("stable key after update"), E2Updated ? E2Updated->StableKey : FString(), KeyE2);
    TestTrue(TEXT("updated transform matches"), E2Updated && E2Updated->IndividualActor.IsValid()
        && E2Updated->IndividualActor->GetActorLocation().Equals(FVector(250, 30, 0), 0.01));
    TestEqual(TEXT("no duplicate entries"), Backend.SortedStableKeys().Num(), 2);

    // Remove e2 then reinsert with new generation: same logical stable key, new component, old mapping invalid.
    Snap.Sequence = 3;
    Snap.Entities.RemoveAt(0);
    TestTrue(TEXT("remove snapshot applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    TestNull(TEXT("e2 removed"), Backend.FindEntry(TEXT("e2")));
    TestFalse(TEXT("e2 old component destroyed"), OldComp2Weak.IsValid());
    FEntitySpec Reinserted = MakeSpec(TEXT("e2"), FVector(300, 0, 0), EMode::Individual);
    Reinserted.Generation = 2;
    Snap.Sequence = 4;
    Snap.Entities.Add(Reinserted);
    TestTrue(TEXT("reinsert snapshot applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FEntry* E2Re = Backend.FindEntry(TEXT("e2"));
    TestEqual(TEXT("stable key reinsert generation"), E2Re ? E2Re->StableKey : FString(), KeyE2);
    TestTrue(TEXT("reinsert generation stored"), E2Re && E2Re->Generation == 2);
    TestTrue(TEXT("reinsert actual transform"), E2Re && E2Re->IndividualActor.IsValid()
        && E2Re->IndividualActor->GetActorLocation().Equals(FVector(300, 0, 0), 0.01));

    // ISM explicit mode: stable key <-> instance id mapping both directions, removal/reinsert, wrong id.
    Backend.SetDefaultRequestedMode(EMode::ISM);
    FEntitySpec I1 = MakeSpec(TEXT("i1"), FVector(10, 0, 0), EMode::ISM);
    FEntitySpec I2 = MakeSpec(TEXT("i2"), FVector(20, 0, 0), EMode::ISM);
    TArray<FEntitySpec> IsmEntities;
    IsmEntities.Add(I1);
    IsmEntities.Add(I2);
    Snap.Entities = IsmEntities;
    Snap.Sequence = 5;
    TestTrue(TEXT("ism snapshot applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FEntry* IE1 = Backend.FindEntry(TEXT("i1"));
    const FEntry* IE2 = Backend.FindEntry(TEXT("i2"));
    TestNotNull(TEXT("i1 entry"), IE1);
    TestNotNull(TEXT("i2 entry"), IE2);
    int32 OldI1Index = INDEX_NONE;
    int32 OldI2Index = INDEX_NONE;
    FString KeyI1;
    FString IsmGroupKey;
    if (IE1 && IE2)
    {
        TestTrue(TEXT("i1 ism mode"), IE1->Mode == EMode::ISM && IE1->Status == EStatus::Active);
        KeyI1 = IE1->StableKey;
        IsmGroupKey = IE1->GroupKey;
        OldI1Index = IE1->InstanceIndex;
        OldI2Index = IE2->InstanceIndex;
        TestEqual(TEXT("reverse map i1"), Backend.GetStableKeyForInstance(IsmGroupKey, OldI1Index), IE1->StableKey);
        TestEqual(TEXT("reverse map i2"), Backend.GetStableKeyForInstance(IsmGroupKey, IE2->InstanceIndex), IE2->StableKey);
        TestTrue(TEXT("resolve i1"), Backend.ResolveByInstance(IsmGroupKey, OldI1Index) == IE1);
        TestNull(TEXT("wrong instance index rejected"), Backend.ResolveByInstance(IsmGroupKey, 999999));
        TestNull(TEXT("wrong group rejected"), Backend.ResolveByInstance(TEXT("no-such-group"), OldI1Index));
        TestEqual(TEXT("single ism group"), Backend.GetGroupCount(), 1);
        UInstancedStaticMeshComponent* GroupComp = Backend.GetGroupComponent(IsmGroupKey);
        TestTrue(TEXT("group component is ISM"), GroupComp && Cast<UInstancedStaticMeshComponent>(GroupComp) != nullptr);
        TestEqual(TEXT("group actual instance count"), GroupComp ? GroupComp->GetInstanceCount() : -1, 2);
    }
    // Update i1 transform in place; instance id remains valid and mapping unchanged.
    IsmEntities[0].VisualRevision = 2;
    IsmEntities[0].Transform = FTransform(FRotator::ZeroRotator, FVector(111, 0, 0), FVector(1.0f));
    Snap.Entities = IsmEntities;
    Snap.Sequence = 6;
    TestTrue(TEXT("ism update applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FEntry* IE1Updated = Backend.FindEntry(TEXT("i1"));
    TestTrue(TEXT("i1 logical id unchanged"), IE1Updated && IE1Updated->StableKey == KeyI1);
    TestEqual(TEXT("i1 instance index kept on same group update"), IE1Updated ? IE1Updated->InstanceIndex : INDEX_NONE, OldI1Index);
    if (IE1Updated && Backend.GetGroupComponent(IE1Updated->GroupKey))
    {
        FTransform ActualInstance;
        const bool bGot = Backend.GetGroupComponent(IE1Updated->GroupKey)->GetInstanceTransform(IE1Updated->InstanceIndex, ActualInstance, true);
        TestTrue(TEXT("actual ism instance transform updated"), bGot && ActualInstance.GetLocation().Equals(FVector(111, 0, 0), 0.01));
    }
    // Remove i1, then reinsert with new generation; old reverse mapping must be gone.
    IsmEntities.RemoveAt(0);
    Snap.Entities = IsmEntities;
    Snap.Sequence = 7;
    TestTrue(TEXT("ism remove applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    TestNull(TEXT("i1 entry removed"), Backend.FindEntry(TEXT("i1")));
    TestFalse(TEXT("old i1 stable key removed from group map"), GroupMapContainsValue(Backend.GetGroupInstanceMap(IsmGroupKey), KeyI1));
    TestTrue(TEXT("old index no longer maps to removed logical id"), Backend.GetStableKeyForInstance(IsmGroupKey, OldI1Index) != KeyI1);
    const FEntry* I2AfterSwap = Backend.FindEntry(TEXT("i2"));
    TestTrue(TEXT("i2 survived swap removal"), I2AfterSwap && I2AfterSwap->Status == EStatus::Active);
    if (I2AfterSwap && OldI1Index != OldI2Index)
    {
        TestEqual(TEXT("i2 moved into swapped index"), I2AfterSwap->InstanceIndex, OldI1Index);
        TestEqual(TEXT("reverse map swapped i2"), Backend.GetStableKeyForInstance(IsmGroupKey, I2AfterSwap->InstanceIndex), I2AfterSwap->StableKey);
        TestTrue(TEXT("resolve swapped i2"), Backend.ResolveByInstance(IsmGroupKey, I2AfterSwap->InstanceIndex) == I2AfterSwap);
        UInstancedStaticMeshComponent* SwapComp = Backend.GetGroupComponent(IsmGroupKey);
        FTransform I2Actual;
        TestTrue(TEXT("actual i2 UE transform after swap"), SwapComp && SwapComp->GetInstanceTransform(I2AfterSwap->InstanceIndex, I2Actual, true)
            && I2Actual.GetLocation().Equals(FVector(20, 0, 0), 0.01));
    }
    FEntitySpec I1Again = MakeSpec(TEXT("i1"), FVector(15, 0, 0), EMode::ISM);
    I1Again.Generation = 2;
    IsmEntities.Add(I1Again);
    Snap.Entities = IsmEntities;
    Snap.Sequence = 8;
    TestTrue(TEXT("ism reinsert applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FEntry* I1Re = Backend.FindEntry(TEXT("i1"));
    TestTrue(TEXT("i1 reinsert active"), I1Re && I1Re->Status == EStatus::Active && I1Re->Generation == 2);
    TestFalse(TEXT("wrong world rejected"), Backend.ApplySnapshot(FSnapshot(), Reason));
    Backend.Shutdown();
    TestTrue(TEXT("shutdown deactivates"), !Backend.IsActivated() && Backend.GetActiveVisualCount() == 0);
    TestTrue(TEXT("shutdown clears groups/mappings"), Backend.GetGroupCount() == 0 && Backend.GetTotalInstanceMappingCount() == 0);
    Backend.Shutdown(); // idempotent
    TestTrue(TEXT("shutdown idempotent"), Backend.GetPendingCount() == 0 && Backend.GetGroupCount() == 0);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsStaticBackendGroupingTest,
    "Game.ARS.StaticBackend.GroupingCompatibility",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsStaticBackendGroupingTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticVisual;
    using namespace ArsStaticBackendTests;
    UWorld* World = CreateTestWorld();
    if (!TestNotNull(TEXT("test world"), World)) { return false; }
    FArsStaticVisualBackend Backend;
    FString Reason;
    FCaps Caps;
    Caps.MaxIndividualActors = 16; Caps.MaxInstances = 16; Caps.MaxLogicalEntities = 16;
    Caps.MaxGroups = 8; Caps.MaxPendingQueue = 16; Caps.MaxWorkPerFlush = 8;
    TestTrue(TEXT("init"), Backend.Initialize(World, Caps, Reason));
    Backend.SetDefaultRequestedMode(EMode::ISM);
    FString WId = FString::Printf(TEXT("world:%s"), *World->GetName());

    FEntitySpec A1 = MakeSpec(TEXT("a1"), FVector(1, 0, 0), EMode::ISM);
    A1.AllowedModes.Add(EMode::HISM);
    FEntitySpec A2 = MakeSpec(TEXT("a2"), FVector(2, 0, 0), EMode::ISM);
    FEntitySpec DiffMat = A2; DiffMat.EntityId = TEXT("a3"); DiffMat.MaterialPath = TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial");
    FEntitySpec DiffMesh = A2; DiffMesh.EntityId = TEXT("a4"); DiffMesh.MeshPath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
    FEntitySpec DiffShadow = A2; DiffShadow.EntityId = TEXT("a5"); DiffShadow.bCastShadow = false;
    FEntitySpec DiffOwner = A2; DiffOwner.EntityId = TEXT("a6"); DiffOwner.OwnerGroup = TEXT("otherOwner");
    FEntitySpec DiffMode = A2; DiffMode.EntityId = TEXT("a7"); DiffMode.AllowedModes.Reset(); DiffMode.AllowedModes.Add(EMode::Individual);

    TestFalse(TEXT("group key differs material"), Backend.BuildGroupKey(A1, EMode::ISM) == Backend.BuildGroupKey(DiffMat, EMode::ISM));
    TestFalse(TEXT("group key differs mesh"), Backend.BuildGroupKey(A1, EMode::ISM) == Backend.BuildGroupKey(DiffMesh, EMode::ISM));
    TestFalse(TEXT("group key differs shadow"), Backend.BuildGroupKey(A1, EMode::ISM) == Backend.BuildGroupKey(DiffShadow, EMode::ISM));
    TestFalse(TEXT("group key differs owner"), Backend.BuildGroupKey(A1, EMode::ISM) == Backend.BuildGroupKey(DiffOwner, EMode::ISM));
    TestFalse(TEXT("group key differs mode"), Backend.BuildGroupKey(A1, EMode::ISM) == Backend.BuildGroupKey(A1, EMode::HISM));

    TArray<FEntitySpec> Entities;
    Entities.Add(A1); Entities.Add(A2); Entities.Add(DiffMat); Entities.Add(DiffMesh);
    Entities.Add(DiffShadow); Entities.Add(DiffOwner); Entities.Add(DiffMode);
    FSnapshot Snap = MakeSnapshot(WId, 1, 1, Entities);
    TestTrue(TEXT("group snapshot applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FEntry* EA1 = Backend.FindEntry(TEXT("a1"));
    const FEntry* EA2 = Backend.FindEntry(TEXT("a2"));
    TestNotNull(TEXT("a1"), EA1); TestNotNull(TEXT("a2"), EA2);
    if (EA1 && EA2)
    {
        TestEqual(TEXT("a1 and a2 same group"), EA1->GroupKey, EA2->GroupKey);
        TestTrue(TEXT("a1/a2 ism active"), EA1->Status == EStatus::Active && EA2->Status == EStatus::Active);
        TestTrue(TEXT("a1/a2 distinct instance indices"), EA1->InstanceIndex != INDEX_NONE && EA2->InstanceIndex != INDEX_NONE && EA1->InstanceIndex != EA2->InstanceIndex);
        UInstancedStaticMeshComponent* GroupComp = Backend.GetGroupComponent(EA1->GroupKey);
        TestEqual(TEXT("a1/a2 actual group instance count"), GroupComp ? GroupComp->GetInstanceCount() : -1, 2);
        if (GroupComp)
        {
            FTransform Actual1;
            const bool bGot1 = GroupComp->GetInstanceTransform(EA1->InstanceIndex, Actual1, true);
            TestTrue(TEXT("actual ISM instance transform matches a1"), bGot1 && Actual1.GetLocation().Equals(FVector(1, 0, 0), 0.01));
        }
    }
    TestEqual(TEXT("only compatible a1/a2 share; others separate groups"), Backend.GetGroupCount(), 5);
    const FEntry* EA3 = Backend.FindEntry(TEXT("a3"));
    const FEntry* EA4 = Backend.FindEntry(TEXT("a4"));
    const FEntry* EA5 = Backend.FindEntry(TEXT("a5"));
    const FEntry* EA6 = Backend.FindEntry(TEXT("a6"));
    TestTrue(TEXT("a3 active"), EA3 && EA3->Status == EStatus::Active);
    TestTrue(TEXT("a4 active"), EA4 && EA4->Status == EStatus::Active);
    TestTrue(TEXT("a5 active"), EA5 && EA5->Status == EStatus::Active);
    TestTrue(TEXT("a6 active"), EA6 && EA6->Status == EStatus::Active);
    TestTrue(TEXT("a3 different group"), EA1 && EA3 && EA1->GroupKey != EA3->GroupKey);
    TestTrue(TEXT("a4 different group"), EA1 && EA4 && EA1->GroupKey != EA4->GroupKey);
    TestTrue(TEXT("a5 different group"), EA1 && EA5 && EA1->GroupKey != EA5->GroupKey);
    TestTrue(TEXT("a6 different group"), EA1 && EA6 && EA1->GroupKey != EA6->GroupKey);
    TestTrue(TEXT("a7 fell back to allowed Individual"), Backend.FindEntry(TEXT("a7")) && Backend.FindEntry(TEXT("a7"))->Mode == EMode::Individual && Backend.FindEntry(TEXT("a7"))->Status == EStatus::Active);
    for (const TCHAR* GroupEntryId : { TEXT("a3"), TEXT("a4"), TEXT("a5"), TEXT("a6") })
    {
        const FEntry* GE = Backend.FindEntry(GroupEntryId);
        UInstancedStaticMeshComponent* GC = GE ? Backend.GetGroupComponent(GE->GroupKey) : nullptr;
        TestEqual(FString::Printf(TEXT("%s actual group has 1 instance"), GroupEntryId), GC ? GC->GetInstanceCount() : -1, 1);
    }

    // Transform update keeps logical id and instance index; material change migrates group, no duplicate.
    const FString KeyA1 = EA1 ? EA1->StableKey : FString();
    const FString OldGroup = EA1 ? EA1->GroupKey : FString();
    const int32 OldInstanceIndex = EA1 ? EA1->InstanceIndex : INDEX_NONE;
    Entities[0].Transform = FTransform(FRotator::ZeroRotator, FVector(50, 0, 0), FVector(1.0f));
    Entities[0].VisualRevision = 2;
    Snap.Sequence = 2; Snap.Entities = Entities;
    TestTrue(TEXT("transform update applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FEntry* EA1T = Backend.FindEntry(TEXT("a1"));
    TestEqual(TEXT("logical id stable transform"), EA1T ? EA1T->StableKey : FString(), KeyA1);
    TestEqual(TEXT("instance index kept transform"), EA1T ? EA1T->InstanceIndex : INDEX_NONE, OldInstanceIndex);
    TestEqual(TEXT("group unchanged transform"), EA1T ? EA1T->GroupKey : FString(), OldGroup);
    TestTrue(TEXT("a1/a2 actual group count remains 2"), Backend.GetGroupComponent(OldGroup) && Backend.GetGroupComponent(OldGroup)->GetInstanceCount() == 2);

    Entities[0].VisualRevision = 3;
    Entities[0].MaterialPath = TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial");
    Snap.Sequence = 3; Snap.Entities = Entities;
    TestTrue(TEXT("material migration applied"), Backend.ApplySnapshot(Snap, Reason));
    FlushAll(Backend);
    const FEntry* EA1M = Backend.FindEntry(TEXT("a1"));
    TestEqual(TEXT("logical id stable migration"), EA1M ? EA1M->StableKey : FString(), KeyA1);
    TestTrue(TEXT("group migrated material"), EA1M && EA1M->GroupKey != OldGroup);
    TestFalse(TEXT("old group mapping no longer contains a1"), GroupMapContainsValue(Backend.GetGroupInstanceMap(OldGroup), KeyA1));
    TestTrue(TEXT("old group still has a2"), Backend.GetGroupComponent(OldGroup) && Backend.GetGroupComponent(OldGroup)->GetInstanceCount() == 1);
    TestTrue(TEXT("a1 now shares group with a3"), EA1M && Backend.FindEntry(TEXT("a3")) && EA1M->GroupKey == Backend.FindEntry(TEXT("a3"))->GroupKey);
    TestTrue(TEXT("migrated group actual count 2"), EA1M && Backend.GetGroupComponent(EA1M->GroupKey) && Backend.GetGroupComponent(EA1M->GroupKey)->GetInstanceCount() == 2);
    TestEqual(TEXT("group count after migration"), Backend.GetGroupCount(), 5);

    // Manual mode switch ISM -> HISM changes group kind and actual component class.
    const FString PreHismGroupKey = EA1M ? EA1M->GroupKey : FString();
    TestTrue(TEXT("manual HISM selection"), Backend.SetManualMode(TEXT("a1"), EMode::HISM, Reason));
    FlushAll(Backend);
    const FEntry* EA1H = Backend.FindEntry(TEXT("a1"));
    TestTrue(TEXT("a1 HISM active"), EA1H && EA1H->Mode == EMode::HISM && EA1H->Status == EStatus::Active);
    TestTrue(TEXT("HISM separate group from ISM"), EA1H && EA1H->GroupKey != PreHismGroupKey);
    if (EA1H)
    {
        UInstancedStaticMeshComponent* HComp = Backend.GetGroupComponent(EA1H->GroupKey);
        TestTrue(TEXT("HISM actual component class"), HComp && Cast<UHierarchicalInstancedStaticMeshComponent>(HComp) != nullptr);
        TestEqual(TEXT("HISM actual instance count"), HComp ? HComp->GetInstanceCount() : -1, 1);
        if (HComp)
        {
            FTransform HTransform;
            const bool bGotH = HComp->GetInstanceTransform(EA1H->InstanceIndex, HTransform, true);
            TestTrue(TEXT("HISM actual instance transform matches"), bGotH && HTransform.GetLocation().Equals(FVector(50, 0, 0), 0.01));
        }
    }
    Backend.Shutdown();

    // HISM multi-instance group: real HISM component + remove-at-swap mapping/transform integrity.
    {
        FArsStaticVisualBackend HismBackend;
        FCaps HismCaps;
        HismCaps.MaxIndividualActors = 4; HismCaps.MaxInstances = 8; HismCaps.MaxLogicalEntities = 8;
        HismCaps.MaxGroups = 4; HismCaps.MaxPendingQueue = 8; HismCaps.MaxWorkPerFlush = 4;
        TestTrue(TEXT("hism backend init"), HismBackend.Initialize(World, HismCaps, Reason));
        HismBackend.SetDefaultRequestedMode(EMode::HISM);
        FEntitySpec H1 = MakeSpec(TEXT("h1"), FVector(3, 0, 0), EMode::HISM);
        FEntitySpec H2 = MakeSpec(TEXT("h2"), FVector(4, 0, 0), EMode::HISM);
        TArray<FEntitySpec> HEntities;
        HEntities.Add(H1); HEntities.Add(H2);
        TestTrue(TEXT("hism snapshot"), HismBackend.ApplySnapshot(MakeSnapshot(WId, 1, 1, HEntities), Reason));
        FlushAll(HismBackend);
        const FEntry* EH1 = HismBackend.FindEntry(TEXT("h1"));
        const FEntry* EH2 = HismBackend.FindEntry(TEXT("h2"));
        TestTrue(TEXT("hism both active"), EH1 && EH2 && EH1->Status == EStatus::Active && EH2->Status == EStatus::Active && EH1->GroupKey == EH2->GroupKey);
        int32 H1Index = EH1 ? EH1->InstanceIndex : INDEX_NONE;
        int32 H2Index = EH2 ? EH2->InstanceIndex : INDEX_NONE;
        FString HGroupKey = EH1 ? EH1->GroupKey : FString();
        UInstancedStaticMeshComponent* HComp = HismBackend.GetGroupComponent(HGroupKey);
        TestTrue(TEXT("hism group real component count 2"), Cast<UHierarchicalInstancedStaticMeshComponent>(HComp) != nullptr && HComp && HComp->GetInstanceCount() == 2);
        if (EH1 && EH2 && HComp)
        {
            FTransform T1, T2;
            TestTrue(TEXT("hism h2 actual transform"), HComp->GetInstanceTransform(EH2->InstanceIndex, T2, true) && T2.GetLocation().Equals(FVector(4, 0, 0), 0.01));
            TestTrue(TEXT("hism h1 actual transform"), HComp->GetInstanceTransform(EH1->InstanceIndex, T1, true) && T1.GetLocation().Equals(FVector(3, 0, 0), 0.01));
        }
        TArray<FEntitySpec> HRemain;
        HRemain.Add(H2);
        TestTrue(TEXT("hism remove h1 snapshot"), HismBackend.ApplySnapshot(MakeSnapshot(WId, 1, 2, HRemain), Reason));
        FlushAll(HismBackend);
        const FEntry* EH2After = HismBackend.FindEntry(TEXT("h2"));
        TestTrue(TEXT("hism h2 active after swap removal"), EH2After && EH2After->Status == EStatus::Active);
        if (EH2After && H1Index != H2Index && HComp)
        {
            TestEqual(TEXT("hism h2 moved into swapped index"), EH2After->InstanceIndex, H1Index);
            TestEqual(TEXT("hism reverse map swapped h2"), HismBackend.GetStableKeyForInstance(HGroupKey, EH2After->InstanceIndex), EH2After->StableKey);
            FTransform HActual;
            TestTrue(TEXT("hism swapped h2 actual UE transform"), HComp->GetInstanceTransform(EH2After->InstanceIndex, HActual, true)
                && HActual.GetLocation().Equals(FVector(4, 0, 0), 0.01));
            TestEqual(TEXT("hism component count after removal"), HComp->GetInstanceCount(), 1);
        }
        HismBackend.Shutdown();
    }
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsStaticBackendLifecycleTest,
    "Game.ARS.StaticBackend.LifecycleSafety",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsStaticBackendLifecycleTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticVisual;
    using namespace ArsStaticBackendTests;
    UWorld* World = CreateTestWorld();
    if (!TestNotNull(TEXT("test world"), World)) { return false; }
    FString Reason;
    const FString WId = FString::Printf(TEXT("world:%s"), *World->GetName());

    FArsStaticVisualBackend Backend;
    FCaps Caps;
    Caps.MaxIndividualActors = 2; Caps.MaxInstances = 4; Caps.MaxLogicalEntities = 4;
    Caps.MaxGroups = 2; Caps.MaxPendingQueue = 2; Caps.MaxWorkPerFlush = 1;
    TestTrue(TEXT("init"), Backend.Initialize(World, Caps, Reason));
    Backend.SetDefaultRequestedMode(EMode::Individual);

    // Protected priority over earlier optional + deterministic optional deferral.
    TArray<FEntitySpec> Entities;
    Entities.Add(MakeSpec(TEXT("a_opt"), FVector(1, 0, 0), EMode::Individual));
    Entities.Add(MakeSpec(TEXT("b_opt"), FVector(2, 0, 0), EMode::Individual));
    Entities.Add(MakeSpec(TEXT("c_prot"), FVector(3, 0, 0), EMode::Individual, true));
    FSnapshot Snap = MakeSnapshot(WId, 1, 1, Entities);
    TestTrue(TEXT("protected priority snapshot"), Backend.ApplySnapshot(Snap, Reason));
    TestTrue(TEXT("c_prot reserved"), Backend.FindEntry(TEXT("c_prot")) != nullptr);
    TestEqual(TEXT("pending bounded two reserved"), Backend.GetPendingCount(), 2);
    FlushAll(Backend);
    const FEntry* C = Backend.FindEntry(TEXT("c_prot"));
    const FEntry* A = Backend.FindEntry(TEXT("a_opt"));
    const FEntry* B = Backend.FindEntry(TEXT("b_opt"));
    TestTrue(TEXT("protected active"), C && C->Status == EStatus::Active);
    TestTrue(TEXT("optional deterministic deferral"), B && B->Status == EStatus::Deferred);
    TestTrue(TEXT("optional a active"), A && A->Status == EStatus::Active);
    TestTrue(TEXT("protected unsat empty"), Backend.GetProtectedUnsatisfied().Num() == 0);
    TestTrue(TEXT("deferred counter"), Backend.GetCounter(TEXT("deferred_capacity")) >= 1);
    // Bounded work: flush converged (pending empty) and no work remains.
    TestEqual(TEXT("flush converged pending empty"), Backend.GetPendingCount(), 0);

    // Protected over cap explicit.
    FArsStaticVisualBackend OverCap;
    FCaps OneCap = Caps; OneCap.MaxIndividualActors = 1; OneCap.MaxPendingQueue = 8;
    TestTrue(TEXT("overcap init"), OverCap.Initialize(World, OneCap, Reason));
    OverCap.SetDefaultRequestedMode(EMode::Individual);
    TArray<FEntitySpec> TwoProtected;
    TwoProtected.Add(MakeSpec(TEXT("p1"), FVector(1, 0, 0), EMode::Individual, true));
    TwoProtected.Add(MakeSpec(TEXT("p2"), FVector(2, 0, 0), EMode::Individual, true));
    FSnapshot OverSnap = MakeSnapshot(WId, 1, 1, TwoProtected);
    TestTrue(TEXT("protected overcap applied"), OverCap.ApplySnapshot(OverSnap, Reason));
    FlushAll(OverCap);
    TestEqual(TEXT("one active protected"), OverCap.GetActiveVisualCount(), 1);
    TestEqual(TEXT("explicit protected unsatisfied"), OverCap.GetProtectedUnsatisfied().Num(), 1);
    TestTrue(TEXT("protected overcap counter"), OverCap.GetCounter(TEXT("protected_over_cap")) >= 1);
    OverCap.Shutdown();

    // Deterministic optional eviction when a new protected entity needs capacity.
    {
        FArsStaticVisualBackend Evict;
        FCaps EvictCaps = Caps; EvictCaps.MaxIndividualActors = 1; EvictCaps.MaxPendingQueue = 8;
        TestTrue(TEXT("evict init"), Evict.Initialize(World, EvictCaps, Reason));
        Evict.SetDefaultRequestedMode(EMode::Individual);
        TArray<FEntitySpec> EvictOne;
        EvictOne.Add(MakeSpec(TEXT("o_old"), FVector(1, 0, 0), EMode::Individual));
        TestTrue(TEXT("evict initial"), Evict.ApplySnapshot(MakeSnapshot(WId, 1, 1, EvictOne), Reason));
        FlushAll(Evict);
        TestTrue(TEXT("o_old active"), Evict.FindEntry(TEXT("o_old")) && Evict.FindEntry(TEXT("o_old"))->Status == EStatus::Active);
        TArray<FEntitySpec> EvictTwo;
        EvictTwo.Add(MakeSpec(TEXT("o_old"), FVector(1, 0, 0), EMode::Individual));
        EvictTwo.Add(MakeSpec(TEXT("c_new_prot"), FVector(2, 0, 0), EMode::Individual, true));
        TestTrue(TEXT("evict snapshot"), Evict.ApplySnapshot(MakeSnapshot(WId, 1, 2, EvictTwo), Reason));
        FlushAll(Evict);
        const FEntry* OldO = Evict.FindEntry(TEXT("o_old"));
        const FEntry* NewP = Evict.FindEntry(TEXT("c_new_prot"));
        TestTrue(TEXT("optional evicted explicit deferred"), OldO && OldO->Status == EStatus::Deferred && !OldO->IndividualActor.IsValid());
        TestTrue(TEXT("new protected admitted after eviction"), NewP && NewP->Status == EStatus::Active);
        TestTrue(TEXT("eviction counter"), Evict.GetCounter(TEXT("optional_evicted")) >= 1);
        TestTrue(TEXT("protected not unsatisfied"), Evict.GetProtectedUnsatisfied().Num() == 0);
        Evict.Shutdown();
    }

    // Mutable rejected fail-closed, no substitution; unavailable explicit.
    Backend.Shutdown();
    TestTrue(TEXT("reinit lifecycle"), Backend.Initialize(World, Caps, Reason));
    Backend.SetDefaultRequestedMode(EMode::Individual);
    TArray<FEntitySpec> Mut;
    FEntitySpec MutableSpec = MakeSpec(TEXT("mutable"), FVector(1, 0, 0), EMode::Individual);
    MutableSpec.bStaticGeometry = false;
    Mut.Add(MutableSpec);
    FEntitySpec Unsupported = MakeSpec(TEXT("unsupported"), FVector(2, 0, 0), EMode::Unavailable);
    Mut.Add(Unsupported);
    MutableSpec.EntityId = TEXT("mutable");
    FSnapshot MutSnap = MakeSnapshot(WId, 1, 1, Mut);
    TestTrue(TEXT("mutable snapshot applied"), Backend.ApplySnapshot(MutSnap, Reason));
    FlushAll(Backend);
    const FEntry* MEntry = Backend.FindEntry(TEXT("mutable"));
    TestTrue(TEXT("mutable rejected explicit"), MEntry && MEntry->Status == EStatus::RejectedMutable && !MEntry->IndividualActor.IsValid());
    TestTrue(TEXT("mutable counter"), Backend.GetCounter(TEXT("mutable_rejected")) >= 1);
    TestTrue(TEXT("unsupported unavailable explicit"), Backend.FindEntry(TEXT("unsupported")) && Backend.FindEntry(TEXT("unsupported"))->Status == EStatus::Unavailable);

    // Queue bound: queue cap 2 with actor capacity 4 so q3 hits the queue cap explicitly, not the actor cap.
    Backend.Shutdown();
    FCaps QueueCaps = Caps;
    QueueCaps.MaxIndividualActors = 4;
    QueueCaps.MaxPendingQueue = 2;
    TestTrue(TEXT("queue init"), Backend.Initialize(World, QueueCaps, Reason));
    Backend.SetDefaultRequestedMode(EMode::Individual);
    TArray<FEntitySpec> Many;
    Many.Add(MakeSpec(TEXT("q1"), FVector(1, 0, 0), EMode::Individual));
    Many.Add(MakeSpec(TEXT("q2"), FVector(2, 0, 0), EMode::Individual));
    Many.Add(MakeSpec(TEXT("q3"), FVector(3, 0, 0), EMode::Individual));
    FSnapshot ManySnap = MakeSnapshot(WId, 1, 1, Many);
    TestTrue(TEXT("queue snapshot applied"), Backend.ApplySnapshot(ManySnap, Reason));
    TestEqual(TEXT("pending bounded queue"), Backend.GetPendingCount(), 2);
    TestTrue(TEXT("queue rejected explicit"), Backend.GetCounter(TEXT("queue_rejected")) >= 1);
    TestEqual(TEXT("bounded flush one"), Backend.Flush(99), 1);
    TestEqual(TEXT("pending after bounded flush"), Backend.GetPendingCount(), 1);
    TestEqual(TEXT("bounded flush two"), Backend.Flush(99), 1);
    TestEqual(TEXT("pending after bounded flush two"), Backend.GetPendingCount(), 0);
    const FEntry* Q3 = Backend.FindEntry(TEXT("q3"));
    TestTrue(TEXT("q3 queue rejected status"), Q3 && Q3->Status == EStatus::QueueRejected);

    // Tombstone, no resurrection, stale token dropped, idempotency/conflict.
    Backend.Shutdown();
    FCaps Caps2 = Caps; Caps2.MaxIndividualActors = 4; Caps2.MaxInstances = 4; Caps2.MaxLogicalEntities = 8; Caps2.MaxPendingQueue = 8; Caps2.MaxWorkPerFlush = 4;
    TestTrue(TEXT("tombstone init"), Backend.Initialize(World, Caps2, Reason));
    Backend.SetDefaultRequestedMode(EMode::Individual);
    TArray<FEntitySpec> TombEnts;
    TombEnts.Add(MakeSpec(TEXT("t1"), FVector(1, 0, 0), EMode::Individual));
    FSnapshot TombSnap = MakeSnapshot(WId, 1, 1, TombEnts);
    TestTrue(TEXT("tomb initial applied"), Backend.ApplySnapshot(TombSnap, Reason));
    const int64 PendingToken = Backend.FindEntry(TEXT("t1")) ? Backend.FindEntry(TEXT("t1"))->LastTokenId : 0;
    TestTrue(TEXT("token queued"), PendingToken > 0);
    FSnapshot RemoveSnap = MakeSnapshot(WId, 1, 2, TArray<FEntitySpec>());
    RemoveSnap.Tombstones.Add(TEXT("t1"));
    TestTrue(TEXT("tombstone applied"), Backend.ApplySnapshot(RemoveSnap, Reason));
    FString CompleteResult;
    TestFalse(TEXT("stale pending after tombstone dropped"), Backend.CompletePending(PendingToken, true, CompleteResult));
    TestTrue(TEXT("dropped reason"), CompleteResult.StartsWith(TEXT("DROPPED")));
    TestTrue(TEXT("tombstoned recorded"), Backend.IsTombstoned(TEXT("t1")));
    FSnapshot Resurrect = MakeSnapshot(WId, 1, 3, TombEnts);
    TestFalse(TEXT("resurrection rejected"), Backend.ApplySnapshot(Resurrect, Reason));
    TestEqual(TEXT("resurrection reason"), Reason, FString(TEXT("TOMBSTONED_NO_REGEN")));
    TestTrue(TEXT("tombstoned entry absent"), Backend.FindEntry(TEXT("t1")) == nullptr);
    FSnapshot WrongWorld = TombSnap; WrongWorld.WorldId = TEXT("other:world"); WrongWorld.Sequence = 10;
    TestFalse(TEXT("wrong world rejected"), Backend.ApplySnapshot(WrongWorld, Reason));
    TestEqual(TEXT("wrong world reason"), Reason, FString(TEXT("WRONG_WORLD_OR_EPOCH")));
    FSnapshot WrongEpoch = TombSnap; WrongEpoch.Epoch = 2; WrongEpoch.Sequence = 11;
    TestFalse(TEXT("wrong epoch rejected"), Backend.ApplySnapshot(WrongEpoch, Reason));
    FSnapshot BadSchema = TombSnap; BadSchema.SchemaVersion = TEXT("bad"); BadSchema.Sequence = 12;
    TestFalse(TEXT("wrong schema rejected"), Backend.ApplySnapshot(BadSchema, Reason));
    FSnapshot StaleSeq = TombSnap; StaleSeq.Sequence = 2;
    TestFalse(TEXT("stale seq rejected"), Backend.ApplySnapshot(StaleSeq, Reason));
    FSnapshot DupSnap = MakeSnapshot(WId, 1, 20, { MakeSpec(TEXT("d1"), FVector(1, 0, 0), EMode::Individual), MakeSpec(TEXT("d1"), FVector(2, 0, 0), EMode::Individual) });
    TestFalse(TEXT("duplicate entity rejected"), Backend.ApplySnapshot(DupSnap, Reason));
    TestEqual(TEXT("duplicate reason"), Reason, FString(TEXT("DUPLICATE_ENTITY_ID")));
    FSnapshot EmptyIdSnap = MakeSnapshot(WId, 1, 21, { MakeSpec(TEXT("ok"), FVector(1, 0, 0), EMode::Individual) });
    EmptyIdSnap.Entities[0].EntityId.Reset();
    TestFalse(TEXT("empty id rejected"), Backend.ApplySnapshot(EmptyIdSnap, Reason));

    // Manual mode selection + allowed modes + explicit Unavailable + no actuator.
    Backend.Shutdown();
    TestTrue(TEXT("manual init"), Backend.Initialize(World, Caps2, Reason));
    Backend.SetDefaultRequestedMode(EMode::Individual);
    FEntitySpec ManualSpec = MakeSpec(TEXT("manual"), FVector(5, 0, 0), EMode::ISM);
    ManualSpec.AllowedModes.Add(EMode::HISM);
    TArray<FEntitySpec> ManualList;
    ManualList.Add(ManualSpec);
    TestTrue(TEXT("manual snapshot"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, ManualList), Reason));
    FlushAll(Backend);
    TestTrue(TEXT("fallback manual default ISM active"), Backend.FindEntry(TEXT("manual")) && Backend.FindEntry(TEXT("manual"))->Mode == EMode::ISM && Backend.FindEntry(TEXT("manual"))->Status == EStatus::Active);
    TestFalse(TEXT("manual disallowed mode rejected"), Backend.SetManualMode(TEXT("manual"), EMode::Individual, Reason));
    TestEqual(TEXT("manual disallowed reason"), Reason, FString(TEXT("MODE_NOT_ALLOWED")));
    TestTrue(TEXT("manual HISM"), Backend.SetManualMode(TEXT("manual"), EMode::HISM, Reason));
    FlushAll(Backend);
    TestTrue(TEXT("manual HISM active"), Backend.FindEntry(TEXT("manual")) && Backend.FindEntry(TEXT("manual"))->Mode == EMode::HISM);
    TestTrue(TEXT("manual unavailable explicit"), Backend.SetManualMode(TEXT("manual"), EMode::Unavailable, Reason));
    FlushAll(Backend);
    TestTrue(TEXT("manual unavailable status"), Backend.FindEntry(TEXT("manual")) && Backend.FindEntry(TEXT("manual"))->Status == EStatus::Unavailable);
    TestEqual(TEXT("manual reason unavailable"), Reason, FString(TEXT("MANUAL_UNAVAILABLE")));
    TestFalse(TEXT("actuator remains off"), Backend.bAutomaticActuator);
    Backend.Shutdown();

    // Unchanged active snapshot refresh under a small queue: no re-enqueue/churn, no visual loss.
    {
        FCaps RefreshCaps = Caps;
        RefreshCaps.MaxIndividualActors = 4; RefreshCaps.MaxPendingQueue = 2; RefreshCaps.MaxWorkPerFlush = 2;
        TestTrue(TEXT("refresh init"), Backend.Initialize(World, RefreshCaps, Reason));
        Backend.SetDefaultRequestedMode(EMode::Individual);
        TArray<FEntitySpec> Refresh;
        Refresh.Add(MakeSpec(TEXT("r1"), FVector(1, 0, 0), EMode::Individual));
        Refresh.Add(MakeSpec(TEXT("r2"), FVector(2, 0, 0), EMode::Individual));
        TestTrue(TEXT("refresh initial apply"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, Refresh), Reason));
        FlushAll(Backend);
        TestEqual(TEXT("refresh initial active"), Backend.GetActiveVisualCount(), 2);
        TestTrue(TEXT("refresh unchanged snapshot applied"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 2, Refresh), Reason));
        TestEqual(TEXT("refresh unchanged enqueues nothing"), Backend.GetPendingCount(), 0);
        TestTrue(TEXT("refresh both stay active"), Backend.FindEntry(TEXT("r1")) && Backend.FindEntry(TEXT("r1"))->Status == EStatus::Active
            && Backend.FindEntry(TEXT("r2")) && Backend.FindEntry(TEXT("r2"))->Status == EStatus::Active);
        TestEqual(TEXT("refresh active count stays 2"), Backend.GetActiveVisualCount(), 2);
        FEntitySpec R3 = MakeSpec(TEXT("r3"), FVector(3, 0, 0), EMode::Individual);
        Refresh.Add(R3);
        TestTrue(TEXT("refresh add applied"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 3, Refresh), Reason));
        TestEqual(TEXT("refresh only new entity queued"), Backend.GetPendingCount(), 1);
        TestTrue(TEXT("refresh old entries still active while new pending"), Backend.FindEntry(TEXT("r1")) && Backend.FindEntry(TEXT("r1"))->Status == EStatus::Active
            && Backend.FindEntry(TEXT("r2")) && Backend.FindEntry(TEXT("r2"))->Status == EStatus::Active);
        FlushAll(Backend);
        TestEqual(TEXT("refresh all three active"), Backend.GetActiveVisualCount(), 3);
        Backend.Shutdown();
    }

    // CompletePending success and failure paths on live pending entries.
    {
        FCaps CpCaps = Caps;
        CpCaps.MaxIndividualActors = 4; CpCaps.MaxPendingQueue = 4; CpCaps.MaxWorkPerFlush = 4;
        TestTrue(TEXT("complete init"), Backend.Initialize(World, CpCaps, Reason));
        Backend.SetDefaultRequestedMode(EMode::Individual);
        TArray<FEntitySpec> Cp;
        Cp.Add(MakeSpec(TEXT("cp1"), FVector(1, 0, 0), EMode::Individual));
        Cp.Add(MakeSpec(TEXT("cp2"), FVector(2, 0, 0), EMode::Individual));
        TestTrue(TEXT("complete first apply"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, Cp), Reason));
        const int64 TokenSuccess = Backend.FindEntry(TEXT("cp1")) ? Backend.FindEntry(TEXT("cp1"))->LastTokenId : 0;
        FString LiveCompleteResult;
        TestTrue(TEXT("complete success token valid"), TokenSuccess > 0 && Backend.CompletePending(TokenSuccess, true, LiveCompleteResult));
        TestEqual(TEXT("complete success result"), LiveCompleteResult, FString(TEXT("APPLIED")));
        TestTrue(TEXT("complete success entry active"), Backend.FindEntry(TEXT("cp1")) && Backend.FindEntry(TEXT("cp1"))->Status == EStatus::Active
            && Backend.FindEntry(TEXT("cp1"))->IndividualActor.IsValid());
        TestTrue(TEXT("complete success counter"), Backend.GetCounter(TEXT("pending_processed")) >= 1);
        const int64 TokenFail = Backend.FindEntry(TEXT("cp2")) ? Backend.FindEntry(TEXT("cp2"))->LastTokenId : 0;
        TestTrue(TEXT("complete failure token valid"), TokenFail > 0);
        TestFalse(TEXT("complete failure returns false"), Backend.CompletePending(TokenFail, false, LiveCompleteResult));
        TestEqual(TEXT("complete failure result"), LiveCompleteResult, FString(TEXT("DROPPED_FAILED")));
        TestTrue(TEXT("complete failure entry unavailable"), Backend.FindEntry(TEXT("cp2")) && Backend.FindEntry(TEXT("cp2"))->Status == EStatus::Unavailable
            && !Backend.FindEntry(TEXT("cp2"))->IndividualActor.IsValid());
        TestTrue(TEXT("complete failure error counter"), Backend.GetCounter(TEXT("errors")) >= 1);
        TestEqual(TEXT("complete pending empty"), Backend.GetPendingCount(), 0);
        TestEqual(TEXT("complete only cp1 active"), Backend.GetActiveVisualCount(), 1);
        Backend.Shutdown();
    }

    // Manual mode failure cleanup: capacity failure, protected optional eviction, queue failure.
    {
        FCaps Mc = Caps;
        Mc.MaxIndividualActors = 1; Mc.MaxInstances = 4; Mc.MaxLogicalEntities = 4; Mc.MaxGroups = 4; Mc.MaxPendingQueue = 8; Mc.MaxWorkPerFlush = 4;
        TestTrue(TEXT("manual cap init"), Backend.Initialize(World, Mc, Reason));
        Backend.SetDefaultRequestedMode(EMode::ISM);
        FEntitySpec M1 = MakeSpec(TEXT("m1"), FVector(1, 0, 0), EMode::Individual);
        FEntitySpec M2 = MakeSpec(TEXT("m2"), FVector(2, 0, 0), EMode::ISM);
        M2.AllowedModes.Add(EMode::Individual);
        TArray<FEntitySpec> MList;
        MList.Add(M1); MList.Add(M2);
        TestTrue(TEXT("manual cap snapshot"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, MList), Reason));
        FlushAll(Backend);
        TestTrue(TEXT("manual cap baseline active"), Backend.GetActiveVisualCount() == 2 && Backend.GetGroupCount() == 1);
        TestFalse(TEXT("manual cap failure rejected"), Backend.SetManualMode(TEXT("m2"), EMode::Individual, Reason));
        TestEqual(TEXT("manual cap reason"), Reason, FString(TEXT("CAP_DEFERRED")));
        const FEntry* M2After = Backend.FindEntry(TEXT("m2"));
        TestTrue(TEXT("manual cap m2 deferred no orphan visual"), M2After && M2After->Status == EStatus::Deferred && !M2After->IndividualActor.IsValid());
        TestEqual(TEXT("manual cap only m1 active"), Backend.GetActiveVisualCount(), 1);
        TestEqual(TEXT("manual cap ism group cleaned"), Backend.GetGroupCount(), 0);
        Backend.Shutdown();

        FCaps Pc = Caps;
        Pc.MaxIndividualActors = 1; Pc.MaxInstances = 4; Pc.MaxLogicalEntities = 4; Pc.MaxGroups = 4; Pc.MaxPendingQueue = 8; Pc.MaxWorkPerFlush = 4;
        TestTrue(TEXT("manual evict init"), Backend.Initialize(World, Pc, Reason));
        Backend.SetDefaultRequestedMode(EMode::ISM);
        FEntitySpec POpt = MakeSpec(TEXT("p_opt"), FVector(1, 0, 0), EMode::Individual);
        FEntitySpec PProt = MakeSpec(TEXT("p_prot"), FVector(2, 0, 0), EMode::ISM, true);
        PProt.AllowedModes.Add(EMode::Individual);
        TArray<FEntitySpec> PList;
        PList.Add(POpt); PList.Add(PProt);
        TestTrue(TEXT("manual evict snapshot"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, PList), Reason));
        FlushAll(Backend);
        TestTrue(TEXT("manual evict baseline"), Backend.GetActiveVisualCount() == 2
            && Backend.FindEntry(TEXT("p_opt")) && Backend.FindEntry(TEXT("p_opt"))->Status == EStatus::Active
            && Backend.FindEntry(TEXT("p_prot")) && Backend.FindEntry(TEXT("p_prot"))->Status == EStatus::Active);
        TestTrue(TEXT("manual protected eviction selects Individual"), Backend.SetManualMode(TEXT("p_prot"), EMode::Individual, Reason));
        FlushAll(Backend);
        const FEntry* POptAfter = Backend.FindEntry(TEXT("p_opt"));
        const FEntry* PProtAfter = Backend.FindEntry(TEXT("p_prot"));
        TestTrue(TEXT("manual protected eviction optional deferred"), POptAfter && POptAfter->Status == EStatus::Deferred && !POptAfter->IndividualActor.IsValid());
        TestTrue(TEXT("manual protected eviction new protected active"), PProtAfter && PProtAfter->Status == EStatus::Active && PProtAfter->Mode == EMode::Individual
            && PProtAfter->IndividualActor.IsValid());
        TestTrue(TEXT("manual protected eviction counter"), Backend.GetCounter(TEXT("optional_evicted")) >= 1);
        TestTrue(TEXT("manual protected eviction satisfied"), Backend.GetProtectedUnsatisfied().Num() == 0);
        TestEqual(TEXT("manual protected eviction active count"), Backend.GetActiveVisualCount(), 1);
        Backend.Shutdown();

        FCaps Qc = Caps;
        Qc.MaxIndividualActors = 4; Qc.MaxInstances = 4; Qc.MaxLogicalEntities = 4; Qc.MaxGroups = 4; Qc.MaxPendingQueue = 1; Qc.MaxWorkPerFlush = 4;
        TestTrue(TEXT("manual queue init"), Backend.Initialize(World, Qc, Reason));
        Backend.SetDefaultRequestedMode(EMode::ISM);
        FEntitySpec Q1 = MakeSpec(TEXT("q1"), FVector(1, 0, 0), EMode::ISM);
        Q1.AllowedModes.Add(EMode::HISM);
        FEntitySpec Q2 = MakeSpec(TEXT("q2"), FVector(2, 0, 0), EMode::ISM);
        TArray<FEntitySpec> QOne;
        QOne.Add(Q1);
        TestTrue(TEXT("manual queue baseline"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, QOne), Reason));
        FlushAll(Backend);
        TArray<FEntitySpec> QTwo;
        QTwo.Add(Q1); QTwo.Add(Q2);
        TestTrue(TEXT("manual queue fill"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 2, QTwo), Reason));
        TestEqual(TEXT("manual queue pending one"), Backend.GetPendingCount(), 1);
        TestFalse(TEXT("manual queue failure rejected"), Backend.SetManualMode(TEXT("q1"), EMode::HISM, Reason));
        TestEqual(TEXT("manual queue reason"), Reason, FString(TEXT("QUEUE_FULL")));
        const FEntry* Q1After = Backend.FindEntry(TEXT("q1"));
        TestTrue(TEXT("manual queue q1 rejected no orphan visual"), Q1After && Q1After->Status == EStatus::QueueRejected && !Q1After->IndividualActor.IsValid());
        TestEqual(TEXT("manual queue active count zero"), Backend.GetActiveVisualCount(), 0);
        TestEqual(TEXT("manual queue group cleaned"), Backend.GetGroupCount(), 0);
        TestEqual(TEXT("manual queue pending unaffected"), Backend.GetPendingCount(), 1);
        FlushAll(Backend);
        TestEqual(TEXT("manual queue q2 active after flush"), Backend.GetActiveVisualCount(), 1);
        Backend.Shutdown();
    }

    // Protected entity rejected by full queue is explicitly reported unsatisfied.
    {
        Backend.Shutdown();
        FCaps PQ = Caps;
        PQ.MaxIndividualActors = 4; PQ.MaxInstances = 4; PQ.MaxLogicalEntities = 4; PQ.MaxGroups = 2; PQ.MaxPendingQueue = 1; PQ.MaxWorkPerFlush = 4;
        TestTrue(TEXT("protected queue init"), Backend.Initialize(World, PQ, Reason));
        Backend.SetDefaultRequestedMode(EMode::Individual);
        TArray<FEntitySpec> PQL;
        PQL.Add(MakeSpec(TEXT("a_prot"), FVector(1, 0, 0), EMode::Individual, true));
        PQL.Add(MakeSpec(TEXT("b_prot"), FVector(2, 0, 0), EMode::Individual, true));
        TestTrue(TEXT("protected queue snapshot"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, PQL), Reason));
        FlushAll(Backend);
        TestTrue(TEXT("protected queue first active"), Backend.FindEntry(TEXT("a_prot")) && Backend.FindEntry(TEXT("a_prot"))->Status == EStatus::Active);
        TestTrue(TEXT("protected queue second rejected"), Backend.FindEntry(TEXT("b_prot")) && Backend.FindEntry(TEXT("b_prot"))->Status == EStatus::QueueRejected);
        TestTrue(TEXT("protected queue rejected reported unsatisfied"), Backend.GetProtectedUnsatisfied().Contains(TEXT("b_prot")) && Backend.GetProtectedUnsatisfied().Num() == 1);
        Backend.Shutdown();
    }

    // Default mode Unavailable resolves explicitly to Unavailable without allocation.
    {
        TestTrue(TEXT("default unavailable init"), Backend.Initialize(World, Caps2, Reason));
        Backend.SetDefaultRequestedMode(EMode::Unavailable);
        FEntitySpec U = MakeSpec(TEXT("u1"), FVector(1, 0, 0), EMode::Individual);
        TArray<FEntitySpec> UList;
        UList.Add(U);
        TestTrue(TEXT("default unavailable snapshot"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, UList), Reason));
        const FEntry* UEntry = Backend.FindEntry(TEXT("u1"));
        TestTrue(TEXT("default unavailable status"), UEntry && UEntry->Status == EStatus::Unavailable && UEntry->Mode == EMode::Unavailable
            && !UEntry->IndividualActor.IsValid());
        TestEqual(TEXT("default unavailable pending zero"), Backend.GetPendingCount(), 0);
        TestTrue(TEXT("default unavailable counter"), Backend.GetCounter(TEXT("unavailable_mode")) >= 1);
        Backend.Shutdown();
    }
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsStaticBackendCollisionTest,
    "Game.ARS.StaticBackend.CollisionAndManualSwitch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsStaticBackendCollisionTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticVisual;
    using namespace ArsStaticBackendTests;
    UWorld* World = CreateTestWorld();
    if (!TestNotNull(TEXT("test world"), World)) { return false; }
    FString Reason;
    const FString WId = FString::Printf(TEXT("world:%s"), *World->GetName());

    // Independent collision owner: root box query/physics on ECC_Visibility only.
    AActor* ColliderActor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
    UBoxComponent* Collider = NewObject<UBoxComponent>(ColliderActor);
    ColliderActor->SetRootComponent(Collider);
    Collider->SetBoxExtent(FVector(50.0f));
    Collider->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Collider->SetCollisionResponseToAllChannels(ECR_Ignore);
    Collider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Collider->RegisterComponent();
    const int32 BaselineActors = CountWorldActors(World);

    auto QueryOracle = [World, Collider, ColliderActor](bool& bHitRoot, int32& OverlapCount, bool& bOverlapRoot, bool& bOverlapVisual, UStaticMeshComponent* VisualComp)
    {
        FCollisionQueryParams Params(FName(TEXT("ArsStaticBackendOracle")), false);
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

    FArsStaticVisualBackend Backend;
    FCaps Caps;
    Caps.MaxIndividualActors = 8; Caps.MaxInstances = 8; Caps.MaxLogicalEntities = 8; Caps.MaxGroups = 4; Caps.MaxPendingQueue = 16; Caps.MaxWorkPerFlush = 8;
    TestTrue(TEXT("init"), Backend.Initialize(World, Caps, Reason));
    Backend.SetDefaultRequestedMode(EMode::Individual);
    FEntitySpec S = MakeSpec(TEXT("visual"), FVector::ZeroVector, EMode::Individual);
    S.AllowedModes.Add(EMode::ISM); S.AllowedModes.Add(EMode::HISM);
    TArray<FEntitySpec> List; List.Add(S);
    TestTrue(TEXT("backend snapshot"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, List), Reason));
    FlushAll(Backend);
    const FEntry* E = Backend.FindEntry(TEXT("visual"));
    TestNotNull(TEXT("visual entry"), E);
    UStaticMeshComponent* VisualComp = E ? E->IndividualComponent.Get() : nullptr;
    TestNotNull(TEXT("visual component"), VisualComp);
    TestTrue(TEXT("visual no collision"), VisualComp && VisualComp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    bool bHitRoot = false, bOverlapRoot = false, bOverlapVisual = false; int32 OverlapCount = 0;
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, VisualComp);
    TestTrue(TEXT("oracle intact individual"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);

    // Actual visual transform matches snapshot; switch modes and confirm collision owner unchanged.
    TestTrue(TEXT("actual visual transform"), E && E->IndividualActor.IsValid() && E->IndividualActor->GetActorLocation().Equals(FVector::ZeroVector, 0.01));
    TestTrue(TEXT("manual ISM"), Backend.SetManualMode(TEXT("visual"), EMode::ISM, Reason));
    FlushAll(Backend);
    const FEntry* EIsm = Backend.FindEntry(TEXT("visual"));
    TestTrue(TEXT("ism active"), EIsm && EIsm->Status == EStatus::Active && EIsm->Mode == EMode::ISM);
    TestTrue(TEXT("ism instance mapped"), EIsm && Backend.ResolveByInstance(EIsm->GroupKey, EIsm->InstanceIndex) == EIsm);
    UInstancedStaticMeshComponent* IsmComp = EIsm ? Backend.GetGroupComponent(EIsm->GroupKey) : nullptr;
    TestTrue(TEXT("ISM actual component instance"), IsmComp && IsmComp->GetInstanceCount() == 1 && IsmComp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, nullptr);
    TestTrue(TEXT("oracle intact ISM"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    TestTrue(TEXT("manual HISM"), Backend.SetManualMode(TEXT("visual"), EMode::HISM, Reason));
    FlushAll(Backend);
    const FEntry* EHism = Backend.FindEntry(TEXT("visual"));
    UInstancedStaticMeshComponent* HismComp = EHism ? Backend.GetGroupComponent(EHism->GroupKey) : nullptr;
    TestTrue(TEXT("HISM actual component instance"), EHism && EHism->Mode == EMode::HISM && HismComp && Cast<UHierarchicalInstancedStaticMeshComponent>(HismComp) != nullptr && HismComp->GetInstanceCount() == 1 && HismComp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, nullptr);
    TestTrue(TEXT("oracle intact HISM"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    TestTrue(TEXT("manual Individual"), Backend.SetManualMode(TEXT("visual"), EMode::Individual, Reason));
    FlushAll(Backend);
    const FEntry* EInd = Backend.FindEntry(TEXT("visual"));
    UStaticMeshComponent* IndComp = EInd ? EInd->IndividualComponent.Get() : nullptr;
    QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, IndComp);
    TestTrue(TEXT("oracle intact Individual"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    TestTrue(TEXT("collider unchanged loc"), Collider->GetComponentLocation().Equals(FVector::ZeroVector, 0.001));
    TestTrue(TEXT("collider channel unchanged"), Collider->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block);

    // Negative control: intentionally enable collision on visual -> independent oracle detects it.
    TestNotNull(TEXT("negative control visual"), IndComp);
    if (IndComp)
    {
        IndComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        IndComp->SetCollisionResponseToAllChannels(ECR_Ignore);
        IndComp->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        bool bBadHitRoot = false, bBadOverlapRoot = false, bBadOverlapVisual = false; int32 BadOverlapCount = 0;
        QueryOracle(bBadHitRoot, BadOverlapCount, bBadOverlapRoot, bBadOverlapVisual, IndComp);
        const bool bDetected = BadOverlapCount != 1 || bBadOverlapVisual;
        TestTrue(TEXT("negative control visual collision detected"), bDetected);
        IndComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        QueryOracle(bHitRoot, OverlapCount, bOverlapRoot, bOverlapVisual, IndComp);
        TestTrue(TEXT("oracle restored"), bHitRoot && OverlapCount == 1 && bOverlapRoot && !bOverlapVisual);
    }

    // Teardown cleanup: backend actors/instances removed, no dangling instance mapping.
    Backend.Shutdown();
    TestEqual(TEXT("no backend actors remain"), CountWorldActors(World), BaselineActors);
    TestEqual(TEXT("instance mapping cleared"), Backend.GetTotalInstanceMappingCount(), 0);
    TestEqual(TEXT("groups cleared"), Backend.GetGroupCount(), 0);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsStaticBackendChurnAndAdapterTest,
    "Game.ARS.StaticBackend.ChurnBoundedAndAdapter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsStaticBackendChurnAndAdapterTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticVisual;
    using namespace ArsStaticBackendTests;
    UWorld* World = CreateTestWorld();
    if (!TestNotNull(TEXT("test world"), World)) { return false; }
    FString Reason;
    const FString WId = FString::Printf(TEXT("world:%s"), *World->GetName());
    FArsStaticVisualBackend Backend;
    FCaps Caps;
    Caps.MaxIndividualActors = 32; Caps.MaxInstances = 1200; Caps.MaxLogicalEntities = 1200;
    Caps.MaxGroups = 8; Caps.MaxPendingQueue = 64; Caps.MaxWorkPerFlush = 16;
    TestTrue(TEXT("churn init"), Backend.Initialize(World, Caps, Reason));
    Backend.SetDefaultRequestedMode(EMode::ISM);

    // Bounded churn: add/update/remove/reinsert batches, bounded pending/flush, protected never dropped.
    TArray<FEntitySpec> Entities;
    for (int32 i = 0; i < 40; ++i)
    {
        const FString Id = FString::Printf(TEXT("churn_%03d"), i);
        const FEntitySpec Entity = MakeSpec(Id, FVector(i * 10.0f, 0.0f, 0.0f), EMode::ISM, i == 0);
        Entities.Add(Entity);
    }
    int64 Seq = 1;
    TestTrue(TEXT("churn initial"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, Seq++, Entities), Reason));
    TestTrue(TEXT("churn pending bounded"), Backend.GetPendingCount() <= Caps.MaxPendingQueue);
    FlushAll(Backend);
    TestEqual(TEXT("churn all active"), Backend.GetActiveVisualCount(), 40);
    int32 MaxPendingSeen = 0;
    for (int32 Cycle = 0; Cycle < 10; ++Cycle)
    {
        // Update 8 non-protected transforms; protected churn_000 is never transformed/evicted.
        const int32 OptionalCount = Entities.Num() - 1;
        for (int32 j = 1; j <= 8; ++j)
        {
            // Index 0 is protected and never transformed/evicted.
            FEntitySpec& Target = Entities[1 + ((Cycle * 3 + j) % OptionalCount)];
            Target.VisualRevision++;
            Target.Transform = FTransform(FRotator::ZeroRotator, FVector(Cycle * 100.0f + j, j * 5.0f, 0.0f), FVector(1.0f));
        }
        TestTrue(TEXT("churn update"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, Seq++, Entities), Reason));
        MaxPendingSeen = FMath::Max(MaxPendingSeen, Backend.GetPendingCount());
        while (Backend.GetPendingCount() > 0)
        {
            TestTrue(TEXT("churn bounded flush"), Backend.Flush(0) <= Caps.MaxWorkPerFlush);
        }
        // Remove two optional entities, converge, reinsert them with new generation, converge.
        FEntitySpec RemovedA = Entities[1];
        FEntitySpec RemovedB = Entities[2];
        FString RemovedIdA = RemovedA.EntityId;
        FString RemovedIdB = RemovedB.EntityId;
        FString KeyRemovedA = Backend.MakeStableKey(WId, 1, RemovedIdA);
        Entities.RemoveAt(2);
        Entities.RemoveAt(1);
        TestTrue(TEXT("churn remove optional"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, Seq++, Entities), Reason));
        while (Backend.GetPendingCount() > 0) { Backend.Flush(0); }
        TestNull(TEXT("churn removed optional absent"), Backend.FindEntry(RemovedIdA));
        TestNull(TEXT("churn removed optional B absent"), Backend.FindEntry(RemovedIdB));
        TestFalse(TEXT("churn removed mapping gone"), GroupMapContainsValue(Backend.GetGroupInstanceMap(Backend.BuildGroupKey(RemovedA, EMode::ISM)), KeyRemovedA));
        RemovedA.Generation = Cycle + 2; RemovedA.VisualRevision = 1;
        RemovedB.Generation = Cycle + 2; RemovedB.VisualRevision = 1;
        Entities.Add(RemovedA); Entities.Add(RemovedB);
        TestTrue(TEXT("churn reinsert optional"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, Seq++, Entities), Reason));
        while (Backend.GetPendingCount() > 0) { Backend.Flush(0); }
        const FEntry* Protected = Backend.FindEntry(TEXT("churn_000"));
        TestTrue(TEXT("protected never dropped in churn"), Protected && Protected->Status == EStatus::Active && Protected->Generation == 1);
        TestEqual(TEXT("churn all active after reinsert"), Backend.GetActiveVisualCount(), 40);
        TestTrue(TEXT("churn mapping consistent"), Backend.GetTotalInstanceMappingCount() == Backend.GetActiveVisualCount());
    }
    TestTrue(TEXT("churn bounded pending"), MaxPendingSeen <= Caps.MaxPendingQueue);
    // Explicit queue overflow under a bounded burst: excess entries are QueueRejected, never silently dropped.
    {
        TArray<FEntitySpec> Burst;
        for (int32 i = 0; i < 80; ++i)
        {
            Burst.Add(MakeSpec(FString::Printf(TEXT("burst_%03d"), i), FVector(i, 0, 0), EMode::ISM));
        }
        FArsStaticVisualBackend BurstBackend;
        FCaps BurstCaps = Caps; BurstCaps.MaxPendingQueue = 4; BurstCaps.MaxWorkPerFlush = 2; BurstCaps.MaxLogicalEntities = 100; BurstCaps.MaxInstances = 100;
        FString BurstReason;
        TestTrue(TEXT("burst init"), BurstBackend.Initialize(World, BurstCaps, BurstReason));
        BurstBackend.SetDefaultRequestedMode(EMode::ISM);
        TestTrue(TEXT("burst applied"), BurstBackend.ApplySnapshot(MakeSnapshot(WId, 1, 1, Burst), BurstReason));
        TestTrue(TEXT("burst queue capped"), BurstBackend.GetPendingCount() == 4);
        TestTrue(TEXT("burst explicit queue rejected"), BurstBackend.GetCounter(TEXT("queue_rejected")) >= 76);
        TestTrue(TEXT("burst bounded flush"), BurstBackend.Flush(0) == 2);
        BurstBackend.Shutdown();
    }
    Backend.Shutdown();
    TestEqual(TEXT("churn shutdown cleared"), Backend.GetTotalInstanceMappingCount(), 0);

    // Adapter to deterministic benchmark placements: 1k ISM prefix -> one group/component, stable mapping.
    TArray<FEntitySpec> K1;
    const TArray<ArsNativeBenchmark::FPlacementInt> Placements = ArsNativeBenchmark::GeneratePlacements(TEXT("S1_NATURAL_ASSETS"), 1000);
    K1.Reserve(1000);
    for (const ArsNativeBenchmark::FPlacementInt& P : Placements)
    {
        FEntitySpec S = MakeSpec(FString::Printf(TEXT("s1_%04d"), P.Index), FVector::ZeroVector, EMode::ISM);
        S.MeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
        S.MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
        S.Transform = P.Transform();
        S.OwnerGroup = TEXT("S1_bench_prefix_1k");
        K1.Add(S);
    }
    FCaps AdapterCaps = Caps;
    AdapterCaps.MaxPendingQueue = 1024;
    AdapterCaps.MaxWorkPerFlush = 64;
    TestTrue(TEXT("adapter init"), Backend.Initialize(World, AdapterCaps, Reason));
    Backend.SetDefaultRequestedMode(EMode::ISM);
    TestTrue(TEXT("adapter apply 1k"), Backend.ApplySnapshot(MakeSnapshot(WId, 1, 1, K1), Reason));
    FlushAll(Backend);
    TestEqual(TEXT("adapter 1k active"), Backend.GetActiveVisualCount(), 1000);
    TestEqual(TEXT("adapter 1k single group"), Backend.GetGroupCount(), 1);
    TestEqual(TEXT("adapter 1k instance mapping"), Backend.GetTotalInstanceMappingCount(), 1000);
    const FEntry* First = Backend.FindEntry(TEXT("s1_0000"));
    const FEntry* Last = Backend.FindEntry(TEXT("s1_0999"));
    TestTrue(TEXT("adapter first/last active"), First && Last && First->Status == EStatus::Active && Last->Status == EStatus::Active);
    TestTrue(TEXT("adapter logical ids independent of instance index"),
        First && Last && First->StableKey != Last->StableKey && First->InstanceIndex != INDEX_NONE && Last->InstanceIndex != INDEX_NONE && First->InstanceIndex != Last->InstanceIndex);
    if (First && Last)
    {
        UInstancedStaticMeshComponent* AdapterComp = Backend.GetGroupComponent(First->GroupKey);
        TestTrue(TEXT("adapter actual group component exists"), AdapterComp != nullptr && AdapterComp->GetInstanceCount() == 1000);
        if (AdapterComp)
        {
            FTransform ActualFirst, ActualLast;
            TestTrue(TEXT("adapter actual first UE instance transform"),
                AdapterComp->GetInstanceTransform(First->InstanceIndex, ActualFirst, true)
                && ActualFirst.GetLocation().Equals(Placements[0].LocationCm(), 0.01));
            TestTrue(TEXT("adapter actual last UE instance transform"),
                AdapterComp->GetInstanceTransform(Last->InstanceIndex, ActualLast, true)
                && ActualLast.GetLocation().Equals(Placements[999].LocationCm(), 0.01));
        }
        TestTrue(TEXT("adapter reverse map first"), Backend.GetStableKeyForInstance(First->GroupKey, First->InstanceIndex) == First->StableKey);
        TestTrue(TEXT("adapter reverse map last"), Backend.GetStableKeyForInstance(Last->GroupKey, Last->InstanceIndex) == Last->StableKey);
    }
    Backend.Shutdown();
    World->DestroyWorld(false);
    return true;
}

#if WITH_EDITOR // EditorContext inspects uncooked source models.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsStaticBackendLodTest,
    "Game.ARS.StaticBackend.StaticLODSelection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsStaticBackendLodTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticBackendTests;
    UStaticMesh* ProjectMesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, TEXT("/Game/SangiusTerra/Meshes/SM_Tree_Fracture.SM_Tree_Fracture")));
    if (ProjectMesh)
    {
        AddInfo(FString::Printf(TEXT("STATIC_LOD_INSPECTION mesh=SM_Tree_Fracture NumLODs=%d NumSourceModels=%d"),
            ProjectMesh->GetNumLODs(), ProjectMesh->GetNumSourceModels()));
    }
    else
    {
        AddInfo(TEXT("STATIC_LOD_INSPECTION mesh=SM_Tree_Fracture MISSING"));
    }
    // Isolated test asset: transient real UStaticMesh with 2 real LOD mesh descriptions (LOD0 box 12 tris/bounds 100, LOD1 tetra 4 tris/bounds 60), no asset file mutation.
    FString LodBuildReason;
    UStaticMesh* Mesh = ArsLodBuildTransientTwoLodMesh(LodBuildReason);
    if (!Mesh)
    {
        AddError(FString::Printf(TEXT("STATIC_LOD_ASSET_UNAVAILABLE: %s"), *LodBuildReason));
        return false;
    }
    const int32 NumLods = Mesh->GetNumLODs();
    AddInfo(FString::Printf(TEXT("STATIC_LOD_TEST_ASSET transient_two_lod_box_tetra NumLODs=%d NumSourceModels=%d LOD0Tris=12 LOD1Tris=4 BoundsExtent=%.1f"),
        NumLods, Mesh->GetNumSourceModels(), Mesh->GetBounds().BoxExtent.X));
    if (NumLods < 2 || Mesh->GetNumSourceModels() < 2)
    {
        AddError(TEXT("STATIC_LOD_ASSET_UNAVAILABLE_NO_DISTINCT_LODS: real static LOD verification deferred; not claiming LOD PASS"));
        Mesh->RemoveFromRoot();
        return false;
    }
    UWorld* World = ArsStaticBackendTests::CreateTestWorld();
    if (!TestNotNull(TEXT("lod test world"), World)) { Mesh->RemoveFromRoot(); return false; }
    FString Reason;
    ArsStaticVisual::FArsStaticVisualBackend Backend;
    ArsStaticVisual::FCaps Caps;
    Caps.MaxIndividualActors = 4; Caps.MaxInstances = 4; Caps.MaxLogicalEntities = 4; Caps.MaxGroups = 2; Caps.MaxPendingQueue = 8; Caps.MaxWorkPerFlush = 4;
    TestTrue(TEXT("lod backend init"), Backend.Initialize(World, Caps, Reason));
    ArsStaticVisual::FEntitySpec Spec;
    Spec.EntityId = TEXT("lod_entity");
    Spec.MeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
    Spec.MeshOverride = Mesh;
    Spec.MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
    Spec.AllowedModes.Add(ArsStaticVisual::EMode::Individual);
    TArray<ArsStaticVisual::FEntitySpec> LodList;
    LodList.Add(Spec);
    ArsStaticVisual::FSnapshot LodSnap;
    LodSnap.WorldId = FString::Printf(TEXT("world:%s"), *World->GetName());
    LodSnap.Sequence = 1;
    LodSnap.Entities = LodList;
    TestTrue(TEXT("lod snapshot"), Backend.ApplySnapshot(LodSnap, Reason));
    while (Backend.GetPendingCount() > 0) { Backend.Flush(0); }
    UStaticMeshComponent* LodComp = Backend.FindEntry(TEXT("lod_entity")) ? Backend.FindEntry(TEXT("lod_entity"))->IndividualComponent.Get() : nullptr;
    TestNotNull(TEXT("lod visual component"), LodComp);
    TestTrue(TEXT("actual component uses LOD test mesh"), LodComp && LodComp->GetStaticMesh() == Mesh && Mesh->GetNumLODs() == 2);
    TestTrue(TEXT("manual LOD0 override accepted"), Backend.SetManualForcedLOD(TEXT("lod_entity"), 1, Reason));
    TestTrue(TEXT("actual component forced LOD0 readback"), LodComp && LodComp->GetForcedLodModel() == 1);
    TestTrue(TEXT("manual LOD1 override accepted"), Backend.SetManualForcedLOD(TEXT("lod_entity"), 2, Reason));
    TestTrue(TEXT("actual component forced LOD1 readback"), LodComp && LodComp->GetForcedLodModel() == 2);
    TestTrue(TEXT("manual LOD auto override accepted"), Backend.SetManualForcedLOD(TEXT("lod_entity"), 0, Reason));
    TestTrue(TEXT("actual component forced auto readback"), LodComp && LodComp->GetForcedLodModel() == 0);
    TestFalse(TEXT("out-of-range LOD rejected"), Backend.SetManualForcedLOD(TEXT("lod_entity"), NumLods + 1, Reason));
    TestEqual(TEXT("out-of-range LOD reason"), Reason, FString(TEXT("LOD_OUT_OF_RANGE")));
    TestTrue(TEXT("LOD visual remains NoCollision"), LodComp && LodComp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    AddInfo(TEXT("STATIC_LOD_FORCED_OVERRIDE_VERIFIED_BACKEND test-only; authoritative collision untouched; near/mid/far runtime visual transitions NOT_RUN under lease"));
    Backend.Shutdown();
    Mesh->RemoveFromRoot();
    World->DestroyWorld(false);
    return true;
}

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
