// AM-NUMERICAL-CORE-NATIVE-1: observe-only precision/accuracy/work estimates and
// read-only ARS/SAR contract DTO adapters. Never mutates physical state, never
// grants an actuator, never changes SimLoadGovernor / caps / CFL.
// Provenance: AM-SPH-PHYSICAL-CANDIDATE-1 (de40b0c4) SAR-AM telemetry budget v1 and
// ARS water visual port contracts; AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 (7b79c63d).
#pragma once

#include "AM/AMNumericalCore.h"
#include "AM/AMSphHydroCandidate.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace AmObserve
{
inline constexpr const char* SarContractVersion = "sar-am-telemetry-budget.v1";
inline constexpr const char* ArsSchemaVersion = "ars-water-visual-snapshot.v1";
inline constexpr const char* ActuatorGrantNone = "NONE_IN_THIS_GATE";
inline constexpr double BytesPerMebibyte = 1048576.0;

enum class EObserveStatus : std::uint8_t
{
    Ok = 0,
    SchemaMismatch,
    UnsupportedDimension,
    CflOverrideForbidden,
    ActuatorForbidden,
    StaleEpoch,
    DuplicateProposalNoOp,
    InvalidInput,
    ReadOnlyViolation
};

const char* ObserveStatusName(EObserveStatus Status);

enum class EResourceKind : std::uint8_t { CpuTime = 0, GpuTime, Memory, Io, WorkUnits };
enum class EResourceStatus : std::uint8_t { SyntheticEstimate = 0, MeasuredStandalone, MeasuredUe, NotMeasured, NotApplicable };
enum class EResourceEnvironment : std::uint8_t { Unknown = 0, Standalone, UeRuntime, Reference };

struct FEpoch
{
    std::uint64_t Epoch = 0;
    std::uint64_t Generation = 0;
    std::uint64_t StateRevision = 0;
    std::string MaterialRevision;
    std::string SolverRevision;
};

bool EpochMatches(const FEpoch& A, const FEpoch& B);

struct FCflStateView
{
    double SafetyFactor = 0.8;
    double AcousticCoeff = 0.4;
    double AdvectiveCoeff = 0.4;
    double ViscousCoeff = 0.125;
    double AccelCoeff = 0.25;
    int32_t MaxSubsteps = 4096;
    std::int64_t MaxPairVisits = 0;
    bool bReadOnly = true;
};

struct FCapsView
{
    int32_t ActiveCapLocal = 512;
    int32_t ActiveCapGlobal = 4096;
    int32_t HardParticleLimit = 4096;
    bool bReadOnlyPhysicalCap = true;
};

struct FGovernorView
{
    double FrameBudgetMs = 33.333333333333336;
    double CalmP95Ms = 8.0;
    double EvalIntervalS = 0.25;
    int32_t Levels = 4;
    std::vector<double> CapScales{1.0, 0.5, 0.25, 0.125};
};

struct FTelemetryCounters
{
    std::int64_t Grains = 0;
    std::int64_t Substeps = 0;
    std::int64_t PairVisits = 0;
    std::int64_t CflRefusals = 0;
    std::int64_t WorkExhausted = 0;
};

struct FResourceSample
{
    EResourceKind Kind = EResourceKind::Memory;
    std::string Unit = "MB";
    EResourceStatus Status = EResourceStatus::NotMeasured;
    EResourceEnvironment Environment = EResourceEnvironment::Unknown;
    bool bHasValue = false;
    double Value = 0.0;
    bool bHasConfidence = false;
    double Confidence = 0.0;
    bool bHasSampleAge = false;
    double SampleAgeS = 0.0;
};

// Not-measured samples carry explicit null (bHasValue=false), never a fake zero.
FResourceSample MakeNotMeasuredSample(EResourceKind Kind, const std::string& Unit);
FResourceSample MakeMemoryEstimateFromBytes(std::uint64_t Bytes);
FResourceSample MakeCpuTimeSyntheticEstimateMs(double WorkUnits, double UnitsPerMs, double Confidence);
FResourceSample MakeMeasuredStandaloneSample(EResourceKind Kind, const std::string& Unit,
                                             double Value, double Confidence, double SampleAgeS);

struct FSarTelemetry
{
    std::string ContractVersion = SarContractVersion;
    std::string Provider = "AM_WATER";
    FEpoch Epoch;
    FCflStateView Cfl;
    FCapsView Caps;
    FGovernorView Governor;
    FTelemetryCounters Counters;
    std::vector<FResourceSample> ResourceVector;
};

EObserveStatus ValidateSarTelemetryContract(const FSarTelemetry& Telemetry);
EObserveStatus BuildSarTelemetryFromCandidate(const AmSph::FCandidateCore& Candidate,
                                              const FEpoch& Epoch, const FCapsView& Caps,
                                              const FGovernorView& Governor,
                                              const FTelemetryCounters& Counters,
                                              FSarTelemetry& OutTelemetry);

struct FLocality
{
    std::string WorldId;
    std::string ZoneId;
    std::string BodyId;
};

struct FSoftTarget
{
    std::string Kind = "MEMORY";
    std::string Unit = "MB";
    double ValueMb = 0.0;
    bool bHardLimit = false;
};

struct FSarProposal
{
    std::string ProposalId;
    FEpoch Epoch;
    FLocality Locality;
    int32_t RequestedLevel = 0;
    FSoftTarget SoftTarget;
    bool bCflOverride = false;
    bool bPhysicalCapsModified = false;
    bool bProtectedSupportReleased = false;
    bool bAutomaticActuator = false;
    std::string ActuatorGrant = ActuatorGrantNone;
    std::string Decision = "REQUESTED";
};

enum class EProposalDecision : std::uint8_t { Requested = 0, Accepted, Refused, Pending, Unresolved };

struct FProposalValidation
{
    EObserveStatus Status = EObserveStatus::InvalidInput;
    EProposalDecision Decision = EProposalDecision::Refused;
    const char* Reason = "";
    bool bIdempotentNoOp = false;
    int32_t MappedGovernorLevel = -1;
};

// Advisory validation only. Never mutates physical state or grants an actuator.
// If SeenProposalIds contains ProposalId, returns DuplicateProposalNoOp without credit.
// If OutSeenProposalIds is non-null and the proposal is Accepted, the id is appended.
FProposalValidation ValidateSarProposal(const FSarProposal& Proposal, const FEpoch& CurrentEpoch,
                                        int32_t GovernorLevelCount,
                                        const std::vector<std::string>& SeenProposalIds,
                                        std::vector<std::string>* OutSeenProposalIds = nullptr);

// ---------------------------------------------------------------------------
// Precision / accuracy / work estimates (observe-only).
// ---------------------------------------------------------------------------
struct FPrecisionEstimate
{
    AmNumerical::EQuantity Quantity = AmNumerical::EQuantity::Force;
    AmNumerical::EPrecision Requested = AmNumerical::EPrecision::FP64;
    AmNumerical::EPrecision Effective = AmNumerical::EPrecision::FP64;
    bool bBudgetSatisfied = true;
    bool bFellBack = false;
    const char* Reason = "";
};

FPrecisionEstimate EvaluatePrecisionBudget(AmNumerical::EQuantity Quantity,
                                           AmNumerical::EPrecision Requested,
                                           double ObservedRelativeError, double RelativeBudget);

struct FMemoryEstimate
{
    std::uint64_t StateBytes = 0;
    std::uint64_t NeighborPairBytes = 0;
    std::uint64_t TelemetryBytes = 0;
    std::uint64_t TotalBytes = 0;
    double TotalMB = 0.0;
};

FMemoryEstimate EstimateMemory(std::size_t ParticleCount, std::int64_t PotentialPairs,
                               std::size_t ParticleBytes, std::size_t PairBytes,
                               std::size_t TelemetryBytes);

struct FWorkEstimate
{
    std::int64_t PotentialPairs = 0;
    std::int64_t BoundedPairs = 0;
    bool bBoundedWork = false;
    FResourceSample CpuTime;
};

// Bounded work estimate: bounded pairs = min(potential, N * maxNeighbors / 2) when
// maxNeighbors > 0, else potential. Time sample stays NOT_MEASURED unless a caller
// supplies measured throughput; UnitsPerMs==0 yields explicit NOT_MEASURED.
FWorkEstimate EstimateWork(std::size_t ParticleCount, int32_t MaxNeighborsPerParticle,
                           double MeasuredUnitsPerMs);

// ---------------------------------------------------------------------------
// ARS read-only visual partition adapter (test-only partition/fallback).
// ---------------------------------------------------------------------------
struct FIdRange
{
    std::uint64_t FirstStableId = 0;
    std::uint64_t Count = 0;
};

struct FArsVisualPartition
{
    std::string SchemaVersion = ArsSchemaVersion;
    bool bTestOnly = true;
    bool bRuntimeActivation = false;
    bool bFellBackToSingle = false;
    std::vector<FIdRange> Ranges;
};

EObserveStatus PartitionArsVisualTestOnly(std::uint64_t FirstStableId, std::uint64_t ElementCount,
                                          int32_t Partitions, FArsVisualPartition& OutPartition);

} // namespace AmObserve
