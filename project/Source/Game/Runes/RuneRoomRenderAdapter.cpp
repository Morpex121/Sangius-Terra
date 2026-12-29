#include "RuneRoomRenderAdapter.h"
#include "RuneRoomGeneratedMeshComponent.h"
#include "../Physics/PhysicalUnits.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UObjectGlobals.h"

namespace RuneRoomRenderAdapter
{
bool FBundle::Current() const
{
    if (!Source || !Source->Input.Snapshot || !Source->Input.Token || !Source->Input.Mapping) return false;
    const auto& I=Source->Input;
    return I.Token->Generation==I.Generation && I.Snapshot->Revision()==I.Revision &&
        I.Snapshot->HasRoot(I.Mapping->OriginalRoot);
}
void FBundle::AddReferencedObjects(FReferenceCollector& C)
{ for (auto& M:Materials) C.AddReferencedObject(M); }
FAdapter::~FAdapter()
{
    // Owner lifetime is mandatory: destruction cannot discharge in-flight GPU work.
    checkf(!Pending && !Committed && !Old && !LifecycleRetired,TEXT("Drain Rune renderer Retirement before destroying its owner"));
}
bool FAdapter::Begin(const RuneRoomMeshJobs::FOutput& S,const TArray<UMaterialInterface*>& M,
    uint64 InPhysicalTransactionId,
    const TSharedPtr<IResources,ESPMode::ThreadSafe>& Backend)
{
    check(IsInGameThread());
    if (!InPhysicalTransactionId || (bCancelAll && !AllRetired()) || RetirementStage!=0 || Pending || Old || LifecycleRetired || !S || !S->Input.Snapshot || !S->Input.Snapshot->UsesBudget(Budget) ||
        S->Count<0 || S->Count>MaxChunks || M.Num()!=SectionSlots ||
        (Backend && Backend->NativePhysicalTransactionId()!=0 && Backend->NativePhysicalTransactionId()!=InPhysicalTransactionId)) return false;
    FReservation R;
    if (Budget->Reserve(EPool::Render,sizeof(FBundle)+NativeAllowance+AllocationAllowance,R)!=RuneRoomSparseVoxel::EResult::Ok) return false;
    Pending=MakeShared<FBundle>(); Pending->Charge=MoveTemp(R); Pending->Source=S;
    Pending->PhysicalTransactionId=InPhysicalTransactionId;
    for (int32 I=0;I<SectionSlots;++I) Pending->Materials[I]=M[I]; // fixed admission metadata only
    if (!Pending->Current()) { Stop(EState::Stale); return false; }
    Pending->Resources=Backend ? Backend : MakeNativeResources();
    Stage=EStage::CountChunks; Status=EState::Cpu; WorkUnits=0;
    Chunk=Entry=Section=Prefix=UploadOffset=Credit=0; Stream=EStream::Position;
    PhysicalTransactionId=InPhysicalTransactionId;
    bInitSubmitted=bRetireRequested=bCancelAll=false; return true;
}
void FAdapter::Stop(EState S) { Status=S; }
bool FAdapter::Unit(uint32& UploadBudget)
{
    auto& B=*Pending; const auto& S=*B.Source;
    if (Stage==EStage::CountChunks)
    {
        if (Chunk==uint32(S.Count)) { Stage=EStage::Allocate; return true; }
        const auto& C=S.Chunks[Chunk];
        if (!C || (C->QuadCount>0 && (!C->Quads || !C->Vertices || !C->Indices)) || C->QuadCount<0 || C->QuadCount>RuneRoomMeshJobs::MaxQuads ||
            uint64(B.Quads)+C->QuadCount>MaxUsedQuads) { Stop(EState::Failed); return true; }
        B.ChunkVertexBase[Chunk++]=B.Quads*4; B.Quads+=C->QuadCount; return true;
    }
    if (Stage==EStage::Allocate)
    {
        B.Vertices=B.Quads*4; B.IndexCount=B.Quads*6;
        const uint64 Bytes=uint64(B.Vertices)*(sizeof(FPosition)+sizeof(FTangents)+sizeof(FTexCoord))+uint64(B.IndexCount)*4;
        // CPU geometry + GPU buffers + two copied upload commands. Source charge remains live.
        if (Budget->Reserve(EPool::Render,2*Bytes+MaxOutstanding*UploadBlockBytes+4*AllocationAllowance,B.GeometryCharge)!=RuneRoomSparseVoxel::EResult::Ok)
        { Stop(EState::Failed); return true; }
        B.Positions.Reset(new FPosition[B.Vertices]); B.Tangents.Reset(new FTangents[B.Vertices]);
        B.UVs.Reset(new FTexCoord[B.Vertices]); B.Indices.Reset(new uint32[B.IndexCount]);
        Stage=EStage::ClearSections; return true;
    }
    if (Stage==EStage::ClearSections)
    {
        B.Sections[Section++]={0,0,0,0,false};
        if (Section==SectionSlots) { Section=0; Chunk=Entry=0; Stage=EStage::CountSections; } return true;
    }
    if (Stage==EStage::Prefix)
    {
        auto& D=B.Sections[Section++]; D.First=D.Cursor=Prefix; Prefix+=D.Count;
        if (Section==SectionSlots) { Chunk=Entry=0; Stage=EStage::Vertices; } return true;
    }
    if (Stage==EStage::CountSections || Stage==EStage::Vertices || Stage==EStage::Scatter)
    {
        if (Chunk==uint32(S.Count))
        {
            if (Stage==EStage::CountSections) { Stage=EStage::Prefix; Section=0; }
            else if (Stage==EStage::Vertices) Stage=EStage::Scatter;
            else Stage=EStage::InitGPU;
            Chunk=Entry=0; return true;
        }
        const auto& C=*S.Chunks[Chunk]; const uint32 Count=C.QuadCount*(Stage==EStage::Vertices?4:1);
        if (Entry==Count) { ++Chunk; Entry=0; return true; }
        if (Stage==EStage::Vertices)
        {
            const auto& V=C.Vertices[Entry]; const uint32 N=B.ChunkVertexBase[Chunk]+Entry++;
            const FVector P(PhysicalUnits::MToCm(V.PositionM.X),PhysicalUnits::MToCm(V.PositionM.Y),PhysicalUnits::MToCm(V.PositionM.Z)), Z=FVector(V.Normal);
            if (P.ContainsNaN() || Z.ContainsNaN() || P.GetAbsMax()>MAX_flt ||
                !FMath::IsNearlyEqual(Z.SizeSquared(),1.0,1.e-5) ||
                !FMath::IsFinite(V.UV.X) || !FMath::IsFinite(V.UV.Y) ||
                FMath::Abs(V.UV.X)>MAX_flt || FMath::Abs(V.UV.Y)>MAX_flt)
            { Stop(EState::Failed); return true; }
            const FVector X=FVector::CrossProduct(FMath::Abs(Z.Z)<0.9?FVector::UpVector:FVector::ForwardVector,Z).GetSafeNormal();
            B.Positions[N]={float(P.X),float(P.Y),float(P.Z)};
            B.Tangents[N]={{float(X.X),float(X.Y),float(X.Z),0},{float(Z.X),float(Z.Y),float(Z.Z),1}};
            B.UVs[N]={float(V.UV.X),float(V.UV.Y)}; B.Bounds+=P; return true;
        }
        const auto& Q=C.Quads[Entry]; const uint32 Slot=uint32(Q.Key.OriginalSection)*2+uint32(Q.Key.bInterior);
        auto& D=B.Sections[Slot]; const auto& Mapping=S.Input.Mapping->Sections[Q.Key.OriginalSection];
        if (!Mapping.bDeclared || Mapping.MaterialKey!=Q.Key.Material ||
            Q.Key.Root!=S.Input.Mapping->OriginalRoot->SourceId()) { Stop(EState::Failed); return true; }
        if (Stage==EStage::CountSections) { D.Count+=6; D.MaterialKey=Q.Key.Material; D.Declared=true; }
        else
        {
            for (uint32 I=0;I<6;++I)
            {
                const uint32 Index=C.Indices[Entry*6+I];
                if (Index>=uint32(C.QuadCount)*4) { Stop(EState::Failed); return true; }
                B.Indices[D.Cursor++]=B.ChunkVertexBase[Chunk]+Index;
            }
        }
        ++Entry; return true;
    }
    if (B.Resources->Failed()) { Stop(EState::Failed); return true; }
    if (B.Resources->Outstanding()>=MaxOutstanding) return false;
    if (Stage==EStage::InitGPU)
    {
        if (!B.Resources->Initialize(B.Vertices,B.IndexCount,B.PhysicalTransactionId)) return false;
        bInitSubmitted=true; Status=EState::Upload; Stage=EStage::Upload; return true;
    }
    if (Stage==EStage::Upload)
    {
        const void* Data=nullptr; uint32 Bytes=0;
        switch (Stream)
        {
        case EStream::Position: Data=B.Positions.Get(); Bytes=B.Vertices*sizeof(FPosition); break;
        case EStream::Tangent: Data=B.Tangents.Get(); Bytes=B.Vertices*sizeof(FTangents); break;
        case EStream::UV: Data=B.UVs.Get(); Bytes=B.Vertices*sizeof(FTexCoord); break;
        case EStream::Index: Data=B.Indices.Get(); Bytes=B.IndexCount*4; break;
        }
        if (UploadOffset==Bytes)
        {
            UploadOffset=0;
            if (Stream==EStream::Index) Stage=EStage::Seal;
            else Stream=EStream(uint8(Stream)+1);
            return true;
        }
        const uint32 N=FMath::Min3(UploadBlockBytes,UploadBudget,Bytes-UploadOffset);
        if (!N || !B.Resources->Upload(Stream,UploadOffset,static_cast<const uint8*>(Data)+UploadOffset,N)) return false;
        UploadOffset+=N; UploadBudget-=N; return true;
    }
    if (!B.Resources->Seal()) return false;
    Status=EState::AwaitingGPU; return true;
}
uint32 FAdapter::StageCost() const
{
    // Scalar/source-operation envelopes, not nanosecond promises. Each includes
    // 128 for Current + dispatch/ceiling/status/refcount bookkeeping.
    // Allocate: 4 uninitialized POD allocations + reservation metadata; allocator
    // implementation latency is excluded and must be measured separately.
    switch (Stage)
    {
    case EStage::CountChunks: return 256;
    case EStage::Allocate: return 1024;
    case EStage::ClearSections: return 192;
    case EStage::CountSections: return 320;
    case EStage::Prefix: return 192;
    case EStage::Vertices: return 768; // finite/range/unit tests, cross, safe normalize, 12 stores, bounds
    case EStage::Scatter: return 512; // provenance + six checked index loads/stores
    case EStage::InitGPU: return 512; // fixed GT enqueue only, RT work separate
    case EStage::Upload: return 512; // GT dispatch/copy metadata; memcpy charged by byte quota
    case EStage::Seal: return 512;
    }
    return 1024;
}
EState FAdapter::PumpCpu(int32 Limit,int32& Used,uint32 UploadLimit)
{
    check(IsInGameThread()); Used=0;
    const uint32 Allowance=uint32(FMath::Clamp(Limit,0,4096));
    uint32 Bytes=FMath::Min(UploadLimit,UploadBlockBytes);
    // Used means newly PREPAID work. Credit is bounded by the next stage cost;
    // tiny calls accrue finite progress. Execution consumes previously paid credit.
    // Poll is deliberately NOT called here: its own asynchronous quota is separate.
    while (Status==EState::Cpu || Status==EState::Upload)
    {
        const uint32 Cost=StageCost();
        const uint32 Pay=FMath::Min(Cost-Credit,Allowance-uint32(Used));
        if (WorkUnits+Pay>CpuWorkCeiling) { Stop(EState::Failed); break; }
        Credit+=Pay; Used+=Pay; WorkUnits+=Pay;
        if (Credit<Cost) break;
        Credit=0; // debit before Current or Unit, including unsuccessful enqueue attempts
        if (!Pending->Current()) { Stop(EState::Stale); break; }
        if (!Unit(Bytes)) break;
        if (uint32(Used)==Allowance) break;
    }
    return Status;
}
EState FAdapter::Poll()
{
    check(IsInGameThread());
    if (Pending && Pending->Resources)
    {
        Pending->Resources->Poll();
        if (Status==EState::Cpu || Status==EState::Upload || Status==EState::AwaitingGPU || Status==EState::Ready)
        {
            if (!Pending->Current()) Stop(EState::Stale);
            else if (Pending->Resources->Failed()) Stop(EState::Failed);
            else if (Status==EState::AwaitingGPU && Pending->Resources->Ready()) Status=EState::Ready;
        }
    }
    return Status;
}
bool FAdapter::CommitIfCurrent(URuneRoomGeneratedMeshComponent& C)
{
    check(IsInGameThread()); Poll();
    if (bCancelAll || Status!=EState::Ready || Old || LifecycleRetired || RetirementStage!=0 ||
        !Pending || !Pending->Current() || !Pending->Resources->Ready()) return false;
    if (Target.IsValid() && Target.Get()!=&C) return false;
    uint64 NativeBytes=0; uint32 NativeBuffers=0;
    const bool NativeMeasured=Pending->Resources->NativeAllocationMeasured(NativeBytes,NativeBuffers);
    Pending->bNativeAllocationMeasured=NativeMeasured;
    Pending->NativeAllocationBytes=NativeBytes;
    Pending->NativeAllocationBuffers=NativeBuffers;
    if (!NativeMeasured || NativeBuffers!=4 || NativeBytes==0 || !Pending->PhysicalTransactionId ||
        Pending->Resources->NativePhysicalTransactionId()!=Pending->PhysicalTransactionId) return false;
    if (!C.Publish(Pending)) return false;
    Old=MoveTemp(Committed); Committed=MoveTemp(Pending); Target=&C; Status=EState::Committed; return true;
}
void FAdapter::AbortReplacement()
{
    check(IsInGameThread());
    if (bCancelAll || !Pending) return; // cannot weaken cancel-all or cancel a live-only publication
    // Published visual/query remain intact; only Pending becomes a drain candidate.
    Status=EState::Cancelled; Credit=0;
}
void FAdapter::Cancel()
{
    check(IsInGameThread());
    bCancelAll=true;
    if (Target.IsValid()) Target->ClearPublication();
    Status=EState::Cancelled; Credit=0;
}
bool FAdapter::Retirement()
{
    check(IsInGameThread());
    // One fixed stage/call. Allocator deallocation latency is NOT a scalar-work proof.
    // Never reset Source here: even one last FResult release can cascade 128 chunks.
    if (LifecycleRetired) return false; // explicit non-frame discharge needed for next slot
    const bool DrainPending=Status!=EState::Cpu && Status!=EState::Upload &&
        Status!=EState::AwaitingGPU && Status!=EState::Ready;
    TSharedPtr<FBundle>* Slot=Old ? &Old : (DrainPending && Pending ? &Pending : (bCancelAll && Committed ? &Committed : nullptr));
    if (!Slot) return AllRetired(); // live publication is not shutdown completion
    if (Slot->GetSharedReferenceCount()!=1) return false; // old query owners retain full charge
    auto& B=**Slot;
    switch (RetirementStage)
    {
    case 0:
        if (B.Resources)
        {
            B.Resources->Retire(); B.Resources->Poll();
            if (!B.Resources->Retired()) return false;
            if (B.PhysicalTransactionId && B.Resources->NativeRetirementRequired())
            {
                if (!B.Resources->NativeRetirementMeasured()) return false;
                if (B.Resources->NativePhysicalTransactionId()!=B.PhysicalTransactionId) return false;
                B.bNativeRetirementMeasured=true;
            }
            B.Resources.Reset();
        }
        break;
    case 1: B.Positions.Reset(); break;
    case 2: B.Tangents.Reset(); break;
    case 3: B.UVs.Reset(); break;
    case 4: B.Indices.Reset(); break;
    case 5: B.GeometryCharge.Reset(); break;
    case 6:
        LifecycleRetired=MoveTemp(*Slot); RetirementStage=0;
        // Source and descriptor/native allowance stay charged until explicit lifecycle release.
        return false; // lifecycle-held source still owns charged graph/descriptor
    }
    ++RetirementStage; return false;
}
bool FAdapter::ReleaseRetiredAtLifecycleBoundary()
{
    check(IsInGameThread());
    if (!LifecycleRetired) return true;
    // Explicit non-frame graph ownership boundary. No mutation of const source graphs.
    LifecycleRetired->Source.Reset(); LifecycleRetired->Charge.Reset(); LifecycleRetired.Reset();
    if (bCancelAll) Status=AllRetired() ? EState::Retired : EState::Cancelled;
    else if (!Pending && !Old) Status=Committed ? EState::Committed : EState::Retired;
    return true;
}
}
