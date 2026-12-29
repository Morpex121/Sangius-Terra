// ARS-06/07 narrow contact adapters/ports + test doubles (DEFAULT OFF; no external runtime integration).
#pragma once

#include "CoreMinimal.h"

namespace ArsContracts
{
    enum class ESchemaResult : uint8
    {
        Compatible = 0,
        BlockedSchema = 1,
    };

    struct FSchemaPin
    {
        FString Contract;
        FString Version;
        FString Hash;
    };

    ESchemaResult NegotiateSchema(const FSchemaPin& Producer, const FSchemaPin& Consumer, FString& OutReason);

    struct FSarSample
    {
        FString SampleId;
        FString Epoch;
        FString SchemaVersion = TEXT("ars.sar.shadow.sample.v1");
        double TimestampS = -1.0;
        double CpuMs = -1.0;
        double GpuMs = -1.0;
        double MemoryMb = -1.0;
        bool bValid = false;
        bool bCpuAvailable = false;
        bool bGpuAvailable = false;
        bool bMemoryAvailable = false;
    };

    struct FSarCaps
    {
        int32 MaxQueue = 64;
        double MaxSampleAgeS = 2.0;
        double MaxFutureSkewS = 0.25;
        double MinProposalIntervalS = 0.5;
        double CooldownS = 2.0;
        int32 MaxProposalsPerWindow = 8;
        double ProposalWindowS = 5.0;
    };

    enum class ESarSampleResult : uint8
    {
        Accepted = 0,
        RejectedMalformed,
        RejectedMissingMetric,
        RejectedNonFinite,
        RejectedEpoch,
        RejectedStale,
        RejectedQueueFull,
        RejectedSchema,
    };

    enum class ESarProposalResult : uint8
    {
        AcceptedShadowOnly = 0,
        RejectedDuplicate,
        RejectedRateLimited,
        RejectedCooldown,
        RejectedUnknownSample,
        RejectedInvalidProposal,
        RejectedSchema,
        RejectedActuatorDenied,
    };

    struct FSarDecision
    {
        FString ProposalId;
        FString SampleId;
        FString Kind;
        double Magnitude = 0.0;
        bool bShadowOnly = true;
        bool bApplied = false;
        FString Reason;
    };

    struct FSarStats
    {
        int64 SamplesAccepted = 0;
        int64 SamplesRejected = 0;
        int64 ProposalsAcceptedShadow = 0;
        int64 ProposalsDuplicate = 0;
        int64 ProposalsRateLimited = 0;
        int64 ProposalsCooldown = 0;
        int64 ProposalsUnknownSample = 0;
        int64 ProposalsInvalid = 0;
        int64 ActuatorDenied = 0;
    };

    class FArsSarShadowAdapter
    {
    public:
        bool Initialize(const FSarCaps& InCaps, const FString& InExpectedEpoch, FString& OutError);
        void Reset();
        bool IsInitialized() const { return bInitialized; }

        ESarSampleResult SubmitSample(const FSarSample& Sample, double NowS, FString& OutReason);
        ESarProposalResult Propose(const FString& ProposalId, const FString& SampleId, const FString& Kind,
                                   double Magnitude, double NowS, FSarDecision& OutDecision, FString& OutReason);
        ESarProposalResult RequestActuator(const FString& ProposalId, double NowS, FString& OutReason);

        int32 GetQueuedSampleCount() const { return Samples.Num(); }
        const FSarStats& GetStats() const { return Stats; }
        bool HasSample(const FString& SampleId) const { return Samples.ContainsByPredicate([&SampleId](const FSarSample& S) { return S.SampleId == SampleId; }); }
        bool IsDefaultActivationEnabled() const { return false; }
        bool bAutomaticActuator = false;
        FString ActuatorGrant = TEXT("NONE_IN_THIS_GATE");

    private:
        bool bInitialized = false;
        FSarCaps Caps;
        FString ExpectedEpoch;
        TArray<FSarSample> Samples;
        TSet<FString> ProposalIds;
        TArray<double> ProposalTimes;
        double LastAcceptedProposalTimeS = -1000000.0;
        FSarStats Stats;
    };

    struct FWorldEntityRecord
    {
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        FString GeometryKey;
        FString MaterialPath;
        FTransform Transform = FTransform::Identity;
        FVector BoundsExtentCm = FVector(50.0);
        bool bProtected = false;
        bool bUnloaded = false;
    };

    struct FWorldSnapshot
    {
        FString SchemaVersion = TEXT("ars.world.snapshot.v1");
        FString WorldId;
        int32 Epoch = 1;
        int64 Sequence = 0;
        TArray<FWorldEntityRecord> Entities;
        TArray<FString> Tombstones;
    };

    // Read-only snapshot port consumed by ARS adapters. Implementations are external/test doubles.
    class IArsWorldSnapshotSource
    {
    public:
        virtual ~IArsWorldSnapshotSource() = default;
        virtual bool ReadSnapshot(FWorldSnapshot& OutSnapshot, FString& OutReason) const = 0;
    };

    struct FWorldSnapshotDoubleBackup
    {
        FWorldSnapshot State;
        TSet<FString> Tombstones;
        int64 LastSequence = 0;
        bool bHasState = false;
        FString Digest;
    };

    class FArsWorldSnapshotTestDouble : public IArsWorldSnapshotSource
    {
    public:
        void Reset();
        FWorldSnapshotDoubleBackup BackupState() const;
        void RestoreState(const FWorldSnapshotDoubleBackup& Backup);
        bool Publish(const FWorldSnapshot& Snapshot, FString& OutReason);
        virtual bool ReadSnapshot(FWorldSnapshot& OutSnapshot, FString& OutReason) const override;
        bool TryRegenerate(const FString& EntityId, FString& OutReason);
        bool IsTombstoned(const FString& EntityId) const { return Tombstones.Contains(EntityId); }
        FString GetDigest() const { return Digest; }
        const FWorldSnapshot& GetAuthoritativeState() const { return State; }
        bool IsDefaultActivationEnabled() const { return false; }

    private:
        FWorldSnapshot State;
        TSet<FString> Tombstones;
        int64 LastSequence = 0;
        bool bHasState = false;
        FString Digest;
    };
}
