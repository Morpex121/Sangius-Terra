#pragma once

#include "CoreMinimal.h"
#include "RuneRoomAescPolicy.h"
#include "RuneRoomSparseVoxel.h"

namespace RuneRoomSourcePreparation { class FPreparation; }
namespace RuneRoomVoxelSource
{
constexpr int32 MaxTriangles = 32768;
constexpr int32 MaxVertices = 98304;
constexpr int32 MaxBvhNodes = 65535;
constexpr int64 MaxTriangleTests = 64ll * 1024 * 1024;
constexpr int32 PumpUnits = 8192;
constexpr int32 MaxVoxelDimension = 128;

constexpr uint32 CanonicalLatticeVersion = 1;
constexpr int32 DeclaredSettingsWordCount = 38;
constexpr int32 CanonicalIdentityWordCount = 8;
constexpr int32 FinalSettingsWordCount = DeclaredSettingsWordCount + CanonicalIdentityWordCount;
constexpr uint64 CanonicalIdentityDomain = 0x43414e4f4e534931ull;
constexpr uint64 DeclaredGeometryCacheDomain = 0x4445434c43414331ull;

class FCanonicalLatticeSI
{
public:
    const FIntVector& Dimensions() const { return DimensionsValue; }
    uint32 Version() const { return CanonicalLatticeVersion; }
    uint32 OriginWord(int32 Axis) const { check(Axis >= 0 && Axis < 3); return OriginWords[Axis]; }
    uint32 SizeWord(int32 Axis) const { check(Axis >= 0 && Axis < 3); return SizeWords[Axis]; }
    FVector3d OriginMeters() const
    { return FVector3d(Decode(OriginWords[0]), Decode(OriginWords[1]), Decode(OriginWords[2])); }
    FVector3d CellSizeMeters() const
    { return FVector3d(Decode(SizeWords[0]), Decode(SizeWords[1]), Decode(SizeWords[2])); }
private:
    friend class FSourceJob;
    static double Decode(uint32 Word)
    { float Value; FMemory::Memcpy(&Value, &Word, sizeof(Value)); return double(Value); }
    FIntVector DimensionsValue = FIntVector::ZeroValue;
    uint32 OriginWords[3] = {};
    uint32 SizeWords[3] = {};
};

struct FInitialCell { FIntVector Coordinate; RuneRoomSparseVoxel::FCell Value; };

struct FSourceVertex { FVector3f Position = FVector3f::ZeroVector; };
struct FSourceTriangle { uint32 A; uint32 B; uint32 C; uint8 Material; uint16 PhysicalMaterial = 0; };
struct FMeshInput
{
    TArray<FSourceVertex> Vertices;
    TArray<FSourceTriangle> Triangles;
    FTransform3f LocalToWorld = FTransform3f::Identity;
    FString Units = TEXT("cm");
    bool bExplicitSectionMapping = false;
    uint16 SectionPhysical[256] = {};
    uint32 OriginalMaterialSlot[256] = {};
};
struct FVoxelSettings
{
    FVector3f CellSize = FVector3f(1.0f, 1.0f, 1.0f);
    FIntVector Dimensions = FIntVector::ZeroValue;
    uint8 DefaultMaterial = 0;
    FVector3f Origin = FVector3f::ZeroVector;
    double WeldToleranceMeters = 1.e-6;
    double MinimumAreaSquaredMeters4 = 1.e-24;
    double MinimumShellVolumeMeters3 = 1.e-15;
    int32 MaxProbeChain = 4096;
    int64 MaxPreparationUnits = 16ll * 1024 * 1024;
    uint32 Version = 3;
    uint64 SettingsSalt = 0;
    RuneRoomAescPolicy::FPolicy Policy;
};
struct FSourceIdentity
{
    uint64 MeshHash = 0;
    uint64 SourceHash = 0;
    uint32 LOD = 0;
    uint32 SettingsVersion = 0;
    uint64 TransformHash = 0;
    uint64 MaterialHash = 0;
    bool operator==(const FSourceIdentity& O) const;
};
struct FSupportSums
{
    double Volume = 0.0;
    FVector3d FirstMoment = FVector3d::ZeroVector;
    FVector3d BoundsMin = FVector3d::ZeroVector;
    FVector3d BoundsMax = FVector3d::ZeroVector;
    int64 OccupiedCells = 0;
    FVector3d CenterOfMass() const;
};
enum class EError : uint8 { None, WeldAmbiguity, CollisionPressure, WorkLimit, ZeroVolume, GeometryPending, MaterialAmbiguity, Accuracy, InvalidState, NonFinite, Degenerate, Oversize, InvalidIndex, InvalidUnits, InvalidTransform, OpenShell, NonManifold, ReversedEdge, SelfIntersection, AmbiguousParity, Capacity, Cancelled, Budget, Fault };
enum class EStage : uint8 { Empty, PreparingVertices, PreparingTriangles, PreparingSettingsHash, InitializingTopology, Welding, PreparingWeldedTriangles, InsertingEdges, AuditingEdges, DiscoveringShells, AuditingShells, TopologyReady, BvhReady, CertifyingIntersections, IntersectionCertified, CertifyingContainment, ContainmentCertified, MarkingSurface, SurfaceMarked, SurfaceFailed, ClassifyingCenters, MembershipCertified, MembershipFailed, MembershipCancelled, ClassifyingEmptyComponents, FloodCertified, FloodFailed, FloodCancelled, PublishingCertified, CopyingClassified, Validating, BuildingBvh, Rasterizing, Flooding, Summarizing, Ready, Failed, Cancelled, SelectingCanonicalLattice };
struct FWorkCounters
{
    int64 PumpUnits = 0;
    int64 TotalUnits = 0;
    int64 TriangleTests = 0;
    int64 IntersectionCandidates = 0;
    int64 IntersectionWork = 0;
    int64 CertifiedPairFilters = 0;
    int64 PairFilterFallbacks = 0;
    int64 PairFilterWork = 0;
    int64 PairVMWork = 0;
    int64 PairVMExactWork = 0;
    int64 Shared1Pairs = 0;
    int64 Shared1Accepts = 0;
    int64 Shared1Fallbacks = 0;
    int64 Shared1AggregationElisions = 0;
    int64 Shared1FilterWork = 0;
    int64 Shared1VMWork = 0;
    int64 ContainmentWork = 0;
    int64 ContainmentTriangleTests = 0;
    int64 FloodVisits = 0;
    int64 FloodWork = 0;
    int64 FloodEnqueues = 0;
    int64 FloodNeighbors = 0;
    int64 BvhNodes = 0;
    int64 SurfaceMarks = 0;
    int64 SurfaceWork = 0;
    int64 SurfaceCandidates = 0;
    int64 SurfaceZeroAxisSkips = 0;
    int64 SurfaceCoordinateAxisSkips = 0;
    int64 MembershipWork = 0;
#if WITH_DEV_AUTOMATION_TESTS
    int64 MembershipCursorWorkForTest = 0;
#endif
    int64 MembershipTriangleTests = 0;
    int64 MembershipEarlyRejections = 0;
    int64 MembershipProjectionSkips = 0;
    int64 MembershipNodeVisits = 0;
    int64 MembershipLeafAttempts = 0;
};
struct FShellAudit
{
    int32 FirstTriangle;
    int32 TriangleCount;
    double SignedVolumeMeters3;
    FVector3d FirstMomentMeters4;
    uint64 MaterialHash;
    bool bNegativeOrientation;
    bool bCavityCandidate;
    bool bContainmentVerified;
    FVector3d CenterOfMass() const { return FirstMomentMeters4 / SignedVolumeMeters3; }
};
struct FTopologyAudit
{
    int32 WeldedVertices = 0;
    int32 ShellCount = 0;
    double SignedVolumeMeters3 = 0;
    FVector3d FirstMomentMeters4 = FVector3d::ZeroVector;
    FVector3d BoundsMinMeters = FVector3d::ZeroVector;
    FVector3d BoundsMaxMeters = FVector3d::ZeroVector;
    bool bClosedOriented = false;
    bool bGeometryIntersectionVerified = false;
};
/** Certificate over prepared canonical binary32 meter geometry, not input-coordinate exactness.
 * Shell index/triangle/material/transform identity remain owned by the unchanged source job.
 * Legacy FShellAudit cavity/containment booleans remain topology-only candidates. */
struct FShellContainment
{
    int32 ParentShell = INDEX_NONE;
    int32 Depth = 0;
    // Exact sum of n dot (R-A): opposite sign to the signed volume.
    int32 ExactOrientationSign = 0;
    bool bCavity = false;
};
struct FContainmentCertificate
{
    FSourceIdentity Identity;
    int32 ShellCount = 0;
    uint32 Version = 1;
    bool bVerified = false;
};

/** Exact closed triangle-cell surface evidence, NEVER occupancy; may conservatively block the certified empty flood.
 * Every reference indexes immutable PreparedTriangles/ShellAssignments; no guessed IDs.
 * References retain only exact closed-cell contacts after complete 13-axis dyadic SAT.
 * Surface contact does not classify either side; no center-membership or solid-fill inference. */
struct FSurfaceCell
{
    // Trivial storage: initialized ONE cell per ClearChunk record, never constructor-filled.
    int32 FirstReference;
    int32 Shell;
    uint8 Material;
    bool bMixedShell;
    bool bMixedMaterial;
    bool bNeedsExactRefinement;
};
struct FSurfaceReference { int32 Triangle = INDEX_NONE; int32 Next = INDEX_NONE; };
struct FSurfaceCertificate
{
    FSourceIdentity Identity;
    int32 CandidateCells = 0;
    int32 References = 0;
    bool bConservativeComplete = false;
    bool bExactOverlapVerified = false; // Published only after exhaustive exact refinement.
};

/** Point membership only, not voxel occupancy. Boundary is neither solid nor cavity.
 * BoundaryTriangle is an arbitrary EVIDENCE witness, never a material owner; all true
 * closed-cell contacts remain in SurfaceReferences. Material attribution is unresolved.
 * DeepestShell at Boundary means the incident shell, not a perturbed-side region. */
enum class ECenterRegion : uint8 { Unresolved, Exterior, Solid, Cavity, Boundary };
struct FCellMembership
{
    ECenterRegion Region;
    int32 DeepestShell;
    int32 BoundaryShell;
    int32 BoundaryTriangle;
    int32 Depth;
    int32 BoundaryReferences;
    bool bMaterialUnresolved;
};
struct FMembershipCertificate
{
    FSourceIdentity Identity;
    int32 Cells = 0;
    uint32 Version = 1;
    bool bVerified = false;
};

/** Whole closed-cell region only where exact complete surface evidence has NO contact.
 * Surface/Boundary/mixed cells remain unresolved, never occupied by this checkpoint.
 * ExteriorPocket is exact geometric exterior, NOT boundary-reachable raster exterior.
 * Cavity is empty; SolidRegion is geometric solid without material/occupancy publication.
 * Component IDs use deterministic linear seed order and six face-neighbors only. */
enum class EFloodRegion : uint8 { Unresolved, SolidRegion, ExteriorReachable, ExteriorPocket, Cavity };
struct FFloodCell { int32 Component; EFloodRegion Region; };
struct FFloodCertificate
{
    FSourceIdentity Identity;
    int32 Cells = 0, Components = 0, ExteriorComponents = 0, CavityComponents = 0;
    int32 ExteriorPockets = 0, UnresolvedCells = 0, QueueHighWater = 0;
    uint32 Version = 1;
    bool bVerified = false;
};

struct FAccuracyAudit
{
    double ReferenceVolumeMeters3 = 0;
    FVector3d ReferenceFirstMomentMeters4 = FVector3d::ZeroVector;
    double RelativeVolumeError = 0;
    double CenterDiscrepancyMeters = 0;
    bool bVerified = false;
};

struct FResult { EError Error = EError::None; FString Detail; };

/** Synchronous diagnostic-only exact predicate, NEVER used by the production pump.
 * Native stack usage is unmeasured; no reservation is claimed to cap compiler stack.
 * Empty contact is required except for the shared canonical vertex/edge of same-shell triangles.
 * All finite binary32 coordinates are supported (common scale 2^-149, 1536-bit signed magnitude).
 * IDs describe the canonical mesh; no tolerance or original-coordinate exactness is claimed. */
FResult ExactTriangleContact(const FSourceTriangle& A, const FSourceTriangle& B,
    const TArray<FVector3f>& CanonicalVertices, bool bSameShell);

enum class EExactOp : uint8 { Decode, Copy, Add, Subtract, Multiply, Unit };
enum class EExactPhase : uint8 { Empty, Initialize, Idle, Setup, Clear, Decode, Copy, Compare, Add, Subtract, Multiply, RowCarry, Normalize, LowScan, LowBits, Compact, CompactTop, Publish, Complete, Failed };

/** Exact canonical dyadic microcursor: sign * odd magnitude * 2^Exponent; zero has length/sign/exponent zero.
 * Digits outside live length are unreadable stale storage; every new live digit is cleared/written before use.
 * Nonalias output; fixed 96-limb fallback; explicit exponent/capacity failure, never truncation.
 * Fixed-capacity, nonrecursive integer microcursor. Production owns this object on the heap.
 * Pump counts one limb/bit/control record; no whole-number helpers execute inside a record.
 * Runtime slots are bounded by MaxSlots; cached signs/lengths are initialized by counted records. */
class FExactCursor
{
public:
    static constexpr int32 Limbs = 96;
    static constexpr int32 Slots = 8;
    static constexpr int32 MaxSlots = 8192;
    static constexpr int32 StorageLimbs = Limbs * Slots;
    static constexpr int32 MaxExponent = 8192;
    static constexpr int64 MaxOperationWork = 10000;
    FExactCursor() {}
    ~FExactCursor() { Cancel(); }
    FExactCursor(const FExactCursor&) = delete;
    FExactCursor& operator=(const FExactCursor&) = delete;
    FResult Begin(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, int32 SlotCount = Slots);
    FResult Start(EExactOp Op, int32 Destination, int32 Left = 0, int32 Right = 1, float Value = 0);
    FResult Pump(int32 MaxWork, int32& Used);
    void Cancel();
    bool IsInitialized() const { return Phase == EExactPhase::Idle || Phase == EExactPhase::Complete; }
    bool IsComplete() const { return Phase == EExactPhase::Complete; }
    EExactPhase State() const { return Phase; }
    int64 Work() const { return TotalWork; }
    uint64 OwnedBytes() const { return Data.GetAllocatedSize(); }
    uint16 Digit(int32 Slot, int32 Limb) const;
    int32 Exponent(int32 Slot) const { return Sign(Slot) ? Exponents[Slot] : 0; }
    int32 Length(int32 Slot) const { return Sign(Slot) ? Lengths[Slot] : 0; }
    bool Negative(int32 Slot) const { return Data.Num() == RuntimeSlots * Limbs && Phase != EExactPhase::Initialize && Slot >= 0 && Slot < RuntimeSlots && Signs[Slot] != 0; }
    int32 Sign(int32 Slot) const { return Data.Num() == RuntimeSlots * Limbs && Phase != EExactPhase::Initialize && Slot >= 0 && Slot < RuntimeSlots && Lengths[Slot] ? (Signs[Slot] ? -1 : 1) : 0; }
    void SetWorkLimit(int64 Limit) { WorkLimit = Limit; }
    void InjectFaultAfter(int64 Records) { FaultAfter = Records; }
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FAescPolicyTestAccess;
#endif
private:
    FResult Fault(EError Error, const TCHAR* Detail);
    TArray<uint16> Data;
    RuneRoomSparseVoxel::FReservation Charge;
    uint8 Signs[MaxSlots];
    uint8 Lengths[MaxSlots];
    int32 Exponents[MaxSlots];
    uint16 AlignedDigit(int32 Slot, int32 Limb, int32 Offset) const;
    int32 ResultExponent = 0, ShiftA = 0, ShiftB = 0, Extent = 0, LowZeros = 0, LowBits = 0;
    int32 RuntimeSlots = Slots, LengthA = 0, LengthB = 0, ResultLength = 0;
    EExactPhase Phase = EExactPhase::Empty;
    EExactOp Operation = EExactOp::Decode;
    FResult Failure;
    int32 D = 0, A = 0, B = 1, I = 0, J = 0, Comparison = 0;
    uint32 Carry = 0, Word = 0, Mantissa = 0;
    bool SignA = false, SignB = false, ResultSign = false;
    int64 TotalWork = 0, WorkLimit = MaxTriangleTests, FaultAfter = -1;
};

struct FBvhNode
{
    FBox3f Bounds = FBox3f(EForceInit::ForceInit);
    int32 First = 0; int32 Count = 0; int32 Left = INDEX_NONE; int32 Right = INDEX_NONE;
};
struct FQueryCandidate { int32 Triangle = INDEX_NONE; int32 OtherTriangle = INDEX_NONE; };

enum class EIntersectionDiagnosticStatus : uint8
{
    NoArtifact, Admitting, Running, Sealed, Detached, Done, Abandoned,
    Busy, InvalidArgument, WrongThread
};
class FDiagnosticVmAdmission;
class FIntersectionDiagnosticHandle
{
public:
    static constexpr uint32 WireBytes = 328832;
    static constexpr uint32 ReservationBytes = 393216;
    static constexpr uint32 AdmissionUnits = 370349;
    FIntersectionDiagnosticHandle() = default;
    ~FIntersectionDiagnosticHandle();
    FIntersectionDiagnosticHandle(FIntersectionDiagnosticHandle&& Other);
    FIntersectionDiagnosticHandle& operator=(FIntersectionDiagnosticHandle&& Other);
    FIntersectionDiagnosticHandle(const FIntersectionDiagnosticHandle&) = delete;
    FIntersectionDiagnosticHandle& operator=(const FIntersectionDiagnosticHandle&) = delete;
    bool IsEmpty() const { return Storage == nullptr; }
    EIntersectionDiagnosticStatus Status() const;
    uint64 Generation() const;
    EIntersectionDiagnosticStatus Drain(uint8* CallerBytes, uint32 Capacity, uint32& Written);
    EIntersectionDiagnosticStatus Discard();
    static uint32 NativeStorageBytes();
#if WITH_DEV_AUTOMATION_TESTS
    // Controlled owner fixture only: does not exercise or bypass production admission.
    static constexpr uint32 VmReservationBytesForTest = 393216;
    static constexpr uint32 VmAdmissionUnitsForTest = 370349;
    static bool CreateDetachedForTest(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
        uint64 Generation, FIntersectionDiagnosticHandle& EmptyOut);
    uint32 CursorForTest() const;
    uint32 TokensForTest() const;
    uint64 SlabAllocationForTest() const;
    uint64 OwnerAllocationForTest() const;
#endif
private:
    friend class FSourceJob;
    friend class RuneRoomSourcePreparation::FPreparation;
    bool DetachSealed(uint64 ExpectedGeneration);
    friend class FDiagnosticVmAdmission;
    struct FStorage;
    static void TeardownVmForTest(FStorage* Placed, void* PendingBase, uint64 PendingExtent,
        RuneRoomSparseVoxel::FReservation* PendingCharge, uint32& SourceTokens,
        uint32 Thread, uint64 Generation, bool FailRelease, FIntersectionDiagnosticHandle& Target);
    FStorage* Storage = nullptr;
    // Immutable terminal identity survives the final drain/discard; no storage or charge retained.
    uint64 EmptyGeneration = 0;
    EIntersectionDiagnosticStatus EmptyStatus = EIntersectionDiagnosticStatus::NoArtifact;
};
static_assert(sizeof(FIntersectionDiagnosticHandle) <= 256, "diagnostic handle size bound");

#if WITH_DEV_AUTOMATION_TESTS
// Caller-owned evidence, scoped to the current test thread. Never production storage.
struct FDiagnosticVmEvidence
{
    uint32 ReserveCalls = 0, CommitCalls = 0, FreeCalls = 0, TeardownSpent = 0;
    uint64 ReleasedBase = 0, ReleasedExtent = 0;
    bool bFreeBeforeChargeRelease = false;
};
class FDiagnosticVmEvidenceScope
{
public:
    explicit FDiagnosticVmEvidenceScope(FDiagnosticVmEvidence& Evidence);
    ~FDiagnosticVmEvidenceScope();
    FDiagnosticVmEvidenceScope(const FDiagnosticVmEvidenceScope&) = delete;
    FDiagnosticVmEvidenceScope& operator=(const FDiagnosticVmEvidenceScope&) = delete;
private:
    FDiagnosticVmEvidence* Previous = nullptr;
    uint32 Thread = 0;
};
#endif
// Raw VM admission state, stored inline in the production source job.
class FDiagnosticVmAdmission
{
public:
    ~FDiagnosticVmAdmission();
    FDiagnosticVmAdmission() = default;
    FDiagnosticVmAdmission(const FDiagnosticVmAdmission&) = delete;
    FDiagnosticVmAdmission& operator=(const FDiagnosticVmAdmission&) = delete;
    bool Begin(const TSharedRef<RuneRoomSparseVoxel::FBudget>& InBudget, uint64 Generation);
#if WITH_DEV_AUTOMATION_TESTS
    bool Pump(int32 MaxRecords = 1, int64 FaultBeforeRecord = -1);
#endif
    void Cancel();
    bool Take(FIntersectionDiagnosticHandle& EmptyOut);
    bool IsReady() const { return bReady; }
    bool IsRefused() const { return bRefused; }
    uint32 Records() const { return Paid; }
    uint32 LastPumpRecords() const { return LastPump; }
    uint32 TeardownCredits() const;
#if WITH_DEV_AUTOMATION_TESTS
    uint64 BaseForTest() const;
    uint64 GenerationForTest() const { return Owner.Generation(); }
    bool InspectCommittedLayoutForTest() const;
    // Injected direct-API outcomes test failure branches, not real OS OOM behavior.
    void InjectFailures(bool Reserve, bool Commit, bool Release)
    { bFailReserve = Reserve; bFailCommit = Commit; bFailRelease = Release; }
    void InjectUnsupportedProfile() { bUnsupportedProfile = true; }
#endif
private:
    friend class FSourceJob;
    TSharedPtr<RuneRoomSparseVoxel::FBudget> Budget;
    RuneRoomSparseVoxel::FReservation Charge;
    FIntersectionDiagnosticHandle Owner;
    void* Base = nullptr;
    void* CommitResult = nullptr;
    void* Placement = nullptr;
    FIntersectionDiagnosticHandle::FStorage* Placed = nullptr;
    uint64 G = 0, P = 0, Rounded = 0, Offset = 0, End = 0, Extent = 0, Attempt = 0;
    uint32 Thread = 0, Paid = 0, LastPump = 0, Credits = 0;
    bool bActive = false, bReady = false, bRefused = false;
    bool bFailReserve = false, bFailCommit = false, bFailRelease = false, bUnsupportedProfile = false;
    // Persistent fixed SYSTEM_INFO storage; included in the charged production Job size.
    alignas(8) uint8 SystemInfoBytes[64];
    bool Execute(uint32 Record);
};
#if WITH_DEV_AUTOMATION_TESTS
using FDiagnosticVmExperiment = FDiagnosticVmAdmission;
#endif

enum class EDiagnosticAdmission : uint8 { None, Admitting, Ready, Refused };
enum class EDiagnosticLedger : uint8 { None, Direct, Wrapper };
enum class EDiagnosticBindingStatus : uint8
{
    Unresolved, InvalidWireIdentity, MissingProducerDigest, MissingEnumManifest,
    EnumManifestProducerMismatch, SuppliedUnverified
};
// Value-only freeze input. Structural validity is NOT trusted harness authentication.
// EnumManifestSha256 identifies the external full mapping; it does not embed or verify it.
class FIntersectionDiagnosticBinding
{
public:
    FIntersectionDiagnosticBinding() = default;
    FIntersectionDiagnosticBinding(uint64 InMagic, uint32 InVersion, uint32 InWireBytes,
        const uint8 (&InProducerSha256)[32], const uint8 (&InEnumManifestSha256)[32],
        const uint8 (&InEnumManifestProducerSha256)[32]);
    EDiagnosticBindingStatus Status() const;
    uint8 ProducerDigestByte(uint32 Index) const { return Index < 32 ? ProducerSha256[Index] : 0; }
    uint8 EnumManifestDigestByte(uint32 Index) const { return Index < 32 ? EnumManifestSha256[Index] : 0; }
    static const TCHAR* StatusReason(EDiagnosticBindingStatus Status);
private:
    uint64 Magic = 0;
    uint32 Version = 0, WireByteCount = 0;
    uint8 ProducerSha256[32] = {};
    uint8 EnumManifestSha256[32] = {};
    uint8 EnumManifestProducerSha256[32] = {};
    bool bSupplied = false;
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FDiagnosticFrozenRunFixture;
    bool bFrozenFixtureValidated = false;
    uint32 FrozenFixtureThread = 0;
#endif
public:
    bool IsFrozenFixtureValidated() const;
};
struct FIntersectionDiagnosticRequest
{
    uint64 Generation = 0;
    EDiagnosticLedger Ledger = EDiagnosticLedger::None;
    FIntersectionDiagnosticBinding Binding;
};

// Native logical allocation guard, acquired by the allocation owner BEFORE construction.
// Not an OS/RSS promise. Legacy unguarded stack utilities remain outside this coverage.
#if WITH_DEV_AUTOMATION_TESTS
enum class ENativeLifetimeEvent : uint8 { Reserve, ConstructJob, DestroyJob, DeleteJob, ConstructPreparation, DestroyPreparation, DeletePreparation, Release };
struct FNativeLifetimeRecord { ENativeLifetimeEvent Event; uint64 Bytes, Used; const void* Object; };
struct FNativeLifetimeEvidence { FNativeLifetimeRecord Records[256]; uint32 Count=0; };
class FNativeLifetimeScope
{
public:
    explicit FNativeLifetimeScope(FNativeLifetimeEvidence& Evidence);
    ~FNativeLifetimeScope();
    FNativeLifetimeScope(const FNativeLifetimeScope&)=delete;
    FNativeLifetimeScope& operator=(const FNativeLifetimeScope&)=delete;
    static void Record(ENativeLifetimeEvent Event, uint64 Bytes, uint64 Used, const void* Object);
private:
    FNativeLifetimeEvidence* Previous;
    uint32 Thread;
};
#endif
class FNativeObjectGuard
{
public:
    FNativeObjectGuard() = default;
    ~FNativeObjectGuard() { Reset(); }
    FNativeObjectGuard(const FNativeObjectGuard&) = delete;
    FNativeObjectGuard& operator=(const FNativeObjectGuard&) = delete;
    FNativeObjectGuard(FNativeObjectGuard&& Other);
    FNativeObjectGuard& operator=(FNativeObjectGuard&& Other);
    bool Reserve(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, uint64 ObjectBytes);
    bool Matches(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, uint64 ObjectBytes) const;
    bool Bind(const void* Object, uint64 ObjectBytes);
    bool MatchesObject(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, uint64 ObjectBytes, const void* Object) const;
    bool CanAdmit(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, uint64 ObjectBytes) const
    { return Epoch < MAX_uint64-1 && !BoundObject && Matches(Budget,ObjectBytes); }
    uint64 AdmissionIdentity() const { return Epoch; }
    uint64 Bytes() const { return Charge.GetBytes(); }
    void Reset();
private:
    RuneRoomSparseVoxel::FReservation Charge;
    const RuneRoomSparseVoxel::FBudget* Identity = nullptr;
    uint64 NativeBytes = 0;
    const void* BoundObject = nullptr;
    uint64 Epoch = 0;
};
class FSourceJob
{
public:
    FSourceJob() = default; // Legacy non-diagnostic utility path; no lifetime claim.
    static TUniquePtr<FSourceJob> CreateGuarded(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
        FNativeObjectGuard& Guard);
    bool HasNativeGuard(const TSharedRef<RuneRoomSparseVoxel::FBudget>& InBudget) const
    { return bNativeBound && NativeGuard && NativeAdmission == NativeGuard->AdmissionIdentity() &&
        NativeGuard->MatchesObject(InBudget,sizeof(FSourceJob),this); }
    uint64 NativeGuardBytes() const { return NativeGuard ? NativeGuard->Bytes() : 0; }
    bool RequestIntersectionDiagnostic(const FIntersectionDiagnosticRequest& Request);
    // One already-paid wrapper operation: consumed by arming/debit, otherwise expires at Pump return.
    bool GrantDiagnosticWrapperAllowance(int64 AlreadyPaidPreparationWork, const TCHAR** Refusal = nullptr);
    EDiagnosticAdmission DiagnosticAdmission() const { return DiagnosticAdmissionState; }
    uint32 DiagnosticAdmissionRecords() const { return DiagnosticVm.Records(); }
    int64 DiagnosticPaidWork() const { return DiagnosticWork; }
    uint64 DiagnosticRetainedBytes() const;
    uint64 DiagnosticGeneration() const { return DiagnosticRequest.Generation; }
    const FIntersectionDiagnosticBinding& DiagnosticBinding() const { return CapturedDiagnosticBinding; }
    EDiagnosticBindingStatus DiagnosticBindingStatus() const { return CapturedDiagnosticBinding.Status(); }
    bool TakeIntersectionDiagnostic(FIntersectionDiagnosticHandle& EmptyOut);
    bool DiscardIntersectionDiagnostic();
    bool HasIntersectionDiagnostic() const;
    void SealIntersectionDiagnostic(uint64 Outcome, uint64 Origin);
    static uint32 DiagnosticPendingBytes();
#if WITH_DEV_AUTOMATION_TESTS
    uint64 DiagnosticWorkingChargeForTest() const { return WorkingCharge.GetBytes(); }
    static FString FrozenRunEnumMappingForTest();
    bool DiagnosticCommittedLayoutForTest() const { return DiagnosticCommittedLayout(); }
    static uint32 DiagnosticNativeJobBytesForTest() { return sizeof(FSourceJob); }
    void DiagnosticInjectFailuresForTest(bool Reserve, bool Commit, bool Release)
    { DiagnosticVm.InjectFailures(Reserve,Commit,Release); }
    void DiagnosticInjectUnsupportedProfileForTest() { DiagnosticVm.InjectUnsupportedProfile(); }
#endif

