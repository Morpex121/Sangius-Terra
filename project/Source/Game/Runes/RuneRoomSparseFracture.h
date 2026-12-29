#pragma once
#include "CoreMinimal.h"
#include "RuneRoomSparseVoxel.h"
#include "RuneRoomSourceMaterial.h"

class ARunePhysicsTestRoom;
class ARunePhysicsTestItem;
class FRuneRoomDescendantTransaction;
namespace RuneRoomSourcePreparation { class FPreparedSource; }
class FRuneRoomFractureDispatch;
namespace RuneRoomSparseFracture
{
using namespace RuneRoomSparseVoxel;
constexpr uint64 JobBytes = 8ull * 1024 * 1024;
constexpr uint64 QueueBytes = 32ull * 1024 * 1024;
constexpr uint64 JobWork = 8ull * 1024 * 1024;
constexpr uint64 CleanupReserve = 512ull * 1024; // included in TOTAL, never added to caller allowance
static_assert(CleanupReserve < JobWork, "execution and cleanup share the hard ceiling");
constexpr uint64 QueueWork = 32ull * 1024 * 1024;
constexpr int32 MaxFragments = 128;
constexpr uint32 AlgorithmVersion = 1;
enum class EStatus : uint8 { Empty, Running, Ready, Failed, Cancelled, Cleaning };
enum class EFailure : uint8 { None, Input, Protected, CandidateCap, QueueCap, Budget, WorkCap, FragmentCap, Provenance, Replay };
class FRequestTicket;
class FJob;
int32 PumpShared(FJob& First, FJob& Second, int32& Cursor);
bool CandidateCountAllowed(int64 Count);
struct FInput;
bool RequestFieldsValid(const FInput& Input);
// Declarative gameplay coefficients, NOT calibrated material mechanics.
struct FProfile { double Resistance = 1; double Anisotropy = 1; double Removal = 4; };
FProfile Profile(RuneRoomSourceMaterial::EPhysical Physical, int32 BondAxis, int32 GrainAxis);
struct FInput
{
    TSharedPtr<FRequestTicket> Ticket;
    FSource Snapshot;
    TSharedPtr<const RuneRoomSourcePreparation::FPreparedSource> RootCertificate;
    RuneRoomSourceMaterial::FRegistry Materials;
    FVector OriginM = FVector::ZeroVector, CellSizeM = FVector::OneVector;
    FIntVector Min = FIntVector::ZeroValue, Max = FIntVector::ZeroValue; // inclusive region
    uint64 Seed = 0, RequestOrdinal = 0, PhysicalTransactionId = 0, WorkLimit = JobWork;
    double ProposedEnergyJ = 0;
    int32 FragmentCap = MaxFragments, GrainAxis = 2;
    bool bWater = false, bProtectedShell = false;
    bool bPreserveCells = false;
#if WITH_DEV_AUTOMATION_TESTS
    // Synthetic algorithm fixtures only; member and bypass do not exist in production builds.
    bool bUncertifiedFixtureForTest = false;
#endif
};
// Room-owned, single-use capability. Constructor and immutable binding are private.
class FRequestTicket
{
    friend class ::ARunePhysicsTestRoom;
    friend class ::FRuneRoomDescendantTransaction;
    friend class ::FRuneRoomFractureDispatch;
    friend class FJob;
public:
    ~FRequestTicket() = default;
    FRequestTicket(const FRequestTicket&) = delete;
    FRequestTicket& operator=(const FRequestTicket&) = delete;
private:
    FRequestTicket() = default;
    bool Consume(const FInput& Input);
    FReservation Charge; // released after binding storage
    TWeakObjectPtr<ARunePhysicsTestRoom> Room;
    TWeakObjectPtr<ARunePhysicsTestItem> Item;
    uint64 Enrollment = 0, ItemGeneration = 0, Revision = 0;
    uint64 PhysicalTransactionId = 0;
    uint64 FundingId = 0; // private room credit, never caller cost-as-authority
    FVector HitLocalM=FVector::ZeroVector, DirectionLocal=FVector::ZeroVector;
    FGuid Namespace;
    FInput Bound; // Ticket is always null here: no ownership cycle
    bool bConsumed = false;
};
// Full tuple equality, including room namespace, is required externally.
// Composite identity is injective within a root lineage when caller supplies unique request ordinals.
// Replaying the same root/seed/ordinal/version yields the same component identifiers.
struct FFragmentId { uint64 Root = 0, Seed = 0, Ordinal = 0; uint32 Version = AlgorithmVersion; int32 Anchor = INDEX_NONE; FGuid RoomNamespace; };
struct FFragment
{
    FSource Snapshot;
    FFragmentId Id;
    FVector LocalFrameOffsetM = FVector::ZeroVector;
    int32 Cells = 0;
    double VolumeM3 = 0, MassKg = 0;
};
struct FMaterialSummary { int32 Surviving, Removed; double RemovedVolumeM3, RemovedMassKg; };
struct FRemoved { uint64 Root; int32 Index; uint8 Material; double VolumeM3; };
class FResult
{
public:
    FResult() = default;
    FResult(const FResult&) = delete;
    FResult& operator=(const FResult&) = delete;
    FReservation Charge; // destroyed LAST, after retained snapshots/certificate
    TSharedPtr<const RuneRoomSourcePreparation::FPreparedSource> RootCertificate;
    FSource Parent; // caller retires parent only after future integration succeeds
    FFragment Fragments[MaxFragments];
    FRemoved Removed[MaxEdits];
    FMaterialSummary Materials[256];
    int32 FragmentCount = 0, RemovedCount = 0, SurvivingCount = 0;
    uint64 ElementaryWork = 0;
    double RequestedEnergyJ = 0, FractureWorkJ = 0, UnallocatedEnergyJ = 0;
    bool bRequiresF3ResidualAccounting = true;
    bool IsProductionPublication() const { return ProductionTicket.IsValid(); }
private:
    friend class FJob;
    friend class ::FRuneRoomDescendantTransaction;
    friend class ::FRuneRoomFractureDispatch;
    TSharedPtr<const FRequestTicket> ProductionTicket;
    mutable bool bDescendantClaimed = false; // private single-use issuer claim, burned on failure
};
using FOutput = TSharedPtr<const FResult>;
// Room-owned admission gate: at most two live kernels; no payment/queued-cost semantics here.
class FQueue
{
public:
    explicit FQueue(const TSharedRef<FBudget>& InBudget) : Budget(InBudget) {}
    int32 Jobs() const { return LiveJobs; }
    uint64 Bytes() const { return LiveBytes+RetirementBytes; }
    int32 Retirements() const { return RetiredCount; }
    // Explicit source-owner boundary; NOT a bounded job Pump or F2c scheduler.
    // Call only outside frame-bounded work. Destruction is synchronous finite-cap fallback.
    void ReleaseRetiredSources();
    uint64 ReservedWork() const { return LiveWork; }
private:
    friend class FJob;
    TSharedRef<FBudget> Budget;
    FInput RetiredInputs[2]; // immutable roots stay globally FBudget charged
    FReservation RetirementCharges[2];
    uint64 RetirementBytes = 0;
    int32 RetiredCount = 0;
    int32 LiveJobs = 0;
    uint64 LiveBytes = 0, LiveWork = 0;
};
class FJob
{
public:
    explicit FJob(const TSharedRef<FQueue>& InQueue) : Queue(InQueue) {}
    ~FJob();
    FJob(const FJob&) = delete;
    FJob& operator=(const FJob&) = delete;
    bool Begin(const FInput& Input);
    EStatus Pump(int32 Limit, int32& Used); // clamps to 4096 ELEMENTARY units
    void Cancel();
    EStatus Status() const { return State; }
    EFailure Failure() const { return Reason; }
    FOutput Output() const { return Published; } // empty until whole-set commit
    uint64 ElementaryWork() const { return Work; }
    uint64 CleanupWork() const { return CleanupUnits; }
    uint64 TotalWork() const { return Work + CleanupUnits; }
    uint64 ExecutionWorkLimit() const { return ExecutionCeiling; }
    uint64 EffectiveWorkLimit() const { return WorkCeiling; }
    uint64 OwnedBytes() const { return bAdmitted ? Reserved : 0; }
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FMemoryCleanupFixture;
#endif
private:
    enum class EStage : uint8 { Initialize, Select, Bonds, Find, Flood, Build, Commit, Finalize };
    bool Fail(EFailure Why);
    void ReleaseScratch(bool bRetireInput = true);
    bool CanGrow(uint64 Bytes) const;
    void ResizeOwnership(uint64 Bytes);
    void CleanupUnit();
    uint32 CleanupCost() const;
    uint32 CleanupCredit = 0;
    uint64 OutputBytes = 0, CleanupUnits = 0;
    int32 CleanupFragment = 0, CleanupChunk = 0, CleanupPhase = 0;
    EStatus CleanupTarget = EStatus::Failed;
    bool Unit();
    uint32 OperationCost() const;
    bool InRegion(const FIntVector& C) const;
    uint64 Hash(int32 Index, int32 Axis) const;
    TSharedRef<FQueue> Queue;
    FReservation ScratchCharge;
    FInput Input;
    TUniquePtr<int32[]> Labels, Frontier;
    TUniquePtr<uint8[]> Cuts;
    TUniquePtr<FInitialBuilder> Builder;
    TSharedPtr<FResult> Pending;
    FOutput Published;
    EStatus State = EStatus::Empty;
    EFailure Reason = EFailure::None;
    EStage Stage = EStage::Initialize;
    int32 Count = 0, Cursor = 0, Axis = 0, Head = 0, Tail = 0, Active = INDEX_NONE;
    int32 BuildComponent = 0, BuildIndex = 0, Candidates = 0, SummaryCursor = 0;
    uint64 Work = 0, WorkCeiling = 0, ExecutionCeiling = 0, Reserved = 0, RootId = 0;
    int32 InitializeStore = 0, BuildFace = 0;
    FIntVector BuildCell;
    FCell BuildValue;
    bool bBuildCellReady = false, bSelectCellReady = false;
    FIntVector SelectCell;
    FCell SelectValue;
    double CellVolume = 0, CellEnergy = 0;
    uint32 Credit = 0;
    bool bAdmitted = false;
};
}
