// ARS-06/07 native scoped contract tests (pure ports/test doubles, no external runtime).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsContracts.h"
#include <limits>

namespace ArsContractTests
{
    using namespace ArsContracts;

    static FSarSample MakeSarSample(const FString& Id, const FString& Epoch, double TimeS)
    {
        FSarSample S;
        S.SampleId = Id;
        S.Epoch = Epoch;
        S.TimestampS = TimeS;
        S.CpuMs = 3.2;
        S.GpuMs = 5.1;
        S.MemoryMb = 512.0;
        S.bValid = true;
        S.bCpuAvailable = true;
        S.bGpuAvailable = true;
        S.bMemoryAvailable = true;
        return S;
    }

    static FWorldSnapshot MakeWorldSnapshot(const FString& WorldId, int32 Epoch, int64 Seq)
    {
        FWorldSnapshot S;
        S.WorldId = WorldId;
        S.Epoch = Epoch;
        S.Sequence = Seq;
        FWorldEntityRecord E;
        E.EntityId = TEXT("e1");
        E.Generation = 1; E.Revision = 1; E.GeometryKey = TEXT("stone_a"); E.MaterialPath = TEXT("M_Stone");
        E.Transform = FTransform(FRotator::ZeroRotator, FVector(10, 20, 30), FVector(1.0));
        E.BoundsExtentCm = FVector(50.0);
        S.Entities.Add(E);
        return S;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsContractSchemaTest,
    "Game.ARS.Contracts.SchemaFailClosed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsContractSchemaTest::RunTest(const FString& Parameters)
{
    using namespace ArsContracts;
    FSchemaPin Producer{ TEXT("SPF-SAR"), TEXT("2.1"), TEXT("433341086bc3736dafd903958c085bda9c60a774") };
    FSchemaPin Consumer = Producer;
    FString Reason;
    TestTrue(TEXT("exact pin compatible"), NegotiateSchema(Producer, Consumer, Reason) == ESchemaResult::Compatible);
    FSchemaPin WrongConsumer{ TEXT("SPF-SAR"), TEXT("2.0"), TEXT("0000") };
    TestTrue(TEXT("mismatch blocked"), NegotiateSchema(Producer, WrongConsumer, Reason) == ESchemaResult::BlockedSchema);
    TestTrue(TEXT("blocked reason"), Reason.StartsWith(TEXT("BLOCKED_SCHEMA")));
    FSchemaPin Missing{};
    TestTrue(TEXT("missing pin fail closed"), NegotiateSchema(Producer, Missing, Reason) == ESchemaResult::BlockedSchema);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsContractSarShadowTest,
    "Game.ARS.Contracts.SarShadowTelemetryBounded",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsContractSarShadowTest::RunTest(const FString& Parameters)
{
    using namespace ArsContracts;
    using namespace ArsContractTests;
    FSarCaps Caps;
    Caps.MaxQueue = 2; Caps.MaxSampleAgeS = 1.0; Caps.MaxFutureSkewS = 0.1;
    Caps.MinProposalIntervalS = 0.1; Caps.CooldownS = 0.2; Caps.MaxProposalsPerWindow = 2; Caps.ProposalWindowS = 5.0;
    FArsSarShadowAdapter Adapter;
    FString Error;
    TestTrue(TEXT("init"), Adapter.Initialize(Caps, TEXT("epoch-7"), Error));
    TestTrue(TEXT("defaults off/no actuator"), !Adapter.bAutomaticActuator && Adapter.ActuatorGrant == TEXT("NONE_IN_THIS_GATE"));

    FSarSample Good = MakeSarSample(TEXT("s1"), TEXT("epoch-7"), 10.0);
    TestTrue(TEXT("sample accepted"), Adapter.SubmitSample(Good, 10.5, Error) == ESarSampleResult::Accepted);
    FSarSample Missing = Good; Missing.SampleId = TEXT("s_missing"); Missing.bGpuAvailable = false; Missing.GpuMs = -1.0;
    TestTrue(TEXT("missing metric rejected not zero"), Adapter.SubmitSample(Missing, 10.5, Error) == ESarSampleResult::RejectedMissingMetric);
    FSarSample NaN = Good; NaN.SampleId = TEXT("s_nan"); NaN.CpuMs = std::numeric_limits<double>::quiet_NaN();
    TestTrue(TEXT("non finite rejected"), Adapter.SubmitSample(NaN, 10.5, Error) == ESarSampleResult::RejectedNonFinite);
    FSarSample WrongEpoch = Good; WrongEpoch.SampleId = TEXT("s_epoch"); WrongEpoch.Epoch = TEXT("epoch-8");
    TestTrue(TEXT("wrong epoch rejected"), Adapter.SubmitSample(WrongEpoch, 10.5, Error) == ESarSampleResult::RejectedEpoch);
    FSarSample Stale = Good; Stale.SampleId = TEXT("s_stale"); Stale.TimestampS = 5.0;
    TestTrue(TEXT("stale sample rejected"), Adapter.SubmitSample(Stale, 10.5, Error) == ESarSampleResult::RejectedStale);
    FSarSample Good2 = MakeSarSample(TEXT("s2"), TEXT("epoch-7"), 10.6);
    TestTrue(TEXT("second accepted"), Adapter.SubmitSample(Good2, 10.6, Error) == ESarSampleResult::Accepted);
    FSarSample Good3 = MakeSarSample(TEXT("s3"), TEXT("epoch-7"), 10.7);
    TestTrue(TEXT("bounded queue full"), Adapter.SubmitSample(Good3, 10.7, Error) == ESarSampleResult::RejectedQueueFull);
    TestEqual(TEXT("queue count 2"), Adapter.GetQueuedSampleCount(), 2);

    FSarDecision Decision;
    TestTrue(TEXT("first proposal shadow accepted"), Adapter.Propose(TEXT("p1"), TEXT("s1"), TEXT("vfx_hint"), 0.5, 10.7, Decision, Error) == ESarProposalResult::AcceptedShadowOnly);
    TestTrue(TEXT("shadow never applied"), Decision.bShadowOnly && !Decision.bApplied && Adapter.bAutomaticActuator == false);
    TestTrue(TEXT("duplicate proposal rejected"), Adapter.Propose(TEXT("p1"), TEXT("s1"), TEXT("vfx_hint"), 0.5, 10.75, Decision, Error) == ESarProposalResult::RejectedDuplicate);
    TestTrue(TEXT("cooldown rejected"), Adapter.Propose(TEXT("p2"), TEXT("s2"), TEXT("vfx_hint"), 0.4, 10.72, Decision, Error) == ESarProposalResult::RejectedCooldown);
    TestTrue(TEXT("second shadow accepted"), Adapter.Propose(TEXT("p2"), TEXT("s2"), TEXT("vfx_hint"), 0.4, 10.90, Decision, Error) == ESarProposalResult::AcceptedShadowOnly);
    TestTrue(TEXT("rate limited"), Adapter.Propose(TEXT("p3"), TEXT("s1"), TEXT("vfx_hint"), 0.3, 10.95, Decision, Error) == ESarProposalResult::RejectedRateLimited);
    TestTrue(TEXT("unknown sample rejected"), Adapter.Propose(TEXT("p4"), TEXT("no_such"), TEXT("vfx_hint"), 0.3, 10.96, Decision, Error) == ESarProposalResult::RejectedUnknownSample);
    // Samples expire by MaxSampleAgeS: proposing an old sample after expiry is rejected unknown.
    TestTrue(TEXT("expired sample proposal rejected"), Adapter.Propose(TEXT("p5"), TEXT("s1"), TEXT("vfx_hint"), 0.1, 12.0, Decision, Error) == ESarProposalResult::RejectedUnknownSample);
    TestTrue(TEXT("expired samples purged on submit"), Adapter.SubmitSample(MakeSarSample(TEXT("s4"), TEXT("epoch-7"), 12.0), 12.0, Error) == ESarSampleResult::Accepted
        && Adapter.GetQueuedSampleCount() == 1);
    TestTrue(TEXT("actuator denied"), Adapter.RequestActuator(TEXT("p1"), 12.0, Error) == ESarProposalResult::RejectedActuatorDenied);
    TestTrue(TEXT("actuator remains none"), !Adapter.bAutomaticActuator && Adapter.ActuatorGrant == TEXT("NONE_IN_THIS_GATE"));
    TestTrue(TEXT("stats bounded"), Adapter.GetStats().SamplesAccepted == 3 && Adapter.GetStats().ActuatorDenied == 1);
    Adapter.Reset();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsContractWorldPortTest,
    "Game.ARS.Contracts.WorldSnapshotTestDouble",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsContractWorldPortTest::RunTest(const FString& Parameters)
{
    using namespace ArsContracts;
    using namespace ArsContractTests;
    FArsWorldSnapshotTestDouble Double;
    FString Reason;
    FWorldSnapshot Snap = MakeWorldSnapshot(TEXT("world:a"), 1, 1);
    TestTrue(TEXT("publish"), Double.Publish(Snap, Reason));
    FWorldSnapshot Read;
    TestTrue(TEXT("read"), Double.ReadSnapshot(Read, Reason));
    TestEqual(TEXT("read entity count"), Read.Entities.Num(), 1);
    // Mutating returned copy must not mutate authoritative test double.
    Read.Entities[0].Revision = 999;
    FWorldSnapshot ReadAgain;
    TestTrue(TEXT("reread"), Double.ReadSnapshot(ReadAgain, Reason));
    TestEqual(TEXT("authoritative state immutable by read copy"), ReadAgain.Entities[0].Revision, 1);

    // Stale sequence rejected.
    FWorldSnapshot Stale = Snap; Stale.Sequence = 1;
    TestFalse(TEXT("stale sequence rejected"), Double.Publish(Stale, Reason));
    TestEqual(TEXT("stale reason"), Reason, FString(TEXT("STALE_SEQUENCE")));
    // Tombstone permanent: no resurrection via regeneration or later snapshot.
    FWorldSnapshot Tomb = MakeWorldSnapshot(TEXT("world:a"), 1, 2);
    Tomb.Entities.Reset();
    Tomb.Tombstones.Add(TEXT("e1"));
    TestTrue(TEXT("tombstone publish"), Double.Publish(Tomb, Reason));
    TestTrue(TEXT("tombstoned recorded"), Double.IsTombstoned(TEXT("e1")));
    TestFalse(TEXT("regeneration blocked"), Double.TryRegenerate(TEXT("e1"), Reason));
    TestEqual(TEXT("regeneration reason"), Reason, FString(TEXT("TOMBSTONED_NO_REGEN")));
    FWorldSnapshot Resurrect = MakeWorldSnapshot(TEXT("world:a"), 1, 3);
    TestFalse(TEXT("resurrecting publish rejected"), Double.Publish(Resurrect, Reason));
    TestEqual(TEXT("resurrect reason"), Reason, FString(TEXT("TOMBSTONED_NO_REGEN")));
    // Wrong schema fails closed; digest changes with authoritative revision.
    FWorldSnapshot BadSchema = MakeWorldSnapshot(TEXT("world:a"), 1, 4); BadSchema.SchemaVersion = TEXT("bad");
    TestFalse(TEXT("bad schema rejected"), Double.Publish(BadSchema, Reason));
    TestTrue(TEXT("blocked schema reason"), Reason.StartsWith(TEXT("BLOCKED_SCHEMA")));
    FWorldSnapshot NewWorld = MakeWorldSnapshot(TEXT("world:b"), 1, 1);
    FArsWorldSnapshotTestDouble Other;
    TestTrue(TEXT("other world publish"), Other.Publish(NewWorld, Reason));
    const FString DigestA = Double.GetDigest();
    const FString DigestB = Other.GetDigest();
    TestFalse(TEXT("digest differs across worlds/state"), DigestA == DigestB);
    // Digest changes when only authoritative revision changes (no tombstone difference).
    FArsWorldSnapshotTestDouble RevA;
    FArsWorldSnapshotTestDouble RevB;
    FWorldSnapshot SnapRev1 = MakeWorldSnapshot(TEXT("world:c"), 1, 1);
    FWorldSnapshot SnapRev2 = MakeWorldSnapshot(TEXT("world:c"), 1, 1);
    SnapRev2.Entities[0].Revision = 2;
    TestTrue(TEXT("rev1 publish"), RevA.Publish(SnapRev1, Reason));
    TestTrue(TEXT("rev2 publish"), RevB.Publish(SnapRev2, Reason));
    TestFalse(TEXT("digest changes with authoritative revision alone"), RevA.GetDigest() == RevB.GetDigest());
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
