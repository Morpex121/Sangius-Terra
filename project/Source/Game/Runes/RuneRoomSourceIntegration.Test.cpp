#include "RuneRoomSourceMaterial.h"
#include "RuneRoomSourcePreparation.h"
#include "RuneRoomSourceCache.h"
#include "RuneRoomVoxelSource.h"
#include "RunePhysicsTestRoom.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/Archive.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
RuneRoomVoxelSource::FMeshInput Cube()
{
    RuneRoomVoxelSource::FMeshInput M;
    M.Units=TEXT("m"); M.bExplicitSectionMapping=true;
    M.SectionPhysical[3]=1; M.SectionPhysical[9]=1;
    const FVector3f P[]={FVector3f(0,0,0),FVector3f(1,0,0),FVector3f(1,1,0),FVector3f(0,1,0),
        FVector3f(0,0,1),FVector3f(1,0,1),FVector3f(1,1,1),FVector3f(0,1,1)};
    for (const auto& V:P) { M.Vertices.Add({V}); }
    const uint32 T[][3]={{0,2,1},{0,3,2},{4,5,6},{4,6,7},{0,1,5},{0,5,4},
        {1,2,6},{1,6,5},{2,3,7},{2,7,6},{3,0,4},{3,4,7}};
    for (int32 I=0; I<12; ++I) { M.Triangles.Add({T[I][0],T[I][1],T[I][2],uint8(I%2 ? 3 : 9),0}); }
    return M;
}
uint64 CacheDigest(const RuneRoomVoxelSource::FMeshInput& M)
{
    uint64 H=1469598103934665603ull;
    auto Mix=[&H](uint32 W){ H=(H^W)*1099511628211ull; };
    for (const auto& V:M.Vertices)
    {
        for (int32 A=0; A<3; ++A) { uint32 W; const float Component=V.Position[A]; FMemory::Memcpy(&W,&Component,4); Mix(W); }
    }
    for (const auto& T:M.Triangles) { Mix(T.A); Mix(T.B); Mix(T.C); Mix(T.Material); }
    return H;
}
bool Certify(RuneRoomVoxelSource::FSourceJob& J, int32 Pump)
{
    using namespace RuneRoomVoxelSource;
    int64 Guard=8*MaxTriangleTests;
    while (Guard-->0 && !J.IsDone() && !J.IsFailed())
    {
        RuneRoomVoxelSource::FResult R;
        switch (J.State())
        {
        case EStage::TopologyReady: R=J.BeginGeometryPreparation(MaxTriangleTests,23); break;
        case EStage::BvhReady: R=J.BeginIntersectionCertification(); break;
        case EStage::IntersectionCertified: R=J.BeginContainmentCertification(); break;
        case EStage::ContainmentCertified: R=J.BeginSurfaceMarking(MaxTriangleTests,4096); break;
        case EStage::SurfaceMarked: R=J.BeginCellMembership(); break;
        case EStage::MembershipCertified: R=J.BeginEmptyComponentFlood(); break;
        case EStage::FloodCertified: R=J.BeginCertifiedPublication(); break;
        default: R=J.Pump(Pump); break;
        }
        if (R.Error!=EError::None) { return false; }
    }
    return J.IsDone() && J.AccuracyAudit().bVerified;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomRegistryF1c,"Game.Runes.Physics.FullRoom.SourceRegistryF1c",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomRegistryF1c::RunTest(const FString&)
{
    RuneRoomSourceMaterial::FRegistry R; FString Error;
    TestFalse(TEXT("water cannot become a fracturing material"),R.Begin(TEXT("synthetic"),EMaterialType::Water,Error));
    TestTrue(TEXT("explicit wood declaration"),R.Begin(TEXT("synthetic"),EMaterialType::Wood,Error));
    RuneRoomSourceMaterial::FDeclaration D;
    TestFalse(TEXT("missing section never default substitutes"),R.Resolve(9,D));
    R.DeclareSection(3,Error); R.DeclareSection(9,Error);
    TestTrue(TEXT("original section3 resolves"),R.Resolve(3,D));
    TestEqual(TEXT("fracture profile ID"),D.FractureId,uint32(1));
    TestEqual(TEXT("section aliases share explicit physical profile"),R.PhysicalId(3),R.PhysicalId(9));
    const ARunePhysicsTestRoom* Room=GetDefault<ARunePhysicsTestRoom>();
    TestEqual(TEXT("all configured stones"),Room->StoneMeshes.Num(),5);
    for(int32 I=0; I<5; ++I)
    {
        TestEqual(TEXT("actual configuration reference"),Room->StoneMeshes[I].ToString(),
            FString::Printf(TEXT("/Game/Rock_Collection_04/Meshes/Rock_0%d/StaticMeshes/SM_Rock_0%d"),I+1,I+1));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomMappedSourceF1c,"Game.Runes.Physics.FullRoom.SourceSectionTransformF1c",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomMappedSourceF1c::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    auto B=MakeShared<RuneRoomSparseVoxel::FBudget>();
    FVoxelSettings S; S.Dimensions=FIntVector(4,4,4); S.CellSize=FVector3f(.25f); S.Version=4;
    FMeshInput M=Cube(); FSourceJob J; FSourceJob* Owner=nullptr;
    TestEqual(TEXT("begin copied mesh"),J.Begin(B,M,S,0,Owner).Error,EError::None);
    TestTrue(TEXT("equivalent sections certify complete chain"),Certify(J,17));
    const auto Prior=J.Snapshot();
    TestTrue(TEXT("immutable published source"),Prior.IsValid());
    if(Prior)
    {
        uint64 Root=0; uint8 Section=0;
        TestTrue(TEXT("source-root provenance"),Prior->MaterialIdentity(FIntVector(0,0,0),Root,Section));
        TestTrue(TEXT("section remains original ID, not physical alias"),Section==3 || Section==9);
    }
    M.SectionPhysical[9]=2;
    J.Begin(B,M,S,0,Owner);
    TestFalse(TEXT("heterogeneous shell not laundered"),Certify(J,8192));
    TestEqual(TEXT("material ambiguity"),J.Error().Error,EError::MaterialAmbiguity);
    TestTrue(TEXT("prior publication survives failure"),J.Snapshot()==Prior);
    M=Cube(); M.LocalToWorld=FTransform3f(FQuat4f::Identity,FVector3f(2,0,0),FVector3f(-1,1,1));
    S.Origin=FVector3f(1,0,0);
    J.Begin(B,M,S,0,Owner);
    TestTrue(TEXT("negative transform certified with winding corrected"),Certify(J,17));
    if(J.IsDone())
    {
        TestTrue(TEXT("canonical meter geometric center"),J.Support().CenterOfMass().Equals(FVector3d(1.5,.5,.5),1.e-7));
        TestTrue(TEXT("no double scale geometric volume"),FMath::Abs(J.Support().Volume-1)<1.e-7);
    }
    J.Begin(B,M,S,0,Owner); J.Pump(17); J.Cancel();
    TestTrue(TEXT("cancel retains prior certified source"),J.Snapshot().IsValid());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomCacheF1c,"Game.Runes.Physics.FullRoom.SourceCacheCorruptionF1c",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomCacheF1c::RunTest(const FString&)
{
    using RuneRoomSourceCache::EState;
    using namespace RuneRoomSourceCache;
    auto B=MakeShared<RuneRoomSparseVoxel::FBudget>();
    const auto M=Cube();
    const RuneRoomSourceCache::FKey K={0xf1c,CacheDigest(M),0x4001,0x1001};
    FString Error; FTransfer Writer;
    TestTrue(TEXT("write bounded copied geometry"),Writer.BeginWrite(K,M,B,Error));
    int32 Used=0;
    for(int32 I=0; I<64 && Writer.State()==RuneRoomSourceCache::EState::Writing; ++I)
    { TestTrue(TEXT("one record pump"),Writer.Pump(1,Used,Error)); TestEqual(TEXT("bounded units"),Used,1); }
    TestEqual(TEXT("transaction committed"),Writer.State(),RuneRoomSourceCache::EState::Ready);
    FTransfer Reader;
    TestTrue(TEXT("read current manifest"),Reader.BeginRead(K,M,B,Error));
    for(int32 I=0; I<64 && Reader.State()==EState::Reading; ++I) { Reader.Pump(1,Used,Error); }
    TestEqual(TEXT("decoded not certified cache"),Reader.State(),EState::Ready);
    TestEqual(TEXT("triangle count preserved"),Reader.DecodedGeometry().Triangles.Num(),12);
    RuneRoomSourceCache::FKey Stale=K; ++Stale.Settings;
    FTransfer Bad;
    TestFalse(TEXT("stale expected settings rejected"),Bad.BeginRead(Stale,M,B,Error));
    Reader.Cancel();
    const FString Path=FPaths::Combine(FTransfer::Directory(),K.Filename());
    {
        TUniquePtr<FArchive> A(IFileManager::Get().CreateFileWriter(*Path));
        uint8 Garbage[64]={}; A->Serialize(Garbage,64); A->Close();
    }
    TestFalse(TEXT("corrupt header rejected"),Bad.BeginRead(K,M,B,Error));
    IFileManager::Get().Delete(*Path,false,true);
    TestFalse(TEXT("truncation/missing rejected"),Bad.BeginRead(K,M,B,Error));
    FTransfer Cancelled;
    Cancelled.BeginWrite(K,M,B,Error); Cancelled.Pump(1,Used,Error); Cancelled.Cancel();
    TestFalse(TEXT("cancelled write never publishes"),IFileManager::Get().FileExists(*Path));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomSharedBudgetF1c,"Game.Runes.Physics.FullRoom.SourceSharedBudgetF1c",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomSharedBudgetF1c::RunTest(const FString&)
{
    using namespace RuneRoomSparseVoxel;
    auto B=MakeShared<FBudget>();
    FReservation A,C;
    TestEqual(TEXT("first item shared pool"),B->Reserve(EPool::Voxel,20ull*1024*1024,A),EResult::Ok);
    TestEqual(TEXT("second item cannot use independent32Mi cap"),B->Reserve(EPool::Voxel,20ull*1024*1024,C),EResult::Capacity);
    A.Reset(); TestEqual(TEXT("cleanup restores pool"),B->Used(EPool::Voxel),uint64(0));
    TestEqual(TEXT("second item after cancellation"),B->Reserve(EPool::Voxel,20ull*1024*1024,C),EResult::Ok);
    C.Reset();
    TestTrue(TEXT("render pool separate capped"),B->Peak(EPool::Render)<=RenderBudgetBytes);
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescPolicyB1,"Game.Runes.Physics.FullRoom.AescPolicyB1",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescPolicyB1::RunTest(const FString&)
{
    using namespace RuneRoomAescPolicy;
    FPolicy P; FValidatedPolicy V;
    TestTrue(TEXT("default policy validates"),Validate(P,V));
    TestEqual(TEXT("membership default128Mi"),V.MembershipLimit,128ll*1024*1024);
    TestEqual(TEXT("aggregate default512Mi"),V.AggregateLimit,512ll*1024*1024);
    for (const int64 Bad : {int64(0),int64(-1),MAX_int64,HardMembershipLimit+1})
    {
        P=FPolicy::Defaults(); P.MembershipLimit=Bad;
        TestFalse(TEXT("invalid membership rejected"),Validate(P,V));
    }
    for (const int64 Bad : {int64(0),int64(-1),MAX_int64,HardAggregateLimit+1})
    {
        P=FPolicy::Defaults(); P.AggregateLimit=Bad;
        TestFalse(TEXT("invalid aggregate rejected"),Validate(P,V));
    }
    P=FPolicy::Defaults(); ++P.VersionValue;
    TestFalse(TEXT("unknown version rejected"),Validate(P,V));
    P=FPolicy::Defaults(); P.MembershipLimit=HardMembershipLimit; P.AggregateLimit=HardAggregateLimit;
    TestTrue(TEXT("inclusive hard boundaries"),Validate(P,V));
    TestTrue(TEXT("hard membership request admitted"),ValidateMembershipRequest(HardMembershipLimit,V));
    TestFalse(TEXT("above hard request rejected"),ValidateMembershipRequest(HardMembershipLimit+1,V));
    P=FPolicy::Defaults(); Validate(P,V);
    TestFalse(TEXT("request cannot widen frozen policy"),ValidateMembershipRequest(P.MembershipLimit+1,V));
    int64 Charged=77;
    TestTrue(TEXT("exact final moments charge"),TryCharge(384,128,512,Charged));
    TestEqual(TEXT("charged once"),Charged,int64(512));
    TestFalse(TEXT("next record rejected before mutation"),TryCharge(Charged,1,512,Charged));
    TestEqual(TEXT("rejected charge leaves output"),Charged,int64(512));
    TestFalse(TEXT("overflow-sized charge rejected"),TryCharge(MAX_int64-1,2,MAX_int64,Charged));
    TestTrue(TEXT("safe signed endpoint"),TryCharge(MAX_int64-1,1,MAX_int64,Charged));
    TestEqual(TEXT("no overflow"),Charged,int64(MAX_int64));
    TestFalse(TEXT("negative counter rejected"),TryCharge(-1,1,512,Charged));
    TestFalse(TEXT("negative charge rejected"),TryCharge(0,-1,512,Charged));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescIdentityB1,"Game.Runes.Physics.FullRoom.AescIdentityPartitionsB1",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescIdentityB1::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    const FMeshInput M=Cube();
    FVoxelSettings S; S.Dimensions=FIntVector(2,2,2); S.CellSize=FVector3f(.5f);
    const uint64 H=FSourceJob::HashSettings(S,M.LocalToWorld,0);
    FVoxelSettings Other=S; --Other.Policy.MembershipLimit;
    TestTrue(TEXT("membership policy changes settings hash"),H!=FSourceJob::HashSettings(Other,M.LocalToWorld,0));
    Other=S; --Other.Policy.AggregateLimit;
    TestTrue(TEXT("aggregate policy changes settings hash"),H!=FSourceJob::HashSettings(Other,M.LocalToWorld,0));
    Other=S; ++Other.Policy.VersionValue;
    TestTrue(TEXT("version changes settings hash"),H!=FSourceJob::HashSettings(Other,M.LocalToWorld,0));
    FSourceIdentity Reference; int64 Work=-1; uint64 Transform=0;
    for (const int32 Slice : {1,17,8192})
    {
        auto B=MakeShared<RuneRoomSparseVoxel::FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        TestEqual(TEXT("policy admission"),J.Begin(B,M,S,0,Owner).Error,EError::None);
        TestTrue(TEXT("full exact chain partition"),Certify(J,Slice));
        if (Work<0) { Work=J.Counters().MembershipWork; Reference=J.Identity(); Transform=Reference.TransformHash; }
        TestEqual(TEXT("partition membership work identical"),J.Counters().MembershipWork,Work);
        TestTrue(TEXT("partition source identity identical"),J.Identity()==Reference);
        const auto Prior=J.Snapshot();
        Other=S; Other.Policy.MembershipLimit=MAX_int64;
        TestTrue(TEXT("overflow policy fails admission"),J.Begin(B,M,Other,0,Owner).Error!=EError::None);
        TestTrue(TEXT("invalid replacement retains immutable publication"),J.Snapshot()==Prior);
        Other=S; --Other.Policy.AggregateLimit;
        TestEqual(TEXT("changed valid policy admitted"),J.Begin(B,M,Other,0,Owner).Error,EError::None);
        while (!J.IsTopologyReady() && !J.IsFailed()) { J.Pump(8192); }
        TestTrue(TEXT("policy bound into staged source hash"),J.Identity().SourceHash!=Reference.SourceHash);
        TestEqual(TEXT("policy does not contaminate transform hash"),J.Identity().TransformHash,Transform);
        J.Cancel();
        TestTrue(TEXT("cancel retains prior publication"),J.Snapshot()==Prior);
        Other=S; Other.Policy.MembershipLimit=1;
        TestEqual(TEXT("small policy admitted without silent widening"),J.Begin(B,M,Other,0,Owner).Error,EError::None);
        TestFalse(TEXT("small membership budget exhausts exact chain"),Certify(J,Slice));
        TestEqual(TEXT("explicit work-limit error"),J.Error().Error,EError::WorkLimit);
        TestFalse(TEXT("exhaustion publishes no partial membership"),J.IsMembershipCertified());
        TestTrue(TEXT("exhaustion retains prior snapshot"),J.Snapshot()==Prior);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescCacheB1,"Game.Runes.Physics.FullRoom.AescPolicyCacheB1",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescCacheB1::RunTest(const FString&)
{
    using namespace RuneRoomSourceCache;
    using namespace RuneRoomVoxelSource;
    const FMeshInput M=Cube(); FVoxelSettings S;
    S.Dimensions=FIntVector(2,2,2); S.CellSize=FVector3f(.5f);
    const RuneRoomSourceCache::FKey K={0xae5cb1,CacheDigest(M),RuneRoomVoxelSource::FSourceJob::HashSettings(S,M.LocalToWorld,0),0x1001};
    auto B=MakeShared<RuneRoomSparseVoxel::FBudget>(); FString Error; FTransfer Writer;
    TestTrue(TEXT("policy-keyed geometry cache write"),Writer.BeginWrite(K,M,B,Error));
    int32 Used=0;
    for (int32 I=0; I<64 && Writer.State()==RuneRoomSourceCache::EState::Writing; ++I)
    { Writer.Pump(1,Used,Error); }
    TestEqual(TEXT("geometry cache committed"),Writer.State(),RuneRoomSourceCache::EState::Ready);
    S.Policy.MembershipLimit=RuneRoomAescPolicy::HardMembershipLimit;
    RuneRoomSourceCache::FKey Changed=K; Changed.Settings=RuneRoomVoxelSource::FSourceJob::HashSettings(S,M.LocalToWorld,0);
    TestTrue(TEXT("policy changes filename"),Changed.Filename()!=K.Filename());
    FTransfer Reader;
    TestFalse(TEXT("same geometry old policy cannot satisfy new key"),Reader.BeginRead(Changed,M,B,Error));
    Writer.Cancel(); Reader.Cancel();
    IFileManager::Get().Delete(*FPaths::Combine(FTransfer::Directory(),K.Filename()),false,true);
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomVoxelSource
{
struct FAescPolicyTestAccess
{
    static int64 SchedulerLimit(const FSourceJob& J) { return J.MembershipLimit; }
    static int64 CursorLimit(const FSourceJob& J) { return J.MembershipCursor ? J.MembershipCursor->WorkLimit : -1; }
    static uint64 SettingsHash(const FSourceJob& J) { return J.SettingsHashWork; }
    static void CursorFault(FSourceJob& J) { J.MembershipCursor->InjectFaultAfter(0); }
    static int64 CursorWork(const FSourceJob& J) { return J.MembershipCursorTotalWorkForTest(); }
};
}
namespace
{
bool AescSurface(RuneRoomVoxelSource::FSourceJob& J)
{
    using namespace RuneRoomVoxelSource;
    for (int64 Guard=0; Guard<8*MaxTriangleTests && !J.IsFailed(); ++Guard)
    {
        RuneRoomVoxelSource::FResult R;
        switch (J.State())
        {
        case EStage::TopologyReady: R=J.BeginGeometryPreparation(MaxTriangleTests,23); break;
        case EStage::BvhReady: R=J.BeginIntersectionCertification(); break;
        case EStage::IntersectionCertified: R=J.BeginContainmentCertification(); break;
        case EStage::ContainmentCertified: R=J.BeginSurfaceMarking(); break;
        case EStage::SurfaceMarked: return true;
        default: R=J.Pump(8192); break;
        }
        if (R.Error!=EError::None) { return false; }
    }
    return false;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescMembershipB2,"Game.Runes.Physics.FullRoom.AescMembershipB2",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescMembershipB2::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    using namespace RuneRoomAescPolicy;
    const FMeshInput M=Cube();
    for (const int64 Cap : {MaxTriangleTests,DefaultMembershipLimit,HardMembershipLimit,int64(17)})
    {
        auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        FVoxelSettings S; S.Dimensions=FIntVector(2); S.CellSize=FVector3f(.5f); S.Policy.MembershipLimit=Cap;
        if (!TestEqual(TEXT("policy Begin"),J.Begin(B,M,S,0,Owner).Error,EError::None)) { continue; }
        S.Policy.MembershipLimit=1;
        if (!TestTrue(TEXT("real prerequisite chain"),AescSurface(J))) { continue; }
        FVoxelSettings Captured=S;
        Captured.Policy.MembershipLimit=Cap;
        TestEqual(TEXT("direct/staged settings hash parity"),FAescPolicyTestAccess::SettingsHash(J),
            FSourceJob::HashSettings(Captured,M.LocalToWorld,0));
        const uint64 Baseline=B->Used(EPool::Voxel);
        for (const int64 Bad : {int64(0),int64(-1),Cap+1,MAX_int64})
        {
            TestEqual(TEXT("rejected widening/invalid request"),J.BeginCellMembership(Bad).Error,EError::Capacity);
            TestEqual(TEXT("rejection leaves surface stage"),J.State(),EStage::SurfaceMarked);
            TestEqual(TEXT("rejection allocates nothing"),B->Used(EPool::Voxel),Baseline);
        }
        TestEqual(TEXT("noarg uses frozen policy despite caller mutation"),J.BeginCellMembership().Error,EError::None);
        TestEqual(TEXT("scheduler gets policy"),FAescPolicyTestAccess::SchedulerLimit(J),Cap);
        TestEqual(TEXT("cursor gets policy after Begin reset"),FAescPolicyTestAccess::CursorLimit(J),Cap);
        J.Cancel();
        TestEqual(TEXT("cancel releases membership allocations"),B->Used(EPool::Voxel),Baseline);
        if (!TestEqual(TEXT("restart after membership cancellation"),J.Begin(B,M,S,0,Owner).Error,EError::None) ||
            !TestTrue(TEXT("restart real prerequisite chain"),AescSurface(J))) { continue; }
        TestEqual(TEXT("restart baseline stable"),B->Used(EPool::Voxel),Baseline);
        TestEqual(TEXT("explicit smaller request"),J.BeginCellMembership(1).Error,EError::None);
        TestEqual(TEXT("smaller cursor request"),FAescPolicyTestAccess::CursorLimit(J),int64(1));
        J.Pump(8192);
        TestEqual(TEXT("exact cap exhaustion"),J.Error().Error,EError::WorkLimit);
        TestEqual(TEXT("cap charged without overshoot"),J.Counters().MembershipWork,int64(1));
        TestFalse(TEXT("no partial certificate"),J.IsMembershipCertified());
        TestEqual(TEXT("cap releases membership allocations"),B->Used(EPool::Voxel),Baseline);
    }
    for (const int32 Slice : {1,17,8192}) for (int32 Mode=0; Mode<4; ++Mode)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        FVoxelSettings S; S.Dimensions=FIntVector(2); S.CellSize=FVector3f(.5f);
        FInitialCell C; C.Coordinate=FIntVector::ZeroValue; C.Value.bOccupied=true; C.Value.Material=23;
        const TArray<FInitialCell> Cells={C};
        J.BeginClassified(B,S,0xae5cb2,Cells);
        for (int32 G=0; G<10000 && !J.IsDone() && !J.IsFailed(); ++G) { J.Pump(8192); }
        const FSource Prior=J.Snapshot();
        if (!TestTrue(TEXT("prior immutable fixture"),Prior.IsValid())) { continue; }
        J.Begin(B,M,S,0,Owner);
        if (!TestTrue(TEXT("rollback prerequisite chain"),AescSurface(J))) { continue; }
        const uint64 Baseline=B->Used(EPool::Voxel); const FSourceIdentity Identity=J.Identity();
        if (Mode==0) { B->FailReservationAfter(0); }
        const RuneRoomVoxelSource::FResult Admission=J.BeginCellMembership();
        if (Mode==0) { TestEqual(TEXT("injected reservation failure"),Admission.Error,EError::Budget); }
        else
        {
            if (!TestEqual(TEXT("rollback policy admission"),Admission.Error,EError::None)) { continue; }
            if (Mode==1) { J.InjectMembershipFaultAfter(17); }
            if (Mode==2) { FAescPolicyTestAccess::CursorFault(J); }
            if (Mode==3) { J.Pump(1); J.Cancel(); }
            else for (int32 G=0; G<100000 && !J.IsFailed() && !J.IsMembershipCertified(); ++G) { J.Pump(Slice); }
        }
        TestTrue(TEXT("fault/cancel terminal"),J.IsFailed());
        if (Mode==1) { TestEqual(TEXT("scheduler fault is causal"),J.Error().Error,EError::Fault); TestEqual(TEXT("scheduler fault exact record"),J.Counters().MembershipWork,int64(17)); }
        if (Mode==2) { TestEqual(TEXT("cursor fault is causal"),J.Error().Error,EError::Fault); TestEqual(TEXT("cursor fault before work"),FAescPolicyTestAccess::CursorWork(J),int64(0)); }
        if (Mode==3) { TestEqual(TEXT("cancel is causal"),J.Error().Error,EError::Cancelled); }
        TestFalse(TEXT("fault/cancel no certificate"),J.IsMembershipCertified());
        TestEqual(TEXT("fault/cancel staging released"),B->Used(EPool::Voxel),Baseline);
        TestTrue(TEXT("prerequisite identity retained"),J.Identity()==Identity && J.IsSurfaceMarked());
        TestTrue(TEXT("prior snapshot retained"),J.Snapshot()==Prior);
        FCell Saved; Prior->Read(FIntVector::ZeroValue,Saved);
        TestTrue(TEXT("prior payload unchanged"),Saved.bOccupied && Saved.Material==23);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescClassifiedB2,"Game.Runes.Physics.FullRoom.AescClassifiedAdmissionB2",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescClassifiedB2::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    auto B=MakeShared<FBudget>(); FSourceJob J;
    FVoxelSettings S; S.Dimensions=FIntVector(2);
    FInitialCell C; C.Coordinate=FIntVector::ZeroValue; C.Value.bOccupied=true; C.Value.Material=23;
    const TArray<FInitialCell> Cells={C};
    J.BeginClassified(B,S,0xae5cb2,Cells);
    for (int32 G=0; G<10000 && !J.IsDone() && !J.IsFailed(); ++G) { J.Pump(8192); }
    const FSource Prior=J.Snapshot();
    if (!TestTrue(TEXT("classified prior fixture"),Prior.IsValid())) { return false; }
    J.Cancel();
    const uint64 Baseline=B->Used(EPool::Voxel);
    for (int32 Mode=0; Mode<3; ++Mode)
    {
        FVoxelSettings Bad=S;
        if (Mode==0) { Bad.Policy.MembershipLimit=-1; }
        if (Mode==1) { Bad.Policy.AggregateLimit=MAX_int64; }
        if (Mode==2) { ++Bad.Policy.VersionValue; }
        const uint64 Peak=B->Peak(EPool::Voxel);
        TestEqual(TEXT("classified invalid policy rejected"),J.BeginClassified(B,Bad,0xae5cb3,Cells).Error,EError::NonFinite);
        TestEqual(TEXT("classified reject before reserve"),B->Used(EPool::Voxel),Baseline);
        TestEqual(TEXT("classified reject no transient allocation"),B->Peak(EPool::Voxel),Peak);
        TestTrue(TEXT("classified rejected replacement retains prior"),J.Snapshot()==Prior);
        TestFalse(TEXT("classified seam never exact accuracy"),J.AccuracyAudit().bVerified);
    }
    TestEqual(TEXT("reused classified valid policy"),J.BeginClassified(B,S,0xae5cb4,Cells).Error,EError::None);
    J.Cancel();
    TestEqual(TEXT("reused cancel releases work"),B->Used(EPool::Voxel),Baseline);
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomSourcePreparation
{
struct FPreparationB2Access
{
    // Synthetic stage entry exercises the real Pump branches; it does not certify room issuance or capacity.
    static bool Stage(FPreparation& P, int64 InitialWork, FString& Error)
    {
        P.Cancel();
        if (!P.bPolicyValid || P.Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,
            sizeof(FPreparation)+sizeof(FPreparedSource)+3*RuneRoomSparseVoxel::AllocationAllowance,P.OwnerCharge)!=
            RuneRoomSparseVoxel::EResult::Ok) { return false; }
        RuneRoomSourceMaterial::FRegistry Registry;
        if (!Registry.Begin(TEXT("aesc-b2-fixture"),EMaterialType::Stone,Error) || !Registry.DeclareSection(0,Error)) { return false; }
        P.Copier=MakeUnique<RuneRoomSourceAdapter::FCopier>();
        const RuneRoomSourceAdapter::FGeneratedDescriptor Descriptor{FVector3f(50.f),901};
        if (!P.Copier->BeginGenerated(Descriptor,FTransform3f::Identity,P.Budget,Registry,Error)) { return false; }
        for (int32 G=0; G<100 && P.Copier->State()!=RuneRoomSourceAdapter::EState::Ready; ++G)
        { int32 Used=0; if (!P.Copier->Pump(8192,Used,Error)) { return false; } }
        if (P.Copier->State()!=RuneRoomSourceAdapter::EState::Ready) { return false; }
        P.Copier->Voxel.Dimensions=FIntVector(2,1,1);
        P.Copier->Voxel.CellSize=FVector3f(50.f,100.f,100.f);
        P.Copier->Voxel.Origin=FVector3f(-50.f,-50.f,-50.f);
        P.Revision=901; P.CaptureEffectiveSettingsAndKey();
        if (!P.StartCertification(P.Copier->Input(),Error) || !Certify(*P.Job,17)) { return false; }
        P.Cache.Reset(); P.Status=RuneRoomSourcePreparation::EState::CacheWriting; P.PreparationWork=InitialWork;
        return true;
    }
    static void MutateCopierPolicy(FPreparation& P)
    { P.Copier->Voxel.Policy.MembershipLimit=RuneRoomAescPolicy::HardMembershipLimit; }
    static void RemoveMomentsMapping(FPreparation& P)
    { P.Copier->Mapping=RuneRoomSourceMaterial::FRegistry(); }
    static const RuneRoomVoxelSource::FVoxelSettings& Effective(const FPreparation& P) { return P.EffectiveSettings; }
    static const RuneRoomSourceCache::FKey& Key(const FPreparation& P) { return P.Key; }
    static RuneRoomSourceCache::FKey ExpectedKey(const FPreparation& P)
    { return {P.Revision,P.Copier->GeometryDigest(),RuneRoomVoxelSource::FSourceJob::HashSettings(
        P.EffectiveSettings,P.Copier->Input().LocalToWorld,0),P.Copier->Materials().MappingHash()}; }
    static uint64 CertificationSettingsHash(const FPreparation& P)
    { return RuneRoomVoxelSource::FAescPolicyTestAccess::SettingsHash(*P.Job); }
    static int64 Work(const FPreparation& P) { return P.PreparationWork; }
    static const RuneRoomSourceMoments::FJob& Moments(const FPreparation& P) { return P.MassJob; }
    static int64 PumpCalls(const FPreparation& P) { return P.MomentsPumpCallsForTest; }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescPreparationMomentsB2,"Game.Runes.Physics.FullRoom.AescPreparationMomentsB2",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescPreparationMomentsB2::RunTest(const FString&)
{
    using namespace RuneRoomSourcePreparation;
    using namespace RuneRoomAescPolicy;
    using namespace RuneRoomSparseVoxel;
    auto B=MakeShared<FBudget>(); FPolicy Policy=FPolicy::Defaults(); Policy.AggregateLimit=385;
    FPreparation P(B,Policy); Policy.MembershipLimit=1;
    FString Error; if (!TestTrue(TEXT("real generated preparation fixture"),FPreparationB2Access::Stage(P,0,Error))) { return false; }
    int32 Used=0;
    if (!TestTrue(TEXT("enter real moments branch"),P.Pump(1,Used,Error))) { return false; }
    TestEqual(TEXT("cache transition work"),Used,1);
    if (!TestEqual(TEXT("moments state"),P.State(),RuneRoomSourcePreparation::EState::Moments)) { return false; }
    FPreparationB2Access::MutateCopierPolicy(P);
    TestEqual(TEXT("frozen policy retained"),FPreparationB2Access::Effective(P).Policy.MembershipLimit,DefaultMembershipLimit);
    TestTrue(TEXT("effective cache provenance key"),FPreparationB2Access::Key(P)==FPreparationB2Access::ExpectedKey(P));
    TestEqual(TEXT("certifier uses captured cache settings"),FPreparationB2Access::CertificationSettingsHash(P),
        FPreparationB2Access::Key(P).Settings);
    const int64 Before=FPreparationB2Access::Work(P), CallsBefore=FPreparationB2Access::PumpCalls(P);
    const uint64 BudgetBefore=B->Used(EPool::Voxel), PeakBefore=B->Peak(EPool::Voxel);
    for (const int32 Slice : {1,17,127})
    {
        Used=-1; TestTrue(TEXT("short moments slice no-op"),P.Pump(Slice,Used,Error));
        TestEqual(TEXT("short slice consumes nothing"),Used,0);
        TestEqual(TEXT("short slice not charged"),FPreparationB2Access::Work(P),Before);
        TestEqual(TEXT("short slice does not execute moments"),FPreparationB2Access::PumpCalls(P),CallsBefore);
    }
    TestEqual(TEXT("real exact cell moments record"),P.Pump(128,Used,Error)?Used:-1,128);
    TestEqual(TEXT("one cell charged once"),FPreparationB2Access::Work(P),Before+128);
    TestEqual(TEXT("one moments pump executed"),FPreparationB2Access::PumpCalls(P),CallsBefore+1);
    TestEqual(TEXT("one source record processed"),FPreparationB2Access::Moments(P).Ready(),false);
    TestTrue(TEXT("second cell record"),P.Pump(128,Used,Error)); TestEqual(TEXT("second charge"),Used,128);
    TestTrue(TEXT("finalize exact moments"),P.Pump(128,Used,Error)); TestEqual(TEXT("finalize charge"),Used,128);
    TestEqual(TEXT("prepared ready"),P.State(),RuneRoomSourcePreparation::EState::Ready);
    TestEqual(TEXT("three moments records charged exactly"),FPreparationB2Access::Work(P),int64(385));
    TestEqual(TEXT("three moments pumps executed"),FPreparationB2Access::PumpCalls(P),CallsBefore+3);
    FPublished Held=P.Published();
    if (!TestTrue(TEXT("published current mass binding"),Held && Held->HasCurrentMassProperties())) { return false; }
    TestTrue(TEXT("published frozen lattice"),Held->GetLatticeCm().Policy.MembershipLimit==DefaultMembershipLimit);
    TestTrue(TEXT("moments use cell centers"),FVector3d(Held->GetMassProperties().COMLocalM).Equals(FVector3d::ZeroVector,1.e-9));
    auto Snapshot=Held->GetSnapshot(); const double Mass=Held->GetMassProperties().MassKg;
    const uint64 HeldBudget=B->Used(EPool::Voxel);
    TestTrue(TEXT("fixture reservations exist"),HeldBudget>0);
    TestEqual(TEXT("publication transfers existing reservations"),HeldBudget,BudgetBefore);
    TestEqual(TEXT("publication adds no reservation peak"),B->Peak(EPool::Voxel),PeakBefore);
    P.Cancel(); TestFalse(TEXT("wrapper output cancelled"),P.Published().IsValid());
    TestEqual(TEXT("external publication retains its reservations"),B->Used(EPool::Voxel),HeldBudget);
    TestTrue(TEXT("external immutable publication retained"),Held->GetSnapshot()==Snapshot && Held->HasCurrentMassProperties() &&
        Held->GetMassProperties().MassKg==Mass && Held->GetLatticeCm().Policy.MembershipLimit==DefaultMembershipLimit);
    Held.Reset(); Snapshot.Reset();
    TestEqual(TEXT("last publication release returns budget"),B->Used(EPool::Voxel),uint64(0));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescPreparationPreflightB2,"Game.Runes.Physics.FullRoom.AescPreparationPreflightB2",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescPreparationPreflightB2::RunTest(const FString&)
{
    using namespace RuneRoomSourcePreparation;
    using namespace RuneRoomAescPolicy;
    using namespace RuneRoomSparseVoxel;
    auto B=MakeShared<FBudget>(); FPolicy Policy=FPolicy::Defaults(); Policy.AggregateLimit=384;
    FPolicy Invalid=Policy; Invalid.MembershipLimit=0;
    FPreparation InvalidPreparation(B,Invalid); FString Error;
    const uint64 InvalidPeak=B->Peak(EPool::Voxel);
    TestFalse(TEXT("invalid preparation policy rejected before source admission"),
        InvalidPreparation.Begin(nullptr,FTransform3f::Identity,TEXT("aesc-b2-invalid"),EMaterialType::Stone,901,Error));
    TestEqual(TEXT("invalid preparation reserves nothing"),B->Used(EPool::Voxel),uint64(0));
    TestEqual(TEXT("invalid preparation has no transient reservation"),B->Peak(EPool::Voxel),InvalidPeak);
    FPreparation P(B,Policy); Error.Reset();
    if (!TestTrue(TEXT("real preflight fixture"),FPreparationB2Access::Stage(P,0,Error))) { return false; }
    int32 Used=0;
    if (!TestTrue(TEXT("cache transition to moments"),P.Pump(1,Used,Error))) { return false; }
    if (!TestEqual(TEXT("preflight moments prerequisite"),P.State(),RuneRoomSourcePreparation::EState::Moments)) { return false; }
    for (const int32 Slice : {1,17,127}) { TestTrue(TEXT("preflight no-op"),P.Pump(Slice,Used,Error)); TestEqual(TEXT("preflight no work"),Used,0); }
    const int64 CallsBefore=FPreparationB2Access::PumpCalls(P);
    TestTrue(TEXT("two actual records charged"),P.Pump(128,Used,Error));
    TestEqual(TEXT("first preflight record consumes exactly128"),Used,128);
    TestTrue(TEXT("second actual record charged"),P.Pump(128,Used,Error));
    TestEqual(TEXT("second preflight record consumes exactly128"),Used,128);
    TestEqual(TEXT("two preflight moments pumps executed"),FPreparationB2Access::PumpCalls(P),CallsBefore+2);
    TestEqual(TEXT("work immediately before finalization"),FPreparationB2Access::Work(P),int64(257));
    const int64 Calls=FPreparationB2Access::PumpCalls(P);
    TestFalse(TEXT("aggregate cap blocks finalize"),P.Pump(128,Used,Error));
    TestEqual(TEXT("preflight failure consumes no slice"),Used,0);
    TestEqual(TEXT("no MassJob Pump after failed charge"),FPreparationB2Access::PumpCalls(P),Calls);
    TestEqual(TEXT("preflight cleanup releases budget"),B->Used(EPool::Voxel),uint64(0));
    TestEqual(TEXT("preflight work frozen"),FPreparationB2Access::Work(P),int64(257));
    TestEqual(TEXT("preflight fails preparation"),P.State(),RuneRoomSourcePreparation::EState::Failed);
    TestFalse(TEXT("no publication on preflight failure"),P.Published().IsValid());
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoomAescPreparationCleanupB2,"Game.Runes.Physics.FullRoom.AescPreparationCleanupB2",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoomAescPreparationCleanupB2::RunTest(const FString&)
{
    using namespace RuneRoomSourcePreparation;
    using namespace RuneRoomSparseVoxel;
    auto B=MakeShared<FBudget>(); FPreparation P(B); FString Error;
    for (const int32 Mode : {0,1})
    {
        if (!TestTrue(TEXT("reused preparation fixture"),FPreparationB2Access::Stage(P,0,Error))) { return false; }
        if (Mode==1) { FPreparationB2Access::RemoveMomentsMapping(P); }
        int32 Used=0;
        if (!TestTrue(TEXT("cleanup moments admission"),P.Pump(1,Used,Error)) ||
            !TestEqual(TEXT("cleanup moments prerequisite"),P.State(),RuneRoomSourcePreparation::EState::Moments)) { return false; }
        const int64 Calls=FPreparationB2Access::PumpCalls(P), Work=FPreparationB2Access::Work(P);
        TestTrue(TEXT("cleanup staging reservations exist"),B->Used(EPool::Voxel)>0);
        if (Mode==0)
        {
            if (!TestTrue(TEXT("one record before cancellation"),P.Pump(128,Used,Error))) { return false; }
            TestEqual(TEXT("cancel precursor record consumed"),Used,128);
            P.Cancel();
            TestEqual(TEXT("cancel terminal state"),P.State(),RuneRoomSourcePreparation::EState::Cancelled);
        }
        else
        {
            TestFalse(TEXT("unmapped occupied cell fails actual moments pump"),P.Pump(128,Used,Error));
            TestEqual(TEXT("failed moments returns consumed record"),Used,128);
            TestEqual(TEXT("moments failure terminal state"),P.State(),RuneRoomSourcePreparation::EState::Failed);
            TestEqual(TEXT("moments failure is causal"),Error,FString(TEXT("staged exact source moments failed")));
        }
        TestEqual(TEXT("cleanup executed one moments pump delta"),FPreparationB2Access::PumpCalls(P),Calls+1);
        TestEqual(TEXT("cleanup charges consumed record once"),FPreparationB2Access::Work(P),Work+128);
        TestEqual(TEXT("cancel or moments failure releases staging budget"),B->Used(EPool::Voxel),uint64(0));
        TestFalse(TEXT("cancel or moments failure publishes nothing"),P.Published().IsValid());
    }
    return true;
}
#endif
