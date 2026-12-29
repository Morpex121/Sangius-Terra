#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class FRuneRoomDescendantTransaction;
namespace RuneVoxelFracture { struct FGrid; }
namespace RuneRoomSparseFracture { class FJob; struct FMemoryCleanupFixture; }

namespace RuneRoomSparseVoxel
{
constexpr int32 ChunkEdge = 16;
constexpr int32 CellsPerChunk = 4096;
constexpr int32 MaxChunks = 128;
constexpr int32 MaxCells = 524288;
constexpr int32 MaxEdits = 4096;
constexpr uint64 VoxelBudgetBytes = 32ull * 1024 * 1024;
constexpr uint64 RenderBudgetBytes = 32ull * 1024 * 1024;
constexpr uint64 AllocationAllowance = 256;

enum class EResult : uint8 { Ok, InvalidDimensions, InvalidCell, InvalidData, Capacity, InjectedFailure, InvalidState };
enum class EPool : uint8 { Voxel, Render };
enum class EState : uint8 { Empty, Preparing, Committed, Aborted };
enum class EFace : uint8 { NegativeX, PositiveX, NegativeY, PositiveY, NegativeZ, PositiveZ };

struct FCell
{
    bool bOccupied = false;
    uint8 Material = 0;
    uint8 InteriorFaces = 0;
};

struct FCellId
{
    uint64 Source = 0;
    int32 Index = INDEX_NONE;
};

class FBudget;
class FReservation
{
public:
    FReservation() = default;
    ~FReservation();
    FReservation(const FReservation&) = delete;
    FReservation& operator=(const FReservation&) = delete;
    FReservation(FReservation&& Other);
    FReservation& operator=(FReservation&& Other);
    void Reset();
    uint64 GetBytes() const { return Bytes; }
private:
    friend class FBudget;
    TSharedPtr<FBudget> Owner;
    uint64 Bytes = 0;
    EPool Pool = EPool::Voxel;
};

class FBudget : public TSharedFromThis<FBudget>
{
public:
    explicit FBudget(uint64 VoxelLimit = VoxelBudgetBytes, uint64 RenderLimit = RenderBudgetBytes);
    EResult Reserve(EPool Pool, uint64 Bytes, FReservation& Out);
    uint64 Used(EPool Pool) const;
    uint64 Peak(EPool Pool) const;
    void FailReservationAfter(int32 SuccessfulReservations);
private:
    friend class FReservation;
    void Release(EPool Pool, uint64 Bytes);
    uint64 Limits[2];
    uint64 Usage[2] = {};
    uint64 Peaks[2] = {};
    int32 FailAfter = INDEX_NONE;
};

struct FChunk
{
    FReservation Charge;
    uint64 Occupancy[CellsPerChunk / 64];
    uint8 Materials[CellsPerChunk];
    uint8 Faces[CellsPerChunk];
    explicit FChunk(bool bClear = true);
    FCell Read(int32 LocalIndex) const;
    void Write(int32 LocalIndex, const FCell& Cell);
};

class FSnapshot;
using FSource = TSharedPtr<const FSnapshot>;

class FSnapshot
{
public:
    static EResult Create(const TSharedRef<FBudget>& Budget, const FIntVector& Dimensions, uint64 SourceId, FSource& Out);
    static bool ValidateDimensions(const FIntVector& Dimensions, int32& OutCount);
    bool Index(const FIntVector& Cell, int32& OutIndex) const;
    bool Coordinates(int32 Index, FIntVector& OutCell) const;
    bool Neighbor(const FIntVector& Cell, EFace Face, FIntVector& OutCell) const;
    bool Read(const FIntVector& Cell, FCell& Out) const;
    bool Identity(const FIntVector& Cell, FCellId& Out) const;
    FIntVector Dimensions() const { return Size; }
    uint64 SourceId() const { return Id; }
    uint64 Revision() const { return Version; }
    /** Material provenance is the immutable source identity paired with its original section ID.
     * A descendant retains Root, so edits cannot overwrite the source attribution. */
    bool MaterialIdentity(const FIntVector& Cell, uint64& OutSource, uint8& OutMaterial) const;
    // Pointer identity of the immutable original root, not caller-supplied numeric ID.
    bool HasRoot(const FSource& Original) const { return Original.IsValid() &&
        (Root.IsValid() ? Root.Get() : this) == Original.Get(); }
    int32 AllocatedChunks() const;
    bool UsesBudget(const TSharedRef<FBudget>& Owner) const { return Budget.Get() == &Owner.Get(); }
    static uint64 SnapshotChargeBytes();
    static uint64 ChunkChargeBytes();
private:
    friend class RuneRoomSparseFracture::FJob;
    friend class ::FRuneRoomDescendantTransaction;
    // Only FJob may pass its private, never-published Pending fragment slots.
    static bool ReleaseUnpublishedChunk(FSource& Source, int32& Cursor);
    friend class FInitialBuilder;
    friend class FEdit;
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FRevisionBoundaryFixture;
#endif
    friend EResult ToDense(const FSource&, RuneVoxelFracture::FGrid&, FReservation&);
    friend EResult FromDense(const TSharedRef<FBudget>&, const RuneVoxelFracture::FGrid&, uint64, uint8, FSource&);
    FReservation Charge;
    TSharedPtr<FBudget> Budget;
    FIntVector Size = FIntVector::ZeroValue;
    uint64 Id = 0;
    uint64 Version = 0;
    FSource Root;
    TSharedPtr<const FChunk> Chunks[MaxChunks];
    void Address(const FIntVector& Cell, int32& ChunkIndex, int32& LocalIndex) const;
};

class FInitialBuilder
{
public:
    ~FInitialBuilder();
    FInitialBuilder() = default;
    FInitialBuilder(const FInitialBuilder&) = delete;
    FInitialBuilder& operator=(const FInitialBuilder&) = delete;
    EResult Begin(const TSharedRef<FBudget>& Budget, const FIntVector& Dimensions, uint64 SourceId,
        const FSource& Provenance = FSource());
    EResult PumpCell(const FIntVector& Cell, const FCell& Value, int32 MaxWork, int32& Used, bool& Accepted);
    EResult Commit(FSource& Out);
    void Cancel();
    EState State() const { return Status; }
    void SetOwnerByteLimit(uint64 Limit) { OwnerByteLimit = Limit; bDeferredAbort = true; }
    uint64 OwnedBytes() const;
    uint64 NextReservationBytes(const FIntVector& Cell, const FCell& Value) const;
    // Read-only source-operation envelope for the NEXT PumpCancel branch.
    // Drain: one chunk slot/reset plus fixed bookkeeping <=16.
    // Final: up to128 null descriptor slots plus fixed releases <=256.
    uint32 CancelWorkCost() const
    {
        return Clearing.IsValid() || (Pending.IsValid() && CleanupCursor < MaxChunks) ? 16u : 256u;
    }
    bool PumpCancel();
    static uint64 StagingChargeBytes() { return sizeof(FInitialBuilder) + AllocationAllowance; }
private:
#if WITH_DEV_AUTOMATION_TESTS
    friend struct RuneRoomSparseFracture::FMemoryCleanupFixture;
#endif
    EResult Abort(EResult Reason);
    FReservation Charge;
    FSource Base;
    TSharedPtr<FSnapshot> Pending;
    TSharedPtr<FChunk> Clearing;
    int32 DescriptorCursor = 0;
    int32 ClearCursor = 0;
    int32 ClearingSlot = INDEX_NONE;
    int32 CleanupCursor = 0;
    uint64 OwnerByteLimit = MAX_uint64, ChunkBytes = 0;
    bool bDeferredAbort = false;
    int32 LastIndex = INDEX_NONE;
    uint32 OwnerThread = 0;
    EState Status = EState::Empty;
};

class FEdit
{
public:
    FEdit() = default;
    ~FEdit();
    FEdit(const FEdit&) = delete;
    FEdit& operator=(const FEdit&) = delete;
    EResult Begin(const FSource& Source);
    EResult Set(const FIntVector& Cell, const FCell& Value);
    EResult Commit(FSource& Out);
    void Cancel();
    EState State() const { return Status; }
    int32 Edits() const { return EditCount; }
    static uint64 StagingChargeBytes();
private:
    EResult Write(const FIntVector& Cell, const FCell& Value);
    EResult Abort(EResult Reason);
    FReservation Staging;
    FSource Base;
    TSharedPtr<FSnapshot> Pending;
    TSharedPtr<FChunk> Writable[MaxChunks];
    EState Status = EState::Empty;
    int32 EditCount = 0;
};

EResult FromDense(const TSharedRef<FBudget>& Budget, const RuneVoxelFracture::FGrid& Dense,
    uint64 SourceId, uint8 Material, FSource& Out);
EResult ToDense(const FSource& Source, RuneVoxelFracture::FGrid& Out, FReservation& OutputCharge);
}