    ~FSourceJob();
    FSourceJob(const FSourceJob&) = delete;
    FSourceJob& operator=(const FSourceJob&) = delete;
    FResult Begin(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, const FMeshInput& Input,
        const FVoxelSettings& Settings, uint32 LOD, FSourceJob*& OutOwner);
    FResult BeginClassified(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
        const FVoxelSettings& Settings, uint64 SourceId, const TArray<FInitialCell>& Cells);
    FResult Pump(int32 MaxUnits = PumpUnits);
    /** Explicit topology-to-BVH transition; never certifies geometry or publishes voxels. */
    FResult BeginGeometryPreparation(int64 MaxWork = 64ll * 1024 * 1024, int32 NodeLimit = MaxBvhNodes);
    bool IsBvhReady() const { return Stage == EStage::BvhReady; }
    /** Exhaustive exact contact certification relative to prepared, welded binary32 meter coordinates.
     * IntersectionCertified is NOT containment, classification or voxel readiness.
     * A fixed nonrecursive contact program schedules all integer operations through the limb cursor.
     * Certification occurs only after successful exhaustive query and contact program completion.
     * Query errors, missing cursors, work ceilings and cancellation never certify geometry. */
    FResult BeginIntersectionCertification(int64 MaxWork = MaxTriangleTests, int64 QueryWork = MaxTriangleTests);
    bool IsIntersectionCertified() const { return Stage == EStage::IntersectionCertified; }
    /** Requires exhaustive IntersectionCertified. Explicitly NOT voxel readiness.
     * Exact counted orientation and symbolically perturbed X-ray parity; actual boundary rejects.
     * Certificate views publish only at the single terminal state; no source/provenance writes. */
    FResult BeginContainmentCertification(int64 MaxWork = MaxTriangleTests);
    bool IsContainmentCertified() const { return ContainmentValue.bVerified; }
    const FContainmentCertificate& Containment() const { return ContainmentValue; }
    const TArray<FShellContainment>* CertifiedShells() const
    { return IsContainmentCertified() ? &ContainmentShells : nullptr; }
    /** Requires both certificates; does not publish/modify Output or support sums. */
    FResult BeginSurfaceMarking(int64 MaxWork = MaxTriangleTests, int32 ReferenceLimit = RuneRoomSparseVoxel::MaxCells);
    bool IsSurfaceMarked() const { return SurfaceValue.bExactOverlapVerified && SurfaceValue.bConservativeComplete; }
    const FSurfaceCertificate& SurfaceEvidence() const { return SurfaceValue; }
    const FSurfaceCell* SurfaceCell(const FIntVector& Cell) const;
    const TArray<FSurfaceReference>* SurfaceReferences() const { return IsSurfaceMarked() ? &SurfaceRefs : nullptr; }
    /** Exact O+(i+1/2)*h on canonical meter lattice; closed boundary is explicit.
     * Counted exact BVH slab union retains closed boundary or common symbolic +X crossing candidates.
     * Fixed depth12/stack13; unchanged exact predicate, common perturbation and deepest certified shell.
     * Does not resolve material, flood exterior, audit volume/COM or publish a snapshot. */
    FResult BeginCellMembership();
    FResult BeginCellMembership(int64 MaxWork);
    bool IsMembershipCertified() const { return MembershipValue.bVerified; }
    const FMembershipCertificate& MembershipEvidence() const { return MembershipValue; }
    const FCellMembership* CellMembership(const FIntVector& Cell) const;
    /** Requires exact complete unclipped surface, membership and laminar shell certificates.
     * Borrowed views remain owner-bound; no snapshot/Builder/material/support publication. */
    FResult BeginEmptyComponentFlood(int64 MaxWork = MaxTriangleTests);
    bool IsFloodCertified() const { return FloodValue.bVerified; }
    const FFloodCertificate& FloodEvidence() const { return FloodValue; }
    const FFloodCell* FloodCell(const FIntVector& Cell) const;
    /** Explicit center-sample policy: positive shell boundary included, cavity boundary excluded.
     * Uniform certified solid shells own their interior; mixed-shell/material contacts reject.
     * Requires the complete certificate chain. Output changes only after mass/accuracy audit.
     * Surface section IDs alone do not define volumetric material interfaces: ambiguity rejects. */
    FResult BeginCertifiedPublication(int64 MaxWork = MaxTriangleTests);
    const FAccuracyAudit& AccuracyAudit() const { return AccuracyValue; }
    void InjectPublicationFaultAfter(int64 Records) { PublicationFaultAfter = Records; }
    void InjectFloodFaultAfter(int64 Records) { FloodFaultAfter = Records; }
    void InjectMembershipFaultAfter(int64 Records) { MembershipFaultAfter = Records; }
    void InjectSurfaceFaultAfter(int64 Records) { SurfaceFaultAfter = Records; }
    void InjectContainmentFaultAfter(int64 Records) { ContainmentFaultAfter = Records; }
    void InjectIntersectionFaultAfter(int64 Records) { IntersectionFaultAfter = Records; }
    bool IsContactPreterminal() const { return Query && Query->Done && !bIntersectionCandidatePending && ContactState == EContactState::Completed; }
    int32 ContactProgramCounter() const { return ContactPC; }
#if WITH_DEV_AUTOMATION_TESTS
    void ForcePairVMForTest() { bForcePairVM = true; }
    void ExhaustiveSurfaceBoundsForTest() { bExhaustiveSurfaceBounds = true; }
    void MembershipCursorStageWorkForTest(int64 (&Out)[5]) const
    { FMemory::Memcpy(Out,MembershipCursorStageWork,sizeof(MembershipCursorStageWork)); }
    int64 MembershipCursorTotalWorkForTest() const { return CountersValue.MembershipCursorWorkForTest; }
#endif
    bool IsContactRefining() const { return ContactState == EContactState::Refining; }
    EExactPhase IntersectionArithmeticState() const { return IntersectionCursor ? IntersectionCursor->State() : EExactPhase::Empty; }
    FQueryCandidate IntersectionDiagnostic() const { return IntersectionPair; }
    uint64 IntersectionOwnedBytes() const { return IntersectionCursor ? sizeof(FExactCursor) + IntersectionCursor->OwnedBytes() : 0; }
    /** Immutable borrowed view: valid only through this owner until Cancel/replacement/destruction.
     * Callers may not retain pointers across those boundaries or move the owner to another thread.
     * The single bounded query cursor is job-owned; every primitive ID indexes PreparedTriangles,
     * preserving input triangle order/material and ShellAssignments. No query owns external pointers. */
    const TArray<FBvhNode>& BvhNodes() const { return Nodes; }
    const TArray<int32>& BvhOrder() const { return TriangleOrder; }
    FResult BeginAabbQuery(const FBox3f& Bounds, int64 MaxWork = MaxTriangleTests);
    FResult BeginRayQuery(const FVector3d& Origin, const FVector3d& Direction, int64 MaxWork = MaxTriangleTests);
    FResult BeginNodePairQuery(int64 MaxWork = MaxTriangleTests);
    /** Used counts node visits, rejected visits, primitive candidate attempts and termination.
     * Returns at most one candidate; this is a conservative broad phase, not a hit certificate.
     * Pair candidates use original triangle index A<B, excluding self and duplicate output.
     * Query failures discard cursor only; job geometry and any previous voxel output stay intact. */
    FResult PumpQuery(int32 MaxWork, int32& Used, FQueryCandidate& Candidate, bool& HasCandidate);
    bool IsQueryDone() const;
    void CancelQuery();
    void Cancel();
    bool IsTopologyReady() const { return Stage == EStage::TopologyReady; }
    const FTopologyAudit& Topology() const { return TopologyValue; }
    const TArray<FShellAudit>& Shells() const { return ShellAudits; }
    const TArray<int32>& WeldMap() const { return VertexWeld; }
    const TArray<FVector3f>& PreparedVerticesMeters() const { return WorldVertices; }
    const TArray<FSourceTriangle>& PreparedTriangles() const { return WorkTriangles; }
    const TArray<int32>& ShellAssignments() const { return TriangleShell; }
    bool IsDone() const { return Stage == EStage::Ready; }
    bool IsFailed() const { return Stage == EStage::FloodFailed || Stage == EStage::FloodCancelled || Stage == EStage::Failed || Stage == EStage::SurfaceFailed || Stage == EStage::MembershipFailed || Stage == EStage::MembershipCancelled || Stage == EStage::Cancelled; }
    EStage State() const { return Stage; }
    const FResult& Error() const { return Failure; }
    const FWorkCounters& Counters() const { return CountersValue; }
    FString ProgressDiagnostic() const;
    const FSourceIdentity& Identity() const { return IdentityValue; }
    const FSupportSums& Support() const { return SupportValue; }
    RuneRoomSparseVoxel::FSource Snapshot() const { return Output; }
    static uint64 HashInput(const FMeshInput& Input);
    /** Declared-input geometry-cache key only; not the final selected-lattice source identity. */
    static uint64 HashSettings(const FVoxelSettings& Settings, const FTransform3f& Transform, uint32 LOD);
    /** Successful snapshot value only; this value alone grants no publication authority. */
    const FCanonicalLatticeSI* CanonicalLatticeSI() const
    { return Stage == EStage::Ready && bCanonicalPublished ? &CanonicalValue : nullptr; }
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FBvhMonotoneTestAccess;
    friend struct FContactSchedulerTestAccess;
    friend struct FMembershipBvhTestAccess;
    friend struct FFloodTestAccess;
    friend struct FSourceMemoryTestAccess;
    friend struct FPublicationTestAccess;
    friend struct FAescPolicyTestAccess;
#endif
private:
    FIntersectionDiagnosticRequest DiagnosticRequest;
    FIntersectionDiagnosticBinding CapturedDiagnosticBinding;
    FDiagnosticVmAdmission DiagnosticVm;
    FIntersectionDiagnosticHandle DiagnosticOwner;
    EDiagnosticAdmission DiagnosticAdmissionState = EDiagnosticAdmission::None;
    int64 DiagnosticWork = 0, DiagnosticPreparationWork = 0;
    int64 DiagnosticRequestedLimit = 0, DiagnosticRequestedQueryLimit = 0;
    uint64 DiagnosticLastGeneration = 0;
    uint8 DiagnosticSemanticSetup = 0;
    // Opt-in producer observations, updated only by already charged semantic records.
    struct FDiagnosticProducerCounters
    {
        uint64 CandidateEntries = 0, AabbRejected = 0;
        uint64 Shared[3] = {};
        uint64 DuplicateRejects = 0, InvalidIndexRejects = 0;
        uint64 Shared1NaturalEntries = 0, Shared1ForcedEntries = 0;
        uint64 Shared1NonfiniteEntries = 0, PairTerminalsCommitted = 0;
        // One candidate/pair only; identity survives semantic workspace release.
        FQueryCandidate Pair;
        uint64 CandidateOrdinal = 0;
        bool bScanPending = false, bActivePair = false, bPairTerminal = false;
        bool bShared1Nonfinite = false, bFailureContext = false;
        int32 SavedContactState = 0, SavedContactPC = 0, SavedExactPhase = -1;
        int32 SavedSharedCount = 0, SavedSharedScan = 0;
        int32 SavedFilterStep = 0, SavedFilterPC = -1;
        EError SavedError = EError::None;
        bool bOverflow = false;
        // Fixed, sizeof(Job)-charged pending transaction. Wire row stays nonauthoritative
        // during publication; count is the final physical row store.
        uint64 FilterStart = 0, VMStart = 0, ExactStart = 0, DiagnosticStart = 0;
        uint64 PairFilter = 0, PairVM = 0, PairExact = 0, PairDiagnostic = 0;
        uint64 Key = 0, Row[10] = {};
        uint64 OccupiedRows = 0, OverflowPairs = 0, OverflowFilter = 0;
        uint64 OverflowVM = 0, OverflowDiagnostic = 0;
        uint32 RowIndex = 4096, ProbeStart = 0, Probes = 0, Field = 0;
        // 0 idle, 1 count probe, 2 key probe, 3 row read, 4 stage,
        // 5 publish, 6 summaries, 7 capacity overflow summaries,
        // 8 terminal capture, 9 normal-success, 10 eligible local capture,
        // 11 interval observation, 12 bounded exact producer probe, 13 exact sign.
        uint8 Continuation = 0, CommitState = 0, Disposition = 0;
        uint64 Outcome = 255, TerminalPC = ~uint64(0);
        EError TerminalError = EError::None;
        bool bNewRow = false;
        // Actual successful NormalAxis operations wait for a paid diagnostic record.
        // Pending identity survives a debit failure; no replay of the semantic opcode.
        uint64 NormalSuccessCount = 0;
        uint8 NormalSuccessMask = 0;
        int32 PendingNormalAxis = INDEX_NONE, PendingNormalPC = INDEX_NONE;
        bool bEligible = false, bIdentityReady = false, bSignMismatch = false, bTerminalDeferred = false;
        uint8 SharedLocal[2] = {255,255}, NonsharedLocal[4] = {255,255,255,255};
        uint32 NonsharedId[4] = {};
        uint16 IntervalSignature = 0;
        uint8 ExactSignature = 0, MismatchSignature = 0;
        uint64 IntervalCount = 0, ExactFirstCount = 0, ExactRepeatCount = 0, PairRepeatCount = 0;
        int32 ObservationPlane = INDEX_NONE, ObservationLocal = INDEX_NONE;
        int32 ObservationPC = INDEX_NONE, ObservationSlot = INDEX_NONE, ObservationSign = 0;
        uint8 ObservationDigit = 0;
        // Paid recognizer for a completed canonical normal-dot-point program result.
        int32 ExactProbePC = INDEX_NONE, ExactProbeStep = 0;
        uint16 ExactProbeWords[8][4] = {};
    } DiagnosticProducer;
    void ObserveDiagnosticCounter(uint64& Counter);
    void ObserveDiagnosticPairTerminal(EError Error = EError::None);
    bool PumpDiagnosticPairRecord();
    void PumpDiagnosticExactProbe();
    uint64 ReadDiagnosticWord(uint32 Word) const;
    void WriteDiagnosticWord(uint32 Word, uint64 Value);
    uint64 AddDiagnosticValue(uint64 A, uint64 B);
    void ObserveDiagnosticShared1Nonfinite();
    void CaptureDiagnosticPairState(EError Error);
    bool bDiagnosticRequestBound = false, bDiagnosticWrapperAllowance = false, bDiagnosticSealed = false;
    #if WITH_DEV_AUTOMATION_TESTS
    bool DiagnosticCommittedLayout() const;
    #endif
    bool DiagnosticDebit();
    friend class RuneRoomSourcePreparation::FPreparation;
    explicit FSourceJob(FNativeObjectGuard& Guard);
    bool bNativeBound = false;
    uint64 NativeAdmission = 0;
    const FNativeObjectGuard* NativeGuard = nullptr; // Borrowed owner outlives destruction/deallocation.
    bool DiagnosticReplacementBlocked() const;
    void ResetDiagnosticAttempt();
    FResult PumpDiagnosticAdmission();
    FResult BeginIntersectionSemantic(int64 MaxWork, int64 QueryWork, bool ResetLedger);
    uint64 DiagnosticMetadataWord(uint32 Word, uint64 Outcome, uint64 Origin) const;
    enum class EPublicationPhase : uint8 { ShellClear, Triangles, ShellAudit, BuilderBegin, Cell, Contact, Write, Summary, Audit, Publish };
    struct FShellMaterial { uint8 Material; bool Seen; bool Mixed; int32 Triangles; uint16 Physical = 0; };
    FResult PumpCertifiedPublication();
    void ReleasePublication();
    TArray<FShellMaterial> PublicationMaterials;
    RuneRoomSparseVoxel::FReservation PublicationCharge;
    FAccuracyAudit AccuracyValue;
    EPublicationPhase PublicationPhase = EPublicationPhase::ShellClear;
    int64 PublicationLimit = 0, PublicationWork = 0, PublicationFaultAfter = -1;
    int32 PublicationIndex = 0, PublicationCell = 0, PublicationReference = INDEX_NONE;
    int32 PublicationContactCount = 0, PublicationOwner = INDEX_NONE, PublicationAccepted = 0;
    RuneRoomSparseVoxel::FCell PublicationValue;
    bool bPublicationHasContact = false;
    enum class EEmptyFloodPhase : uint8 { InitializeQueue, Initialize, Scan, Enqueue, Pop, Neighbor, FinishComponent, Publish };
    FResult PumpEmptyComponentFlood();
    FResult FloodFail(EError Error, const TCHAR* Detail);
    void ReleaseEmptyFlood();
    RuneRoomSparseVoxel::FReservation EmptyFloodCharge;
    TArray<FFloodCell> EmptyFloodCells;
    TArray<int32> EmptyFloodQueue;
    FFloodCertificate FloodValue;
    EEmptyFloodPhase EmptyFloodPhase = EEmptyFloodPhase::InitializeQueue;
    int64 EmptyFloodLimit = 0, FloodFaultAfter = -1;
    int32 EmptyFloodInit = 0, EmptyFloodScan = 0, EmptyFloodHead = 0, EmptyFloodTail = 0;
    int32 EmptyFloodCurrent = INDEX_NONE, EmptyFloodPending = INDEX_NONE, EmptyFloodSide = 0;
    int32 EmptyFloodFinish = 0, EmptyFloodComponent = INDEX_NONE, EmptyFloodShell = INDEX_NONE;
    ECenterRegion EmptyFloodRegion = ECenterRegion::Unresolved;
    bool bEmptyFloodBoundary = false;
    struct FSurfaceInterval { int64 Lo = 0, Hi = 0; };
    static bool DecodeDyadicInterval(uint32 Bits, uint32 Index, int32 Exponent, FSurfaceInterval& Out);
    enum class EMembershipPhase : uint8 { Clear, Center, IntervalPrepare, ClearShells, StackClear, Node, Slab, PushLeft, PushRight, Leaf, TriangleFilter, Triangle, Decide, Shells, Store, Publish, CellPrepare };
    enum class EMembershipCenterReturn : uint8 { None, Slab, Triangle };
    FResult PumpCellMembership();
    FResult PumpMembershipPredicate();
    FResult MembershipFail(EError Error, const TCHAR* Detail);
    void ReleaseMembership();
    TUniquePtr<FExactCursor> MembershipCursor;
    RuneRoomSparseVoxel::FReservation MembershipCharge;
    RuneRoomSparseVoxel::FReservation MembershipScratchCharge;
    TArray<FCellMembership> MembershipCells;
    TArray<uint8> MembershipParity;
    FMembershipCertificate MembershipValue;
    EMembershipPhase MembershipPhase = EMembershipPhase::Clear;
    int64 MembershipLimit = 0, MembershipFaultAfter = -1;
    int32 MembershipCellIndex = 0, MembershipClear = 0, MembershipPC = 0;
    int32 MembershipTriangle = 0, MembershipShell = 0, MembershipInsideCount = 0;
    int32 MembershipDeepest = INDEX_NONE;
    static constexpr int32 MembershipMaxDepth = 12;
    static constexpr int32 MembershipStackCapacity = MembershipMaxDepth + 1;
    FIntPoint MembershipStack[MembershipStackCapacity];
    int32 MembershipStackClear = 0, MembershipStackSize = 0;
    int32 MembershipNode = INDEX_NONE, MembershipNodeDepth = 0, MembershipVisits = 0;
    int32 MembershipSlab = 0, MembershipSlabStep = 0, MembershipLeaf = 0;
    bool bMembershipBoundaryBox = false, bMembershipCrossingBox = false;
    bool bMembershipArithmetic = false;
    bool bMembershipCenterValid = false;
    int32 MembershipCenterCell = INDEX_NONE, MembershipCenterPC = 0;
    EMembershipCenterReturn MembershipCenterReturn = EMembershipCenterReturn::None;
    // Cell-local twice-center enclosure; inline storage is covered by sizeof(FSourceJob).
    FSurfaceInterval MembershipCenterIntervals[3], MembershipIntervalOperands[2], MembershipBoundInterval;
    int32 MembershipIntervalPC = 0, MembershipIntervalExponent[3] = {0,0,0};
    int32 MembershipSlabSign = 2;
    bool bMembershipIntervalValid[3] = {false,false,false}, bMembershipBoundValid = false;
    // Candidate-local doubled (vertex-center) Y/Z enclosures; no exact cursor writes.
    FSurfaceInterval MembershipTriangleIntervals[6], MembershipTriangleProducts[2];
    FSurfaceInterval MembershipRaySlots[35];
    int32 MembershipTriangleFilterPC = 0;
    int32 MembershipRayNormalSign = 0, MembershipRayPlaneSign = 0;
    uint8 MembershipTriangleEdgeSigns = 0;
#if WITH_DEV_AUTOMATION_TESTS
    int64 MembershipCursorStageWork[5] = {0,0,0,0,0};
    int32 MembershipCursorStage = 0;

