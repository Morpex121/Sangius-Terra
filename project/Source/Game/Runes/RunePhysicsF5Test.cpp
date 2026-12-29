#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RunePhysicsTypes.h"
#include "RuneEffectSolver.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsF5SourceSinkTest,
    "Game.Runes.Physics.F5_SourceSink",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsF5SourceSinkTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using Channel = ERuneSourceSinkChannel;
    using Owner = ERuneSourceSinkOwner;
    FRuneSourceSinkLedger Ledger;
    TestFalse(TEXT("empty ledger is unknown"), Ledger.AreAllKnown());
    const auto Source = FRuneSourceSinkObservation::Observe(Channel::EnvironmentSourceEstimateJ, Owner::Environment, 10.0f);
    TestTrue(TEXT("environment owns source"), Source.bKnown && Ledger.Record(Source));
    TestTrue(TEXT("finite nonnegative source"), Ledger.AreAllKnown());
    TestFalse(TEXT("source cannot be counted twice"), Ledger.Record(Source));
    TestTrue(TEXT("duplicate is diagnosed"), Ledger.bDuplicateDiagnostic && Ledger.Observations.Num() == 1);
    const auto WrongOwner = FRuneSourceSinkObservation::Observe(Channel::EnvironmentSourceEstimateJ, Owner::Solver, 10.0f);
    TestFalse(TEXT("solver cannot own environment source"), WrongOwner.bKnown || Ledger.Record(WrongOwner));
    TestTrue(TEXT("wrong ownership diagnosed"), Ledger.bOwnershipDiagnostic);
    TestTrue(TEXT("solver owns cast attribution"), FRuneSourceSinkObservation::ExpectedOwner(Channel::CastTemperatureDeltaK) == Owner::Solver);
    TestTrue(TEXT("world owns pair transfer"), FRuneSourceSinkObservation::ExpectedOwner(Channel::ContactHeatGameplay) == Owner::WorldSubsystem);

    const float Transfer = URuneEffectSolver::ComputeHeatExchange(300.0f, 290.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.1f);
    const auto Pair = FRuneContactPairObservation::Observe(Transfer);
    TestTrue(TEXT("pair is observed"), Pair.bKnown);
    TestEqual(TEXT("pair equal/opposite residual"), Pair.DeltaGameplayEnergyA + Pair.DeltaGameplayEnergyB, 0.0f);
    const auto ReversePair = FRuneContactPairObservation::Observe(-Transfer);
    TestTrue(TEXT("signed reverse transfer is valid"), ReversePair.bKnown);

    float ContactShare = 0.0f;
    const float Outflow = URuneEffectSolver::ComputeChargeOutflow(25.0f, 2.0f, 0.1f, ContactShare);
    const auto Sinks = FRuneChargeSinkObservation::Observe(Outflow, ContactShare);
    TestTrue(TEXT("charge partitions finite nonnegative"), Sinks.bKnown);
    TestNearlyEqual(TEXT("partition counts total once"), Sinks.Contact.Amount + Sinks.Passive.Amount, Outflow, 1e-5f);
    TestTrue(TEXT("charge owns both sinks"), Sinks.Contact.Owner == Owner::ChargeFlow && Sinks.Passive.Owner == Owner::ChargeFlow);
    TestFalse(TEXT("overallocated contact share is unknown"), FRuneChargeSinkObservation::Observe(1.0f, 2.0f).bKnown);

    const auto Negative = FRuneSourceSinkObservation::Observe(Channel::EnvironmentSourceEstimateJ, Owner::Environment, -1.0f);
    TestTrue(TEXT("negative energy is unknown and retained"), !Negative.bKnown && Negative.bInvalidDiagnostic && Negative.Amount == -1.0f);
    const auto Invalid = FRuneSourceSinkObservation::Observe(Channel::EnvironmentSourceEstimateJ, Owner::Environment, std::numeric_limits<float>::infinity());
    TestTrue(TEXT("infinite energy is unknown"), !Invalid.bKnown && Invalid.bInvalidDiagnostic);
    const auto Missing = FRuneSourceSinkObservation::Observe(Channel::EnvironmentSourceEstimateJ, Owner::Environment, 0.0f, false);
    TestFalse(TEXT("missing source is not known zero"), Missing.bKnown);
    TestFalse(TEXT("invalid pair unknown"), FRuneContactPairObservation::Observe(std::numeric_limits<float>::quiet_NaN()).bKnown);
    TestFalse(TEXT("NaN source unknown"), FRuneSourceSinkObservation::Observe(Channel::EnvironmentSourceEstimateJ, Owner::Environment, std::numeric_limits<float>::quiet_NaN()).bKnown);
    TestFalse(TEXT("infinite pair unknown"), FRuneContactPairObservation::Observe(std::numeric_limits<float>::infinity()).bKnown);
    TestFalse(TEXT("unavailable pair unknown"), FRuneContactPairObservation::Observe(0.0f, false).bKnown);
    TestFalse(TEXT("negative outflow unknown"), FRuneChargeSinkObservation::Observe(-1.0f, 0.0f).bKnown);
    TestFalse(TEXT("negative contact share unknown"), FRuneChargeSinkObservation::Observe(1.0f, -1.0f).bKnown);
    TestFalse(TEXT("NaN outflow unknown"), FRuneChargeSinkObservation::Observe(std::numeric_limits<float>::quiet_NaN(), 0.0f).bKnown);
    TestFalse(TEXT("infinite contact share unknown"), FRuneChargeSinkObservation::Observe(1.0f, std::numeric_limits<float>::infinity()).bKnown);
    TestFalse(TEXT("unavailable sinks unknown"), FRuneChargeSinkObservation::Observe(0.0f, 0.0f, false).bKnown);
    TestTrue(TEXT("known zero sinks are valid"), FRuneChargeSinkObservation::Observe(0.0f, 0.0f).bKnown);
    TestFalse(TEXT("duplicate or ownership violations invalidate aggregate known state"), Ledger.AreAllKnown());
    FRuneSourceSinkLedger SinkLedger;
    TestTrue(TEXT("contact sink recorded once"), SinkLedger.Record(Sinks.Contact));
    TestTrue(TEXT("passive sink recorded separately"), SinkLedger.Record(Sinks.Passive));
    TestTrue(TEXT("valid sink ledger is known"), SinkLedger.AreAllKnown());
    TestFalse(TEXT("contact sink double count rejected"), SinkLedger.Record(Sinks.Contact));
    TestEqual(TEXT("duplicate cannot add a third sink"), SinkLedger.Observations.Num(), 2);
    FRuneSourceSinkLedger UnknownLedger;
    TestTrue(TEXT("unavailable observation retained"), UnknownLedger.Record(Missing));
    TestFalse(TEXT("unavailable observation keeps ledger unknown"), UnknownLedger.AreAllKnown());
    TestTrue(TEXT("solver owns charge attribution"), FRuneSourceSinkObservation::ExpectedOwner(Channel::CastChargeDelta) == Owner::Solver);
    return true;
}
