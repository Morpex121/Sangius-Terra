// AM-NUMERICAL-CORE-NATIVE-1: observe-only ARS/SAR adapters (no runtime activation).
#include "AM/AMObserveAdapter.h"

#include <algorithm>
#include <cmath>

namespace AmObserve
{
const char* ObserveStatusName(EObserveStatus Status)
{
    switch (Status)
    {
    case EObserveStatus::Ok: return "OK";
    case EObserveStatus::SchemaMismatch: return "SCHEMA_MISMATCH";
    case EObserveStatus::UnsupportedDimension: return "UNSUPPORTED_DIMENSION";
    case EObserveStatus::CflOverrideForbidden: return "CFL_OVERRIDE_FORBIDDEN";
    case EObserveStatus::ActuatorForbidden: return "ACTUATOR_FORBIDDEN";
    case EObserveStatus::StaleEpoch: return "STALE_EPOCH";
    case EObserveStatus::DuplicateProposalNoOp: return "DUPLICATE_PROPOSAL_NOOP";
    case EObserveStatus::InvalidInput: return "INVALID_INPUT";
    case EObserveStatus::ReadOnlyViolation: return "READ_ONLY_VIOLATION";
    }
    return "UNKNOWN";
}

bool EpochMatches(const FEpoch& A, const FEpoch& B)
{
    return A.Epoch == B.Epoch && A.Generation == B.Generation &&
           A.StateRevision == B.StateRevision && A.MaterialRevision == B.MaterialRevision &&
           A.SolverRevision == B.SolverRevision;
}

FResourceSample MakeNotMeasuredSample(EResourceKind Kind, const std::string& Unit)
{
    FResourceSample S;
    S.Kind = Kind;
    S.Unit = Unit;
    S.Status = EResourceStatus::NotMeasured;
    S.Environment = EResourceEnvironment::Unknown;
    S.bHasValue = false;
    S.bHasConfidence = false;
    S.bHasSampleAge = false;
    return S;
}

FResourceSample MakeMemoryEstimateFromBytes(std::uint64_t Bytes)
{
    FResourceSample S;
    S.Kind = EResourceKind::Memory;
    S.Unit = "MB";
    S.Status = EResourceStatus::SyntheticEstimate;
    S.Environment = EResourceEnvironment::Reference;
    S.bHasValue = true;
    S.Value = static_cast<double>(Bytes) / BytesPerMebibyte;
    S.bHasConfidence = true;
    S.Confidence = 1.0; // exact byte-count arithmetic, not a runtime measurement
    S.bHasSampleAge = false;
    return S;
}

FResourceSample MakeCpuTimeSyntheticEstimateMs(double WorkUnits, double UnitsPerMs, double Confidence)
{
    if (!(std::isfinite(WorkUnits) && WorkUnits >= 0.0) || !(std::isfinite(UnitsPerMs) && UnitsPerMs > 0.0) ||
        !(std::isfinite(Confidence) && Confidence >= 0.0 && Confidence <= 1.0))
    {
        return MakeNotMeasuredSample(EResourceKind::CpuTime, "ms");
    }
    FResourceSample S;
    S.Kind = EResourceKind::CpuTime;
    S.Unit = "ms";
    S.Status = EResourceStatus::SyntheticEstimate;
    S.Environment = EResourceEnvironment::Reference;
    S.bHasValue = true;
    S.Value = WorkUnits / UnitsPerMs;
    S.bHasConfidence = true;
    S.Confidence = Confidence;
    S.bHasSampleAge = false;
    return S;
}

FResourceSample MakeMeasuredStandaloneSample(EResourceKind Kind, const std::string& Unit,
                                             double Value, double Confidence, double SampleAgeS)
{
    FResourceSample S;
    S.Kind = Kind;
    S.Unit = Unit;
    if (!std::isfinite(Value) || !std::isfinite(Confidence) || Confidence < 0.0 || Confidence > 1.0 ||
        !std::isfinite(SampleAgeS) || SampleAgeS < 0.0)
    {
        return MakeNotMeasuredSample(Kind, Unit);
    }
    S.Status = EResourceStatus::MeasuredStandalone;
    S.Environment = EResourceEnvironment::Standalone;
    S.bHasValue = true;
    S.Value = Value;
    S.bHasConfidence = true;
    S.Confidence = Confidence;
    S.bHasSampleAge = true;
    S.SampleAgeS = SampleAgeS;
    return S;
}

EObserveStatus ValidateSarTelemetryContract(const FSarTelemetry& Telemetry)
{
    if (Telemetry.ContractVersion != SarContractVersion) return EObserveStatus::SchemaMismatch;
    if (Telemetry.Provider != "AM_WATER") return EObserveStatus::SchemaMismatch;
    if (!Telemetry.Cfl.bReadOnly) return EObserveStatus::ReadOnlyViolation;
    if (!Telemetry.Caps.bReadOnlyPhysicalCap) return EObserveStatus::ReadOnlyViolation;
    if (Telemetry.Counters.Grains < 0 || Telemetry.Counters.Substeps < 0 ||
        Telemetry.Counters.PairVisits < 0 || Telemetry.Counters.CflRefusals < 0 ||
        Telemetry.Counters.WorkExhausted < 0)
    {
        return EObserveStatus::InvalidInput;
    }
    if (!(Telemetry.Cfl.SafetyFactor > 0.0) || !std::isfinite(Telemetry.Cfl.SafetyFactor)) return EObserveStatus::InvalidInput;
    if (!(Telemetry.Cfl.AcousticCoeff > 0.0) || !(Telemetry.Cfl.AdvectiveCoeff > 0.0) ||
        !(Telemetry.Cfl.ViscousCoeff > 0.0) || !(Telemetry.Cfl.AccelCoeff > 0.0))
    {
        return EObserveStatus::InvalidInput;
    }
    if (Telemetry.Cfl.MaxSubsteps < 1 || Telemetry.Cfl.MaxPairVisits < 0) return EObserveStatus::InvalidInput;
    if (Telemetry.Caps.ActiveCapLocal < 1 || Telemetry.Caps.ActiveCapGlobal < 1 ||
        Telemetry.Caps.HardParticleLimit < 1)
    {
        return EObserveStatus::InvalidInput;
    }
    if (!(Telemetry.Governor.FrameBudgetMs > 0.0) || !(Telemetry.Governor.CalmP95Ms > 0.0) ||
        !(Telemetry.Governor.EvalIntervalS > 0.0) || Telemetry.Governor.Levels < 1 ||
        Telemetry.Governor.CapScales.empty())
    {
        return EObserveStatus::InvalidInput;
    }
    for (double Scale : Telemetry.Governor.CapScales)
    {
        if (!(Scale > 0.0 && Scale <= 1.0)) return EObserveStatus::InvalidInput;
    }
    if (Telemetry.ResourceVector.size() > 32) return EObserveStatus::InvalidInput;
    for (const FResourceSample& S : Telemetry.ResourceVector)
    {
        if (S.Status == EResourceStatus::NotMeasured || S.Status == EResourceStatus::NotApplicable)
        {
            if (S.bHasValue || S.bHasConfidence) return EObserveStatus::InvalidInput;
        }
        if (S.bHasValue && !std::isfinite(S.Value)) return EObserveStatus::InvalidInput;
        if (S.bHasConfidence && !(S.Confidence >= 0.0 && S.Confidence <= 1.0))
        {
            return EObserveStatus::InvalidInput;
        }
    }
    return EObserveStatus::Ok;
}

EObserveStatus BuildSarTelemetryFromCandidate(const AmSph::FCandidateCore& Candidate,
                                              const FEpoch& Epoch, const FCapsView& Caps,
                                              const FGovernorView& Governor,
                                              const FTelemetryCounters& Counters,
                                              FSarTelemetry& OutTelemetry)
{
    OutTelemetry = FSarTelemetry();
    OutTelemetry.ContractVersion = SarContractVersion;
    OutTelemetry.Provider = "AM_WATER";
    OutTelemetry.Epoch = Epoch;
    OutTelemetry.Cfl.SafetyFactor = Candidate.P.CflSafety;
    OutTelemetry.Cfl.AcousticCoeff = Candidate.P.CflAcousticCoeff;
    OutTelemetry.Cfl.AdvectiveCoeff = Candidate.P.CflAdvectiveCoeff;
    OutTelemetry.Cfl.ViscousCoeff = Candidate.P.CflViscousCoeff;
    OutTelemetry.Cfl.AccelCoeff = Candidate.P.CflAccelCoeff;
    OutTelemetry.Cfl.MaxSubsteps = Candidate.P.MaxSubsteps;
    OutTelemetry.Cfl.MaxPairVisits = Candidate.P.MaxPairVisits;
    OutTelemetry.Cfl.bReadOnly = true;
    OutTelemetry.Caps = Caps;
    OutTelemetry.Governor = Governor;
    OutTelemetry.Counters = Counters;
    // Read-only estimate of state footprint; no timing value is fabricated.
    const std::uint64_t Bytes = static_cast<std::uint64_t>(Candidate.Particles.size()) *
                                static_cast<std::uint64_t>(sizeof(AmSph::FParticle));
    OutTelemetry.ResourceVector.push_back(MakeMemoryEstimateFromBytes(Bytes));
    OutTelemetry.ResourceVector.push_back(MakeNotMeasuredSample(EResourceKind::CpuTime, "ms"));
    return ValidateSarTelemetryContract(OutTelemetry);
}

FProposalValidation ValidateSarProposal(const FSarProposal& Proposal, const FEpoch& CurrentEpoch,
                                        int32_t GovernorLevelCount,
                                        const std::vector<std::string>& SeenProposalIds,
                                        std::vector<std::string>* OutSeenProposalIds)
{
    FProposalValidation V;
    V.Status = EObserveStatus::InvalidInput;
    V.Decision = EProposalDecision::Refused;
    if (Proposal.ProposalId.empty() || Proposal.ProposalId.size() > 128 ||
        Proposal.Locality.WorldId.empty() || Proposal.Locality.ZoneId.empty() ||
        Proposal.Locality.BodyId.empty() || GovernorLevelCount < 1)
    {
        V.Reason = "INVALID_ID_OR_LOCALITY";
        return V;
    }
    if (std::find(SeenProposalIds.begin(), SeenProposalIds.end(), Proposal.ProposalId) != SeenProposalIds.end())
    {
        V.Status = EObserveStatus::DuplicateProposalNoOp;
        V.Decision = EProposalDecision::Accepted;
        V.Reason = "EXACT_REPLAY_NO_DOUBLE_CREDIT";
        V.bIdempotentNoOp = true;
        V.MappedGovernorLevel = Proposal.RequestedLevel;
        return V;
    }
    if (!EpochMatches(Proposal.Epoch, CurrentEpoch))
    {
        V.Status = EObserveStatus::StaleEpoch;
        V.Reason = "STALE_EPOCH_GENERATION_OR_REVISION";
        return V;
    }
    if (Proposal.bCflOverride)
    {
        V.Status = EObserveStatus::CflOverrideForbidden;
        V.Reason = "CFL_CANNOT_BE_OVERRIDDEN_BY_BUDGET";
        return V;
    }
    if (Proposal.bPhysicalCapsModified || Proposal.bProtectedSupportReleased ||
        Proposal.bAutomaticActuator || Proposal.ActuatorGrant != ActuatorGrantNone)
    {
        V.Status = EObserveStatus::ActuatorForbidden;
        V.Reason = "ACTUATOR_AND_PHYSICAL_CAPS_FORBIDDEN";
        return V;
    }
    if (Proposal.SoftTarget.Kind != "MEMORY" || Proposal.SoftTarget.Unit != "MB" ||
        Proposal.SoftTarget.bHardLimit || !(Proposal.SoftTarget.ValueMb >= 0.0) ||
        !std::isfinite(Proposal.SoftTarget.ValueMb))
    {
        V.Status = EObserveStatus::UnsupportedDimension;
        V.Reason = "ONLY_ADVISORY_MEMORY_MB_SOFT_TARGET_SUPPORTED";
        return V;
    }
    if (Proposal.RequestedLevel < 0 || Proposal.RequestedLevel >= GovernorLevelCount)
    {
        V.Reason = "REQUESTED_LEVEL_OUT_OF_GOVERNOR_RANGE";
        return V;
    }
    V.Status = EObserveStatus::Ok;
    V.Decision = EProposalDecision::Accepted;
    V.Reason = "ADVISORY_PROPOSAL_VALIDATED_NO_ACTUATION";
    V.MappedGovernorLevel = Proposal.RequestedLevel;
    if (OutSeenProposalIds)
    {
        OutSeenProposalIds->push_back(Proposal.ProposalId);
    }
    return V;
}

FPrecisionEstimate EvaluatePrecisionBudget(AmNumerical::EQuantity Quantity,
                                           AmNumerical::EPrecision Requested,
                                           double ObservedRelativeError, double RelativeBudget)
{
    FPrecisionEstimate E;
    E.Quantity = Quantity;
    E.Requested = Requested;
    E.Effective = Requested;
    E.bBudgetSatisfied = false;
    E.bFellBack = false;
    if (!(std::isfinite(ObservedRelativeError) && ObservedRelativeError >= 0.0) ||
        !(std::isfinite(RelativeBudget) && RelativeBudget > 0.0))
    {
        E.Effective = AmNumerical::EPrecision::FP64;
        E.bFellBack = true;
        E.Reason = "INVALID_ERROR_OR_BUDGET_FP64_FALLBACK";
        return E;
    }
    // Ledger/identity quantities are never downgraded by policy.
    if (AmNumerical::IsLedgerIdentityQuantity(Quantity) &&
        Requested != AmNumerical::EPrecision::FP64)
    {
        E.Effective = AmNumerical::EPrecision::FP64;
        E.bFellBack = true;
        E.Reason = "LEDGER_IDENTITY_REQUIRES_FP64";
        return E;
    }
    if (ObservedRelativeError <= RelativeBudget)
    {
        E.bBudgetSatisfied = true;
        E.Reason = "WITHIN_DECLARED_RELATIVE_BUDGET";
        return E;
    }
    E.Effective = AmNumerical::EPrecision::FP64;
    E.bFellBack = true;
    E.Reason = "OBSERVED_ERROR_EXCEEDS_BUDGET_FP64_FALLBACK";
    return E;
}

FMemoryEstimate EstimateMemory(std::size_t ParticleCount, std::int64_t PotentialPairs,
                               std::size_t ParticleBytes, std::size_t PairBytes,
                               std::size_t TelemetryBytes)
{
    FMemoryEstimate E;
    if (PotentialPairs < 0) PotentialPairs = 0;
    E.StateBytes = static_cast<std::uint64_t>(ParticleCount) * static_cast<std::uint64_t>(ParticleBytes);
    E.NeighborPairBytes = static_cast<std::uint64_t>(PotentialPairs) * static_cast<std::uint64_t>(PairBytes);
    E.TelemetryBytes = static_cast<std::uint64_t>(TelemetryBytes);
    E.TotalBytes = E.StateBytes + E.NeighborPairBytes + E.TelemetryBytes;
    E.TotalMB = static_cast<double>(E.TotalBytes) / BytesPerMebibyte;
    return E;
}

FWorkEstimate EstimateWork(std::size_t ParticleCount, int32_t MaxNeighborsPerParticle,
                           double MeasuredUnitsPerMs)
{
    FWorkEstimate W;
    const std::int64_t N = static_cast<std::int64_t>(ParticleCount);
    W.PotentialPairs = (N > 1) ? (N * (N - 1) / 2) : 0;
    if (MaxNeighborsPerParticle > 0)
    {
        const std::int64_t Bounded = (N > 1) ? (N * static_cast<std::int64_t>(MaxNeighborsPerParticle) / 2) : 0;
        W.BoundedPairs = std::min(W.PotentialPairs, Bounded);
        W.bBoundedWork = W.BoundedPairs < W.PotentialPairs;
    }
    else
    {
        W.BoundedPairs = W.PotentialPairs;
        W.bBoundedWork = false;
    }
    if (std::isfinite(MeasuredUnitsPerMs) && MeasuredUnitsPerMs > 0.0)
    {
        W.CpuTime = MakeCpuTimeSyntheticEstimateMs(static_cast<double>(W.BoundedPairs),
                                                   MeasuredUnitsPerMs, 0.5);
    }
    else
    {
        W.CpuTime = MakeNotMeasuredSample(EResourceKind::CpuTime, "ms");
    }
    return W;
}

EObserveStatus PartitionArsVisualTestOnly(std::uint64_t FirstStableId, std::uint64_t ElementCount,
                                          int32_t Partitions, FArsVisualPartition& OutPartition)
{
    OutPartition = FArsVisualPartition();
    if (FirstStableId == 0 || ElementCount == 0)
    {
        OutPartition.bFellBackToSingle = true;
        OutPartition.bTestOnly = true;
        OutPartition.bRuntimeActivation = false;
        if (FirstStableId != 0 && ElementCount > 0)
        {
            OutPartition.Ranges.push_back(FIdRange{FirstStableId, ElementCount});
        }
        return EObserveStatus::Ok;
    }
    if (Partitions <= 0)
    {
        // Explicit test-only fallback: one partition, never a runtime change.
        OutPartition.bFellBackToSingle = true;
        OutPartition.Ranges.push_back(FIdRange{FirstStableId, ElementCount});
        return EObserveStatus::Ok;
    }
    const std::uint64_t Count = static_cast<std::uint64_t>(Partitions);
    if (Count > ElementCount) Partitions = static_cast<int32_t>(ElementCount);
    const std::uint64_t Base = ElementCount / static_cast<std::uint64_t>(Partitions);
    const std::uint64_t Rem = ElementCount % static_cast<std::uint64_t>(Partitions);
    std::uint64_t Cursor = FirstStableId;
    for (int32_t P = 0; P < Partitions; ++P)
    {
        const std::uint64_t Size = Base + (static_cast<std::uint64_t>(P) < Rem ? 1u : 0u);
        if (Size == 0) continue;
        OutPartition.Ranges.push_back(FIdRange{Cursor, Size});
        Cursor += Size;
    }
    return EObserveStatus::Ok;
}

} // namespace AmObserve
