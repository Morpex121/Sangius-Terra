#include "RuneRoomVoxelSource.h"
#include "Misc/AutomationTest.h"
#include "HAL/PlatformTLS.h"
#include "Async/Async.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticEmptyOwner,
    "Game.Runes.Physics.FullRoom.DiagnosticEmptyOwnerG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticEmptyOwner::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    FIntersectionDiagnosticHandle A;
    TestTrue(TEXT("empty by default"), A.IsEmpty());
    TestTrue(TEXT("no artifact by default"), A.Status() == EIntersectionDiagnosticStatus::NoArtifact);
    TestEqual(TEXT("no generation by default"), A.Generation(), uint64(0));
    TestTrue(TEXT("native owner bounded"), FIntersectionDiagnosticHandle::NativeStorageBytes() <= 256);
    TestTrue(TEXT("public handle bounded"), sizeof(FIntersectionDiagnosticHandle) <= 256);
    uint8 Bytes[1] = {71};
    uint32 Written = 99;
    TestTrue(TEXT("empty drain is no artifact"),
        A.Drain(Bytes, 1, Written) == EIntersectionDiagnosticStatus::NoArtifact);
    TestEqual(TEXT("empty drain writes no bytes"), Written, uint32(0));
    TestEqual(TEXT("empty drain leaves caller bytes"), Bytes[0], uint8(71));
    FIntersectionDiagnosticHandle B(MoveTemp(A));
    TestTrue(TEXT("empty move source remains empty"), A.IsEmpty());
    TestTrue(TEXT("empty move destination remains empty"), B.IsEmpty());
    A = MoveTemp(B);
    TestTrue(TEXT("empty move assignment source remains empty"), B.IsEmpty());
    TestTrue(TEXT("empty discard is no artifact"), A.Discard() == EIntersectionDiagnosticStatus::NoArtifact);
    TestTrue(TEXT("empty repeated discard is no artifact"), A.Discard() == EIntersectionDiagnosticStatus::NoArtifact);
    UE_LOG(LogTemp, Display, TEXT("G1_OWNER_SIZE handle=%llu storage=%u wire=%u reservation=%u admission=%u"),
        uint64(sizeof(FIntersectionDiagnosticHandle)), FIntersectionDiagnosticHandle::NativeStorageBytes(),
        FIntersectionDiagnosticHandle::WireBytes, FIntersectionDiagnosticHandle::ReservationBytes,
        FIntersectionDiagnosticHandle::AdmissionUnits);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticNonemptyOwner,
    "Game.Runes.Physics.FullRoom.DiagnosticNonemptyOwnerG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticNonemptyOwner::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    const TSharedRef<FBudget> Budget = MakeShared<FBudget>();
    const uint64 Baseline = Budget->Used(EPool::Voxel);
    FIntersectionDiagnosticHandle A;
    if (!TestTrue(TEXT("controlled detached allocation"),
        FIntersectionDiagnosticHandle::CreateDetachedForTest(Budget,73,A)))
    {
        TestTrue(TEXT("refused allocation leaves no live owner"),A.IsEmpty());
        TestEqual(TEXT("refused allocation releases both reservations"),Budget->Used(EPool::Voxel),Baseline);
        UE_LOG(LogTemp,Display,TEXT("G1_OWNER_ALLOCATION_REFUSED baseline=%llu final=%llu"),
            Baseline,Budget->Used(EPool::Voxel));
        return false;
    }
    TestEqual(TEXT("single VM extent reservation"),Budget->Used(EPool::Voxel)-Baseline,uint64(393216));
    TestTrue(TEXT("observed slab fits reservation"),A.SlabAllocationForTest() == 393216);
    TestTrue(TEXT("observed owner fits reservation"),A.OwnerAllocationForTest() > 0 && A.OwnerAllocationForTest() <= 256);
    UE_LOG(LogTemp,Display,TEXT("G1_OWNER_NONEMPTY handle=%llu storage=%u slab-actual=%llu owner-actual=%llu retained=%llu generation=%llu"),
        uint64(sizeof(A)),A.NativeStorageBytes(),A.SlabAllocationForTest(),A.OwnerAllocationForTest(),
        Budget->Used(EPool::Voxel)-Baseline,A.Generation());
    const bool ThreadDenied = Async(EAsyncExecution::Thread,[&A]()
    {
        FIntersectionDiagnosticHandle Refused(MoveTemp(A));
        uint8 Byte = 71; uint32 Written = 99;
        return Refused.IsEmpty() && Refused.Status() == EIntersectionDiagnosticStatus::WrongThread &&
            A.Discard() == EIntersectionDiagnosticStatus::WrongThread &&
            A.Drain(&Byte,1,Written) == EIntersectionDiagnosticStatus::WrongThread && Written == 0 && Byte == 71;
    }).Get();
    TestTrue(TEXT("wrong-thread nonempty move/drain/discard denied without checks"),ThreadDenied);
    TestTrue(TEXT("source preserved after wrong-thread move"),!A.IsEmpty());
    TestEqual(TEXT("source generation preserved"),A.Generation(),uint64(73));
    TestEqual(TEXT("denials retain charges"),Budget->Used(EPool::Voxel)-Baseline,uint64(393216));
    uint8 Bytes[4097]; FMemory::Memset(Bytes,71,sizeof(Bytes)); uint32 Written = 99;
    const uint32 Cursor = A.CursorForTest(), Tokens = A.TokensForTest();
    TestTrue(TEXT("null rejected"),A.Drain(nullptr,1,Written) == EIntersectionDiagnosticStatus::InvalidArgument);
    TestTrue(TEXT("zero rejected"),A.Drain(Bytes,0,Written) == EIntersectionDiagnosticStatus::InvalidArgument);
    TestTrue(TEXT("oversize rejected"),A.Drain(Bytes,4097,Written) == EIntersectionDiagnosticStatus::InvalidArgument);
    TestEqual(TEXT("invalid writes zero"),Written,uint32(0));
    TestEqual(TEXT("invalid cursor unchanged"),A.CursorForTest(),Cursor);
    TestEqual(TEXT("invalid tokens unchanged"),A.TokensForTest(),Tokens);
    TestEqual(TEXT("invalid caller unchanged"),Bytes[0],uint8(71));
    FIntersectionDiagnosticHandle B(MoveTemp(A));
    TestTrue(TEXT("owner-thread move transfers"),A.IsEmpty() && !B.IsEmpty());
    TestEqual(TEXT("moved-from identity cleared"),A.Generation(),uint64(0));
    uint32 Total = 0, Calls = 0;
    while (!B.IsEmpty() && Calls < 1000)
    {
        const uint32 Capacity = Calls == 0 ? 1 : 4096;
        const auto Status = B.Drain(Bytes,Capacity,Written);
        TestTrue(TEXT("drain bounded"),Written > 0 && Written <= Capacity);
        for (uint32 I = 0; I < Written; ++I)
        { if (Bytes[I] != uint8(0)) { AddError(TEXT("drain bytes differ")); break; } }
        Total += Written; ++Calls;
        TestTrue(TEXT("bounded drain status"),Status == EIntersectionDiagnosticStatus::Detached || Status == EIntersectionDiagnosticStatus::Done);
    }
    TestEqual(TEXT("exact wire drained"),Total,FIntersectionDiagnosticHandle::WireBytes);
    TestTrue(TEXT("done no owner storage"),B.IsEmpty() && B.Status() == EIntersectionDiagnosticStatus::Done);
    TestEqual(TEXT("done preserves terminal generation"),B.Generation(),uint64(73));
    TestEqual(TEXT("drain releases exactly once"),Budget->Used(EPool::Voxel),Baseline);
    TestTrue(TEXT("repeat done discard"),B.Discard() == EIntersectionDiagnosticStatus::Done);
    FIntersectionDiagnosticHandle C(MoveTemp(B));
    TestEqual(TEXT("terminal identity moves without storage"),C.Generation(),uint64(73));
    TestEqual(TEXT("terminal source clears identity"),B.Generation(),uint64(0));
    {
        FIntersectionDiagnosticHandle Destroyed;
        TestTrue(TEXT("destructor allocation"),FIntersectionDiagnosticHandle::CreateDetachedForTest(Budget,74,Destroyed));
    }
    TestEqual(TEXT("owner-thread destructor releases once"),Budget->Used(EPool::Voxel),Baseline);
    FIntersectionDiagnosticHandle Abandoned;
    TestTrue(TEXT("discard allocation"),FIntersectionDiagnosticHandle::CreateDetachedForTest(Budget,75,Abandoned));
    TestTrue(TEXT("discard succeeds"),Abandoned.Discard() == EIntersectionDiagnosticStatus::Abandoned);
    TestEqual(TEXT("discard retains identity"),Abandoned.Generation(),uint64(75));
    TestEqual(TEXT("discard baseline restored"),Budget->Used(EPool::Voxel),Baseline);
    return true;
}

// Deliberate process death: run separately, never as a success-count gate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticWrongThreadDeath,
    "Game.Runes.Physics.FullRoom.DiagnosticWrongThreadDeathG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticWrongThreadDeath::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    if (!FParse::Param(FCommandLine::Get(),TEXT("G1OwnerDeathTest")))
    { AddError(TEXT("death test requires isolated -G1OwnerDeathTest process")); return false; }
    const auto Budget = MakeShared<RuneRoomSparseVoxel::FBudget>();
    auto* Owner = new FIntersectionDiagnosticHandle();
    if (!FIntersectionDiagnosticHandle::CreateDetachedForTest(Budget,76,*Owner))
    { delete Owner; AddError(TEXT("death-test allocation failed")); return false; }
    UE_LOG(LogTemp,Display,TEXT("G1_OWNER_DEATH_ARMED generation=76 retained=%llu"),
        Budget->Used(RuneRoomSparseVoxel::EPool::Voxel));
    Async(EAsyncExecution::Thread,[Owner]() { delete Owner; }).Get();
    AddError(TEXT("wrong-thread destructor returned instead of fatal termination"));
    return false;
}

// Frozen VM feasibility tests: no production scheduler or wire-schema claim.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticVmPump,
    "Game.Runes.Physics.FullRoom.DiagnosticVmPumpG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticVmPump::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    constexpr uint64 R = FIntersectionDiagnosticHandle::VmReservationBytesForTest;
    constexpr uint32 Units = FIntersectionDiagnosticHandle::VmAdmissionUnitsForTest;
    const auto Budget = MakeShared<FBudget>(R + 4096);
    FReservation Baseline;
    TestTrue(TEXT("nonzero baseline admitted"),Budget->Reserve(EPool::Voxel,4096,Baseline) == EResult::Ok);
    FDiagnosticVmEvidence Evidence; FDiagnosticVmEvidenceScope EvidenceScope(Evidence);
    FDiagnosticVmExperiment X;
    TestTrue(TEXT("begin"),X.Begin(Budget,901));
    TestFalse(TEXT("zero pump not ready"),X.Pump(0));
    TestEqual(TEXT("zero pump does not debit"),X.Records(),uint32(0));
    FIntersectionDiagnosticHandle Out;
    uint64 OriginalBase = 0;
    for (uint32 Record = 0; Record < Units; ++Record)
    {
        if (!TestFalse(TEXT("no early publication"),X.Take(Out))) { return false; }
        const bool Ready = X.Pump(1);
        if (X.Records() != Record+1 || X.LastPumpRecords() != 1 || Ready != (Record+1 == Units))
        { AddError(FString::Printf(TEXT("Pump1 mismatch at record %u"),Record)); return false; }
        if (Record < 22 && Budget->Used(EPool::Voxel) != 4096)
        { AddError(TEXT("resources acquired before full teardown prepayment")); return false; }
        if (Record == 26 || Record == 27 || Record == 28)
        {
            TestTrue(TEXT("real full-extent commit and tail layout"),X.InspectCommittedLayoutForTest());
            OriginalBase = X.BaseForTest();
            TestEqual(TEXT("aligned original base"),OriginalBase % 65536,uint64(0));
            TestEqual(TEXT("single R charge"),Budget->Used(EPool::Voxel),R+4096);
            TestEqual(TEXT("all cleanup credit retained"),X.TeardownCredits(),uint32(12));
        }
    }
    TestTrue(TEXT("ready after exact tariff"),X.IsReady());
    TestTrue(TEXT("take exact completed owner"),X.Take(Out));
    TestEqual(TEXT("detached identity"),Out.Generation(),uint64(901));
    FIntersectionDiagnosticHandle Other;
    TestTrue(TEXT("second live destination fixture"),FIntersectionDiagnosticHandle::CreateDetachedForTest(MakeShared<FBudget>(R),902,Other));
    Other = MoveTemp(Out);
    TestEqual(TEXT("nonempty destination assignment denied"),Other.Generation(),uint64(902));
    TestEqual(TEXT("source remains after denied assignment"),Out.Generation(),uint64(901));
    Other.Discard();
    const bool Denied = Async(EAsyncExecution::Thread,[&Out]()
    {
        FIntersectionDiagnosticHandle Target;
        Target = MoveTemp(Out);
        return Target.IsEmpty() && Out.Status() == EIntersectionDiagnosticStatus::WrongThread;
    }).Get();
    TestTrue(TEXT("off-thread assignment denied"),Denied);
    // Other used this caller-owned scoped evidence; isolate the primary final free observation.
    Evidence = {};
    Out.Discard(); Out.Discard(); X.Cancel();
    const auto E = Evidence;
    TestEqual(TEXT("one original-base release"),E.FreeCalls,uint32(1));
    TestEqual(TEXT("exact released base"),E.ReleasedBase,OriginalBase);
    TestEqual(TEXT("exact released extent"),E.ReleasedExtent,R);
    TestEqual(TEXT("twelve teardown debits survive storage destruction"),E.TeardownSpent,uint32(12));
    TestTrue(TEXT("VM free precedes charge release"),E.bFreeBeforeChargeRelease);
    TestEqual(TEXT("nonzero baseline restored exactly"),Budget->Used(EPool::Voxel),uint64(4096));
    UE_LOG(LogTemp,Display,TEXT("G1_VM_PUMP units=%u base=%llu extent=%llu cleanup=%u baseline=%llu"),
        Units,OriginalBase,E.ReleasedExtent,E.TeardownSpent,Budget->Used(EPool::Voxel));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticVmBoundaries,
    "Game.Runes.Physics.FullRoom.DiagnosticVmBoundariesG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticVmBoundaries::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    constexpr uint64 R = FIntersectionDiagnosticHandle::VmReservationBytesForTest;
    const uint32 Boundaries[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,
        30,41132,41133,41134,369964,369965,369966,370220,370221,370222,370348,370349};
    for (const uint32 Boundary : Boundaries)
    {
        for (uint32 Fault = 0; Fault < 2; ++Fault)
        {
            const auto Budget = MakeShared<FBudget>(R);
            FDiagnosticVmEvidence Evidence; FDiagnosticVmEvidenceScope EvidenceScope(Evidence);
            FDiagnosticVmExperiment X; X.Begin(Budget,1000+Boundary);
            if (Boundary) { X.Pump(int32(Boundary)); }
            const uint64 OriginalBase = X.BaseForTest();
            if (Fault && Boundary < 370349) { X.Pump(1,Boundary); }
            else { X.Cancel(); }
            X.Cancel();
            const auto E = Evidence;
            if (Budget->Used(EPool::Voxel) != 0 || E.FreeCalls != uint32(Boundary >= 24) ||
                E.TeardownSpent != uint32(Boundary >= 23 ? 12 : 0) ||
                (E.FreeCalls && (E.ReleasedBase != OriginalBase || E.ReleasedExtent != R || !E.bFreeBeforeChargeRelease)))
            { AddError(FString::Printf(TEXT("boundary=%u fault=%u reserve=%u commit=%u free=%u teardown=%u used=%llu"),
                Boundary,Fault,E.ReserveCalls,E.CommitCalls,E.FreeCalls,E.TeardownSpent,Budget->Used(EPool::Voxel))); }
            if (Boundary >= 23)
            { TestEqual(TEXT("cancel snapshots attempt identity"),X.GenerationForTest(),uint64(1000+Boundary)); }
        }
    }
    for (uint32 Mode = 0; Mode < 4; ++Mode)
    {
        const auto Budget = MakeShared<FBudget>(Mode == 0 ? R-1 : R);
        FDiagnosticVmEvidence Evidence; FDiagnosticVmEvidenceScope EvidenceScope(Evidence);
        FDiagnosticVmExperiment X;
        if (Mode == 1) { X.InjectUnsupportedProfile(); }
        X.InjectFailures(Mode == 2,Mode == 3,false);
        X.Begin(Budget,2000+Mode); X.Pump(370349);
        const auto E = Evidence;
        TestTrue(TEXT("refused before readiness"),X.IsRefused() && !X.IsReady());
        TestEqual(TEXT("refusal baseline restored"),Budget->Used(EPool::Voxel),uint64(0));
        TestEqual(TEXT("VM calls only after budget/profile"),E.ReserveCalls,uint32(Mode >= 2));
        TestEqual(TEXT("commit only after reserve"),E.CommitCalls,uint32(Mode == 3));
        TestEqual(TEXT("commit failure releases reserved original base"),E.FreeCalls,uint32(Mode == 3));
    }
    // Actual exact-R limit success (not merely nonzero-baseline headroom).
    const auto ExactBudget = MakeShared<FBudget>(R);
    FIntersectionDiagnosticHandle Exact;
    TestTrue(TEXT("exact R succeeds"),FIntersectionDiagnosticHandle::CreateDetachedForTest(ExactBudget,3001,Exact));
    TestEqual(TEXT("exact R retained"),ExactBudget->Used(EPool::Voxel),R);
    Exact.Discard();
    TestEqual(TEXT("exact R restored"),ExactBudget->Used(EPool::Voxel),uint64(0));
    UE_LOG(LogTemp,Display,TEXT("G1_VM_BOUNDARIES count=%u faultModes=2 refusals=4 exactR=%llu"),uint32(UE_ARRAY_COUNT(Boundaries)),R);
    return true;
}

// Deliberate injected API false: classified separately, not ordinary success.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticVmReleaseDeath,
    "Game.Runes.Physics.FullRoom.DiagnosticVmReleaseDeathG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticVmReleaseDeath::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    if (!FParse::Param(FCommandLine::Get(),TEXT("G1VmReleaseDeathTest")))
    { AddError(TEXT("requires isolated -G1VmReleaseDeathTest")); return false; }
    const auto Budget = MakeShared<RuneRoomSparseVoxel::FBudget>(393216);
    FDiagnosticVmExperiment X; X.InjectFailures(false,false,true); X.Begin(Budget,4001);
    X.Pump(370349);
    if (!X.IsReady()) { AddError(TEXT("death fixture not ready")); return false; }
    UE_LOG(LogTemp,Display,TEXT("G1_VM_RELEASE_DEATH_ARMED generation=4001 retained=%llu"),Budget->Used(RuneRoomSparseVoxel::EPool::Voxel));
    X.Cancel();
    AddError(TEXT("release failure returned rather than fatal")); return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceTopology,
    "Game.Runes.Physics.FullRoom.SourceTopology",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
RuneRoomVoxelSource::FMeshInput TetraFixture()
{
    using namespace RuneRoomVoxelSource;
    FMeshInput M; M.Units = TEXT("m");
    M.Vertices = {{FVector3f(0,0,0)}, {FVector3f(1,0,0)}, {FVector3f(0,1,0)}, {FVector3f(0,0,1)}};
    M.Triangles = {{0,2,1,3}, {0,1,3,5}, {0,3,2,7}, {1,2,3,9}}; return M;
}
RuneRoomVoxelSource::FMeshInput SeamFixture(const RuneRoomVoxelSource::FMeshInput& Input)
{
    using namespace RuneRoomVoxelSource;
    FMeshInput M; M.Units = Input.Units;
    for (const FSourceTriangle& T : Input.Triangles)
    {
        const uint32 First = uint32(M.Vertices.Num());
        M.Vertices.Add(Input.Vertices[T.A]); M.Vertices.Add(Input.Vertices[T.B]); M.Vertices.Add(Input.Vertices[T.C]);
        M.Triangles.Add({First,First+1,First+2,T.Material});
    }
    return M;
}
RuneRoomVoxelSource::FMeshInput ConcaveFixture()
{
    using namespace RuneRoomVoxelSource;
    FMeshInput M; M.Units = TEXT("m");
    const FVector3f P[6] = {{0,0,0},{2,0,0},{2,1,0},{1,1,0},{1,2,0},{0,2,0}};
    for (int32 Z = 0; Z < 2; ++Z) { for (const FVector3f& V : P) { M.Vertices.Add({V+FVector3f(0,0,float(Z))}); } }
    const uint32 Caps[4][3] = {{0,1,3},{1,2,3},{0,3,5},{3,4,5}};
    for (const auto& T : Caps) { M.Triangles.Add({T[0],T[2],T[1],2}); M.Triangles.Add({T[0]+6,T[1]+6,T[2]+6,4}); }
    for (uint32 I = 0; I < 6; ++I) { const uint32 J = (I+1)%6; M.Triangles.Add({I,J,J+6,6}); M.Triangles.Add({I,J+6,I+6,6}); }
    return M;
}
bool PumpTopology(RuneRoomVoxelSource::FSourceJob& Job, int32 Size)
{
    for (int32 Guard = 0; !Job.IsTopologyReady() && !Job.IsFailed() && Guard < 2000000; ++Guard) { Job.Pump(Size); }
    return Job.IsTopologyReady();
}
}
namespace
{
bool BeginDiagnosticBvh(RuneRoomVoxelSource::FSourceJob& Job,
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
    const RuneRoomVoxelSource::FMeshInput& Mesh, const RuneRoomVoxelSource::FVoxelSettings& Settings,
    RuneRoomVoxelSource::EDiagnosticLedger Ledger = RuneRoomVoxelSource::EDiagnosticLedger::Direct)
{
    using namespace RuneRoomVoxelSource;
    if (!Job.RequestIntersectionDiagnostic({7001,Ledger})) { return false; }
    FSourceJob* Owner = nullptr;
    if (Job.Begin(Budget,Mesh,Settings,0,Owner).Error != EError::None || Owner != &Job || !PumpTopology(Job,17)) { return false; }
    if (Job.BeginGeometryPreparation().Error != EError::None) { return false; }
    for (int32 Guard=0; !Job.IsBvhReady() && !Job.IsFailed() && Guard<2000000; ++Guard) { Job.Pump(17); }
    return Job.IsBvhReady();
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticProductionAdmission,
    "Game.Runes.Physics.FullRoom.DiagnosticProductionAdmissionPump1G1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticProductionAdmission::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    for (const int32 Chunk : {1,17,8192})
    {
        auto Budget = MakeShared<FBudget>(); FReservation Baseline;
        TestTrue(TEXT("competing nonzero reservation"),Budget->Reserve(EPool::Voxel,4096,Baseline)==EResult::Ok);
        const FMeshInput Mesh = TetraFixture(); FVoxelSettings Settings;
        Settings.Dimensions=FIntVector(8,8,8); Settings.CellSize=FVector3f(.25f);
        FNativeObjectGuard NativeGuard;
        if (!NativeGuard.Reserve(Budget,sizeof(FSourceJob))) { AddError(TEXT("native Job precharge denied")); return false; }
        auto JobOwner=FSourceJob::CreateGuarded(Budget,NativeGuard);
        if (!JobOwner) { AddError(TEXT("native Job admission denied")); return false; }
        FSourceJob& Job=*JobOwner; FDiagnosticVmEvidence Evidence; FDiagnosticVmEvidenceScope EvidenceScope(Evidence);
        if (!TestTrue(TEXT("actual Begin/topology/BVH path"),BeginDiagnosticBvh(Job,Budget,Mesh,Settings))) { return false; }
        const int64 Before = Job.Counters().TotalUnits;
        TestTrue(TEXT("persistent member included in native Job reservation"),
            Job.NativeGuardBytes() == sizeof(FSourceJob)+AllocationAllowance && Job.DiagnosticWorkingChargeForTest() == 0);
        TestTrue(TEXT("native pending member nonempty"),FSourceJob::DiagnosticPendingBytes()>0);
        TestTrue(TEXT("arm does not debit"),Job.BeginIntersectionCertification().Error==EError::None && Job.Counters().TotalUnits==Before);
        FIntersectionDiagnosticHandle Out;
        uint32 Pumps=0;
        while (Job.DiagnosticAdmissionRecords()<370349 && !Job.IsFailed())
        {
            const uint32 Prior=Job.DiagnosticAdmissionRecords();
            if (Job.TakeIntersectionDiagnostic(Out)) { AddError(TEXT("early/unbound wire escaped")); return false; }
            Job.Pump(Chunk); ++Pumps;
            const uint32 Now=Job.DiagnosticAdmissionRecords();
            if (Now<=Prior || Now-Prior>uint32(Chunk) || Job.Counters().PumpUnits>Chunk ||
                Job.Counters().TotalUnits-Before!=Job.Counters().IntersectionWork)
            { AddError(TEXT("actual production per-pump/debit mismatch")); return false; }
        }
        TestFalse(TEXT("production admission not failed"),Job.IsFailed());
        TestEqual(TEXT("exact production admission records"),Job.DiagnosticAdmissionRecords(),uint32(370349));
        TestEqual(TEXT("diagnostic-only ledger"),Job.DiagnosticPaidWork(),int64(370349));
        TestEqual(TEXT("full VM extent retained"),Job.DiagnosticRetainedBytes(),uint64(393216));
        TestTrue(TEXT("actual VirtualQuery committed extent/tail"),Job.DiagnosticCommittedLayoutForTest());
        if (Chunk==1)
        {
            TestEqual(TEXT("Pump1 exact pump count"),Pumps,uint32(370349));
            TestEqual(TEXT("never semantic before full tariff"),Job.DiagnosticAdmission(),EDiagnosticAdmission::Admitting);
            for (int32 I=0; I<3; ++I) { Job.Pump(1); }
            TestEqual(TEXT("three separately paid semantic setup records"),Job.Counters().IntersectionWork,int64(370352));
            TestEqual(TEXT("ready only after paid setup"),Job.DiagnosticAdmission(),EDiagnosticAdmission::Ready);
        }
        TestFalse(TEXT("admission is not certification"),Job.IsIntersectionCertified());
        Job.Cancel(); TestEqual(TEXT("cancel retains owner"),Job.DiagnosticRetainedBytes(),uint64(393216));
        TestFalse(TEXT("unbound wire remains unavailable after seal"),Job.TakeIntersectionDiagnostic(Out));
        Job.DiscardIntersectionDiagnostic();
        const auto E=Evidence;
        TestEqual(TEXT("one reserve"),E.ReserveCalls,uint32(1)); TestEqual(TEXT("one commit"),E.CommitCalls,uint32(1));
        TestEqual(TEXT("one free"),E.FreeCalls,uint32(1)); TestEqual(TEXT("twelve teardown credits"),E.TeardownSpent,uint32(12));
        TestTrue(TEXT("free before charge release"),E.bFreeBeforeChargeRelease);
        TestEqual(TEXT("exact competing baseline restored"),Budget->Used(EPool::Voxel),uint64(4096)+NativeGuard.Bytes());
        UE_LOG(LogTemp,Display,TEXT("G1_PRODUCTION_ADMISSION chunk=%d records=%u work=%lld nativeJob=%u pending=%u free=%u"),
            Chunk,Job.DiagnosticAdmissionRecords(),Job.DiagnosticPaidWork(),FSourceJob::DiagnosticNativeJobBytesForTest(),FSourceJob::DiagnosticPendingBytes(),E.FreeCalls);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticProductionCuts,
    "Game.Runes.Physics.FullRoom.DiagnosticProductionAdmissionCutsG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticProductionCuts::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    const FMeshInput Mesh=TetraFixture(); FVoxelSettings Settings;
    Settings.Dimensions=FIntVector(8,8,8); Settings.CellSize=FVector3f(.25f);
    const uint32 Cuts[]={0,1,2,3,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,41133,369965,370221,370348,370349};
    for (uint32 Cut:Cuts)
    {
        auto Budget=MakeShared<FBudget>(); FNativeObjectGuard NativeGuard;
        if (!NativeGuard.Reserve(Budget,sizeof(FSourceJob))) { AddError(TEXT("native Job precharge denied")); return false; }
        auto JobOwner=FSourceJob::CreateGuarded(Budget,NativeGuard);
        if (!JobOwner) { AddError(TEXT("native Job admission denied")); return false; }
        FSourceJob& Job=*JobOwner;
        if (!BeginDiagnosticBvh(Job,Budget,Mesh,Settings)) { AddError(TEXT("cut fixture Begin failed")); return false; }
        FDiagnosticVmEvidence Evidence; FDiagnosticVmEvidenceScope EvidenceScope(Evidence);
        Job.BeginIntersectionCertification(); Job.InjectIntersectionFaultAfter(Cut);
        for (uint32 Guard=0; !Job.IsFailed() && Guard<370355; ++Guard) { Job.Pump(1); }
        TestTrue(TEXT("counted boundary fault fails"),Job.IsFailed());
        TestEqual(TEXT("no debit beyond injected boundary"),Job.Counters().IntersectionWork,int64(Cut));
        TestEqual(TEXT("admission records at boundary"),Job.DiagnosticAdmissionRecords(),FMath::Min(Cut,uint32(370349)));
        if (Cut<370349) { TestFalse(TEXT("incomplete admission no owner artifact"),Job.HasIntersectionDiagnostic()); }
        else { TestTrue(TEXT("complete admission retained on setup fault"),Job.HasIntersectionDiagnostic()); }
        Job.DiscardIntersectionDiagnostic(); Job.Cancel();
        TestEqual(TEXT("all budget restored on cut"),Budget->Used(EPool::Voxel),NativeGuard.Bytes());
        const auto E=Evidence;
        TestEqual(TEXT("single free iff reserve succeeded"),E.FreeCalls,uint32(Cut>=24 ? 1 : 0));
    }
    // Intersection ceiling checks before debit, including exact fixed tariff and one below.
    for (int64 Limit:{int64(370348),int64(370349)})
    {
        auto Budget=MakeShared<FBudget>(); FNativeObjectGuard NativeGuard;
        if (!NativeGuard.Reserve(Budget,sizeof(FSourceJob))) { AddError(TEXT("native Job precharge denied")); return false; }
        auto JobOwner=FSourceJob::CreateGuarded(Budget,NativeGuard);
        if (!JobOwner) { AddError(TEXT("native Job admission denied")); return false; }
        FSourceJob& Job=*JobOwner;
        if (!BeginDiagnosticBvh(Job,Budget,Mesh,Settings)) { return false; }
        Job.BeginIntersectionCertification(Limit);
        while (!Job.IsFailed()) { Job.Pump(8192); }
        TestEqual(TEXT("intersection ceiling exact debit"),Job.Counters().IntersectionWork,Limit);
        TestEqual(TEXT("no fabricated certificate"),Job.IsIntersectionCertified(),false);
        Job.DiscardIntersectionDiagnostic(); TestEqual(TEXT("ceiling budget restored"),Budget->Used(EPool::Voxel),NativeGuard.Bytes());
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticProductionWrapper,
    "Game.Runes.Physics.FullRoom.DiagnosticProductionWrapperAllowanceG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticProductionWrapper::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    const FMeshInput Mesh=TetraFixture(); FVoxelSettings Settings;
    Settings.Dimensions=FIntVector(8,8,8); Settings.CellSize=FVector3f(.25f);
    auto Budget=MakeShared<FBudget>(); FNativeObjectGuard NativeGuard;
        if (!NativeGuard.Reserve(Budget,sizeof(FSourceJob))) { AddError(TEXT("native Job precharge denied")); return false; }
        auto JobOwner=FSourceJob::CreateGuarded(Budget,NativeGuard);
        if (!JobOwner) { AddError(TEXT("native Job admission denied")); return false; }
        FSourceJob& Job=*JobOwner;
    if (!TestTrue(TEXT("wrapper request through real Begin"),BeginDiagnosticBvh(Job,Budget,Mesh,Settings,EDiagnosticLedger::Wrapper))) { return false; }
    TestTrue(TEXT("separate wrapper arming allowance"),Job.GrantDiagnosticWrapperAllowance(1));
    TestFalse(TEXT("allowance cannot be overwritten"),Job.GrantDiagnosticWrapperAllowance(2));
    Job.BeginIntersectionCertification();
    for (int64 I=2; I<31; ++I)
    {
        TestTrue(TEXT("one-use monotonic paid aggregate mirror"),Job.GrantDiagnosticWrapperAllowance(I));
        Job.Pump(1); TestEqual(TEXT("one debit per allowance"),Job.Counters().IntersectionWork,I-1);
        TestFalse(TEXT("stale mirror refused"),Job.GrantDiagnosticWrapperAllowance(I));
    }
    Job.Pump(1); TestTrue(TEXT("second debit without allowance fails closed"),Job.IsFailed());
    TestEqual(TEXT("missing allowance does not debit"),Job.Counters().IntersectionWork,int64(29));
    Job.DiscardIntersectionDiagnostic(); TestEqual(TEXT("wrapper pending charge restored"),Budget->Used(EPool::Voxel),NativeGuard.Bytes());
    return true;
}

bool FRuneRoomSourceTopology::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    FVoxelSettings Settings; Settings.Dimensions = FIntVector(8,8,8); Settings.CellSize = FVector3f(.25f);
    FMeshInput Tetra = TetraFixture();
    auto Check = [this,&Settings](const FMeshInput& M, EError Expected)
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner = nullptr;
        Job.Begin(Budget,M,Settings,2,Owner); PumpTopology(Job,17);
        TestTrue(TEXT("exact topology diagnostic"), Expected == EError::None ? Job.IsTopologyReady() : Job.Error().Error == Expected);
        TestTrue(TEXT("topology is not geometry certification"), !Job.Topology().bGeometryIntersectionVerified);
        TestFalse(TEXT("topology cannot publish voxel snapshot"), Job.Snapshot().IsValid());
        Job.Cancel(); TestEqual(TEXT("topology cleanup"), Budget->Used(EPool::Voxel), uint64(0));
    };
    FMeshInput Ambiguous = Tetra;
    Ambiguous.Vertices.Add({FVector3f(.9e-6f,.9e-6f,.9e-6f)});
    Ambiguous.Vertices.Add({FVector3f(.45e-6f,.45e-6f,.45e-6f)});
    Check(Ambiguous,EError::WeldAmbiguity);
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner = nullptr;
        FVoxelSettings Pressure = Settings; Pressure.MaxProbeChain = 1;
        FMeshInput M = Tetra; M.Vertices.Add({FVector3f(.9e-6f,.9e-6f,.9e-6f)});
        Job.Begin(Budget,M,Pressure,0,Owner); PumpTopology(Job,17);
        TestTrue(TEXT("probe pressure rejects rather than hides scan"),Job.Error().Error == EError::CollisionPressure);
    }
    Check(Tetra,EError::None); Check(SeamFixture(Tetra),EError::None); Check(SeamFixture(ConcaveFixture()),EError::None);
    FMeshInput Bad = Tetra; Bad.Triangles.RemoveAt(0); Check(Bad,EError::OpenShell);
    Bad = Tetra; Swap(Bad.Triangles[0].B,Bad.Triangles[0].C); Check(Bad,EError::ReversedEdge);
    Bad = Tetra; const FSourceTriangle DuplicateTriangle = Bad.Triangles[0];
    Bad.Triangles.Add(DuplicateTriangle); Check(Bad,EError::NonManifold);
    Bad = Tetra; Bad.Triangles[0].B = Bad.Triangles[0].A; Check(Bad,EError::Degenerate);
    Bad = Tetra; Bad.Vertices[3].Position = FVector3f(1,1,0); Check(Bad,EError::ZeroVolume);
    Bad = Tetra; Bad.Vertices[0].Position.X = std::numeric_limits<float>::infinity(); Check(Bad,EError::NonFinite);
    Bad = Tetra; Bad.LocalToWorld.SetScale3D(FVector3f(-2,3,4)); Check(Bad,EError::None);
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner = nullptr;
        FMeshInput M = SeamFixture(Tetra);
        FMeshInput Inner = Tetra;
        for (FSourceVertex& V : Inner.Vertices) { V.Position = V.Position*.1f+FVector3f(.1f); }
        const uint32 Base = uint32(M.Vertices.Num());
        M.Vertices.Append(Inner.Vertices);
        for (const FSourceTriangle& T : Inner.Triangles) { M.Triangles.Add({T.A+Base,T.C+Base,T.B+Base,T.Material}); }
        Job.Begin(Budget,M,Settings,0,Owner); TestTrue(TEXT("disconnected oriented shells"),PumpTopology(Job,8192));
        TestEqual(TEXT("two shells"),Job.Topology().ShellCount,2);
        if (Job.Shells().Num() == 2)
        {
            TestTrue(TEXT("negative shell candidate, containment pending"),Job.Shells()[1].bNegativeOrientation &&
                Job.Shells()[1].bCavityCandidate && !Job.Shells()[1].bContainmentVerified);
            TestTrue(TEXT("signed volume outer minus inner"),FMath::Abs(Job.Topology().SignedVolumeMeters3-(1.0-.001)/6.0)<1.e-8);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceBudgetDeterminism,
    "Game.Runes.Physics.FullRoom.SourceBudgetDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomSourceBudgetDeterminism::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    const TSharedRef<RuneRoomSparseVoxel::FBudget> A = MakeShared<RuneRoomSparseVoxel::FBudget>();
    const TSharedRef<RuneRoomSparseVoxel::FBudget> B = MakeShared<RuneRoomSparseVoxel::FBudget>();
    FMeshInput Input; Input.Vertices = {{FVector3f(0,0,0)}, {FVector3f(4,0,0)}, {FVector3f(0,4,0)}, {FVector3f(0,0,4)}};
    Input.Triangles = {{0,2,1}, {0,1,3}, {0,3,2}, {1,2,3}};
    FVoxelSettings Settings; Settings.Dimensions = FIntVector(8,8,8);
    FSourceJob Small, Large; FSourceJob* Owner = nullptr;
    TestTrue(TEXT("small job begins"), Small.Begin(A, Input, Settings, 0, Owner).Error == EError::None);
    TestTrue(TEXT("large job begins"), Large.Begin(B, Input, Settings, 0, Owner).Error == EError::None);
    while (!Small.IsTopologyReady() && !Small.IsFailed()) { Small.Pump(1); }
    while (!Large.IsTopologyReady() && !Large.IsFailed()) { Large.Pump(8192); }
    TestTrue(TEXT("both deterministic jobs complete"), Small.IsTopologyReady() && Large.IsTopologyReady());
    TestTrue(TEXT("identity independent of pump size"), Small.Identity() == Large.Identity());
    TestTrue(TEXT("occupancy independent of pump size"), Small.Topology().SignedVolumeMeters3 == Large.Topology().SignedVolumeMeters3);
    FSourceJob Cancelled; TestTrue(TEXT("cancel fixture begins"), Cancelled.Begin(A, Input, Settings, 0, Owner).Error == EError::None);
    Cancelled.Pump(1); Cancelled.Cancel(); TestTrue(TEXT("cancel is terminal"), Cancelled.IsFailed());
    Small.Cancel(); Large.Cancel();
    TestEqual(TEXT("cancel releases voxel budget"), A->Used(RuneRoomSparseVoxel::EPool::Voxel), uint64(0));
    using namespace RuneRoomSparseVoxel;
    TArray<FInitialCell> Cells;
    for (int32 I = 0; I < 8193; ++I)
    {
        const int32 Flat = I == 8192 ? RuneRoomSparseVoxel::MaxCells - 1 : I;
        FInitialCell Entry;
        Entry.Coordinate = FIntVector(Flat % 64, (Flat / 64) % 64, Flat / 4096);
        Entry.Value.bOccupied = true; Entry.Value.Material = uint8(I % 13);
        Entry.Value.InteriorFaces = uint8(I % 64); Cells.Add(Entry);
    }
    FVoxelSettings LargeSettings; LargeSettings.Dimensions = FIntVector(64,64,128);
    LargeSettings.CellSize = FVector3f(.125f,.25f,.5f);
    FSource Reference;
    FSupportSums ReferenceSums;
    uint64 ReferenceBytes = 0;
    for (const int32 PumpSize : {1, 17, 8192})
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>();
        FSourceJob Job;
        TestTrue(TEXT("8193 classified source begins"), Job.BeginClassified(Budget, LargeSettings, 999, Cells).Error == EError::None);
        for (int32 Guard = 0; !Job.IsDone() && !Job.IsFailed() && Guard < 1000000; ++Guard)
        {
            TestFalse(TEXT("no partial snapshot"), Job.Snapshot().IsValid());
            Job.Pump(PumpSize);
            TestTrue(TEXT("summary elementary work within requested budget"), Job.Counters().PumpUnits <= PumpSize);
        }
        TestTrue(TEXT("large source ready"), Job.IsDone());
        if (!Job.IsDone()) { return false; }
        TestEqual(TEXT("occupied > edit cap"), Job.Support().OccupiedCells, int64(8193));
        TestEqual(TEXT("meter volume"), Job.Support().Volume, 8193.0 * .125 * .25 * .5);
        if (!Reference.IsValid())
        { Reference = Job.Snapshot(); ReferenceSums = Job.Support(); ReferenceBytes = Budget->Used(EPool::Voxel); }
        else
        {
            TestEqual(TEXT("snapshot bytes independent of pump"), Budget->Used(EPool::Voxel), ReferenceBytes);
            TestEqual(TEXT("volume independent of pump"), Job.Support().Volume, ReferenceSums.Volume);
            TestTrue(TEXT("COM and moment identical"), Job.Support().CenterOfMass() == ReferenceSums.CenterOfMass() &&
                Job.Support().FirstMoment == ReferenceSums.FirstMoment);
            for (const FInitialCell& Entry : Cells)
            {
                FCell ACell, BCell; FCellId AId, BId;
                Reference->Read(Entry.Coordinate, ACell); Job.Snapshot()->Read(Entry.Coordinate, BCell);
                Reference->Identity(Entry.Coordinate, AId); Job.Snapshot()->Identity(Entry.Coordinate, BId);
                TestTrue(TEXT("payload and stable IDs identical"), ACell.bOccupied == BCell.bOccupied &&
                    ACell.Material == BCell.Material && ACell.InteriorFaces == BCell.InteriorFaces &&
                    AId.Source == BId.Source && AId.Index == BId.Index);
            }
        }
        Job.Cancel();
        TestTrue(TEXT("cancel retains published source for rollback"), Job.Snapshot().IsValid());
        TestEqual(TEXT("cancel preserves committed snapshot charge"), Budget->Used(EPool::Voxel), ReferenceBytes);
    }
    Reference.Reset();
    for (int32 Fault = 0; Fault < 7; ++Fault)
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); Budget->FailReservationAfter(Fault);
        FSourceJob Job; Job.BeginClassified(Budget, LargeSettings, 999, Cells);
        for (int32 Guard = 0; !Job.IsDone() && !Job.IsFailed() && Guard < 100000; ++Guard) { Job.Pump(17); }
        TestTrue(TEXT("job faults at all seven reservations"), Job.IsFailed());
        TestFalse(TEXT("fault exposes no output"), Job.Snapshot().IsValid());
        TestEqual(TEXT("job failure baseline"), Budget->Used(EPool::Voxel), uint64(0));
    }
    for (const int32 Pumps : {0,1,2,130,5000})
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job;
        Job.BeginClassified(Budget, LargeSettings, 999, Cells);
        for (int32 N = 0; N < Pumps; ++N) { Job.Pump(1); }
        Job.Cancel();
        TestEqual(TEXT("job cancellation at partial stages baseline"), Budget->Used(EPool::Voxel), uint64(0));
    }
    for (int32 Fault = 0; Fault < 5; ++Fault)
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); Budget->FailReservationAfter(Fault);
        FSourceJob Job; FSourceJob* FaultOwner = nullptr;
        Job.Begin(Budget, Input, Settings, 0, FaultOwner);
        for (int32 Guard = 0; !Job.IsTopologyReady() && !Job.IsFailed() && Guard < 100000; ++Guard) { Job.Pump(17); }
        TestTrue(TEXT("mesh workspace and builder reservation failure"), Job.IsFailed());
        TestEqual(TEXT("mesh failure destroys arrays before releasing tokens"), Budget->Used(EPool::Voxel), uint64(0));
    }
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>();
        FSourceJob CmJob, MeterJob; FSourceJob* UnitOwner = nullptr;
        FMeshInput MeterInput = Input; MeterInput.Units = TEXT("m");
        for (FSourceVertex& V : MeterInput.Vertices) { V.Position *= .01f; }
        FVoxelSettings MeterSettings = Settings; MeterSettings.CellSize *= .01f;
        CmJob.Begin(Budget, Input, Settings, 0, UnitOwner);
        MeterJob.Begin(Budget, MeterInput, MeterSettings, 0, UnitOwner);
        for (int32 Guard = 0; (!CmJob.IsTopologyReady() || !MeterJob.IsTopologyReady()) && Guard < 1000000; ++Guard)
        {
            if (!CmJob.IsTopologyReady() && !CmJob.IsFailed()) { CmJob.Pump(17); }
            if (!MeterJob.IsTopologyReady() && !MeterJob.IsFailed()) { MeterJob.Pump(17); }
            if (CmJob.IsFailed() || MeterJob.IsFailed()) { break; }
        }
        TestTrue(TEXT("cm/m fixtures ready"), CmJob.IsTopologyReady() && MeterJob.IsTopologyReady());
        TestTrue(TEXT("cm/m volume conversion"), FMath::Abs(CmJob.Topology().SignedVolumeMeters3 - MeterJob.Topology().SignedVolumeMeters3) < 1.e-10);
        TestTrue(TEXT("cm/m COM conversion"), CmJob.Shells().Num() == 1 && MeterJob.Shells().Num() == 1 && (CmJob.Shells()[0].CenterOfMass() - MeterJob.Shells()[0].CenterOfMass()).Size() < 1.e-8);
        CmJob.Cancel(); MeterJob.Cancel();
        CmJob.BeginClassified(Budget, LargeSettings, 999, Cells);
        for (int32 Guard = 0; !CmJob.IsDone() && !CmJob.IsFailed() && Guard < 1000000; ++Guard) { CmJob.Pump(8192); }
        TestTrue(TEXT("replacement fixture published classified source"), CmJob.IsDone());
        const FSource Before = CmJob.Snapshot();
        const uint64 Baseline = Budget->Used(EPool::Voxel);
        Budget->FailReservationAfter(0);
        CmJob.BeginClassified(Budget, LargeSettings, 999, Cells);
        TestTrue(TEXT("failed replacement preserves previous committed output"), CmJob.Snapshot() == Before);
        TestEqual(TEXT("failed replacement baseline includes prior output"), Budget->Used(EPool::Voxel), Baseline);
    }
    {
        FMeshInput Seam = SeamFixture(TetraFixture());
        FSourceIdentity ReferenceIdentity; FTopologyAudit ReferenceTopology; int64 ReferenceWork = 0;
        for (const int32 Size : {1,17,8192})
        {
            const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job; FSourceJob* SeamOwner = nullptr;
            FVoxelSettings S; S.Dimensions = FIntVector(8,8,8);
            Job.Begin(Budget,Seam,S,7,SeamOwner);
            TestEqual(TEXT("Begin performs zero elementary input work"),Job.Counters().TotalUnits,int64(0));
            for (int32 Guard = 0; !Job.IsTopologyReady() && !Job.IsFailed() && Guard < 2000000; ++Guard)
            {
                Job.Pump(Size); TestTrue(TEXT("copy hash probe audit DFS within requested units"),Job.Counters().PumpUnits <= Size);
            }
            TestTrue(TEXT("seam topology ready"),Job.IsTopologyReady());
            if (Size == 1) { ReferenceIdentity = Job.Identity(); ReferenceTopology = Job.Topology(); ReferenceWork = Job.Counters().TotalUnits; }
            else
            {
                TestTrue(TEXT("complete identity deterministic"),Job.Identity() == ReferenceIdentity);
                TestEqual(TEXT("actual work independent of pump"),Job.Counters().TotalUnits,ReferenceWork);
                TestEqual(TEXT("signed shell moment deterministic"),Job.Topology().SignedVolumeMeters3,ReferenceTopology.SignedVolumeMeters3);
            }
            TestEqual(TEXT("duplicate seam weld count"),Job.Topology().WeldedVertices,4);
            TestTrue(TEXT("material IDs retained in input triangle order"),Job.PreparedTriangles()[0].Material == 3 && Job.PreparedTriangles()[3].Material == 9);
            Job.Cancel(); TestEqual(TEXT("all topology reservations released"),Budget->Used(EPool::Voxel),uint64(0));
        }
        for (const int32 Pumps : {0,1,17,500000,900000})
        {
            const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job; FSourceJob* SeamOwner = nullptr;
            Job.Begin(Budget,Seam,Settings,0,SeamOwner);
            for (int32 N=0; N<Pumps && !Job.IsTopologyReady() && !Job.IsFailed(); ++N) { Job.Pump(1); }
            Job.Cancel(); TestEqual(TEXT("cancel during preparation/weld/audit/DFS"),Budget->Used(EPool::Voxel),uint64(0));
        }
        FVoxelSettings Limited = Settings; Limited.MaxPreparationUnits = 17;
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job; FSourceJob* SeamOwner = nullptr;
        Job.Begin(Budget,Seam,Limited,0,SeamOwner); PumpTopology(Job,8192);
        TestTrue(TEXT("finite total work ceiling"),Job.Error().Error == EError::WorkLimit);
        TestEqual(TEXT("ceiling counts exactly permitted operations"),Job.Counters().TotalUnits,int64(17));
        FMeshInput TooMany = Seam; TooMany.Vertices.SetNum(MaxVertices+1);
        Job.Begin(Budget,TooMany,Settings,0,Owner); TestTrue(TEXT("vertex capacity"),Job.Error().Error == EError::Oversize);
        const TSharedRef<FBudget> Tight = MakeShared<FBudget>(1024);
        Job.Begin(Tight,Seam,Settings,0,Owner); TestTrue(TEXT("room byte capacity"),Job.Error().Error == EError::Budget);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceBvhContracts,
    "Game.Runes.Physics.FullRoom.SourceBvhContracts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
RuneRoomVoxelSource::FMeshInput BvhShellFixture(int32 ShellCount, bool CoincidentCenters, bool Skewed)
{
    using namespace RuneRoomVoxelSource;
    FMeshInput M; M.Units = TEXT("m");
    for (int32 I = 0; I < ShellCount; ++I)
    {
        FMeshInput T = TetraFixture();
        if (CoincidentCenters)
        { T.Vertices = {{FVector3f(1,1,1)},{FVector3f(-1,-1,1)},{FVector3f(-1,1,-1)},{FVector3f(1,-1,-1)}}; }
        const float Scale = CoincidentCenters ? (1.f + float(I) * .02f) : 1.f;
        const FVector3f Offset = CoincidentCenters ? FVector3f::ZeroVector :
            FVector3f(Skewed ? float(I*I)*3.f : float(I)*3.f,0,0);
        const uint32 Base = uint32(M.Vertices.Num());
        for (FSourceVertex V : T.Vertices) { V.Position = V.Position*Scale+Offset; M.Vertices.Add(V); }
        for (FSourceTriangle Tri : T.Triangles)
        { Tri.A += Base; Tri.B += Base; Tri.C += Base; Tri.Material = uint8(I%251); M.Triangles.Add(Tri); }
    }
    return M;
}
bool ExactRayHit(const FVector3d& O, const FVector3d& D, const FVector3d& A, const FVector3d& B, const FVector3d& C)
{
    const FVector3d E = B-A, F = C-A, H = FVector3d::CrossProduct(D,F);
    const double Det = E | H;
    if (FMath::Abs(Det) < 1.e-12) { return false; }
    const FVector3d S = O-A, Q = FVector3d::CrossProduct(S,E);
    const double U = (S | H)/Det, V = (D | Q)/Det, T = (F | Q)/Det;
    return U >= 0 && V >= 0 && U+V <= 1 && T >= 0;
}
}
namespace RuneRoomVoxelSource
{
struct FBvhMonotoneTestAccess
{
    static void ForceOld(FSourceJob& J, bool Old) { J.bForceOldBvhForTest=Old; }
    static int64 Work(const FSourceJob& J) { return J.BvhWork; }
    static int64 PhaseSum(const FSourceJob& J)
    { int64 Total=0; for (int64 Work : J.BvhPhaseWorkForTest) { Total+=Work; } return Total; }
    static int64 Phase(const FSourceJob& J, int32 P) { return J.BvhPhaseWorkForTest[P]; }
    static bool Certificate(const FSourceJob& J) { return J.BvhPhase==FSourceJob::EBvhPhase::Certificate; }
    static bool Merge(const FSourceJob& J) { return J.BvhPhase==FSourceJob::EBvhPhase::Compare; }
    static int32 Cursor(const FSourceJob& J) { return J.CertificateCursor; }
    static int32 End(const FSourceJob& J) { return J.CurrentTask.First+J.CurrentTask.Count; }
    static void Invert(FSourceJob& J) { Swap(J.TriangleOrder[0],J.TriangleOrder[1]); }
    static void FaultNext(FSourceJob& J) { J.BvhFaultAfterForTest=J.BvhWork; }
    static bool Reset(const FSourceJob& J)
    { return !J.CertificateCursor && !J.bForceOldBvhForTest && J.BvhFaultAfterForTest==-1 && !J.BvhSortCharge.GetBytes() && !J.BvhTempCharge.GetBytes(); }
    static void TestAllowance(FSourceJob& J) { J.DeclaredSettings.MaxPreparationUnits=64ll*1024*1024; }
};
}

bool FRuneRoomSourceBvhContracts::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    FVoxelSettings Settings; Settings.Dimensions = FIntVector(8,8,8);
    TestEqual(TEXT("hard node cap retained"),MaxBvhNodes,65535);
    TestEqual(TEXT("hard triangle cap retained"),MaxTriangles,32768);
    TestEqual(TEXT("hard vertex cap retained"),MaxVertices,98304);
    TArray<FMeshInput> Fixtures;
    Fixtures.Add(ConcaveFixture()); Fixtures.Add(BvhShellFixture(16,true,false));
    Fixtures.Add(BvhShellFixture(256,false,true)); Fixtures.Add(BvhShellFixture(MaxTriangles/4,false,false));
    for (int32 I=0; I<Fixtures.Last().Triangles.Num(); I+=4)
    { const FSourceTriangle T=Fixtures.Last().Triangles[I+2]; Fixtures.Last().Triangles[I+2]=Fixtures.Last().Triangles[I+1]; Fixtures.Last().Triangles[I+1]=Fixtures.Last().Triangles[I]; Fixtures.Last().Triangles[I]=T; }
    Fixtures.Add(BvhShellFixture(MaxTriangles/4,false,false));
    for (int32 FixtureIndex=0; FixtureIndex<Fixtures.Num(); ++FixtureIndex)
    {
        const FMeshInput& Input=Fixtures[FixtureIndex];
        const bool OriginalMax=FixtureIndex==Fixtures.Num()-1;
        TArray<FBvhNode> ReferenceNodes; TArray<int32> ReferenceOrder;
        TArray<int32> ReferenceAabb, ReferenceRay; TArray<uint64> ReferencePairs;
        int64 ReferenceUnits[2] = {-1,-1}, ReferenceQueryUnits[3] = {};
        for (int32 Old=1; Old>=0; --Old)
        for (const int32 Size : {1,17,8192})
        {
            const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner = nullptr;
            Job.Begin(Budget,Input,Settings,0,Owner);
            TestTrue(TEXT("fixture topology ready"),PumpTopology(Job,8192));
            TestTrue(TEXT("explicit geometry transition"),Job.BeginGeometryPreparation().Error == EError::None);
            TestEqual(TEXT("new preparation phase counters fresh zero"),FBvhMonotoneTestAccess::PhaseSum(Job),int64(0));
            FBvhMonotoneTestAccess::ForceOld(Job,Old!=0);
            if (Old) { FBvhMonotoneTestAccess::TestAllowance(Job); }
            const int64 BeforeBvh=Job.Counters().TotalUnits;
            const int64 Envelope=OriginalMax && !Old ? 8ll*1024*1024 : 64ll*1024*1024;
            for (int64 Guard=0; !Job.IsBvhReady() && !Job.IsFailed() && Guard<64000001 && Job.Counters().TotalUnits-BeforeBvh<Envelope; ++Guard)
            {
                const int32 Request=int32(FMath::Min<int64>(Size,Envelope-(Job.Counters().TotalUnits-BeforeBvh)));
                Job.Pump(Request);
                TestTrue(TEXT("every bounds/comparison/order move/node operation budgeted"),Job.Counters().PumpUnits<=Request);
            }
            if (OriginalMax && !Old) { TestTrue(TEXT("ORIGINAL max fixture ready under unchanged test envelope"),Job.IsBvhReady()); }
            TestEqual(TEXT("complete BVH phase sum equals charged work"),FBvhMonotoneTestAccess::PhaseSum(Job),FBvhMonotoneTestAccess::Work(Job));
            TestTrue(TEXT("bounded iterative BVH ready"),Job.IsBvhReady());
            if (!Job.IsBvhReady()) { return false; }
            TestFalse(TEXT("BVH ready is not final voxel ready"),Job.IsDone());
            TestFalse(TEXT("no premature snapshot"),Job.Snapshot().IsValid());
            TestFalse(TEXT("intersection remains uncertified"),Job.Topology().bGeometryIntersectionVerified);
            for (const FShellAudit& Shell : Job.Shells()) { TestFalse(TEXT("containment remains uncertified"),Shell.bContainmentVerified); }
            TestTrue(TEXT("node cap"),Job.BvhNodes().Num()<=MaxBvhNodes);
            for (const FBvhNode& Node : Job.BvhNodes())
            {
                if (Node.Count)
                {
                    TestTrue(TEXT("leaf at most eight"),Node.Count<=8);
                    for (int32 I=Node.First; I<Node.First+Node.Count; ++I)
                    {
                        const FSourceTriangle& T=Job.PreparedTriangles()[Job.BvhOrder()[I]];
                        for (const uint32 V : {T.A,T.B,T.C})
                        {
                            const FVector3f P=Job.PreparedVerticesMeters()[V];
                            TestTrue(TEXT("exact welded meter vertex within conservative leaf bounds"),
                                P.X>=Node.Bounds.Min.X && P.X<=Node.Bounds.Max.X &&
                                P.Y>=Node.Bounds.Min.Y && P.Y<=Node.Bounds.Max.Y &&
                                P.Z>=Node.Bounds.Min.Z && P.Z<=Node.Bounds.Max.Z);
                        }
                    }
                }
                else
                {
                    for (const int32 Child : {Node.Left,Node.Right})
                    {
                        TestTrue(TEXT("valid child"),Job.BvhNodes().IsValidIndex(Child));
                        if (!Job.BvhNodes().IsValidIndex(Child)) { return false; }
                        const FBox3f& B=Job.BvhNodes()[Child].Bounds;
                        TestTrue(TEXT("parent bounds include children"),
                            B.Min.X>=Node.Bounds.Min.X && B.Max.X<=Node.Bounds.Max.X &&
                            B.Min.Y>=Node.Bounds.Min.Y && B.Max.Y<=Node.Bounds.Max.Y &&
                            B.Min.Z>=Node.Bounds.Min.Z && B.Max.Z<=Node.Bounds.Max.Z);
                    }
                }
            }
            if (ReferenceUnits[Old]<0) { ReferenceUnits[Old]=Job.Counters().TotalUnits; }
            TestEqual(TEXT("per-mode elementary build work pump parity"),Job.Counters().TotalUnits,ReferenceUnits[Old]);
            if (Old && Size==1) { ReferenceNodes=Job.BvhNodes(); ReferenceOrder=Job.BvhOrder(); }
            else
            {

                TestTrue(TEXT("identical triangle order"),Job.BvhOrder()==ReferenceOrder);
                TestEqual(TEXT("identical node count"),Job.BvhNodes().Num(),ReferenceNodes.Num());
                for (int32 I=0; I<FMath::Min(Job.BvhNodes().Num(),ReferenceNodes.Num()); ++I)
                {
                    const FBvhNode& A=Job.BvhNodes()[I]; const FBvhNode& B=ReferenceNodes[I];
                    TestTrue(TEXT("identical node bounds/order/children"),A.Bounds.Min==B.Bounds.Min && A.Bounds.Max==B.Bounds.Max &&
                        A.First==B.First && A.Count==B.Count && A.Left==B.Left && A.Right==B.Right);
                }
            }
            if (Input.Triangles.Num()==MaxTriangles)
            {
                const int64 Work=FBvhMonotoneTestAccess::Work(Job);
                TestEqual(TEXT("native power of two oracle total"),Work,Old ? int64(12980207) : OriginalMax ? int64(2514957) : int64(974846));
                TestEqual(TEXT("native adjacent comparison oracle"),FBvhMonotoneTestAccess::Phase(Job,3),Old ? int64(0) : OriginalMax ? int64(356356) : int64(389121));
                if (!Old && !OriginalMax) { for (int32 P=4; P<=7; ++P) { TestEqual(TEXT("monotone skips every merge record"),FBvhMonotoneTestAccess::Phase(Job,P),int64(0)); } }
                AddInfo(FString::Printf(TEXT("BVH_NATIVE original=%d old=%d size=%d work=%lld total_delta=%lld phases=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"),OriginalMax,Old,Size,Work,Job.Counters().TotalUnits-BeforeBvh,
                    FBvhMonotoneTestAccess::Phase(Job,0),FBvhMonotoneTestAccess::Phase(Job,1),FBvhMonotoneTestAccess::Phase(Job,2),FBvhMonotoneTestAccess::Phase(Job,3),FBvhMonotoneTestAccess::Phase(Job,4),FBvhMonotoneTestAccess::Phase(Job,5),FBvhMonotoneTestAccess::Phase(Job,6),FBvhMonotoneTestAccess::Phase(Job,7),FBvhMonotoneTestAccess::Phase(Job,8)));
            }
            if (Input.Triangles.Num()==64)
            {
                for (int32 I=0; I<Job.BvhOrder().Num(); ++I)
                { TestEqual(TEXT("coincident bounds centers tie-break original triangle index"),Job.BvhOrder()[I],I); }
            }
            const FBox3f Box(FVector3f(-.3f),FVector3f(.4f));
            const FVector3d RayOrigin(-5,.1,.1), RayDirection(1,0,0);
            TArray<int32> Aabb, Ray; TArray<uint64> Pairs;
            for (int32 Kind=0; Kind<3; ++Kind)
            {
                const uint64 Baseline=Budget->Used(EPool::Voxel);
                RuneRoomVoxelSource::FResult Start = Kind==0 ? Job.BeginAabbQuery(Box) : (Kind==1 ? Job.BeginRayQuery(RayOrigin,RayDirection) : Job.BeginNodePairQuery());
                TestTrue(TEXT("query begins"),Start.Error==EError::None);
                int64 Work=0;
                for (int32 Guard=0; !Job.IsQueryDone() && Guard<64000001; ++Guard)
                {
                    FQueryCandidate C; bool Has=false; int32 Used=0;
                    const RuneRoomVoxelSource::FResult Result=Job.PumpQuery(Size,Used,C,Has); Work+=Used;
                    TestTrue(TEXT("node visit/primitive candidate <= requested query work"),Used<=Size && Result.Error==EError::None);
                    if (Result.Error!=EError::None) { return false; }
                    if (Has)
                    {
                        if (Kind==0) { Aabb.Add(C.Triangle); }
                        else if (Kind==1) { Ray.Add(C.Triangle); }
                        else { Pairs.Add((uint64(uint32(C.Triangle))<<32)|uint32(C.OtherTriangle)); }
                    }
                }
                TestTrue(TEXT("query terminates"),Job.IsQueryDone());
                if (Old && Size==1) { ReferenceQueryUnits[Kind]=Work; }
                else { TestEqual(TEXT("query work independent of pump size"),Work,ReferenceQueryUnits[Kind]); }
                Job.CancelQuery(); TestEqual(TEXT("query cancel frees cursor token"),Budget->Used(EPool::Voxel),Baseline);
            }
            if (Old && Size==1) { ReferenceAabb=Aabb; ReferenceRay=Ray; ReferencePairs=Pairs; }
            else { TestTrue(TEXT("identical candidates at every pump size"),Aabb==ReferenceAabb && Ray==ReferenceRay && Pairs==ReferencePairs); }
            TArray<FBox3f> ExactBounds;
            for (int32 I=0; I<Job.PreparedTriangles().Num(); ++I)
            {
                const FSourceTriangle& T=Job.PreparedTriangles()[I];
                const FVector3f A=Job.PreparedVerticesMeters()[T.A], B=Job.PreparedVerticesMeters()[T.B], C=Job.PreparedVerticesMeters()[T.C];
                FBox3f Bounds(EForceInit::ForceInit); Bounds+=A; Bounds+=B; Bounds+=C; ExactBounds.Add(Bounds);
                if (Bounds.Intersect(Box)) { TestTrue(TEXT("brute AABB primitive superset"),Aabb.Contains(I)); }
                if (ExactRayHit(RayOrigin,RayDirection,FVector3d(A),FVector3d(B),FVector3d(C)))
                { TestTrue(TEXT("brute exact ray triangle superset"),Ray.Contains(I)); }
            }
            if (Input.Triangles.Num()<=64)
            {
                for (int32 A=0; A<ExactBounds.Num(); ++A) { for (int32 B=A+1; B<ExactBounds.Num(); ++B)
                { if (ExactBounds[A].Intersect(ExactBounds[B])) { TestTrue(TEXT("brute primitive-pair superset"),Pairs.Contains((uint64(uint32(A))<<32)|uint32(B))); } } }
            }
            Job.Cancel(); TestEqual(TEXT("BVH/cursor/topology all released"),Budget->Used(EPool::Voxel),uint64(0));
        }
    }
    FMeshInput Input=BvhShellFixture(16,true,false);
    for (int32 Fault=0; Fault<3; ++Fault)
    {
        const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
        Job.Begin(Budget,Input,Settings,0,Owner); PumpTopology(Job,8192); Budget->FailReservationAfter(Fault);
        Job.BeginGeometryPreparation(); TestTrue(TEXT("lazy node/temp fault terminal"),Job.IsFailed());
        TestEqual(TEXT("fault no retained reservation"),Budget->Used(EPool::Voxel),uint64(0));
    }
    for (const int32 Stop : {0,1,17,1000})
    {
        const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
        Job.Begin(Budget,Input,Settings,0,Owner); PumpTopology(Job,8192); Job.BeginGeometryPreparation();
        for (int32 I=0; I<Stop && !Job.IsBvhReady() && !Job.IsFailed(); ++I) { Job.Pump(1); }
        Job.Cancel(); TestEqual(TEXT("partial bound/sort/task cancel cleanup"),Budget->Used(EPool::Voxel),uint64(0));
    }
    for (const int32 Limit : {1,MaxBvhNodes+1})
    {
        const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
        Job.Begin(Budget,Input,Settings,0,Owner); PumpTopology(Job,8192); Job.BeginGeometryPreparation(64ll*1024*1024,Limit);
        for (int32 Guard=0; !Job.IsFailed() && !Job.IsBvhReady() && Guard<100000; ++Guard) { Job.Pump(17); }
        TestTrue(TEXT("node ceiling rejects explicitly"),Job.Error().Error==EError::Capacity);
        TestEqual(TEXT("node overflow cleanup"),Budget->Used(EPool::Voxel),uint64(0));
    }
    {
        const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
        Job.Begin(Budget,Input,Settings,0,Owner); PumpTopology(Job,8192); Job.BeginGeometryPreparation(17);
        const int64 Before=Job.Counters().TotalUnits; Job.Pump(8192);
        TestTrue(TEXT("BVH work ceiling"),Job.Error().Error==EError::WorkLimit);
        TestEqual(TEXT("exact ceiling operations"),Job.Counters().TotalUnits-Before,int64(17));
        TestEqual(TEXT("ceiling cleanup"),Budget->Used(EPool::Voxel),uint64(0));
    }
    {
        const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
        TArray<FInitialCell> Cells; FInitialCell C; C.Coordinate=FIntVector::ZeroValue; C.Value.bOccupied=true; Cells.Add(C);
        Job.BeginClassified(Budget,Settings,123,Cells);
        for (int32 Guard=0; !Job.IsDone() && !Job.IsFailed() && Guard<10000; ++Guard) { Job.Pump(8192); }
        const FSource Previous=Job.Snapshot(); const uint64 Baseline=Budget->Used(EPool::Voxel);
        TestTrue(TEXT("rollback sentinel published"),Previous.IsValid());
        Job.Begin(Budget,Input,Settings,0,Owner); PumpTopology(Job,8192); Budget->FailReservationAfter(0);
        Job.BeginGeometryPreparation(); TestTrue(TEXT("BVH failure preserves previous output"),Job.Snapshot()==Previous);
        TestEqual(TEXT("rollback keeps only previous charged output"),Budget->Used(EPool::Voxel),Baseline);
    }
    {
        const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
        Job.Begin(Budget,Input,Settings,0,Owner); PumpTopology(Job,8192); Job.BeginGeometryPreparation();
        for (int32 Guard=0; !Job.IsBvhReady() && !Job.IsFailed() && Guard<100000; ++Guard) { Job.Pump(8192); }
        TestTrue(TEXT("query failure fixture BVH ready"),Job.IsBvhReady());
        const uint64 Baseline=Budget->Used(EPool::Voxel); Budget->FailReservationAfter(0);
        TestTrue(TEXT("cursor reservation fault"),Job.BeginNodePairQuery().Error==EError::Budget);
        TestEqual(TEXT("cursor fault retains only owner BVH"),Budget->Used(EPool::Voxel),Baseline);
        Budget->FailReservationAfter(INDEX_NONE); Job.BeginNodePairQuery(1);
        FQueryCandidate Candidate; bool Has=false; int32 Used=0;
        TestTrue(TEXT("query finite ceiling"),Job.PumpQuery(8192,Used,Candidate,Has).Error==EError::WorkLimit);
        TestEqual(TEXT("query counts ceiling exactly"),Used,1);
        TestEqual(TEXT("query overflow releases cursor"),Budget->Used(EPool::Voxel),Baseline);
        Job.BeginRayQuery(FVector3d(-5,.1,.1),FVector3d(1,0,0)); Job.PumpQuery(1,Used,Candidate,Has);
        Job.Cancel(); TestEqual(TEXT("cancel with active borrowed owner query"),Budget->Used(EPool::Voxel),uint64(0));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceBvhMonotoneGates,
    "Game.Runes.Physics.FullRoom.SourceBvhMonotoneGates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceBvhMonotoneGates::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    FVoxelSettings Settings; Settings.Dimensions=FIntVector(8);
    FMeshInput Input=BvhShellFixture(4,true,false);
    auto Start=[this,&Input,&Settings](FSourceJob& J,const TSharedRef<FBudget>& B,bool Old,bool Invert)
    {
        FSourceJob* Owner=nullptr;
        TestEqual(TEXT("BVH gate begin"),J.Begin(B,Input,Settings,0,Owner).Error,EError::None);
        if (!PumpTopology(J,8192)) { AddError(TEXT("BVH gate topology")); return false; }
        if (J.BeginGeometryPreparation().Error!=EError::None) { AddError(TEXT("BVH gate geometry")); return false; }
        TestEqual(TEXT("gate preparation phase counters fresh zero"),FBvhMonotoneTestAccess::PhaseSum(J),int64(0));
        FBvhMonotoneTestAccess::ForceOld(J,Old);
        if (Invert) { FBvhMonotoneTestAccess::Invert(J); }
        return true;
    };
    auto Finish=[this](FSourceJob& J,int32 Size)
    {
        bool Bounded=true;
        for (int32 G=0; !J.IsBvhReady() && !J.IsFailed() && G<200000; ++G)
        { J.Pump(Size); Bounded &= J.Counters().PumpUnits<=Size; }
        TestTrue(TEXT("gate pump bounds"),Bounded);
        TestEqual(TEXT("gate phase sum equals charged work"),FBvhMonotoneTestAccess::PhaseSum(J),FBvhMonotoneTestAccess::Work(J));
        return J.IsBvhReady();
    };
    TArray<FBvhNode> Nodes; TArray<int32> Order;
    TArray<uint64> QueryReference[3]; int64 QueryWorkReference[3]={};
    int64 Required[2][2]={};
    for (int32 Inverted=0; Inverted<2; ++Inverted)
    for (int32 Old=1; Old>=0; --Old)
    for (int32 Size : {1,17,8192})
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if (!Start(J,B,Old!=0,Inverted!=0)) { return false; }
        if (!Old && Inverted)
        {
            for (int32 G=0; G<10000 && !FBvhMonotoneTestAccess::Certificate(J) && !J.IsFailed() && !J.IsBvhReady(); ++G) { J.Pump(1); }
            TestTrue(TEXT("bounded first inversion certificate reached"),FBvhMonotoneTestAccess::Certificate(J));
            if (!FBvhMonotoneTestAccess::Certificate(J)) { J.Cancel(); return false; }
            const TArray<int32> Before=J.BvhOrder(); const int64 W=FBvhMonotoneTestAccess::Work(J);
            J.Pump(1);
            TestEqual(TEXT("first inversion charged once"),FBvhMonotoneTestAccess::Work(J)-W,int64(1));
            TestEqual(TEXT("failed adjacent record counted"),FBvhMonotoneTestAccess::Phase(J,3),int64(1));
            TestTrue(TEXT("failed certificate leaves order untouched"),J.BvhOrder()==Before);
            TestFalse(TEXT("first inversion exits certificate"),FBvhMonotoneTestAccess::Certificate(J));
        }
        TestTrue(TEXT("gate fixture ready"),Finish(J,Size));
        if (!J.IsBvhReady()) { return false; }
        if (Old && Size==1) { Nodes=J.BvhNodes(); Order=J.BvhOrder(); }
        TestTrue(TEXT("inversion/tie full order parity"),Order==J.BvhOrder());
        TestEqual(TEXT("inversion/tie node count parity"),Nodes.Num(),J.BvhNodes().Num());
        for (int32 I=0; I<Nodes.Num(); ++I)
        {
            const FBvhNode& A=Nodes[I]; const FBvhNode& C=J.BvhNodes()[I];
            TestTrue(TEXT("inversion/tie node exact parity"),A.Bounds.Min==C.Bounds.Min && A.Bounds.Max==C.Bounds.Max && A.First==C.First && A.Count==C.Count && A.Left==C.Left && A.Right==C.Right);
        }
        for (int32 I=0; I<Order.Num(); ++I) { TestEqual(TEXT("equal centroid canonical index order"),Order[I],I); }
        for (int32 Kind=0; Kind<3; ++Kind)
        {
            const RuneRoomVoxelSource::FResult R=Kind==0 ? J.BeginAabbQuery(FBox3f(FVector3f(-2),FVector3f(2))) :
                Kind==1 ? J.BeginRayQuery(FVector3d(-5,.1,.1),FVector3d(1,0,0)) : J.BeginNodePairQuery();
            TestEqual(TEXT("inversion query begins"),R.Error,EError::None);
            TArray<uint64> Actual; int64 Work=0;
            for (int32 G=0; !J.IsQueryDone() && G<200000; ++G)
            {
                FQueryCandidate C; bool Has=false; int32 Used=0;
                const RuneRoomVoxelSource::FResult Q=J.PumpQuery(Size,Used,C,Has); Work+=Used;
                TestTrue(TEXT("inversion query pump bound"),Used<=Size && Q.Error==EError::None);
                if (Has) { Actual.Add((uint64(uint32(C.Triangle))<<32)|uint32(C.OtherTriangle)); }
            }
            TestTrue(TEXT("inversion query done"),J.IsQueryDone()); J.CancelQuery();
            if (Old && Size==1) { QueryReference[Kind]=Actual; QueryWorkReference[Kind]=Work; }
            TestTrue(TEXT("inversion full candidate sequence parity"),Actual==QueryReference[Kind]);
            TestEqual(TEXT("inversion query work parity"),Work,QueryWorkReference[Kind]);
        }
        if (Size==1) { Required[Inverted][Old]=FBvhMonotoneTestAccess::Work(J); }
        TestEqual(TEXT("gate work pump parity"),FBvhMonotoneTestAccess::Work(J),Required[Inverted][Old]);
        J.Cancel(); TestTrue(TEXT("cancel clears certificate controls"),FBvhMonotoneTestAccess::Reset(J));
        TestEqual(TEXT("gate release"),B->Used(EPool::Voxel),uint64(0));
    }
    for (int32 Inverted=0; Inverted<2; ++Inverted)
    for (int32 Old=0; Old<2; ++Old)
    for (int32 Size : {1,17,8192})
    for (int32 Below=0; Below<2; ++Below)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if (!Start(J,B,Old!=0,Inverted!=0)) { return false; }
        J.Cancel();
        FSourceJob* Owner=nullptr; J.Begin(B,Input,Settings,0,Owner); PumpTopology(J,8192);
        J.BeginGeometryPreparation(Required[Inverted][Old]-Below);
        FBvhMonotoneTestAccess::ForceOld(J,Old!=0); if (Inverted) { FBvhMonotoneTestAccess::Invert(J); }
        const bool Ready=Finish(J,Size);
        TestEqual(TEXT("exact BVH work boundary"),FBvhMonotoneTestAccess::Work(J),Required[Inverted][Old]-Below);
        TestTrue(TEXT("one below fails, exact succeeds"),Below ? J.Error().Error==EError::WorkLimit : Ready);
        if (Below) { TestEqual(TEXT("work limit cleanup"),B->Used(EPool::Voxel),uint64(0)); }
        J.Cancel();
    }
    for (int32 Mode=0; Mode<3; ++Mode)
    for (int32 Size : {1,17,8192})
    for (int32 Position : {0,1,7,14})
    for (int32 Fault=0; Fault<2; ++Fault)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        const bool Old=Mode==1, Merge=Mode!=0;
        if (!Start(J,B,Old,Merge)) { return false; }
        for (int32 G=0; G<10000 && !(Merge ? FBvhMonotoneTestAccess::Merge(J) : FBvhMonotoneTestAccess::Certificate(J)); ++G) { J.Pump(1); }
        TestTrue(TEXT("target certificate or old merge reached"),Merge ? FBvhMonotoneTestAccess::Merge(J) : FBvhMonotoneTestAccess::Certificate(J));
        for (int32 I=0; I<Position; ++I) { J.Pump(1); }
        if (!Merge) { TestEqual(TEXT("resume adjacent cursor exact"),FBvhMonotoneTestAccess::Cursor(J),1+Position); }
        if (Fault) { FBvhMonotoneTestAccess::FaultNext(J); J.Pump(Size); }
        else { J.Cancel(); }
        TestEqual(TEXT("interrupted phase sum equals retained work evidence"),FBvhMonotoneTestAccess::PhaseSum(J),FBvhMonotoneTestAccess::Work(J));
        TestEqual(TEXT("injected fault/cancel terminal"),J.Error().Error,Fault ? EError::Fault : EError::Cancelled);
        TestFalse(TEXT("interruption cannot publish BVH"),J.IsBvhReady());
        TestTrue(TEXT("interruption clears new state and reservations"),FBvhMonotoneTestAccess::Reset(J));
        TestEqual(TEXT("interruption zero budget"),B->Used(EPool::Voxel),uint64(0));
        AddInfo(FString::Printf(TEXT("BVH_INTERRUPTION mode=%d size=%d position=%d fault=%d error=%d work=%lld"),Mode,Size,Position,Fault,int32(J.Error().Error),FBvhMonotoneTestAccess::Work(J)));
        if (!Start(J,B,false,false)) { return false; }
        TestEqual(TEXT("rebegin failure cleared"),J.Error().Error,EError::None);
        TestTrue(TEXT("rebegin after interruption ready"),Finish(J,Size));
        TestEqual(TEXT("rebegin counter reset"),FBvhMonotoneTestAccess::Work(J),Required[0][0]);
        J.Cancel(); TestEqual(TEXT("rebegin zero budget"),B->Used(EPool::Voxel),uint64(0));
    }
    for (int32 Size : {1,17,8192})
    for (int32 Record=0; Record<15; ++Record)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if (!Start(J,B,false,false)) { return false; }
        for (int32 G=0; G<10000 && !FBvhMonotoneTestAccess::Certificate(J) && !J.IsFailed() && !J.IsBvhReady(); ++G) { J.Pump(1); }
        TestTrue(TEXT("bounded fault certificate reached"),FBvhMonotoneTestAccess::Certificate(J));
        if (!FBvhMonotoneTestAccess::Certificate(J)) { J.Cancel(); return false; }
        for (int32 I=0; I<Record; ++I) { J.Pump(1); }
        FBvhMonotoneTestAccess::FaultNext(J); J.Pump(Size);
        TestEqual(TEXT("fault phase sum equals retained work evidence"),FBvhMonotoneTestAccess::PhaseSum(J),FBvhMonotoneTestAccess::Work(J));
        TestEqual(TEXT("every adjacent record deterministic fault"),J.Error().Error,EError::Fault);
        TestEqual(TEXT("adjacent fault cleanup"),B->Used(EPool::Voxel),uint64(0));
        if (!Start(J,B,false,false)) { return false; }
        TestTrue(TEXT("each fault clean rebegin"),Finish(J,Size)); J.Cancel();
    }
    for (int32 Old=0; Old<2; ++Old)
    for (int32 Size : {1,17,8192})
    for (int32 Reservation=0; Reservation<3; ++Reservation)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        J.Begin(B,Input,Settings,0,Owner); PumpTopology(J,8192); B->FailReservationAfter(Reservation);
        TestEqual(TEXT("each BVH reservation fails identically"),J.BeginGeometryPreparation().Error,EError::Budget);
        TestEqual(TEXT("reservation zero budget"),B->Used(EPool::Voxel),uint64(0));
        B->FailReservationAfter(INDEX_NONE);
        if (!Start(J,B,Old!=0,false)) { return false; }
        TestTrue(TEXT("reservation clean rebegin"),Finish(J,Size)); J.Cancel();
    }
    {
        Input=BvhShellFixture(MaxTriangles/4,false,false);
        auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        J.Begin(B,Input,Settings,0,Owner); TestTrue(TEXT("max original envelope topology"),PumpTopology(J,8192));
        J.BeginGeometryPreparation(); FBvhMonotoneTestAccess::ForceOld(J,true);
        int64 Charged=0;
        while (Charged<8ll*1024*1024 && !J.IsBvhReady() && !J.IsFailed())
        { J.Pump(int32(FMath::Min<int64>(8192,8ll*1024*1024-Charged))); Charged+=J.Counters().PumpUnits; }
        TestEqual(TEXT("old original test envelope exhausted exactly"),Charged,int64(8ll*1024*1024));
        TestFalse(TEXT("old original envelope cannot establish readiness"),J.IsBvhReady());
        TestEqual(TEXT("test envelope exhaustion is not production WorkLimit"),J.Error().Error,EError::None);
        J.Cancel(); TestEqual(TEXT("old original envelope cleanup"),B->Used(EPool::Voxel),uint64(0));
        for (int32 Size : {1,17,8192})
        {
            J.Begin(B,Input,Settings,0,Owner); PumpTopology(J,8192);
            J.BeginGeometryPreparation(8ll*1024*1024); FBvhMonotoneTestAccess::ForceOld(J,true);
            for (int64 Calls=0; Calls<8ll*1024*1024+2 && !J.IsBvhReady() && !J.IsFailed(); ++Calls) { J.Pump(Size); }
            TestEqual(TEXT("old path explicit original guard work limit"),J.Error().Error,EError::WorkLimit);
            TestEqual(TEXT("old path original guard exact charge"),FBvhMonotoneTestAccess::Work(J),int64(8ll*1024*1024));
            TestEqual(TEXT("old path original guard cleanup"),B->Used(EPool::Voxel),uint64(0));
        }
    }
    for (int32 Original=0; Original<2; ++Original)
    for (int32 Old=0; Old<2; ++Old)
    for (int32 Size : {1,17,8192})
    for (int32 Below=0; Below<2; ++Below)
    {
        Input=BvhShellFixture(MaxTriangles/4,false,false);
        if (!Original)
        {
            for (int32 I=0; I<Input.Triangles.Num(); I+=4)
            { const FSourceTriangle T=Input.Triangles[I+2]; Input.Triangles[I+2]=Input.Triangles[I+1]; Input.Triangles[I+1]=Input.Triangles[I]; Input.Triangles[I]=T; }
        }
        const int64 RequiredMax=Old ? 12980207 : Original ? 2514957 : 974846;
        auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        J.Begin(B,Input,Settings,0,Owner);
        if (!PumpTopology(J,8192)) { AddError(TEXT("maximum boundary topology")); return false; }
        TestEqual(TEXT("maximum boundary admission"),J.BeginGeometryPreparation(RequiredMax-Below).Error,EError::None);
        TestEqual(TEXT("maximum fresh zero phase counters"),FBvhMonotoneTestAccess::PhaseSum(J),int64(0));
        FBvhMonotoneTestAccess::ForceOld(J,Old!=0);
        bool Bounded=true;
        for (int64 Calls=0; Calls<RequiredMax+2 && !J.IsBvhReady() && !J.IsFailed(); ++Calls)
        { J.Pump(Size); Bounded &= J.Counters().PumpUnits<=Size; }
        TestTrue(TEXT("maximum boundary pump bound"),Bounded);
        TestTrue(TEXT("maximum exact succeeds, one below fails"),Below ? J.Error().Error==EError::WorkLimit : J.IsBvhReady());
        TestEqual(TEXT("maximum oracle boundary exact work"),FBvhMonotoneTestAccess::Work(J),RequiredMax-Below);
        TestEqual(TEXT("maximum boundary phase sum"),FBvhMonotoneTestAccess::PhaseSum(J),FBvhMonotoneTestAccess::Work(J));
        if (Below) { TestEqual(TEXT("maximum limit cleanup"),B->Used(EPool::Voxel),uint64(0)); }
        AddInfo(FString::Printf(TEXT("BVH_MAX_BOUNDARY original=%d old=%d size=%d below=%d error=%d work=%lld"),Original,Old,Size,Below,int32(J.Error().Error),FBvhMonotoneTestAccess::Work(J)));
        J.Cancel(); TestEqual(TEXT("maximum boundary final cleanup"),B->Used(EPool::Voxel),uint64(0));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceIntersectionScreen,
    "Game.Runes.Physics.FullRoom.SourceIntersectionScreen",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomSourceIntersectionScreen::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    FVoxelSettings Settings; Settings.Dimensions = FIntVector(8,8,8);
    auto Prepare = [this,&Settings](FSourceJob& Job, const TSharedRef<FBudget>& Budget, const FMeshInput& Input)
    {
        FSourceJob* Owner = nullptr;
        TestTrue(TEXT("screen mesh begin"),Job.Begin(Budget,Input,Settings,0,Owner).Error == EError::None);
        TestTrue(TEXT("screen topology ready"),PumpTopology(Job,8192));
        TestTrue(TEXT("screen BVH begin"),Job.BeginGeometryPreparation().Error == EError::None);
        for (int32 Guard=0; !Job.IsBvhReady() && !Job.IsFailed() && Guard<2000000; ++Guard) { Job.Pump(8192); }
        return Job.IsBvhReady();
    };
    auto Combine = [](const FVector3f& Offset)
    {
        FMeshInput M = TetraFixture(), N = TetraFixture();
        for (FSourceVertex& V : N.Vertices) { V.Position += Offset; }
        const uint32 Base = uint32(M.Vertices.Num()); M.Vertices.Append(N.Vertices);
        for (const FSourceTriangle& T : N.Triangles) { M.Triangles.Add({T.A+Base,T.B+Base,T.C+Base,T.Material}); }
        return M;
    };
    int64 ReferenceWork = -1, ReferenceTests = -1;
    for (const int32 Size : {1,17,8192})
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job;
        const FMeshInput Input = TetraFixture();
        if (!Prepare(Job,Budget,Input)) { return false; }
        TestTrue(TEXT("explicit screen begin"),Job.BeginIntersectionCertification().Error == EError::None);
        for (int32 Guard=0; !Job.IsIntersectionCertified() && !Job.IsFailed() && Guard<64000001; ++Guard)
        {
            TestFalse(TEXT("never geometry certified during screen"),Job.Topology().bGeometryIntersectionVerified);
            const RuneRoomVoxelSource::FResult R = Job.Pump(Size);
            TestTrue(TEXT("partial result inspected"),R.Error == EError::None);
            TestTrue(TEXT("screen pump bounded"),Job.Counters().PumpUnits <= Size);
        }
        TestTrue(TEXT("tetra exhaustive scheduler certificate"),Job.IsIntersectionCertified());
        TestEqual(TEXT("tetra scheduler no error"),Job.Error().Error,EError::None);
        TestFalse(TEXT("screened is not final Ready"),Job.IsDone());
        TestTrue(TEXT("completed exhaustive geometry certificate"),Job.Topology().bGeometryIntersectionVerified);
        TestFalse(TEXT("screened is not voxel publication"),Job.Snapshot().IsValid());
        for (const FShellAudit& Shell : Job.Shells()) { TestFalse(TEXT("containment never fabricated"),Shell.bContainmentVerified); }
        TestEqual(TEXT("all tetra unique pairs consumed"),Job.Counters().IntersectionCandidates,int64(6));
        if (ReferenceWork < 0) { ReferenceWork = Job.Counters().IntersectionWork; ReferenceTests = Job.Counters().TriangleTests; }
        else
        {
            TestEqual(TEXT("screen work independent of pump"),Job.Counters().IntersectionWork,ReferenceWork);
            TestEqual(TEXT("screen primitive records independent of pump"),Job.Counters().TriangleTests,ReferenceTests);
        }
        const int64 Before = Job.Counters().TotalUnits; Job.Pump(Size);
        TestEqual(TEXT("stable intersection-certified boundary"),Job.Counters().TotalUnits,Before);
        Job.Cancel(); TestEqual(TEXT("screen cancel releases budget"),Budget->Used(EPool::Voxel),uint64(0));
    }
    for (const int32 Size : {1,17,8192})
    {
        for (const FVector3f Offset : {FVector3f(3,0,0),FVector3f(.25f,.25f,.25f),FVector3f(1,0,0)})
        {
            const FMeshInput Input = Combine(Offset);
            const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job;
            if (!Prepare(Job,Budget,Input)) { return false; }
            Job.BeginIntersectionCertification();
            for (int32 Guard=0; !Job.IsIntersectionCertified() && !Job.IsFailed() && Guard<64000001; ++Guard) { Job.Pump(Size); }
            if (Offset.X == 3) { TestTrue(TEXT("disjoint solids certified"),Job.IsIntersectionCertified()); }
            else { TestEqual(TEXT("interpenetration/touch rejected"),Job.Error().Error,EError::SelfIntersection); }
            TestEqual(TEXT("geometry flag follows exhaustive result"),Job.Topology().bGeometryIntersectionVerified,Offset.X == 3);
        }
    }
    for (const int32 Mode : {0,1,2,3,4})
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FSourceJob Job;
        TArray<FInitialCell> Cells; FInitialCell C; C.Coordinate = FIntVector::ZeroValue; C.Value.bOccupied = true; Cells.Add(C);
        Job.BeginClassified(Budget,Settings,321,Cells);
        for (int32 Guard=0; !Job.IsDone() && !Job.IsFailed() && Guard<10000; ++Guard) { Job.Pump(8192); }
        const FSource Previous = Job.Snapshot(); const uint64 Baseline = Budget->Used(EPool::Voxel);
        TestTrue(TEXT("previous screen sentinel valid"),Previous.IsValid());
        const FMeshInput Input = TetraFixture();
        if (!Prepare(Job,Budget,Input)) { return false; }
        if (Mode == 0) { Budget->FailReservationAfter(0); }
        const RuneRoomVoxelSource::FResult Begin = Job.BeginIntersectionCertification(Mode == 1 ? 1 : MaxTriangleTests,Mode == 2 ? 1 : MaxTriangleTests);
        if (Mode == 0) { TestTrue(TEXT("screen reservation fault inspected"),Begin.Error == EError::Budget); }
        else
        {
            TestTrue(TEXT("screen error fixture begins"),Begin.Error == EError::None);
            if (Mode == 3) { Job.CancelQuery(); }
            if (Mode == 4)
            {
                Job.Pump(1); Job.Cancel();
                TestTrue(TEXT("public cancel remains terminal"),Job.IsFailed());
                TestEqual(TEXT("public cancel retains external snapshot only"),Budget->Used(EPool::Voxel),Baseline);
                continue;
            }
            for (int32 Guard=0; !Job.IsFailed() && !Job.IsIntersectionCertified() && Guard<64000001; ++Guard) { Job.Pump(17); }
            TestTrue(TEXT("screen failures terminal"),Job.IsFailed());
            TestTrue(TEXT("exact screen work/query/cancel diagnostic"),Job.Error().Error == (Mode == 3 ? EError::InvalidState : EError::WorkLimit));
        }
        TestTrue(TEXT("failed replacement preserves prior snapshot"),Job.Snapshot() == Previous);
        TestEqual(TEXT("failure frees candidate allocations"),Budget->Used(EPool::Voxel),Baseline);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceExactContact,
    "Game.Runes.Physics.FullRoom.SourceExactContact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomSourceExactContact::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    auto Check = [this](const TArray<FVector3f>& V, FSourceTriangle A, FSourceTriangle B, bool Same, EError Expected)
    {
        for (int32 Flip = 0; Flip < 3; ++Flip)
        {
            TestEqual(TEXT("exact contact decision"),ExactTriangleContact(A,B,V,Same).Error,Expected);
            TestEqual(TEXT("pair permutation decision"),ExactTriangleContact(B,A,V,Same).Error,Expected);
            const uint32 OldA = A.A, OldB = B.A; A.A=A.B; A.B=A.C; A.C=OldA; B.A=B.B; B.B=B.C; B.C=OldB;
        }
    };
    const FSourceTriangle A{0,1,2,0};
    Check({{0,0,0},{2,0,0},{0,2,0},{0,-2,0}},A,{1,0,3,0},true,EError::None);
    Check({{0,0,0},{2,0,0},{0,2,0},{1,1,0}},A,{1,0,3,0},true,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{-2,0,0},{0,-2,0}},A,{0,3,4,0},true,EError::None);
    Check({{0,0,0},{2,0,0},{0,2,0},{1,0,1},{1,1,-1}},A,{0,3,4,0},true,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{0,-2,0}},A,{1,0,3,0},false,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0}},A,A,true,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{.25f,.25f,0},{1,.25f,0},{.25f,1,0}},A,{3,4,5,0},false,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{.5f,.5f,-1},{.5f,.5f,1},{1,.5f,0}},A,{3,4,5,0},false,EError::SelfIntersection);
    float Tiny = 0; const uint32 TinyBits = 1; FMemory::Memcpy(&Tiny,&TinyBits,sizeof(Tiny));
    Check({{0,0,0},{2,0,0},{0,2,0},{.25f,.25f,Tiny},{1,.25f,Tiny},{.25f,1,Tiny}},A,{3,4,5,0},false,EError::None);
    Check({{0,0,0},{2,0,0},{0,2,0},{.25f,.25f,-Tiny},{.25f,.25f,Tiny},{1,.25f,Tiny}},A,{3,4,5,0},false,EError::SelfIntersection);
    Check({{0,0,0},{1,0,0},{2,0,0},{0,1,0}},A,{0,1,3,0},true,EError::Degenerate);
    Check({{std::numeric_limits<float>::infinity(),0,0},{1,0,0},{0,1,0},{0,0,1}},A,{0,1,3,0},true,EError::NonFinite);
    Check({{0,0,0},{2,0,0},{0,2,0},{0,0,2}},A,{1,0,3,0},true,EError::None);
    Check({{0,0,0},{2,0,0},{0,2,0},{-1,0,1},{0,-1,1}},A,{0,3,4,0},true,EError::None);
    Check({{0,0,0},{2,0,0},{0,2,0},{0,0,0},{-1,0,1},{0,-1,1}},A,{3,4,5,0},false,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{0,0,0},{2,0,0},{0,0,2}},A,{3,4,5,0},false,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{3,0,0},{4,0,0},{3,-1,0}},A,{3,4,5,0},false,EError::None);
    Check({{0,0,0},{2,0,0},{0,2,0},{1,0,0},{3,0,0},{1,-1,0}},A,{3,4,5,0},false,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{.5f,0,0},{1.5f,0,0},{1,-1,0}},A,{3,4,5,0},false,EError::SelfIntersection);
    Check({{0,0,0},{2,0,0},{0,2,0},{2,0,0},{3,0,0},{3,-1,0}},A,{3,4,5,0},false,EError::SelfIntersection);
    FMeshInput Cube; Cube.Units=TEXT("m");
    Cube.Vertices={{{0,0,0}},{{1,0,0}},{{1,1,0}},{{0,1,0}},{{0,0,1}},{{1,0,1}},{{1,1,1}},{{0,1,1}}};
    Cube.Triangles={{0,2,1,0},{0,3,2,0},{4,5,6,0},{4,6,7,0},{0,1,5,0},{0,5,4,0},
        {1,2,6,0},{1,6,5,0},{2,3,7,0},{2,7,6,0},{3,0,4,0},{3,4,7,0}};
    for (const FMeshInput& Original : {Cube,ConcaveFixture(),TetraFixture()})
    {
        FMeshInput Permuted; Permuted.Units=Original.Units;
        const uint32 N=uint32(Original.Vertices.Num());
        for (int32 I=Original.Vertices.Num()-1; I>=0; --I) { Permuted.Vertices.Add(Original.Vertices[I]); }
        for (int32 I=Original.Triangles.Num()-1; I>=0; --I)
        {
            const FSourceTriangle& T=Original.Triangles[I];
            Permuted.Triangles.Add({N-1-T.C,N-1-T.A,N-1-T.B,T.Material});
        }
        TArray<FVector3f> OriginalV, PermutedV;
        for (const FSourceVertex& V : Original.Vertices) { OriginalV.Add(V.Position); }
        for (const FSourceVertex& V : Permuted.Vertices) { PermutedV.Add(V.Position); }
        for (int32 I=0; I<Original.Triangles.Num(); ++I)
        {
            for (int32 J=I+1; J<Original.Triangles.Num(); ++J)
            {
                const EError Before=ExactTriangleContact(Original.Triangles[I],Original.Triangles[J],OriginalV,true).Error;
                const EError After=ExactTriangleContact(Permuted.Triangles[Original.Triangles.Num()-1-I],
                    Permuted.Triangles[Original.Triangles.Num()-1-J],PermutedV,true).Error;
                TestEqual(TEXT("diagnostic fullmesh vertexID/triangleorder permutation"),After,Before);
                TestEqual(TEXT("diagnostic valid closed contact ownership"),Before,EError::None);
            }
        }
    }
    for (const FMeshInput& M : {Cube,ConcaveFixture(),TetraFixture()})
    {
        int64 Reference = -1;
        for (const int32 Size : {1,17,8192})
        {
            const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
            FVoxelSettings Settings; Settings.Dimensions=FIntVector(8,8,8);
            TestEqual(TEXT("exact closed begin"),Job.Begin(Budget,M,Settings,0,Owner).Error,EError::None);
            if (!TestTrue(TEXT("exact closed topology"),PumpTopology(Job,Size))) { return false; }
            TestEqual(TEXT("exact closed BVH begin"),Job.BeginGeometryPreparation().Error,EError::None);
            for (int32 Guard=0; !Job.IsBvhReady() && !Job.IsFailed() && Guard<64000001; ++Guard) { Job.Pump(Size); }
            if (!TestTrue(TEXT("exact closed BVH"),Job.IsBvhReady())) { return false; }
            TestEqual(TEXT("exact certification begin"),Job.BeginIntersectionCertification().Error,EError::None);
            for (int32 Guard=0; !Job.IsIntersectionCertified() && !Job.IsFailed() && Guard<64000001; ++Guard)
            {
                const RuneRoomVoxelSource::FResult R=Job.Pump(Size); TestEqual(TEXT("bounded exact closed pump inspected"),R.Error,EError::None);
                TestTrue(TEXT("exact closed pump ceiling"),Job.Counters().PumpUnits<=Size);
                TestTrue(TEXT("exact total ceiling"),Job.Counters().IntersectionWork<=MaxTriangleTests);
            }
            TestTrue(TEXT("closed cube/L/tetra exhaustively certified"),Job.IsIntersectionCertified());
            TestTrue(TEXT("completed geometry flag"),Job.Topology().bGeometryIntersectionVerified);
            TestFalse(TEXT("not voxel Ready"),Job.IsDone()); TestFalse(TEXT("no new snapshot"),Job.Snapshot().IsValid());
            for (const FShellAudit& S : Job.Shells()) { TestFalse(TEXT("no containment"),S.bContainmentVerified); }
            if (Reference<0) { Reference=Job.Counters().IntersectionWork; }
            else { TestEqual(TEXT("exact pump determinism"),Job.Counters().IntersectionWork,Reference); }
            Job.Cancel(); TestFalse(TEXT("cancel revokes certificate"),Job.Topology().bGeometryIntersectionVerified);
            TestEqual(TEXT("exact scratch released"),Budget->Used(EPool::Voxel),uint64(0));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceExactMicrocursor,
    "Game.Runes.Physics.FullRoom.SourceExactMicrocursor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomSourceExactMicrocursor::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    int64 ReferenceWork = -1; uint64 ReferenceBytes = 0;
    TArray<uint16> ReferenceDigits;
    for (const int32 Size : {1,17,8192})
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FExactCursor Cursor;
        TestEqual(TEXT("arena begin"),Cursor.Begin(Budget).Error,EError::None);
        const uint64 Owned = Cursor.OwnedBytes();
        TestEqual(TEXT("actual native limb storage"),Owned,uint64(FExactCursor::StorageLimbs*sizeof(uint16)));
        auto Drain = [this,&Cursor,Size]()
        {
            for (int32 Guard = 0; !Cursor.IsInitialized() && Cursor.State() != EExactPhase::Failed && Guard < 20000; ++Guard)
            {
                int32 Used = 0; const int64 Before = Cursor.Work();
                TestEqual(TEXT("micro pump error inspected"),Cursor.Pump(Size,Used).Error,EError::None);
                TestTrue(TEXT("micro pump requested bound"),Used <= Size);
                TestEqual(TEXT("every used unit included"),Cursor.Work()-Before,int64(Used));
            }
            return Cursor.IsInitialized();
        };
        if (!Drain()) { return false; }
        TestEqual(TEXT("live metadata initialized counted; payload unreadable"),Cursor.Work(),int64(FExactCursor::Slots+1));
        auto Op = [this,&Cursor,&Drain](EExactOp Operation,int32 D,int32 A,int32 B,float V)
        {
            const int64 Before = Cursor.Work();
            TestEqual(TEXT("arithmetic start"),Cursor.Start(Operation,D,A,B,V).Error,EError::None);
            const bool Done = Drain();
            TestTrue(TEXT("operation has finite bound"),Cursor.Work()-Before <= FExactCursor::MaxOperationWork);
            return Done;
        };
        float Tiny=0, Max=0; uint32 Word=1; FMemory::Memcpy(&Tiny,&Word,sizeof(Tiny));
        Word=0x7f7fffff; FMemory::Memcpy(&Max,&Word,sizeof(Max));
        if (!Op(EExactOp::Decode,0,0,1,Tiny) || !Op(EExactOp::Decode,1,0,1,-Tiny)) { return false; }
        TestEqual(TEXT("minimum subnormal limb"),Cursor.Digit(0,0),uint16(1));
        TestTrue(TEXT("negative subnormal sign"),Cursor.Negative(1));
        if (!Op(EExactOp::Add,2,0,1,0)) { return false; }
        TestFalse(TEXT("opposite signs normalize zero"),Cursor.Negative(2));
        for (int32 I=0; I<FExactCursor::Limbs; ++I) { TestEqual(TEXT("opposite sign exact zero"),Cursor.Digit(2,I),uint16(0)); }
        if (!Op(EExactOp::Subtract,3,0,1,0)) { return false; }
        TestEqual(TEXT("negative subtraction canonical magnitude"),Cursor.Digit(3,0),uint16(1));
        if (!Op(EExactOp::Decode,0,0,1,Max) || !Op(EExactOp::Decode,1,0,1,Max) ||
            !Op(EExactOp::Add,2,0,1,0) || !Op(EExactOp::Subtract,3,2,0,0)) { return false; }
        for (int32 I=0; I<FExactCursor::Limbs; ++I) { TestEqual(TEXT("carry then borrow reconstruct max finite"),Cursor.Digit(3,I),Cursor.Digit(0,I)); }
        if (!Op(EExactOp::Multiply,4,0,1,0) || !Op(EExactOp::Copy,5,4,1,0)) { return false; }
        for (int32 I=0; I<FExactCursor::Limbs; ++I) { TestEqual(TEXT("copy is limb exact"),Cursor.Digit(5,I),Cursor.Digit(4,I)); }
        if (ReferenceWork < 0)
        {
            ReferenceWork=Cursor.Work(); ReferenceBytes=Owned;
            for (int32 S=0; S<FExactCursor::Slots; ++S) { for (int32 I=0; I<FExactCursor::Limbs; ++I) { ReferenceDigits.Add(Cursor.Digit(S,I)); } }
        }
        else
        {
            TestEqual(TEXT("1/17/8192 exact elementary total"),Cursor.Work(),ReferenceWork);
            TestEqual(TEXT("1/17/8192 owned bytes"),Owned,ReferenceBytes);
            for (int32 S=0; S<FExactCursor::Slots; ++S) { for (int32 I=0; I<FExactCursor::Limbs; ++I) { TestEqual(TEXT("all result limbs pump independent"),Cursor.Digit(S,I),ReferenceDigits[S*FExactCursor::Limbs+I]); } }
        }
        Cursor.Cancel(); TestEqual(TEXT("arena cancellation releases native buffer"),Cursor.OwnedBytes(),uint64(0));
        TestEqual(TEXT("arena cancellation releases shared charge"),Budget->Used(EPool::Voxel),uint64(0));
    }
    for (const EExactOp Operation : {EExactOp::Copy,EExactOp::Add,EExactOp::Multiply})
    {
        for (const int32 Mode : {0,1,2,3})
        {
            const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FExactCursor Cursor; Cursor.Begin(Budget);
            int32 Used=0; Cursor.Pump(8192,Used);
            Cursor.Start(EExactOp::Decode,0,0,1,1); Cursor.Pump(8192,Used);
            Cursor.Start(EExactOp::Decode,1,0,1,2); Cursor.Pump(8192,Used);
            Cursor.Start(Operation,2,0,1); Cursor.Pump(1,Used);
            TestEqual(TEXT("mid arithmetic operation is persistent"),Cursor.State(),EExactPhase::Clear);
            if (Mode == 0) { Cursor.Cancel(); }
            else if (Mode == 1) { Cursor.Begin(Budget); Cursor.Cancel(); }
            else
            {
                if (Mode == 2) { Cursor.InjectFaultAfter(0); }
                else { Cursor.SetWorkLimit(Cursor.Work()); }
                TestEqual(TEXT("midoperation fail closed"),Cursor.Pump(1,Used).Error,Mode == 2 ? EError::Fault : EError::WorkLimit);
                TestEqual(TEXT("failed record not charged"),Used,0);
            }
            TestEqual(TEXT("mid copy/add/multiply rollback"),Budget->Used(EPool::Voxel),uint64(0));
        }
    }
    for (const uint32 Word : {0x7f800000u,0xff800000u,0x7fc00001u})
    {
        float Value=0; FMemory::Memcpy(&Value,&Word,sizeof(Value));
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FExactCursor Cursor; Cursor.Begin(Budget);
        int32 Used=0; Cursor.Pump(8192,Used); Cursor.Start(EExactOp::Decode,0,0,1,Value);
        TestEqual(TEXT("infinity/NaN explicit failure"),Cursor.Pump(8192,Used).Error,EError::NonFinite);
        TestEqual(TEXT("nonfinite arena rollback"),Budget->Used(EPool::Voxel),uint64(0));
    }
    {
        const TSharedRef<FBudget> Budget = MakeShared<FBudget>(); FExactCursor Cursor; Cursor.Begin(Budget);
        float MaxFinite=0; const uint32 MaxBits=0x7f7fffff; FMemory::Memcpy(&MaxFinite,&MaxBits,sizeof(MaxFinite));
        int32 Used=0; Cursor.Pump(8192,Used); Cursor.Start(EExactOp::Decode,0,0,1,MaxFinite); Cursor.Pump(8192,Used);
        int32 Current=0;
        for (int32 Power=0; Power<6; ++Power)
        {
            Cursor.Start(EExactOp::Multiply,Current == 0 ? 1 : 0,Current,Current);
            TestEqual(TEXT("squares below capacity"),Cursor.Pump(8192,Used).Error,EError::None);
            TestEqual(TEXT("square completes second pump"),Cursor.Pump(8192,Used).Error,EError::None);
            Current=Current == 0 ? 1 : 0;
        }
        Cursor.Start(EExactOp::Multiply,Current == 0 ? 1 : 0,Current,Current);
        RuneRoomVoxelSource::FResult R;
        for (int32 Guard=0; Cursor.State() != EExactPhase::Failed && !Cursor.IsComplete() && Guard<10; ++Guard) { R=Cursor.Pump(8192,Used); }
        TestEqual(TEXT("1536 bit arithmetic overflow fail closed"),R.Error,EError::NonFinite);
        TestEqual(TEXT("overflow releases arena"),Budget->Used(EPool::Voxel),uint64(0));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourcePartialArithmeticGate,
    "Game.Runes.Physics.FullRoom.SourcePartialArithmeticGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomSourcePartialArithmeticGate::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    int64 Reference=-1;
    for (const int32 Size : {1,17,8192})
    {
        for (const int32 Mode : {0,1,2,3,4})
        {
            const TSharedRef<FBudget> Budget=MakeShared<FBudget>(); FSourceJob Job; FSourceJob* Owner=nullptr;
            FVoxelSettings Settings; Settings.Dimensions=FIntVector(8,8,8);
            TArray<FInitialCell> Cells; FInitialCell C; C.Coordinate=FIntVector::ZeroValue; C.Value.bOccupied=true; Cells.Add(C);
            Job.BeginClassified(Budget,Settings,777,Cells);
            for (int32 Guard=0; !Job.IsDone() && !Job.IsFailed() && Guard<10000; ++Guard) { Job.Pump(8192); }
            const FSource Previous=Job.Snapshot(); const uint64 Baseline=Budget->Used(EPool::Voxel);
            const FMeshInput Input=TetraFixture(); Job.Begin(Budget,Input,Settings,0,Owner);
            if (!PumpTopology(Job,8192)) { return false; }
            Job.BeginGeometryPreparation();
            for (int32 Guard=0; !Job.IsBvhReady() && !Job.IsFailed() && Guard<100000; ++Guard) { Job.Pump(8192); }
            if (!TestTrue(TEXT("partial gate BVH prepared"),Job.IsBvhReady())) { return false; }
            if (Mode == 1) { Budget->FailReservationAfter(2); }
            const RuneRoomVoxelSource::FResult Begin=Job.BeginIntersectionCertification(Mode == 3 ? 100 : MaxTriangleTests);
            if (Mode == 1) { TestEqual(TEXT("cursor and arena succeed then query allocation fails"),Begin.Error,EError::Budget); }
            else
            {
                TestEqual(TEXT("partial stage starts"),Begin.Error,EError::None);
                TestTrue(TEXT("job actually owns cursor and arena"),Job.IntersectionOwnedBytes()>=sizeof(FExactCursor)+FExactCursor::StorageLimbs*sizeof(uint16));
                if (Mode == 2) { Job.Pump(1); Job.Cancel(); }
                else
                {
                    if (Mode == 4) { Job.CancelQuery(); }
                    for (int32 Guard=0; !Job.IsFailed() && !Job.IsIntersectionCertified() && Guard<64000001; ++Guard)
                    {
                        Job.Pump(Size); TestTrue(TEXT("partial pump bounded"),Job.Counters().PumpUnits<=Size);
                        TestEqual(TEXT("certificate only at terminal boundary"),Job.Topology().bGeometryIntersectionVerified,Job.IsIntersectionCertified());
                    }
                    TestEqual(TEXT("explicit completion or failure diagnostic"),Job.Error().Error,Mode == 3 ? EError::WorkLimit : (Mode == 4 ? EError::InvalidState : EError::None));
                }
            }
            TestEqual(TEXT("exhaustive successful mode only certified"),Job.IsIntersectionCertified(),Mode == 0);
            TestEqual(TEXT("terminal geometry flag"),Job.Topology().bGeometryIntersectionVerified,Mode == 0);
            TestEqual(TEXT("all candidate buffers released"),Job.IntersectionOwnedBytes(),uint64(0));
            TestTrue(TEXT("failed replacement preserves classified output"),Mode == 2 || Job.Snapshot()==Previous);
            TestEqual(TEXT("rollback shared pool baseline"),Budget->Used(EPool::Voxel),Baseline);
            if (Mode == 0)
            {
                if (Reference<0) { Reference=Job.Counters().IntersectionWork; }
                else { TestEqual(TEXT("partial work independent of pump"),Job.Counters().IntersectionWork,Reference); }
            }
        }
    }
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceContactScheduler,
    "Game.Runes.Physics.FullRoom.SourceContactScheduler",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceContactScheduler::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    auto Prepare = [this](FSourceJob& J,const TSharedRef<FBudget>& B,const FMeshInput& M)
    {
        FVoxelSettings S; S.Dimensions=FIntVector(8,8,8); FSourceJob* O=nullptr;
        TestEqual(TEXT("scheduler begin"),J.Begin(B,M,S,0,O).Error,EError::None);
        if (!PumpTopology(J,8192)) { return false; }
        J.BeginGeometryPreparation();
        for (int32 G=0; !J.IsBvhReady() && !J.IsFailed() && G<64000001; ++G) { J.Pump(8192); }
        return J.IsBvhReady();
    };
    const FMeshInput Original=TetraFixture();
    FMeshInput Permuted; Permuted.Units=Original.Units;
    const uint32 N=uint32(Original.Vertices.Num());
    for (int32 I=Original.Vertices.Num()-1; I>=0; --I) { Permuted.Vertices.Add(Original.Vertices[I]); }
    for (int32 I=Original.Triangles.Num()-1; I>=0; --I)
    {
        const FSourceTriangle& T=Original.Triangles[I]; Permuted.Triangles.Add({N-1-T.A,N-1-T.B,N-1-T.C,T.Material});
    }
    for (const FMeshInput& M : {Original,Permuted})
    {
        int64 Reference=-1; uint64 ReferenceBytes=0;
        for (const int32 Size : {1,17,8192})
        {
            const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J;
            if (!Prepare(J,B,M)) { return false; }
            J.BeginIntersectionCertification(); const uint64 Bytes=J.IntersectionOwnedBytes();
            for (int32 G=0; !J.IsIntersectionCertified() && !J.IsFailed() && G<64000001; ++G)
            {
                const int64 Before=J.Counters().IntersectionWork; J.Pump(Size);
                TestTrue(TEXT("scheduler bounded pump"),J.Counters().IntersectionWork-Before<=Size);
                TestEqual(TEXT("terminal-only flag"),J.Topology().bGeometryIntersectionVerified,J.IsIntersectionCertified());
            }
            TestTrue(TEXT("permuted closed tetra success obligation"),J.IsIntersectionCertified());
            if (Reference<0) { Reference=J.Counters().IntersectionWork; ReferenceBytes=Bytes; }
            else
            {
                TestEqual(TEXT("same input exact work independent pump"),J.Counters().IntersectionWork,Reference);
                TestEqual(TEXT("same input actual bytes independent pump"),Bytes,ReferenceBytes);
            }
            TestFalse(TEXT("not containment or voxels"),J.IsDone());
            J.Cancel(); TestEqual(TEXT("permutation cleanup"),B->Used(EPool::Voxel),uint64(0));
        }
    }
    for (const int32 Stop : {0,1,2})
    {
        for (const int32 Mode : {0,1,2,3})
        {
            const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J;
            if (!Prepare(J,B,Original)) { return false; }
            J.BeginIntersectionCertification(); J.ForcePairVMForTest(); bool Reached=false;
            for (int32 G=0; !J.IsFailed() && !J.IsIntersectionCertified() && G<64000001; ++G)
            {
                J.Pump(1);
                Reached=J.IsContactRefining() && (Stop==0 || (Stop==1 && J.ContactProgramCounter()>=0) ||
                    (Stop==2 && J.IntersectionArithmeticState()==EExactPhase::Multiply));
                if (Reached) { break; }
            }
            if (!TestTrue(TEXT("midcontact/midexpression/midmultiply reached"),Reached)) { return false; }
            if (Mode==0) { J.Cancel(); }
            else if (Mode==1)
            {
                FVoxelSettings S; S.Dimensions=FIntVector(8,8,8); FSourceJob* O=nullptr;
                TestEqual(TEXT("midcontact replacement"),J.Begin(B,Original,S,0,O).Error,EError::None); J.Cancel();
            }
            else
            {
                if (Mode==2) { J.InjectIntersectionFaultAfter(0); }
                else { J.CancelQuery(); }
                TestEqual(TEXT("midcontact failure inspected"),J.Pump(1).Error,Mode==2 ? EError::Fault : EError::InvalidState);
            }
            TestFalse(TEXT("midcontact no certificate"),J.Topology().bGeometryIntersectionVerified);
            TestEqual(TEXT("midcontact releases actual owned arena"),J.IntersectionOwnedBytes(),uint64(0));
            TestEqual(TEXT("midcontact shared budget cleanup"),B->Used(EPool::Voxel),uint64(0));
        }
    }
    for (const int32 Reservation : {0,1,2})
    {
        const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J;
        if (!Prepare(J,B,Original)) { return false; }
        B->FailReservationAfter(Reservation);
        TestEqual(TEXT("cursor/arena/query allocation failure"),J.BeginIntersectionCertification().Error,EError::Budget);
        TestEqual(TEXT("allocation failure all workspace released"),B->Used(EPool::Voxel),uint64(0));
        TestFalse(TEXT("allocation failure no certificate"),J.Topology().bGeometryIntersectionVerified);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceExactAddOverflow,
    "Game.Runes.Physics.FullRoom.SourceExactAddOverflow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceExactAddOverflow::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    const TSharedRef<FBudget> B=MakeShared<FBudget>(); FExactCursor C;
    TestEqual(TEXT("addoverflow begin"),C.Begin(B).Error,EError::None);
    int32 Used=0; C.Pump(8192,Used); C.Start(EExactOp::Unit,0); C.Pump(8192,Used);
    int32 Current=0;
    for (int32 Bit=0; Bit<1535; ++Bit)
    {
        const int32 D=1-Current;
        TestEqual(TEXT("doubling starts"),C.Start(EExactOp::Add,D,Current,Current).Error,EError::None);
        TestEqual(TEXT("doubling below capacity"),C.Pump(8192,Used).Error,EError::None); Current=D;
    }
    TestEqual(TEXT("power canonical magnitude"),C.Digit(Current,0),uint16(1));
    TestEqual(TEXT("power explicit exponent"),C.Exponent(Current),1535);
    C.Start(EExactOp::Unit,2); C.Pump(8192,Used);
    C.Start(EExactOp::Add,3,Current,2); C.Pump(8192,Used);
    C.Start(EExactOp::Add,4,3,3);
    TestEqual(TEXT("direct aligned magnitude addoverflow fail closed"),C.Pump(8192,Used).Error,EError::NonFinite);
    TestEqual(TEXT("addoverflow destroys arena"),C.OwnedBytes(),uint64(0));
    TestEqual(TEXT("addoverflow charge released"),B->Used(EPool::Voxel),uint64(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceContactTerminalRollback,
    "Game.Runes.Physics.FullRoom.SourceContactTerminalRollback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceContactTerminalRollback::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    int64 TerminalWork=-1;
    for (const int32 Mode : {0,1,2,3,4,5})
    {
        const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* O=nullptr;
        FVoxelSettings S; S.Dimensions=FIntVector(8,8,8);
        TArray<FInitialCell> Cells; FInitialCell Cell; Cell.Coordinate=FIntVector::ZeroValue; Cell.Value.bOccupied=true; Cells.Add(Cell);
        J.BeginClassified(B,S,991,Cells);
        for (int32 G=0; !J.IsDone() && !J.IsFailed() && G<100000; ++G) { J.Pump(8192); }
        const FSource Prior=J.Snapshot(); const uint64 Baseline=B->Used(EPool::Voxel);
        const FMeshInput M=TetraFixture(); J.Begin(B,M,S,0,O);
        if (!PumpTopology(J,8192)) { return false; }
        J.BeginGeometryPreparation();
        for (int32 G=0; !J.IsBvhReady() && !J.IsFailed() && G<64000001; ++G) { J.Pump(8192); }
        if (!TestTrue(TEXT("terminal BVH"),J.IsBvhReady())) { return false; }
        J.BeginIntersectionCertification(Mode==4 ? TerminalWork : MaxTriangleTests);
        for (int32 G=0; !J.IsContactPreterminal() && !J.IsFailed() && !J.IsIntersectionCertified() && G<64000001; ++G) { J.Pump(1); }
        if (Mode==4)
        {
            TestEqual(TEXT("final total ceiling cannot certify"),J.Pump(1).Error,EError::WorkLimit);
        }
        else
        {
            if (!TestTrue(TEXT("preterminal persistent checkpoint"),J.IsContactPreterminal())) { return false; }
            TestFalse(TEXT("preterminal no geometry publication"),J.Topology().bGeometryIntersectionVerified);
            if (Mode==0)
            {
                TerminalWork=J.Counters().IntersectionWork;
                TestEqual(TEXT("one final completion record"),J.Pump(1).Error,EError::None);
                TestEqual(TEXT("terminal unit counted"),J.Counters().IntersectionWork,TerminalWork+1);
                TestTrue(TEXT("exhaustive terminal certifies"),J.IsIntersectionCertified()); J.Cancel();
            }
            else if (Mode==1) { J.Cancel(); }
            else if (Mode==2) { J.InjectIntersectionFaultAfter(0); TestEqual(TEXT("preterminal fault"),J.Pump(1).Error,EError::Fault); }
            else if (Mode==3)
            {
                TestEqual(TEXT("preterminal replacement"),J.Begin(B,M,S,0,O).Error,EError::None); J.Cancel();
            }
            else { J.CancelQuery(); TestEqual(TEXT("preterminal missing query"),J.Pump(1).Error,EError::InvalidState); }
        }
        TestFalse(TEXT("rollback or cancellation revokes flags"),J.Topology().bGeometryIntersectionVerified);
        TestEqual(TEXT("terminal actual arena destroyed"),J.IntersectionOwnedBytes(),uint64(0));
        TestEqual(TEXT("terminal cleanup retains only external prior"),B->Used(EPool::Voxel),Baseline);
        if (Mode==2 || Mode==4 || Mode==5) { TestTrue(TEXT("terminal failure preserves prior"),J.Snapshot()==Prior); }
    }
    return true;
}

namespace RuneRoomVoxelSource
{
struct FContactSchedulerTestAccess
{
    static RuneRoomVoxelSource::FResult BeginPair(FSourceJob& J, const TSharedRef<RuneRoomSparseVoxel::FBudget>& B,
        const TArray<FVector3f>& V, const FSourceTriangle& A, const FSourceTriangle& C, bool Same)
    {
        J.Cancel(); J.Failure={}; J.CountersValue={}; J.TopologyValue={};
        J.SupportValue={}; J.AccuracyValue={}; J.IdentityValue={};
        J.IntersectionFaultAfter=-1; J.bForcePairVM=false;
        J.Budget=B; J.OwnerThread=FPlatformTLS::GetCurrentThreadId();
        if (!J.ReserveArray(sizeof(FSourceJob),J.WorkingCharge) ||
            !J.ReserveArray(6*sizeof(FVector3f)+2*sizeof(FSourceTriangle)+2*sizeof(int32),J.InputCharge))
        { return J.Fail(EError::Budget,TEXT("pair test storage")); }
        J.WorldVertices=V; J.WorkTriangles={A,C}; J.TriangleShell={0,Same ? 0 : 1};
        if (V.Num()!=6 || J.WorldVertices.GetAllocatedSize()+J.WorkTriangles.GetAllocatedSize()+J.TriangleShell.GetAllocatedSize()>J.InputCharge.GetBytes())
        { return J.Fail(EError::Capacity,TEXT("pair test capacity")); }
        if (!J.ReserveArray(sizeof(FExactCursor),J.IntersectionCharge) || !J.ReserveArray(sizeof(FSourceJob::FQueryState),J.QueryCharge))
        { return J.Fail(EError::Budget,TEXT("pair test cursor")); }
        J.IntersectionCursor=MakeUnique<FExactCursor>();
        const RuneRoomVoxelSource::FResult R=J.IntersectionCursor->Begin(B,660);
        if (R.Error!=EError::None) { return J.Fail(R.Error,TEXT("pair test arena")); }
        J.Query=MakeUnique<FSourceJob::FQueryState>(); J.Query->Kind=FSourceJob::FQueryState::EKind::Pairs;
        J.Query->Limit=MaxTriangleTests;
        J.IntersectionPair={0,1}; J.bIntersectionCandidatePending=true;
        J.ContactState=FSourceJob::EContactState::Pending; J.SharedCount=J.SharedScan=0;
        J.SharedBase[0]=J.SharedBase[1]=0; J.NormalAxis[0]=J.NormalAxis[1]=INDEX_NONE;
        J.ContactPC=J.ContactAxis=0; J.bContactArithmeticActive=J.bContactInside=false;
        J.IntersectionLimit=MaxTriangleTests; J.IntersectionSetupRemaining=3;
        J.Stage=EStage::CertifyingIntersections; return {};
    }
    // Direct production SAT seam only; NO fabricated containment certificate.
    static RuneRoomVoxelSource::FResult BeginSurfaceCell(FSourceJob& J,const TSharedRef<RuneRoomSparseVoxel::FBudget>& B,
        const TArray<FVector3f>& V,const FIntVector& C)
    {
        J.Cancel(); J.Budget=B; J.OwnerThread=FPlatformTLS::GetCurrentThreadId();
        if (!J.ReserveArray(sizeof(FSourceJob)+3*sizeof(FVector3f)+sizeof(FSourceTriangle)+sizeof(int32),J.WorkingCharge) ||
            !J.ReserveArray(sizeof(FExactCursor)+sizeof(FSurfaceReference),J.SurfaceCharge))
        { return J.SurfaceFail(EError::Budget,TEXT("surface test seam reservation")); }
        J.WorldVertices=V; J.WorkTriangles={{0,1,2,7}}; J.TriangleShell={0}; J.SurfaceRefs.Reserve(1);
        J.SurfaceCursor=MakeUnique<FExactCursor>(); const RuneRoomVoxelSource::FResult R=J.SurfaceCursor->Begin(B,107);
        if (R.Error!=EError::None) { return J.SurfaceFail(R.Error,TEXT("surface test seam arena")); }
        J.Voxel.Origin=FVector3f(-8); J.Voxel.CellSize=FVector3f(.25f); J.Voxel.Dimensions=FIntVector(64);
        J.SurfaceLow=J.SurfaceHigh=J.SurfaceAt=C; J.SurfaceTriangle=0;
        J.SurfaceLimit=MaxTriangleTests; J.SurfaceReferenceLimit=1;
        J.SurfaceSatAxis=INDEX_NONE; J.SurfaceSatPC=0; J.bSurfaceArithmetic=false;
        J.SurfacePhase=FSourceJob::ESurfacePhase::Overlap; J.Stage=EStage::MarkingSurface;
        return {};
    }
    static void BeginBounds(FSourceJob& J,bool Exhaustive)
    { J.SurfacePhase=FSourceJob::ESurfacePhase::Triangle; J.bExhaustiveSurfaceBounds=Exhaustive; }
    static bool TriangleCacheReset(const FSourceJob& J)
    { return J.SurfaceTriangle>0 && J.SurfacePhase==FSourceJob::ESurfacePhase::Axis && J.SurfaceAxis==0 &&
        !J.bSurfaceTriangleCached && !J.SurfaceCachedAxes && !J.SurfaceCachedProjections; }
    static bool TriangleCachePopulated(const FSourceJob& J)
    { return J.bSurfaceTriangleCached && J.SurfaceCachedAxes!=0; }
    static bool BoundsReady(const FSourceJob& J)
    { return J.SurfacePhase==FSourceJob::ESurfacePhase::Candidate; }
    static FIntVector BoundsLow(const FSourceJob& J) { return J.SurfaceLow; }
    static FIntVector BoundsHigh(const FSourceJob& J) { return J.SurfaceHigh; }
    static bool SurfaceCellFinished(const FSourceJob& J) { return J.IsSurfaceMarked() || J.IsFailed(); }
    static int32 SurfaceReferenceCount(const FSourceJob& J) { return J.SurfaceRefs.Num(); }
    static int64 QueryWork(const FSourceJob& J) { return J.Query ? J.Query->Work : -1; }
    static int32 HighWater(const FSourceJob& J) { return J.Query ? J.Query->StackHighWater : -1; }
    static void StackLimit(FSourceJob& J, int32 N) { J.Query->StackLimit=FMath::Clamp(N,1,64); }
    static bool HasQuery(const FSourceJob& J) { return bool(J.Query); }
    static void SetPrior(FSourceJob& J, const RuneRoomSparseVoxel::FSource& P) { J.Output=P; }
    static void ForceVM(FSourceJob& J) { J.bForcePairVM = true; }
    static bool Filtering(const FSourceJob& J) { return J.ContactState==FSourceJob::EContactState::Filtering; }
    static bool PairComplete(const FSourceJob& J)
    { return !J.bIntersectionCandidatePending && J.ContactState==FSourceJob::EContactState::Completed; }
    static RuneRoomVoxelSource::FResult PumpPair(FSourceJob& J, int32 Size)
    {
        return PairComplete(J) ? RuneRoomVoxelSource::FResult{} : J.Pump(Size);
    }
    static void QueryCeilingNow(FSourceJob& J) { J.Query->Limit=J.Query->Work; }
    static void TotalCeilingNow(FSourceJob& J) { J.IntersectionLimit=J.CountersValue.IntersectionWork; }
    static bool Pending(const FSourceJob& J) { return J.ContactState==FSourceJob::EContactState::Pending; }
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceContactRangeMatrix,
    "Game.Runes.Physics.FullRoom.SourceContactRangeMatrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceContactRangeMatrix::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    float Max=0; const uint32 Bits=0x7f7fffff; FMemory::Memcpy(&Max,&Bits,sizeof(Max));
    for (const bool Crossing : {false,true})
    {
        const TArray<FVector3f> V={{-Max,-Max,0},{Max,-Max,0},{0,Max,0},
            {0,0,Crossing ? -Max : Max},{0,0,Max},{Max,0,Max}};
        TArray<FVector3f> W=V;
        if (!Crossing) { W[4]=FVector3f(0,Max,Max); }
        int64 Work=-1; uint64 Bytes=0;
        for (const int32 Size : {1,17,8192})
        {
            const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J;
            TestEqual(TEXT("direct production pair seam begin"),FContactSchedulerTestAccess::BeginPair(J,B,W,{0,1,2,0},{3,4,5,0},false).Error,EError::None);
            const uint64 Owned=J.IntersectionOwnedBytes();
            for (int32 G=0; !J.IsFailed() && !FContactSchedulerTestAccess::PairComplete(J) && G<64000001; ++G)
            {
                FContactSchedulerTestAccess::PumpPair(J,Size);
                TestTrue(TEXT("range actual bounded requested pump"),J.Counters().PumpUnits<=Size);
                TestFalse(TEXT("pair seam cannot certify mesh"),J.Topology().bGeometryIntersectionVerified);
            }
            AddInfo(FString::Printf(TEXT("CYCLE2 range crossing=%d size=%d error=%d expected=%d detail=%s progress=%s"),int32(Crossing),Size,int32(J.Error().Error),int32(Crossing ? EError::SelfIntersection : EError::None),*J.Error().Detail,*J.ProgressDiagnostic()));
            TestEqual(TEXT("maximum finite opposite-sign production decision"),J.Error().Error,Crossing ? EError::SelfIntersection : EError::None);
            if (!Crossing) { TestTrue(TEXT("range pair completed"),FContactSchedulerTestAccess::PairComplete(J)); }
            if (Work<0) { Work=J.Counters().IntersectionWork; Bytes=Owned; }
            else { TestEqual(TEXT("range same input counted work"),J.Counters().IntersectionWork,Work); TestEqual(TEXT("range same input owned bytes"),Owned,Bytes); }
            J.Cancel(); TestEqual(TEXT("range cleanup"),B->Used(EPool::Voxel),uint64(0));
        }
    }
    FMeshInput Huge=TetraFixture(); Huge.Vertices[1].Position.X=Max;
    const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* O=nullptr; FVoxelSettings S; S.Dimensions=FIntVector(8,8,8);
    J.Begin(B,Huge,S,0,O); PumpTopology(J,8192);
    TestTrue(TEXT("huge mesh prep honestly rejects before contact"),J.IsFailed());
    TestFalse(TEXT("huge mesh not falsely certified"),J.Topology().bGeometryIntersectionVerified);
    TestEqual(TEXT("huge mesh prep cleanup"),B->Used(EPool::Voxel),uint64(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceContactPermutationMatrix,
    "Game.Runes.Physics.FullRoom.SourceContactPermutationMatrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceContactPermutationMatrix::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FMeshInput Cube; Cube.Units=TEXT("m");
    Cube.Vertices={{{0,0,0}},{{1,0,0}},{{1,1,0}},{{0,1,0}},{{0,0,1}},{{1,0,1}},{{1,1,1}},{{0,1,1}}};
    Cube.Triangles={{0,2,1,0},{0,3,2,0},{4,5,6,0},{4,6,7,0},{0,1,5,0},{0,5,4,0},{1,2,6,0},{1,6,5,0},{2,3,7,0},{2,7,6,0},{3,0,4,0},{3,4,7,0}};
    for (const FMeshInput& Original : {Cube,ConcaveFixture()})
    {
        for (const int32 Permutation : {0,1,2,3})
        {
            FMeshInput M=Original; const uint32 N=uint32(M.Vertices.Num());
            if (Permutation&1)
            {
                for (int32 I=0; I<M.Vertices.Num()/2; ++I) { Swap(M.Vertices[I],M.Vertices[M.Vertices.Num()-1-I]); }
                for (FSourceTriangle& T : M.Triangles) { T.A=N-1-T.A; T.B=N-1-T.B; T.C=N-1-T.C; }
            }
            if (Permutation&2)
            {
                for (int32 I=0; I<M.Triangles.Num()/2; ++I) { Swap(M.Triangles[I],M.Triangles[M.Triangles.Num()-1-I]); }
                for (FSourceTriangle& T : M.Triangles) { const uint32 A=T.A; T.A=T.B; T.B=T.C; T.C=A; }
            }
            int64 Reference=-1; uint64 Bytes=0;
            for (const int32 Size : {1,17,8192})
            {
                const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* O=nullptr; FVoxelSettings S; S.Dimensions=FIntVector(8,8,8);
                TestEqual(TEXT("permutation begin"),J.Begin(B,M,S,0,O).Error,EError::None);
                if (!PumpTopology(J,Size)) { return false; }
                TestEqual(TEXT("permutation bvh start"),J.BeginGeometryPreparation().Error,EError::None);
                for (int32 G=0; !J.IsBvhReady() && !J.IsFailed() && G<64000001; ++G) { J.Pump(Size); }
                if (!TestTrue(TEXT("permutation BVH ready"),J.IsBvhReady())) { return false; }
                TestEqual(TEXT("permutation certification start"),J.BeginIntersectionCertification().Error,EError::None);
                const uint64 Owned=J.IntersectionOwnedBytes();
                for (int32 G=0; !J.IsIntersectionCertified() && !J.IsFailed() && G<64000001; ++G)
                { J.Pump(Size); TestEqual(TEXT("permutation terminal flag only"),J.Topology().bGeometryIntersectionVerified,J.IsIntersectionCertified()); }
                TestTrue(TEXT("cube/L permuted semantic certificate"),J.IsIntersectionCertified());
                if (Reference<0) { Reference=J.Counters().IntersectionWork; Bytes=Owned; }
                else { TestEqual(TEXT("same permuted input work"),J.Counters().IntersectionWork,Reference); TestEqual(TEXT("same permuted input bytes"),Owned,Bytes); }
                TestFalse(TEXT("no voxel ready"),J.IsDone());
                for (const FShellAudit& Shell : J.Shells()) { TestFalse(TEXT("no containment"),Shell.bContainmentVerified); }
                J.Cancel(); TestEqual(TEXT("permutation cleanup"),B->Used(EPool::Voxel),uint64(0));
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceContactClosedEdgeExcess,
    "Game.Runes.Physics.FullRoom.SourceContactClosedEdgeExcess",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceContactClosedEdgeExcess::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FMeshInput M=TetraFixture();
    M.Vertices={{{0,0,0}},{{2,0,0}},{{0,2,0}},{{1,1,0}},{{0,0,2}}};
    M.Triangles={{0,2,1,0},{0,1,3,0},{1,2,4,0},{2,0,4,0},{3,1,4,0},{0,3,4,0}};
    const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* O=nullptr; FVoxelSettings S; S.Dimensions=FIntVector(8,8,8);
    TestEqual(TEXT("closed malformed excess begins"),J.Begin(B,M,S,0,O).Error,EError::None);
    if (!TestTrue(TEXT("closed oriented edge-two fixture reaches topology"),PumpTopology(J,8192))) { return false; }
    TestTrue(TEXT("closed incidence is not geometric proof"),J.Topology().bClosedOriented);
    J.BeginGeometryPreparation(); for (int32 G=0; !J.IsBvhReady() && !J.IsFailed() && G<64000001; ++G) { J.Pump(8192); }
    if (!TestTrue(TEXT("closed excess BVH ready"),J.IsBvhReady())) { return false; }
    J.BeginIntersectionCertification();
    for (int32 G=0; !J.IsFailed() && !J.IsIntersectionCertified() && G<64000001; ++G) { J.Pump(8192); }
    TestEqual(TEXT("coplanar adjacent shared edge excess rejects"),J.Error().Error,EError::SelfIntersection);
    TestFalse(TEXT("closed excess never certifies"),J.Topology().bGeometryIntersectionVerified);
    TestEqual(TEXT("closed excess cleanup"),B->Used(EPool::Voxel),uint64(0)); return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceContactRollbackMatrix,
    "Game.Runes.Physics.FullRoom.SourceContactRollbackMatrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceContactRollbackMatrix::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    for (const bool PriorOutput : {false,true}) for (const int32 Stop : {0,1,2,3}) for (const int32 Mode : {0,1,2,3,4})
    {
        const TSharedRef<FBudget> B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* O=nullptr; FVoxelSettings S; S.Dimensions=FIntVector(8,8,8);
        TArray<FInitialCell> Cells; FInitialCell C; C.Coordinate=FIntVector::ZeroValue; C.Value.bOccupied=true; Cells.Add(C);
        if (PriorOutput) { J.BeginClassified(B,S,992,Cells); for (int32 G=0; !J.IsDone() && !J.IsFailed() && G<100000; ++G) { J.Pump(8192); } if (!TestTrue(TEXT("prior classified exists"),J.IsDone())) { return false; } }
        const FSource Prior=J.Snapshot(); const uint64 Baseline=B->Used(EPool::Voxel); const FMeshInput M=TetraFixture();
        J.Begin(B,M,S,0,O); if (!PumpTopology(J,8192)) { return false; }
        J.BeginGeometryPreparation(); for (int32 G=0; !J.IsBvhReady() && !J.IsFailed() && G<64000001; ++G) { J.Pump(8192); }
        if (!TestTrue(TEXT("rollback BVH"),J.IsBvhReady())) { return false; }
        J.BeginIntersectionCertification(); if (Stop==1) { J.ForcePairVMForTest(); } bool Reached=false;
        for (int32 G=0; !J.IsFailed() && !J.IsIntersectionCertified() && G<64000001; ++G)
        {
            J.Pump(1); Reached=Stop==0 ? FContactSchedulerTestAccess::Pending(J) : Stop==1 ? J.IsContactRefining() && J.IntersectionArithmeticState()==EExactPhase::Multiply : Stop==2 ? J.IsContactPreterminal() : FContactSchedulerTestAccess::Filtering(J);
            if (Reached) { break; }
        }
        if (!TestTrue(TEXT("pending/multiply/preterminal/filter checkpoint"),Reached)) { return false; }
        if (Mode==0) { J.Cancel(); }
        else if (Mode==1) { TestEqual(TEXT("checkpoint replacement"),J.Begin(B,M,S,0,O).Error,EError::None); J.Cancel(); }
        else
        {
            if (Mode==2) { J.InjectIntersectionFaultAfter(0); }
            else if (Mode==3) { if (Stop==2) { J.CancelQuery(); } else { FContactSchedulerTestAccess::QueryCeilingNow(J); } }
            else { FContactSchedulerTestAccess::TotalCeilingNow(J); }
            RuneRoomVoxelSource::FResult R;
            for (int32 G=0; !J.IsFailed() && !J.IsIntersectionCertified() && G<64000001; ++G) { R=J.Pump(17); }
            TestEqual(TEXT("checkpoint failure inspected"),R.Error,Mode==2 ? EError::Fault : Mode==3 && Stop==2 ? EError::InvalidState : EError::WorkLimit);
            TestTrue(TEXT("failure preserves exact prior output"),J.Snapshot()==Prior);
        }
        TestFalse(TEXT("checkpoint rollback never certifies"),J.Topology().bGeometryIntersectionVerified);
        TestEqual(TEXT("checkpoint arena cleanup"),J.IntersectionOwnedBytes(),uint64(0));
        TestEqual(TEXT("checkpoint budget baseline"),B->Used(EPool::Voxel),Baseline);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceCompactDyadic,
    "Game.Runes.Physics.FullRoom.SourceCompactDyadic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceCompactDyadic::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    int64 ReferenceWork=-1; uint64 ReferenceBytes=0;
    TArray<int32> ReferenceMetadata; TArray<uint16> ReferenceDigits;
    for (const int32 Size : {1,17,8192})
    {
        const TSharedRef<FBudget> B=MakeShared<FBudget>(); FExactCursor C;
        TestEqual(TEXT("compact begin"),C.Begin(B).Error,EError::None);
        auto Drain=[this,&C,Size]()
        {
            for (int32 G=0; !C.IsInitialized() && C.State()!=EExactPhase::Failed && G<20000; ++G)
            {
                int32 Used=0; const int64 Before=C.Work();
                TestEqual(TEXT("compact actual pump error"),C.Pump(Size,Used).Error,EError::None);
                TestTrue(TEXT("compact used bound"),Used<=Size);
                TestEqual(TEXT("compact work accounted"),C.Work()-Before,int64(Used));
            }
            return C.IsInitialized();
        };
        if (!Drain()) { return false; }
        auto Op=[this,&C,&Drain](EExactOp O,int32 D,int32 A=0,int32 R=1,float V=0)
        {
            TestEqual(TEXT("compact operation starts"),C.Start(O,D,A,R,V).Error,EError::None);
            return Drain();
        };
        float Tiny=0,Max=0; uint32 W=1; FMemory::Memcpy(&Tiny,&W,sizeof(Tiny));
        W=0x7f7fffff; FMemory::Memcpy(&Max,&W,sizeof(Max));
        if (!Op(EExactOp::Decode,0,0,1,Max) || !Op(EExactOp::Decode,1,0,1,Tiny) || !Op(EExactOp::Add,2,0,1)) { return false; }
        TestEqual(TEXT("mixed maxfinite/subnormal exponent"),C.Exponent(2),-149);
        TestEqual(TEXT("maxfinite width compact"),C.Length(0),2);
        TestEqual(TEXT("tiny exponent physical"),C.Exponent(1),-149);
        if (!Op(EExactOp::Subtract,3,2,0)) { return false; }
        TestEqual(TEXT("close cancellation sign"),C.Sign(3),1);
        TestEqual(TEXT("close cancellation magnitude"),C.Digit(3,0),uint16(1));
        TestEqual(TEXT("close cancellation exponent"),C.Exponent(3),-149);
        if (!Op(EExactOp::Decode,4,0,1,-Tiny) || !Op(EExactOp::Add,5,3,4)) { return false; }
        TestEqual(TEXT("negative tiny canonical zero"),C.Sign(5),0);
        TestEqual(TEXT("zero canonical exponent"),C.Exponent(5),0);
        for (int32 L=0; L<FExactCursor::Limbs; ++L) { TestEqual(TEXT("stale tail masked"),C.Digit(5,L),uint16(0)); }
        if (!Op(EExactOp::Decode,0,0,1,-0.0f) || !Op(EExactOp::Unit,1)) { return false; }
        TestEqual(TEXT("negative zero canonical"),C.Sign(0),0);
        TestEqual(TEXT("physical unit exponent"),C.Exponent(1),0);
        if (!Op(EExactOp::Decode,0,0,1,65535.0f) || !Op(EExactOp::Add,2,0,1) || !Op(EExactOp::Subtract,3,2,1)) { return false; }
        TestEqual(TEXT("carry normalized magnitude"),C.Digit(2,0),uint16(1));
        TestEqual(TEXT("carry normalized exponent"),C.Exponent(2),16);
        TestEqual(TEXT("borrow exact magnitude"),C.Digit(3,0),uint16(65535));
        TestEqual(TEXT("borrow exact exponent"),C.Exponent(3),0);
        if (!Op(EExactOp::Decode,0,0,1,0.5f) || !Op(EExactOp::Decode,1,0,1,2.0f) ||
            !Op(EExactOp::Multiply,2,0,1) || !Op(EExactOp::Add,3,2,0)) { return false; }
        TestEqual(TEXT("mixed expression degrees add physical values"),C.Digit(3,0),uint16(3));
        TestEqual(TEXT("mixed expression degrees exponent"),C.Exponent(3),-1);
        if (!Op(EExactOp::Decode,4,0,1,-4.0f) || !Op(EExactOp::Multiply,5,3,4) ||
            !Op(EExactOp::Decode,6,0,1,-6.0f) || !Op(EExactOp::Subtract,7,5,6)) { return false; }
        TestEqual(TEXT("rational N minus point times negative D exact zero"),C.Sign(7),0);
        if (!Op(EExactOp::Copy,6,3)) { return false; }
        TestEqual(TEXT("copy exponent"),C.Exponent(6),C.Exponent(3));
        if (ReferenceWork<0)
        {
            ReferenceWork=C.Work(); ReferenceBytes=C.OwnedBytes();
            for (int32 S=0; S<FExactCursor::Slots; ++S)
            {
                ReferenceMetadata.Append({C.Sign(S),C.Length(S),C.Exponent(S)});
                for (int32 L=0; L<FExactCursor::Limbs; ++L) { ReferenceDigits.Add(C.Digit(S,L)); }
            }
        }
        else
        {
            TestEqual(TEXT("compact exact work deterministic"),C.Work(),ReferenceWork);
            TestEqual(TEXT("compact bytes deterministic"),C.OwnedBytes(),ReferenceBytes);
            for (int32 S=0; S<FExactCursor::Slots; ++S)
            {
                TestEqual(TEXT("sign deterministic"),C.Sign(S),ReferenceMetadata[3*S]);
                TestEqual(TEXT("length deterministic"),C.Length(S),ReferenceMetadata[3*S+1]);
                TestEqual(TEXT("exponent deterministic"),C.Exponent(S),ReferenceMetadata[3*S+2]);
                for (int32 L=0; L<FExactCursor::Limbs; ++L) { TestEqual(TEXT("digits deterministic"),C.Digit(S,L),ReferenceDigits[S*FExactCursor::Limbs+L]); }
            }
        }
        C.Cancel(); TestEqual(TEXT("compact cleanup"),B->Used(EPool::Voxel),uint64(0));
    }
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceCertifiedPairFilters,
    "Game.Runes.Physics.FullRoom.SourceCertifiedPairFilters",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceCertifiedPairFilters::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    uint32 TinyBits=1; float Tiny=0; FMemory::Memcpy(&Tiny,&TinyBits,4);
    uint32 HugeBits=0x7f7fffff; float Huge=0; FMemory::Memcpy(&Huge,&HugeBits,4);
    for (int32 Fixture=0; Fixture<10; ++Fixture)
    {
        TArray<FVector3f> V={{0,0,0},{1,0,0},{0,1,0},{0,0,1},{0,0,0},{0,0,0}};
        FSourceTriangle A={0,1,2,0}, C={1,0,3,0}; bool Same=true;
        bool Reject=false, MustFilter=false, MustFallback=false;
        if (Fixture==0) { MustFilter=true; }
        if (Fixture==1) { V[3]={0,-1,0}; MustFallback=true; }
        if (Fixture==2) { V[3]={0,0.5f,0}; Reject=true; MustFallback=true; }
        if (Fixture==3)
        { V[3]={0.25f,0.25f,1}; V[4]={0.25f,0.25f,-1}; C={0,3,4,0}; Reject=true; MustFallback=true; }
        if (Fixture==4) { Same=false; Reject=true; MustFallback=true; }
        if (Fixture==5)
        { C={3,4,5,0}; V[3]={0,0,1}; V[4]={1,0,1}; V[5]={0,1,1}; Same=false; MustFilter=true; }
        if (Fixture==6)
        { V[1]={Tiny,0,0}; V[2]={0,Tiny,0}; V[3]={0,0,Tiny}; MustFallback=true; }
        if (Fixture==7)
        { V[0]={-Huge,0,0}; V[1]={Huge,0,0}; V[2]={0,Huge,0}; V[3]={0,0,Huge}; MustFilter=true; }
        if (Fixture==8)
        { V[0]={1,1,1}; V[1]={2,1,1}; V[2]={1,2,1}; V[3]={1,1,(1.0f+1.1920928955078125e-7f)}; MustFallback=true; }
        if (Fixture==9) { C={0,1,2,0}; Reject=true; }
        for (int32 Forced=0; Forced<2; ++Forced)
        {
            int64 Work=-1; uint64 Bytes=0;
            for (int32 Size : {1,17,8192})
            {
                auto B=MakeShared<FBudget>(); FSourceJob J;
                TestEqual(TEXT("filter parity seam begin"),FContactSchedulerTestAccess::BeginPair(J,B,V,A,C,Same).Error,EError::None);
                if (Forced) { FContactSchedulerTestAccess::ForceVM(J); }
                for (int32 G=0; !J.IsFailed() && !FContactSchedulerTestAccess::PairComplete(J) && G<64000001; ++G)
                { FContactSchedulerTestAccess::PumpPair(J,Size); TestTrue(TEXT("real pump bounded"),J.Counters().PumpUnits<=Size); }
                TestEqual(TEXT("filter and forced VM semantic obligation"),J.IsFailed(),Reject);
                if (Reject) { TestEqual(TEXT("contact rejection"),J.Error().Error,EError::SelfIntersection); }
                else { TestTrue(TEXT("pair complete"),FContactSchedulerTestAccess::PairComplete(J)); }
                if (!Forced && MustFilter) { TestEqual(TEXT("certified path distinguished"),J.Counters().CertifiedPairFilters,int64(1)); }
                if (!Forced && MustFallback) { TestEqual(TEXT("uncertain path distinguished"),J.Counters().PairFilterFallbacks,int64(1)); }
                if (Forced) { TestEqual(TEXT("forced path has no filter certificate"),J.Counters().CertifiedPairFilters,int64(0)); }
                TestFalse(TEXT("pair seam never certifies query"),J.Topology().bGeometryIntersectionVerified);
                if (Work<0) { Work=J.Counters().IntersectionWork; Bytes=B->Used(EPool::Voxel); }
                else { TestEqual(TEXT("size deterministic work"),J.Counters().IntersectionWork,Work); TestEqual(TEXT("size deterministic bytes"),B->Used(EPool::Voxel),Bytes); }
                J.Cancel(); TestEqual(TEXT("filter parity cleanup"),B->Used(EPool::Voxel),uint64(0));
            }
        }
    }
    for (int32 Mode=0; Mode<4; ++Mode)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        TArray<FVector3f> V={{0,0,0},{1,0,0},{0,1,0},{0,0,1},{0,0,0},{0,0,0}};
        FContactSchedulerTestAccess::BeginPair(J,B,V,{0,1,2,0},{1,0,3,0},true);
        for (int32 G=0; !J.IsFailed() && !FContactSchedulerTestAccess::Filtering(J) && G<2000; ++G) { J.Pump(1); }
        TestTrue(TEXT("actual suspended filter reached"),FContactSchedulerTestAccess::Filtering(J));
        J.Pump(1);
        if (Mode==0) { J.Cancel(); }
        else if (Mode==1) { J.InjectIntersectionFaultAfter(0); J.Pump(17); }
        else if (Mode==2) { FContactSchedulerTestAccess::TotalCeilingNow(J); J.Pump(8192); }
        else
        {
            FContactSchedulerTestAccess::QueryCeilingNow(J);
            for (int32 G=0; !J.IsFailed() && G<2000; ++G) { J.Pump(17); }
        }
        TestFalse(TEXT("interrupted filter never query certified"),J.Topology().bGeometryIntersectionVerified);
        TestTrue(TEXT("interrupted filter cancelled/failed"),J.IsFailed());
        TestEqual(TEXT("interrupted filter cleanup baseline"),B->Used(EPool::Voxel),uint64(0));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceUnorderedPairExactR7,
    "Game.Runes.Physics.FullRoom.SourceUnorderedPairExactR7",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceUnorderedPairExactR7::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FVoxelSettings S; S.Dimensions=FIntVector(8,8,8);
    // Small fixtures retain the exhaustive oracle. The maximum fixture is
    // checked structurally with six same-shell pairs per separated tetrahedron.
    // Each preparation phase has at most 8M elementary units; each query at
    // most 4M units/calls. Guard exhaustion cancels instead of silently passing.
    constexpr int64 MaxFixturePreparationUnits=8*1024*1024;
    constexpr int64 MaxFixtureQueryUnits=4*1024*1024;
    TArray<FMeshInput> Fixtures={TetraFixture(),BvhShellFixture(4,false,false),
        BvhShellFixture(16,true,false),ConcaveFixture(),BvhShellFixture(MaxTriangles/4,false,false)};
    FMeshInput Touch=BvhShellFixture(2,false,false);
    for (int32 I=4; I<8; ++I) { Touch.Vertices[I].Position.X-=2.f; }
    Fixtures.Add(Touch);
    for (const FMeshInput& M : Fixtures)
    {
        const bool IsMaxFixture=M.Triangles.Num()==MaxTriangles;
        TArray<uint64> Reference; TArray<int64> ReferenceRecords; int64 ReferenceWork=-1;
        int32 ReferenceHigh=-1;
        for (const int32 Size : {1,17,8192})
        {
            auto B=MakeShared<FBudget>(); FSourceJob Prior; FInitialCell Cell;
            Cell.Coordinate=FIntVector::ZeroValue; Cell.Value.bOccupied=true;
            const TArray<FInitialCell> PriorCells={Cell};
            TestEqual(TEXT("query prior source admission"),Prior.BeginClassified(B,S,991,PriorCells).Error,EError::None);
            for (int32 G=0; !Prior.IsDone() && !Prior.IsFailed() && G<100000; ++G) { Prior.Pump(8192); }
            const FSource Previous=Prior.Snapshot(); const uint64 SharedBaseline=B->Used(EPool::Voxel);
            TestTrue(TEXT("query prior output exists"),Previous.IsValid());
            FSourceJob J; FSourceJob* Owner=nullptr; FContactSchedulerTestAccess::SetPrior(J,Previous);
            TestEqual(TEXT("exact query begin"),J.Begin(B,M,S,0,Owner).Error,EError::None);
            auto PrepareBounded=[this,&J,MaxFixturePreparationUnits](bool PreparingBvh)
            {
                int64 Work=0;
                for (int64 Calls=0; Calls<MaxFixturePreparationUnits && Work<MaxFixturePreparationUnits &&
                    !J.IsFailed() && !(PreparingBvh ? J.IsBvhReady() : J.IsTopologyReady()); ++Calls)
                {
                    const int32 Request=int32(FMath::Min<int64>(8192,MaxFixturePreparationUnits-Work));
                    J.Pump(Request);
                    const int32 Used=J.Counters().PumpUnits;
                    if (Used<0 || Used>Request || (Used==0 && !J.IsFailed() &&
                        !(PreparingBvh ? J.IsBvhReady() : J.IsTopologyReady())))
                    { AddError(TEXT("maximum preparation stalled or exceeded requested work")); J.Cancel(); return false; }
                    Work+=Used;
                    if (!PreparingBvh && J.IsTopologyReady()) { return true; }
                }
                return J.IsBvhReady();
            };
            const bool TopologyReady=IsMaxFixture ? PrepareBounded(false) : PumpTopology(J,8192);
            TestTrue(TEXT("exact query topology"),TopologyReady);
            if (!TopologyReady) { J.Cancel(); return false; }
            J.BeginGeometryPreparation();
            if (IsMaxFixture) { PrepareBounded(true); }
            else { for (int32 G=0; !J.IsBvhReady() && !J.IsFailed() && G<64000001; ++G) { J.Pump(8192); } }
            AddInfo(FString::Printf(TEXT("CYCLE2 bvh triangles=%d size=%d stage=%d error=%d detail=%s progress=%s"),M.Triangles.Num(),Size,int32(J.State()),int32(J.Error().Error),*J.Error().Detail,*J.ProgressDiagnostic()));
            TestTrue(TEXT("exact query BVH ready"),J.IsBvhReady());
            if (!J.IsBvhReady()) { J.Cancel(); return false; }
            const uint64 Baseline=B->Used(EPool::Voxel);
            TArray<FBox3f> Boxes;
            for (const FSourceTriangle& T : J.PreparedTriangles())
            {
                FBox3f Box(EForceInit::ForceInit);
                Box+=J.PreparedVerticesMeters()[T.A]; Box+=J.PreparedVerticesMeters()[T.B]; Box+=J.PreparedVerticesMeters()[T.C];
                Boxes.Add(Box);
            }
            TArray<uint64> Oracle;
            if (IsMaxFixture)
            {
                // Fixture shells span [3*S,3*S+1] in X: no cross-shell closed
                // AABB overlaps. All six pairs of each tetrahedron do overlap.
                // Exactly (MaxTriangles/4)*6 = 49152 keys, no quadratic scan.
                for (int32 Shell=0; Shell<MaxTriangles/4; ++Shell)
                { for (int32 A=0; A<4; ++A) { for (int32 C=A+1; C<4; ++C)
                { Oracle.Add((uint64(uint32(4*Shell+A))<<32)|uint32(4*Shell+C)); } } }
                TestEqual(TEXT("maximum structural key bound"),Oracle.Num(),(MaxTriangles/4)*6);
            }
            else
            for (int32 A=0; A<Boxes.Num(); ++A) { for (int32 C=A+1; C<Boxes.Num(); ++C)
            {
                const FBox3f& X=Boxes[A]; const FBox3f& Y=Boxes[C];
                const bool Closed=!(X.Max.X<Y.Min.X || Y.Max.X<X.Min.X || X.Max.Y<Y.Min.Y ||
                    Y.Max.Y<X.Min.Y || X.Max.Z<Y.Min.Z || Y.Max.Z<X.Min.Z);
                if (Closed) { Oracle.Add((uint64(uint32(A))<<32)|uint32(C)); }
            } }
            TestEqual(TEXT("pair query starts"),J.BeginNodePairQuery(IsMaxFixture ? MaxFixtureQueryUnits : 64000000).Error,EError::None);
            TArray<uint64> Actual; TArray<int64> Records;
            int64 Work=0;
            const int64 QueryLimit=IsMaxFixture ? MaxFixtureQueryUnits : 64000000;
            for (int64 G=0; !J.IsQueryDone() && G<QueryLimit && Work<QueryLimit; ++G)
            {
                FQueryCandidate C; bool Has=false; int32 Used=0;
                const int32 Request=int32(FMath::Min<int64>(Size,QueryLimit-Work));
                const RuneRoomVoxelSource::FResult R=J.PumpQuery(Request,Used,C,Has); Work+=Used;
                TestEqual(TEXT("query honest result"),R.Error,EError::None);
                TestTrue(TEXT("bounded query records"),Used>=0 && Used<=Size);
                if (R.Error!=EError::None || Used<0 || Used>Request || (Used==0 && !J.IsQueryDone()))
                { AddError(TEXT("pair query error, stall or work bound exceeded")); J.Cancel(); return false; }
                if (Has)
                {
                    TestTrue(TEXT("canonical valid IDs no self"),C.Triangle>=0 && C.Triangle<C.OtherTriangle && C.OtherTriangle<Boxes.Num());
                    const uint64 Key=(uint64(uint32(C.Triangle))<<32)|uint32(C.OtherTriangle);
                    Actual.Add(Key); Records.Add(Work);
                }
            }
            TestTrue(TEXT("exhaustive done within finite guard"),J.IsQueryDone());
            if (!J.IsQueryDone()) { J.Cancel(); return false; }
            TArray<uint64> Sorted=Actual; Sorted.Sort();
            TestTrue(TEXT("exact closed primitive AABB set (also excludes duplicates)"),Sorted==Oracle);
            for (int32 I=1; I<Sorted.Num(); ++I) { TestTrue(TEXT("no duplicate unordered pair"),Sorted[I-1]!=Sorted[I]); }
            const int32 High=FContactSchedulerTestAccess::HighWater(J);
            TestTrue(TEXT("proven live DFS bound"),High>=1 && High<=25);
            TestEqual(TEXT("actual record accounting"),FContactSchedulerTestAccess::QueryWork(J),Work);
            if (ReferenceWork<0) { Reference=Actual; ReferenceRecords=Records; ReferenceWork=Work; ReferenceHigh=High; }
            else
            {
                TestTrue(TEXT("same input same candidate work sequence"),Reference==Actual && ReferenceRecords==Records);
                TestEqual(TEXT("same total query work"),Work,ReferenceWork);
                TestEqual(TEXT("same high water"),High,ReferenceHigh);
            }
            TestFalse(TEXT("query is not geometry certification"),J.Topology().bGeometryIntersectionVerified);
            for (const FShellAudit& Shell : J.Shells()) { TestFalse(TEXT("no containment certification"),Shell.bContainmentVerified); }
            J.CancelQuery(); TestEqual(TEXT("cursor cleanup baseline"),B->Used(EPool::Voxel),Baseline);
            if (M.Triangles.Num()>8)
            {
                J.BeginNodePairQuery(); FContactSchedulerTestAccess::StackLimit(J,1);
                FQueryCandidate C; bool Has=false; int32 Used=0;
                TestEqual(TEXT("small stack explicit failure no dropped branch"),J.PumpQuery(1,Used,C,Has).Error,EError::Capacity);
                TestFalse(TEXT("overflow emits nothing"),Has);
                TestFalse(TEXT("overflow releases cursor"),FContactSchedulerTestAccess::HasQuery(J));
                TestTrue(TEXT("overflow retains BVH"),J.IsBvhReady());
                TestEqual(TEXT("overflow byte baseline"),B->Used(EPool::Voxel),Baseline);
            }
            B->FailReservationAfter(0);
            TestEqual(TEXT("query allocation fault"),J.BeginNodePairQuery().Error,EError::Budget);
            B->FailReservationAfter(INDEX_NONE);
            TestEqual(TEXT("fault retains owner baseline"),B->Used(EPool::Voxel),Baseline);
            J.BeginNodePairQuery(1); FQueryCandidate C; bool Has=false; int32 Used=0;
            TestEqual(TEXT("query total ceiling honest"),J.PumpQuery(8192,Used,C,Has).Error,EError::WorkLimit);
            TestEqual(TEXT("ceiling consumes exact record"),Used,1);
            TestEqual(TEXT("ceiling cleanup baseline"),B->Used(EPool::Voxel),Baseline);
            J.BeginNodePairQuery(IsMaxFixture ? MaxFixtureQueryUnits : 64000000);
            // Interrupt a progressed maximum cursor, not just its first record.
            const int32 CancelUnits=IsMaxFixture ? 4096 : 1;
            TestEqual(TEXT("partial query progresses before cancel"),J.PumpQuery(CancelUnits,Used,C,Has).Error,EError::None);
            TestTrue(TEXT("partial cancellation work bound"),Used>0 && Used<=CancelUnits);
            J.CancelQuery();
            TestFalse(TEXT("partial cancellation releases cursor"),FContactSchedulerTestAccess::HasQuery(J));
            TestEqual(TEXT("partial cancel baseline"),B->Used(EPool::Voxel),Baseline);
            TestTrue(TEXT("query interruptions preserve prior output"),J.Snapshot()==Previous);
            for (int32 Kind=0; Kind<2; ++Kind)
            {
                if (Kind==0) { J.BeginAabbQuery(FBox3f(FVector3f(-1.e30f),FVector3f(1.e30f))); }
                else { J.BeginRayQuery(FVector3d(-5,.1,.1),FVector3d(1,0,0)); }
                int64 TreeWork=0;
                for (int64 G=0; !J.IsQueryDone() && G<QueryLimit && TreeWork<QueryLimit; ++G)
                {
                    const int32 Request=int32(FMath::Min<int64>(Size,QueryLimit-TreeWork));
                    const RuneRoomVoxelSource::FResult R=J.PumpQuery(Request,Used,C,Has); TreeWork+=Used;
                    TestEqual(TEXT("shared stack query result"),R.Error,EError::None);
                    if (R.Error!=EError::None || Used<0 || Used>Request || (Used==0 && !J.IsQueryDone()))
                    { AddError(TEXT("single tree query error, stall or work bound exceeded")); J.Cancel(); return false; }
                }
                TestTrue(TEXT("single tree completes within finite guard"),J.IsQueryDone());
                if (!J.IsQueryDone()) { J.Cancel(); return false; }
                TestTrue(TEXT("single tree stack bound"),FContactSchedulerTestAccess::HighWater(J)<=13);
                J.CancelQuery(); TestEqual(TEXT("single tree cleanup"),B->Used(EPool::Voxel),Baseline);
            }
            J.Cancel(); TestEqual(TEXT("owner cleanup shared baseline"),B->Used(EPool::Voxel),SharedBaseline);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceNumericPairMatrixR7,
    "Game.Runes.Physics.FullRoom.SourceNumericPairMatrixR7",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceNumericPairMatrixR7::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    auto FloatBits=[](uint32 Bits) { float F=0; FMemory::Memcpy(&F,&Bits,4); return F; };
    const float Huge=FloatBits(0x7f7fffff), Tiny=FloatBits(1), ULP=FloatBits(0x34000000);
    auto B=MakeShared<FBudget>(); FSourceJob Prior; FVoxelSettings S; S.Dimensions=FIntVector(8,8,8);
    FInitialCell Cell; Cell.Coordinate=FIntVector::ZeroValue; Cell.Value.bOccupied=true;
    const TArray<FInitialCell> PriorCells={Cell};
    TestEqual(TEXT("numeric prior source admission"),Prior.BeginClassified(B,S,777,PriorCells).Error,EError::None);
    for (int32 G=0; !Prior.IsDone() && !Prior.IsFailed() && G<100000; ++G) { Prior.Pump(8192); }
    const FSource Previous=Prior.Snapshot(); const uint64 Baseline=B->Used(EPool::Voxel);
    TestTrue(TEXT("shared prior output baseline"),Previous.IsValid());
    for (int32 Fixture=0; Fixture<8; ++Fixture)
    {
        TArray<FVector3f> V={{-Huge,-Huge,0},{Huge,-Huge,0},{0,Huge,0},
            {0,0,Tiny},{Tiny,0,Tiny},{0,Tiny,Tiny}};
        EError Expected=EError::None; bool MustFallback=true;
        if (Fixture<3) { V[5].Z=FloatBits(Fixture==0 ? 0x7fc00001 : Fixture==1 ? 0x7f800000 : 0xff800000); Expected=EError::NonFinite; }
        if (Fixture==4) { V[3]={0,0,-Tiny}; V[4]={Tiny,0,Tiny}; V[5]={0,Tiny,Tiny}; Expected=EError::SelfIntersection; }
        if (Fixture==5) { V[3]={0,0,0}; Expected=EError::SelfIntersection; }
        if (Fixture==6)
        { V={{1,1,1},{2,1,1},{1,2,1},{1,1,1+ULP},{2,1,1+ULP},{1,2,1+ULP}}; }
        if (Fixture==7)
        { V={{0,0,0},{1,0,0},{0,1,0},{0,0,2},{1,0,2},{2,0,2}}; Expected=EError::Degenerate; }
        EError ModeError=EError::None;
        for (int32 Forced=0; Forced<2; ++Forced)
        {
            int64 Work=-1, Fallbacks=-1, Certificates=-1; uint64 Bytes=0;
            for (int32 Size : {1,17,8192})
            {
                FSourceJob J;
                TestEqual(TEXT("production numeric pair seam"),FContactSchedulerTestAccess::BeginPair(J,B,V,{0,1,2,0},{3,4,5,0},false).Error,EError::None);
                FContactSchedulerTestAccess::SetPrior(J,Previous);
                if (Forced) { FContactSchedulerTestAccess::ForceVM(J); }
                for (int32 G=0; !J.IsFailed() && !FContactSchedulerTestAccess::PairComplete(J) && G<64000001; ++G)
                { FContactSchedulerTestAccess::PumpPair(J,Size); TestTrue(TEXT("numeric actual pump bound"),J.Counters().PumpUnits<=Size); }
                const EError Actual=J.IsFailed() ? J.Error().Error : EError::None;
                TestEqual(TEXT("numeric honest error"),Actual,Expected);
                TestEqual(TEXT("honest terminal stage"),J.State(),Expected==EError::None ? EStage::CertifyingIntersections : EStage::Failed);
                if (Expected==EError::None) { TestTrue(TEXT("numeric pair completed"),FContactSchedulerTestAccess::PairComplete(J)); }
                if (!Forced) { ModeError=Actual; } else { TestEqual(TEXT("filtered forced VM semantic parity"),Actual,ModeError); }
                TestTrue(TEXT("prior snapshot preserved on pair failure/success"),J.Snapshot()==Previous);
                TestFalse(TEXT("numeric seam cannot certify geometry"),J.Topology().bGeometryIntersectionVerified);
                if (MustFallback || Forced) { TestEqual(TEXT("numeric inconclusive exact fallback"),J.Counters().PairFilterFallbacks,int64(1)); }
                TestEqual(TEXT("numeric no unsafe certificate"),J.Counters().CertifiedPairFilters,int64(0));
                if (Work<0)
                { Work=J.Counters().IntersectionWork; Bytes=B->Used(EPool::Voxel); Fallbacks=J.Counters().PairFilterFallbacks; Certificates=J.Counters().CertifiedPairFilters; }
                else
                {
                    TestEqual(TEXT("same mode work per pump size"),J.Counters().IntersectionWork,Work);
                    TestEqual(TEXT("same mode owned bytes"),B->Used(EPool::Voxel),Bytes);
                    TestEqual(TEXT("same mode fallback path"),J.Counters().PairFilterFallbacks,Fallbacks);
                    TestEqual(TEXT("same mode certificate path"),J.Counters().CertifiedPairFilters,Certificates);
                }
                J.Cancel(); TestEqual(TEXT("numeric cleanup shared baseline"),B->Used(EPool::Voxel),Baseline);
            }
        }
    }
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomContainmentR2c2,
    "Game.Runes.Physics.FullRoom.SourceContainmentR2c2",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomContainmentR2c2::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    FVoxelSettings Settings; Settings.Dimensions = FIntVector(8,8,8);
    auto Append = [](FMeshInput& M, FMeshInput Shell, const FVector3f& Offset, float Scale, bool Reverse)
    {
        const uint32 Base = uint32(M.Vertices.Num());
        for (FSourceVertex& V : Shell.Vertices) { V.Position = V.Position * Scale + Offset; M.Vertices.Add(V); }
        for (FSourceTriangle T : Shell.Triangles)
        {
            if (Reverse) { Swap(T.B,T.C); }
            T.A += Base; T.B += Base; T.C += Base; M.Triangles.Add(T);
        }
    };
    auto Prepare = [&Settings](FSourceJob& J, const TSharedRef<FBudget>& B, const FMeshInput& M, int32 PumpSize)
    {
        FSourceJob* Owner = nullptr;
        if (J.Begin(B,M,Settings,7,Owner).Error != EError::None || !PumpTopology(J,PumpSize)) { return false; }
        if (J.BeginGeometryPreparation().Error != EError::None) { return false; }
        for (int64 Guard = 0; !J.IsBvhReady() && !J.IsFailed() && Guard < MaxTriangleTests; ++Guard) { J.Pump(PumpSize); }
        if (J.BeginIntersectionCertification().Error != EError::None) { return false; }
        for (int64 Guard = 0; !J.IsIntersectionCertified() && !J.IsFailed() && Guard < MaxTriangleTests; ++Guard) { J.Pump(PumpSize); }
        return J.IsIntersectionCertified();
    };
    auto Certify = [this](FSourceJob& J, int32 PumpSize)
    {
        for (int64 Guard = 0; !J.IsContainmentCertified() && !J.IsFailed() && Guard < MaxTriangleTests; ++Guard)
        {
            TestFalse(TEXT("no partial certificate"),J.Containment().bVerified);
            TestTrue(TEXT("no partial shell view"),J.CertifiedShells() == nullptr);
            J.Pump(PumpSize);
            TestTrue(TEXT("counted containment pump ceiling"),J.Counters().PumpUnits <= PumpSize);
        }
    };
    FMeshInput Cavity = ConcaveFixture();
    Append(Cavity,TetraFixture(),FVector3f(.27f,.31f,.29f),.2f,true);
    Append(Cavity,TetraFixture(),FVector3f(.29f,.33f,.31f),.02f,false);
    FMeshInput Separate = Cavity;
    Append(Separate,TetraFixture(),FVector3f(4.13f,2.17f,.19f),.5f,false);
    FMeshInput Wrong = Cavity;
    for (int32 I = 20; I < 24; ++I) { Swap(Wrong.Triangles[I].B,Wrong.Triangles[I].C); }
    FMeshInput NegativeRoot = TetraFixture();
    for (FSourceTriangle& T : NegativeRoot.Triangles) { Swap(T.B,T.C); }
    FMeshInput Pinch = TetraFixture();
    Append(Pinch,TetraFixture(),FVector3f::ZeroVector,-1.f,true);
    FMeshInput Open = TetraFixture(); Open.Triangles.RemoveAt(0);
    FMeshInput Nonmanifold = TetraFixture(); Nonmanifold.Triangles.Add(Nonmanifold.Triangles[0]);
    FMeshInput Touch = TetraFixture();
    Append(Touch,TetraFixture(),FVector3f(1,0,0),1.f,false);
    FMeshInput Ambiguous; Ambiguous.Units = TEXT("m");
    Ambiguous.Vertices={{{0,0,0}},{{1,0,0}},{{1,1,0}},{{0,1,0}},{{0,0,1}},{{1,0,1}},{{1,1,1}},{{0,1,1}}};
    Ambiguous.Triangles={{0,2,1,0},{0,3,2,0},{4,5,6,0},{4,6,7,0},{0,1,5,0},{0,5,4,0},{1,2,6,0},{1,6,5,0},{2,3,7,0},{2,7,6,0},{3,0,4,0},{3,4,7,0}};
    const FMeshInput Cube = Ambiguous;
    Append(Ambiguous,TetraFixture(),FVector3f(.25f),.125f,true);
    FMeshInput CoplanarRoots = Cube;
    Append(CoplanarRoots,Cube,FVector3f(0,3,0),1.f,false);
    FMeshInput VertexRayRoots = Cube;
    Append(VertexRayRoots,Cube,FVector3f(3,0,0),1.f,false);
    FMeshInput Mirrored = Cavity;
    Mirrored.LocalToWorld.SetScale3D(FVector3f(-2,3,4));
    Mirrored.LocalToWorld.SetTranslation(FVector3f(7,-5,2));
    int64 ReferenceWork = -1;
    int64 SymbolicReferenceWork[3] = {-1,-1,-1};
    for (const int32 PumpSize : {1,17,8192})
    {
        for (const FMeshInput* Input : {&Cavity,&Separate,&Mirrored})
        {
            const TSharedRef<FBudget> B = MakeShared<FBudget>(); FSourceJob J;
            const uint64 InputHash = FSourceJob::HashInput(*Input);
            if (!TestTrue(TEXT("concave nested fixture intersection certificate"),Prepare(J,B,*Input,PumpSize))) { continue; }
            const FSourceIdentity Identity = J.Identity();
            const TArray<FSourceTriangle> Triangles = J.PreparedTriangles();
            const TArray<FVector3f> Vertices = J.PreparedVerticesMeters();
            const TArray<int32> Assignments = J.ShellAssignments();
            TestTrue(TEXT("containment begins"),J.BeginContainmentCertification().Error == EError::None);
            Certify(J,PumpSize);
            TestTrue(TEXT("nested containment certificate"),J.IsContainmentCertified());
            if (J.CertifiedShells())
            {
                const TArray<FShellContainment>& S = *J.CertifiedShells();
                TestEqual(TEXT("outer depth"),S[0].Depth,0); TestEqual(TEXT("cavity depth"),S[1].Depth,1);
                TestEqual(TEXT("island depth"),S[2].Depth,2);
                TestEqual(TEXT("cavity parent"),S[1].ParentShell,0); TestEqual(TEXT("island parent"),S[2].ParentShell,1);
                TestTrue(TEXT("alternating cavity bit"),S[1].bCavity && !S[2].bCavity);
                if (S.Num() == 4) { TestEqual(TEXT("disjoint root depth"),S[3].Depth,0); }
            }
            TestTrue(TEXT("source and certificate identity preserved"),J.Identity() == Identity && J.Containment().Identity == Identity);
            TestTrue(TEXT("immutable coordinates and shell assignments"),Vertices == J.PreparedVerticesMeters() && Assignments == J.ShellAssignments());
            for (int32 I = 0; I < Triangles.Num() && I < J.PreparedTriangles().Num(); ++I)
            {
                const FSourceTriangle& A = Triangles[I]; const FSourceTriangle& T = J.PreparedTriangles()[I];
                TestTrue(TEXT("immutable triangle IDs materials"),A.A == T.A && A.B == T.B && A.C == T.C && A.Material == T.Material);
            }
            TestEqual(TEXT("borrowed input unchanged"),FSourceJob::HashInput(*Input),InputHash);
            TestFalse(TEXT("containment is not voxel ready"),J.IsDone()); TestFalse(TEXT("no voxel snapshot"),J.Snapshot().IsValid());
            if (Input == &Cavity)
            {
                if (ReferenceWork < 0) { ReferenceWork = J.Counters().ContainmentWork; }
                TestEqual(TEXT("identical counted work across pumps"),J.Counters().ContainmentWork,ReferenceWork);
            }
            J.Cancel(); TestEqual(TEXT("containment reservations released"),B->Used(EPool::Voxel),uint64(0));
        }
        for (const FMeshInput* Input : {&Ambiguous,&CoplanarRoots,&VertexRayRoots})
        {
            const TSharedRef<FBudget> B = MakeShared<FBudget>(); FSourceJob J;
            if (!TestTrue(TEXT("three-axis diagonal fixture disjoint"),Prepare(J,B,*Input,PumpSize))) { continue; }
            TestTrue(TEXT("symbolic containment begins"),J.BeginContainmentCertification().Error == EError::None);
            Certify(J,PumpSize);
            TestTrue(TEXT("three-axis diagonal fixture certifies"),J.IsContainmentCertified());
            if (J.CertifiedShells())
            {
                const TArray<FShellContainment>& S = *J.CertifiedShells();
                if (Input == &Ambiguous)
                {
                    TestEqual(TEXT("diagonal cavity depth"),S[1].Depth,1);
                    TestEqual(TEXT("diagonal cavity parent"),S[1].ParentShell,0);
                    TestTrue(TEXT("diagonal cavity orientation"),S[1].bCavity);
                }
                else
                {
                    TestEqual(TEXT("symbolic disjoint root depth"),S[1].Depth,0);
                    TestEqual(TEXT("symbolic disjoint root parent"),S[1].ParentShell,INDEX_NONE);
                    TestFalse(TEXT("symbolic disjoint root not cavity"),S[1].bCavity);
                }
            }
            const int32 FixtureIndex = Input == &Ambiguous ? 0 : Input == &CoplanarRoots ? 1 : 2;
            if (SymbolicReferenceWork[FixtureIndex] < 0) { SymbolicReferenceWork[FixtureIndex] = J.Counters().ContainmentWork; }
            TestEqual(TEXT("symbolic counted work identical across pumps"),J.Counters().ContainmentWork,SymbolicReferenceWork[FixtureIndex]);
            TestFalse(TEXT("symbolic certificate is not voxel ready"),J.IsDone());
            J.Cancel(); TestEqual(TEXT("symbolic reservations released"),B->Used(EPool::Voxel),uint64(0));
        }
        for (const FMeshInput* Input : {&Wrong,&NegativeRoot,&Pinch,&Open,&Nonmanifold,&Touch})
        {
            const TSharedRef<FBudget> B = MakeShared<FBudget>(); FSourceJob J;
            if (Prepare(J,B,*Input,PumpSize)) { J.BeginContainmentCertification(); Certify(J,PumpSize); }
            TestTrue(TEXT("bad geometry rejected"),J.IsFailed());
            TestFalse(TEXT("bad geometry cannot certify"),J.Containment().bVerified);
            if (Input == &Wrong || Input == &NegativeRoot) { TestTrue(TEXT("depth orientation rejection"),J.Error().Error == EError::ReversedEdge); }
            if (Input == &Pinch) { TestTrue(TEXT("pinched topology rejected by contact or vertex link"),J.Error().Error == EError::SelfIntersection || J.Error().Error == EError::NonManifold); }
            if (Input == &Nonmanifold) { TestTrue(TEXT("nonmanifold rejection"),J.Error().Error == EError::NonManifold); }
            if (Input == &Open) { TestTrue(TEXT("open rejection"),J.Error().Error == EError::OpenShell); }
            J.Cancel(); TestEqual(TEXT("rejected reservations released"),B->Used(EPool::Voxel),uint64(0));
        }
        for (int32 Mode = 0; Mode < 4; ++Mode)
        {
            const TSharedRef<FBudget> B = MakeShared<FBudget>(); FSourceJob J;
            FInitialCell Cell; Cell.Coordinate = FIntVector::ZeroValue; Cell.Value.bOccupied = true; Cell.Value.Material = 13;
            TArray<FInitialCell> Cells; Cells.Add(Cell);
            J.BeginClassified(B,Settings,789,Cells);
            while (!J.IsDone() && !J.IsFailed()) { J.Pump(8192); }
            const FSource Previous = J.Snapshot(); const uint64 Baseline = B->Used(EPool::Voxel);
            if (!TestTrue(TEXT("replacement mesh prepared"),Prepare(J,B,Cavity,PumpSize))) { continue; }
            if (Mode == 0) { B->FailReservationAfter(0); }
            J.BeginContainmentCertification(Mode == 1 ? 1 : MaxTriangleTests);
            if (Mode == 2) { J.InjectContainmentFaultAfter(17); }
            if (Mode == 3) { J.Pump(1); J.Cancel(); }
            else { Certify(J,PumpSize); }
            TestFalse(TEXT("failed or cancelled containment has no certificate"),J.Containment().bVerified);
            FCell Saved; Previous->Read(FIntVector::ZeroValue,Saved);
            TestTrue(TEXT("immutable previous payload remains"),Saved.bOccupied && Saved.Material == 13);
            if (Mode != 3) { TestTrue(TEXT("failure retains previous owner output"),J.Snapshot() == Previous); }
            TestEqual(TEXT("failure/cancel returns to shared baseline"),B->Used(EPool::Voxel),Baseline);
        }
    }
    return true;
}


namespace
{
// Independent feasibility oracle: intersect nine halfplanes in barycentric (u,v),
// using int64 Cramer numerators, never SAT, division, tolerance or floating clipping.
// Fixtures are multiples of 1/128 with scaled magnitude <=2048. Products <2^55.
bool SurfaceHalfplaneOracle(const FVector3f& A,const FVector3f& B,const FVector3f& C,
    const FIntVector& Cell)
{
    struct H { int64 U,V,W; }; // U*u+V*v <= W
    H P[9]={{-1,0,0},{0,-1,0},{1,1,1}};
    for (int32 Axis=0;Axis<3;++Axis)
    {
        const int64 X=int64(double(A[Axis])*128),Y=int64(double(B[Axis])*128),Z=int64(double(C[Axis])*128);
        const int64 Low=-1024+32*Cell[Axis],High=Low+32;
        P[3+2*Axis]={Y-X,Z-X,High-X}; P[4+2*Axis]={X-Y,X-Z,X-Low};
    }
    for (int32 I=0;I<9;++I) for (int32 J=I+1;J<9;++J)
    {
        int64 D=P[I].U*P[J].V-P[J].U*P[I].V;
        if (!D) { continue; }
        int64 U=P[I].W*P[J].V-P[J].W*P[I].V;
        int64 V=P[I].U*P[J].W-P[J].U*P[I].W;
        if (D<0) { D=-D; U=-U; V=-V; }
        bool Inside=true;
        for (const H& Q:P) { Inside &= Q.U*U+Q.V*V<=Q.W*D; }
        if (Inside) { return true; }
    }
    return false;
}
}

// R3a-R1 source-authored fixtures; ALL NOTRUN. Independent halfplane oracle.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSurfaceR3a,
    "Game.Runes.Physics.FullRoom.SourceSurfaceR3a",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSurfaceR3a::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FVoxelSettings S; S.Dimensions=FIntVector(64,64,64); S.Origin=FVector3f(-8); S.CellSize=FVector3f(.25f);
    auto Append=[](FMeshInput& M,FMeshInput N,FVector3f Offset,float Scale,bool Reverse)
    {
        const uint32 Base=M.Vertices.Num();
        for (const FSourceVertex& V:N.Vertices) { M.Vertices.Add({V.Position*Scale+Offset}); }
        for (FSourceTriangle T:N.Triangles)
        { if (Reverse) { Swap(T.B,T.C); } T.A+=Base; T.B+=Base; T.C+=Base; M.Triangles.Add(T); }
    };
    FMeshInput Boundary=TetraFixture(); // faces on lattice planes; closed cells on BOTH sides.
    FMeshInput Sliver=TetraFixture(); Sliver.LocalToWorld.SetScale3D(FVector3f(1,.125f,.125f));
    FMeshInput Concave=ConcaveFixture();
    FMeshInput Cavity=Concave; Append(Cavity,TetraFixture(),FVector3f(.25f),.125f,true);
    FMeshInput Mirrored=Cavity; Mirrored.LocalToWorld.SetScale3D(FVector3f(-2,3,.5f));
    Mirrored.LocalToWorld.SetTranslation(FVector3f(-1,-2,1));
    FMeshInput Rotated=Sliver; Rotated.LocalToWorld=FTransform3f::Identity;
    for (auto& V:Rotated.Vertices)
    { const FVector3f P=V.Position; V.Position=FVector3f((P.X-P.Y)*.5f,(P.X+P.Y)*.5f,P.Z*.125f)+FVector3f(.125f,-.375f,.625f); }
    const FMeshInput* Inputs[]={&Boundary,&Sliver,&Concave,&Cavity,&Mirrored,&Rotated};
    auto Prepare=[&S](FSourceJob& J,const TSharedRef<FBudget>& B,const FMeshInput& M,int32 PumpSize)
    {
        FSourceJob* Owner=nullptr; if (J.Begin(B,M,S,3,Owner).Error!=EError::None || !PumpTopology(J,PumpSize)) { return false; }
        if (J.BeginGeometryPreparation().Error!=EError::None) { return false; }
        for (int64 G=0; !J.IsBvhReady()&&!J.IsFailed()&&G<MaxTriangleTests; ++G) { J.Pump(PumpSize); }
        if (J.BeginIntersectionCertification().Error!=EError::None) { return false; }
        for (int64 G=0; !J.IsIntersectionCertified()&&!J.IsFailed()&&G<MaxTriangleTests; ++G) { J.Pump(PumpSize); }
        if (J.BeginContainmentCertification().Error!=EError::None) { return false; }
        for (int64 G=0; !J.IsContainmentCertified()&&!J.IsFailed()&&G<MaxTriangleTests; ++G) { J.Pump(PumpSize); }
        return J.IsContainmentCertified()&&!J.IsFailed();
    };
    auto Finish=[this](FSourceJob& J,int32 PumpSize)
    {
        for (int64 G=0; !J.IsSurfaceMarked()&&!J.IsFailed()&&G<MaxTriangleTests; ++G)
        {
            TestFalse(TEXT("partial evidence hidden"),J.SurfaceEvidence().bConservativeComplete);
            TestTrue(TEXT("partial incidences hidden"),J.SurfaceReferences()==nullptr);
            TestTrue(TEXT("pump succeeds"),J.Pump(PumpSize).Error==EError::None || J.IsFailed());
            TestTrue(TEXT("elementary pump cap"),J.Counters().PumpUnits<=PumpSize);
        }
    };
    int64 Work[6]={-1,-1,-1,-1,-1,-1}; TArray<FSurfaceReference> Reference[6];
    for (int32 ModeSize:{1,17,8192,-8192})
    {
        const int32 PumpSize=FMath::Abs(ModeSize);
        for (int32 Fixture=0; Fixture<6; ++Fixture)
        {
            auto B=MakeShared<FBudget>(); FSourceJob J;
            if (!TestTrue(TEXT("fixture certificates"),Prepare(J,B,*Inputs[Fixture],PumpSize))) { continue; }
            const FSourceIdentity Identity=J.Identity(); const auto Vertices=J.PreparedVerticesMeters();
            const auto Triangles=J.PreparedTriangles(); const auto Shells=J.ShellAssignments();
            if (ModeSize<0) { J.ExhaustiveSurfaceBoundsForTest(); }
            TestTrue(TEXT("surface begins"),J.BeginSurfaceMarking().Error==EError::None); Finish(J,PumpSize);
            if (!TestTrue(TEXT("surface evidence terminal"),J.IsSurfaceMarked())) { continue; }
            TestFalse(TEXT("not voxelReady"),J.IsDone()); TestFalse(TEXT("no source publication"),J.Snapshot().IsValid());
            TestTrue(TEXT("certificates retained"),J.IsContainmentCertified()&&J.Topology().bGeometryIntersectionVerified);
            TestTrue(TEXT("immutable provenance"),J.Identity()==Identity&&J.SurfaceEvidence().Identity==Identity&&Vertices==J.PreparedVerticesMeters()&&Shells==J.ShellAssignments());
            TestTrue(TEXT("exhaustive exact overlap certificate"),J.SurfaceEvidence().bExactOverlapVerified);
            const auto& Refs=*J.SurfaceReferences();
            if (Work[Fixture]<0) { Work[Fixture]=J.Counters().SurfaceWork; Reference[Fixture]=Refs; }
            if (ModeSize>0) { TestEqual(TEXT("Pump1/17/8192 identical work"),J.Counters().SurfaceWork,Work[Fixture]); }
            else { TestTrue(TEXT("binary bounds reduce charged work against exhaustive"),J.Counters().SurfaceWork>Work[Fixture]); }
            TestTrue(TEXT("nonempty surface comparison"),Refs.Num()>0);
            TestEqual(TEXT("same reference count"),Refs.Num(),Reference[Fixture].Num());
            for (int32 R=0; R<Refs.Num()&&R<Reference[Fixture].Num(); ++R)
            { TestTrue(TEXT("identical incidence IDs/order"),Refs[R].Triangle==Reference[Fixture][R].Triangle&&Refs[R].Next==Reference[Fixture][R].Next); }
            int32 Count=0; bool Mixed=false;
            // Exhaustive TEST oracle is not production. All operands here are exact dyadics with small exponents.
            for (int32 Z=0;Z<64;++Z) for (int32 Y=0;Y<64;++Y) for (int32 X=0;X<64;++X)
            {
                const FIntVector C(X,Y,Z); const FSurfaceCell* Cell=J.SurfaceCell(C);
                for (int32 T=0;T<Triangles.Num();++T)
                {
                    const auto& Tri=Triangles[T];
                    const bool Expected=SurfaceHalfplaneOracle(Vertices[Tri.A],Vertices[Tri.B],Vertices[Tri.C],C);
                    bool Found=false;
                    for (int32 R=Cell?Cell->FirstReference:INDEX_NONE,Guard=0; R!=INDEX_NONE&&Guard<=Refs.Num();++Guard)
                    { if (R<0||R>=Refs.Num()) { AddError(TEXT("invalid reference")); break; } Found|=Refs[R].Triangle==T; R=Refs[R].Next; }
                    TestEqual(TEXT("exact halfplane feasibility contact oracle"),Found,Expected);
                }
                if (Cell&&Cell->FirstReference!=INDEX_NONE)
                {
                    ++Count; TestFalse(TEXT("exact surface is not unresolved"),Cell->bNeedsExactRefinement);
                    Mixed|=Cell->bMixedShell;
                    if (Cell->bMixedShell) { TestEqual(TEXT("no guessed shell"),Cell->Shell,INDEX_NONE); }
                    if (Cell->bMixedMaterial) { TestEqual(TEXT("mixed material sentinel only"),Cell->Material,uint8(0)); }
                }
            }
            TestEqual(TEXT("candidate count"),Count,J.SurfaceEvidence().CandidateCells);
            if (Fixture==3) { TestTrue(TEXT("cavity coarse cells retain mixed shells"),Mixed); }
            if (Fixture==0)
            {
                const auto* Both=J.SurfaceCell(FIntVector(31,32,32));
                TestTrue(TEXT("boundary on negative-side closed cell"),Both&&Both->FirstReference!=INDEX_NONE);
                // Triangle3 AABB covers (.75,.75,.75) cell although plane x+y+z=1 misses it.
                const auto* FalsePositive=J.SurfaceCell(FIntVector(35,35,35)); bool Found=false;
                for (int32 R=FalsePositive?FalsePositive->FirstReference:INDEX_NONE;R!=INDEX_NONE;R=Refs[R].Next) { Found|=Refs[R].Triangle==3; }
                TestFalse(TEXT("off-triangle AABB false positive rejected before storage"),Found);
            }
            J.Cancel(); TestEqual(TEXT("cleanup"),B->Used(EPool::Voxel),uint64(0));
        }
        for (int32 Mode=0;Mode<7;++Mode)
        {
            auto B=MakeShared<FBudget>(); FSourceJob J; FInitialCell C;
            C.Coordinate=FIntVector::ZeroValue; C.Value.bOccupied=true; C.Value.Material=13;
            TArray<FInitialCell> Cells; Cells.Add(C); J.BeginClassified(B,S,123,Cells);
            while (!J.IsDone()&&!J.IsFailed()) { J.Pump(8192); }
            const FSource Prior=J.Snapshot(); const uint64 Baseline=B->Used(EPool::Voxel);
            if (!TestTrue(TEXT("prior-source replacement certificates"),Prepare(J,B,Cavity,PumpSize))) { continue; }
            const auto V=J.PreparedVerticesMeters(); const auto I=J.Identity();
            if (Mode==0) { B->FailReservationAfter(0); }
            if (Mode==6) { TestTrue(TEXT("invalid cap nonmutating"),J.BeginSurfaceMarking(MaxTriangleTests,RuneRoomSparseVoxel::MaxCells+1).Error==EError::Capacity); }
            else
            {
                J.BeginSurfaceMarking(Mode==1?1:MaxTriangleTests,Mode==2?1:RuneRoomSparseVoxel::MaxCells);
                if (Mode==3) { J.InjectSurfaceFaultAfter(17); }
                if (Mode==4) { J.Pump(1); J.Cancel(); }
                else { if (Mode==5) { B->FailReservationAfter(0); } Finish(J,PumpSize); }
                TestFalse(TEXT("failed staging no evidence"),J.SurfaceEvidence().bConservativeComplete);
                if (Mode!=4)
                {
                    TestTrue(TEXT("failure terminal"),J.IsFailed());
                    TestTrue(TEXT("failure retains geometry certificates and owner output"),V==J.PreparedVerticesMeters()&&J.Identity()==I&&J.IsContainmentCertified()&&J.Snapshot()==Prior);
                }
            }
            FCell Saved; Prior->Read(FIntVector::ZeroValue,Saved);
            TestTrue(TEXT("prior payload immutable"),Saved.bOccupied&&Saved.Material==13);
            J.Cancel(); TestEqual(TEXT("staging cleanup shared baseline"),B->Used(EPool::Voxel),Baseline);
        }
    }
    FSourceJob Empty; TestTrue(TEXT("missing certificates rejected"),Empty.BeginSurfaceMarking().Error==EError::InvalidState);
    return true;
}

// ALL NOTRUN. Direct SAT seam exercises production cursor through ordinary Pump.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSurfaceExactContactsR1,
    "Game.Runes.Physics.FullRoom.SourceSurfaceExactContactsR1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSurfaceExactContactsR1::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    const TArray<TArray<FVector3f>> Cases={
        {{0,0,0},{1,0,0},{0,1,0}}, // axis-parallel face, zero cross axes
        {{0,0,0},{1,0,0},{0,1.f/128,1.f/128}}, // sliver
        {{0,0,0},{1,0,0},{2,0,0}}, // collinear, zero normal
        {{0,0,0},{0,0,0},{0,0,0}}, // point, all zero edge axes
        {{0,0,1},{0,1,0},{1,0,0}}, // broad AABB off-plane false positive
        {{-8,-8,7.75f},{-8,7.75f,-8},{7.75f,-8,-8}} // domain-wide diagonal AABB
    };
    const FIntVector Cells[]={FIntVector(31,31,31),FIntVector(32,32,31),FIntVector(35,35,35),FIntVector(31,32,32)};
    for (const auto& V:Cases)
    {
        FIntVector Low,High; int64 OptimizedWork=0;
        for (bool Exhaustive:{false,true})
        {
            auto B=MakeShared<FBudget>(); FSourceJob J;
            TestEqual(TEXT("bounds seam begin"),FContactSchedulerTestAccess::BeginSurfaceCell(J,B,V,Cells[0]).Error,EError::None);
            FContactSchedulerTestAccess::BeginBounds(J,Exhaustive);
            for (int64 G=0;G<MaxTriangleTests&&!J.IsFailed()&&!FContactSchedulerTestAccess::BoundsReady(J);++G)
            { J.Pump(1); }
            TestTrue(TEXT("bounds finish for boundary thin point collinear diagonal"),FContactSchedulerTestAccess::BoundsReady(J));
            if (!Exhaustive)
            { Low=FContactSchedulerTestAccess::BoundsLow(J); High=FContactSchedulerTestAccess::BoundsHigh(J); OptimizedWork=J.Counters().SurfaceWork; }
            else
            {
                TestTrue(TEXT("degenerate conservative low matches exhaustive"),Low==FContactSchedulerTestAccess::BoundsLow(J));
                TestTrue(TEXT("degenerate conservative high matches exhaustive"),High==FContactSchedulerTestAccess::BoundsHigh(J));
                TestTrue(TEXT("bounds charged work reduced"),OptimizedWork<J.Counters().SurfaceWork);
            }
            J.Cancel(); TestEqual(TEXT("bounds seam cleanup"),B->Used(EPool::Voxel),uint64(0));
        }
    }
    for (const auto& V:Cases) for (const FIntVector& C:Cells)
    {
        int64 Work=-1; int32 Count=-1;
        for (int32 Size:{1,17,8192})
        {
            auto B=MakeShared<FBudget>(); FSourceJob J;
            TestEqual(TEXT("SAT seam begin"),FContactSchedulerTestAccess::BeginSurfaceCell(J,B,V,C).Error,EError::None);
            for (int64 G=0;!FContactSchedulerTestAccess::SurfaceCellFinished(J)&&G<MaxTriangleTests;++G)
            {
                J.Pump(Size); TestTrue(TEXT("persistent pump cap"),J.Counters().PumpUnits<=Size);
                if (!J.IsSurfaceMarked()) { TestFalse(TEXT("preterminal seam exact flag hidden"),J.SurfaceEvidence().bExactOverlapVerified); }
            }
            TestFalse(TEXT("SAT seam failure"),J.IsFailed());
            const int32 N=FContactSchedulerTestAccess::SurfaceReferenceCount(J);
            TestEqual(TEXT("independent halfplane oracle"),N,SurfaceHalfplaneOracle(V[0],V[1],V[2],C)?1:0);
            if (Work<0) { Work=J.Counters().SurfaceWork; Count=N; }
            TestEqual(TEXT("seam work invariant"),J.Counters().SurfaceWork,Work); TestEqual(TEXT("seam storage invariant"),N,Count);
            J.Cancel(); TestEqual(TEXT("seam cleanup"),B->Used(EPool::Voxel),uint64(0));
        }
    }
    return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomMembershipR3b1,
    "Game.Runes.Physics.FullRoom.SourceMembershipR3b1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomMembershipR3b1::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FMeshInput Cube; Cube.Units=TEXT("m");
    Cube.Vertices={{{0,0,0}},{{2,0,0}},{{2,2,0}},{{0,2,0}},{{0,0,2}},{{2,0,2}},{{2,2,2}},{{0,2,2}}};
    Cube.Triangles={{0,2,1,2},{0,3,2,3},{4,5,6,4},{4,6,7,5},{0,1,5,6},{0,5,4,7},
        {1,2,6,8},{1,6,5,9},{2,3,7,10},{2,7,6,11},{3,0,4,12},{3,4,7,13}};
    auto Append=[](FMeshInput& M,const FMeshInput& N,float Scale,FVector3f Offset,bool Reverse)
    {
        const uint32 Base=M.Vertices.Num();
        for (const FSourceVertex& V:N.Vertices) { M.Vertices.Add({V.Position*Scale+Offset}); }
        for (FSourceTriangle T:N.Triangles)
        { if (Reverse) { Swap(T.B,T.C); } T.A+=Base; T.B+=Base; T.C+=Base; M.Triangles.Add(T); }
    };
    FMeshInput Nested=Cube; Append(Nested,Cube,.5f,FVector3f(.5f),true);
    Append(Nested,Cube,.25f,FVector3f(.75f),false);
    FMeshInput Separate=Nested; Append(Separate,Cube,.5f,FVector3f(3,0,0),false);
    FMeshInput Negative=Nested; Negative.LocalToWorld.SetScale3D(FVector3f(-1,2,.5f));
    Negative.LocalToWorld.SetTranslation(FVector3f(2,0,0));
    const FMeshInput Concave=ConcaveFixture();
    const FMeshInput* Fixtures[]={&Cube,&Nested,&Separate,&Negative,&Concave};
    auto Prepare=[](FSourceJob& J,const TSharedRef<FBudget>& B,const FMeshInput& M,const FVoxelSettings& S,int32 Size)
    {
        FSourceJob* Owner=nullptr;
        if (J.Begin(B,M,S,1,Owner).Error!=EError::None || !PumpTopology(J,Size)) { return false; }
        if (J.BeginGeometryPreparation().Error!=EError::None) { return false; }
        for (int64 G=0; !J.IsBvhReady()&&!J.IsFailed()&&G<MaxTriangleTests; ++G) { J.Pump(Size); }
        if (J.BeginIntersectionCertification().Error!=EError::None) { return false; }
        for (int64 G=0; !J.IsIntersectionCertified()&&!J.IsFailed()&&G<MaxTriangleTests; ++G) { J.Pump(Size); }
        if (J.BeginContainmentCertification().Error!=EError::None) { return false; }
        for (int64 G=0; !J.IsContainmentCertified()&&!J.IsFailed()&&G<MaxTriangleTests; ++G) { J.Pump(Size); }
        if (J.BeginSurfaceMarking().Error!=EError::None) { return false; }
        for (int64 G=0; !J.IsSurfaceMarked()&&!J.IsFailed()&&G<MaxTriangleTests; ++G) { J.Pump(Size); }
        return J.IsSurfaceMarked();
    };
    auto Box=[](FIntVector P,int32 Low,int32 High)
    {
        if (P.X<Low||P.Y<Low||P.Z<Low||P.X>High||P.Y>High||P.Z>High) { return 0; }
        return P.X==Low||P.Y==Low||P.Z==Low||P.X==High||P.Y==High||P.Z==High ? 2 : 1;
    };
    int64 Work[5]={-1,-1,-1,-1,-1};
    for (int32 Size:{1,17,8192}) for (int32 F=0;F<5;++F)
    {
        FVoxelSettings S; S.Origin=FVector3f(-.25f); S.CellSize=FVector3f(.5f);
        S.Dimensions=FIntVector(F==2?10:6,F==3?10:6,6);
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if (!TestTrue(TEXT("membership real prerequisite certificates"),Prepare(J,B,*Fixtures[F],S,Size))) { continue; }
        const auto Identity=J.Identity(); const auto Vertices=J.PreparedVerticesMeters(); const auto Assignments=J.ShellAssignments();
        TestEqual(TEXT("membership begins"),J.BeginCellMembership().Error,EError::None);
        for (int64 G=0; !J.IsMembershipCertified()&&!J.IsFailed()&&G<MaxTriangleTests; ++G)
        {
            TestTrue(TEXT("partial cell view hidden"),J.CellMembership(FIntVector::ZeroValue)==nullptr);
            TestFalse(TEXT("no partial membership flag"),J.MembershipEvidence().bVerified);
            J.Pump(Size); TestTrue(TEXT("actual membership pump cap"),J.Counters().PumpUnits<=Size);
            TestFalse(TEXT("membership never voxel ready"),J.IsDone());
        }
        if (!TestTrue(TEXT("membership checkpoint reached"),J.IsMembershipCertified())) { continue; }
        for (int32 Z=0;Z<S.Dimensions.Z;++Z) for (int32 Y=0;Y<S.Dimensions.Y;++Y) for (int32 X=0;X<S.Dimensions.X;++X)
        {
            const FIntVector C(X,Y,Z); FIntVector P(4*X,4*Y,4*Z);
            if (F==3) { P=FIntVector(16-P.X,P.Y/2,P.Z*2); }
            ECenterRegion Expected=ECenterRegion::Exterior; int32 Depth=INDEX_NONE;
            if (F==4)
            {
                const bool Closed=P.X>=0&&P.Y>=0&&P.Z>=0&&P.X<=16&&P.Y<=16&&P.Z<=8&&(P.X<=8||P.Y<=8);
                const bool Strict=P.X>0&&P.Y>0&&P.Z>0&&P.X<16&&P.Y<16&&P.Z<8&&(P.X<8||P.Y<8);
                Expected=!Closed?ECenterRegion::Exterior:Strict?ECenterRegion::Solid:ECenterRegion::Boundary;
                if (Closed) { Depth=0; }
            }
            else
            {
                int32 R=Box(P,0,16); if (R) { Depth=0; Expected=R==2?ECenterRegion::Boundary:ECenterRegion::Solid; }
                if (F>0)
                {
                    R=Box(P,4,12); if (R) { Depth=1; Expected=R==2?ECenterRegion::Boundary:ECenterRegion::Cavity; }
                    R=Box(P,6,10); if (R) { Depth=2; Expected=R==2?ECenterRegion::Boundary:ECenterRegion::Solid; }
                    if (F==2) { R=Box(P-FIntVector(24,0,0),0,8); if (R) { Depth=0; Expected=R==2?ECenterRegion::Boundary:ECenterRegion::Solid; } }
                }
            }
            const FCellMembership* Cell=J.CellMembership(C);
            if (!TestTrue(TEXT("terminal cell view"),Cell!=nullptr)) { continue; }
            TestEqual(TEXT("independent integer region oracle"),Cell->Region,Expected);
            TestEqual(TEXT("deepest relevant depth"),Cell->Depth,Depth);
            TestTrue(TEXT("material ambiguity never guessed"),Cell->bMaterialUnresolved);
            if (Expected==ECenterRegion::Boundary)
            { TestTrue(TEXT("face edge vertex true evidence"),Cell->BoundaryReferences>0&&Cell->BoundaryTriangle>=0&&J.SurfaceCell(C)!=nullptr); }
        }
        if (Work[F]<0) { Work[F]=J.Counters().MembershipWork; }
        TestEqual(TEXT("actual Pump1/17/8192 work consistency"),J.Counters().MembershipWork,Work[F]);
        TestTrue(TEXT("certificates and provenance retained"),J.IsSurfaceMarked()&&J.IsContainmentCertified()&&J.Topology().bGeometryIntersectionVerified&&
            J.Identity()==Identity&&J.PreparedVerticesMeters()==Vertices&&J.ShellAssignments()==Assignments);
        TestFalse(TEXT("no snapshot publication"),J.Snapshot().IsValid());
    }
    for (int32 Size:{1,17,8192}) for (int32 Mode=0;Mode<4;++Mode)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J; FVoxelSettings S;
        S.Origin=FVector3f(-.25f); S.CellSize=FVector3f(.5f); S.Dimensions=FIntVector(6);
        FInitialCell Prior; Prior.Coordinate=FIntVector::ZeroValue; Prior.Value.bOccupied=true; Prior.Value.Material=23;
        TArray<FInitialCell> Cells; Cells.Add(Prior); J.BeginClassified(B,S,999,Cells);
        while (!J.IsDone()&&!J.IsFailed()) { J.Pump(8192); }
        const FSource Previous=J.Snapshot();
        if (!TestTrue(TEXT("failure fixture prerequisites"),Prepare(J,B,Cube,S,Size))) { continue; }
        const uint64 Baseline=B->Used(EPool::Voxel); const auto Identity=J.Identity();
        if (Mode==0) { B->FailReservationAfter(0); }
        J.BeginCellMembership(Mode==1?1:MaxTriangleTests);
        if (Mode==2) { J.InjectMembershipFaultAfter(17); }
        if (Mode==3) { J.Pump(1); J.Cancel(); }
        else { for (int64 G=0;!J.IsFailed()&&G<MaxTriangleTests;++G) { J.Pump(Size); } }
        TestTrue(TEXT("failed/cancelled membership is explicit"),J.IsFailed());
        TestFalse(TEXT("failure no membership certificate"),J.IsMembershipCertified());
        TestTrue(TEXT("membership staging returned to baseline"),B->Used(EPool::Voxel)==Baseline);
        TestTrue(TEXT("failure/cancel certificates identity and prior output preserved"),J.IsSurfaceMarked()&&J.IsContainmentCertified()&&
            J.Topology().bGeometryIntersectionVerified&&J.Identity()==Identity&&J.Snapshot()==Previous);
        FCell Saved; Previous->Read(FIntVector::ZeroValue,Saved);
        TestTrue(TEXT("previous immutable payload preserved"),Saved.bOccupied&&Saved.Material==23);
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomVoxelSource
{
struct FMembershipBvhTestAccess
{
    static RuneRoomVoxelSource::FResult Setup(FSourceJob& J, const TSharedRef<RuneRoomSparseVoxel::FBudget>& B,
        const TArray<FVector3f>& V, const TArray<FSourceTriangle>& T, const FVector3f& Origin, const FVector3f& H)
    {
        J.Budget=B; J.OwnerThread=FPlatformTLS::GetCurrentThreadId();
        J.Voxel.Origin=Origin; J.Voxel.CellSize=H; J.Voxel.Dimensions=FIntVector(1,1,1);
        J.WorldVertices=V; J.WorkTriangles=T;
        J.ShellAudits.SetNum(1); J.ContainmentShells.Add({INDEX_NONE,0,false});
        J.TopologyValue.bGeometryIntersectionVerified=true; J.ContainmentValue.bVerified=true;
        J.SurfaceValue.bExactOverlapVerified=J.SurfaceValue.bConservativeComplete=true;
        J.ContainmentValue.Identity=J.SurfaceValue.Identity=J.IdentityValue;
        FBvhNode Root; Root.Left=1; Root.Right=2; J.Nodes.Add(Root);
        for (int32 I=0; I<T.Num(); ++I)
        {
            J.TriangleOrder.Add(I); J.TriangleShell.Add(0);
            FBvhNode N; N.First=I; N.Count=1;
            N.Bounds+=V[T[I].A]; N.Bounds+=V[T[I].B]; N.Bounds+=V[T[I].C];
            J.Nodes.Add(N); J.Nodes[0].Bounds+=N.Bounds;
        }
        J.RootNode=0; J.Stage=EStage::SurfaceMarked;
        return J.BeginCellMembership();
    }
    static RuneRoomVoxelSource::FResult SetupLattice(FSourceJob& J, const TSharedRef<RuneRoomSparseVoxel::FBudget>& B,
        const TArray<FVector3f>& V, const TArray<FSourceTriangle>& T, const FVoxelSettings& Settings)
    {
        J.Budget=B; J.OwnerThread=FPlatformTLS::GetCurrentThreadId(); J.Voxel=Settings;
        J.WorldVertices=V; J.WorkTriangles=T;
        J.ShellAudits.SetNum(1); J.ContainmentShells.Add({INDEX_NONE,0,false});
        J.TopologyValue.bGeometryIntersectionVerified=true; J.ContainmentValue.bVerified=true;
        J.SurfaceValue.bExactOverlapVerified=J.SurfaceValue.bConservativeComplete=true;
        J.ContainmentValue.Identity=J.SurfaceValue.Identity=J.IdentityValue;
        for (int32 I=0; I<T.Num(); ++I) { J.TriangleOrder.Add(I); J.TriangleShell.Add(0); }
        BuildNode(J,0,T.Num()); J.RootNode=0; J.Stage=EStage::SurfaceMarked;
        return J.BeginCellMembership();
    }
    static int32 BuildNode(FSourceJob& J, int32 First, int32 Count)
    {
        const int32 ID=J.Nodes.AddDefaulted(); J.Nodes[ID].First=First;
        for (int32 I=First; I<First+Count; ++I)
        {
            const FSourceTriangle& T=J.WorkTriangles[J.TriangleOrder[I]];
            J.Nodes[ID].Bounds+=J.WorldVertices[T.A]; J.Nodes[ID].Bounds+=J.WorldVertices[T.B];
            J.Nodes[ID].Bounds+=J.WorldVertices[T.C];
        }
        if (Count==1) { J.Nodes[ID].Count=1; }
        else
        {
            const int32 Left=BuildNode(J,First,Count/2);
            const int32 Right=BuildNode(J,First+Count/2,Count-Count/2);
            J.Nodes[ID].Left=Left; J.Nodes[ID].Right=Right;
        }
        return ID;
    }
    static void SelectCell(FSourceJob& J, const FIntVector& Cell)
    {
        check(J.MembershipPhase==FSourceJob::EMembershipPhase::Center);
        J.MembershipCellIndex=Cell.X+J.Voxel.Dimensions.X*(Cell.Y+J.Voxel.Dimensions.Y*Cell.Z);
        J.MembershipPC=0; J.MembershipTraceCountForTest=0;
    }
    static bool Cleared(const FSourceJob& J)
    { return J.MembershipPhase==FSourceJob::EMembershipPhase::Center; }
    static bool CellFinished(const FSourceJob& J)
    { return J.MembershipPhase==FSourceJob::EMembershipPhase::Store; }
    static bool DecisionPending(const FSourceJob& J)
    { return J.MembershipPhase==FSourceJob::EMembershipPhase::Decide; }
    static int32 Triangle(const FSourceJob& J) { return J.MembershipTriangle; }
    static uint8 Parity(const FSourceJob& J) { return J.MembershipParity[0]; }
    static const FCellMembership& RawCell(const FSourceJob& J) { return J.MembershipCells[J.MembershipCellIndex]; }
    static ECenterRegion Region(const FSourceJob& J)
    { return RawCell(J).BoundaryReferences ? ECenterRegion::Boundary : J.MembershipParity[0] ? ECenterRegion::Solid : ECenterRegion::Exterior; }
    static void NextSelected(FSourceJob& J)
    { J.MembershipPhase=FSourceJob::EMembershipPhase::Center; J.MembershipPC=0; }
    static bool BoundsCandidate(const FBvhNode& N, const FVector3d& P)
    {
        bool Boundary=true, Ray=P.X<double(N.Bounds.Max.X);
        for (int32 A=0; A<3; ++A)
        {
            Boundary &= P[A]>=double(N.Bounds.Min[A]) && P[A]<=double(N.Bounds.Max[A]);
            if (A) { Ray &= P[A]>=double(N.Bounds.Min[A]) && P[A]<double(N.Bounds.Max[A]); }
        }
        return Boundary || Ray;
    }
    static int32 ExpectedAttempts(const FSourceJob& J, const FVector3d& P)
    {
        if (!BoundsCandidate(J.Nodes[0],P)) { return 0; }
        return int32(BoundsCandidate(J.Nodes[1],P))+int32(BoundsCandidate(J.Nodes[2],P));
    }
    static void Exhaustive(FSourceJob& J)
    {
        J.Nodes.SetNum(1); J.Nodes[0].First=0; J.Nodes[0].Count=J.WorkTriangles.Num();
        J.Nodes[0].Left=J.Nodes[0].Right=INDEX_NONE;
    }
    static void InvalidChildren(FSourceJob& J) { J.Nodes[0].Right=J.Nodes[0].Left; }
    static RuneRoomVoxelSource::FResult Balanced(FSourceJob& J, const TSharedRef<RuneRoomSparseVoxel::FBudget>& B)
    {
        J.Budget=B; J.OwnerThread=FPlatformTLS::GetCurrentThreadId();
        J.Voxel.Origin=FVector3f::ZeroVector; J.Voxel.CellSize=FVector3f(1); J.Voxel.Dimensions=FIntVector(1,1,1);
        J.WorldVertices={{1,0,0},{1,1,0},{1,0,1}};
        J.WorkTriangles.SetNumUninitialized(MaxTriangles); J.TriangleOrder.SetNumUninitialized(MaxTriangles);
        J.TriangleShell.SetNumUninitialized(MaxTriangles); J.Nodes.SetNum(8191);
        for (int32 I=0; I<MaxTriangles; ++I)
        { J.WorkTriangles[I]={0,1,2,3}; J.TriangleOrder[I]=I^0x5555; J.TriangleShell[I]=0; }
        for (int32 I=0; I<8191; ++I)
        {
            int32 Level=0, LevelBase=0;
            while (I>=2*LevelBase+1) { LevelBase=2*LevelBase+1; ++Level; }
            FBvhNode& N=J.Nodes[I]; N.Bounds=FBox3f(FVector3f(1,0,0),FVector3f(1,1,1));
            N.First=(I-LevelBase)*(MaxTriangles>>Level);
            N.Count=Level==12 ? 8 : 0;
            N.Left=Level==12 ? INDEX_NONE : 2*I+1; N.Right=Level==12 ? INDEX_NONE : 2*I+2;
        }
        J.ShellAudits.SetNum(1); J.ContainmentShells.Empty(); J.ContainmentShells.Add({INDEX_NONE,0,false});
        J.TopologyValue.bGeometryIntersectionVerified=true; J.ContainmentValue.bVerified=true;
        J.SurfaceValue.bExactOverlapVerified=J.SurfaceValue.bConservativeComplete=true;
        J.ContainmentValue.Identity=J.SurfaceValue.Identity=J.IdentityValue;
        J.RootNode=0; J.Stage=EStage::SurfaceMarked;
        return J.BeginCellMembership(4ll*1024*1024);
    }
    static void Trace(FSourceJob& J, TArray<int32>& Buffer, bool EnumerateOnly)
    {
        J.MembershipTraceForTest=Buffer.GetData(); J.MembershipTraceCapacityForTest=Buffer.Num();
        J.bMembershipEnumerateOnlyForTest=EnumerateOnly;
    }
    static bool EnumerationDone(const FSourceJob& J) { return J.bMembershipEnumerationDoneForTest; }
    static int32 TraceCount(const FSourceJob& J) { return J.MembershipTraceCountForTest; }
    static int32 HighWater(const FSourceJob& J) { return J.MembershipStackHighWaterForTest; }
    static void InvalidLeaf(FSourceJob& J) { J.Nodes[8190].Count=9; }
    static void WorkLimit(FSourceJob& J, int64 Limit) { J.MembershipLimit=Limit; }
    static bool ArmStructuralFault(FSourceJob& J, int32 Kind)
    {
        if (Kind==0 && J.MembershipPhase==FSourceJob::EMembershipPhase::PushRight)
        { J.MembershipStackSize=FSourceJob::MembershipStackCapacity; return true; }
        if (Kind==1 && J.MembershipPhase==FSourceJob::EMembershipPhase::Node && J.MembershipStackSize>0)
        { J.MembershipStack[J.MembershipStackSize-1].Y=13; return true; }
        return false;
    }
    static int32 StackCapacity() { return FSourceJob::MembershipStackCapacity; }
    static int32 MaxDepth() { return FSourceJob::MembershipMaxDepth; }
};
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomMembershipBvhR1,
    "Game.Runes.Physics.FullRoom.SourceMembershipBvhR1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomMembershipBvhR1::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    struct FOracleCase
    {
        TArray<FVector3f> Vertices;
        FVector3f Origin, Size;
        ECenterRegion Region;
        int32 BoundaryReferences, ContributionMask;
    };
    const FOracleCase Cases[]={
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x0.0p+0f,0x1.0000000000000p-2f,0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Solid,0,1},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x1.8000000000000p-1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Boundary,1,1},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x1.8000000000000p-1f,0x1.c000000000000p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Exterior,0,0},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x1.8000000000000p-1f,-0x1.0000000000000p-2f,-0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Boundary,2,3},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x0.0p+0f,0x1.c000000000000p+0f,0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Exterior,0,0},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x0.0p+0f,-0x1.0000000000000p-1f,0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Exterior,0,0},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-25f,0x1.0000000000000p-1f),ECenterRegion::Exterior,0,0},
        {{FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(-0x1.0000000000000p-1f,0x1.0000000000000p-2f,0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Exterior,0,0},
        {{FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(-0x1.4000000000000p+0f,0x1.0000000000000p-2f,0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Boundary,1,1},
        {{FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(-0x1.4000000000000p+0f,-0x1.0000000000000p-2f,-0x1.0000000000000p-2f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Boundary,2,3},
        {{FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p+1f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(-0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(-0x1.a000000000000p+1f,0x1.6000000000000p+1f,0x1.6000000000000p+1f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-1f),ECenterRegion::Exterior,0,0},
        {{FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x1.0000000000000p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x1.0000000000000p+3f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+2f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+0f,0x0.0p+0f)},FVector3f(0x0.0p+0f,0x1.0000000000000p-3f,0x1.0000000000000p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p-2f,0x1.0000000000000p+1f),ECenterRegion::Solid,0,1},
        {{FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x1.0000000000000p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x1.0000000000000p+3f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+2f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+0f,0x0.0p+0f)},FVector3f(0x1.8000000000000p+0f,0x1.0000000000000p-3f,0x1.0000000000000p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p-2f,0x1.0000000000000p+1f),ECenterRegion::Boundary,1,1},
        {{FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x1.0000000000000p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x1.0000000000000p+3f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+2f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+0f,0x0.0p+0f)},FVector3f(0x1.8000000000000p+0f,-0x1.0000000000000p-3f,-0x1.0000000000000p+0f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p-2f,0x1.0000000000000p+1f),ECenterRegion::Boundary,2,3},
        {{FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x1.0000000000000p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x1.0000000000000p+3f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+2f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+0f,0x0.0p+0f)},FVector3f(0x1.6000000000000p+2f,0x1.6000000000000p+0f,0x1.6000000000000p+3f),FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p-2f,0x1.0000000000000p+1f),ECenterRegion::Exterior,0,0},
        {{FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x1.0000000000000p-59f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x1.0000000000000p-59f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-59f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p-59f,0x0.0p+0f)},FVector3f(0x0.0p+0f,0x1.0000000000000p-62f,0x1.0000000000000p-62f),FVector3f(0x1.0000000000000p-61f,0x1.0000000000000p-61f,0x1.0000000000000p-61f),ECenterRegion::Solid,0,1},
        {{FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x1.0000000000000p-59f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x1.0000000000000p-59f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-59f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p-59f,0x0.0p+0f)},FVector3f(0x1.8000000000000p-61f,0x1.0000000000000p-62f,0x1.0000000000000p-62f),FVector3f(0x1.0000000000000p-61f,0x1.0000000000000p-61f,0x1.0000000000000p-61f),ECenterRegion::Boundary,1,1},
        {{FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x1.0000000000000p-59f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x1.0000000000000p-59f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-59f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p-59f,0x0.0p+0f)},FVector3f(0x1.8000000000000p-61f,-0x1.0000000000000p-62f,-0x1.0000000000000p-62f),FVector3f(0x1.0000000000000p-61f,0x1.0000000000000p-61f,0x1.0000000000000p-61f),ECenterRegion::Boundary,2,3},
        {{FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x1.0000000000000p-59f,0x0.0p+0f),FVector3f(0x1.0000000000000p-60f,0x0.0p+0f,0x1.0000000000000p-59f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p-59f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p-59f,0x0.0p+0f)},FVector3f(0x1.6000000000000p-59f,0x1.6000000000000p-59f,0x1.6000000000000p-59f),FVector3f(0x1.0000000000000p-61f,0x1.0000000000000p-61f,0x1.0000000000000p-61f),ECenterRegion::Exterior,0,0},
        {{FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x1.0000000000000p+61f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x1.0000000000000p+61f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+61f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+61f,0x0.0p+0f)},FVector3f(0x0.0p+0f,0x1.0000000000000p+58f,0x1.0000000000000p+58f),FVector3f(0x1.0000000000000p+59f,0x1.0000000000000p+59f,0x1.0000000000000p+59f),ECenterRegion::Solid,0,1},
        {{FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x1.0000000000000p+61f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x1.0000000000000p+61f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+61f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+61f,0x0.0p+0f)},FVector3f(0x1.8000000000000p+59f,0x1.0000000000000p+58f,0x1.0000000000000p+58f),FVector3f(0x1.0000000000000p+59f,0x1.0000000000000p+59f,0x1.0000000000000p+59f),ECenterRegion::Boundary,1,1},
        {{FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x1.0000000000000p+61f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x1.0000000000000p+61f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+61f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+61f,0x0.0p+0f)},FVector3f(0x1.8000000000000p+59f,-0x1.0000000000000p+58f,-0x1.0000000000000p+58f),FVector3f(0x1.0000000000000p+59f,0x1.0000000000000p+59f,0x1.0000000000000p+59f),ECenterRegion::Boundary,2,3},
        {{FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x1.0000000000000p+61f,0x0.0p+0f),FVector3f(0x1.0000000000000p+60f,0x0.0p+0f,0x1.0000000000000p+61f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+61f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+61f,0x0.0p+0f)},FVector3f(0x1.6000000000000p+61f,0x1.6000000000000p+61f,0x1.6000000000000p+61f),FVector3f(0x1.0000000000000p+59f,0x1.0000000000000p+59f,0x1.0000000000000p+59f),ECenterRegion::Exterior,0,0},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p-60f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x0.0p+0f,0x1.0000000000000p-2f,0x1.0000000000000p-63f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-62f),ECenterRegion::Solid,0,1},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p-60f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x1.0000000000000p+0f,0x1.0000000000000p-2f,0x1.0000000000000p-63f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-62f),ECenterRegion::Boundary,1,1},
        {{FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x1.0000000000000p+1f,0x0.0p+0f),FVector3f(0x1.0000000000000p+0f,0x0.0p+0f,0x1.0000000000000p-60f),FVector3f(0x0.0p+0f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x1.0000000000000p+1f,0x0.0p+0f,0x0.0p+0f),FVector3f(0x0.0p+0f,0x1.0000000000000p+1f,0x0.0p+0f)},FVector3f(0x1.8000000000000p-1f,-0x1.0000000000000p-2f,-0x1.0000000000000p-63f),FVector3f(0x1.0000000000000p-1f,0x1.0000000000000p-1f,0x1.0000000000000p-62f),ECenterRegion::Boundary,2,3},
    };
    const TArray<FSourceTriangle> T={{0,1,2,3},{3,4,5,7}};
    int32 NonemptyCases=0;
    for (int32 Case=0; Case<UE_ARRAY_COUNT(Cases); ++Case)
    {
        const TArray<FVector3f>& V=Cases[Case].Vertices;
        const FVector3f Origin=Cases[Case].Origin, Size=Cases[Case].Size;
        NonemptyCases += Cases[Case].ContributionMask!=0;
        int64 Work=-1, Attempts=-1;
        for (int32 PumpSize : {1,17,8192})
        {
            auto B=MakeShared<FBudget>(); auto E=MakeShared<FBudget>();
            FSourceJob J, Oracle;
            TestTrue(TEXT("test-only isolated query setup"),FMembershipBvhTestAccess::Setup(J,B,V,T,Origin,Size).Error==EError::None);
            TestTrue(TEXT("test-only exhaustive setup"),FMembershipBvhTestAccess::Setup(Oracle,E,V,T,Origin,Size).Error==EError::None);
            const FVector3d P=FVector3d(Origin)+FVector3d(Size)*.5;
            const int32 Expected=FMembershipBvhTestAccess::ExpectedAttempts(J,P);
            TArray<int32> Trace; Trace.Init(INDEX_NONE,2);
            FMembershipBvhTestAccess::Trace(J,Trace,false);
            TArray<int32> ExpectedIDs;
            if (FMembershipBvhTestAccess::BoundsCandidate(J.BvhNodes()[0],P))
            {
                for (int32 ID : {1,0})
                { if (FMembershipBvhTestAccess::BoundsCandidate(J.BvhNodes()[ID+1],P)) { ExpectedIDs.Add(ID); } }
            }
            FMembershipBvhTestAccess::Exhaustive(Oracle);
            for (int32 Guard=0; Guard<1000000 && !J.IsMembershipCertified() && !J.IsFailed(); ++Guard) { J.Pump(PumpSize); }
            for (int32 Guard=0; Guard<1000000 && !Oracle.IsMembershipCertified() && !Oracle.IsFailed(); ++Guard) { Oracle.Pump(PumpSize); }
            TestTrue(TEXT("query completion"),J.IsMembershipCertified());
            TestTrue(TEXT("exhaustive completion"),Oracle.IsMembershipCertified());
            int64 StageWork[5]={0,0,0,0,0}; J.MembershipCursorStageWorkForTest(StageWork);
            TestEqual(TEXT("cursor stage totals partition exact cursor work"),J.MembershipCursorTotalWorkForTest(),StageWork[0]+StageWork[1]+StageWork[2]+StageWork[3]+StageWork[4]);
            if (Case==0 && PumpSize==17)
            { AddInfo(FString::Printf(TEXT("MembershipCursorWork plane=%lld yz_edges_ties=%lld remaining_edge_program=%lld center_projection=%lld other=%lld"),StageWork[0],StageWork[1],StageWork[2],StageWork[3],StageWork[4])); }
            TestEqual(TEXT("independent double dyadic box oracle candidates"),J.Counters().MembershipLeafAttempts,int64(Expected));
            TestEqual(TEXT("every attempt has one predicate decision"),J.Counters().MembershipTriangleTests,J.Counters().MembershipLeafAttempts);
            bool ExactTrace=FMembershipBvhTestAccess::TraceCount(J)==ExpectedIDs.Num();
            for (int32 K=0; K<ExpectedIDs.Num(); ++K) { ExactTrace &= Trace[K]==ExpectedIDs[K]; }
            TestTrue(TEXT("small full-predicate candidate sequence"),ExactTrace);
            const FCellMembership* A=J.CellMembership(FIntVector::ZeroValue);
            const FCellMembership* C=Oracle.CellMembership(FIntVector::ZeroValue);
            TestTrue(TEXT("rational oracle terminal membership nonnull"),A!=nullptr);
            int32 CandidateMask=0;
            for (int32 K=0; K<FMembershipBvhTestAccess::TraceCount(J); ++K) { CandidateMask |= 1<<Trace[K]; }
            TestEqual(TEXT("rational contribution candidate completeness"),CandidateMask&Cases[Case].ContributionMask,Cases[Case].ContributionMask);
            if (A)
            {
                TestEqual(TEXT("independent rational ray parity and closed boundary region"),uint8(A->Region),uint8(Cases[Case].Region));
                TestEqual(TEXT("independent rational boundary references"),A->BoundaryReferences,Cases[Case].BoundaryReferences);
            }
            if (A && C)
            {
                TestEqual(TEXT("exhaustive predicate region"),uint8(A->Region),uint8(C->Region));
                TestEqual(TEXT("exhaustive predicate boundary refs"),A->BoundaryReferences,C->BoundaryReferences);
                TestEqual(TEXT("exhaustive deepest shell"),A->DeepestShell,C->DeepestShell);
                TestTrue(TEXT("unresolved material/no output"),A->bMaterialUnresolved && !J.Snapshot().IsValid());
            }
            if (Work>=0)
            {
                TestEqual(TEXT("pump partition work"),J.Counters().MembershipWork,Work);
                TestEqual(TEXT("pump partition attempts"),J.Counters().MembershipLeafAttempts,Attempts);
            }
            Work=J.Counters().MembershipWork; Attempts=J.Counters().MembershipLeafAttempts;
        }
    }
    TestTrue(TEXT("independent oracle includes nonempty candidate cases"),NonemptyCases>0);
    AddInfo(FString::Printf(TEXT("RationalOracle cases=%d nonempty=%d pumps=1/17/8192"),UE_ARRAY_COUNT(Cases),NonemptyCases));
    const TArray<FVector3f> V={{1,0,0},{1,2,0},{1,0,2},{0,0,0},{2,0,0},{0,2,0}};
    int32 Depth=0, Count=MaxTriangles;
    while (Count>8) { Count=(Count+1)/2; ++Depth; }
    TestEqual(TEXT("bounded maximum tree depth recurrence"),Depth,FMembershipBvhTestAccess::MaxDepth());
    TestEqual(TEXT("DFS pending siblings plus current bound"),Depth+1,FMembershipBvhTestAccess::StackCapacity());
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        FMembershipBvhTestAccess::Setup(J,B,V,T,FVector3f(0,.25f,.25f),FVector3f(.5f));
        FMembershipBvhTestAccess::InvalidChildren(J);
        for (int32 Guard=0; Guard<100000 && !J.IsFailed(); ++Guard) { J.Pump(17); }
        TestTrue(TEXT("malformed tree staging fault"),J.Error().Error==EError::Fault);
        TestFalse(TEXT("malformed tree cannot certify"),J.IsMembershipCertified());
        TestTrue(TEXT("malformed tree preserves prerequisite certificates"),J.IsSurfaceMarked() && J.IsContainmentCertified());
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomMembershipTraversalR2,
    "Game.Runes.Physics.FullRoom.SourceMembershipTraversalR2",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomMembershipTraversalR2::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    constexpr int64 RecordLimit = 4ll * 1024 * 1024;
    TArray<int32> Reference;
    int64 ReferenceWork = -1;
    for (int32 PumpSize : {1,17,8192})
    {
        auto B = MakeShared<FBudget>(); FSourceJob J;
        TArray<int32> Trace; Trace.Init(INDEX_NONE,MaxTriangles);
        TestTrue(TEXT("synthetic balanced tree setup"),FMembershipBvhTestAccess::Balanced(J,B).Error == EError::None);
        FMembershipBvhTestAccess::Trace(J,Trace,true);
        bool Bounded = true;
        for (int64 Guard = 0; Guard < RecordLimit && !FMembershipBvhTestAccess::EnumerationDone(J) && !J.IsFailed(); ++Guard)
        {
            J.Pump(PumpSize);
            Bounded &= J.Counters().PumpUnits <= PumpSize && J.Counters().MembershipWork <= RecordLimit;
        }
        TestTrue(TEXT("real pump requested work bound"),Bounded);
        TestTrue(TEXT("enumeration terminates under 4Mi records"),FMembershipBvhTestAccess::EnumerationDone(J));
        TestEqual(TEXT("all 8191 nodes visited"),J.Counters().MembershipNodeVisits,int64(8191));
        TestEqual(TEXT("all 32768 candidates retained"),J.Counters().MembershipLeafAttempts,int64(MaxTriangles));
        TestEqual(TEXT("fixed stack attained exact highwater13"),FMembershipBvhTestAccess::HighWater(J),13);
        TestEqual(TEXT("isolated enumeration runs zero predicates"),J.Counters().MembershipTriangleTests,int64(0));
        TestFalse(TEXT("enumerator cannot certify membership"),J.IsMembershipCertified());
        TestFalse(TEXT("enumerator publishes no output"),J.Snapshot().IsValid());
        TestEqual(TEXT("trace exact length"),FMembershipBvhTestAccess::TraceCount(J),MaxTriangles);
        TArray<uint8> Seen; Seen.Init(0,MaxTriangles);
        bool Order = FMembershipBvhTestAccess::TraceCount(J) == MaxTriangles, Unique = Order;
        for (int32 K = 0; K < MaxTriangles; ++K)
        {
            const int32 Expected = ((4095-K/8)*8+K%8)^0x5555;
            Order &= Trace[K] == Expected;
            if (Trace[K] < 0 || Trace[K] >= MaxTriangles) { Unique = false; }
            else { Unique &= Seen[Trace[K]] == 0; Seen[Trace[K]] = 1; }
        }
        for (uint8 S : Seen) { Unique &= S == 1; }
        TestTrue(TEXT("explicit right-first leaf / ascending slot / permuted ID sequence"),Order);
        TestTrue(TEXT("no duplicate IDs or omissions"),Unique);
        if (ReferenceWork >= 0)
        {
            TestEqual(TEXT("Pump1/17/8192 identical traversal work"),J.Counters().MembershipWork,ReferenceWork);
            TestTrue(TEXT("Pump1/17/8192 identical candidate IDs"),Trace == Reference);
        }
        Reference = Trace; ReferenceWork = J.Counters().MembershipWork;
        J.Cancel(); TestEqual(TEXT("enumeration cancellation releases charged staging"),B->Used(EPool::Voxel),uint64(0));
    }
    for (int32 FaultCase = 0; FaultCase < 8; ++FaultCase)
    {
        auto B = MakeShared<FBudget>(); FSourceJob J;
        FVoxelSettings S; S.Dimensions=FIntVector(1,1,1);
        TArray<FInitialCell> Cells; FInitialCell Cell;
        Cell.Coordinate=FIntVector::ZeroValue; Cell.Value.bOccupied=true; Cell.Value.Material=23; Cells.Add(Cell);
        J.BeginClassified(B,S,999,Cells);
        for (int32 Guard=0; Guard<10000 && !J.IsDone() && !J.IsFailed(); ++Guard) { J.Pump(17); }
        const FSource Previous=J.Snapshot();
        TestTrue(TEXT("bounded prior snapshot fixture ready"),Previous.IsValid());
        TestTrue(TEXT("fault fixture setup"),FMembershipBvhTestAccess::Balanced(J,B).Error==EError::None);
        TArray<int32> Trace; Trace.Init(INDEX_NONE,MaxTriangles);
        FMembershipBvhTestAccess::Trace(J,Trace,true);
        const FSourceIdentity Identity=J.Identity();
        const uint64 Baseline = B->Used(EPool::Voxel);
        bool Armed = FaultCase > 1;
        if (FaultCase == 2) { FMembershipBvhTestAccess::InvalidChildren(J); }
        if (FaultCase == 3) { FMembershipBvhTestAccess::InvalidLeaf(J); }
        if (FaultCase == 4) { J.InjectMembershipFaultAfter(200); }
        if (FaultCase == 5) { FMembershipBvhTestAccess::WorkLimit(J,200); }
        if (FaultCase == 6) { J.Pump(17); J.Cancel(); }
        if (FaultCase == 7) { Trace.Init(INDEX_NONE,1); FMembershipBvhTestAccess::Trace(J,Trace,true); }
        for (int64 Guard=0; Guard<RecordLimit && !J.IsFailed() && !FMembershipBvhTestAccess::EnumerationDone(J); ++Guard)
        {
            if (!Armed) { Armed=FMembershipBvhTestAccess::ArmStructuralFault(J,FaultCase); }
            J.Pump(FaultCase<2 ? 1 : 17);
        }
        TestTrue(TEXT("bounded fault seam reached"),Armed);
        const EError Expected = FaultCase==5 ? EError::WorkLimit : FaultCase==6 ? EError::Cancelled :
            FaultCase==7 ? EError::Capacity : EError::Fault;
        TestTrue(TEXT("capacity/depth/malformed/injected/work/cancel terminal"),J.IsFailed() && J.Error().Error==Expected);
        TestFalse(TEXT("failure never certifies membership"),J.IsMembershipCertified());
        TestTrue(TEXT("transaction preserves prerequisite certificates/identity/prior snapshot"),
            J.IsSurfaceMarked() && J.IsContainmentCertified() && J.Topology().bGeometryIntersectionVerified &&
            J.Identity()==Identity && J.Snapshot()==Previous);
        FCell Saved;
        if (Previous.IsValid()) { Previous->Read(FIntVector::ZeroValue,Saved); }
        TestTrue(TEXT("prior immutable payload unchanged"),Previous.IsValid() && Saved.bOccupied && Saved.Material==23);
        TestTrue(TEXT("failure releases membership staging"),B->Used(EPool::Voxel)<Baseline);
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomVoxelSource
{
struct FFloodTestAccess
{
    static RuneRoomVoxelSource::FResult Setup(FSourceJob& J,const TSharedRef<RuneRoomSparseVoxel::FBudget>& B,
        FIntVector D,const TArray<ECenterRegion>& Regions,const TArray<uint8>& Contacts)
    {
        J.ReleaseWorkspace(); J.Budget=B; J.Voxel.Dimensions=D;
        J.OwnerThread=FPlatformTLS::GetCurrentThreadId(); J.IdentityValue.SourceHash=123;
        J.TopologyValue.bGeometryIntersectionVerified=true;
        J.ContainmentShells={{INDEX_NONE,0,false},{0,1,true},{1,2,false}};
        J.ContainmentValue.Identity=J.IdentityValue; J.ContainmentValue.ShellCount=3; J.ContainmentValue.bVerified=true;
        J.SurfaceValue.Identity=J.IdentityValue; J.SurfaceValue.bConservativeComplete=true;
        J.SurfaceValue.bExactOverlapVerified=true;
        J.MembershipValue.Identity=J.IdentityValue; J.MembershipValue.Cells=Regions.Num(); J.MembershipValue.bVerified=true;
        J.MembershipCells.SetNumUninitialized(Regions.Num());
        for (int32 I=0;I<Regions.Num();++I)
        {
            const ECenterRegion R=Regions[I]; const int32 Shell=R==ECenterRegion::Cavity?1:R==ECenterRegion::Solid?2:INDEX_NONE;
            J.MembershipCells[I]={R,Shell,INDEX_NONE,INDEX_NONE,Shell,0,true};
            if (!Contacts[I]) { continue; }
            const FIntVector C(I%D.X,(I/D.X)%D.Y,I/(D.X*D.Y));
            const int32 Chunk=(C.X/16)+((D.X+15)/16)*((C.Y/16)+((D.Y+15)/16)*(C.Z/16));
            if (!J.SurfaceChunks[Chunk])
            {
                J.SurfaceChunks[Chunk]=MakeUnique<FSourceJob::FSurfaceChunk>();
                auto& A=J.SurfaceChunks[Chunk]->Cells; A.SetNumUninitialized(RuneRoomSparseVoxel::CellsPerChunk);
                for (auto& S:A) { S={INDEX_NONE,INDEX_NONE,0,false,false,false}; }
            }
            const int32 Local=(C.X%16)+16*((C.Y%16)+16*(C.Z%16));
            J.SurfaceChunks[Chunk]->Cells[Local]={0,INDEX_NONE,0,true,true,false};
        }
        J.Stage=EStage::MembershipCertified; return {};
    }
    static void Contradict(FSourceJob& J,int32 I) { J.MembershipCells[I].Region=ECenterRegion::Cavity; J.MembershipCells[I].DeepestShell=1; J.MembershipCells[I].Depth=1; }
    static void Overflow(FSourceJob& J) { J.EmptyFloodTail=J.EmptyFloodQueue.Num(); }
    static bool EnqueuePhase(const FSourceJob& J) { return J.EmptyFloodPhase==FSourceJob::EEmptyFloodPhase::Enqueue; }
    static const TArray<int32>& Queue(const FSourceJob& J) { return J.EmptyFloodQueue; }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomEmptyFloodR3b2,
    "Game.Runes.Physics.FullRoom.SourceEmptyFloodR3b2",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomEmptyFloodR3b2::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    const FIntVector D(5,5,5); constexpr int32 Count=125;
    auto Index=[](int32 X,int32 Y,int32 Z) { return X+5*(Y+5*Z); };
    int64 Work[4]={-1,-1,-1,-1}; TArray<FFloodCell> Reference[4]; TArray<int32> Queue[4];
    for (int32 Size:{1,17,8192}) for (int32 Case=0;Case<4;++Case)
    {
        TArray<ECenterRegion> R; R.Init(ECenterRegion::Exterior,Count);
        TArray<uint8> Contact; Contact.Init(0,Count);
        for (int32 Z=1;Z<=3;++Z) for (int32 Y=1;Y<=3;++Y) for (int32 X=1;X<=3;++X)
        {
            const int32 I=Index(X,Y,Z);
            if (X==1||X==3||Y==1||Y==3||Z==1||Z==3) { Contact[I]=1; }
        }
        if (Case==0) { R[Index(2,2,2)]=ECenterRegion::Cavity; }
        if (Case==1) { R[Index(2,2,2)]=ECenterRegion::Solid; }
        if (Case==3) { Contact[Index(1,2,2)]=0; }
        auto B=MakeShared<FBudget>(); FSourceJob J;
        FFloodTestAccess::Setup(J,B,D,R,Contact);
        const auto Identity=J.Identity(); const auto Membership=J.MembershipEvidence();
        TestEqual(TEXT("synthetic certified-view flood begins; not geometry certification"),J.BeginEmptyComponentFlood().Error,EError::None);
        for (int32 G=0;G<4096&&!J.IsFloodCertified()&&!J.IsFailed();++G)
        {
            TestTrue(TEXT("preterminal flood hidden"),J.FloodCell(FIntVector::ZeroValue)==nullptr);
            J.Pump(Size); TestTrue(TEXT("real pump bound"),J.Counters().PumpUnits<=Size);
        }
        if (!TestTrue(TEXT("small synthetic component checkpoint"),J.IsFloodCertified())) { continue; }
        TArray<FFloodCell> Actual;
        for (int32 I=0;I<Count;++I)
        {
            const FIntVector C(I%5,(I/5)%5,I/25); const FFloodCell* F=J.FloodCell(C);
            if (!TestTrue(TEXT("terminal view"),F!=nullptr)) { continue; }
            const EFloodRegion Expected=Contact[I]?EFloodRegion::Unresolved:I==Index(2,2,2)?
                Case==0?EFloodRegion::Cavity:Case==1?EFloodRegion::SolidRegion:
                Case==2?EFloodRegion::ExteriorPocket:EFloodRegion::ExteriorReachable:EFloodRegion::ExteriorReachable;
            TestEqual(TEXT("independent analytic mask region"),F->Region,Expected); Actual.Add(*F);
        }
        TestEqual(TEXT("six visits for every popped empty cell"),J.Counters().FloodNeighbors,6*J.Counters().FloodVisits);
        TestEqual(TEXT("no duplicate enqueue/discard"),J.Counters().FloodEnqueues,J.Counters().FloodVisits);
        TestEqual(TEXT("cavity stays empty and pocket never cavity"),J.FloodEvidence().CavityComponents,Case==0?1:0);
        TestEqual(TEXT("isolated exterior audited by membership"),J.FloodEvidence().ExteriorPockets,Case==2?1:0);
        TestTrue(TEXT("certificate provenance retained"),J.IsSurfaceMarked()&&J.IsContainmentCertified()&&J.IsMembershipCertified()&&J.Identity()==Identity&&J.MembershipEvidence().Cells==Membership.Cells);
        TestFalse(TEXT("never output readiness"),J.IsDone()); TestFalse(TEXT("no publication"),J.Snapshot().IsValid());
        if (Work[Case]<0) { Work[Case]=J.Counters().FloodWork; Reference[Case]=Actual; Queue[Case]=FFloodTestAccess::Queue(J); }
        TestEqual(TEXT("Pump1/17/8192 work parity"),J.Counters().FloodWork,Work[Case]);
        bool Same=Actual.Num()==Reference[Case].Num();
        for (int32 I=0;I<Actual.Num()&&Same;++I) { Same=Actual[I].Region==Reference[Case][I].Region&&Actual[I].Component==Reference[Case][I].Component; }
        TestTrue(TEXT("partition-independent IDs/results"),Same);
        TestTrue(TEXT("partition-independent queue order"),Queue[Case]==FFloodTestAccess::Queue(J));
        J.Cancel(); TestTrue(TEXT("explicit checkpoint cancel retains prerequisites"),J.IsMembershipCertified()&&J.IsSurfaceMarked()&&J.IsContainmentCertified());
        TestEqual(TEXT("cancel staging release"),B->Used(EPool::Voxel),uint64(0));
    }
    for (int32 Fault=0;Fault<7;++Fault)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        FVoxelSettings S; S.Dimensions=FIntVector(1,1,1);
        TArray<FInitialCell> Prior={{{0,0,0},{true,7,0}}};
        J.BeginClassified(B,S,77,Prior);
        for (int32 G=0;G<10000&&!J.IsDone()&&!J.IsFailed();++G) { J.Pump(17); }
        const auto Previous=J.Snapshot(); TestTrue(TEXT("prior snapshot established"),Previous.IsValid());
        TArray<ECenterRegion> R; R.Init(ECenterRegion::Exterior,Count); TArray<uint8> C; C.Init(0,Count);
        FFloodTestAccess::Setup(J,B,D,R,C); const auto Identity=J.Identity(); const uint64 Baseline=B->Used(EPool::Voxel);
        if (Fault==0) { B->FailReservationAfter(0); }
        const RuneRoomVoxelSource::FResult Start=J.BeginEmptyComponentFlood(Fault==1?5:MaxTriangleTests);
        if (Fault==2) { J.InjectFloodFaultAfter(7); }
        if (Fault==3) { J.Pump(17); J.Cancel(); }
        if (Fault==4) { FFloodTestAccess::Contradict(J,Index(2,2,2)); }
        if (Fault==6) { J.Pump(0); }
        bool Armed=false;
        for (int32 G=0;G<4096&&!J.IsFailed()&&!J.IsFloodCertified();++G)
        {
            if (Fault==5&&!Armed&&FFloodTestAccess::EnqueuePhase(J)) { FFloodTestAccess::Overflow(J); Armed=true; }
            J.Pump(1);
        }
        TestTrue(TEXT("budget/work/fault/cancel/contradiction/overflow/invalidpump fails"),J.IsFailed()||Start.Error!=EError::None);
        TestFalse(TEXT("failure no flood certificate"),J.IsFloodCertified());
        TestTrue(TEXT("failure preserves all prerequisites"),J.IsSurfaceMarked()&&J.IsMembershipCertified()&&J.IsContainmentCertified()&&J.Identity()==Identity);
        TestTrue(TEXT("failure prior output same pointer"),J.Snapshot()==Previous);
        if (Previous) { FCell V; Previous->Read(FIntVector::ZeroValue,V); TestTrue(TEXT("prior payload preserved"),V.bOccupied&&V.Material==7); }
        TestEqual(TEXT("all staging released"),B->Used(EPool::Voxel),Baseline);
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomEmptyFloodGeometryR3b2,
    "Game.Runes.Physics.FullRoom.SourceEmptyFloodGeometryR3b2",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomEmptyFloodGeometryR3b2::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FMeshInput Cube; Cube.Units=TEXT("m");
    Cube.Vertices={{{0,0,0}},{{4,0,0}},{{4,4,0}},{{0,4,0}},{{0,0,4}},{{4,0,4}},{{4,4,4}},{{0,4,4}}};
    Cube.Triangles={{0,2,1,0},{0,3,2,1},{4,5,6,2},{4,6,7,3},{0,1,5,4},{0,5,4,5},
        {1,2,6,6},{1,6,5,7},{2,3,7,8},{2,7,6,9},{3,0,4,10},{3,4,7,11}};
    auto Append=[](FMeshInput& M,const FMeshInput& N,float Scale,FVector3f Offset,bool Reverse)
    {
        const uint32 Base=M.Vertices.Num();
        for (const auto& V:N.Vertices) { M.Vertices.Add({V.Position*Scale+Offset}); }
        for (auto T:N.Triangles) { if (Reverse) { Swap(T.B,T.C); } T.A+=Base; T.B+=Base; T.C+=Base; M.Triangles.Add(T); }
    };
    FMeshInput Cavity=Cube; Append(Cavity,Cube,.5f,FVector3f(1),true);
    FMeshInput Island=Cavity; Append(Island,Cube,.125f,FVector3f(1.75f),false);
    FMeshInput Concave=ConcaveFixture();
    FMeshInput Gap=Cube; Append(Gap,Cube,1.f,FVector3f(4.125f,0,0),false);
    const FMeshInput* Cases[]={&Cube,&Cavity,&Island,&Concave,&Cube,&Gap};
    for (int32 Case=0;Case<6;++Case)
    {
        int64 Work=-1; TArray<FFloodCell> Reference;
        for (int32 Size:{1,17,8192})
        {
            FVoxelSettings S; S.Origin=FVector3f(-.5f); S.CellSize=FVector3f(1);
            S.Dimensions=FIntVector(Case==5?10:6,6,6);
            if (Case==4) { S.Origin=FVector3f::ZeroVector; S.Dimensions=FIntVector(4,4,4); }
            auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
            J.Begin(B,*Cases[Case],S,0,Owner); PumpTopology(J,Size);
            J.BeginGeometryPreparation();
            for (int64 G=0;G<MaxTriangleTests&&!J.IsBvhReady()&&!J.IsFailed();++G) { J.Pump(Size); }
            J.BeginIntersectionCertification();
            for (int64 G=0;G<MaxTriangleTests&&!J.IsIntersectionCertified()&&!J.IsFailed();++G) { J.Pump(Size); }
            J.BeginContainmentCertification();
            for (int64 G=0;G<MaxTriangleTests&&!J.IsContainmentCertified()&&!J.IsFailed();++G) { J.Pump(Size); }
            J.BeginSurfaceMarking();
            for (int64 G=0;G<MaxTriangleTests&&!J.IsSurfaceMarked()&&!J.IsFailed();++G) { J.Pump(Size); }
            J.BeginCellMembership();
            for (int64 G=0;G<MaxTriangleTests&&!J.IsMembershipCertified()&&!J.IsFailed();++G) { J.Pump(Size); }
            if (!TestTrue(TEXT("real small geometry prerequisite checkpoint"),J.IsMembershipCertified())) { continue; }
            TestEqual(TEXT("real geometry flood begin"),J.BeginEmptyComponentFlood().Error,EError::None);
            for (int32 G=0;G<32768&&!J.IsFloodCertified()&&!J.IsFailed();++G)
            { J.Pump(Size); TestTrue(TEXT("geometry flood pump cap"),J.Counters().PumpUnits<=Size); }
            if (!TestTrue(TEXT("real geometry flood checkpoint"),J.IsFloodCertified())) { continue; }
            TArray<FFloodCell> Actual;
            for (int32 Z=0;Z<S.Dimensions.Z;++Z) for (int32 Y=0;Y<S.Dimensions.Y;++Y) for (int32 X=0;X<S.Dimensions.X;++X)
            {
                const FIntVector C(X,Y,Z); const auto F=J.FloodCell(C); const auto M=J.CellMembership(C); const auto T=J.SurfaceCell(C);
                if (!F||!M) { AddError(TEXT("missing certified views")); continue; }
                const bool Block=T&&T->FirstReference!=INDEX_NONE;
                TestTrue(TEXT("all closed surface contacts remain unresolved"),!Block||F->Region==EFloodRegion::Unresolved);
                TestTrue(TEXT("non-surface cavity empty not occupied"),Block||M->Region!=ECenterRegion::Cavity||F->Region==EFloodRegion::Cavity);
                TestTrue(TEXT("non-surface island solid geometry only"),Block||M->Region!=ECenterRegion::Solid||F->Region==EFloodRegion::SolidRegion);
                TestTrue(TEXT("unvisited exterior never cavity"),Block||M->Region!=ECenterRegion::Exterior||F->Region==EFloodRegion::ExteriorReachable||F->Region==EFloodRegion::ExteriorPocket);
                if (Case==5&&X==4&&Y<=4&&Z<=4) { TestEqual(TEXT("subcell gap contacts never bridged by rounded coords"),F->Region,EFloodRegion::Unresolved); }
                Actual.Add(*F);
            }
            if (Work<0) { Work=J.Counters().FloodWork; Reference=Actual; }
            TestEqual(TEXT("real geometry partition work parity"),J.Counters().FloodWork,Work);
            bool Same=Actual.Num()==Reference.Num();
            for (int32 I=0;I<Actual.Num()&&Same;++I) { Same=Actual[I].Region==Reference[I].Region&&Actual[I].Component==Reference[I].Component; }
            TestTrue(TEXT("real geometry partition result/ID parity"),Same);
            TestFalse(TEXT("checkpoint not voxel ready"),J.IsDone()); TestFalse(TEXT("checkpoint no source publication"),J.Snapshot().IsValid());
        }
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomVoxelSource
{
struct FSourceMemoryTestAccess
{
    static bool Capacity(int32 N,int32& C) { return FSourceJob::TableCapacity(N,C); }
    static int32 Edges(const FSourceJob& J) { return J.EdgeCapacity; }
    static int32 Welds(const FSourceJob& J) { return J.WeldCapacity; }
    static bool Retained(const FSourceJob& J)
    { return J.WorldVertices.Num()>0 && J.WorkTriangles.Num()>0 && J.VertexWeld.Num()>0 && J.TriangleShell.Num()>0 && J.ShellAudits.Num()>0; }
    static bool TopologyDead(const FSourceJob& J)
    { return J.Edges.GetAllocatedSize()==0 && J.WeldSlots.GetAllocatedSize()==0 && J.ShellStack.GetAllocatedSize()==0 &&
        J.EdgesCharge.GetBytes()==0 && J.WeldCharge.GetBytes()==0 && J.ShellStackCharge.GetBytes()==0; }
    static bool Adjacency(const FSourceJob& J,bool Live)
    { return Live ? J.Neighbors.Num()==3*J.WorkTriangles.Num() && J.AdjacencyCharge.GetBytes()>0 : J.Neighbors.GetAllocatedSize()==0 && J.AdjacencyCharge.GetBytes()==0; }
    static bool Bvh(const FSourceJob& J,bool BoundsLive)
    { return J.SortTemp.GetAllocatedSize()==0 && J.BvhSortCharge.GetBytes()==0 &&
        (BoundsLive ? J.PrimitiveBounds.Num()==J.WorkTriangles.Num() && J.BvhTempCharge.GetBytes()>0 : J.PrimitiveBounds.GetAllocatedSize()==0 && J.BvhTempCharge.GetBytes()==0); }
    static bool Containment(const FSourceJob& J)
    { return !J.ContainmentCursor && J.VertexIncidence.GetAllocatedSize()==0 && J.VertexSeed.GetAllocatedSize()==0 &&
        J.ContainmentScratchCharge.GetBytes()==0 && J.ContainmentShells.GetAllocatedSize()<=J.ContainmentCharge.GetBytes(); }
    static bool Surface(const FSourceJob& J)
    { return !J.SurfaceCursor && J.SurfaceScratchCharge.GetBytes()==0 && J.SurfaceRefs.GetAllocatedSize()<=J.SurfaceCharge.GetBytes(); }
    static bool Membership(const FSourceJob& J)
    { return !J.MembershipCursor && J.MembershipParity.GetAllocatedSize()==0 && J.MembershipScratchCharge.GetBytes()==0 && J.MembershipCells.GetAllocatedSize()<=J.MembershipCharge.GetBytes(); }
    static bool AllScratchDead(const FSourceJob& J)
    { return J.TopologyCharge.GetBytes()==0 && J.WeldCharge.GetBytes()==0 && J.AdjacencyCharge.GetBytes()==0 &&
        J.ShellStackCharge.GetBytes()==0 && J.ContainmentScratchCharge.GetBytes()==0 &&
        J.SurfaceScratchCharge.GetBytes()==0 && J.MembershipScratchCharge.GetBytes()==0 && J.BvhTempCharge.GetBytes()==0 && J.BvhSortCharge.GetBytes()==0; }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceMemoryM1,
    "Game.Runes.Physics.FullRoom.SourceMemoryM1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceMemoryM1::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    int32 Capacity=0;
    for (const FIntPoint Case : {FIntPoint(1,2),FIntPoint(4,8),FIntPoint(12,32),FIntPoint(1000,2048),FIntPoint(MaxVertices,262144),FIntPoint(3*MaxTriangles,262144)})
    {
        TestTrue(TEXT("finite capacity accepted"),FSourceMemoryTestAccess::Capacity(Case.X,Capacity));
        TestEqual(TEXT("independent expected power of two"),Capacity,Case.Y);
        TestTrue(TEXT("half-load bound"),uint64(Capacity)>=2*uint64(Case.X));
    }
    for (int32 Invalid : {-1,0,131073,MAX_int32})
    { TestFalse(TEXT("overflow/ceiling rejected"),FSourceMemoryTestAccess::Capacity(Invalid,Capacity)); TestEqual(TEXT("failure capacity cleared"),Capacity,0); }
    FMeshInput M=TetraFixture(); FVoxelSettings S; S.Dimensions=FIntVector(4,4,4); S.CellSize=FVector3f(.5f); S.Origin=FVector3f(-.5f);
    {
        FMeshInput Large; Large.Units=TEXT("m");
        Large.Vertices.SetNumUninitialized(MaxVertices); Large.Triangles.SetNumUninitialized(MaxTriangles);
        auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        TestEqual(TEXT("declared maximum input allocates bounded topology"),J.Begin(B,Large,S,0,Owner).Error,EError::None);
        TestEqual(TEXT("maximum input edge capacity"),FSourceMemoryTestAccess::Edges(J),262144);
        TestEqual(TEXT("maximum input weld capacity"),FSourceMemoryTestAccess::Welds(J),262144);
        J.Cancel(); TestEqual(TEXT("maximum allocation-only fixture cleanup"),B->Used(EPool::Voxel),uint64(0));
    }
    int64 Work=-1; FSourceIdentity Identity; TArray<int32> Order;
    for (int32 Size : {1,17,8192})
    {
        auto B=MakeShared<FBudget>(); FSourceJob J; FSourceJob* Owner=nullptr;
        TestEqual(TEXT("tiny begin"),J.Begin(B,M,S,0,Owner).Error,EError::None);
        TestEqual(TEXT("tiny edge capacity"),FSourceMemoryTestAccess::Edges(J),32);
        TestEqual(TEXT("tiny weld capacity"),FSourceMemoryTestAccess::Welds(J),8);
        TestTrue(TEXT("tiny reservation not fixed 16MiB"),B->Used(EPool::Voxel)<1024ull*1024);
        TestTrue(TEXT("tiny topology"),PumpTopology(J,Size));
        TestTrue(TEXT("hashes and DFS stack dead"),FSourceMemoryTestAccess::TopologyDead(J));
        TestTrue(TEXT("vertex fan adjacency retained"),FSourceMemoryTestAccess::Adjacency(J,true));
        TestTrue(TEXT("canonical provenance retained"),FSourceMemoryTestAccess::Retained(J));
        J.BeginGeometryPreparation(MaxTriangleTests,16);
        auto PumpTo=[this,&J,Size](EStage Target)
        {
            for (int64 G=0;G<MaxTriangleTests && J.State()!=Target && !J.IsFailed();++G)
            { J.Pump(Size); if (J.Counters().PumpUnits>Size) { AddError(TEXT("pump exceeded allowance")); break; } }
            return J.State()==Target;
        };
        if (!TestTrue(TEXT("BVH terminal"),PumpTo(EStage::BvhReady))) { continue; }
        TestTrue(TEXT("sort dead but bounds live"),FSourceMemoryTestAccess::Bvh(J,true));
        J.BeginIntersectionCertification();
        if (!TestTrue(TEXT("intersection terminal"),PumpTo(EStage::IntersectionCertified))) { continue; }
        TestTrue(TEXT("bounds dead after both query consumers"),FSourceMemoryTestAccess::Bvh(J,false));
        TestTrue(TEXT("adjacency still retained"),FSourceMemoryTestAccess::Adjacency(J,true));
        J.BeginContainmentCertification();
        if (!TestTrue(TEXT("containment terminal"),PumpTo(EStage::ContainmentCertified))) { continue; }
        TestTrue(TEXT("fan adjacency now dead"),FSourceMemoryTestAccess::Adjacency(J,false));
        TestTrue(TEXT("incidence/seed/cursor released"),FSourceMemoryTestAccess::Containment(J));
        J.BeginSurfaceMarking(MaxTriangleTests,256);
        if (!TestTrue(TEXT("surface terminal"),PumpTo(EStage::SurfaceMarked))) { continue; }
        TestTrue(TEXT("surface cursor released refs retained"),FSourceMemoryTestAccess::Surface(J));
        J.BeginCellMembership();
        if (!TestTrue(TEXT("membership terminal"),PumpTo(EStage::MembershipCertified))) { continue; }
        TestTrue(TEXT("membership parity/cursor released cells retained"),FSourceMemoryTestAccess::Membership(J));
        TestTrue(TEXT("all prerequisites retained"),J.IsContainmentCertified()&&J.IsSurfaceMarked()&&J.IsMembershipCertified()&&FSourceMemoryTestAccess::Retained(J));
        J.BeginEmptyComponentFlood();
        if (!TestTrue(TEXT("flood terminal"),PumpTo(EStage::FloodCertified))) { continue; }
        if (Work<0) { Work=J.Counters().TotalUnits; Identity=J.Identity(); Order=J.BvhOrder(); }
        TestEqual(TEXT("Pump1/17/8192 total work"),J.Counters().TotalUnits,Work);
        TestTrue(TEXT("identity/order deterministic"),J.Identity()==Identity && J.BvhOrder()==Order);
    }
    for (int32 Failure=0;Failure<10;++Failure)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J; FVoxelSettings PriorS; PriorS.Dimensions=FIntVector(1,1,1);
        TArray<FInitialCell> PriorCells={{{0,0,0},{true,23,0}}};
        J.BeginClassified(B,PriorS,999,PriorCells);
        for (int32 G=0;G<10000&&!J.IsDone()&&!J.IsFailed();++G) { J.Pump(17); }
        const FSource Prior=J.Snapshot();
        if (!TestTrue(TEXT("prior fixture published"),Prior.IsValid())) { continue; }
        J.Cancel(); const uint64 Baseline=B->Used(EPool::Voxel);
        TestTrue(TEXT("cancel preserves committed snapshot"),J.Snapshot()==Prior);
        FSourceJob* Owner=nullptr;
        if (Failure<8) { B->FailReservationAfter(Failure); }
        const RuneRoomVoxelSource::FResult R=J.Begin(B,M,S,0,Owner);
        if (Failure<8) { TestEqual(TEXT("allocation failure diagnosed"),R.Error,EError::Budget); }
        else if (Failure==8) { J.Pump(17); J.Cancel(); }
        else { J.Pump(0); TestTrue(TEXT("invalid pump diagnosed"),J.IsFailed()); }
        TestTrue(TEXT("prior pointer retained on fail/cancel/rebegin"),J.Snapshot()==Prior);
        FCell Cell; Prior->Read(FIntVector::ZeroValue,Cell);
        TestTrue(TEXT("prior immutable payload intact"),Cell.bOccupied&&Cell.Material==23);
        TestTrue(TEXT("failed scratch tokens gone"),FSourceMemoryTestAccess::AllScratchDead(J));
        TestEqual(TEXT("no leaked reservations beyond prior"),B->Used(EPool::Voxel),Baseline);
        B->FailReservationAfter(INDEX_NONE);
        TestEqual(TEXT("rebegin after rollback"),J.Begin(B,M,S,0,Owner).Error,EError::None);
        J.Cancel(); TestTrue(TEXT("second cancel retains prior"),J.Snapshot()==Prior);
        TestEqual(TEXT("second cleanup baseline"),B->Used(EPool::Voxel),Baseline);
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomVoxelSource
{
struct FPublicationTestAccess
{
    static void Prior(FSourceJob& J,const RuneRoomSparseVoxel::FSource& P) { J.Output=P; }
    static int64 Work(const FSourceJob& J) { return J.PublicationWork; }
    static bool PendingReleased(const FSourceJob& J)
    { return J.PublicationMaterials.Num()==0 && J.PublicationCharge.GetBytes()==0 && J.Builder.State()!=RuneRoomSparseVoxel::EState::Preparing; }
    static bool Synthetic(FSourceJob& J,const TSharedRef<RuneRoomSparseVoxel::FBudget>& B,const FIntVector& D)
    {
        int32 C=0;
        if (!RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(D,C)) { return false; }
        J.OwnerThread=FPlatformTLS::GetCurrentThreadId(); J.Budget=B; J.Voxel.Dimensions=D;
        J.Voxel.CellSize=FVector3f(1); J.IdentityValue.SourceHash=111; J.IdentityValue.MaterialHash=23;
        if (!J.ReserveArray(sizeof(FSourceJob),J.WorkingCharge) ||
            !J.ReserveArray(uint64(C)*sizeof(FCellMembership),J.MembershipCharge) ||
            !J.ReserveArray(uint64(C)*sizeof(FFloodCell),J.EmptyFloodCharge) ||
            !J.ReserveArray(sizeof(FSourceTriangle)+sizeof(int32)+sizeof(FShellAudit)+sizeof(FShellContainment)+768,J.TopologyCharge)) { return false; }
        J.WorkTriangles.Add({0,1,2,23}); J.TriangleShell.Add(0);
        FShellAudit S{}; S.TriangleCount=1; S.SignedVolumeMeters3=C;
        S.FirstMomentMeters4=FVector3d(D.X*.5,D.Y*.5,D.Z*.5)*C;
        J.ShellAudits.Add(S); J.ContainmentShells.Add({INDEX_NONE,0,false});
        J.TopologyValue.bGeometryIntersectionVerified=true;
        J.ContainmentValue.Identity=J.IdentityValue; J.ContainmentValue.ShellCount=1; J.ContainmentValue.bVerified=true;
        J.SurfaceValue.Identity=J.IdentityValue; J.SurfaceValue.bConservativeComplete=true; J.SurfaceValue.bExactOverlapVerified=true;
        J.MembershipCells.SetNumUninitialized(C); J.EmptyFloodCells.SetNumUninitialized(C);
        for (int32 I=0;I<C;++I)
        {
            J.MembershipCells[I]={ECenterRegion::Solid,0,INDEX_NONE,INDEX_NONE,0,0,true};
            J.EmptyFloodCells[I]={INDEX_NONE,EFloodRegion::SolidRegion};
        }
        J.MembershipValue.Identity=J.IdentityValue; J.MembershipValue.Cells=C; J.MembershipValue.bVerified=true;
        J.FloodValue.Identity=J.IdentityValue; J.FloodValue.Cells=C; J.FloodValue.bVerified=true;
        J.Stage=EStage::FloodCertified; return true;
    }
    static void BadReference(FSourceJob& J) { J.ShellAudits[0].SignedVolumeMeters3*=2; }
    static void BadCOM(FSourceJob& J) { J.ShellAudits[0].FirstMomentMeters4+=FVector3d(1000,0,0); }
};
}
namespace
{
RuneRoomVoxelSource::FMeshInput PublicationBox(float Edge,uint8 Material)
{
    using namespace RuneRoomVoxelSource;
    FMeshInput M; M.Units=TEXT("m");
    M.Vertices={{{0,0,0}},{{Edge,0,0}},{{Edge,Edge,0}},{{0,Edge,0}},{{0,0,Edge}},{{Edge,0,Edge}},{{Edge,Edge,Edge}},{{0,Edge,Edge}}};
    M.Triangles={{0,2,1,Material},{0,3,2,Material},{4,5,6,Material},{4,6,7,Material},{0,1,5,Material},{0,5,4,Material},
        {1,2,6,Material},{1,6,5,Material},{2,3,7,Material},{2,7,6,Material},{3,0,4,Material},{3,4,7,Material}};
    return M;
}
bool PublicationCheckpoint(RuneRoomVoxelSource::FSourceJob& J,RuneRoomVoxelSource::EStage Target,int32 Size)
{
    using namespace RuneRoomVoxelSource;
    const int64 Guard=MaxTriangleTests/Size+1024;
    for (int64 I=0;I<Guard && J.State()!=Target && !J.IsFailed();++I) { J.Pump(Size); }
    return J.State()==Target;
}
bool PublicationPrepare(RuneRoomVoxelSource::FSourceJob& J,const TSharedRef<RuneRoomSparseVoxel::FBudget>& B,
    const RuneRoomVoxelSource::FMeshInput& M,const RuneRoomVoxelSource::FVoxelSettings& S,int32 Size)
{
    using namespace RuneRoomVoxelSource;
    FSourceJob* Owner=nullptr;
    if (J.Begin(B,M,S,0,Owner).Error!=EError::None || !PublicationCheckpoint(J,EStage::TopologyReady,Size)) { return false; }
    if (J.BeginGeometryPreparation().Error!=EError::None || !PublicationCheckpoint(J,EStage::BvhReady,Size)) { return false; }
    if (J.BeginIntersectionCertification().Error!=EError::None || !PublicationCheckpoint(J,EStage::IntersectionCertified,Size)) { return false; }
    if (J.BeginContainmentCertification().Error!=EError::None || !PublicationCheckpoint(J,EStage::ContainmentCertified,Size)) { return false; }
    if (J.BeginSurfaceMarking(MaxTriangleTests,4096).Error!=EError::None || !PublicationCheckpoint(J,EStage::SurfaceMarked,Size)) { return false; }
    if (J.BeginCellMembership().Error!=EError::None || !PublicationCheckpoint(J,EStage::MembershipCertified,Size)) { return false; }
    return J.BeginEmptyComponentFlood().Error==EError::None && PublicationCheckpoint(J,EStage::FloodCertified,Size);
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomPublicationR3c,"Game.Runes.Physics.FullRoom.SourcePublicationR3c",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomPublicationR3c::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    int64 Work=-1;
    for (int32 Size:{1,17,8192})
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if (!TestTrue(TEXT("charged synthetic publication prerequisite, NOT geometry certification"),FPublicationTestAccess::Synthetic(J,B,FIntVector(17,17,17)))) { continue; }
        TestEqual(TEXT("initial builder >4096 begin"),J.BeginCertifiedPublication().Error,EError::None);
        TestFalse(TEXT("no premature output"),J.Snapshot().IsValid());
        for (int32 G=0;G<100000&&!J.IsDone()&&!J.IsFailed();++G)
        { J.Pump(Size); TestTrue(TEXT("publication pump cap"),J.Counters().PumpUnits<=Size); }
        if (!TestTrue(TEXT("4913 cell publication"),J.IsDone())) { continue; }
        TestEqual(TEXT("4913 counted occupied cells"),J.Support().OccupiedCells,int64(4913));
        TestEqual(TEXT("independent cuboid volume"),J.Support().Volume,4913.0);
        TestTrue(TEXT("independent cuboid COM"),J.Support().CenterOfMass()==FVector3d(8.5));
        TestTrue(TEXT("mass accuracy verified"),J.AccuracyAudit().bVerified);
        if (Work<0) { Work=FPublicationTestAccess::Work(J); }
        TestEqual(TEXT("1/17/8192 record parity"),FPublicationTestAccess::Work(J),Work);
        for (int32 Z=0;Z<17;++Z) for (int32 Y=0;Y<17;++Y) for (int32 X=0;X<17;++X)
        {
            FCell C; J.Snapshot()->Read(FIntVector(X,Y,Z),C);
            TestTrue(TEXT("independent all-cells cuboid oracle"),C.bOccupied&&C.Material==23);
        }
        FSource Descendant; FEdit Edit;
        TestEqual(TEXT("provenance edit begins"),Edit.Begin(J.Snapshot()),EResult::Ok);
        TestEqual(TEXT("provenance edit writes"),Edit.Set(FIntVector(1),{true,23,1}),EResult::Ok);
        TestEqual(TEXT("provenance edit commits"),Edit.Commit(Descendant),EResult::Ok);
        if (!TestTrue(TEXT("provenance descendant exists"),Descendant.IsValid())) { continue; }
        uint64 Source=0; uint8 Material=0;
        TestTrue(TEXT("immutable original material provenance survives edits"),Descendant->MaterialIdentity(FIntVector(1),Source,Material)&&Source==111&&Material==23);
    }
    auto B=MakeShared<FBudget>(); FSource Prior;
    FSnapshot::Create(B,FIntVector(2),77,Prior);
    const uint64 Baseline=B->Used(EPool::Voxel);
    for (int32 Case=0;Case<8;++Case)
    {
        FSourceJob J; FPublicationTestAccess::Prior(J,Prior);
        if (!TestTrue(TEXT("rollback prerequisites"),FPublicationTestAccess::Synthetic(J,B,FIntVector(3)))) { continue; }
        if (Case==0) { FPublicationTestAccess::BadReference(J); }
        if (Case==1) { FPublicationTestAccess::BadCOM(J); }
        if (Case==2) { B->FailReservationAfter(0); }
        J.BeginCertifiedPublication(Case==3?5:MaxTriangleTests);
        if (Case==4) { J.InjectPublicationFaultAfter(7); }
        if (Case==5) { J.Pump(17); J.Cancel(); }
        if (Case==6) { J.Pump(0); }
        if (Case==7) { J.Pump(17); J.Cancel(); }
        for (int32 G=0;G<10000&&!J.IsDone()&&!J.IsFailed();++G) { J.Pump(17); }
        TestTrue(TEXT("rejection/cancel terminal"),J.IsFailed());
        TestTrue(TEXT("prior output pointer unchanged"),J.Snapshot()==Prior);
        TestEqual(TEXT("prior output identity unchanged"),Prior->SourceId(),uint64(77));
        TestTrue(TEXT("pending builder/reservations released"),FPublicationTestAccess::PendingReleased(J));
        B->FailReservationAfter(INDEX_NONE); J.Cancel();
        TestEqual(TEXT("rollback budget baseline"),B->Used(EPool::Voxel),Baseline);
        if (Case==7)
        {
            TestTrue(TEXT("rebegin after cancel"),FPublicationTestAccess::Synthetic(J,B,FIntVector(2)));
            J.BeginCertifiedPublication(); J.Pump(1); J.Cancel();
            TestTrue(TEXT("rebegin preserves prior"),J.Snapshot()==Prior);
            TestEqual(TEXT("rebegin cleanup"),B->Used(EPool::Voxel),Baseline);
        }
    }
    {
        auto Tight=MakeShared<FBudget>(sizeof(FSourceJob)+10000);
        FSourceJob J; FPublicationTestAccess::Prior(J,Prior);
        if (TestTrue(TEXT("real bounded budget prerequisites"),FPublicationTestAccess::Synthetic(J,Tight,FIntVector(3))))
        {
            J.BeginCertifiedPublication();
            for(int32 G=0;G<10000&&!J.IsDone()&&!J.IsFailed();++G){J.Pump(17);}
            TestEqual(TEXT("actual pool exhaustion rejects pending chunk"),J.Error().Error,EError::Budget);
            TestTrue(TEXT("actual budget rejection retains prior output"),J.Snapshot()==Prior);
            TestEqual(TEXT("actual budget cleanup"),Tight->Used(EPool::Voxel),uint64(0));
        }
    }
    TestEqual(TEXT("edit cap unchanged"),MaxEdits,4096);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomPublicationGeometryR3c,"Game.Runes.Physics.FullRoom.SourcePublicationGeometryR3c",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomPublicationGeometryR3c::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FMeshInput Cube=PublicationBox(4,23);
    auto Append=[](FMeshInput& M,const FMeshInput& N,float Scale,FVector3f Offset,bool Reverse)
    {
        const uint32 Base=M.Vertices.Num();
        for (auto V:N.Vertices) { V.Position=V.Position*Scale+Offset; M.Vertices.Add(V); }
        for (auto T:N.Triangles) { T.A+=Base;T.B+=Base;T.C+=Base;if(Reverse){Swap(T.B,T.C);}M.Triangles.Add(T); }
    };
    FMeshInput Nested=Cube; Append(Nested,Cube,.5f,FVector3f(1),true);
    Append(Nested,PublicationBox(4,71),.25f,FVector3f(1.5f),false);
    FMeshInput Concave=ConcaveFixture(); for(auto& T:Concave.Triangles){T.Material=31;}
    FMeshInput Heterogeneous=Cube; Heterogeneous.Triangles[0].Material=24;
    FMeshInput Transformed=Cube; Transformed.LocalToWorld.SetScale3D(FVector3f(2,1,1)); Transformed.LocalToWorld.SetTranslation(FVector3f(1,0,0));
    const FMeshInput* Cases[]={&Cube,&Concave,&Nested,&Heterogeneous,&Transformed,&Cube};
    for (int32 Case=0;Case<6;++Case)
    {
        int64 Work=-1;
        for (int32 Size:{1,17,8192})
        {
            FVoxelSettings S; S.Origin=FVector3f(-.5f); S.CellSize=FVector3f(.5f); S.Dimensions=FIntVector(Case==4?20:10,10,10);
            if(Case==5){S.Origin=FVector3f(-.25f);}
            auto B=MakeShared<FBudget>(); FSourceJob J;
            if(!TestTrue(TEXT("full independent fixture prerequisite chain"),PublicationPrepare(J,B,*Cases[Case],S,Size))){continue;}
            J.BeginCertifiedPublication();
            for(int32 G=0;G<200000&&!J.IsDone()&&!J.IsFailed();++G){J.Pump(Size);}
            if(Case==3){TestEqual(TEXT("heterogeneous ambiguity explicit"),J.Error().Error,EError::MaterialAmbiguity);continue;}
            if(Case==5){TestEqual(TEXT("positive boundary ties overfill rejected by audit"),J.Error().Error,EError::Accuracy);continue;}
            if(!TestTrue(TEXT("certified source ready"),J.IsDone())){continue;}
            const double Volume=Case==0?64:Case==1?3:Case==2?57:128;
            TestTrue(TEXT("analytic independent fixture volume"),FMath::Abs(J.Support().Volume-Volume)<1.e-9);
            TestTrue(TEXT("analytic independent fixture COM"),(J.Support().CenterOfMass()-(Case==1?FVector3d(5.0/6,5.0/6,.5):Case==4?FVector3d(5,2,2):FVector3d(2))).Length()<1.e-9);
            if(Work<0){Work=FPublicationTestAccess::Work(J);}TestEqual(TEXT("real publication pump parity"),FPublicationTestAccess::Work(J),Work);
            for(int32 Z=0;Z<S.Dimensions.Z;++Z)for(int32 Y=0;Y<S.Dimensions.Y;++Y)for(int32 X=0;X<S.Dimensions.X;++X)
            {
                const FVector3d P=FVector3d(S.Origin)+FVector3d((X+.5)*.5,(Y+.5)*.5,(Z+.5)*.5);
                bool Expected=P.X>0&&P.X<4&&P.Y>0&&P.Y<4&&P.Z>0&&P.Z<4; uint8 Material=23;
                if(Case==1){Expected=P.X>0&&P.X<2&&P.Y>0&&P.Y<2&&P.Z>0&&P.Z<1&&(P.X<1||P.Y<1);Material=31;}
                if(Case==2){const bool Cavity=P.X>1&&P.X<3&&P.Y>1&&P.Y<3&&P.Z>1&&P.Z<3;const bool Island=P.X>1.5&&P.X<2.5&&P.Y>1.5&&P.Y<2.5&&P.Z>1.5&&P.Z<2.5;Expected=Expected&&(!Cavity||Island);if(Island){Material=71;}}
                if(Case==4){Expected=P.X>1&&P.X<9&&P.Y>0&&P.Y<4&&P.Z>0&&P.Z<4;}
                FCell C;J.Snapshot()->Read(FIntVector(X,Y,Z),C);TestTrue(TEXT("independent analytic occupancy/material oracle"),C.bOccupied==Expected&&(!Expected||C.Material==Material));
            }
        }
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
struct FOracleInteger
{
    static constexpr int32 Count=32;
    uint32 Words[Count]={};
    int32 Sign=0;
    static FOracleInteger Decode(float Value)
    {
        uint32 Bits=0; FMemory::Memcpy(&Bits,&Value,sizeof(Bits));
        const uint32 Exponent=(Bits>>23)&255, Fraction=Bits&0x7fffff;
        check(Exponent!=255);
        const uint32 Magnitude=Exponent ? Fraction|0x800000 : Fraction;
        FOracleInteger Out;
        if (Magnitude==0) { return Out; }
        Out.Sign=(Bits>>31) ? -1 : 1;
        const int32 Shift=Exponent ? int32(Exponent)-1 : 0;
        const int32 Word=Shift/32, Bit=Shift%32;
        Out.Words[Word]=Magnitude<<Bit;
        if (Bit>8) { Out.Words[Word+1]=Magnitude>>(32-Bit); }
        return Out;
    }
    static FOracleInteger Natural(uint32 Value)
    { FOracleInteger R; R.Words[0]=Value; R.Sign=Value ? 1 : 0; return R; }
    void Normalize()
    { for (int32 I=0;I<Count;++I) { if (Words[I]) { return; } } Sign=0; }
    static int32 CompareMagnitude(const FOracleInteger& A,const FOracleInteger& B)
    { for (int32 I=Count-1;I>=0;--I) { if (A.Words[I]!=B.Words[I]) { return A.Words[I]<B.Words[I] ? -1 : 1; } } return 0; }
    static int32 Compare(const FOracleInteger& A,const FOracleInteger& B)
    { if (A.Sign!=B.Sign) { return A.Sign<B.Sign ? -1 : 1; } return A.Sign*CompareMagnitude(A,B); }
    static FOracleInteger Add(const FOracleInteger& A,const FOracleInteger& B)
    {
        if (A.Sign==0) { return B; } if (B.Sign==0) { return A; }
        FOracleInteger R;
        if (A.Sign==B.Sign)
        {
            R.Sign=A.Sign; uint64 Carry=0;
            for (int32 I=0;I<Count;++I) { const uint64 V=uint64(A.Words[I])+B.Words[I]+Carry; R.Words[I]=uint32(V); Carry=V>>32; }
            check(Carry==0);
        }
        else
        {
            const int32 Order=CompareMagnitude(A,B); if (!Order) { return R; }
            const FOracleInteger& Hi=Order>0 ? A : B; const FOracleInteger& Lo=Order>0 ? B : A;
            R.Sign=Hi.Sign; uint64 Borrow=0;
            for (int32 I=0;I<Count;++I) { const uint64 Sub=uint64(Lo.Words[I])+Borrow; const uint64 V=uint64(Hi.Words[I])-Sub; Borrow=uint64(Hi.Words[I])<Sub ? 1 : 0; R.Words[I]=uint32(V); }
            check(Borrow==0);
        }
        R.Normalize(); return R;
    }
    static FOracleInteger Subtract(const FOracleInteger& A,FOracleInteger B)
    { B.Sign=-B.Sign; return Add(A,B); }
    static FOracleInteger Multiply(const FOracleInteger& A,const FOracleInteger& B)
    {
        FOracleInteger R; R.Sign=A.Sign*B.Sign;
        if (!R.Sign) { return R; }
        for (int32 I=0;I<Count;++I)
        {
            uint64 Carry=0;
            for (int32 J=0;J<Count-I;++J)
            {
                const uint64 V=uint64(A.Words[I])*B.Words[J]+R.Words[I+J]+Carry;
                R.Words[I+J]=uint32(V); Carry=V>>32;
            }
            check(Carry==0);
            for (int32 J=Count-I;J<Count;++J) { check(A.Words[I]==0 || B.Words[J]==0); }
        }
        R.Normalize(); return R;
    }
};
struct FOracleVector
{
    FOracleInteger C[3];
    static FOracleVector Decode(const FVector3f& V)
    { FOracleVector R; for (int32 I=0;I<3;++I) { R.C[I]=FOracleInteger::Decode(V[I]); } return R; }
    static FOracleVector Subtract(const FOracleVector& A,const FOracleVector& B)
    { FOracleVector R; for (int32 I=0;I<3;++I) { R.C[I]=FOracleInteger::Subtract(A.C[I],B.C[I]); } return R; }
    static FOracleVector Cross(const FOracleVector& A,const FOracleVector& B)
    {
        FOracleVector R;
        for (int32 I=0;I<3;++I) { const int32 J=(I+1)%3,K=(I+2)%3; R.C[I]=FOracleInteger::Subtract(FOracleInteger::Multiply(A.C[J],B.C[K]),FOracleInteger::Multiply(A.C[K],B.C[J])); }
        return R;
    }
    static FOracleInteger Dot(const FOracleVector& A,const FOracleVector& B)
    { FOracleInteger R; for (int32 I=0;I<3;++I) { R=FOracleInteger::Add(R,FOracleInteger::Multiply(A.C[I],B.C[I])); } return R; }
};
bool IndependentExactSAT(const FVector3f& A,const FVector3f& B,const FVector3f& C,
    const FIntVector& Cell,const RuneRoomVoxelSource::FVoxelSettings& Settings)
{
    using N=FOracleInteger; using V=FOracleVector;
    const V Tri[]={V::Decode(A),V::Decode(B),V::Decode(C)};
    V Lo,Hi;
    for (int32 I=0;I<3;++I)
    {
        const N Origin=N::Decode(Settings.Origin[I]), Step=N::Decode(Settings.CellSize[I]);
        Lo.C[I]=N::Add(Origin,N::Multiply(Step,N::Natural(uint32(Cell[I]))));
        Hi.C[I]=N::Add(Lo.C[I],Step);
    }
    const V Edges[]={V::Subtract(Tri[1],Tri[0]),V::Subtract(Tri[2],Tri[1]),V::Subtract(Tri[0],Tri[2])};
    V Basis[3]; for (int32 I=0;I<3;++I) { Basis[I].C[I]=N::Natural(1); }
    auto Overlap=[&](const V& Axis)
    {
        N Min=V::Dot(Tri[0],Axis),Max=Min;
        for (int32 I=1;I<3;++I) { const N P=V::Dot(Tri[I],Axis); if(N::Compare(P,Min)<0){Min=P;} if(N::Compare(P,Max)>0){Max=P;} }
        V Near,Far; for(int32 I=0;I<3;++I){Near.C[I]=Axis.C[I].Sign<0 ? Hi.C[I] : Lo.C[I];Far.C[I]=Axis.C[I].Sign<0 ? Lo.C[I] : Hi.C[I];}
        return N::Compare(Min,V::Dot(Far,Axis))<=0 && N::Compare(Max,V::Dot(Near,Axis))>=0;
    };
    for(const V& Axis:Basis){if(!Overlap(Axis)){return false;}}
    for(const V& Edge:Edges)for(const V& Axis:Basis){if(!Overlap(V::Cross(Edge,Axis))){return false;}}
    return Overlap(V::Cross(Edges[0],Edges[1]));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSurfaceIndependentSatOracle,
    "Game.Runes.Physics.FullRoom.SourceSurfaceIndependentSatOracle",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomSurfaceIndependentSatOracle::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FVoxelSettings S; S.Origin=FVector3f(-8); S.CellSize=FVector3f(.25f); S.Dimensions=FIntVector(64);
    float Tiny=0,Max=0; const uint32 TinyBits=1,MaxBits=0x7f7fffff;
    FMemory::Memcpy(&Tiny,&TinyBits,4); FMemory::Memcpy(&Max,&MaxBits,4);
    const TArray<TArray<FVector3f>> Cases={
        {{0,0,0},{1,0,0},{0,1,0}},
        {{0,0,0},{-1,0,0},{0,-1,0}},
        {{0,0,0},{1,0,0},{0,1,1.f/1048576}},
        {{0,0,0},{1,0,0},{2,0,0}},
        {{0,0,0},{0,0,0},{0,0,0}},
        {{0,0,1},{0,1,0},{1,0,0}},
        {{-Max,0,0},{Max,0,0},{0,Max,0}},
        {{0,0,Tiny},{1,0,Tiny},{0,1,Tiny}},
        {{-1.5f,-.5f,.25f},{0,-.5f,.25f},{-1.5f,1.5f,.75f}}
    };
    const FIntVector Cells[]={FIntVector(31,31,31),FIntVector(32,32,31),FIntVector(35,35,35),FIntVector(31,32,32)};
    int32 Runs=0,Nonempty=0;
    for(int32 Case=0;Case<Cases.Num();++Case)for(const FIntVector& Cell:Cells)
    {
        const auto& Vertices=Cases[Case];
        const bool Expected=IndependentExactSAT(Vertices[0],Vertices[1],Vertices[2],Cell,S);
        int64 ReferenceWork=-1; int32 ReferenceCount=-1;
        for(int32 Size:{1,17,8192})
        {
            auto B=MakeShared<FBudget>(); FSourceJob J;
            if(!TestEqual(TEXT("oracle seam begin"),FContactSchedulerTestAccess::BeginSurfaceCell(J,B,Vertices,Cell).Error,EError::None)){return false;}
            for(int64 G=0;!FContactSchedulerTestAccess::SurfaceCellFinished(J)&&G<MaxTriangleTests;++G)
            { J.Pump(Size); if(J.Counters().PumpUnits>Size){AddError(J.ProgressDiagnostic());return false;} }
            if(!TestTrue(TEXT("oracle seam terminal"),FContactSchedulerTestAccess::SurfaceCellFinished(J)) || !TestFalse(TEXT("oracle seam failed"),J.IsFailed())){AddError(J.ProgressDiagnostic());return false;}
            const int32 Count=FContactSchedulerTestAccess::SurfaceReferenceCount(J);
            TestEqual(FString::Printf(TEXT("case%d cell%s pump%d independent exact SAT"),Case,*Cell.ToString(),Size),Count,Expected ? 1 : 0);
            AddInfo(FString::Printf(TEXT("AxisSkip seam case=%d cell=%s pump=%d work=%lld zero=%lld coordinate=%lld"),Case,*Cell.ToString(),Size,J.Counters().SurfaceWork,J.Counters().SurfaceZeroAxisSkips,J.Counters().SurfaceCoordinateAxisSkips));
            if(ReferenceWork<0){ReferenceWork=J.Counters().SurfaceWork;ReferenceCount=Count;}
            TestEqual(TEXT("oracle work invariant"),J.Counters().SurfaceWork,ReferenceWork);TestEqual(TEXT("oracle reference invariant"),Count,ReferenceCount);
            TestFalse(TEXT("seam does not publish occupancy"),J.Snapshot().IsValid());TestFalse(TEXT("seam does not fabricate accuracy"),J.AccuracyAudit().bVerified);
            J.Cancel();TestEqual(TEXT("oracle seam cleanup"),B->Used(EPool::Voxel),uint64(0));++Runs;Nonempty+=Count;
        }
    }
    TestTrue(TEXT("independent SAT nonempty cases"),Nonempty>0);
    AddInfo(FString::Printf(TEXT("IndependentExactSAT seam runs=%d nonempty=%d cases=%d pumpSizes=1/17/8192"),Runs,Nonempty,Cases.Num()));
    for(int32 Mode:{0,1})for(int32 Size:{1,17,8192})
    {
        auto B=MakeShared<FBudget>();FSourceJob J;FContactSchedulerTestAccess::BeginSurfaceCell(J,B,Cases[0],Cells[0]);J.Pump(1);
        if(Mode==0){J.Cancel();}else{J.InjectSurfaceFaultAfter(0);TestEqual(TEXT("oracle injected fault"),J.Pump(Size).Error,EError::Fault);}
        TestTrue(TEXT("oracle fault/cancel terminal"),J.IsFailed());TestFalse(TEXT("oracle fault/cancel no certificate"),J.IsSurfaceMarked());TestFalse(TEXT("oracle fault/cancel no output"),J.Snapshot().IsValid());J.Cancel();TestEqual(TEXT("oracle fault/cancel released"),B->Used(EPool::Voxel),uint64(0));
    }
    for(int32 Size:{1,17,8192})
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        TestEqual(TEXT("cache arena sizing begin"),FContactSchedulerTestAccess::BeginSurfaceCell(J,B,Cases[5],Cells[0]).Error,EError::None);
        const uint64 Required=B->Used(EPool::Voxel); J.Cancel();
        auto Tight=MakeShared<FBudget>(Required-1);
        TestEqual(TEXT("cache prepaid arena refusal"),FContactSchedulerTestAccess::BeginSurfaceCell(J,Tight,Cases[5],Cells[0]).Error,EError::Budget);
        J.Cancel(); TestEqual(TEXT("cache budget refusal released"),Tight->Used(EPool::Voxel),uint64(0));
        TestEqual(TEXT("cache fault begin"),FContactSchedulerTestAccess::BeginSurfaceCell(J,B,Cases[5],Cells[0]).Error,EError::None);
        for(int64 G=0;!FContactSchedulerTestAccess::TriangleCachePopulated(J)&&!J.IsFailed()&&G<MaxTriangleTests;++G){J.Pump(1);}
        TestTrue(TEXT("cache populated before fault"),FContactSchedulerTestAccess::TriangleCachePopulated(J));
        J.InjectSurfaceFaultAfter(J.Counters().SurfaceWork);
        TestEqual(TEXT("cache populated fault"),J.Pump(Size).Error,EError::Fault);
        TestFalse(TEXT("failed cache hidden"),FContactSchedulerTestAccess::TriangleCachePopulated(J));
        J.Cancel();TestEqual(TEXT("cache fault releases budget"),B->Used(EPool::Voxel),uint64(0));
        TestEqual(TEXT("cache rebegin nonidentical triangle"),FContactSchedulerTestAccess::BeginSurfaceCell(J,B,Cases[1],Cells[0]).Error,EError::None);
        TestFalse(TEXT("cache rebegin empty"),FContactSchedulerTestAccess::TriangleCachePopulated(J));
        for(int64 G=0;!FContactSchedulerTestAccess::SurfaceCellFinished(J)&&G<MaxTriangleTests;++G){J.Pump(Size);}
        TestEqual(TEXT("cache rebegin oracle"),FContactSchedulerTestAccess::SurfaceReferenceCount(J),IndependentExactSAT(Cases[1][0],Cases[1][1],Cases[1][2],Cells[0],S)?1:0);
        J.Cancel();TestEqual(TEXT("cache rebegin released"),B->Used(EPool::Voxel),uint64(0));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSurfaceIndependentSatFullMesh,
    "Game.Runes.Physics.FullRoom.SourceSurfaceIndependentSatFullMesh",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomSurfaceIndependentSatFullMesh::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FVoxelSettings S; S.Origin=FVector3f(-8); S.CellSize=FVector3f(.25f); S.Dimensions=FIntVector(64);
    FMeshInput Plain=TetraFixture(), Mirrored=Plain, Oblique=Plain;
    Mirrored.LocalToWorld.SetScale3D(FVector3f(-1,.5f,2));
    Mirrored.LocalToWorld.SetTranslation(FVector3f(-.25f,.125f,-.5f));
    for(auto& V:Oblique.Vertices){ V.Position.Z+=V.Position.X/128; }
    const FMeshInput* Inputs[]={&Plain,&Mirrored,&Oblique};
    auto Prepare=[&](FSourceJob& J,const TSharedRef<FBudget>& B,const FMeshInput& M,int32 Size)
    {
        FSourceJob* Owner=nullptr;
        if(J.Begin(B,M,S,3,Owner).Error!=EError::None||!PumpTopology(J,Size)){return false;}
        if(J.BeginGeometryPreparation().Error!=EError::None){return false;}
        for(int64 G=0;!J.IsBvhReady()&&!J.IsFailed()&&G<MaxTriangleTests;++G){J.Pump(Size);}
        if(J.BeginIntersectionCertification().Error!=EError::None){return false;}
        for(int64 G=0;!J.IsIntersectionCertified()&&!J.IsFailed()&&G<MaxTriangleTests;++G){J.Pump(Size);}
        if(J.BeginContainmentCertification().Error!=EError::None){return false;}
        for(int64 G=0;!J.IsContainmentCertified()&&!J.IsFailed()&&G<MaxTriangleTests;++G){J.Pump(Size);}
        return J.IsContainmentCertified()&&!J.IsFailed();
    };
    int64 Work[3]={-1,-1,-1}; TArray<FSurfaceReference> Baseline[3];
    int32 Runs=0,ExpectedTotal=0;
    for(int32 Fixture=0;Fixture<3;++Fixture)for(int32 Size:{1,17,8192})
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if(!TestTrue(TEXT("independent full mesh certified"),Prepare(J,B,*Inputs[Fixture],Size))){AddError(J.ProgressDiagnostic());return false;}
        const auto Vertices=J.PreparedVerticesMeters(); const auto Triangles=J.PreparedTriangles(); const auto Identity=J.Identity();
        TMap<FIntVector,TArray<int32>> Expected;
        // Enumeration bounds are widened by one cell on both sides. Every accepted pair is
        // decided by the independent integer oracle, never by a production bounds/SAT helper.
        for(int32 T=0;T<Triangles.Num();++T)
        {
            const auto& Tri=Triangles[T]; FIntVector Low,High;
            for(int32 Axis=0;Axis<3;++Axis)
            {
                const float Min=FMath::Min3(Vertices[Tri.A][Axis],Vertices[Tri.B][Axis],Vertices[Tri.C][Axis]);
                const float Max=FMath::Max3(Vertices[Tri.A][Axis],Vertices[Tri.B][Axis],Vertices[Tri.C][Axis]);
                Low[Axis]=FMath::Clamp(FMath::FloorToInt((Min-S.Origin[Axis])/S.CellSize[Axis])-1,0,63);
                High[Axis]=FMath::Clamp(FMath::FloorToInt((Max-S.Origin[Axis])/S.CellSize[Axis])+1,0,63);
            }
            for(int32 Z=Low.Z;Z<=High.Z;++Z)for(int32 Y=Low.Y;Y<=High.Y;++Y)for(int32 X=Low.X;X<=High.X;++X)
            {
                const FIntVector C(X,Y,Z);
                if(IndependentExactSAT(Vertices[Tri.A],Vertices[Tri.B],Vertices[Tri.C],C,S)){Expected.FindOrAdd(C).Add(T);}
            }
        }
        TestTrue(TEXT("oracle mesh nonempty"),Expected.Num()>0);
        if(!TestEqual(TEXT("independent full mesh surface begin"),J.BeginSurfaceMarking().Error,EError::None)){return false;}
        int32 ObservedCacheResets=0;
        for(int64 G=0;!J.IsSurfaceMarked()&&!J.IsFailed()&&G<MaxTriangleTests;++G)
        {
            if(FContactSchedulerTestAccess::TriangleCacheReset(J)){++ObservedCacheResets;}
            TestFalse(TEXT("partial certificate hidden"),J.SurfaceEvidence().bConservativeComplete);
            TestTrue(TEXT("partial references hidden"),J.SurfaceReferences()==nullptr);
            J.Pump(Size); if(J.Counters().PumpUnits>Size){AddError(J.ProgressDiagnostic());return false;}
        }
        if(!TestTrue(TEXT("oracle full mesh terminal"),J.IsSurfaceMarked())){AddError(J.ProgressDiagnostic());return false;}
        const auto& Refs=*J.SurfaceReferences(); int32 ExpectedRefs=0;
        for(const auto& Pair:Expected){ExpectedRefs+=Pair.Value.Num();}
        TestEqual(TEXT("independent exact nonempty references"),Refs.Num(),ExpectedRefs);
        TestEqual(TEXT("independent candidate cells"),J.SurfaceEvidence().CandidateCells,Expected.Num());
        for(int32 Z=0;Z<64;++Z)for(int32 Y=0;Y<64;++Y)for(int32 X=0;X<64;++X)
        {
            const FIntVector C(X,Y,Z); const auto* Cell=J.SurfaceCell(C); const auto* Want=Expected.Find(C);
            TArray<int32> Actual;
            for(int32 R=Cell?Cell->FirstReference:INDEX_NONE,Guard=0;R!=INDEX_NONE&&Guard<=Refs.Num();++Guard)
            {
                if(R<0||R>=Refs.Num()){AddError(TEXT("invalid full mesh incidence"));return false;}
                Actual.Add(Refs[R].Triangle); R=Refs[R].Next;
            }
            if(Want)
            {
                TestEqual(TEXT("oracle per cell incidence count"),Actual.Num(),Want->Num());
                // Production prepends each increasing triangle ID to the cell chain.
                for(int32 I=0;I<Actual.Num()&&I<Want->Num();++I){TestEqual(TEXT("oracle incidence order"),Actual[I],(*Want)[Want->Num()-1-I]);}
            }
            else {TestEqual(TEXT("no unpredicted cell incidence"),Actual.Num(),0);}
        }
        if(Size==1){TestEqual(TEXT("cache reset on all successive nonidentical triangles"),ObservedCacheResets,Triangles.Num()-1);}
        TestTrue(TEXT("exact axis skips exercised"),J.Counters().SurfaceZeroAxisSkips+J.Counters().SurfaceCoordinateAxisSkips>0);
        AddInfo(FString::Printf(TEXT("AxisSkip fullmesh fixture=%d pump=%d work=%lld zero=%lld coordinate=%lld refs=%d"),Fixture,Size,J.Counters().SurfaceWork,J.Counters().SurfaceZeroAxisSkips,J.Counters().SurfaceCoordinateAxisSkips,Refs.Num()));
        if(Work[Fixture]<0){Work[Fixture]=J.Counters().SurfaceWork;Baseline[Fixture]=Refs;}
        TestEqual(TEXT("oracle full mesh pump work invariant"),J.Counters().SurfaceWork,Work[Fixture]);
        TestEqual(TEXT("oracle full mesh global reference count"),Refs.Num(),Baseline[Fixture].Num());
        for(int32 I=0;I<Refs.Num()&&I<Baseline[Fixture].Num();++I)
        {TestTrue(TEXT("oracle full mesh global incidence order"),Refs[I].Triangle==Baseline[Fixture][I].Triangle&&Refs[I].Next==Baseline[Fixture][I].Next);}
        TestTrue(TEXT("oracle exact surface certificate"),J.SurfaceEvidence().bConservativeComplete&&J.SurfaceEvidence().bExactOverlapVerified);
        TestTrue(TEXT("oracle certificate identity"),J.Identity()==Identity&&J.SurfaceEvidence().Identity==Identity);
        TestFalse(TEXT("surface does not publish occupancy"),J.Snapshot().IsValid());
        TestFalse(TEXT("surface does not publish accuracy"),J.AccuracyAudit().bVerified);
        J.Cancel();TestEqual(TEXT("oracle full mesh releases budget"),B->Used(EPool::Voxel),uint64(0));++Runs;ExpectedTotal+=ExpectedRefs;
    }
    AddInfo(FString::Printf(TEXT("IndependentExactSAT full-mesh runs=%d referenceComparisons=%d fixtures=3 pumpSizes=1/17/8192"),Runs,ExpectedTotal));
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomMembershipRealPrism,
    "Game.Runes.Physics.FullRoom.SourceRealPrismMembershipSeam",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomMembershipRealPrism::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    const TArray<FVector3f> V={FVector3f(-0x1.70a3d60000000p-3f,-0x1.70a3d60000000p-3f,-0x1.8000000000000p-1f),FVector3f(0x1.70a3d60000000p-3f,-0x1.70a3d60000000p-3f,-0x1.8000000000000p-1f),FVector3f(0x1.70a3d60000000p-3f,0x1.70a3d60000000p-3f,-0x1.8000000000000p-1f),FVector3f(-0x1.70a3d60000000p-3f,0x1.70a3d60000000p-3f,-0x1.8000000000000p-1f),FVector3f(-0x1.70a3d60000000p-3f,-0x1.70a3d60000000p-3f,0x1.8000000000000p-1f),FVector3f(0x1.70a3d60000000p-3f,-0x1.70a3d60000000p-3f,0x1.8000000000000p-1f),FVector3f(0x1.70a3d60000000p-3f,0x1.70a3d60000000p-3f,0x1.8000000000000p-1f),FVector3f(-0x1.70a3d60000000p-3f,0x1.70a3d60000000p-3f,0x1.8000000000000p-1f)};
    const TArray<FSourceTriangle> T={{0,2,1,0,0},{0,3,2,0,0},{4,5,6,0,0},{4,6,7,0,0},{0,1,5,0,0},{0,5,4,0,0},{1,2,6,0,0},{1,6,5,0,0},{2,3,7,0,0},{2,7,6,0,0},{3,0,4,0,0},{3,4,7,0,0}};
    struct FExpected { int32 Group; FIntVector Cell; ECenterRegion Region; int32 Boundary, Crossings, Candidates, Ties; };
    const FExpected Cases[]={
        {0,FIntVector(0,0,0),ECenterRegion::Solid,0,64,192,0},
        {0,FIntVector(15,15,31),ECenterRegion::Solid,0,128,192,0},
        {0,FIntVector(16,16,32),ECenterRegion::Solid,0,64,192,0},
        {0,FIntVector(31,16,32),ECenterRegion::Solid,0,64,192,0},
        {0,FIntVector(31,31,32),ECenterRegion::Solid,0,64,192,0},
        {0,FIntVector(31,31,63),ECenterRegion::Solid,0,128,192,0},
        {0,FIntVector(0,31,0),ECenterRegion::Solid,0,64,192,0},
        {0,FIntVector(16,0,32),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(0,0,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,0,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,0,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,0,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,0,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,1,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,1,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,1,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,1,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,1,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,2,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,2,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,2,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,2,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,2,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,3,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,3,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,3,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,3,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,3,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,4,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,4,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,4,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,4,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,4,0),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,0,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,0,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,0,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,0,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,0,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,1,1),ECenterRegion::Exterior,0,1152,3264,0},
        {1,FIntVector(1,1,1),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(2,1,1),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(3,1,1),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(4,1,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,2,1),ECenterRegion::Exterior,0,1088,3264,0},
        {1,FIntVector(1,2,1),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(2,2,1),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(3,2,1),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(4,2,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,3,1),ECenterRegion::Exterior,0,2112,3264,0},
        {1,FIntVector(1,3,1),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(2,3,1),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(3,3,1),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(4,3,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,4,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,4,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,4,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,4,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,4,1),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,0,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,0,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,0,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,0,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,0,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,1,2),ECenterRegion::Exterior,0,1152,3264,0},
        {1,FIntVector(1,1,2),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(2,1,2),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(3,1,2),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(4,1,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,2,2),ECenterRegion::Exterior,0,2112,3264,4},
        {1,FIntVector(1,2,2),ECenterRegion::Solid,0,64,192,4},
        {1,FIntVector(2,2,2),ECenterRegion::Solid,0,64,192,4},
        {1,FIntVector(3,2,2),ECenterRegion::Solid,0,64,192,4},
        {1,FIntVector(4,2,2),ECenterRegion::Exterior,0,0,0,4},
        {1,FIntVector(0,3,2),ECenterRegion::Exterior,0,2112,3264,0},
        {1,FIntVector(1,3,2),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(2,3,2),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(3,3,2),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(4,3,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,4,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,4,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,4,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,4,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,4,2),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,0,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,0,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,0,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,0,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,0,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,1,3),ECenterRegion::Exterior,0,1152,3264,0},
        {1,FIntVector(1,1,3),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(2,1,3),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(3,1,3),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(4,1,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,2,3),ECenterRegion::Exterior,0,2176,3264,0},
        {1,FIntVector(1,2,3),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(2,2,3),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(3,2,3),ECenterRegion::Solid,0,128,192,0},
        {1,FIntVector(4,2,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,3,3),ECenterRegion::Exterior,0,2112,3264,0},
        {1,FIntVector(1,3,3),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(2,3,3),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(3,3,3),ECenterRegion::Solid,0,64,192,0},
        {1,FIntVector(4,3,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,4,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,4,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,4,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,4,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,4,3),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,0,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,0,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,0,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,0,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,0,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,1,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,1,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,1,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,1,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,1,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,2,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,2,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,2,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,2,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,2,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,3,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,3,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,3,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,3,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,3,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(0,4,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(1,4,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(2,4,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(3,4,4),ECenterRegion::Exterior,0,0,0,0},
        {1,FIntVector(4,4,4),ECenterRegion::Exterior,0,0,0,0},
        {2,FIntVector(0,0,0),ECenterRegion::Boundary,576,0,960,2},
        {3,FIntVector(0,0,0),ECenterRegion::Boundary,192,0,192,4},
        {4,FIntVector(0,0,0),ECenterRegion::Boundary,3,64,195,2},
        {5,FIntVector(0,0,0),ECenterRegion::Boundary,12,0,12,2},
        {6,FIntVector(0,0,0),ECenterRegion::Boundary,48,128,240,0},
        {7,FIntVector(0,0,0),ECenterRegion::Boundary,768,0,768,0},
    };
    FVoxelSettings Settings[8];
    Settings[0].Origin=FVector3f(-0x1.70a3d60000000p-3f,-0x1.70a3d60000000p-3f,-0x1.8000000000000p-1f); Settings[0].CellSize=FVector3f(0x1.70a3d60000000p-7f,0x1.70a3d60000000p-7f,0x1.8000000000000p-6f); Settings[0].Dimensions=FIntVector(32,32,64);
    Settings[1].Origin=FVector3f(-0x1.4000000000000p-2f,-0x1.4000000000000p-2f,-0x1.4000000000000p+0f); Settings[1].CellSize=FVector3f(0x1.0000000000000p-3f,0x1.0000000000000p-3f,0x1.0000000000000p-1f); Settings[1].Dimensions=FIntVector(5,5,5);
    Settings[2].Origin=FVector3f(0x1.e147ac0000000p-4f,0x1.e147ac0000000p-4f,-0x1.0000000000000p-2f); Settings[2].CellSize=FVector3f(0x1.0000000000000p-3f,0x1.0000000000000p-3f,0x1.0000000000000p-1f); Settings[2].Dimensions=FIntVector(1,1,1);
    Settings[3].Origin=FVector3f(0x1.e147ac0000000p-4f,-0x1.0000000000000p-4f,-0x1.0000000000000p-2f); Settings[3].CellSize=FVector3f(0x1.0000000000000p-3f,0x1.0000000000000p-3f,0x1.0000000000000p-1f); Settings[3].Dimensions=FIntVector(1,1,1);
    Settings[4].Origin=FVector3f(-0x1.0000000000000p-4f,-0x1.0000000000000p-4f,-0x1.0000000000000p+0f); Settings[4].CellSize=FVector3f(0x1.0000000000000p-3f,0x1.0000000000000p-3f,0x1.0000000000000p-1f); Settings[4].Dimensions=FIntVector(1,1,1);
    Settings[5].Origin=FVector3f(-0x1.0000000000000p-4f,-0x1.0000000000000p-4f,0x1.0000000000000p-1f); Settings[5].CellSize=FVector3f(0x1.0000000000000p-3f,0x1.0000000000000p-3f,0x1.0000000000000p-1f); Settings[5].Dimensions=FIntVector(1,1,1);
    Settings[6].Origin=FVector3f(-0.0625f,-0.24249999225139618f,-0.25f); Settings[6].CellSize=FVector3f(0.125f,0.125f,0.5f); Settings[6].Dimensions=FIntVector(1,1,1);
    Settings[7].Origin=FVector3f(-0.0625f,0.11749999225139618f,-0.25f); Settings[7].CellSize=FVector3f(0.125f,0.125f,0.5f); Settings[7].Dimensions=FIntVector(1,1,1);
    int32 Coverage=0, Runs=0;
    for (int32 Group=0; Group<8; ++Group)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if (!TestEqual(TEXT("real lattice seam begin"),FMembershipBvhTestAccess::SetupLattice(J,B,V,T,Settings[Group]).Error,EError::None)) { return false; }
        while (!FMembershipBvhTestAccess::Cleared(J) && !J.IsFailed()) { J.Pump(1); }
        TArray<int32> Trace; Trace.Init(INDEX_NONE,12); FMembershipBvhTestAccess::Trace(J,Trace,false);
        for (const FExpected& E:Cases)
        {
            if (E.Group!=Group) { continue; }
            FMembershipBvhTestAccess::SelectCell(J,E.Cell);
            int64 Before[5]={}; J.MembershipCursorStageWorkForTest(Before);
            const int64 WorkBefore=J.Counters().MembershipWork;
            int64 Last[5]={}; FMemory::Memcpy(Last,Before,sizeof(Last));
            int64 TriangleWork[12][5]={}; int32 Boundary=0,Crossings=0;
            for (int32 Guard=0; Guard<200000 && !FMembershipBvhTestAccess::CellFinished(J) && !J.IsFailed(); ++Guard)
            {
                const bool Decision=FMembershipBvhTestAccess::DecisionPending(J);
                const int32 ID=FMembershipBvhTestAccess::Triangle(J);
                const uint8 Parity=FMembershipBvhTestAccess::Parity(J);
                const int32 Refs=FMembershipBvhTestAccess::RawCell(J).BoundaryReferences;
                J.Pump(1);
                if (Decision)
                {
                    if (Parity!=FMembershipBvhTestAccess::Parity(J)) { Crossings|=1<<ID; }
                    if (Refs!=FMembershipBvhTestAccess::RawCell(J).BoundaryReferences) { Boundary|=1<<ID; }
                }
                int64 Now[5]={}; J.MembershipCursorStageWorkForTest(Now);
                for (int32 Stage=0; Stage<3; ++Stage) { TriangleWork[ID][Stage]+=Now[Stage]-Last[Stage]; }
                FMemory::Memcpy(Last,Now,sizeof(Last));
            }
            if (!TestFalse(TEXT("real seam native failure"),J.IsFailed()) || !TestTrue(TEXT("real seam bounded cell completion"),FMembershipBvhTestAccess::CellFinished(J))) { AddError(J.ProgressDiagnostic()); return false; }
            int32 Mask=0; for (int32 I=0; I<FMembershipBvhTestAccess::TraceCount(J); ++I) { TestFalse(TEXT("unique leaf visit"),(Mask&(1<<Trace[I]))!=0); Mask|=1<<Trace[I]; }
            Coverage|=Mask;
            TestEqual(TEXT("independent rational region"),uint8(FMembershipBvhTestAccess::Region(J)),uint8(E.Region));
            TestEqual(TEXT("independent boundary triangle mask"),Boundary,E.Boundary);
            TestEqual(TEXT("independent ray triangle mask"),Crossings,E.Crossings);
            TestEqual(TEXT("primitive candidate set completeness"),Mask,E.Candidates);
            TestEqual(TEXT("oracle contributions retained"),Mask&(E.Boundary|E.Crossings),E.Boundary|E.Crossings);
            int64 W[5]={}; J.MembershipCursorStageWorkForTest(W); int64 Sum=0;
            for (int32 Stage=0; Stage<5; ++Stage) { W[Stage]-=Before[Stage]; Sum+=W[Stage]; }
            AddInfo(FString::Printf(TEXT("RealPrism group=%d cell=%s mask=%x boundary=%x crossing=%x oracle_ties=%d plane=%lld yz=%lld remaining=%lld center=%lld other=%lld cursor=%lld scheduler=%lld"),Group,*E.Cell.ToString(),Mask,Boundary,Crossings,E.Ties,W[0],W[1],W[2],W[3],W[4],Sum,J.Counters().MembershipWork-WorkBefore));
            if (Group==0 || Group>=2)
            {
                for (int32 ID=0; ID<12; ++ID) { AddInfo(FString::Printf(TEXT("RealPrismTriangle group=%d cell=%s id=%d visited=%d boundary=%d crossing=%d plane=%lld yz=%lld remaining=%lld"),Group,*E.Cell.ToString(),ID,(Mask>>ID)&1,(Boundary>>ID)&1,(Crossings>>ID)&1,TriangleWork[ID][0],TriangleWork[ID][1],TriangleWork[ID][2])); }
            }
            FMembershipBvhTestAccess::NextSelected(J); ++Runs;
        }
        J.Cancel(); TestEqual(TEXT("real seam releases budget"),B->Used(EPool::Voxel),uint64(0));
    }
    int64 PumpWork[8]={};
    for (int32 Size:{1,17,8192})
    for (int32 Group=1; Group<8; ++Group)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        if (!TestEqual(TEXT("real prism pump begin"),FMembershipBvhTestAccess::SetupLattice(J,B,V,T,Settings[Group]).Error,EError::None)) { return false; }
        for (int64 Guard=0; !J.IsMembershipCertified() && !J.IsFailed() && Guard<MaxTriangleTests; ++Guard)
        {
            J.Pump(Size); TestTrue(TEXT("membership respects pump allowance"),J.Counters().PumpUnits<=Size);
        }
        if (!TestTrue(TEXT("real prism pump certified"),J.IsMembershipCertified())) { AddError(J.ProgressDiagnostic()); return false; }
        for (const FExpected& E:Cases)
        {
            if (E.Group!=Group) { continue; }
            const FCellMembership* M=J.CellMembership(E.Cell);
            if (!TestNotNull(TEXT("certified real prism membership"),M)) { return false; }
            TestEqual(TEXT("pump independent oracle region"),uint8(M->Region),uint8(E.Region));
            TestEqual(TEXT("pump independent oracle boundary count"),M->BoundaryReferences,FMath::CountBits(uint64(E.Boundary)));
        }
        if (Size==1) { PumpWork[Group]=J.Counters().MembershipWork; }
        TestEqual(TEXT("real prism work invariant over pumps"),J.Counters().MembershipWork,PumpWork[Group]);
        AddInfo(FString::Printf(TEXT("RealPrismPump group=%d pump=%d work=%lld rejected=%lld projection_skips=%lld"),Group,Size,J.Counters().MembershipWork,J.Counters().MembershipEarlyRejections,J.Counters().MembershipProjectionSkips));
        J.Cancel(); TestEqual(TEXT("real prism pump budget released"),B->Used(EPool::Voxel),uint64(0));
    }
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        TestEqual(TEXT("membership reservation measurement"),FMembershipBvhTestAccess::SetupLattice(J,B,V,T,Settings[3]).Error,EError::None);
        const uint64 Required=B->Used(EPool::Voxel); J.Cancel();
        auto Tight=MakeShared<FBudget>(Required-1); FSourceJob Refused;
        TestEqual(TEXT("membership prepaid reservation refusal"),FMembershipBvhTestAccess::SetupLattice(Refused,Tight,V,T,Settings[3]).Error,EError::Budget);
        Refused.Cancel(); TestEqual(TEXT("membership refusal releases budget"),Tight->Used(EPool::Voxel),uint64(0));
    }
    for (int32 Mode=0; Mode<2; ++Mode)
    {
        auto B=MakeShared<FBudget>(); FSourceJob J;
        TestEqual(TEXT("interrupt exact YZ setup"),FMembershipBvhTestAccess::SetupLattice(J,B,V,T,Settings[3]).Error,EError::None);
        for (int32 Guard=0; J.Counters().MembershipCursorWorkForTest<4000 && !J.IsFailed() && Guard<200000; ++Guard) { J.Pump(1); }
        TestTrue(TEXT("interrupt exercised exact cursor"),J.Counters().MembershipCursorWorkForTest>=4000);
        if (Mode==0) { J.Cancel(); }
        else { J.InjectMembershipFaultAfter(0); TestEqual(TEXT("YZ interrupted fault"),J.Pump(17).Error,EError::Fault); }
        TestFalse(TEXT("interrupt does not certify"),J.IsMembershipCertified());
        J.Cancel(); TestEqual(TEXT("YZ interrupted staging released"),B->Used(EPool::Voxel),uint64(0));
    }
    TestEqual(TEXT("all twelve primitive leaves exercised"),Coverage,4095);
    TestEqual(TEXT("eight actual centers plus complete 125 smaller cells plus exact face and edge plus side-face probes"),Runs,139);
    AddInfo(FString::Printf(TEXT("RealPrism coverage=%x oracle_cells=%d actual=8 small_complete=125 boundary_probes=4"),Coverage,Runs));
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSourceSharedVertexFilterParity,
    "Game.Runes.Physics.FullRoom.SourceSharedVertexFilterParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomSourceSharedVertexFilterParity::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource;
    using namespace RuneRoomSparseVoxel;
    const int32 Orders[6][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
    uint32 TinyBits=1, HugeBits=0x7f7fffff;
    float Tiny=0, Huge=0;
    FMemory::Memcpy(&Tiny,&TinyBits,4);
    FMemory::Memcpy(&Huge,&HugeBits,4);
    for (int32 Fixture=0; Fixture<10; ++Fixture)
    {
        TArray<FVector3f> V={{0,0,0},{2,0,0},{0,2,0},{0,0,2},{1,1,2}};
        bool SameShell=true;
        const bool MustFilter=Fixture==0 || Fixture==1 || Fixture==9;
        if (Fixture==1) { V[3].Z=-2; V[4].Z=-2; }
        if (Fixture==2) { V[4].Z=-2; }
        if (Fixture==3) { V[3]={-2,0,0}; V[4]={0,-2,0}; }
        if (Fixture==4) { V[3]={1,0,1}; V[4]={2,0,2}; }
        if (Fixture==5) { V[1]={1,0,1}; V[2]={2,0,2}; }
        if (Fixture==6) { SameShell=false; }
        if (Fixture==7) { for (FVector3f& P : V) { P*=Tiny; } }
        if (Fixture==8)
        {
            V={{1,1,1},{2,1,1},{1,2,1},{1,1,1+FLT_EPSILON},{2,2,1+FLT_EPSILON}};
        }
        if (Fixture==9)
        {
            V={{0,0,0},{Huge,0,0},{0,Huge,0},{0,0,Huge},{Huge,Huge,Huge}};
        }
        V.Add(FVector3f::ZeroVector);
        for (int32 OA=0; OA<6; ++OA)
        for (int32 OB=0; OB<6; ++OB)
        {
            const uint32 IA[3]={0,1,2}, IB[3]={0,3,4};
            const FSourceTriangle A={IA[Orders[OA][0]],IA[Orders[OA][1]],IA[Orders[OA][2]],0};
            const FSourceTriangle B={IB[Orders[OB][0]],IB[Orders[OB][1]],IB[Orders[OB][2]],0};
            EError Oracle=EError::None;
            for (int32 Forced=1; Forced>=0; --Forced)
            {
                int64 ExpectedWork=-1;
                int64 ExpectedFilters=-1, ExpectedFallbacks=-1;
                FWorkCounters ExpectedCounters;
                for (const int32 Size : {1,17,8192})
                {
                    auto Budget=MakeShared<FBudget>();
                    FSourceJob J;
                    TestEqual(TEXT("shared vertex production seam admission"),
                        FContactSchedulerTestAccess::BeginPair(J,Budget,V,A,B,SameShell).Error,EError::None);
                    if (Forced) { J.ForcePairVMForTest(); }
                    bool Bounded=true;
                    for (int32 Guard=0; !J.IsFailed() && !FContactSchedulerTestAccess::PairComplete(J) && Guard<2000000; ++Guard)
                    {
                        FContactSchedulerTestAccess::PumpPair(J,Size);
                        Bounded &= J.Counters().PumpUnits<=Size;
                    }
                    TestTrue(TEXT("shared vertex bounded pump accounting"),Bounded);
                    TestTrue(TEXT("shared vertex terminal decision reached"),J.IsFailed() || FContactSchedulerTestAccess::PairComplete(J));
                    if (Forced) { Oracle=J.Error().Error; }
                    else { TestEqual(TEXT("shared vertex forced VM semantic parity"),J.Error().Error,Oracle); }
                    if (!Forced && MustFilter)
                    {
                        TestEqual(TEXT("new shared vertex sufficient proof hit"),J.Counters().CertifiedPairFilters,int64(1));
                        TestEqual(TEXT("new shared vertex proof avoids VM"),J.Counters().PairFilterFallbacks,int64(0));
                    }
                    if (!Forced && (Fixture==3 || Fixture==4 || Fixture==5 || Fixture==7 || Fixture==8))
                    { TestEqual(TEXT("shared vertex uncertain or degenerate retains fallback"),J.Counters().PairFilterFallbacks,int64(1)); }
                    const FWorkCounters& C=J.Counters();
                    TestTrue(TEXT("VM exact units included"),C.PairVMExactWork<=C.PairVMWork);
                    TestTrue(TEXT("disjoint intersection work categories"),C.PairFilterWork+C.PairVMWork<=C.IntersectionWork);
                    TestEqual(TEXT("shared1 pair bucket"),C.Shared1Pairs,int64(SameShell ? 1 : 0));
                    TestEqual(TEXT("shared1 acceptance bucket"),C.Shared1Accepts,SameShell ? C.CertifiedPairFilters : int64(0));
                    TestEqual(TEXT("shared1 fallback bucket"),C.Shared1Fallbacks,SameShell ? C.PairFilterFallbacks : int64(0));
                    TestEqual(TEXT("shared1 exact aggregation elisions"),C.Shared1AggregationElisions,int64(SameShell && !Forced ? 2 : 0));
                    TestEqual(TEXT("shared1 filter cost bucket"),C.Shared1FilterWork,SameShell ? C.PairFilterWork : int64(0));
                    TestEqual(TEXT("shared1 VM cost bucket"),C.Shared1VMWork,SameShell ? C.PairVMWork : int64(0));
                    if (Forced) { TestTrue(TEXT("forced VM arithmetic actually measured"),C.PairVMExactWork>0); }
                    if (Fixture==4 || Fixture==5) { TestEqual(TEXT("collinear error category remains degenerate"),J.Error().Error,EError::Degenerate); }
                    TestFalse(TEXT("shared vertex pair cannot publish mesh authority"),J.Topology().bGeometryIntersectionVerified);
                    if (ExpectedWork<0)
                    {
                        ExpectedCounters=C;
                        ExpectedWork=J.Counters().IntersectionWork;
                        ExpectedFilters=J.Counters().CertifiedPairFilters;
                        ExpectedFallbacks=J.Counters().PairFilterFallbacks;
                    }
                    else
                    {
                        TestEqual(TEXT("shared vertex exact VM bucket pump parity"),C.PairVMExactWork,ExpectedCounters.PairVMExactWork);
                        TestEqual(TEXT("shared vertex pair bucket pump parity"),C.Shared1Pairs,ExpectedCounters.Shared1Pairs);
                        TestEqual(TEXT("shared vertex accepts pump parity"),C.Shared1Accepts,ExpectedCounters.Shared1Accepts);
                        TestEqual(TEXT("shared vertex fallbacks pump parity"),C.Shared1Fallbacks,ExpectedCounters.Shared1Fallbacks);
                        TestEqual(TEXT("shared vertex elisions pump parity"),C.Shared1AggregationElisions,ExpectedCounters.Shared1AggregationElisions);
                        TestEqual(TEXT("shared vertex filter work pump parity"),C.Shared1FilterWork,ExpectedCounters.Shared1FilterWork);
                        TestEqual(TEXT("shared vertex VM work pump parity"),C.Shared1VMWork,ExpectedCounters.Shared1VMWork);
                        TestEqual(TEXT("shared vertex filter total pump parity"),C.PairFilterWork,ExpectedCounters.PairFilterWork);
                        TestEqual(TEXT("shared vertex VM total pump parity"),C.PairVMWork,ExpectedCounters.PairVMWork);
                        TestEqual(TEXT("shared vertex other records pump parity"),C.IntersectionWork-C.PairFilterWork-C.PairVMWork,
                            ExpectedCounters.IntersectionWork-ExpectedCounters.PairFilterWork-ExpectedCounters.PairVMWork);
                        TestEqual(TEXT("shared vertex pump size independent work"),J.Counters().IntersectionWork,ExpectedWork);
                        TestEqual(TEXT("shared vertex pump size independent filters"),J.Counters().CertifiedPairFilters,ExpectedFilters);
                        TestEqual(TEXT("shared vertex pump size independent fallback"),J.Counters().PairFilterFallbacks,ExpectedFallbacks);
                    }
                    J.Cancel();
                    TestEqual(TEXT("shared vertex cleanup baseline"),Budget->Used(EPool::Voxel),uint64(0));
                }
            }
        }
    }
    for (int32 Mode=0; Mode<3; ++Mode)
    for (const int32 Size : {1,17,8192})
    {
        auto Budget=MakeShared<FBudget>(); FSourceJob J;
        const TArray<FVector3f> V={{0,0,0},{2,0,0},{0,2,0},{0,0,2},{1,1,2},{0,0,0}};
        FContactSchedulerTestAccess::BeginPair(J,Budget,V,{0,1,2,0},{0,3,4,0},true);
        for (int32 Guard=0; !J.IsFailed() && !FContactSchedulerTestAccess::Filtering(J) && Guard<2000; ++Guard) { J.Pump(1); }
        TestTrue(TEXT("shared vertex filter suspension reached"),FContactSchedulerTestAccess::Filtering(J));
        J.Pump(1);
        if (Mode==0) { J.Cancel(); }
        if (Mode==1) { J.InjectIntersectionFaultAfter(0); J.Pump(Size); }
        if (Mode==2) { FContactSchedulerTestAccess::TotalCeilingNow(J); J.Pump(Size); }
        TestTrue(TEXT("shared vertex interrupted operation terminal"),J.IsFailed());
        TestFalse(TEXT("shared vertex interruption cannot certify"),J.Topology().bGeometryIntersectionVerified);
        TestEqual(TEXT("shared vertex interruption cleanup"),Budget->Used(EPool::Voxel),uint64(0));
        TestEqual(TEXT("interrupted seam clean rebegin"),FContactSchedulerTestAccess::BeginPair(J,Budget,V,{0,1,2,0},{0,3,4,0},true).Error,EError::None);
        TestEqual(TEXT("rebegin clears error"),J.Error().Error,EError::None);
        TestEqual(TEXT("rebegin clears counters"),J.Counters().IntersectionWork,int64(0));
        for (int32 Guard=0; !J.IsFailed() && !FContactSchedulerTestAccess::PairComplete(J) && Guard<2000000; ++Guard)
        { FContactSchedulerTestAccess::PumpPair(J,Size); }
        TestTrue(TEXT("rebegin clean decision"),FContactSchedulerTestAccess::PairComplete(J) && !J.IsFailed());
        TestEqual(TEXT("rebegin fresh shared1 bucket"),J.Counters().Shared1Pairs,int64(1));
        J.Cancel(); TestEqual(TEXT("rebegin cleanup"),Budget->Used(EPool::Voxel),uint64(0));
    }
    return true;
}
#endif
