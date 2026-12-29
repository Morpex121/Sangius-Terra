// ARS-06/07 contract adapters / test doubles implementation.
#include "ARS/ArsContracts.h"

namespace ArsContracts
{
    ESchemaResult NegotiateSchema(const FSchemaPin& Producer, const FSchemaPin& Consumer, FString& OutReason)
    {
        OutReason.Reset();
        if (Producer.Contract.IsEmpty() || Producer.Version.IsEmpty() || Producer.Hash.IsEmpty()
            || Consumer.Contract.IsEmpty() || Consumer.Version.IsEmpty() || Consumer.Hash.IsEmpty())
        {
            OutReason = TEXT("BLOCKED_SCHEMA:MISSING_PIN");
            return ESchemaResult::BlockedSchema;
        }
        if (Producer.Contract != Consumer.Contract || Producer.Version != Consumer.Version || Producer.Hash != Consumer.Hash)
        {
            OutReason = TEXT("BLOCKED_SCHEMA:MISMATCH");
            return ESchemaResult::BlockedSchema;
        }
        OutReason = TEXT("COMPATIBLE_EXACT_PIN");
        return ESchemaResult::Compatible;
    }

    bool FArsSarShadowAdapter::Initialize(const FSarCaps& InCaps, const FString& InExpectedEpoch, FString& OutError)
    {
        OutError.Reset();
        if (bInitialized)
        {
            OutError = TEXT("ALREADY_INITIALIZED");
            return false;
        }
        if (InExpectedEpoch.IsEmpty() || InCaps.MaxQueue <= 0 || InCaps.MaxSampleAgeS < 0.0
            || InCaps.MaxFutureSkewS < 0.0 || InCaps.MinProposalIntervalS < 0.0 || InCaps.CooldownS < 0.0
            || InCaps.MaxProposalsPerWindow <= 0 || InCaps.ProposalWindowS <= 0.0)
        {
            OutError = TEXT("INVALID_SAR_SHADOW_CAPS");
            return false;
        }
        Caps = InCaps;
        ExpectedEpoch = InExpectedEpoch;
        Samples.Reset();
        ProposalIds.Reset();
        ProposalTimes.Reset();
        LastAcceptedProposalTimeS = -1000000.0;
        Stats = FSarStats();
        bInitialized = true;
        bAutomaticActuator = false;
        ActuatorGrant = TEXT("NONE_IN_THIS_GATE");
        return true;
    }

    void FArsSarShadowAdapter::Reset()
    {
        Samples.Reset();
        ProposalIds.Reset();
        ProposalTimes.Reset();
        LastAcceptedProposalTimeS = -1000000.0;
        Stats = FSarStats();
        bInitialized = false;
    }

