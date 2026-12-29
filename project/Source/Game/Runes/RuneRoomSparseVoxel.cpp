#include "RuneRoomSparseVoxel.h"
#include "RuneVoxelFracture.h"
#include "Templates/UnrealTemplate.h"
#include "HAL/PlatformTLS.h"

namespace RuneRoomSparseVoxel
{
FReservation::~FReservation() { Reset(); }
FReservation::FReservation(FReservation&& Other) { *this = MoveTemp(Other); }
FReservation& FReservation::operator=(FReservation&& Other)
{
    if (this != &Other)
    {
        Reset();
        Owner = MoveTemp(Other.Owner);
        Bytes = Other.Bytes;
        Pool = Other.Pool;
        Other.Bytes = 0;
    }
    return *this;
}
void FReservation::Reset()
{
    if (Owner.IsValid()) { Owner->Release(Pool, Bytes); }
    Owner.Reset();
    Bytes = 0;
}
FBudget::FBudget(uint64 VoxelLimit, uint64 RenderLimit)
{
    Limits[0] = FMath::Min(VoxelLimit, VoxelBudgetBytes);
    Limits[1] = FMath::Min(RenderLimit, RenderBudgetBytes);
}
EResult FBudget::Reserve(EPool Pool, uint64 Bytes, FReservation& Out)
{
    const int32 P = int32(Pool);
    if (P < 0 || P > 1 || Out.Owner.IsValid()) { return EResult::InvalidState; }
    if (Bytes > Limits[P] || Usage[P] > Limits[P] - Bytes) { return EResult::Capacity; }
    if (FailAfter == 0) { return EResult::InjectedFailure; }
    if (FailAfter > 0) { --FailAfter; }
    Out.Owner = AsShared();
    Out.Bytes = Bytes;
    Out.Pool = Pool;
    Usage[P] += Bytes;
    Peaks[P] = FMath::Max(Peaks[P], Usage[P]);
    return EResult::Ok;
}
void FBudget::Release(EPool Pool, uint64 Bytes)
{
    check(Usage[int32(Pool)] >= Bytes);
    Usage[int32(Pool)] -= Bytes;
}
uint64 FBudget::Used(EPool Pool) const { return int32(Pool) < 2 ? Usage[int32(Pool)] : 0; }
uint64 FBudget::Peak(EPool Pool) const { return int32(Pool) < 2 ? Peaks[int32(Pool)] : 0; }
void FBudget::FailReservationAfter(int32 Count) { FailAfter = FMath::Max(int32(INDEX_NONE), Count); }

FChunk::FChunk(bool bClear)
{
    if (bClear)
    {
        FMemory::Memzero(Occupancy, sizeof(Occupancy));
        FMemory::Memzero(Materials, sizeof(Materials));
        FMemory::Memzero(Faces, sizeof(Faces));
    }
}
FCell FChunk::Read(int32 I) const
{
    FCell Cell;
    Cell.bOccupied = (Occupancy[I / 64] & (1ull << (I % 64))) != 0;
    Cell.Material = Materials[I];
    Cell.InteriorFaces = Faces[I];
    return Cell;
}
void FChunk::Write(int32 I, const FCell& Cell)
{
    const uint64 Bit = 1ull << (I % 64);
    if (Cell.bOccupied) { Occupancy[I / 64] |= Bit; }
    else { Occupancy[I / 64] &= ~Bit; }
    Materials[I] = Cell.Material;
    Faces[I] = Cell.InteriorFaces;
}
uint64 FSnapshot::SnapshotChargeBytes() { return sizeof(FSnapshot) + AllocationAllowance; }
uint64 FSnapshot::ChunkChargeBytes() { return sizeof(FChunk) + AllocationAllowance; }
bool FSnapshot::ValidateDimensions(const FIntVector& D, int32& OutCount)
{
    if (D.X <= 0 || D.Y <= 0 || D.Z <= 0 || D.X > 64 || D.Y > 64 || D.Z > 128) { return false; }
    const int64 Count = int64(D.X) * int64(D.Y) * int64(D.Z);
    if (Count > MaxCells) { return false; }
    OutCount = int32(Count);
    return true;
}
EResult FSnapshot::Create(const TSharedRef<FBudget>& Budget, const FIntVector& D, uint64 SourceId, FSource& Out)
{
    int32 Count = 0;
    if (!ValidateDimensions(D, Count)) { return EResult::InvalidDimensions; }
    if (SourceId == 0) { return EResult::InvalidData; }
    FReservation Charge;
    const EResult R = Budget->Reserve(EPool::Voxel, SnapshotChargeBytes(), Charge);
    if (R != EResult::Ok) { return R; }
    TSharedPtr<FSnapshot> New = MakeShared<FSnapshot>();
    New->Charge = MoveTemp(Charge);
    New->Budget = Budget;
    New->Size = D;
    New->Id = SourceId;
    Out = New;
    return EResult::Ok;
}
bool FSnapshot::Index(const FIntVector& C, int32& Out) const
{
    if (C.X < 0 || C.Y < 0 || C.Z < 0 || C.X >= Size.X || C.Y >= Size.Y || C.Z >= Size.Z) { return false; }
    Out = int32(int64(C.X) + int64(Size.X) * (int64(C.Y) + int64(Size.Y) * C.Z));
    return true;
}
bool FSnapshot::Coordinates(int32 I, FIntVector& Out) const
{
    int32 Count = 0;
    if (!ValidateDimensions(Size, Count) || I < 0 || I >= Count) { return false; }
    Out = FIntVector(I % Size.X, (I / Size.X) % Size.Y, I / (Size.X * Size.Y));
    return true;
}
bool FSnapshot::Neighbor(const FIntVector& C, EFace Face, FIntVector& Out) const
{
    int32 I = 0;
    const int32 F = int32(Face);
    if (F >= 6 || !Index(C, I)) { return false; }
    FIntVector N = C;
    N[F / 2] += (F % 2) ? 1 : -1;
    if (!Index(N, I)) { return false; }
    Out = N;
    return true;
}
void FSnapshot::Address(const FIntVector& C, int32& ChunkIndex, int32& LocalIndex) const
{
    const int32 CX = (Size.X + ChunkEdge - 1) / ChunkEdge;
    const int32 CY = (Size.Y + ChunkEdge - 1) / ChunkEdge;
    ChunkIndex = C.X / ChunkEdge + CX * (C.Y / ChunkEdge + CY * (C.Z / ChunkEdge));
    LocalIndex = C.X % ChunkEdge + ChunkEdge * (C.Y % ChunkEdge + ChunkEdge * (C.Z % ChunkEdge));
}
bool FSnapshot::Read(const FIntVector& C, FCell& Out) const
{
    int32 I = 0;
    if (!Index(C, I)) { return false; }
    int32 K = 0, L = 0;
    Address(C, K, L);
    Out = Chunks[K].IsValid() ? Chunks[K]->Read(L) : FCell();
    return true;
}
bool FSnapshot::Identity(const FIntVector& C, FCellId& Out) const
{
    int32 I = 0;
    if (!Index(C, I)) { return false; }
    Out.Source = Root.IsValid() ? Root->Id : Id;
    Out.Index = I;
    return true;
}
bool FSnapshot::MaterialIdentity(const FIntVector& C, uint64& OutSource, uint8& OutMaterial) const
{
    const FSnapshot* Original = Root.IsValid() ? Root.Get() : this;
    FCell Cell;
    if (!Original->Read(C,Cell) || !Cell.bOccupied) { return false; }
    OutSource = Original->Id;
    OutMaterial = Cell.Material;
    return true;
}
int32 FSnapshot::AllocatedChunks() const
{
    int32 Count = 0;
    for (const TSharedPtr<const FChunk>& Chunk : Chunks) { Count += Chunk.IsValid() ? 1 : 0; }
    return Count;
}
FInitialBuilder::~FInitialBuilder() { Cancel(); }
EResult FInitialBuilder::Abort(EResult Reason)
{
    if (bDeferredAbort) Status = EState::Aborted;
    else Cancel();
    return Reason;
}
bool FSnapshot::ReleaseUnpublishedChunk(FSource& Source, int32& Cursor)
{
    if (!Source) return true;
    check(Source.IsUnique());
    if (Cursor < MaxChunks)
    {
        const_cast<FSnapshot*>(Source.Get())->Chunks[Cursor++].Reset();
        return false;
    }
    Source.Reset(); return true;
}
uint64 FInitialBuilder::OwnedBytes() const
{
    return Charge.GetBytes() + (Pending ? Pending->Charge.GetBytes() : 0) + ChunkBytes;
}
uint64 FInitialBuilder::NextReservationBytes(const FIntVector& Cell, const FCell& Value) const
{
    if (!Pending || DescriptorCursor < MaxChunks || Clearing) return 0;
    int32 Slot=0, Local=0; Pending->Address(Cell,Slot,Local);
    return !Pending->Chunks[Slot] && (Value.bOccupied || Value.Material || Value.InteriorFaces)
        ? FSnapshot::ChunkChargeBytes() : 0;
}
bool FInitialBuilder::PumpCancel()
{
    if (Clearing) { Clearing.Reset(); ChunkBytes -= FSnapshot::ChunkChargeBytes(); return false; }
    if (Pending && CleanupCursor < MaxChunks)
    {
        if (Pending->Chunks[CleanupCursor]) ChunkBytes -= FSnapshot::ChunkChargeBytes();
        Pending->Chunks[CleanupCursor++].Reset(); return false;
    }
    Pending.Reset(); Base.Reset(); Charge.Reset(); ChunkBytes=0; Status=EState::Aborted; return true;
}
EResult FInitialBuilder::Begin(const TSharedRef<FBudget>& Budget, const FIntVector& Dimensions, uint64 SourceId, const FSource& Provenance)
{
    if (OwnerThread) { check(OwnerThread == FPlatformTLS::GetCurrentThreadId()); }
    if (Status == EState::Preparing) { return EResult::InvalidState; }
    Cancel();
    OwnerThread = FPlatformTLS::GetCurrentThreadId();
    int32 Count = 0;
    if (!FSnapshot::ValidateDimensions(Dimensions, Count)) { return EResult::InvalidDimensions; }
    if (SourceId == 0) { return EResult::InvalidData; }
    FSource Original;
    if (Provenance.IsValid())
    {
        Original = Provenance->Root.IsValid() ? Provenance->Root : Provenance;
        if (Provenance->Dimensions() != Dimensions || Provenance->Id != SourceId ||
            SourceId != Original->Id || Provenance->Version == MAX_uint64 || !Provenance->UsesBudget(Budget))
        { return Abort(EResult::InvalidData); }
        Base = Provenance;
    }
    if (StagingChargeBytes() + FSnapshot::SnapshotChargeBytes() > OwnerByteLimit) return Abort(EResult::Capacity);
    EResult R = Budget->Reserve(EPool::Voxel, StagingChargeBytes(), Charge);
    if (R != EResult::Ok) { return Abort(R); }
    FReservation DescriptorCharge;
    R = Budget->Reserve(EPool::Voxel, FSnapshot::SnapshotChargeBytes(), DescriptorCharge);
    if (R != EResult::Ok) { return Abort(R); }
    Pending = MakeShared<FSnapshot>();
    Pending->Charge = MoveTemp(DescriptorCharge);
    Pending->Budget = Budget;
    Pending->Size = Dimensions;
    Pending->Id = SourceId;
    if (Base.IsValid())
    {
        Pending->Root = Original;
        Pending->Version = Base->Version + 1;
    }
    CleanupCursor = 0; ChunkBytes = 0;
    DescriptorCursor = 0;
    LastIndex = INDEX_NONE;
    Status = EState::Preparing;
    return EResult::Ok;
}
EResult FInitialBuilder::PumpCell(const FIntVector& Cell, const FCell& Value, int32 MaxWork,
    int32& Used, bool& Accepted)
{
    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    Used = 0;
    Accepted = false;
    if (Status != EState::Preparing || MaxWork <= 0) { return EResult::InvalidState; }
    int32 Index = 0;
    if (!Pending->Index(Cell, Index) || Index <= LastIndex) { return Abort(EResult::InvalidCell); }
    if ((Value.InteriorFaces & 0xc0) != 0) { return Abort(EResult::InvalidData); }
    if (Base.IsValid() && Value.bOccupied)
    {
        FCell Parent, Original;
        if (!Base->Read(Cell, Parent) || !Parent.bOccupied ||
            !Pending->Root.IsValid() || !Pending->Root->Read(Cell, Original) ||
            !Original.bOccupied || Original.Material != Value.Material)
        { return Abort(EResult::InvalidData); }
    }
    while (DescriptorCursor < MaxChunks && Used < MaxWork)
    {
        Pending->Chunks[DescriptorCursor++].Reset();
        ++Used;
    }
    if (Used == MaxWork) { return EResult::Ok; }
    int32 Slot = 0, Local = 0;
    Pending->Address(Cell, Slot, Local);
    if (!Pending->Chunks[Slot].IsValid() && (Value.bOccupied || Value.Material || Value.InteriorFaces))
    {
        if (!Clearing.IsValid())
        {
            if (OwnedBytes() > OwnerByteLimit || FSnapshot::ChunkChargeBytes() > OwnerByteLimit-OwnedBytes())
                return Abort(EResult::Capacity);
            FReservation ChunkCharge;
            const EResult R = Pending->Budget->Reserve(EPool::Voxel, FSnapshot::ChunkChargeBytes(), ChunkCharge);
            if (R != EResult::Ok) { return Abort(R); }
            Clearing = MakeShared<FChunk>(false);
            Clearing->Charge = MoveTemp(ChunkCharge); ChunkBytes += FSnapshot::ChunkChargeBytes();
            ClearingSlot = Slot;
            ClearCursor = 0;
            ++Used;
            return EResult::Ok;
        }
        if (ClearingSlot != Slot) { return Abort(EResult::InvalidState); }
        while (ClearCursor < CellsPerChunk && Used < MaxWork)
        {
            if ((ClearCursor % 64) == 0) { Clearing->Occupancy[ClearCursor / 64] = 0; }
            Clearing->Materials[ClearCursor] = 0;
            Clearing->Faces[ClearCursor++] = 0;
            ++Used;
        }
        if (ClearCursor == CellsPerChunk && Used < MaxWork)
        {
            Pending->Chunks[Slot] = Clearing;
            Clearing.Reset();
            ++Used;
        }
        else { return EResult::Ok; }
    }
    if (Used == MaxWork) { return EResult::Ok; }
    if (Pending->Chunks[Slot].IsValid())
    {
        const_cast<FChunk*>(Pending->Chunks[Slot].Get())->Write(Local, Value);
    }
    ++Used;
    LastIndex = Index;
    Accepted = true;
    return EResult::Ok;
}
EResult FInitialBuilder::Commit(FSource& Out)
{
    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    if (Status != EState::Preparing || Clearing.IsValid() || DescriptorCursor != MaxChunks)
    { return EResult::InvalidState; }
    ChunkBytes=0;
    Out = Pending;
    Pending.Reset();
    Base.Reset();
    Charge.Reset();
    Status = EState::Committed;
    return EResult::Ok;
}
void FInitialBuilder::Cancel()
{
    if (OwnerThread) { check(OwnerThread == FPlatformTLS::GetCurrentThreadId()); }
    Clearing.Reset();
    Pending.Reset();
    Base.Reset();
    Charge.Reset();
    ChunkBytes=0; CleanupCursor=0;
    if (Status != EState::Committed) { Status = EState::Aborted; }
}

uint64 FEdit::StagingChargeBytes() { return sizeof(FEdit) + AllocationAllowance; }
FEdit::~FEdit() { Cancel(); }
EResult FEdit::Abort(EResult Reason) { Cancel(); return Reason; }
EResult FEdit::Begin(const FSource& Source)
{
    if (Status == EState::Preparing) { return EResult::InvalidState; }
    Cancel();
    Status = EState::Empty;
    EditCount = 0;
    if (!Source.IsValid() || Source->Version == MAX_uint64) { return Abort(EResult::InvalidData); }
    Base = Source;
    EResult R = Base->Budget->Reserve(EPool::Voxel, StagingChargeBytes(), Staging);
    if (R != EResult::Ok) { return Abort(R); }
    FReservation Charge;
    R = Base->Budget->Reserve(EPool::Voxel, FSnapshot::SnapshotChargeBytes(), Charge);
    if (R != EResult::Ok) { return Abort(R); }
    Pending = MakeShared<FSnapshot>();
    Pending->Charge = MoveTemp(Charge);
    Pending->Budget = Base->Budget;
    Pending->Size = Base->Size;
    Pending->Id = Base->Id;
    Pending->Version = Base->Version + 1;
    Pending->Root = Base->Root.IsValid() ? Base->Root : Base;
    for (int32 I = 0; I < MaxChunks; ++I) { Pending->Chunks[I] = Base->Chunks[I]; }
    Status = EState::Preparing;
    return EResult::Ok;
}
EResult FEdit::Set(const FIntVector& C, const FCell& Value)
{
    if (Status != EState::Preparing) { return EResult::InvalidState; }
    if (EditCount >= MaxEdits) { return Abort(EResult::Capacity); }
    const EResult R = Write(C, Value);
    if (R == EResult::Ok) { ++EditCount; }
    return R;
}
EResult FEdit::Write(const FIntVector& C, const FCell& Value)
{
    int32 I = 0;
    if (Status != EState::Preparing) { return EResult::InvalidState; }
    if (!Pending->Index(C, I)) { return Abort(EResult::InvalidCell); }
    if ((Value.InteriorFaces & 0xc0) != 0) { return Abort(EResult::InvalidData); }
    if (Value.bOccupied)
    {
        FCell Parent, Original;
        if (!Base->Read(C, Parent) || !Parent.bOccupied ||
            !Pending->Root.IsValid() || !Pending->Root->Read(C, Original) ||
            !Original.bOccupied || Original.Material != Value.Material)
        { return Abort(EResult::InvalidData); }
    }
    int32 K = 0, L = 0;
    Pending->Address(C, K, L);
    if (!Writable[K].IsValid())
    {
        const FCell Previous = Pending->Chunks[K].IsValid() ? Pending->Chunks[K]->Read(L) : FCell();
        if (Previous.bOccupied == Value.bOccupied && Previous.Material == Value.Material &&
            Previous.InteriorFaces == Value.InteriorFaces) { return EResult::Ok; }
        FReservation Charge;
        const EResult R = Base->Budget->Reserve(EPool::Voxel, FSnapshot::ChunkChargeBytes(), Charge);
        if (R != EResult::Ok) { return Abort(R); }
        TSharedPtr<FChunk> Chunk = MakeShared<FChunk>();
        Chunk->Charge = MoveTemp(Charge);
        if (Pending->Chunks[K].IsValid())
        {
            const FChunk& Old = *Pending->Chunks[K];
            FMemory::Memcpy(Chunk->Occupancy, Old.Occupancy, sizeof(Chunk->Occupancy));
            FMemory::Memcpy(Chunk->Materials, Old.Materials, sizeof(Chunk->Materials));
            FMemory::Memcpy(Chunk->Faces, Old.Faces, sizeof(Chunk->Faces));
        }
        Writable[K] = Chunk;
        Pending->Chunks[K] = Chunk;
    }
    Writable[K]->Write(L, Value);
    return EResult::Ok;
}
EResult FEdit::Commit(FSource& Out)
{
    if (Status != EState::Preparing) { return EResult::InvalidState; }
    Out = Pending;
    Pending.Reset();
    for (TSharedPtr<FChunk>& Chunk : Writable) { Chunk.Reset(); }
    Base.Reset();
    Staging.Reset();
    Status = EState::Committed;
    return EResult::Ok;
}
void FEdit::Cancel()
{
    Pending.Reset();
    for (TSharedPtr<FChunk>& Chunk : Writable) { Chunk.Reset(); }
    Base.Reset();
    Staging.Reset();
    if (Status == EState::Preparing || Status == EState::Empty) { Status = EState::Aborted; }
}
EResult FromDense(const TSharedRef<FBudget>& Budget, const RuneVoxelFracture::FGrid& Dense,
    uint64 SourceId, uint8 Material, FSource& Out)
{
    int32 Count = 0;
    if (!FSnapshot::ValidateDimensions(Dense.Size, Count) || Dense.Size.Z > 64) { return EResult::InvalidDimensions; }
    if (Dense.Occupancy.Num() != Count || (Dense.InteriorFaces.Num() != 0 && Dense.InteriorFaces.Num() != Count))
    { return EResult::InvalidData; }
    FInitialBuilder Builder;
    EResult R = Builder.Begin(Budget, Dense.Size, SourceId);
    if (R != EResult::Ok) { return R; }
    for (int32 I = 0; I < Count; ++I)
    {
        if (Dense.Occupancy[I] > 1) { return EResult::InvalidData; }
        const FIntVector C(I % Dense.Size.X, (I / Dense.Size.X) % Dense.Size.Y,
            I / (Dense.Size.X * Dense.Size.Y));
        FCell Value;
        Value.bOccupied = Dense.Occupancy[I] != 0;
        Value.Material = Value.bOccupied ? Material : 0;
        if (Dense.InteriorFaces.Num() == Count) { Value.InteriorFaces = Dense.InteriorFaces[I]; }
        else if (Dense.InteriorAxis >= 0 && Dense.InteriorAxis < 3 && Dense.InteriorBoundary != INDEX_NONE)
        {
            for (int32 Sign = 0; Sign < 2; ++Sign)
            {
                if (C[Dense.InteriorAxis] + Sign == Dense.InteriorBoundary)
                { Value.InteriorFaces |= uint8(1 << (2 * Dense.InteriorAxis + Sign)); }
            }
        }
        bool Accepted = false;
        while (!Accepted)
        {
            int32 Used = 0;
            R = Builder.PumpCell(C, Value, 8192, Used, Accepted);
            if (R != EResult::Ok) { return R; }
        }
    }
    return Builder.Commit(Out);
}
EResult ToDense(const FSource& Source, RuneVoxelFracture::FGrid& Out, FReservation& OutputCharge)
{
    if (!Source.IsValid() || Source->Size.Z > 64) { return EResult::InvalidDimensions; }
    if (OutputCharge.GetBytes() != 0) { return EResult::InvalidState; }
    int32 Count = 0;
    if (!FSnapshot::ValidateDimensions(Source->Size, Count)) { return EResult::InvalidDimensions; }
    FReservation Charge;
    EResult R = Source->Budget->Reserve(EPool::Voxel, uint64(Count) * 2 + sizeof(RuneVoxelFracture::FGrid) + AllocationAllowance, Charge);
    if (R != EResult::Ok) { return R; }
    RuneVoxelFracture::FGrid Dense;
    Dense.Size = Source->Size;
    Dense.Occupancy.SetNumZeroed(Count);
    Dense.InteriorFaces.SetNumZeroed(Count);
    for (int32 I = 0; I < Count; ++I)
    {
        FIntVector C;
        Source->Coordinates(I, C);
        FCell Cell;
        Source->Read(C, Cell);
        Dense.Occupancy[I] = Cell.bOccupied ? 1 : 0;
        Dense.InteriorFaces[I] = Cell.InteriorFaces;
    }
    Out = MoveTemp(Dense);
    OutputCharge = MoveTemp(Charge);
    return EResult::Ok;
}
}
