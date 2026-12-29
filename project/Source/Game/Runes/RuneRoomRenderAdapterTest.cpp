#include "RuneRoomRenderAdapter.h"
#include "RuneRoomGeneratedMeshComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomRenderAdapter
{
class FFixtureResources final : public IResources
{
public:
    uint32 InFlight=0,Uploaded=0; uint64 PhysicalTransactionId=0,NativeBytes=4096; bool Ack=false,Fence=false,Sealed=false,ReleaseAck=false,ReleaseFence=false,Retiring=false;
    bool bRetirementRequired=false;
    bool bRetirementMeasured=false;
    virtual bool Initialize(uint32,uint32,uint64 InPhysicalTransactionId) override { PhysicalTransactionId=InPhysicalTransactionId; bRetirementRequired=true; ++InFlight; return true; }
    virtual bool Upload(EStream,uint32,const void*,uint32 N) override { Uploaded+=N; ++InFlight; return true; }
    virtual bool Seal() override { Sealed=true; ++InFlight; return true; }
    virtual void Poll() override {}
    virtual bool Ready() const override { return Sealed && Ack && Fence && InFlight==0; }
    virtual bool Failed() const override { return false; }
    virtual uint32 Outstanding() const override { return InFlight; }
    virtual void Retire() override { Retiring=true; }
    virtual bool Retired() const override { return Retiring && ReleaseAck && ReleaseFence && InFlight==0; }
    virtual bool NativeAllocationMeasured(uint64& OutBytes,uint32& OutBuffers) const override
    { OutBytes=NativeBytes; OutBuffers=4; return bRetirementRequired && PhysicalTransactionId!=0 && NativeBytes!=0; }
    virtual bool NativeRetirementRequired() const override { return bRetirementRequired; }
    virtual bool NativeRetirementMeasured() const override { return bRetirementMeasured; }
    virtual uint64 NativePhysicalTransactionId() const override { return PhysicalTransactionId; }
    virtual bool RecordNativeRetirement(uint64 InPhysicalTransactionId,uint64 InBytes) override
    {
        if (!bRetirementRequired || !Retiring || bRetirementMeasured || !InPhysicalTransactionId || InPhysicalTransactionId!=PhysicalTransactionId ||
            !InBytes || InBytes!=NativeBytes) return false;
        bRetirementMeasured=true; return true;
    }
};
struct FFixture
{
    TSharedRef<FBudget> Budget=MakeShared<FBudget>();
    FSource Root;
    TSharedPtr<RuneRoomMeshJobs::FRevisionToken> Token=MakeShared<RuneRoomMeshJobs::FRevisionToken>();
    TSharedPtr<RuneRoomMeshJobs::FMapping> Mapping=MakeShared<RuneRoomMeshJobs::FMapping>();
    RuneRoomMeshJobs::FOutput Output;
    TSharedPtr<RuneRoomMeshJobs::FChunkMesh> AuthoredChunk; // fixture writer, used only before admission
    TArray<UMaterialInterface*> Materials;
    bool Build()
    {
        if (FSnapshot::Create(Budget,FIntVector(1,1,1),711,Root)!=RuneRoomSparseVoxel::EResult::Ok) return false;
        Mapping->OriginalRoot=Root; Mapping->Sections[0]={true,19};
        auto C=MakeShared<RuneRoomMeshJobs::FChunkMesh>(); AuthoredChunk=C;
        if (Budget->Reserve(EPool::Render,RuneRoomMeshJobs::FChunkMesh::ChargeBytes(),C->Charge)!=RuneRoomSparseVoxel::EResult::Ok) return false;
        C->QuadCount=1; C->Quads.Reset(new RuneRoomMeshJobs::FQuad[1]);
        C->Vertices.Reset(new RuneRoomMeshJobs::FVertex[4]); C->Indices.Reset(new uint32[6]);
        C->Quads[0].Key={711,19,0,false};
        for (int32 I=0;I<4;++I)
        { C->Vertices[I].PositionM=FVector(I&1,(I>>1)&1,0); C->Vertices[I].Normal=FVector::UpVector; C->Vertices[I].UV={0,0}; }
        const uint32 Indices[6]={0,1,2,2,1,3}; for (int32 I=0;I<6;++I) C->Indices[I]=Indices[I];
        auto R=MakeShared<RuneRoomMeshJobs::FResult>();
        if (Budget->Reserve(EPool::Render,sizeof(RuneRoomMeshJobs::FResult)+AllocationAllowance,R->Charge)!=RuneRoomSparseVoxel::EResult::Ok) return false;
        R->Input.Snapshot=Root; R->Input.Mapping=Mapping; R->Input.Token=Token;
        R->Input.Generation=Token->Generation; R->Input.Revision=Root->Revision(); R->Chunks[0]=C; R->Count=1;
        Output=R; Materials.SetNumZeroed(SectionSlots); return true;
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRendererFixture,"Game.Rune.Room.RenderAdapter.BoundedLifecycle",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRendererFixture::RunTest(const FString&)
{
    using namespace RuneRoomRenderAdapter;
    FFixture F; if (!TestTrue(TEXT("source fixture"),F.Build())) return false;
    const uint64 Baseline=F.Budget->Used(EPool::Render);
    FAdapter A(F.Budget); auto R=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    TestTrue(TEXT("begin reserves before conversion"),A.Begin(F.Output,F.Materials,17,R));
    int32 Used=0; A.PumpCpu(1,Used,8); TestEqual(TEXT("tiny call prepays one"),Used,1);
    A.PumpCpu(100000,Used,8); TestTrue(TEXT("oversized call clamps"),Used<=4096);
    for (int32 Pump=0;Pump<4096 && !R->Sealed;++Pump)
    {
        R->InFlight=0; const uint32 Before=R->Uploaded;
        A.PumpCpu(4096,Used,8);
        TestTrue(TEXT("work bound"),Used<=4096); TestTrue(TEXT("upload byte bound"),R->Uploaded-Before<=8);
        TestTrue(TEXT("command ceiling"),R->InFlight<=MaxOutstanding);
    }
    TestTrue(TEXT("incremental conversion sealed"),R->Sealed);
    R->InFlight=0; R->Ack=true; A.Poll(); TestTrue(TEXT("ack alone insufficient"),A.State()==RuneRoomRenderAdapter::EState::AwaitingGPU);
    R->Fence=true; A.Poll(); TestTrue(TEXT("ack plus GPU fence"),A.State()==RuneRoomRenderAdapter::EState::Ready);
    auto B=A.Candidate(); TestEqual(TEXT("four used vertices"),B->Vertices,4u);
    TestEqual(TEXT("exterior section index count"),B->Sections[0].Count,6u);
    TestEqual(TEXT("cm conversion once"),B->Positions[1].X,100.0f);
    TestEqual(TEXT("section scatter"),B->Indices[5],3u); B.Reset();
    URuneRoomGeneratedMeshComponent* C=NewObject<URuneRoomGeneratedMeshComponent>();
    TestTrue(TEXT("final gate commit"),A.CommitIfCurrent(*C));
    TestTrue(TEXT("query geometry explicit"),C->QueryBundle()==A.QueryBundle());
    A.Cancel(); const uint64 Charged=F.Budget->Used(EPool::Render);
    TestFalse(TEXT("retirement ack missing"),A.Retirement());
    R->ReleaseAck=true; TestFalse(TEXT("retirement fence missing"),A.Retirement());
    TestEqual(TEXT("charge retained until actual retirement"),F.Budget->Used(EPool::Render),Charged);
    R->ReleaseFence=true;
    TestFalse(TEXT("release fence without native retirement measurement retains resources"),A.Retirement());
    TestFalse(TEXT("wrong transaction retirement rejected"),R->RecordNativeRetirement(18,R->NativeBytes));
    TestFalse(TEXT("wrong native byte count rejected"),R->RecordNativeRetirement(17,R->NativeBytes+1));
    TestTrue(TEXT("matching native retirement accepted once"),R->RecordNativeRetirement(17,R->NativeBytes));
    TestFalse(TEXT("retirement receipt replay rejected"),R->RecordNativeRetirement(17,R->NativeBytes));
    for (int32 I=0;I<16 && !A.HasLifecycleRetired();++I) A.Retirement();
    TestTrue(TEXT("render drain stages retain source at lifecycle boundary"),A.HasLifecycleRetired());
    A.ReleaseRetiredAtLifecycleBoundary();
    TestEqual(TEXT("adapter discharge preserves source charge"),F.Budget->Used(EPool::Render),Baseline);
    auto R2=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    TestTrue(TEXT("reuse admission"),A.Begin(F.Output,F.Materials,17,R2)); ++F.Token->Generation;
    A.PumpCpu(4096,Used); TestTrue(TEXT("stale generation rejects"),A.State()==RuneRoomRenderAdapter::EState::Stale);
    TestFalse(TEXT("stale cannot publish"),A.CommitIfCurrent(*C));
    R2->ReleaseAck=R2->ReleaseFence=true; R2->bRetirementMeasured=true;
    for (int32 I=0;I<16 && !A.HasLifecycleRetired();++I) A.Retirement();
    TestTrue(TEXT("stale charged drain"),A.HasLifecycleRetired()); A.ReleaseRetiredAtLifecycleBoundary();
    --F.Token->Generation; F.Budget->FailReservationAfter(0);
    TestFalse(TEXT("reservation failure preserves original"),A.Begin(F.Output,F.Materials,17,R2));
    TestEqual(TEXT("failure no adapter bytes"),F.Budget->Used(EPool::Render),Baseline);
    F.Budget->FailReservationAfter(INDEX_NONE);
    auto ZeroId=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    TestFalse(TEXT("zero transaction rejected before resource work"),A.Begin(F.Output,F.Materials,0,ZeroId));
    auto Drain=[&A](const TSharedPtr<FFixtureResources,ESPMode::ThreadSafe>& Backend)
    {
        Backend->InFlight=0; Backend->ReleaseAck=Backend->ReleaseFence=true; Backend->bRetirementMeasured=true;
        for (int32 I=0;I<16 && !A.HasLifecycleRetired();++I) A.Retirement();
        A.ReleaseRetiredAtLifecycleBoundary();
    };
    auto Tiny=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    TestTrue(TEXT("tiny-call admission"),A.Begin(F.Output,F.Materials,17,Tiny));
    for (int32 I=0;I<300000 && !Tiny->Sealed;++I)
    { Tiny->InFlight=0; A.PumpCpu(1,Used); if (Used>1) AddError(TEXT("tiny work bound")); }
    TestTrue(TEXT("Pump(1) eventual finite progress"),Tiny->Sealed);
    A.AbortReplacement(); Drain(Tiny);
    auto Early=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    A.Begin(F.Output,F.Materials,17,Early); A.AbortReplacement(); Drain(Early);
    TestFalse(TEXT("cancel before init submits no upload"),Early->Sealed);
    TestFalse(TEXT("cancel before init has no native retirement obligation"),Early->bRetirementRequired);
    auto Upload=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    A.Begin(F.Output,F.Materials,17,Upload);
    for (int32 I=0;I<256 && Upload->Uploaded==0;++I)
    { Upload->InFlight=0; A.PumpCpu(4096,Used,8); }
    TestTrue(TEXT("during upload reached"),Upload->Uploaded>0); A.AbortReplacement();
    TestFalse(TEXT("in-flight cancel retains"),A.Retirement()); Drain(Upload);
    // Mutable fixture chunks are edited only BEFORE admission, never after publication.
    for (int32 Bad=0;Bad<3;++Bad)
    {
        FFixture Invalid; TestTrue(TEXT("invalid source setup"),Invalid.Build());
        auto* Chunk=Invalid.AuthoredChunk.Get();
        if (Bad==0) Chunk->Vertices[0].UV.X=double(MAX_flt)*2;
        else Chunk->Vertices[0].Normal=Bad==1?FVector::ZeroVector:FVector(0,0,2);
        FAdapter Reject(Invalid.Budget); auto Backend=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
        Reject.Begin(Invalid.Output,Invalid.Materials,17,Backend);
        for (int32 I=0;I<256 && Reject.State()==RuneRoomRenderAdapter::EState::Cpu;++I) Reject.PumpCpu(4096,Used);
        TestTrue(TEXT("UV overflow/zero/nonunit normal rejected"),Reject.State()==RuneRoomRenderAdapter::EState::Failed);
        Backend->ReleaseAck=Backend->ReleaseFence=true; Backend->bRetirementMeasured=true;
        for (int32 I=0;I<16 && !Reject.HasLifecycleRetired();++I) Reject.Retirement();
        Reject.ReleaseRetiredAtLifecycleBoundary();
    }
    // Geometry reservation boundary: descriptor succeeds, second reservation fails.
    F.Budget->FailReservationAfter(1);
    auto Boundary=MakeShared<FFixtureResources,ESPMode::ThreadSafe>(); A.Begin(F.Output,F.Materials,17,Boundary);
    A.PumpCpu(4096,Used); TestTrue(TEXT("geometry reservation failure"),A.State()==RuneRoomRenderAdapter::EState::Failed);
    Drain(Boundary); F.Budget->FailReservationAfter(INDEX_NONE);
    auto MakeReady=[&A,&F,&Used](const TSharedPtr<FFixtureResources,ESPMode::ThreadSafe>& Backend)
    {
        A.Begin(F.Output,F.Materials,17,Backend);
        for (int32 I=0;I<256 && !Backend->Sealed;++I)
        { Backend->InFlight=0; A.PumpCpu(4096,Used); }
        Backend->InFlight=0; Backend->Ack=Backend->Fence=true; A.Poll();
    };
    auto First=MakeShared<FFixtureResources,ESPMode::ThreadSafe>(); MakeReady(First);
    TestTrue(TEXT("transaction ID forwarded to backend"),First->PhysicalTransactionId==17);
    TestTrue(TEXT("first publication for replacement"),A.CommitIfCurrent(*C));
    A.AbortReplacement(); TestTrue(TEXT("abort with no candidate preserves committed mode"),A.State()==RuneRoomRenderAdapter::EState::Committed);
    TestFalse(TEXT("live publication not AllRetired"),A.AllRetired());
    TestFalse(TEXT("live publication retirement not shutdown done"),A.Retirement());
    auto Held=A.QueryBundle();
    auto Second=MakeShared<FFixtureResources,ESPMode::ThreadSafe>(); MakeReady(Second);
    TestTrue(TEXT("replacement publication"),A.CommitIfCurrent(*C));
    First->ReleaseAck=First->ReleaseFence=true; First->bRetirementMeasured=true;
    const uint64 OldCharge=F.Budget->Used(EPool::Render);
    TestFalse(TEXT("old query owner blocks retirement"),A.Retirement());
    TestEqual(TEXT("held old full accounting"),F.Budget->Used(EPool::Render),OldCharge);
    Held.Reset(); Drain(First);
    auto FailedReplacement=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    F.Budget->FailReservationAfter(1); A.Begin(F.Output,F.Materials,17,FailedReplacement); A.PumpCpu(4096,Used);
    auto Preserved=C->QueryBundle();
    A.AbortReplacement(); TestTrue(TEXT("abort preserves prior component"),C->QueryBundle()==Preserved);
    Drain(FailedReplacement); Preserved.Reset(); F.Budget->FailReservationAfter(INDEX_NONE);
    A.Cancel();
    auto Rebegin=MakeShared<FFixtureResources,ESPMode::ThreadSafe>();
    TestFalse(TEXT("cancel-all blocks Begin while committed retained"),A.Begin(F.Output,F.Materials,17,Rebegin));
    A.AbortReplacement(); TestTrue(TEXT("empty abort cannot weaken cancel-all"),A.State()==RuneRoomRenderAdapter::EState::Cancelled);
    Second->InFlight=0; Second->ReleaseAck=Second->ReleaseFence=true; Second->bRetirementMeasured=true;
    for (int32 I=0;I<16 && !A.NeedsLifecycleRelease();++I)
        TestFalse(TEXT("staged shutdown never early true"),A.Retirement());
    TestTrue(TEXT("held lifecycle explicitly signalled"),A.NeedsLifecycleRelease());
    TestFalse(TEXT("lifecycle-held not AllRetired"),A.AllRetired());
    TestFalse(TEXT("lifecycle-held Retirement not complete"),A.Retirement());
    TestFalse(TEXT("lifecycle-held Begin blocked"),A.Begin(F.Output,F.Materials,17,Rebegin));
    TestFalse(TEXT("lifecycle-held commit blocked"),A.CommitIfCurrent(*C));
    A.ReleaseRetiredAtLifecycleBoundary();
    TestTrue(TEXT("explicit lifecycle discharge completes shutdown"),A.AllRetired());
    TestTrue(TEXT("Retirement true only after all discharge"),A.Retirement());
    TestTrue(TEXT("Begin reusable only after cancel-all fully drains"),A.Begin(F.Output,F.Materials,17,Rebegin));
    A.Cancel(); A.AbortReplacement(); TestTrue(TEXT("pending abort does not weaken cancel-all"),A.State()==RuneRoomRenderAdapter::EState::Cancelled);
    Drain(Rebegin); TestTrue(TEXT("second cancel-all complete"),A.AllRetired());
    TestEqual(TEXT("all scoped renderer charges discharged"),F.Budget->Used(EPool::Render),Baseline);
    return true;
}
#endif