    int32* MembershipTraceForTest = nullptr;
    int32 MembershipTraceCapacityForTest = 0, MembershipTraceCountForTest = 0;
    int32 MembershipStackHighWaterForTest = 0;
    bool bMembershipEnumerateOnlyForTest = false, bMembershipEnumerationDoneForTest = false;
#endif
    struct FSurfaceChunk
    {
        RuneRoomSparseVoxel::FReservation Charge;
        TArray<FSurfaceCell> Cells;
    };
    enum class ESurfacePhase : uint8 { Triangle, FilterPrepare, Axis, Boundary, BoundaryFilter, Arithmetic, Compare, Candidate, Filter, Overlap, Store, ClearChunk, Mark, Advance, Publish };
    FResult PumpSurfaceMarking();
    FResult PumpSurfaceOverlapRecord();
    void PumpSurfaceFilterRecord();
    // Inline, surface-only interval program. Never writes the exact cursor/cache.
    bool DecodeSurfaceInterval(uint32 Bits, uint32 Index, FSurfaceInterval& Out) const;
    // Boundary-local only; validity gates every read, including exact fallback.
    FSurfaceInterval SurfaceBoundaryIntervals[4];
    int32 SurfaceBoundaryPC = 0, SurfaceBoundaryLowSign = 2, SurfaceBoundaryHighSign = 2;
    bool bSurfaceBoundaryCertified = false;
    FSurfaceInterval SurfaceFilterPoints[12], SurfaceFilterEdges[9];
    FSurfaceInterval SurfaceFilterAxes[39], SurfaceFilterProjections[39];
    FSurfaceInterval SurfaceFilterBounds[6], SurfaceFilterScratch[8];
    int32 SurfaceFilterPC = 0, SurfaceFilterAxis = 0, SurfaceFilterExponent = -149;
    bool bSurfaceFilterReady = false, bSurfaceFilterUsable = false;
    // Non-separation certificates for this SurfaceTriangle/SurfaceAt/lattice only.
    // Inline storage is covered by sizeof(FSourceJob) admission; never an exact cache bit.
    uint16 SurfaceCandidateProofs = 0;
    FResult SurfaceFail(EError Error, const TCHAR* Detail);
    void ReleaseSurface();
    TUniquePtr<FExactCursor> SurfaceCursor;
    RuneRoomSparseVoxel::FReservation SurfaceCharge;
    RuneRoomSparseVoxel::FReservation SurfaceScratchCharge;
    TUniquePtr<FSurfaceChunk> SurfaceChunks[RuneRoomSparseVoxel::MaxChunks];
    TArray<FSurfaceReference> SurfaceRefs;
    FSurfaceCertificate SurfaceValue;
    ESurfacePhase SurfacePhase = ESurfacePhase::Triangle;
    int64 SurfaceLimit = 0, SurfaceFaultAfter = -1;
    int32 SurfaceReferenceLimit = 0, SurfaceTriangle = 0, SurfaceAxis = 0, SurfaceBoundary = 0;
    int32 SurfaceSatAxis = INDEX_NONE, SurfaceSatPC = 0;
    int32 SurfaceSatDecision = 0, SurfaceSatNonzero = 0, SurfaceSatCoordinate = INDEX_NONE;
    uint8 SurfaceCoordinateOverlap = 0;
    bool bSurfaceTriangleCached = false;
    uint16 SurfaceCachedAxes = 0, SurfaceCachedProjections = 0;
    int32 SurfacePC = 0, SurfaceClear = 0, SurfaceChunkIndex = 0, SurfaceLocalIndex = 0;
    int32 SurfaceSearchMode = 0, SurfaceSearchLow = 0, SurfaceSearchHigh = 0;
#if WITH_DEV_AUTOMATION_TESTS
    bool bExhaustiveSurfaceBounds = false;
#endif
    FIntVector SurfaceLow, SurfaceHigh, SurfaceAt;
    float SurfaceMin = 0, SurfaceMax = 0;
    bool bSurfaceArithmetic = false;
    enum class EBvhPhase : uint8 { TriangleBounds, PopTask, Bounds, Certificate, SortSetup, Compare, Move, CopyBack, Split };
    struct FNodeTask { int32 Node; int32 First; int32 Count; };
    struct FQueryState
    {
        enum class EKind : uint8 { Aabb, Ray, Pairs } Kind;
        FBox3f Box = FBox3f(EForceInit::ForceInit);
        FVector3d Origin = FVector3d::ZeroVector, Direction = FVector3d::ZeroVector;
        static constexpr int32 MaxPairStack = 64;
        FIntPoint Stack[MaxPairStack]; int32 StackSize = 0, StackHighWater = 0;
        int32 StackLimit = MaxPairStack;
        int32 LeafA = INDEX_NONE, LeafB = INDEX_NONE, A = 0, B = 0;
        int64 Work = 0, Limit = 0; bool Done = false;
    };
    enum class EContainmentPhase : uint8 { Incidence, Fans, Orientations, Pairs, Parents, Validate, Publish };
    FResult PumpContainmentCertification();
    FResult PumpContainmentPredicate();
    TUniquePtr<FExactCursor> ContainmentCursor;
    RuneRoomSparseVoxel::FReservation ContainmentCharge;
    RuneRoomSparseVoxel::FReservation ContainmentScratchCharge;
    TArray<int32> VertexIncidence;
    TArray<int32> VertexSeed;
    TArray<FShellContainment> ContainmentShells;
    FContainmentCertificate ContainmentValue;
    EContainmentPhase ContainmentPhase = EContainmentPhase::Incidence;
    int64 ContainmentLimit = 0, ContainmentFaultAfter = -1;
    int32 ContainmentIndex = 0, ContainmentSide = 0, FanVertex = 0;
    int32 FanTriangle = INDEX_NONE, FanPrevious = INDEX_NONE, FanCount = 0;
    int32 ContainmentShell = 0, ContainmentTarget = 0, ContainmentTriangle = 0;
    int32 ContainmentAxis = 0, ContainmentPC = 0, OrientationStep = 0;
    int32 ContainmentTargetSaved = 0;
    bool bContainmentParentProbe = false, bContainmentParentFound = false;
    bool bContainmentArithmeticActive = false, bContainmentPredicateReady = false;
    bool bContainmentParity = false;
    FResult PumpIntersectionCertification();
    TUniquePtr<FExactCursor> IntersectionCursor;
    RuneRoomSparseVoxel::FReservation IntersectionCharge;
    FQueryCandidate IntersectionPair;
    int64 IntersectionLimit = 0;
    bool bIntersectionCandidatePending = false;
    enum class EContactState : uint8 { Pending, Filtering, Refining, Completed };
    EContactState ContactState = EContactState::Completed;
    int32 IntersectionSetupRemaining = 0;
    int32 ContactPC = 0, SharedCount = 0, SharedScan = 0, SharedBase[2] = {};
    int32 ContactAxis = 0, NormalAxis[2] = {INDEX_NONE,INDEX_NONE};
    bool bContactArithmeticActive = false, bContactInside = false;
    int64 IntersectionFaultAfter = -1;
    int32 ResolveContactSlot(uint16 Operand) const;
    FResult PumpContactRecord();
    struct FPairInterval { int64 Lo = 0, Hi = 0; };
    FPairInterval PairCoordinates[18], PairScratch[13];
    int32 PairFilterStep = 0, PairFilterExponent = -126, PairFilterPC = -1;
    int32 PairFilterPlane = 0, PairFilterVertex = 0, PairFilterSign = 0;
    int32 PairFilterPoints[4] = {};
    FPairInterval PairSeparatingScratch[17];
    int32 PairSeparatingPoints[4] = {};
    int32 PairSeparatingPC = -1, PairSeparatingSign = 0;
    bool bForcePairVM = false;
    int32 PairSeparatedMask = 0, PairNonzeroMask = 0;
    void PumpPairFilterRecord();
    FResult StartQuery(int64 MaxWork);
    bool QueryOverlaps(const FBox3f& Bounds) const;
    TUniquePtr<FQueryState> Query;
    RuneRoomSparseVoxel::FReservation QueryCharge;
    RuneRoomSparseVoxel::FReservation BvhTempCharge;
    RuneRoomSparseVoxel::FReservation BvhSortCharge;
    TArray<FBox3f> PrimitiveBounds;
    TArray<int32> SortTemp;
    FNodeTask Tasks[32]; int32 TaskCount = 0;
    FNodeTask CurrentTask{};
    EBvhPhase BvhPhase = EBvhPhase::TriangleBounds;
    int32 BoundsCursor = 0, PointCursor = 0, SortAxis = 0;
    int32 Width = 1, Run = 0, L = 0, R = 0, LEnd = 0, REnd = 0, Dest = 0;
    int32 Selected = 0, CopyCursor = 0;
    int32 CertificateCursor = 0;
#if WITH_DEV_AUTOMATION_TESTS
    bool bForceOldBvhForTest = false;
    int64 BvhFaultAfterForTest = -1;
    int64 BvhPhaseWorkForTest[9] = {};
#endif
    int64 BvhWork = 0, BvhLimit = 0;
    int32 BvhNodeLimit = MaxBvhNodes;
    struct FEdgeKey { int32 A; int32 B; bool operator==(const FEdgeKey& O) const { return A == O.A && B == O.B; } };
    struct FEdgeSlot { FEdgeKey Key; int32 Count; int32 Forward; int32 Reverse; int32 FirstTriangle; int32 FirstSide; bool Occupied; };
    struct FWeldSlot { int64 X; int64 Y; int64 Z; int32 Representative; bool Occupied; };
    static constexpr int32 MaxTopologyCapacity = 262144;
    int32 EdgeCapacity = 0;
    int32 WeldCapacity = 0;
    static bool TableCapacity(int32 Entries, int32& Capacity);
    FResult PumpPreparation();
    // One call is one preparation record; no independent allocation or charge.
    FResult StepCanonicalSelector();
    void StartCanonicalPredicate(uint32 Origin, uint32 Size, uint32 Dimension, uint32 Bound);
    enum class ECanonicalControl : uint8
    {
        Entry, OldSetup, OldLower, OldUpper, Choose, RepairSetup, Feasibility,
        Midpoint, SearchResult, RepairCommit, FinalSetup, FinalLower, FinalUpper, Commit
    };
    struct FCanonicalCursor
    {
        // Q(x) * 2^-149; five embedded signed-320 storage arrays, emitted before read.
        uint16 Operand[3][20];
        uint16 Product[20];
        uint16 Accumulator[20];
        uint32 MinBits[3] = {}, MaxBits[3] = {};
        uint32 OriginBits[3] = {}, SizeBits[3] = {};
        uint32 Words[3] = {};
        uint32 Dimension = 0, Mantissa = 0, Shift = 0;
        uint32 Low = 0, High = 0, Mid = 0;
        uint64 Carry = 0;
        int32 Axis = 0, Phase = 0, Limb = 0, DecodeOperand = 0, Iterations = 0;
        uint8 FailingAxes = 0;
        bool bActive = false, bResult = false, bNegative = false, bOverflow = false;
        ECanonicalControl Control = ECanonicalControl::Entry;
        // Scratch limbs deliberately remain inaccessible after reset until re-emitted.
        void Reset()
        {
            bActive = bResult = bNegative = bOverflow = false;
            Phase = Axis = Limb = DecodeOperand = Iterations = 0; FailingAxes = 0;
            Dimension = Mantissa = Shift = Low = High = Mid = 0; Carry = 0;
            OriginBits[0] = OriginBits[1] = OriginBits[2] = 0;
            SizeBits[0] = SizeBits[1] = SizeBits[2] = 0;
            MinBits[0] = MinBits[1] = MinBits[2] = 0;
            MaxBits[0] = MaxBits[1] = MaxBits[2] = 0;
            Words[0] = Words[1] = Words[2] = 0;
            Control = ECanonicalControl::Entry;
        }
    } Canonical;
    FResult AllocateTopology(int32 Vertices, int32 Triangles);
    uint64 SettingsWord(int32 Index) const;
    uint64 CanonicalIdentityWord(int32 Index);
    void InvalidateCanonicalLattice();
    static uint64 WeldHash(int64 X, int64 Y, int64 Z);
    void ReleaseWorkspace();
    bool ReserveArray(uint64 Bytes, RuneRoomSparseVoxel::FReservation& Charge);
    friend uint32 GetTypeHash(const FEdgeKey& Key) { return HashCombine(::GetTypeHash(Key.A), ::GetTypeHash(Key.B)); }
    FResult Fail(EError Error, const TCHAR* Message);
    bool Consume(int32 Units);
    FResult BuildBvh();
    bool BvhLess(int32 A, int32 B) const;
    const FMeshInput* BorrowedInput = nullptr;
    const TArray<FInitialCell>* BorrowedClassified = nullptr;
    FTransform3f InputTransform = FTransform3f::Identity;
    FMatrix44f InputMatrix = FMatrix44f::Identity;
    FVoxelSettings DeclaredSettings;
    RuneRoomAescPolicy::FValidatedPolicy FrozenPolicy;
    bool bMirror = false;
    int32 SubCursor = 0;
    int32 NeighborCursor = 0;
    int32 ProbeCount = 0;
    uint32 ProbeSlot = 0;
    bool bProbeActive = false;
    int32 WeldCandidate = INDEX_NONE;
    int64 Quantized[3] = {};
    int32 EdgeSide = 0;
    int32 StackCount = 0;
    int32 SeedCursor = 0;
    int32 ActiveTriangle = INDEX_NONE;
    int32 ActiveShell = INDEX_NONE;
    FVector3d ShellReference = FVector3d::ZeroVector;
    uint64 MeshHashWork = 0;
    uint64 SettingsHashWork = 0;
    uint64 TransformHashWork = 0;
    uint64 MaterialHashWork = 0;
    FTopologyAudit TopologyValue;
    TArray<FWeldSlot> WeldSlots;
    TArray<int32> VertexWeld;
    TArray<int32> Neighbors;
    TArray<int32> TriangleShell;
    TArray<int32> ShellStack;
    TArray<FShellAudit> ShellAudits;
    RuneRoomSparseVoxel::FReservation TopologyCharge;
    RuneRoomSparseVoxel::FReservation WeldCharge;
    RuneRoomSparseVoxel::FReservation AdjacencyCharge;
    RuneRoomSparseVoxel::FReservation ShellStackCharge;
    TSharedPtr<RuneRoomSparseVoxel::FBudget> Budget;
    RuneRoomSparseVoxel::FSource Output;
    double UnitsToMeters = 1.0;
    int32 ActivePumpLimit = PumpUnits;
    uint32 OwnerThread = 0;
    bool bClassified = false;
    bool bSummaryEntered = false;
    FVoxelSettings Voxel;
    FCanonicalLatticeSI CanonicalValue;
    bool bCanonicalPublished = false;
    int32 ClassifiedIdentityCursor = 0;
    FSourceIdentity IdentityValue;
    FSupportSums SupportValue;
    FWorkCounters CountersValue;
    FResult Failure;
    EStage Stage = EStage::Empty;
    int32 Cursor = 0;
    int32 FloodCursor = 0;
    int32 RootNode = INDEX_NONE;
    TArray<FVector3f> WorldVertices;
    TArray<FSourceTriangle> WorkTriangles;
    TArray<int32> TriangleOrder;
    TArray<FBvhNode> Nodes;
    TArray<uint8> Surface;
    TArray<uint8> Inside;
    TArray<uint8> FloodVisited;
    TArray<FIntVector> FloodQueue;
    TArray<FEdgeSlot> Edges;
    TArray<FInitialCell> Classified;
    RuneRoomSparseVoxel::FInitialBuilder Builder;
    RuneRoomSparseVoxel::FReservation WorkingCharge;
    RuneRoomSparseVoxel::FReservation InputCharge;
    RuneRoomSparseVoxel::FReservation QueueCharge;
    RuneRoomSparseVoxel::FReservation OrderCharge;
    RuneRoomSparseVoxel::FReservation NodesCharge;
    RuneRoomSparseVoxel::FReservation EdgesCharge;
    RuneRoomSparseVoxel::FReservation ClassifiedCharge;
    RuneRoomSparseVoxel::FReservation VisitedCharge;
    int32 CommitCursor = 0;
};
}