    ESarSampleResult FArsSarShadowAdapter::SubmitSample(const FSarSample& Sample, double NowS, FString& OutReason)
    {
        OutReason.Reset();
        auto Reject = [this, &OutReason](ESarSampleResult Result, const TCHAR* Reason) -> ESarSampleResult
        {
            OutReason = Reason;
            ++Stats.SamplesRejected;
            return Result;
        };
        if (!bInitialized)
        {
            OutReason = TEXT("NOT_INITIALIZED");
            return ESarSampleResult::RejectedMalformed;
        }
        if (Sample.SchemaVersion != TEXT("ars.sar.shadow.sample.v1"))
        {
            return Reject(ESarSampleResult::RejectedSchema, TEXT("WRONG_SAMPLE_SCHEMA"));
        }
        if (Sample.SampleId.IsEmpty() || Sample.Epoch.IsEmpty() || !Sample.bValid)
        {
            return Reject(ESarSampleResult::RejectedMalformed, TEXT("MALFORMED_SAMPLE"));
        }
        if (Sample.Epoch != ExpectedEpoch)
        {
            return Reject(ESarSampleResult::RejectedEpoch, TEXT("WRONG_EPOCH"));
        }
        if (!Sample.bCpuAvailable || !Sample.bGpuAvailable || !Sample.bMemoryAvailable
            || Sample.CpuMs < 0.0 || Sample.GpuMs < 0.0 || Sample.MemoryMb < 0.0)
        {
            return Reject(ESarSampleResult::RejectedMissingMetric, TEXT("MISSING_METRIC_NOT_ZERO"));
        }
        if (!FMath::IsFinite(Sample.TimestampS) || !FMath::IsFinite(Sample.CpuMs) || !FMath::IsFinite(Sample.GpuMs)
            || !FMath::IsFinite(Sample.MemoryMb) || !FMath::IsFinite(NowS))
        {
            return Reject(ESarSampleResult::RejectedNonFinite, TEXT("NON_FINITE_METRIC"));
        }
        const double Age = NowS - Sample.TimestampS;
        if (Age < -Caps.MaxFutureSkewS || Age > Caps.MaxSampleAgeS)
        {
            return Reject(ESarSampleResult::RejectedStale, TEXT("SAMPLE_STALE_OR_FUTURE"));
        }
        Samples.RemoveAll([this, NowS](const FSarSample& S)
        {
            const double SampleAge = NowS - S.TimestampS;
            return SampleAge > Caps.MaxSampleAgeS || SampleAge < -Caps.MaxFutureSkewS;
        });
        if (Samples.Num() >= Caps.MaxQueue)
        {
            return Reject(ESarSampleResult::RejectedQueueFull, TEXT("SAMPLE_QUEUE_FULL"));
        }
        if (HasSample(Sample.SampleId))
        {
            return Reject(ESarSampleResult::RejectedMalformed, TEXT("DUPLICATE_SAMPLE_ID"));
        }
        Samples.Add(Sample);
        ++Stats.SamplesAccepted;
        OutReason = TEXT("ACCEPTED_SHADOW_ONLY");
        return ESarSampleResult::Accepted;
    }

    ESarProposalResult FArsSarShadowAdapter::Propose(const FString& ProposalId, const FString& SampleId,
                                                     const FString& Kind, double Magnitude, double NowS,
                                                     FSarDecision& OutDecision, FString& OutReason)
    {
        OutReason.Reset();
        OutDecision = FSarDecision();
        if (!bInitialized)
        {
            OutReason = TEXT("NOT_INITIALIZED");
            return ESarProposalResult::RejectedInvalidProposal;
        }
        if (ProposalId.IsEmpty() || SampleId.IsEmpty() || Kind.IsEmpty() || !FMath::IsFinite(Magnitude) || Magnitude < 0.0
            || !FMath::IsFinite(NowS))
        {
            OutReason = TEXT("INVALID_PROPOSAL");
            ++Stats.ProposalsInvalid;
            return ESarProposalResult::RejectedInvalidProposal;
        }
        if (ProposalIds.Contains(ProposalId))
        {
            OutReason = TEXT("DUPLICATE_PROPOSAL_ID");
            ++Stats.ProposalsDuplicate;
            return ESarProposalResult::RejectedDuplicate;
        }
        Samples.RemoveAll([this, NowS](const FSarSample& S)
        {
            const double SampleAge = NowS - S.TimestampS;
            return SampleAge > Caps.MaxSampleAgeS || SampleAge < -Caps.MaxFutureSkewS;
        });
        if (!HasSample(SampleId))
        {
            OutReason = TEXT("UNKNOWN_SAMPLE_ID");
            ++Stats.ProposalsUnknownSample;
            return ESarProposalResult::RejectedUnknownSample;
        }
        ProposalTimes.RemoveAll([this, NowS](const double& Time) { return NowS - Time > Caps.ProposalWindowS; });
        if (ProposalTimes.Num() >= Caps.MaxProposalsPerWindow)
        {
            OutReason = TEXT("PROPOSAL_RATE_LIMITED");
            ++Stats.ProposalsRateLimited;
            return ESarProposalResult::RejectedRateLimited;
        }
        if (NowS - LastAcceptedProposalTimeS < Caps.CooldownS || NowS - LastAcceptedProposalTimeS < Caps.MinProposalIntervalS)
        {
            OutReason = TEXT("PROPOSAL_COOLDOWN");
            ++Stats.ProposalsCooldown;
            return ESarProposalResult::RejectedCooldown;
        }
        ProposalIds.Add(ProposalId);
        ProposalTimes.Add(NowS);
        LastAcceptedProposalTimeS = NowS;
        ++Stats.ProposalsAcceptedShadow;
        OutDecision.ProposalId = ProposalId;
        OutDecision.SampleId = SampleId;
        OutDecision.Kind = Kind;
        OutDecision.Magnitude = Magnitude;
        OutDecision.bShadowOnly = true;
        OutDecision.bApplied = false;
        OutDecision.Reason = TEXT("SHADOW_ONLY_NOT_APPLIED");
        OutReason = TEXT("ACCEPTED_SHADOW_ONLY");
        return ESarProposalResult::AcceptedShadowOnly;
    }

