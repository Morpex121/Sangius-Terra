#pragma once

#include "CoreMinimal.h"
#include "RuneRoomSourcePreparation.h"

class ARunePhysicsTestRoom;
class ARunePhysicsTestItem;
namespace RuneRoomContact { struct FPlane; }

namespace RuneRoomOccupiedContact
{
constexpr uint64 GeometryWorkLimit = 16777216;
constexpr uint32 PumpLimit = 8192;
enum class EFailure : uint8
{
    None, InvalidInput, SourceMismatch, NotReady, Capacity, WorkLimit,
    UnsupportedOverlap, AmbiguousFeature, NonFinite, Accuracy, Cancelled
};
enum class EState : uint8 { Building, Verifying, Ready, Failed, Cancelled };

class GAME_API FWorkBudget
{
public:
    bool Consume(uint64 Units);
    uint64 Consumed() const { return Used; }
    uint64 Remaining() const { return GeometryWorkLimit - Used; }
private:
    uint64 Used = 0;
};

class FBoundary;
class FBoundaryJob;

enum class EGapStatus : uint8 { Unresolved, Separated, Overlap, Touching };
struct FShellWitness
{
    int32 CellIndex = INDEX_NONE;
    uint8 Face = 0, Corner = 0;
    FIntVector LatticeCorner = FIntVector::ZeroValue;
};
struct FPlaneSeparation
{
    double LowerM = 0, UpperM = 0;
    EGapStatus Status = EGapStatus::Unresolved;
    FShellWitness Witness;
};
struct FShellSeparation
{
    RuneRoomSourcePreparation::FPublished Certificate;
    RuneRoomSparseVoxel::FSource Snapshot, OriginalRoot;
    FPlaneSeparation Planes[6];
    uint64 ReservedWork = 0;
};

constexpr int32 MaxShellBlocks = 2816, MaxShellPointSlots = 11264;
constexpr int32 MaxShellReferences = 65536, MaxRawPatchVertices = 8;

/** Integer identity within the retained snapshot. Face rectangles are never merged.
 * Lower-dimensional keys include the minimum owner of their local face-connected material star. */
struct FShellFeatureKey
{
    FIntVector Minimum = FIntVector::ZeroValue, Maximum = FIntVector::ZeroValue;
    int32 ComponentCell = INDEX_NONE;
    uint8 Dimension = 0;
};
/** Rounded construction, NOT exact coordinates or a projection onto the plane.
 * [LowerM,UpperM] encloses both the exact predicate expression and PositionM componentwise.
 * SignedGapM is exact predicate zero; evaluating the rounded position need not produce zero. */
struct FShellPoint
{
    FIntVector LatticeCorner = FIntVector::ZeroValue;
    FVector3d PositionM = FVector3d::ZeroVector;
    FVector3d LowerM = FVector3d::ZeroVector, UpperM = FVector3d::ZeroVector;
    double SignedGapM = 0;
};
struct FShellPatchBlock
{
    FShellFeatureKey Feature;
    uint64 RootId = 0;
    int32 PatchId = 0, CellIndex = INDEX_NONE;
    uint8 Face = 0, Plane = 0, Section = 0, Count = 0;
    FVector3d Normal = FVector3d::ZeroVector;
    double PlaneOffsetM = 0;
    RuneRoomSourceMaterial::FDeclaration Material;
    FShellPoint Points[4];
};
struct FShellReference
{
    FShellFeatureKey Feature;
    uint64 RootId = 0;
    int32 CellIndex = INDEX_NONE;
    uint8 Face = 0, Plane = 0, Section = 0, ZeroMask = 0;
    uint8 StarMask = 0;
    RuneRoomSourceMaterial::FDeclaration Material;
};
/** Caller must reserve/allocate outside StageStep; no owning allocator is hidden here.
 * Charge actual sizeof, alignof and allocator primitive/allowance to the existing shared pool.
 * Scratch is disposable on failure. Public storage and all inputs must be disjoint from scratch. */
struct FShellQueryScratch
{
    FShellReference References[MaxShellReferences];
    FShellPatchBlock Blocks[MaxShellBlocks];
};
constexpr SIZE_T ShellScratchBytes = sizeof(FShellQueryScratch);
constexpr SIZE_T ShellScratchAlignment = alignof(FShellQueryScratch);
constexpr SIZE_T ShellBlockBytes = sizeof(FShellPatchBlock);
constexpr SIZE_T ShellBlockAlignment = alignof(FShellPatchBlock);
struct FShellPatchBuffer
{
    FShellPatchBlock* Blocks = nullptr;
    int32 Capacity = 0, Count = 0, PointCount = 0;
    FShellSeparation Binding;
};

/** Move-only immutable owner. Destruction is explicit maintenance, not StageStep/Pump work. */
class GAME_API FPublished
{
public:
    FPublished();
    ~FPublished();
    FPublished(FPublished&& Other);
    FPublished& operator=(FPublished&& Other);
    FPublished(const FPublished&) = delete;
    FPublished& operator=(const FPublished&) = delete;
    const FBoundary* Get() const { return Value.Get(); }
    explicit operator bool() const { return Value.IsValid(); }
    void ResetAtMaintenanceBoundary();
private:
    friend class FBoundaryJob;
    RuneRoomSparseVoxel::FReservation Charge;
    TUniquePtr<FBoundary> Value;
};

class GAME_API FBoundary
{
public:
    ~FBoundary();
    uint8 Mask(int32 CellIndex) const;
    int32 CellCount() const { return Cells; }
    uint64 FaceCount() const { return Faces; }
    uint64 OccupiedCount() const { return Occupied; }
    const FIntVector& OccupiedMinimumCorner() const { return MinimumCorner; }
    const FIntVector& OccupiedMaximumCorner() const { return MaximumCorner; }
    const RuneRoomVoxelSource::FCanonicalLatticeSI& Lattice() const { return Canonical; }
    const RuneRoomRigidBody::FMassProperties& Mass() const { return CertifiedMass; }
    const RuneRoomSparseVoxel::FSource& Snapshot() const { return Source; }
    const RuneRoomSparseVoxel::FSource& OriginalRoot() const { return Root; }
    bool Provenance(int32 CellIndex, uint64& RootId, uint8& Section,
        RuneRoomSourceMaterial::FDeclaration& Material) const;
    bool CellCenter(int32 CellIndex, FVector3d& Out) const;
    bool CornerRelativeToCOM(const FIntVector& Corner, FVector3d& Out) const;
    bool RecheckCurrentAuthority(FWorkBudget& Work, EFailure& Failure) const;
    /** Pure supplied-pose query, not publication/commit authority; call paid RecheckCurrentAuthority separately.
     * Minimum of dot(Inward, COMWorld + Q.Rotate(O + K*S - COMLocal)) - Offset.
     * Requires IEEE binary64 round-to-nearest, gradual underflow and strict scalar evaluation (no fast-math).
     * Outward-rounded endpoints, not endpoint equality/tolerances, certify strict signs only.
     * Touch/uncertainty fails Accuracy with Out unchanged; no successful unresolved/no-contact result.
     * Witness is the first minimum-upper-endpoint topology representative, NOT an exact minimizer.
     * Retained certificate/snapshot/root plus integer cell/face/corner identify the feature.
     * Exact identity/axis specialization uses verified extrema (66560 work), requires strictly
     * positive enclosing lower gaps, and returns empty witnesses. Other poses use the scan below.
     * Separation witnesses only; ties/contact manifold enumeration NOT_IMPLEMENTED.
     * Synchronous fixed-storage, no allocation or Pump(1) continuation. Shared ledger reserves
     * 256 + 8*CellCount + 2305*FaceCount logical units BEFORE any mask scan.
     * Fixed=256 validation/init; cell=1 coordinate+1 mask+6 face tests; face=1 record+4*576.
     * Corner=32 topology/init+96 canonical+256 rotation/translation+6*32 plane/min records.
     * Fixed-operation tariffs include interval endpoints, validation and reductions (not just vector calls).
     * Admitted source envelope: 256+8*N+2305*F <= ledger Remaining(), N validated by FSnapshot.
     * Logical fixed-operation tariffs are not a CPU/allocator-internal guarantee. Failure consumes
     * reserved work but never changes Out; envelope rejection consumes no work. No budget reset.
     */
    bool ShellSeparationBounds(const RuneRoomRigidBody::FState& Pose,
        const RuneRoomContact::FPlane* SixPlanes, FWorkBudget& Work,
        FShellSeparation& Out, EFailure& Failure) const;
    /** Predicate-only nonpenetrating admission; NOT a manifold or constructed contact coordinates.
     * Same immutable binding, pose validation and strict interval environment as ShellSeparationBounds.
     * Every exposed face corner is classified; affine extrema on each rectangle occur at its corners.
     * All positive => Separated; any exact zero and no negative => Touching; any negative fails
     * UnsupportedOverlap. Shallow overlap/event finding/projection/clamping are not implemented.
     * Interval strict signs are sufficient. A zero-containing interval triggers exact signed dyadic
     * evaluation of the SAME cross-product expression from supplied binary input bits, not rounded
     * intermediate coordinates. No quaternion/plane normalization or geometric tolerance is applied.
     * Fallback admits zero or inputs whose normalized least set bit exponent >= -128 and highest
     * set bit exponent <= 64. This covers ordinary SI/near-unit poses and normal canonical values,
     * including identity/axis-plane equality; unsupported inputs/intermediate overflow fail Accuracy.
     * Fixed 32x32-bit magnitude limbs with separate sign/exponent; every alignment/add/multiply
     * overflow is checked, never rounded. Max polynomial degree is five (including K*S).
     * Degree-five exponent span fits 1024 bits for this input envelope, with sum/cross constants;
     * checks remain authoritative. This is an exact sign predicate, not exact coordinate output.
     * Before scan reserve 512+8*N+2433*F on the SAME ledger (I54 plus 256 fixed/32 per corner).
     * Before each uncertain corner reserve 524288 more units for all six exact signs, once/corner.
     * Fallback tariff: <=80 products x (1024 limb multiply-accumulate + 256 loop/normalization),
     * <=80 sums x 512 alignment/compare/add/normalize, <=64 decodes x 256, plus 32768
     * initialization/copy/dispatch units; all <524288. Fixed primitive tariffs, not CPU time.
     * Strict identity quaternion (+/-1 W, zero XYZ) and exact coordinate-axis planes use
     * independently verified occupied integer extrema. Classification-only queries skip the face
     * scan and cost 66560 (65536 exact + 1024 interval/dispatch); their bounds enclose the true
     * extremal scalar expression rather than preserving old scan endpoint widths. Witness stays empty.
     * Identity-axis contact collection scans packed faces with integer zero masks (256/face
     * instead of general 2433/face), preserving references/provenance. Six scalar exact extremal signs cost
     * 65536 once/query; integer equality supplies zero masks. Interval bounds and full face
     * collection are unchanged. This path uses the same [-128,64] scalar input envelope;
     * outside-envelope inputs fail Accuracy. General rotation uses the original fallback.
     * Admitted work envelope is base plus axis 65536 OR actual fallback count*524288 <= ledger remaining.
     * Base rejection scans nothing; later exhaustion may dirty private locals only. Out, count and
     * retained binding remain unchanged on failure. Success retains certificate/snapshot/root,
     * reports total charged work and outward bounds; exact status may resolve a zero-straddling bound.
     * Witness is deliberately empty; no separation witness is promoted to contact topology.
     * No allocation, patch arrays or source-sized stack storage. Paid authority recheck stays separate.
     * Native arithmetic/tariff/compiler parity remains UNVERIFIED.
     */
    bool ClassifyNonpenetratingShell(const RuneRoomRigidBody::FState& Pose,
        const RuneRoomContact::FPlane* SixPlanes, FWorkBudget& Work,
        FShellSeparation& Out, EFailure& Failure) const;
    /** Complete raw nonpenetrating shell patches, not final solver constraints.
     * Exact zeros come only from the I55 predicate; no interval equality or tolerance keys.
     * Zero faces remain separate rectangles; an incident lower feature is suppressed only within
     * its same-section face-connected local occupied star. Edge/vertex duplicates choose first
     * cell/face order. Disconnected stars and distinct sections never coalesce.
     * Fixed4 blocks retain every admitted 1/2/4 vertex; raw8 API capacity is reserved, not claimed.
     * One shared ledger: I55 base/fallback tariffs plus 512 fixed, 128/face collection,
     * 8192/reference bit-parallel eight-slot star+provenance, 128/reference dispatch, 32/dedup bounding/identity filter + 1024/surviving containment candidate,
     * 8192/block construction and 512+blocks*(2*sizeof(block)+128) final publication. All charged before the associated operation.
     * Scratch byte/alignment requirements above exclude caller allocator overhead, which must
     * also be reserved externally. No allocations, authority reads, source writes or stack arrays
     * proportional to source size. Capacity/work/numeric failure leaves all public output intact.
     * Native tariff/accuracy/compiler validation and solver/trajectory acceptance remain open. */
    bool QueryNonpenetratingShell(const RuneRoomRigidBody::FState& Pose,
        const RuneRoomContact::FPlane* SixPlanes, FShellQueryScratch& Scratch,
        FShellPatchBuffer& Out, FWorkBudget& Work, EFailure& Failure) const;
private:
    friend class FBoundaryJob;
    bool EvaluateShell(const RuneRoomRigidBody::FState& Pose,
        const RuneRoomContact::FPlane* SixPlanes, FWorkBudget& Work,
        FShellSeparation& Out, EFailure& Failure, bool ExactClassification,
        FShellQueryScratch* Scratch = nullptr, int32* ReferenceCount = nullptr) const;
    FBoundary() = default;
    FBoundary(const FBoundary&) = delete;
    FBoundary& operator=(const FBoundary&) = delete;
    bool Authority() const;
    bool ValidGeometry() const;
    TWeakObjectPtr<ARunePhysicsTestRoom> Room;
    TWeakObjectPtr<ARunePhysicsTestItem> Item;
    RuneRoomSourcePreparation::FPublished Certificate;
    RuneRoomSparseVoxel::FSource Source, Root;
    TSharedPtr<RuneRoomSparseVoxel::FBudget> Budget;
    RuneRoomVoxelSource::FCanonicalLatticeSI Canonical;
    RuneRoomRigidBody::FMassProperties CertifiedMass;
    uint8* Packed = nullptr;
    int32 Cells = 0;
    uint32 Bytes = 0;
    uint64 Faces = 0, Occupied = 0;
    FIntVector MinimumCorner = FIntVector(MAX_int32), MaximumCorner = FIntVector(MIN_int32);
};

/** Owns the charged job allocation. Reset/destruction must run outside StageStep. */
class GAME_API FJobOwner
{
public:
    FJobOwner();
    ~FJobOwner();
    FJobOwner(const FJobOwner&) = delete;
    FJobOwner& operator=(const FJobOwner&) = delete;
    FBoundaryJob* Get() const { return Value.Get(); }
    void ResetAtMaintenanceBoundary();
private:
    friend class FBoundaryJob;
    RuneRoomSparseVoxel::FReservation Charge;
    TUniquePtr<FBoundaryJob> Value;
};

/** Work must outlive the job. Begin and Pump are game-thread-only, nonreentrant operations.
 * Cancel revokes actor authority synchronously without releasing captured source, budget, candidate,
 * or charged storage; retain the job until ResetAtMaintenanceBoundary() releases that storage.
 */
class GAME_API FBoundaryJob
{
public:
    static bool Begin(ARunePhysicsTestRoom& Room, ARunePhysicsTestItem& Item,
        const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FWorkBudget& Work,
        FJobOwner& Out, EFailure& Failure);
    ~FBoundaryJob();
    bool Pump(uint32 Limit, uint32& Used, EFailure& Failure);
    void Cancel();
    EState State() const { return Status; }
    const TCHAR* FailureDetail() const;
    bool TakePublished(FPublished& Out);
private:
    enum class EDetail : uint8
    {
        None, RoomMissing, ItemMissing, MembershipRejected, CertificateMissing,
        SnapshotMissing, RootMissing, ItemSnapshotMismatch, SnapshotBudgetMismatch,
        RootBudgetMismatch, AssetPathTooLong, IssuerMismatch, DimensionsInvalid,
        CertificateInvalid, CapturedAuthorityChanged
    };
    FBoundaryJob(ARunePhysicsTestRoom& Room, ARunePhysicsTestItem& Item,
        const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FWorkBudget& Work);
    bool Advance();
    bool Fail(EFailure Failure, EDetail DetailValue = EDetail::None);
    enum class EPhase : uint8
    {
        CaptureCredit, AllocateCredit, Clear, Coordinate, Owner, Provenance, Material,
        Neighbor, NeighborRead, PackedLow, PackedHigh, Summary, FinalCredit, Done
    };
    TWeakObjectPtr<ARunePhysicsTestRoom> Room;
    TWeakObjectPtr<ARunePhysicsTestItem> Item;
    TSharedRef<RuneRoomSparseVoxel::FBudget> Budget;
    FWorkBudget& Work;
    FPublished Candidate;
    RuneRoomSourcePreparation::FPublished CapturedCertificate;
    EState Status = EState::Building;
    EFailure Reason = EFailure::None;
    EDetail Detail = EDetail::None;
    uint8 CertificateFailureCode = 0;
    EPhase Phase = EPhase::CaptureCredit;
    uint32 Credit = 0, ClearCursor = 0;
    int32 Cursor = 0;
    FIntVector Cell = FIntVector::ZeroValue, Adjacent = FIntVector::ZeroValue;
    RuneRoomSparseVoxel::FCell OwnerCell;
    uint64 RootId = 0, VerifyFaces = 0, VerifyOccupied = 0;
    FIntVector VerifyMinimum = FIntVector(MAX_int32), VerifyMaximum = FIntVector(MIN_int32);
    uint8 Section = 0, Face = 0, Expected = 0;
    bool bNeighborInside = false, bPumping = false;
};
}
