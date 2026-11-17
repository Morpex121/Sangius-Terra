#include "RuneRoomSparseFracture.h"
#include "RuneRoomSourcePreparation.h"
#include "RunePhysicsTestRoom.h"
#include "RunePhysicsTestItem.h"

namespace RuneRoomSparseFracture
{
int32 PumpShared(FJob& First,FJob& Second,int32& Cursor)
{
    FJob* Jobs[2]={&First,&Second};
    int32 Remaining=4096; const int32 Start=Cursor&1; Cursor=(Start+1)&1;
    for(int32 N=0;N<2;++N)
    {
        int32 Used=0; Jobs[(Start+N)&1]->Pump(Remaining,Used);
        check(Used>=0 && Used<=Remaining); Remaining-=Used;
    }
    return 4096-Remaining;
}
bool CandidateCountAllowed(int64 Count) { return Count>=1 && Count<=MaxEdits; }
bool RequestFieldsValid(const FInput& In)
{
    int32 Count=0, A=0, B=0;
    if(!In.Snapshot || !FSnapshot::ValidateDimensions(In.Snapshot->Dimensions(),Count) ||
        In.FragmentCap<1 || In.FragmentCap>MaxFragments || In.GrainAxis<0 || In.GrainAxis>2 ||
        !In.WorkLimit || !FMath::IsFinite(In.ProposedEnergyJ) || In.ProposedEnergyJ<0 ||
        In.CellSizeM.ContainsNaN() || In.OriginM.ContainsNaN() ||
        In.CellSizeM.X<=0 || In.CellSizeM.Y<=0 || In.CellSizeM.Z<=0 ||
        !FMath::IsFinite(In.CellSizeM.X*In.CellSizeM.Y*In.CellSizeM.Z) ||
        !In.Snapshot->Index(In.Min,A) || !In.Snapshot->Index(In.Max,B) ||
        In.Min.X>In.Max.X || In.Min.Y>In.Max.Y || In.Min.Z>In.Max.Z) return false;
    return CandidateCountAllowed(int64(In.Max.X-In.Min.X+1)*(In.Max.Y-In.Min.Y+1)*(In.Max.Z-In.Min.Z+1));
}
bool FRequestTicket::Consume(const FInput& In)
{
    check(IsInGameThread());
    if(bConsumed) return false;
    bConsumed=true; // rejected attempts also burn this capability
#if WITH_DEV_AUTOMATION_TESTS
    if(In.bUncertifiedFixtureForTest) return false;
#endif
    double Credit=0;
    if(!Room.IsValid() || !Room->Funding.Credit(FundingId,Credit) || Bound.ProposedEnergyJ>Credit) return false;
    uint64 Current=0;
    if(!Room.IsValid() || !Item.IsValid() || !Room->GetFracturableSourceGeneration(*Item,Current) ||
        Current!=Enrollment || Item->RoomSourceGeneration!=ItemGeneration ||
        Room->FractureNamespace!=Namespace || !Bound.RootCertificate ||
        !Bound.RootCertificate->IsIssuedFor(*Room,*Item)) return false;
    return In.Snapshot==Bound.Snapshot && In.RootCertificate==Bound.RootCertificate && In.Snapshot &&
        In.Snapshot->Revision()==Revision && In.Materials.ExactlyMatches(Bound.Materials) &&
        In.OriginM==Bound.OriginM && In.CellSizeM==Bound.CellSizeM && In.Min==Bound.Min && In.Max==Bound.Max &&
        In.Seed==Bound.Seed && In.RequestOrdinal==Bound.RequestOrdinal && In.RequestOrdinal!=0 &&
        In.PhysicalTransactionId==Bound.PhysicalTransactionId && In.PhysicalTransactionId!=0 &&
        In.WorkLimit==Bound.WorkLimit && In.ProposedEnergyJ==Bound.ProposedEnergyJ &&
        In.FragmentCap==Bound.FragmentCap && In.GrainAxis==Bound.GrainAxis &&
        In.bWater==Bound.bWater && In.bProtectedShell==Bound.bProtectedShell &&
        In.bPreserveCells==Bound.bPreserveCells && In.bPreserveCells;
}
FProfile Profile(RuneRoomSourceMaterial::EPhysical P, int32 Axis, int32 Grain)
{
    switch (P)
    {
    case RuneRoomSourceMaterial::EPhysical::Wood: return {0.65, Axis == Grain ? 2.8 : 0.45, 5.0};
    case RuneRoomSourceMaterial::EPhysical::Metal: return {6.0, 1.0, 18.0};
    case RuneRoomSourceMaterial::EPhysical::Stone: return {0.8, 1.0, 2.0};
    default: return {0, 0, 0};
    }
}
// Destructor is a synchronous finite-cap fallback, not a bounded Pump operation.
FJob::~FJob()
{
    Cancel();
    while (State == EStatus::Cleaning) CleanupUnit();
}
void FQueue::ReleaseRetiredSources()
{
    check(IsInGameThread());
    for(int32 I=0;I<RetiredCount;++I) { RetiredInputs[I]=FInput(); RetirementCharges[I].Reset(); }
    RetiredCount=0; RetirementBytes=0;
}
bool FJob::CanGrow(uint64 Bytes) const
{
    return Reserved <= JobBytes && Bytes <= JobBytes-Reserved &&
        Queue->Bytes() <= QueueBytes && Bytes <= QueueBytes-Queue->Bytes();
}
void FJob::ResizeOwnership(uint64 Bytes)
{
    if (bAdmitted) { Queue->LiveBytes -= Reserved; Queue->LiveBytes += Bytes; }
    Reserved = Bytes;
}
uint32 FJob::CleanupCost() const
{
    if (Builder) return Builder->CancelWorkCost();
    if (Pending && CleanupFragment < MaxFragments)
        return Pending->Fragments[CleanupFragment].Snapshot && CleanupChunk == MaxChunks ? 256 : 16;
    if (CleanupPhase < 3) return 16;
    if (CleanupPhase == 3) return 256;
    return 1024;
}
void FJob::CleanupUnit()
{
    if (Builder)
    {
        Builder->PumpCancel();
        ResizeOwnership(ScratchCharge.GetBytes()+OutputBytes+Builder->OwnedBytes());
        if (!Builder->OwnedBytes()) Builder.Reset();
        return;
    }
    if (Pending && CleanupFragment < MaxFragments)
    {
        FSource& Source = Pending->Fragments[CleanupFragment].Snapshot;
        const uint64 Before = Queue->Budget->Used(EPool::Voxel);
        if (FSnapshot::ReleaseUnpublishedChunk(Source,CleanupChunk))
        { ++CleanupFragment; CleanupChunk=0; }
        const uint64 Released = Before-Queue->Budget->Used(EPool::Voxel);
        OutputBytes -= Released;
        ResizeOwnership(ScratchCharge.GetBytes()+OutputBytes);
        return;
    }
    // Trivial buffers have no per-element destructors. One storage release per unit.
    if (CleanupPhase == 0) { Labels.Reset(); ++CleanupPhase; return; }
    if (CleanupPhase == 1) { Frontier.Reset(); ++CleanupPhase; return; }
    if (CleanupPhase == 2) { Cuts.Reset(); ++CleanupPhase; return; }
    if (CleanupPhase == 3) { Pending.Reset(); OutputBytes=0; ++CleanupPhase; return; }
    ReleaseScratch(); State=CleanupTarget;
}
void FJob::ReleaseScratch(bool bRetireInput)
{
    Builder.Reset(); Frontier.Reset(); Cuts.Reset(); Labels.Reset();
    if(bAdmitted && bRetireInput)
    {
        // Reservation and two-slot capacity secured at admission. Transfer references,
        // never traverse or mutate the immutable last-owned input/root in job Pump.
        check(Queue->RetiredCount<2);
        const int32 Slot=Queue->RetiredCount++;
        Queue->RetiredInputs[Slot]=MoveTemp(Input);
        Queue->RetirementCharges[Slot]=MoveTemp(ScratchCharge);
        Queue->RetirementBytes+=Queue->RetirementCharges[Slot].GetBytes();
    }
    Input = FInput();
    ScratchCharge.Reset(); // storage is destroyed before reservation release
    if (bAdmitted)
    {
        --Queue->LiveJobs; Queue->LiveBytes -= Reserved; Queue->LiveWork -= WorkCeiling; bAdmitted = false;
    }
}
bool FJob::Fail(EFailure Why)
{
    Reason = Why; CleanupTarget = EStatus::Failed;
    State = bAdmitted ? EStatus::Cleaning : EStatus::Failed;
    return false;
}
void FJob::Cancel()
{
    if (State == EStatus::Cleaning) { CleanupTarget=EStatus::Cancelled; return; }
    if (!bAdmitted) { State=EStatus::Cancelled; return; }
    CleanupTarget=EStatus::Cancelled; State=EStatus::Cleaning;
}
bool FJob::Begin(const FInput& In)
{
    if (State != EStatus::Empty) { return false; }
    bool Synthetic=false;
#if WITH_DEV_AUTOMATION_TESTS
    Synthetic=In.bUncertifiedFixtureForTest && !In.Ticket;
#endif
    if(!Synthetic && (!In.Ticket || !In.Ticket->Consume(In))) return Fail(EFailure::Replay);
    if (In.bWater || In.bProtectedShell) { return Fail(EFailure::Protected); }
    // Flags may veto, never authorize. Null, forged test sentinel and unrelated roots fail closed.
    bool Certified=In.RootCertificate && In.RootCertificate->ValidateFracture(In.Snapshot,In.Materials,In.OriginM,In.CellSizeM);
#if WITH_DEV_AUTOMATION_TESTS
    Certified=Certified || Synthetic;
#endif
    if (!Certified) { return Fail(EFailure::Provenance); }
    if (!In.Snapshot.IsValid() || !In.Snapshot->UsesBudget(Queue->Budget) || !FSnapshot::ValidateDimensions(In.Snapshot->Dimensions(), Count)
        || In.Snapshot->AllocatedChunks() > MaxChunks || In.FragmentCap < 1 || In.FragmentCap > MaxFragments
        || In.GrainAxis < 0 || In.GrainAxis > 2 || In.WorkLimit == 0
        || !FMath::IsFinite(In.ProposedEnergyJ) || In.ProposedEnergyJ < 0
        || In.CellSizeM.ContainsNaN() || In.OriginM.ContainsNaN()
        || In.CellSizeM.X <= 0 || In.CellSizeM.Y <= 0 || In.CellSizeM.Z <= 0)
        { return Fail(EFailure::Input); }
    int32 A, B;
    if (!In.Snapshot->Index(In.Min, A) || !In.Snapshot->Index(In.Max, B)
        || In.Min.X > In.Max.X || In.Min.Y > In.Max.Y || In.Min.Z > In.Max.Z)
        { return Fail(EFailure::Input); }
    const int64 Region = int64(In.Max.X-In.Min.X+1)*(In.Max.Y-In.Min.Y+1)*(In.Max.Z-In.Min.Z+1);
    if (!CandidateCountAllowed(Region)) { return Fail(EFailure::CandidateCap); }
    CellVolume = In.CellSizeM.X * In.CellSizeM.Y * In.CellSizeM.Z;
    if (!FMath::IsFinite(CellVolume) || CellVolume <= 0) { return Fail(EFailure::Input); }
    const uint64 Scratch = sizeof(FJob) + uint64(Count)*9 + 5*AllocationAllowance;
    Reserved = Scratch; // result/builder/output ownership grows only after guarded reservations
    WorkCeiling = FMath::Min(In.WorkLimit, JobWork);
    // Below the cleanup envelope reject BEFORE allocating/admitting: no cap increase.
    if (WorkCeiling < CleanupReserve) return Fail(EFailure::WorkCap);
    ExecutionCeiling = WorkCeiling - CleanupReserve;
    if (Reserved > JobBytes || Queue->LiveJobs + Queue->RetiredCount >= 2 || Queue->Bytes() + Reserved > QueueBytes ||
        Queue->LiveWork > QueueWork - WorkCeiling)
        { return Fail(EFailure::QueueCap); }
    if (Queue->Budget->Reserve(EPool::Voxel, Scratch, ScratchCharge) != EResult::Ok)
        { return Fail(EFailure::Budget); }
    ++Queue->LiveJobs; Queue->LiveBytes += Reserved; Queue->LiveWork += WorkCeiling; bAdmitted = true;
    Labels.Reset(new int32[Count]); Frontier.Reset(new int32[Count]); Cuts.Reset(new uint8[Count]); // no synchronous value-initialization
    Input = In; CellEnergy = In.ProposedEnergyJ / double(Region);
    State = EStatus::Running; return true;
}
bool FJob::InRegion(const FIntVector& C) const
{
    return C.X >= Input.Min.X && C.Y >= Input.Min.Y && C.Z >= Input.Min.Z
        && C.X <= Input.Max.X && C.Y <= Input.Max.Y && C.Z <= Input.Max.Z;
}
uint64 FJob::Hash(int32 I, int32 A) const
{
    uint64 H = Input.Seed ^ (uint64(I)*0x9e3779b97f4a7c15ull) ^ (uint64(A+1)*0xbf58476d1ce4e5b9ull);
    H = (H ^ (H >> 30))*0xbf58476d1ce4e5b9ull;
    H = (H ^ (H >> 27))*0x94d049bb133111ebull;
    return H ^ (H >> 31);
}
EStatus FJob::Pump(int32 Limit, int32& Used)
{
    Used = 0;
    if (Limit <= 0) return State;
    if (State == EStatus::Cleaning)
    {
        Limit=FMath::Min(Limit,MaxEdits);
        while (Used<Limit && State==EStatus::Cleaning)
        {
            check(TotalWork() < WorkCeiling);
            ++Used; ++CleanupUnits;
            if(++CleanupCredit==CleanupCost()) { CleanupCredit=0; CleanupUnit(); }
        }
        return State; // cleanup remains possible after WorkCeiling exhaustion
    }
    if (State != EStatus::Running) { return State; }
    Limit = FMath::Min(Limit, MaxEdits);
    while (Used < Limit && State == EStatus::Running)
    {
        if (Work >= ExecutionCeiling) { Fail(EFailure::WorkCap); break; }
        ++Work; ++Used;
        if (++Credit == OperationCost()) { Credit = 0; Unit(); }
    }
    return State;
}
uint32 FJob::OperationCost() const
{
    if (Stage == EStage::Initialize)
    {
        if (Cursor < Count) return 1;
        if (!Pending) return 2304; // 128 * 16 fragment default fields + <=256 fixed result/setup fields
        return SummaryCursor < 256 ? 4 : 1;
    }
    if (Stage == EStage::Select) return Cursor == Count ? 1 : (bSelectCellReady ? 128 : 16);
    if (Stage == EStage::Bonds) return Cursor == Count ? 1 : 128;
    if (Stage == EStage::Find) return Cursor == Count || Labels[Cursor] != INDEX_NONE ? 1 : 32;
    if (Stage == EStage::Flood) return Head == Tail ? 1 : 96;
    if (Stage == EStage::Build)
    {
        if (BuildComponent == Pending->FragmentCount) return 1;
        if (!Builder) return 512;
        if (BuildIndex == Count) return 16;
        if (Labels[BuildIndex] != BuildComponent) return 1;
        if (!bBuildCellReady) return 16;
        return 32;
    }
    return Stage == EStage::Finalize ? 1024 : 16;
}
bool FJob::Unit()
{
    FIntVector C, N;
    FCell V, Other;
    int32 J = 0;
    if (Stage == EStage::Initialize)
    {
        if (Cursor < Count)
        {
            if (InitializeStore == 0) Labels[Cursor] = INDEX_NONE;
            else if (InitializeStore == 1) Frontier[Cursor] = 0;
            else Cuts[Cursor] = 0;
            if (++InitializeStore == 3) { InitializeStore = 0; ++Cursor; }
            return true;
        }
        if (!Pending)
        {
            const uint64 Bytes=sizeof(FResult)+AllocationAllowance;
            if (!CanGrow(Bytes)) return Fail(EFailure::Budget);
            FReservation Charge;
            if (Queue->Budget->Reserve(EPool::Voxel, Bytes, Charge) != EResult::Ok)
                { return Fail(EFailure::Budget); }
            Pending = MakeShareable(new FResult); Pending->Charge = MoveTemp(Charge);
            OutputBytes=Bytes; ResizeOwnership(Reserved+Bytes);
            Pending->Parent = Input.Snapshot; Pending->RootCertificate = Input.RootCertificate;
            Pending->RequestedEnergyJ = Input.ProposedEnergyJ;
            return true;
        }
        if (SummaryCursor < 256) { Pending->Materials[SummaryCursor++] = {0, 0, 0, 0}; return true; }
        Cursor = 0; Stage = EStage::Select; return true;
    }
    if (Stage == EStage::Select)
    {
        if (Cursor == Count) { Cursor = 0; Stage = EStage::Bonds; return true; }
        if (!bSelectCellReady)
        {
            Input.Snapshot->Coordinates(Cursor, SelectCell); Input.Snapshot->Read(SelectCell, SelectValue);
            if (!SelectValue.bOccupied) { Labels[Cursor++] = -2; return true; }
            bSelectCellReady = true; return true;
        }
        C = SelectCell; V = SelectValue; bSelectCellReady = false;
        RuneRoomSourceMaterial::FDeclaration D;
        uint64 Root; uint8 Original;
        if (!Input.Snapshot->MaterialIdentity(C, Root, Original) || Original != V.Material
            || (RootId && RootId != Root) || !Input.Materials.Resolve(V.Material, D)
            || !D.Profile.Valid() || !FMath::IsFinite(D.Profile.FractureJ) || D.Profile.FractureJ < 0
            || !FMath::IsFinite(D.Profile.Density) || D.Profile.Density <= 0
            || !FMath::IsFinite(D.Profile.Density * CellVolume * Count)
            || !FMath::IsFinite(D.Profile.FractureJ * CellVolume * 128)) { return Fail(EFailure::Provenance); }
        RootId = Root;
        if (InRegion(C))
        {
            if (++Candidates > MaxEdits) { return Fail(EFailure::CandidateCap); }
            const FProfile P = Profile(D.Physical, Input.GrainAxis, Input.GrainAxis);
            if (P.Resistance <= 0) { return Fail(EFailure::Input); }
            const double RemovalCost = FMath::Max(1.e-12, D.Profile.FractureJ*CellVolume*P.Resistance*P.Removal);
            const double Noise = 0.6 + double(Hash(Cursor, 3)&65535)/65535.0;
            if (!Input.bPreserveCells && CellEnergy > RemovalCost*Noise && Pending->FractureWorkJ + RemovalCost <= Input.ProposedEnergyJ)
            {
                FRemoved& R = Pending->Removed[Pending->RemovedCount++];
                R.Root = Root; R.Index = Cursor; R.Material = Original; R.VolumeM3 = CellVolume;
                auto& S = Pending->Materials[V.Material]; ++S.Removed;
                S.RemovedVolumeM3 += CellVolume; S.RemovedMassKg += CellVolume*D.Profile.Density;
                Pending->FractureWorkJ += RemovalCost; Labels[Cursor++] = -2; return true;
            }
        }
        ++Pending->SurvivingCount; ++Pending->Materials[V.Material].Surviving;
        ++Cursor; return true;
    }
    if (Stage == EStage::Bonds)
    {
        if (Cursor == Count) { Cursor = 0; Axis = 0; Stage = EStage::Find; return true; }
        Input.Snapshot->Coordinates(Cursor, C);
        const int32 A = Axis++;
        if (Axis == 3) { Axis = 0; ++Cursor; }
        const int32 I = Cursor - (Axis == 0 ? 1 : 0);
        if (Labels[I] == -2 || !Input.Snapshot->Neighbor(C, EFace(2*A+1), N)
            || !Input.Snapshot->Index(N, J) || Labels[J] == -2) { return true; }
        if (!InRegion(C) && !InRegion(N)) { return true; }
        Input.Snapshot->Read(C, V); Input.Snapshot->Read(N, Other);
        RuneRoomSourceMaterial::FDeclaration D, E;
        if (!Input.Materials.Resolve(V.Material, D) || !Input.Materials.Resolve(Other.Material, E))
            { return Fail(EFailure::Provenance); }
        const auto P = Profile(D.Physical, A, Input.GrainAxis), Q = Profile(E.Physical, A, Input.GrainAxis);
        const double Cost = FMath::Max(1.e-12, CellVolume*(D.Profile.FractureJ*P.Resistance*P.Anisotropy
            + E.Profile.FractureJ*Q.Resistance*Q.Anisotropy)*0.5);
        // Stable correlated region boundary + per-edge disorder; not equal planar boxes.
        const uint64 DomainA = Hash(I, 4) % 7, DomainB = Hash(J, 4) % 7;
        const double Noise = 0.35 + double(Hash(I, A)&65535)/65535.0;
        if (DomainA != DomainB && CellEnergy > Cost*Noise
            && Pending->FractureWorkJ + Cost <= Input.ProposedEnergyJ)
        {
            Cuts[I] |= uint8(1 << (2*A+1)); Cuts[J] |= uint8(1 << (2*A));
            Pending->FractureWorkJ += Cost;
        }
        return true;
    }
    if (Stage == EStage::Find)
    {
        if (Cursor == Count) { BuildIndex = 0; Stage = EStage::Build; return true; }
        if (Labels[Cursor] != INDEX_NONE) { ++Cursor; return true; }
        if (Pending->FragmentCount == Input.FragmentCap) { return Fail(EFailure::FragmentCap); }
        Active = Pending->FragmentCount++;
        auto& F = Pending->Fragments[Active];
        F.Id = {RootId, Input.Seed, Input.RequestOrdinal, AlgorithmVersion, Cursor};
        if(Input.Ticket) F.Id.RoomNamespace=Input.Ticket->Namespace;
        Input.Snapshot->Coordinates(Cursor, C);
        F.LocalFrameOffsetM = Input.OriginM + FVector(C)*Input.CellSizeM;
        Labels[Cursor] = Active; Frontier[0] = Cursor; Head = 0; Tail = 1; Axis = 0;
        Stage = EStage::Flood; return true;
    }
    if (Stage == EStage::Flood)
    {
        if (Head == Tail) { Stage = EStage::Find; ++Cursor; return true; }
        const int32 I = Frontier[Head]; Input.Snapshot->Coordinates(I, C);
        if (Axis == 0)
        {
            Input.Snapshot->Read(C, V); RuneRoomSourceMaterial::FDeclaration D;
            if (!Input.Materials.Resolve(V.Material, D)) { return Fail(EFailure::Provenance); }
            auto& F = Pending->Fragments[Active]; ++F.Cells; F.VolumeM3 += CellVolume; F.MassKg += CellVolume*D.Profile.Density;
        }
        const int32 Face = Axis++;
        Input.Snapshot->Read(C, V);
        if ((V.InteriorFaces & (1 << Face)) != 0) { Cuts[I] |= uint8(1 << Face); }
        if (Input.Snapshot->Neighbor(C, EFace(Face), N))
        {
            Input.Snapshot->Read(N, Other);
            if ((Other.InteriorFaces & (1 << (Face ^ 1))) != 0) { Cuts[I] |= uint8(1 << Face); }
        }
        if (!(Cuts[I] & (1 << Face)) && Input.Snapshot->Neighbor(C, EFace(Face), N)
            && Input.Snapshot->Index(N, J) && Labels[J] == INDEX_NONE)
        { Labels[J] = Active; Frontier[Tail++] = J; }
        if (Axis == 6) { Axis = 0; ++Head; }
        return true;
    }
    if (Stage == EStage::Build)
    {
        if (BuildComponent == Pending->FragmentCount) { Stage = EStage::Commit; return true; }
        if (!Builder)
        {
            const uint64 Bytes=FInitialBuilder::StagingChargeBytes()+FSnapshot::SnapshotChargeBytes();
            if (!CanGrow(Bytes)) return Fail(EFailure::Budget);
            Builder = MakeUnique<FInitialBuilder>();
            Builder->SetOwnerByteLimit(JobBytes-Reserved);
            const EResult R=Builder->Begin(Queue->Budget, Input.Snapshot->Dimensions(), RootId, Input.Snapshot);
            ResizeOwnership(ScratchCharge.GetBytes()+OutputBytes+Builder->OwnedBytes());
            if (R != EResult::Ok) { return Fail(EFailure::Budget); }
            return true;
        }
        if (BuildIndex == Count)
        {
            // Empty component cannot occur: every flood has an occupied anchor.
            if (Builder->Commit(Pending->Fragments[BuildComponent].Snapshot) != EResult::Ok)
                { return Fail(EFailure::Budget); }
            // Descriptor/chunks transferred, staging released. Snapshot reservations live with outputs.
            OutputBytes=Reserved-ScratchCharge.GetBytes()-FInitialBuilder::StagingChargeBytes();
            ResizeOwnership(ScratchCharge.GetBytes()+OutputBytes);
            Builder.Reset(); ++BuildComponent; BuildIndex = 0; return true;
        }
        if (Labels[BuildIndex] != BuildComponent) { ++BuildIndex; return true; }
        if (!bBuildCellReady)
        {
            Input.Snapshot->Coordinates(BuildIndex, BuildCell); Input.Snapshot->Read(BuildCell, BuildValue);
            BuildValue.InteriorFaces |= Cuts[BuildIndex]; BuildFace = 0; bBuildCellReady = true;
            return true;
        }
        if (BuildFace < 6)
        {
            const int32 Face = BuildFace++;
            if (Input.Snapshot->Neighbor(BuildCell, EFace(Face), N) && Input.Snapshot->Index(N, J) && Labels[J] == -2)
            {
                Input.Snapshot->Read(N, Other);
                if (Other.bOccupied) BuildValue.InteriorFaces |= uint8(1 << Face);
            }
            return true;
        }
        int32 Spent; bool Accepted;
        if (!CanGrow(Builder->NextReservationBytes(BuildCell,BuildValue))) return Fail(EFailure::Budget);
        const EResult R=Builder->PumpCell(BuildCell, BuildValue, 1, Spent, Accepted);
        ResizeOwnership(ScratchCharge.GetBytes()+OutputBytes+Builder->OwnedBytes());
        if (R != EResult::Ok) { return Fail(EFailure::Budget); }
        if (Accepted) { ++BuildIndex; bBuildCellReady = false; } return true;
    }
    if (Stage == EStage::Commit)
    {
        Pending->UnallocatedEnergyJ = Input.ProposedEnergyJ - Pending->FractureWorkJ;
        Stage = EStage::Finalize; return true;
    }
    // Charge final input/default/ownership traversal before publishing the whole set.
    // Pending retains parent/certificate; input release cannot release their last owner.
    Pending->ElementaryWork = Work;
    Pending->ProductionTicket=Input.Ticket;
    ReleaseScratch(false);
    Published = Pending; Pending.Reset(); State = EStatus::Ready;
    return true;
}
}