    ESarProposalResult FArsSarShadowAdapter::RequestActuator(const FString& ProposalId, double NowS, FString& OutReason)
    {
        OutReason = TEXT("ACTUATOR_DENIED_NONE_IN_THIS_GATE");
        bAutomaticActuator = false;
        ActuatorGrant = TEXT("NONE_IN_THIS_GATE");
        ++Stats.ActuatorDenied;
        return ESarProposalResult::RejectedActuatorDenied;
    }

    static FString Fnv64Hex(const FString& Text)
    {
        uint64 Hash = 14695981039346656037ULL;
        for (int32 i = 0; i < Text.Len(); ++i)
        {
            const uint32 Code = static_cast<uint32>(Text[i]);
            Hash ^= static_cast<uint64>(Code & 0xFF);
            Hash *= 1099511628211ULL;
            Hash ^= static_cast<uint64>((Code >> 8) & 0xFF);
            Hash *= 1099511628211ULL;
        }
        return FString::Printf(TEXT("%016llx"), static_cast<unsigned long long>(Hash));
    }

    void FArsWorldSnapshotTestDouble::Reset()
    {
        State = FWorldSnapshot();
        Tombstones.Reset();
        LastSequence = 0;
        bHasState = false;
        Digest.Reset();
    }

    FWorldSnapshotDoubleBackup FArsWorldSnapshotTestDouble::BackupState() const
    {
        FWorldSnapshotDoubleBackup Backup;
        Backup.State = State;
        Backup.Tombstones = Tombstones;
        Backup.LastSequence = LastSequence;
        Backup.bHasState = bHasState;
        Backup.Digest = Digest;
        return Backup;
    }

    void FArsWorldSnapshotTestDouble::RestoreState(const FWorldSnapshotDoubleBackup& Backup)
    {
        State = Backup.State;
        Tombstones = Backup.Tombstones;
        LastSequence = Backup.LastSequence;
        bHasState = Backup.bHasState;
        Digest = Backup.Digest;
    }

