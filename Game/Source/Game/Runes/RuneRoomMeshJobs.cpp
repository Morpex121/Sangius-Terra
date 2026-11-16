#include "RuneRoomMeshJobs.h"

namespace RuneRoomMeshJobs
{
uint64 FChunkMesh::ChargeBytes()
{
    return sizeof(FChunkMesh)+uint64(MaxQuads)*(sizeof(FQuad)+4*sizeof(FVertex)+6*sizeof(uint32))+4*AllocationAllowance;
}
uint64 FJob::StagingBytes()
{
    return sizeof(FJob)+256*sizeof(FMask)+MaxChunks*sizeof(FCoord)+3*AllocationAllowance;
}
FString FJob::ProgressDiagnostic() const
{
    return FString::Printf(TEXT("status=%u failure=%u stage=%u head=%d tail=%d face=%d slice=%d cursor=%d credit=%u work=%llu pending=%d cleaning=%d"),
        uint32(State),uint32(Reason),uint32(Stage),Head,Tail,Face,Slice,Cursor,Credit,WorkUnits,PendingChunks(),bCleaning?1:0);
}
bool FJob::Current() const
{
    return Input.Token && Input.Token->Generation==Input.Generation && Input.Snapshot && Input.Snapshot->Revision()==Input.Revision;
}
bool FJob::Begin(const FInput& In,const FOutput& Prior)
{
    if(State!=EStatus::Empty) return false;
    Published=Prior;
    int32 Count=0;
    if(!In.Snapshot || !In.Snapshot->UsesBudget(Budget) || !FSnapshot::ValidateDimensions(In.Snapshot->Dimensions(),Count) ||
        !In.Mapping || !In.Mapping->OriginalRoot || !In.Snapshot->HasRoot(In.Mapping->OriginalRoot) ||
        !In.Token || In.Token->Generation!=In.Generation || In.Snapshot->Revision()!=In.Revision ||
        In.CellSizeM.ContainsNaN() || In.OriginM.ContainsNaN() || In.Rotation.ContainsNaN() ||
        !In.Rotation.IsNormalized() || In.CellSizeM.X<=0 || In.CellSizeM.Y<=0 || In.CellSizeM.Z<=0 ||
        (In.OriginM+In.Rotation.RotateVector(FVector(In.Snapshot->Dimensions())*In.CellSizeM)).ContainsNaN())
    { State=EStatus::Failed; Reason=EFailure::Input; return false; }
    if(Prior && (Prior->Input.Snapshot->Dimensions()!=In.Snapshot->Dimensions() || Prior->Input.Mapping!=In.Mapping || Prior->Input.CellSizeM!=In.CellSizeM ||
        Prior->Input.OriginM!=In.OriginM || Prior->Input.Rotation!=In.Rotation || !In.Snapshot->HasRoot(Prior->Input.Mapping->OriginalRoot)))
    { State=EStatus::Failed; Reason=EFailure::Input; return false; }
    if(Budget->Reserve(EPool::Render,StagingBytes(),Staging)!=RuneRoomSparseVoxel::EResult::Ok)
    { State=EStatus::Failed; Reason=EFailure::Budget; return false; }
    Mask.Reset(new FMask[256]); Queue.Reset(new FCoord[MaxChunks]);
    Input=In; Published=Prior; State=EStatus::Running; return true;
}
bool FJob::Enqueue(const FIntVector& C)
{
    const FIntVector D=Input.Snapshot->Dimensions();
    if(C.X<0 || C.Y<0 || C.Z<0 || C.X>=(D.X+15)/16 || C.Y>=(D.Y+15)/16 || C.Z>=(D.Z+15)/16) return true;
    for(int32 I=0; I<Tail; ++I) if(Queue[I]==C) return true;
    if(Tail==MaxChunks) return false;
    Queue[Tail++]=C; return true;
}
bool FJob::Dirty(const FIntVector& C,bool Halo)
{
    if(State!=EStatus::Running || Head!=0 || Pending) return false;
    const FIntVector D=Input.Snapshot->Dimensions();
    if(C.X<0 || C.Y<0 || C.Z<0 || C.X>=(D.X+15)/16 || C.Y>=(D.Y+15)/16 || C.Z>=(D.Z+15)/16) return false;
    if(!Enqueue(C)) return false;
    if(Halo) for(int32 HaloAxis=0; HaloAxis<3; ++HaloAxis) for(int32 Sign : {-1,1})
    { FIntVector N=C; N[HaloAxis]+=Sign; if(!Enqueue(N)) return false; }
    return true;
}
void FJob::ReleasePending()
{
    bCleaning=true; CleanupSlot=CleanupPart=0; Credit=0;
}
void FJob::ReleaseRetired()
{
    if(State==EStatus::Running || bCleaning) return;
    // Explicit caller boundary, NOT bounded frame cleanup (also destructor fallback).
    Building.Reset(); Pending.Reset();
    for(auto& Owner : Unpublished) Owner.Reset();
    RetiredOutput.Reset(); bCleaning=false;
    Mask.Reset(); Queue.Reset(); Input=FInput(); Staging.Reset();
}
void FJob::CleanupUnit()
{
    // Each call is prepaid 512 candidate credits. Never reset a const chunk's arrays.
    // Clear one pending descriptor first; mutable independent owner prevents its destruction.
    if(CleanupSlot<MaxChunks)
    {
        if(CleanupPart==0) { if(Pending) Pending->Chunks[CleanupSlot].Reset(); }
        else if(CleanupPart==1) { if(State!=EStatus::Ready && Unpublished[CleanupSlot]) Unpublished[CleanupSlot]->Quads.Reset(); }
        else if(CleanupPart==2) { if(State!=EStatus::Ready && Unpublished[CleanupSlot]) Unpublished[CleanupSlot]->Vertices.Reset(); }
        else if(CleanupPart==3) { if(State!=EStatus::Ready && Unpublished[CleanupSlot]) Unpublished[CleanupSlot]->Indices.Reset(); }
        else { Unpublished[CleanupSlot].Reset(); ++CleanupSlot; CleanupPart=-1; }
        ++CleanupPart; return;
    }
    // Building was never published and has no pending descriptor.
    if(CleanupPart==0) { if(Building) Building->Quads.Reset(); }
    else if(CleanupPart==1) { if(Building) Building->Vertices.Reset(); }
    else if(CleanupPart==2) { if(Building) Building->Indices.Reset(); }
    else if(CleanupPart==3) Building.Reset();
    else if(CleanupPart==4) Pending.Reset(); // Input still owns all shared source graphs.
    else if(CleanupPart==5) Mask.Reset();
    else if(CleanupPart==6) Queue.Reset();
    else { bCleaning=false; } // Staging/Input/Published retained until outside-Pump release.
    ++CleanupPart;
}
bool FJob::Fail(EFailure Why)
{
    Reason=Why; State=EStatus::Failed; ReleasePending(); return false;
}
void FJob::Cancel()
{
    if(State!=EStatus::Running) return;
    State=EStatus::Cancelled; ReleasePending();
}
FIntVector FJob::Cell(int32 U,int32 V) const
{
    FIntVector C=BaseCell; C[Axis]+=Slice; C[AxisU]+=U; C[AxisV]+=V; return C;
}
void FJob::NextMask()
{
    if(++Cursor==ExtentU*ExtentV) { Cursor=0; Stage=EStage::Scan; }
    else Stage=EStage::Mask;
}
void FJob::Emit()
{
    FQuad& Q=Building->Quads[Building->QuadCount]; Q.Cell=Cell(Start%16,Start/16);
    Q.Width=Width; Q.Height=Height; Q.Face=uint8(Face); Q.Key=Merge;
    FVector P(FIntVector(Q.Cell)),DU=FVector::ZeroVector,DV=FVector::ZeroVector,N=FVector::ZeroVector;
    P[Axis]+=(Face&1); DU[AxisU]=Width; DV[AxisV]=Height; N[Axis]=(Face&1) ? 1 : -1;
    Corners[0]=P; Corners[1]=P+DU; Corners[2]=P+DU+DV; Corners[3]=P+DV;
    CachedNormal=Input.Rotation.RotateVector(N); EmitCursor=0; Stage=EStage::Vertex;
}
bool FJob::Unit(int32& Completed)
{
    if(!Pending)
    {
        if(!Published || Published->Input.Snapshot!=Input.Snapshot)
        {
            const FIntVector D=Input.Snapshot->Dimensions();
            if(Tail!=((D.X+15)/16)*((D.Y+15)/16)*((D.Z+15)/16)) return Fail(EFailure::Input);
        }
        FReservation Charge;
        if(Budget->Reserve(EPool::Render,sizeof(FResult)+AllocationAllowance,Charge)!=RuneRoomSparseVoxel::EResult::Ok) return Fail(EFailure::Budget);
        Pending=MakeShared<FResult>(); Pending->Charge=MoveTemp(Charge); Pending->Input=Input; return true;
    }
    if(!bPriorCopied)
    {
        if(Published && PriorCursor<Published->Count)
        { Pending->Chunks[Pending->Count++]=Published->Chunks[PriorCursor++]; return true; }
        bPriorCopied=true; return true;
    }
    if(Stage==EStage::Allocate)
    {
        if(Head==Tail)
        {
            RetiredOutput=MoveTemp(Published); Published=Pending; Pending.Reset(); State=EStatus::Ready; ReleasePending(); return true;
        }
        FReservation Charge;
        if(Budget->Reserve(EPool::Render,FChunkMesh::ChargeBytes(),Charge)!=RuneRoomSparseVoxel::EResult::Ok) return Fail(EFailure::Budget);
        Building=MakeShared<FChunkMesh>(); Building->Charge=MoveTemp(Charge); Building->Chunk=Queue[Head];
        Building->Quads.Reset(new FQuad[MaxQuads]); Building->Vertices.Reset(new FVertex[MaxQuads*4]);
        Building->Indices.Reset(new uint32[MaxQuads*6]);
        BaseCell=FIntVector(Queue[Head])*16;
        const FIntVector D=Input.Snapshot->Dimensions();
        Extents=FIntVector(FMath::Min(16,D.X-BaseCell.X),FMath::Min(16,D.Y-BaseCell.Y),FMath::Min(16,D.Z-BaseCell.Z));
        Face=Slice=Cursor=0; Stage=EStage::FaceSetup; return true;
    }
    if(Stage==EStage::Finish)
    {
        if(FinishSlot<Pending->Count && Pending->Chunks[FinishSlot]->Chunk!=Building->Chunk) { ++FinishSlot; return true; }
        if(FinishSlot==Pending->Count) ++Pending->Count;
        Unpublished[Head]=Building; Pending->Chunks[FinishSlot]=Building; Building.Reset(); ++Head; ++Completed; Stage=EStage::Allocate; return true;
    }
    if(Stage==EStage::FaceSetup)
    {
        Axis=Face/2; AxisU=(Axis+1)%3; AxisV=(Axis+2)%3;
        ExtentU=Extents[AxisU]; ExtentV=Extents[AxisV]; Stage=EStage::Mask; return true;
    }
    if(Stage==EStage::Mask)
    {
        const int32 I=PlaneIndex(Cursor); CachedCell=Cell(I%16,I/16);
        Mask[I].bFace=false;
        if(!Input.Snapshot->Read(CachedCell,CachedValue) || !CachedValue.bOccupied) NextMask();
        else Stage=EStage::Neighbor;
        return true;
    }
    if(Stage==EStage::Neighbor)
    {
        FCell W; FIntVector N;
        if(Input.Snapshot->Neighbor(CachedCell,EFace(Face),N) && Input.Snapshot->Read(N,W) && W.bOccupied) NextMask();
        else Stage=EStage::Identity;
        return true;
    }
    if(Stage==EStage::Identity)
    {
        uint64 Root=0; uint8 Original=0;
        if(!Input.Snapshot->MaterialIdentity(CachedCell,Root,Original) || Original!=CachedValue.Material ||
            !Input.Mapping->Sections[Original].bDeclared) return Fail(EFailure::Provenance);
        auto& M=Mask[PlaneIndex(Cursor)];
        M.Key={Root,Input.Mapping->Sections[Original].MaterialKey,Original,(CachedValue.InteriorFaces&(1<<Face))!=0}; M.bFace=true;
        NextMask(); return true;
    }
    if(Stage==EStage::Scan)
    {
        if(Cursor==ExtentU*ExtentV)
        {
            Cursor=0;
            if(++Slice==Extents[Axis]) { Slice=0; ++Face; }
            if(Face==6)
            {
                FinishSlot=0; Stage=EStage::Finish;
            }
            else Stage=EStage::FaceSetup;
            return true;
        }
        if(!Mask[PlaneIndex(Cursor)].bFace) { ++Cursor; return true; }
        Start=PlaneIndex(Cursor); Merge=Mask[Start].Key; Width=Height=1; Stage=EStage::Width; return true;
    }
    if(Stage==EStage::Width)
    {
        const int32 I=Start+Width;
        if(Start%16+Width==ExtentU || !Mask[I].bFace || !(Mask[I].Key==Merge)) { Probe=0; Stage=EStage::Height; }
        else ++Width;
        return true;
    }
    if(Stage==EStage::Height)
    {
        const int32 I=Start+Height*16+Probe;
        if(Start/16+Height==ExtentV || !Mask[I].bFace || !(Mask[I].Key==Merge)) Stage=EStage::Emit;
        else if(++Probe==Width) { ++Height; Probe=0; }
        return true;
    }
    if(Stage==EStage::Emit)
    {
        if(Building->QuadCount==MaxQuads) return Fail(EFailure::QuadCap);
        Emit(); return true;
    }
    if(Stage==EStage::Vertex)
    {
        auto& V=Building->Vertices[Building->QuadCount*4+EmitCursor];
        const FVector Local=Corners[EmitCursor]*Input.CellSizeM;
        V.PositionM=Input.OriginM+Input.Rotation.RotateVector(Local);
        V.Normal=CachedNormal; V.UV={Local[AxisU],Local[AxisV]};
        if(++EmitCursor==4) { EmitCursor=0; Stage=EStage::Index; } return true;
    }
    if(Stage==EStage::Index)
    {
        const uint32 Positive[]={0,1,2,0,2,3},Negative[]={0,2,1,0,3,2};
        Building->Indices[Building->QuadCount*6+EmitCursor]=uint32(Building->QuadCount*4)+((Face&1) ? Positive[EmitCursor] : Negative[EmitCursor]);
        if(++EmitCursor==6) { ++Building->QuadCount; ClearCursor=0; Stage=EStage::Clear; } return true;
    }
    const int32 I=Start+(ClearCursor/Width)*16+ClearCursor%Width;
    Mask[I].bFace=false;
    if(++ClearCursor==Width*Height) { ++Cursor; Stage=EStage::Scan; }
    return true;
}
EStatus FJob::Pump(int32 Limit,int32& Used,int32& Completed)
{
    Used=Completed=0;
    if(Limit<=0 || (State!=EStatus::Running && !bCleaning)) return State;
    Limit=FMath::Min(Limit,PumpWork);
    while(Used<Limit && Completed<PumpCompletions && (State==EStatus::Running || bCleaning))
    {
        ++Used; ++WorkUnits;
        // Scheduler bookkeeping is a source-unit convention, not machine instructions.
        // Every atomic action prepays Current validation in its envelope; tiny calls
        // accumulate credit only, never validate or publish before that debit completes.
        const uint32 Cost=bCleaning ? (CleanupSlot==MaxChunks && CleanupPart==4 ? 1024u : 512u) :
            !Pending || Stage==EStage::Allocate ? 1024u :
            Stage==EStage::Mask || Stage==EStage::Neighbor || Stage==EStage::Identity || Stage==EStage::Emit ? 512u :
            Stage==EStage::Vertex ? 256u : 64u;
        if(++Credit==Cost)
        {
            Credit=0;
            if(bCleaning) CleanupUnit();
            else if(!Current()) { State=EStatus::Stale; ReleasePending(); }
            else Unit(Completed);
        }
    }
    return State;
}
}
