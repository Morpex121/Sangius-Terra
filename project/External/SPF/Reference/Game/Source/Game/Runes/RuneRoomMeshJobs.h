#pragma once
#include "CoreMinimal.h"
#include <type_traits>
#include "RuneRoomSparseVoxel.h"

namespace RuneRoomMeshJobs
{
using namespace RuneRoomSparseVoxel;
constexpr int32 MaxQuads = 24576;
constexpr int32 PumpWork = 4096;
constexpr int32 PumpCompletions = 4;
struct FRevisionToken { uint64 Generation = 1; };
struct FSection { bool bDeclared = false; uint32 MaterialKey = 0; };
struct FMapping
{
    FSource OriginalRoot;
    FSection Sections[256];
};
struct FInput
{
    FSource Snapshot;
    TSharedPtr<const FMapping> Mapping;
    TSharedPtr<const FRevisionToken> Token;
    uint64 Generation = 0, Revision = 0;
    FVector OriginM = FVector::ZeroVector, CellSizeM = FVector::OneVector;
    FQuat Rotation = FQuat::Identity;
};
struct FKey
{
    uint64 Root;
    uint32 Material;
    uint8 OriginalSection;
    bool bInterior;
    bool operator==(const FKey& B) const
    { return Root==B.Root && Material==B.Material && OriginalSection==B.OriginalSection && bInterior==B.bInterior; }
};
struct FPosition
{
    double X,Y,Z;
    FPosition& operator=(const FVector& V) { X=V.X; Y=V.Y; Z=V.Z; return *this; }
    operator FVector() const { return FVector(X,Y,Z); }
    bool Equals(const FVector& V,double Epsilon) const { return FVector(*this).Equals(V,Epsilon); }
    FVector operator-(const FPosition& V) const { return FVector(*this)-FVector(V); }
};
struct FUV { double X,Y; };
struct FCoord
{
    int32 X,Y,Z;
    FCoord& operator=(const FIntVector& V) { X=V.X; Y=V.Y; Z=V.Z; return *this; }
    operator FIntVector() const { return FIntVector(X,Y,Z); }
    bool operator==(const FCoord& V) const { return X==V.X && Y==V.Y && Z==V.Z; }
    bool operator==(const FIntVector& V) const { return X==V.X && Y==V.Y && Z==V.Z; }
    int32 operator[](int32 Axis) const { return Axis==0 ? X : Axis==1 ? Y : Z; }
};
struct FVertex { FPosition PositionM, Normal; FUV UV; };
static_assert(std::is_trivially_default_constructible<FVertex>::value,"mesh vertex storage must not bulk initialize");
static_assert(std::is_trivially_default_constructible<FCoord>::value,"FIFO storage must not bulk initialize");
struct FQuad
{
    FCoord Cell;
    int32 Width, Height;
    uint8 Face;
    FKey Key;
};
static_assert(std::is_trivially_default_constructible<FQuad>::value,"quad storage must not bulk initialize");
class FChunkMesh
{
public:
    FReservation Charge;
    TUniquePtr<FQuad[]> Quads;
    TUniquePtr<FVertex[]> Vertices;
    TUniquePtr<uint32[]> Indices;
    FIntVector Chunk = FIntVector::ZeroValue;
    int32 QuadCount = 0;
    static uint64 ChargeBytes();
};
class FResult
{
public:
    FReservation Charge;
    FInput Input;
    TSharedPtr<const FChunkMesh> Chunks[MaxChunks];
    int32 Count = 0;
};
using FOutput = TSharedPtr<const FResult>;
static_assert(std::is_trivially_destructible<FQuad>::value && std::is_trivially_destructible<FVertex>::value && std::is_trivially_destructible<FCoord>::value,"array retirement must not walk element destructors");
enum class EStatus : uint8 { Empty, Running, Ready, Failed, Cancelled, Stale };
enum class EFailure : uint8 { None, Input, Budget, Provenance, QuadCap };
class FJob
{
public:
    explicit FJob(const TSharedRef<FBudget>& InBudget) : Budget(InBudget) {}
    bool Begin(const FInput& Input, const FOutput& Prior = FOutput());
    bool Dirty(const FIntVector& Chunk, bool bSixNeighborHalo = true);
    EStatus Pump(int32 Limit, int32& Used, int32& Completed);
    void Cancel();
    // Outside-Pump lifecycle boundary after IsCleaning()==false; may synchronously
    // release shared immutable graphs. Destructor is an unbounded fallback only.
    void ReleaseRetired();
    bool IsCleaning() const { return bCleaning; }
    bool HasRetired() const { return RetiredOutput.IsValid() || Pending.IsValid() || Building.IsValid() || Staging.GetBytes()!=0; }
    EStatus Status() const { return State; }
    EFailure Failure() const { return Reason; }
    FOutput Output() const { return Published; }
    uint64 Work() const { return WorkUnits; }
    int32 PendingChunks() const { return Tail-Head; }
    FString ProgressDiagnostic() const;
    static uint64 StagingBytes();
private:
    struct FMask { FKey Key; bool bFace; };
    static_assert(std::is_trivially_default_constructible<FMask>::value && std::is_trivially_destructible<FMask>::value,"mask storage must not bulk initialize or walk destructors");
    enum class EStage : uint8 { Allocate, FaceSetup, Mask, Neighbor, Identity, Scan, Width, Height, Emit, Vertex, Index, Clear, Finish };
    bool Current() const;
    bool Fail(EFailure Why);
    bool Unit(int32& Completed);
    void CleanupUnit();
    void ReleasePending();
    bool Enqueue(const FIntVector& Chunk);
    FIntVector Cell(int32 U,int32 V) const;
    void Emit();
    int32 PlaneIndex(int32 Linear) const { return (Linear/ExtentU)*16+Linear%ExtentU; }
    void NextMask();
    TSharedRef<FBudget> Budget;
    FReservation Staging;
    FInput Input;
    FOutput Published, RetiredOutput;
    TSharedPtr<FResult> Pending;
    TSharedPtr<FChunkMesh> Building;
    // Independent mutable ownership only for chunks authored by this job.
    TSharedPtr<FChunkMesh> Unpublished[MaxChunks];
    int32 CleanupSlot = 0, CleanupPart = 0;
    bool bCleaning = false;
    TUniquePtr<FMask[]> Mask;
    TUniquePtr<FCoord[]> Queue;
    int32 Head = 0, Tail = 0, Face = 0, Slice = 0, Cursor = 0;
    int32 Start = 0, Width = 0, Height = 0, Probe = 0, ClearCursor = 0;
    int32 PriorCursor = 0, FinishSlot = 0;
    bool bPriorCopied = false;
    uint32 Credit = 0;
    uint64 WorkUnits = 0;
    FKey Merge;
    FIntVector Extents = FIntVector::ZeroValue, BaseCell = FIntVector::ZeroValue;
    FIntVector CachedCell = FIntVector::ZeroValue;
    FCell CachedValue;
    int32 Axis = 0, AxisU = 1, AxisV = 2, ExtentU = 0, ExtentV = 0;
    int32 EmitCursor = 0;
    FVector Corners[4], CachedNormal = FVector::ZeroVector;
    EStage Stage = EStage::Allocate;
    EStatus State = EStatus::Empty;
    EFailure Reason = EFailure::None;
};
}