    bool FArsWorldSnapshotTestDouble::Publish(const FWorldSnapshot& Snapshot, FString& OutReason)
    {
        OutReason.Reset();
        if (Snapshot.SchemaVersion != TEXT("ars.world.snapshot.v1"))
        {
            OutReason = TEXT("BLOCKED_SCHEMA:WORLD_SNAPSHOT");
            return false;
        }
        if (Snapshot.WorldId.IsEmpty() || Snapshot.Epoch <= 0 || Snapshot.Sequence <= 0)
        {
            OutReason = TEXT("MALFORMED_SNAPSHOT");
            return false;
        }
        if (bHasState && (Snapshot.WorldId != State.WorldId || Snapshot.Epoch != State.Epoch))
        {
            OutReason = TEXT("WRONG_WORLD_OR_EPOCH");
            return false;
        }
        if (bHasState && Snapshot.Sequence <= LastSequence)
        {
            OutReason = TEXT("STALE_SEQUENCE");
            return false;
        }
        TSet<FString> Seen;
        for (const FString& Tomb : Snapshot.Tombstones)
        {
            if (Tomb.IsEmpty()) { OutReason = TEXT("MALFORMED_TOMBSTONE"); return false; }
        }
        for (const FWorldEntityRecord& Entity : Snapshot.Entities)
        {
            if (Entity.EntityId.IsEmpty() || Entity.GeometryKey.IsEmpty() || Entity.Generation <= 0 || Entity.Revision <= 0)
            {
                OutReason = TEXT("MALFORMED_ENTITY");
                return false;
            }
            if (Seen.Contains(Entity.EntityId)) { OutReason = TEXT("DUPLICATE_ENTITY_ID"); return false; }
            Seen.Add(Entity.EntityId);
            if (Tombstones.Contains(Entity.EntityId) || Snapshot.Tombstones.Contains(Entity.EntityId))
            {
                OutReason = TEXT("TOMBSTONED_NO_REGEN");
                return false;
            }
        }
        for (const FString& Tomb : Snapshot.Tombstones)
        {
            Tombstones.Add(Tomb);
        }
        State = Snapshot;
        LastSequence = Snapshot.Sequence;
        bHasState = true;
        // Canonical digest of authoritative snapshot fields (order independent over entity/tombstone sets via sorting).
        TArray<FWorldEntityRecord> SortedEntities = Snapshot.Entities;
        SortedEntities.Sort([](const FWorldEntityRecord& A, const FWorldEntityRecord& B) { return A.EntityId < B.EntityId; });
        TArray<FString> SortedTombs = Snapshot.Tombstones;
        SortedTombs.Sort();
        FString Canonical = FString::Printf(TEXT("world=%s|e%d|s%d;"), *Snapshot.WorldId, Snapshot.Epoch, Snapshot.Sequence);
        for (const FWorldEntityRecord& E : SortedEntities)
        {
            const FVector L = E.Transform.GetLocation();
            const FRotator R = E.Transform.Rotator();
            const FVector S = E.Transform.GetScale3D();
            Canonical += FString::Printf(TEXT("%s|g%d|r%d|%s|%s|loc=%.3f,%.3f,%.3f|rot=%.3f,%.3f,%.3f|scale=%.3f,%.3f,%.3f|bounds=%.3f,%.3f,%.3f|p%d|u%d;"),
                *E.EntityId, E.Generation, E.Revision, *E.GeometryKey, *E.MaterialPath,
                L.X, L.Y, L.Z, R.Pitch, R.Yaw, R.Roll, S.X, S.Y, S.Z,
                E.BoundsExtentCm.X, E.BoundsExtentCm.Y, E.BoundsExtentCm.Z,
                E.bProtected ? 1 : 0, E.bUnloaded ? 1 : 0);
        }
        for (const FString& T : SortedTombs) { Canonical += TEXT("T:") + T + TEXT(";"); }
        Digest = Fnv64Hex(Canonical);
        return true;
    }

    bool FArsWorldSnapshotTestDouble::ReadSnapshot(FWorldSnapshot& OutSnapshot, FString& OutReason) const
    {
        OutReason.Reset();
        if (!bHasState)
        {
            OutReason = TEXT("NO_SNAPSHOT");
            return false;
        }
        OutSnapshot = State;
        return true;
    }

    bool FArsWorldSnapshotTestDouble::TryRegenerate(const FString& EntityId, FString& OutReason)
    {
        OutReason.Reset();
        if (Tombstones.Contains(EntityId))
        {
            OutReason = TEXT("TOMBSTONED_NO_REGEN");
            return false;
        }
        OutReason = TEXT("REGENERATION_REQUIRES_NEW_PUBLISH");
        return false;
    }
}
