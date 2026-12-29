#include "RuneRoomSparseVoxel.h"
#include "RuneVoxelFracture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomSparseVoxel
{
struct FRevisionBoundaryFixture
{
    static FSource NearMaximum(const TSharedRef<FBudget>& Budget)
    {
        FSource Source;
        if (FSnapshot::Create(Budget, FIntVector(1, 1, 1), 903, Source) == EResult::Ok)
        { const_cast<FSnapshot*>(Source.Get())->Version = MAX_uint64 - 1; }
        return Source;
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomSparseContracts,
    "Game.Runes.Physics.FullRoom.SparseContracts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomSparseContracts::RunTest(const FString&)
{
    using namespace RuneRoomSparseVoxel;
    const TSharedRef<FBudget> Budget = MakeShared<FBudget>();
    FSource Source;
    TestTrue(TEXT("maximum sparse dimensions accepted"),
        FSnapshot::Create(Budget, FIntVector(64, 64, 128), 71, Source) == EResult::Ok);
    const FSource Initial = Source;
    const uint64 EmptyBytes = Budget->Used(EPool::Voxel);
    TestEqual(TEXT("empty source pays only fixed descriptor"), EmptyBytes, FSnapshot::SnapshotChargeBytes());
    TestEqual(TEXT("absent chunks allocate no cell payload"), Source->AllocatedChunks(), 0);
    FCell Cell;
    for (int32 I = 0; I < RuneRoomSparseVoxel::MaxCells; ++I)
    {
        FIntVector C;
        int32 Index = INDEX_NONE;
        if (!Source->Coordinates(I, C) || !Source->Index(C, Index) || Index != I ||
            !Source->Read(C, Cell) || Cell.bOccupied || Cell.Material != 0 || Cell.InteriorFaces != 0)
        {
            AddError(TEXT("checked full-domain indexing/absent read failed"));
            break;
        }
    }
    TestEqual(TEXT("reads never allocate"), Budget->Used(EPool::Voxel), EmptyBytes);
    int32 Sentinel = 99;
    TestFalse(TEXT("negative index rejected"), Source->Index(FIntVector(-1, 0, 0), Sentinel));
    TestEqual(TEXT("invalid index preserves output"), Sentinel, 99);
    TestFalse(TEXT("upper x rejected"), Source->Index(FIntVector(64, 0, 0), Sentinel));
    TestFalse(TEXT("upper y rejected"), Source->Index(FIntVector(0, 64, 0), Sentinel));
    TestFalse(TEXT("upper z rejected"), Source->Index(FIntVector(0, 0, 128), Sentinel));
    FIntVector Coordinate(7, 8, 9);
    TestFalse(TEXT("one past last flat index rejected"), Source->Coordinates(RuneRoomSparseVoxel::MaxCells, Coordinate));
    TestFalse(TEXT("negative flat index rejected"), Source->Coordinates(-1, Coordinate));
    TestTrue(TEXT("invalid flat index preserves output"), Coordinate == FIntVector(7, 8, 9));
    const FIntVector Invalid[] = {FIntVector(0, 1, 1), FIntVector(-1, 1, 1), FIntVector(65, 1, 1),
        FIntVector(1, 65, 1), FIntVector(1, 1, 129), FIntVector(MAX_int32, MAX_int32, MAX_int32),
        FIntVector(MIN_int32, MIN_int32, MIN_int32)};
    for (const FIntVector& D : Invalid)
    {
        TestTrue(TEXT("bad dimensions reject before overflowing multiply"),
            FSnapshot::Create(Budget, D, 71, Source) == EResult::InvalidDimensions);
        TestTrue(TEXT("failed initialization preserves exact source"), Source == Initial);
        TestEqual(TEXT("failed initialization consumes no bytes"), Budget->Used(EPool::Voxel), EmptyBytes);
    }
    TestTrue(TEXT("zero source identity rejected"),
        FSnapshot::Create(Budget, FIntVector(1, 1, 1), 0, Source) == EResult::InvalidData);
    for (int32 F = 0; F < 6; ++F)
    {
        const int32 Axis = F / 2;
        FIntVector Boundary(2, 2, 2);
        Boundary[Axis] = (F % 2) ? Source->Dimensions()[Axis] - 1 : 0;
        FIntVector N(7, 8, 9);
        TestFalse(TEXT("outer signed neighbor rejected"), Source->Neighbor(Boundary, EFace(F), N));
        TestTrue(TEXT("failed neighbor preserves output"), N == FIntVector(7, 8, 9));
        FIntVector Seam(15, 15, 15);
        if (!(F % 2)) { Seam[Axis] = 16; }
        TestTrue(TEXT("signed neighbor crosses chunk seam"), Source->Neighbor(Seam, EFace(F), N));
        TestEqual(TEXT("signed neighbor delta"), N[Axis] - Seam[Axis], (F % 2) ? 1 : -1);
        TestTrue(TEXT("neighbor read across absent seam"), Source->Read(N, Cell) && !Cell.bOccupied);
    }
    TestFalse(TEXT("invalid face rejected"), Source->Neighbor(FIntVector(1, 1, 1), EFace(255), Coordinate));
    FCell Solid;
    Solid.bOccupied = true;
    Solid.Material = 9;
    Solid.InteriorFaces = 63;
    auto Pump = [this](FInitialBuilder& Builder, const FIntVector& C, const FCell& Value)
    {
        bool Accepted = false;
        while (!Accepted)
        {
            int32 Used = 0;
            if (Builder.PumpCell(C, Value, 8192, Used, Accepted) != EResult::Ok)
            { AddError(TEXT("legitimate initial fixture pump failed")); return false; }
        }
        return true;
    };
    FInitialBuilder InitialBuilder;
    TestTrue(TEXT("initial population begins"), InitialBuilder.Begin(Budget, Source->Dimensions(), 71) == EResult::Ok);
    TestTrue(TEXT("initial far cell accepted"), Pump(InitialBuilder, FIntVector(63, 63, 127), Solid));
    FSource Root;
    TestTrue(TEXT("initial occupied root published"), InitialBuilder.Commit(Root) == EResult::Ok);
    Source = Root;
    const uint64 RootBytes = Budget->Used(EPool::Voxel);
    FEdit Edit;
    TestTrue(TEXT("edit reserves staging and undo snapshot"), Edit.Begin(Source) == EResult::Ok);
    TestEqual(TEXT("pending descriptors charged"), Budget->Used(EPool::Voxel),
        RootBytes + FEdit::StagingChargeBytes() + FSnapshot::SnapshotChargeBytes());
    TestTrue(TEXT("write far maximum cell"), Edit.Set(FIntVector(63, 63, 127), Solid) == EResult::Ok);
    TestTrue(TEXT("parent unchanged before commit"), Source->Read(FIntVector(63, 63, 127), Cell) &&
        Cell.bOccupied && Cell.Material == 9 && Cell.InteriorFaces == 63);
    FSource Child;
    TestTrue(TEXT("commit publishes immutable child"), Edit.Commit(Child) == EResult::Ok);
    TestEqual(TEXT("one far chunk allocated"), Child->AllocatedChunks(), 1);
    TestTrue(TEXT("signed six-face/material payload retained"), Child->Read(FIntVector(63, 63, 127), Cell) &&
        Cell.bOccupied && Cell.Material == 9 && Cell.InteriorFaces == 63);
    FCellId ParentId, ChildId;
    Source->Identity(FIntVector(63, 63, 127), ParentId);
    Child->Identity(FIntVector(63, 63, 127), ChildId);
    TestEqual(TEXT("stable lineage id"), ParentId.Source, ChildId.Source);
    TestEqual(TEXT("stable source cell index"), ParentId.Index, ChildId.Index);
    TestEqual(TEXT("last cell index"), ChildId.Index, RuneRoomSparseVoxel::MaxCells - 1);
    TestEqual(TEXT("first revision"), Child->Revision(), uint64(1));
    const uint64 ChildBytes = Budget->Used(EPool::Voxel);
    FEdit Share;
    TestTrue(TEXT("no-op child begins"), Share.Begin(Child) == EResult::Ok);
    TestTrue(TEXT("no-op child commits"), Share.Commit(Source) == EResult::Ok);
    TestEqual(TEXT("unchanged chunks shared not duplicated"), Budget->Used(EPool::Voxel),
        ChildBytes + FSnapshot::SnapshotChargeBytes());
    Source = Initial;
    TestEqual(TEXT("shared child descriptor reclaimed"), Budget->Used(EPool::Voxel), ChildBytes);
    FEdit Copy;
    TestTrue(TEXT("copy-on-write begins"), Copy.Begin(Child) == EResult::Ok);
    FCell Changed = Solid;
    Changed.Material = 3;
    TestTrue(TEXT("root material substitution rejected"), Copy.Set(FIntVector(63, 63, 127), Changed) == EResult::InvalidData);
    TestEqual(TEXT("material rejection restores budget"), Budget->Used(EPool::Voxel), ChildBytes);
    TestTrue(TEXT("invalid recolor cannot replace prior output"), Copy.Commit(Source) == EResult::InvalidState && Source == Initial);
    TestTrue(TEXT("legal copy-on-write begins"), Copy.Begin(Child) == EResult::Ok);
    Changed = Solid;
    Changed.InteriorFaces = 31;
    TestTrue(TEXT("copy-on-write changes only staged chunk"), Copy.Set(FIntVector(63, 63, 127), Changed) == EResult::Ok);
    TestEqual(TEXT("undo and copied chunk included in peak"), Budget->Used(EPool::Voxel),
        ChildBytes + FEdit::StagingChargeBytes() + FSnapshot::SnapshotChargeBytes() + FSnapshot::ChunkChargeBytes());
    Copy.Cancel();
    Copy.Cancel();
    TestEqual(TEXT("idempotent cancel restores exact live bytes"), Budget->Used(EPool::Voxel), ChildBytes);
    TestTrue(TEXT("cancel preserves immutable material"), Child->Read(FIntVector(63, 63, 127), Cell) && Cell.Material == 9);
    TestTrue(TEXT("cancelled transaction cannot publish"), Copy.Commit(Source) == EResult::InvalidState);

    auto Reject = [this, &Budget, &Initial, &Child, &Root, &Solid](const FSource& Parent,
        const FIntVector& C, const FCell& Value, bool PrepareWritable)
    {
        const uint64 Before = Budget->Used(EPool::Voxel);
        FSource Prior = Child;
        FEdit Attempt;
        TestTrue(TEXT("adversarial edit begins"), Attempt.Begin(Parent) == EResult::Ok);
        if (PrepareWritable)
        {
            FCell Payload = Value;
            Payload.bOccupied = false;
            TestTrue(TEXT("legal empty payload prepares writable chunk"), Attempt.Set(C, Payload) == EResult::Ok);
            TestTrue(TEXT("legal payload no-op accepted"), Attempt.Set(C, Payload) == EResult::Ok);
        }
        TestTrue(TEXT("invalid occupied descendant aborts"), Attempt.Set(C, Value) == EResult::InvalidData);
        TestTrue(TEXT("aborted repeat cannot exploit no-op"), Attempt.Set(C, Value) == EResult::InvalidState);
        TestTrue(TEXT("invalid publish leaves nonnull prior output"), Attempt.Commit(Prior) == EResult::InvalidState && Prior == Child);
        TestEqual(TEXT("invalid edit restores exact live budget"), Budget->Used(EPool::Voxel), Before);
        FCell Read;
        TestTrue(TEXT("empty initial root remains empty"), Initial->Read(FIntVector(0, 0, 0), Read) && !Read.bOccupied);
        TestTrue(TEXT("occupied immutable root retains material and faces"), Root->Read(FIntVector(63, 63, 127), Read) &&
            Read.bOccupied && Read.Material == Solid.Material && Read.InteriorFaces == Solid.InteriorFaces);
        TestTrue(TEXT("immutable child retains material and faces"), Child->Read(FIntVector(63, 63, 127), Read) &&
            Read.bOccupied && Read.Material == Solid.Material && Read.InteriorFaces == Solid.InteriorFaces);
    };
    Reject(Initial, FIntVector(0, 0, 0), Solid, false);
    Reject(Child, FIntVector(0, 0, 0), Solid, true);
    FCell Recolored = Solid;
    Recolored.Material = 3;
    Reject(Child, FIntVector(63, 63, 127), Recolored, false);
    Reject(Child, FIntVector(63, 63, 127), Recolored, true);
    {
        FEdit Legal;
        FSource Faces = Initial;
        TestTrue(TEXT("valid face edit begins"), Legal.Begin(Child) == EResult::Ok);
        TestTrue(TEXT("unchanged occupied no-op accepted"), Legal.Set(FIntVector(63, 63, 127), Solid) == EResult::Ok);
        TestTrue(TEXT("same root material face update accepted"), Legal.Set(FIntVector(63, 63, 127), Changed) == EResult::Ok);
        TestTrue(TEXT("legal writable occupied no-op accepted"), Legal.Set(FIntVector(63, 63, 127), Changed) == EResult::Ok);
        TestTrue(TEXT("valid face update publishes"), Legal.Commit(Faces) == EResult::Ok);
        TestTrue(TEXT("published face payload retained"), Faces->Read(FIntVector(63, 63, 127), Cell) &&
            Cell.bOccupied && Cell.Material == 9 && Cell.InteriorFaces == 31);
        TestTrue(TEXT("valid removal begins"), Legal.Begin(Faces) == EResult::Ok);
        TestTrue(TEXT("valid removal accepted"), Legal.Set(FIntVector(63, 63, 127), FCell()) == EResult::Ok);
        FSource Removed;
        TestTrue(TEXT("valid removal publishes"), Legal.Commit(Removed) == EResult::Ok);
        TestTrue(TEXT("removed immediate parent empty"), Removed->Read(FIntVector(63, 63, 127), Cell) && !Cell.bOccupied);
        Reject(Removed, FIntVector(63, 63, 127), Solid, false);
        Reject(Removed, FIntVector(63, 63, 127), Solid, true);
        TestTrue(TEXT("failed reinsertion leaves parent empty"), Removed->Read(FIntVector(63, 63, 127), Cell) && !Cell.bOccupied);
        const uint64 BeforeBuilder = Budget->Used(EPool::Voxel);
        FInitialBuilder Rebuild;
        FSource Prior = Child;
        TestTrue(TEXT("removed provenance builder begins"), Rebuild.Begin(Budget, Removed->Dimensions(), 71, Removed) == EResult::Ok);
        int32 Used = 99;
        bool Accepted = true;
        TestTrue(TEXT("builder cannot reinsert removed root cell"),
            Rebuild.PumpCell(FIntVector(63, 63, 127), Solid, 8192, Used, Accepted) == EResult::InvalidData);
        TestTrue(TEXT("builder invalid subset precedes any pump work"), Used == 0 && !Accepted);
        TestTrue(TEXT("builder subset abort preserves nonnull output"), Rebuild.Commit(Prior) == EResult::InvalidState && Prior == Child);
        TestEqual(TEXT("builder subset abort restores exact budget"), Budget->Used(EPool::Voxel), BeforeBuilder);
        TestTrue(TEXT("builder subset abort preserves immediate parent"), Removed->Read(FIntVector(63, 63, 127), Cell) && !Cell.bOccupied);
        TestTrue(TEXT("builder subset abort preserves original root"), Root->Read(FIntVector(63, 63, 127), Cell) &&
            Cell.bOccupied && Cell.Material == 9 && Cell.InteriorFaces == 63);
        TestTrue(TEXT("legal provenance subset builder begins"), Rebuild.Begin(Budget, Faces->Dimensions(), 71, Faces) == EResult::Ok);
        TestTrue(TEXT("legal provenance subset cell accepted"), Pump(Rebuild, FIntVector(63, 63, 127), Changed));
        FSource Rebuilt;
        TestTrue(TEXT("legal provenance subset publishes"), Rebuild.Commit(Rebuilt) == EResult::Ok);
        TestTrue(TEXT("rebuilt subset retains original root"), Rebuilt->HasRoot(Root));
        TestEqual(TEXT("rebuilt subset advances immediate revision"), Rebuilt->Revision(), Faces->Revision() + 1);
        TestTrue(TEXT("rebuilt subset retains legal material faces"), Rebuilt->Read(FIntVector(63, 63, 127), Cell) &&
            Cell.bOccupied && Cell.Material == 9 && Cell.InteriorFaces == 31);
        Rebuilt.Reset();
        TestEqual(TEXT("provenance commit releases builder ownership"), Budget->Used(EPool::Voxel), BeforeBuilder);
        TestTrue(TEXT("no-provenance builder remains legal after provenance reuse"),
            Rebuild.Begin(Budget, FIntVector(1, 1, 1), 905) == EResult::Ok);
        TestTrue(TEXT("no-provenance initial occupied cell accepted"), Pump(Rebuild, FIntVector(0, 0, 0), Solid));
        TestTrue(TEXT("no-provenance initial root publishes"), Rebuild.Commit(Rebuilt) == EResult::Ok);
        TestTrue(TEXT("new initial root is not descendant bypass"), !Rebuilt->HasRoot(Root) && Rebuilt->Revision() == 0);
        Rebuilt.Reset();
        TestEqual(TEXT("initial builder reuse releases all ownership"), Budget->Used(EPool::Voxel), BeforeBuilder);
    }
    TestEqual(TEXT("descendant fixtures reclaim all resources"), Budget->Used(EPool::Voxel), ChildBytes);
    {
        FSource NearMax = FRevisionBoundaryFixture::NearMaximum(Budget);
        FSource Maximum = Child;
        FEdit Boundary;
        TestTrue(TEXT("MAX-1 revision begins legally"), Boundary.Begin(NearMax) == EResult::Ok);
        TestTrue(TEXT("MAX revision publishes legally"), Boundary.Commit(Maximum) == EResult::Ok);
        TestEqual(TEXT("boundary increments exactly to MAX"), Maximum->Revision(), uint64(MAX_uint64));
        const uint64 Before = Budget->Used(EPool::Voxel);
        TestTrue(TEXT("MAX revision rejected before allocation"), Boundary.Begin(Maximum) == EResult::InvalidData);
        TestTrue(TEXT("overflow cannot replace prior output"), Boundary.Commit(Maximum) == EResult::InvalidState &&
            Maximum->Revision() == MAX_uint64);
        TestEqual(TEXT("overflow consumes no budget"), Budget->Used(EPool::Voxel), Before);
        TestEqual(TEXT("boundary parent revision unchanged"), NearMax->Revision(), uint64(MAX_uint64 - 1));
    }
    TestEqual(TEXT("boundary fixtures release budget"), Budget->Used(EPool::Voxel), ChildBytes);

    FInitialBuilder FaultBuilder;
    TestTrue(TEXT("fault root builder begins"), FaultBuilder.Begin(Budget, FIntVector(64, 64, 128), 904) == EResult::Ok);
    TestTrue(TEXT("fault first occupied cell"), Pump(FaultBuilder, FIntVector(0, 0, 0), Solid));
    TestTrue(TEXT("fault second occupied cell"), Pump(FaultBuilder, FIntVector(16, 0, 0), Solid));
    FSource FaultRoot;
    TestTrue(TEXT("fault occupied root publishes"), FaultBuilder.Commit(FaultRoot) == EResult::Ok);
    const uint64 FaultBytes = Budget->Used(EPool::Voxel);
    for (int32 Fault = 0; Fault < 4; ++Fault)
    {
        Budget->FailReservationAfter(Fault);
        FEdit Failed;
        EResult R = Failed.Begin(FaultRoot);
        if (R == EResult::Ok) { R = Failed.Set(FIntVector(0, 0, 0), Changed); }
        if (R == EResult::Ok) { R = Failed.Set(FIntVector(16, 0, 0), Changed); }
        TestTrue(TEXT("every reservation boundary fault rejects"), R == EResult::InjectedFailure);
        TestTrue(TEXT("fault abort state"), Failed.State() == EState::Aborted);
        TestTrue(TEXT("fault cannot partially publish"), Failed.Commit(Source) == EResult::InvalidState);
        TestEqual(TEXT("fault restores exact budget"), Budget->Used(EPool::Voxel), FaultBytes);
        TestTrue(TEXT("fault parent intact"), FaultRoot->Read(FIntVector(0, 0, 0), Cell) &&
            Cell.bOccupied && Cell.Material == 9 && Cell.InteriorFaces == 63);
    }
    Budget->FailReservationAfter(INDEX_NONE);
    {
        FEdit AutoCancel;
        TestTrue(TEXT("RAII edit begins"), AutoCancel.Begin(FaultRoot) == EResult::Ok);
        TestTrue(TEXT("RAII staged chunk"), AutoCancel.Set(FIntVector(0, 0, 0), Changed) == EResult::Ok);
    }
    TestEqual(TEXT("destruction releases pending resources"), Budget->Used(EPool::Voxel), FaultBytes);
    FaultRoot.Reset();
    TestEqual(TEXT("fault fixture root reclaimed"), Budget->Used(EPool::Voxel), ChildBytes);
    FEdit Limit;
    TestTrue(TEXT("edit count fixture begins"), Limit.Begin(Child) == EResult::Ok);
    for (int32 I = 0; I < MaxEdits; ++I)
    {
        if (Limit.Set(FIntVector(63, 63, 127), Solid) != EResult::Ok)
        { AddError(TEXT("4096 edit requests must be accepted")); break; }
    }
    TestTrue(TEXT("4097th request rejects entire transaction"), Limit.Set(FIntVector(1, 0, 0), Solid) == EResult::Capacity);
    TestEqual(TEXT("edit overflow restores byte count"), Budget->Used(EPool::Voxel), ChildBytes);
    FEdit InvalidEdit;
    TestTrue(TEXT("invalid edit begins"), InvalidEdit.Begin(Child) == EResult::Ok);
    TestTrue(TEXT("invalid cell aborts"), InvalidEdit.Set(FIntVector(64, 0, 0), Solid) == EResult::InvalidCell);
    TestEqual(TEXT("invalid cell rollback"), Budget->Used(EPool::Voxel), ChildBytes);
    Solid.InteriorFaces = 128;
    TestTrue(TEXT("invalid data fixture begins"), InvalidEdit.Begin(Child) == EResult::Ok);
    TestTrue(TEXT("invalid signed face bits abort"), InvalidEdit.Set(FIntVector(0, 0, 0), Solid) == EResult::InvalidData);
    Solid.InteriorFaces = 63;

    const uint64 ExactCap = FSnapshot::SnapshotChargeBytes() * 2 + FEdit::StagingChargeBytes() + FSnapshot::ChunkChargeBytes();
    const TSharedRef<FBudget> Tight = MakeShared<FBudget>(ExactCap, 19);
    FSource TightSource;
    TestTrue(TEXT("tight cap source"), FSnapshot::Create(Tight, FIntVector(32, 16, 16), 72, TightSource) == EResult::Ok);
    FEdit TightEdit;
    TestTrue(TEXT("tight cap prepare"), TightEdit.Begin(TightSource) == EResult::Ok);
    FCell EmptyPayload;
    EmptyPayload.InteriorFaces = 63;
    TestTrue(TEXT("exact cap write succeeds"), TightEdit.Set(FIntVector(0, 0, 0), EmptyPayload) == EResult::Ok);
    TestEqual(TEXT("exact accounted peak"), Tight->Peak(EPool::Voxel), ExactCap);
    TestTrue(TEXT("second pending chunk rejected at cap"), TightEdit.Set(FIntVector(16, 0, 0), EmptyPayload) == EResult::Capacity);
    TestEqual(TEXT("cap rejection releases all staging"), Tight->Used(EPool::Voxel), FSnapshot::SnapshotChargeBytes());
    FReservation Render, RenderOverflow;
    TestTrue(TEXT("render staging reservation separate pool"), Tight->Reserve(EPool::Render, 19, Render) == EResult::Ok);
    TestTrue(TEXT("render pool cap rejects overflow"), Tight->Reserve(EPool::Render, 1, RenderOverflow) == EResult::Capacity);
    FReservation Moved = MoveTemp(Render);
    TestEqual(TEXT("move leaves exactly one charge"), Tight->Used(EPool::Render), uint64(19));
    Moved.Reset();
    TestEqual(TEXT("render cancellation releases charge"), Tight->Used(EPool::Render), uint64(0));
    FReservation Overflow;
    TestTrue(TEXT("uint64 reservation overflow safely rejected"), Budget->Reserve(EPool::Voxel, MAX_uint64, Overflow) == EResult::Capacity);

    RuneVoxelFracture::FGrid Dense;
    Dense.Initialize(FIntVector(17, 3, 2));
    Dense.InteriorFaces.Init(0, Dense.Occupancy.Num());
    for (int32 I = 0; I < Dense.Occupancy.Num(); ++I)
    {
        Dense.Occupancy[I] = (I % 5) ? 1 : 0;
        Dense.InteriorFaces[I] = uint8(I % 64);
    }
    FSource Converted;
    TestTrue(TEXT("dense import bounded adapter"), FromDense(Budget, Dense, 73, 12, Converted) == EResult::Ok);
    RuneVoxelFracture::FGrid Roundtrip;
    FReservation DenseCharge;
    TestTrue(TEXT("dense export reserves retained output"), ToDense(Converted, Roundtrip, DenseCharge) == EResult::Ok);
    TestTrue(TEXT("occupancy exact roundtrip"), Dense.Occupancy == Roundtrip.Occupancy);
    TestTrue(TEXT("all signed face bits roundtrip including empty cell provenance"), Dense.InteriorFaces == Roundtrip.InteriorFaces);
    Converted->Read(FIntVector(1, 0, 0), Cell);
    TestEqual(TEXT("dense material profile carried"), Cell.Material, uint8(12));
    Dense.InteriorFaces.Reset();
    Dense.InteriorAxis = 1;
    Dense.InteriorBoundary = 1;
    TestTrue(TEXT("legacy axis fallback converted"), FromDense(Budget, Dense, 74, 12, Converted) == EResult::Ok);
    Converted->Read(FIntVector(1, 0, 0), Cell);
    TestEqual(TEXT("legacy positive y bit"), Cell.InteriorFaces, uint8(1 << 3));
    Converted->Read(FIntVector(1, 1, 0), Cell);
    TestEqual(TEXT("legacy negative y bit"), Cell.InteriorFaces, uint8(1 << 2));
    const FSource BeforeInvalid = Converted;
    Dense.InteriorFaces.Init(0, Dense.Occupancy.Num());
    Dense.InteriorFaces[0] = 128;
    const uint64 BeforeInvalidBytes = Budget->Used(EPool::Voxel);
    TestTrue(TEXT("invalid dense face provenance rejects atomically"), FromDense(Budget, Dense, 75, 12, Converted) == EResult::InvalidData);
    TestTrue(TEXT("dense failure preserves output snapshot"), Converted == BeforeInvalid);
    TestEqual(TEXT("dense failure releases all temporary reservations"), Budget->Used(EPool::Voxel), BeforeInvalidBytes);
    FReservation ForbiddenDenseCharge;
    const FIntVector RoundtripSize = Roundtrip.Size;
    TestTrue(TEXT("128-high sparse never expands legacy dense"), ToDense(Child, Roundtrip, ForbiddenDenseCharge) == EResult::InvalidDimensions);
    TestTrue(TEXT("failed export preserves output grid"), Roundtrip.Size == RoundtripSize && Roundtrip.Occupancy == Dense.Occupancy);
    FSource Full;
    TestTrue(TEXT("128 chunk fixture starts empty"), FSnapshot::Create(Budget, FIntVector(64, 64, 128), 76, Full) == EResult::Ok);
    FInitialBuilder AllChunks;
    TestTrue(TEXT("128 chunk fixture reserves"), AllChunks.Begin(Budget, Full->Dimensions(), 76) == EResult::Ok);
    for (int32 Z = 0; Z < 128; Z += ChunkEdge)
    {
        for (int32 Y = 0; Y < 64; Y += ChunkEdge)
        {
            for (int32 X = 0; X < 64; X += ChunkEdge)
            {
                if (!Pump(AllChunks, FIntVector(X, Y, Z), Solid))
                { AddError(TEXT("maximum chunk lattice must fit room budget")); }
            }
        }
    }
    TestTrue(TEXT("maximum chunks publish"), AllChunks.Commit(Full) == EResult::Ok);
    TestEqual(TEXT("maximum chunks exactly 128"), Full->AllocatedChunks(), MaxChunks);
    FEdit BeyondChunk;
    const uint64 FullBytes = Budget->Used(EPool::Voxel);
    TestTrue(TEXT("beyond source fixture starts"), BeyondChunk.Begin(Full) == EResult::Ok);
    TestTrue(TEXT("129th spatial chunk rejected by dimension boundary"),
        BeyondChunk.Set(FIntVector(0, 0, 128), Solid) == EResult::InvalidCell);
    TestEqual(TEXT("chunk boundary rejection restores bytes"), Budget->Used(EPool::Voxel), FullBytes);
    TestTrue(TEXT("voxel peak within global cap"), Budget->Peak(EPool::Voxel) <= VoxelBudgetBytes);
    for (const int32 PumpSize : {1, 17, 8192})
    {
        const TSharedRef<FBudget> BuildBudget = MakeShared<FBudget>();
        FInitialBuilder Builder;
        TestTrue(TEXT("large initial builder begins"), Builder.Begin(BuildBudget, FIntVector(64,64,128), 900) == EResult::Ok);
        FSource Published = Initial;
        for (int32 I = 0; I < 8193; )
        {
            const int32 Flat = I == 8192 ? RuneRoomSparseVoxel::MaxCells - 1 : I;
            const FIntVector C(Flat % 64, (Flat / 64) % 64, Flat / 4096);
            int32 Used = 0; bool Accepted = false;
            TestTrue(TEXT("private builder pump"), Builder.PumpCell(C, Solid, PumpSize, Used, Accepted) == EResult::Ok);
            TestTrue(TEXT("copy/clear/descriptor/write work within pump"), Used > 0 && Used <= PumpSize);
            TestTrue(TEXT("output unchanged before explicit commit"), Published == Initial);
            if (Accepted) { ++I; }
        }
        TestTrue(TEXT("8193 initial cells publish without edit cap change"), Builder.Commit(Published) == EResult::Ok);
        FCell Last;
        TestTrue(TEXT("high Z material/faces survive"), Published->Read(FIntVector(63,63,127), Last) &&
            Last.bOccupied && Last.Material == Solid.Material && Last.InteriorFaces == Solid.InteriorFaces);
        FCellId Id;
        Published->Identity(FIntVector(63,63,127), Id);
        TestTrue(TEXT("stable high Z identity"), Id.Source == 900 && Id.Index == RuneRoomSparseVoxel::MaxCells - 1);
        Published.Reset();
        TestEqual(TEXT("builder commit releases all nonoutput reservations"), BuildBudget->Used(EPool::Voxel), uint64(0));
    }
    for (int32 Fault = 0; Fault < 5; ++Fault)
    {
        const TSharedRef<FBudget> FaultBudget = MakeShared<FBudget>();
        FaultBudget->FailReservationAfter(Fault);
        FInitialBuilder Builder;
        EResult R = Builder.Begin(FaultBudget, FIntVector(64,64,128), 901);
        for (int32 I = 0; R == EResult::Ok && I < 8193; )
        {
            int32 Used = 0; bool Accepted = false;
            R = Builder.PumpCell(FIntVector(I % 64, (I / 64) % 64, I / 4096), Solid, 17, Used, Accepted);
            if (Accepted) { ++I; }
        }
        TestTrue(TEXT("every builder reservation fault injected"), R == EResult::InjectedFailure);
        FSource Unchanged = Initial;
        TestTrue(TEXT("failed builder cannot commit"), Builder.Commit(Unchanged) == EResult::InvalidState);
        TestTrue(TEXT("failed builder output untouched"), Unchanged == Initial);
        TestEqual(TEXT("failed builder budget baseline"), FaultBudget->Used(EPool::Voxel), uint64(0));
    }
    for (const int32 CancelAt : {0, 1, 129, 4000, 5000})
    {
        const TSharedRef<FBudget> CancelBudget = MakeShared<FBudget>();
        FInitialBuilder Builder;
        Builder.Begin(CancelBudget, FIntVector(64,64,128), 902);
        for (int32 N = 0; N < CancelAt; ++N)
        {
            int32 Used = 0; bool Accepted = false;
            Builder.PumpCell(FIntVector(0,0,0), Solid, 1, Used, Accepted);
            if (Accepted) { break; }
        }
        Builder.Cancel(); Builder.Cancel();
        TestEqual(TEXT("partial descriptor/clear/write cancel baseline"), CancelBudget->Used(EPool::Voxel), uint64(0));
    }
    return true;
}
#endif
